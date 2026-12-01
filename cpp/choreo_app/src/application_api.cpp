// Copyright (c) Choreo contributors

#include "choreo/document/application_api.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <fstream>
#include <functional>
#include <future>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include <wpi/math/trajectory/struct/DifferentialSampleStruct.hpp>
#include <wpi/math/trajectory/struct/HolonomicSampleStruct.hpp>
#include <wpi/util/Base64.hpp>
#include <wpi/util/json.hpp>

#include "choreo/document/document.hpp"
#include "choreo/document/document_store.hpp"
#include "choreo/document/evaluation.hpp"
#include "choreo/document/generation_process.hpp"
#include "choreo/document/java_codegen.hpp"

namespace choreo::document {
namespace {

using Json = wpi::util::json;
using ApiResponse = choreo::api::HttpResponse;

template <typename Sample>
Json DecodeProgressSamples(const Json& payload) {
  const auto structSize = wpi::util::GetStructSize<Sample>();
  const auto countValue = payload.at("sampleCount").get_number();
  const auto encoded = payload.at("samplesBase64").get_string();
  if (payload.at("sampleStructType").get_string() !=
          wpi::util::GetStructTypeString<Sample>() ||
      payload.at("sampleStructSize").get_number() != structSize ||
      !std::isfinite(countValue) || countValue < 0 || countValue > 1000000 ||
      std::floor(countValue) != countValue) {
    throw std::invalid_argument("invalid generation preview metadata");
  }
  const auto count = static_cast<std::size_t>(countValue);
  if (encoded.size() != ((count * structSize + 2) / 3) * 4) {
    throw std::invalid_argument("invalid generation preview length");
  }
  std::vector<std::uint8_t> bytes;
  if (!encoded.empty() &&
      wpi::util::Base64Decode(encoded, &bytes) != encoded.size()) {
    throw std::invalid_argument("invalid generation preview encoding");
  }
  if (bytes.size() != count * structSize) {
    throw std::invalid_argument("invalid generation preview length");
  }
  std::string canonicalEncoding;
  wpi::util::Base64Encode(bytes, &canonicalEncoding);
  if (canonicalEncoding != encoded) {
    throw std::invalid_argument("invalid generation preview encoding");
  }
  Json result = Json::array();
  const std::span<const std::uint8_t> data{bytes};
  for (std::size_t index = 0; index < count; ++index) {
    const auto sample = wpi::util::Struct<Sample>::Unpack(
        data.subspan(index * structSize, structSize));
    if (!std::isfinite(sample.time.value()) ||
        !std::isfinite(sample.pose.X().value()) ||
        !std::isfinite(sample.pose.Y().value()) ||
        !std::isfinite(sample.pose.Rotation().Radians().value()) ||
        !std::isfinite(sample.velocity.vx.value()) ||
        !std::isfinite(sample.velocity.vy.value()) ||
        !std::isfinite(sample.velocity.omega.value()) ||
        !std::isfinite(sample.acceleration.ax.value()) ||
        !std::isfinite(sample.acceleration.ay.value()) ||
        !std::isfinite(sample.acceleration.alpha.value())) {
      throw std::invalid_argument("non-finite generation preview sample");
    }
    if constexpr (std::is_same_v<Sample, wpi::math::DifferentialSample>) {
      if (!std::isfinite(sample.leftVelocity.value()) ||
          !std::isfinite(sample.rightVelocity.value())) {
        throw std::invalid_argument(
            "non-finite generation preview wheel speed");
      }
    }
    result.get_array().push_back(Json{sample});
  }
  return result;
}

Json DecodeProgressSamples(const Json& payload) {
  const auto driveType = payload.at("driveType").get_string();
  if (driveType == "Swerve") {
    return DecodeProgressSamples<wpi::math::HolonomicSample>(payload);
  }
  if (driveType == "Differential") {
    return DecodeProgressSamples<wpi::math::DifferentialSample>(payload);
  }
  throw std::invalid_argument("unsupported generation preview drive type");
}

ApiResponse JsonResponse(int status, Json body) {
  return ApiResponse{status, "application/json", body.to_string(), {}};
}

ApiResponse ApiError(int status, std::string_view code,
                     std::string_view message) {
  return JsonResponse(status, Json::object("code", code, "message", message));
}

ApiResponse OperationAccepted(std::string_view operationId,
                              std::string_view operation) {
  return JsonResponse(202, Json::object("operationId", operationId, "operation",
                                        operation, "accepted", true));
}

void ApplyMergePatch(Json& target, const Json& patch) {
  if (!patch.is_object()) {
    target = patch;
    return;
  }
  if (!target.is_object()) {
    target = Json::object();
  }
  for (const auto& [key, value] : patch.get_object()) {
    if (value.is_null()) {
      target.erase(key);
    } else {
      ApplyMergePatch(target[key], value);
    }
  }
}

void RemoveEvaluatedExpressionValues(Json& value) {
  if (value.is_array()) {
    for (auto& item : value.get_array()) {
      RemoveEvaluatedExpressionValues(item);
    }
  } else if (value.is_object()) {
    if (value.contains("exp")) {
      value.erase("val");
    }
    for (auto& [key, item] : value.get_object()) {
      RemoveEvaluatedExpressionValues(item);
    }
  }
}

bool SameTrajectoryForHistory(const Trajectory& left, const Trajectory& right) {
  Json first = left;
  Json second = right;
  RemoveEvaluatedExpressionValues(first["params"]);
  RemoveEvaluatedExpressionValues(first["events"]);
  RemoveEvaluatedExpressionValues(second["params"]);
  RemoveEvaluatedExpressionValues(second["events"]);
  return first == second;
}

bool HasOnlyKeys(const Json& value,
                 std::initializer_list<std::string_view> allowedKeys) {
  if (!value.is_object() || value.empty()) {
    return false;
  }
  return std::all_of(value.get_object().begin(), value.get_object().end(),
                     [&](const auto& item) {
                       return std::find(allowedKeys.begin(), allowedKeys.end(),
                                        item.first) != allowedKeys.end();
                     });
}

std::string ReadText(const std::filesystem::path& path) {
  std::ifstream input{path, std::ios::binary};
  if (!input) {
    throw std::runtime_error("cannot open file: " + path.string());
  }
  std::string content{std::istreambuf_iterator<char>{input},
                      std::istreambuf_iterator<char>{}};
  if (input.bad()) {
    throw std::runtime_error("cannot read file: " + path.string());
  }
  return content;
}

std::string Lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](char character) {
    return static_cast<char>(
        std::tolower(static_cast<unsigned char>(character)));
  });
  return value;
}

std::filesystem::path NormalizeProjectPath(std::string_view value) {
  if (value.empty()) {
    throw std::invalid_argument("project path is required");
  }
  auto path = std::filesystem::absolute(std::filesystem::path{value})
                  .lexically_normal();
  if (Lower(path.extension().string()) != ".chor") {
    throw std::invalid_argument("project path must name a .chor file");
  }
  return path;
}

std::string NewUuid() {
  std::array<std::uint8_t, 16> bytes{};
  std::random_device random;
  for (auto& byte : bytes) {
    byte = static_cast<std::uint8_t>(random());
  }
  bytes[6] = static_cast<std::uint8_t>((bytes[6] & 0x0f) | 0x40);
  bytes[8] = static_cast<std::uint8_t>((bytes[8] & 0x3f) | 0x80);
  constexpr char digits[] = "0123456789abcdef";
  std::string result;
  result.reserve(36);
  for (std::size_t index = 0; index < bytes.size(); ++index) {
    if (index == 4 || index == 6 || index == 8 || index == 10) {
      result.push_back('-');
    }
    result.push_back(digits[bytes[index] >> 4]);
    result.push_back(digits[bytes[index] & 0x0f]);
  }
  return result;
}

std::optional<std::uint64_t> RevisionFromTag(std::string_view tag) {
  constexpr std::string_view prefix = "\"revision-";
  if (!tag.starts_with(prefix) || tag.size() <= prefix.size() ||
      tag.back() != '"') {
    return std::nullopt;
  }
  tag.remove_prefix(prefix.size());
  tag.remove_suffix(1);
  std::uint64_t revision = 0;
  const auto [end, error] =
      std::from_chars(tag.data(), tag.data() + tag.size(), revision);
  if (error != std::errc{} || end != tag.data() + tag.size()) {
    return std::nullopt;
  }
  return revision;
}

std::string QueryValue(std::string_view target, std::string_view name) {
  auto query = target.find('?');
  if (query == std::string_view::npos) {
    return {};
  }
  target.remove_prefix(query + 1);
  while (!target.empty()) {
    auto next = target.find('&');
    auto item = target.substr(0, next);
    auto equals = item.find('=');
    if (equals != std::string_view::npos && item.substr(0, equals) == name) {
      return std::string{item.substr(equals + 1)};
    }
    if (next == std::string_view::npos) {
      break;
    }
    target.remove_prefix(next + 1);
  }
  return {};
}

Json ErrorBody(const ApiResponse& response) {
  try {
    auto body = Json::parse_or_throw(response.body);
    if (body.is_object() && body.contains("code") && body.contains("message")) {
      return body;
    }
  } catch (...) {
  }
  return Json::object("code", "INTERNAL_ERROR", "message", "Operation failed");
}

}  // namespace

struct ApplicationApi::Impl : public std::enable_shared_from_this<Impl> {
  using Task = std::function<void()>;

  struct Generation {
    std::string operationId;
    std::string trajectoryId;
    std::uint64_t revision = 0;
    std::uint64_t checkedRevision = 0;
    std::shared_ptr<const Document> inputSnapshot;
    std::unique_ptr<GenerationProcess> process;
    bool cancelRequested = false;
    std::optional<Json> progress;
  };

  struct QueuedGeneration {
    std::string operationId;
    std::string projectId;
    std::string trajectoryId;
    std::uint64_t revision;
  };

  struct CachedGeneration {
    std::string requestTarget;
    ApiResponse response;
  };

  struct CachedMutation {
    std::string requestTarget;
    ApiResponse response;
  };

  struct PublishedSnapshot {
    std::uint64_t revision;
    std::string projectId;
    std::string body;
  };

  Impl(choreo::api::ApiServer& serverIn, Options optionsIn)
      : server{serverIn}, options{std::move(optionsIn)} {
    if (options.maxGenerationWorkers == 0) {
      options.maxGenerationWorkers = DefaultGenerationWorkerCount();
    }
    persistenceWorker = std::thread([this] { RunPersistenceWorker(); });
    worker = std::thread([this] { RunWorker(); });
    if (!options.initialProjectPath.empty()) {
      const auto path = options.initialProjectPath;
      auto result = std::make_shared<std::promise<ApiResponse>>();
      auto response = result->get_future();
      if (!Post([this, path, result] {
            try {
              result->set_value(OpenProject(path, false));
            } catch (...) {
              result->set_exception(std::current_exception());
            }
          })) {
        StopWorker();
        StopPersistenceWorker();
        throw std::runtime_error("application worker is stopping");
      }
      try {
        auto initialResponse = response.get();
        if (initialResponse.status < 200 || initialResponse.status >= 300) {
          throw std::runtime_error(initialResponse.body);
        }
      } catch (...) {
        StopWorker();
        StopPersistenceWorker();
        throw;
      }
    }
  }

  ~Impl() {
    StopPersistenceWorker();
    StopWorker();
  }

  template <typename Callback>
  static void WithOwner(const std::weak_ptr<Impl>& weak, Callback&& callback) {
    if (auto self = weak.lock()) {
      std::forward<Callback>(callback)(std::move(self));
    }
  }

  template <typename Callback>
  static ApiResponse WithHttpOwner(const std::weak_ptr<Impl>& weak,
                                   Callback&& callback) {
    if (auto self = weak.lock()) {
      return std::forward<Callback>(callback)(std::move(self));
    }
    return ApiError(503, "INTERNAL_ERROR", "API is stopping");
  }

  void RegisterRoutes() {
    std::weak_ptr<Impl> weak = shared_from_this();
    server.RegisterRoute("POST", "/api/v1/session/open",
                         [weak](const choreo::api::HttpRequest& request) {
                           return WithHttpOwner(
                               weak, [&request](std::shared_ptr<Impl> self) {
                                 return self->OpenSession(request);
                               });
                         });
    server.RegisterRoute("POST", "/api/v1/session/new",
                         [weak](const choreo::api::HttpRequest& request) {
                           return WithHttpOwner(
                               weak, [&request](std::shared_ptr<Impl> self) {
                                 return self->NewSession(request);
                               });
                         });
    server.RegisterRoute("POST", "/api/v1/session/close",
                         [weak](const choreo::api::HttpRequest&) {
                           return WithHttpOwner(weak,
                                                [](std::shared_ptr<Impl> self) {
                                                  return self->CloseSession();
                                                });
                         });
    server.RegisterRoute("POST", "/api/v1/session/shutdown",
                         [weak](const choreo::api::HttpRequest& request) {
                           return WithHttpOwner(
                               weak, [&request](std::shared_ptr<Impl> self) {
                                 return self->ShutdownSession(request);
                               });
                         });
    server.RegisterRoute("POST", "/api/v1/session/undo",
                         [weak](const choreo::api::HttpRequest& request) {
                           return WithHttpOwner(
                               weak, [&request](std::shared_ptr<Impl> self) {
                                 return self->HistoryAction(request, true);
                               });
                         });
    server.RegisterRoute("POST", "/api/v1/session/redo",
                         [weak](const choreo::api::HttpRequest& request) {
                           return WithHttpOwner(
                               weak, [&request](std::shared_ptr<Impl> self) {
                                 return self->HistoryAction(request, false);
                               });
                         });
    server.RegisterRoute("GET", "/api/v1/session/status",
                         [weak](const choreo::api::HttpRequest&) {
                           return WithHttpOwner(
                               weak, [](std::shared_ptr<Impl> self) {
                                 return self->SessionStatusResponse();
                               });
                         });
    server.RegisterRoute(
        "GET", "/api/v1/snapshot", [weak](const choreo::api::HttpRequest&) {
          return WithHttpOwner(weak, [](std::shared_ptr<Impl> self) {
            return self->SnapshotResponse();
          });
        });
    server.RegisterRoute("GET", "/api/v1/projects/{projectId}",
                         [weak](const choreo::api::HttpRequest& request) {
                           return WithHttpOwner(
                               weak, [&request](std::shared_ptr<Impl> self) {
                                 return self->ProjectResponse(request);
                               });
                         });
    server.RegisterRoute("PATCH", "/api/v1/projects/{projectId}",
                         [weak](const choreo::api::HttpRequest& request) {
                           return WithHttpOwner(
                               weak, [&request](std::shared_ptr<Impl> self) {
                                 return self->PatchResource(request, true);
                               });
                         });
    server.RegisterRoute(
        "PATCH", "/api/v1/projects/{projectId}/variables/{variableId}",
        [weak](const choreo::api::HttpRequest& request) {
          return WithHttpOwner(weak, [&request](std::shared_ptr<Impl> self) {
            return self->PatchVariable(request);
          });
        });
    server.RegisterRoute("POST", "/api/v1/projects/{projectId}/robot-metrics",
                         [weak](const choreo::api::HttpRequest& request) {
                           return WithHttpOwner(
                               weak, [&request](std::shared_ptr<Impl> self) {
                                 return self->RobotMetrics(request);
                               });
                         });
    server.RegisterRoute("POST", "/api/v1/projects/{projectId}/java-codegen",
                         [weak](const choreo::api::HttpRequest& request) {
                           return WithHttpOwner(
                               weak, [&request](std::shared_ptr<Impl> self) {
                                 return self->GenerateJava(request);
                               });
                         });
    server.RegisterRoute("POST", "/api/v1/projects/{projectId}/selection",
                         [weak](const choreo::api::HttpRequest& request) {
                           return WithHttpOwner(
                               weak, [&request](std::shared_ptr<Impl> self) {
                                 return self->SelectTrajectory(request);
                               });
                         });
    server.RegisterRoute("GET", "/api/v1/projects/{projectId}/trajectories",
                         [weak](const choreo::api::HttpRequest& request) {
                           return WithHttpOwner(
                               weak, [&request](std::shared_ptr<Impl> self) {
                                 return self->TrajectoriesResponse(request);
                               });
                         });
    server.RegisterRoute("POST", "/api/v1/projects/{projectId}/trajectories",
                         [weak](const choreo::api::HttpRequest& request) {
                           return WithHttpOwner(
                               weak, [&request](std::shared_ptr<Impl> self) {
                                 return self->CreateTrajectory(request);
                               });
                         });
    server.RegisterRoute(
        "GET", "/api/v1/projects/{projectId}/trajectories/{trajectoryId}",
        [weak](const choreo::api::HttpRequest& request) {
          return WithHttpOwner(weak, [&request](std::shared_ptr<Impl> self) {
            return self->TrajectoryResponse(request);
          });
        });
    server.RegisterRoute(
        "PATCH", "/api/v1/projects/{projectId}/trajectories/{trajectoryId}",
        [weak](const choreo::api::HttpRequest& request) {
          return WithHttpOwner(weak, [&request](std::shared_ptr<Impl> self) {
            return self->PatchResource(request, false);
          });
        });
    server.RegisterRoute(
        "DELETE", "/api/v1/projects/{projectId}/trajectories/{trajectoryId}",
        [weak](const choreo::api::HttpRequest& request) {
          return WithHttpOwner(weak, [&request](std::shared_ptr<Impl> self) {
            return self->DeleteTrajectory(request);
          });
        });
    struct SubresourceRoute {
      std::string_view path;
      std::string_view field;
      std::string_view itemParameter;
    };
    const std::array<SubresourceRoute, 3> subresources{{
        {"waypoints", "waypoints", "waypointId"},
        {"constraints", "constraints", "constraintId"},
        {"event-markers", "events", "eventMarkerId"},
    }};
    for (const auto& [route, field, itemParameter] : subresources) {
      const auto collectionPath =
          "/api/v1/projects/{projectId}/trajectories/{trajectoryId}/" +
          std::string{route};
      const auto fieldName = std::string{field};
      const auto itemParameterName = std::string{itemParameter};
      server.RegisterRoute(
          "GET", collectionPath,
          [weak, fieldName](const choreo::api::HttpRequest& request) {
            return WithHttpOwner(
                weak, [&request, &fieldName](std::shared_ptr<Impl> self) {
                  return self->TrajectorySubresourceResponse(request, fieldName,
                                                             std::nullopt);
                });
          });
      server.RegisterRoute(
          "POST", collectionPath,
          [weak, fieldName](const choreo::api::HttpRequest& request) {
            return WithHttpOwner(
                weak, [&request, &fieldName](std::shared_ptr<Impl> self) {
                  return self->MutateTrajectorySubresource(request, fieldName,
                                                           {}, "create");
                });
          });
      const auto itemPath = collectionPath + "/{" + itemParameterName + "}";
      server.RegisterRoute(
          "GET", itemPath,
          [weak, fieldName,
           itemParameterName](const choreo::api::HttpRequest& request) {
            return WithHttpOwner(
                weak, [&request, &fieldName,
                       &itemParameterName](std::shared_ptr<Impl> self) {
                  return self->TrajectorySubresourceResponse(
                      request, fieldName,
                      request.pathParameters.at(itemParameterName));
                });
          });
      for (const auto* action : {"patch", "delete"}) {
        const auto method =
            std::string_view{action} == "patch" ? "PATCH" : "DELETE";
        server.RegisterRoute(
            method, itemPath,
            [weak, fieldName, itemParameterName, action = std::string{action}](
                const choreo::api::HttpRequest& request) {
              return WithHttpOwner(
                  weak, [&request, &fieldName, &itemParameterName,
                         &action](std::shared_ptr<Impl> self) {
                    return self->MutateTrajectorySubresource(
                        request, fieldName, itemParameterName, action);
                  });
            });
      }
    }
    server.RegisterRoute("POST", "/api/v1/session/save",
                         [weak](const choreo::api::HttpRequest& request) {
                           return WithHttpOwner(
                               weak, [&request](std::shared_ptr<Impl> self) {
                                 return self->SaveSession(request);
                               });
                         });
    server.RegisterRoute(
        "POST",
        "/api/v1/projects/{projectId}/trajectories/{trajectoryId}/generations",
        [weak](const choreo::api::HttpRequest& request) {
          return WithHttpOwner(weak, [&request](std::shared_ptr<Impl> self) {
            return self->StartGeneration(request);
          });
        });
    server.RegisterRoute(
        "DELETE",
        "/api/v1/projects/{projectId}/trajectories/{trajectoryId}/generations/"
        "{operationId}",
        [weak](const choreo::api::HttpRequest& request) {
          return WithHttpOwner(weak, [&request](std::shared_ptr<Impl> self) {
            return self->CancelGeneration(request);
          });
        });
    server.RegisterWebSocketRoute("/api/v1/events", {});
    server.RegisterWebSocketRoute(
        "/api/v1/generator-progress",
        choreo::api::WebSocketCallbacks{
            [weak](choreo::api::WebSocketId connection,
                   std::string_view target) {
              WithOwner(weak, [connection, target](std::shared_ptr<Impl> self) {
                auto operationId = QueryValue(target, "operationId");
                self->Post(
                    [self, connection, operationId = std::move(operationId)] {
                      if (!operationId.empty() &&
                          self->generations.contains(operationId)) {
                        self->progressConnections[connection] = operationId;
                      }
                    });
              });
            },
            [weak](choreo::api::WebSocketId connection,
                   std::string_view message) {
              WithOwner(weak, [connection, copied = std::string{message}](
                                  std::shared_ptr<Impl> self) mutable {
                self->Post([self, connection, copied = std::move(copied)] {
                  self->ForwardGeneratorMessage(connection, copied);
                });
              });
            },
            [weak](choreo::api::WebSocketId connection, std::uint16_t,
                   std::string_view) {
              WithOwner(weak, [connection](std::shared_ptr<Impl> self) {
                self->Post([self, connection] {
                  self->progressConnections.erase(connection);
                });
              });
            }});
  }

  bool Post(Task task) {
    {
      std::scoped_lock lock{queueMutex};
      if (stopping) {
        return false;
      }
      tasks.emplace_back(std::move(task));
    }
    queueCondition.notify_one();
    return true;
  }

  bool IsTrajectoryRunning(const std::string& trajectoryId) const {
    return std::any_of(generations.begin(), generations.end(),
                       [&](const auto& entry) {
                         return entry.second.trajectoryId == trajectoryId &&
                                entry.second.process != nullptr;
                       });
  }

  bool PostPersistence(Task task) {
    {
      std::scoped_lock lock{persistenceQueueMutex};
      if (persistenceStopping) {
        return false;
      }
      persistenceTasks.emplace_back(std::move(task));
    }
    persistenceQueueCondition.notify_one();
    return true;
  }

  void StopPersistenceWorker() {
    {
      std::scoped_lock lock{persistenceQueueMutex};
      persistenceStopping = true;
    }
    persistenceQueueCondition.notify_all();
    if (persistenceWorker.joinable()) {
      persistenceWorker.join();
    }
  }

  void FlushPersistence() {
    auto flushed = std::make_shared<std::promise<void>>();
    auto completion = flushed->get_future();
    if (PostPersistence([flushed] { flushed->set_value(); })) {
      completion.wait();
    }
  }

  void RunPersistenceWorker() {
    while (true) {
      Task task;
      {
        std::unique_lock lock{persistenceQueueMutex};
        persistenceQueueCondition.wait(lock, [&] {
          return persistenceStopping || !persistenceTasks.empty();
        });
        if (!persistenceTasks.empty()) {
          task = std::move(persistenceTasks.front());
          persistenceTasks.pop_front();
        } else if (persistenceStopping) {
          break;
        }
      }
      if (task) {
        try {
          task();
        } catch (...) {
        }
      }
    }
  }

  void StopWorker() {
    {
      std::scoped_lock lock{queueMutex};
      stopping = true;
    }
    queueCondition.notify_all();
    if (worker.joinable()) {
      worker.join();
    }
  }

  void EmitSessionOperation(
      std::string_view operationId, std::string_view operation,
      std::string_view status, std::string_view message,
      std::optional<std::uint64_t> revision = std::nullopt,
      std::optional<Json> error = std::nullopt) {
    Json event = Json::object("type", "session.operation", "operationId",
                              operationId, "operation", operation, "status",
                              status, "message", message);
    if (revision) {
      event["revision"] = *revision;
    }
    if (error) {
      event["error"] = std::move(*error);
    }
    server.BroadcastText("/api/v1/events", event.to_string());
  }

  template <typename Work>
  void QueueSessionOperation(std::string operationId, std::string operation,
                             Work work) {
    const auto fallbackOperationId = operationId;
    const auto fallbackOperation = operation;
    auto self = shared_from_this();
    auto task = [self, operationId = std::move(operationId),
                 operation = std::move(operation),
                 work = std::move(work)]() mutable {
      try {
        auto response = work();
        const auto revision =
            self->store ? std::optional{self->store->Revision()} : std::nullopt;
        if (response.status < 400) {
          self->EmitSessionOperation(operationId, operation, "succeeded",
                                     "Operation completed", revision);
          return;
        }
        self->EmitSessionOperation(operationId, operation, "failed",
                                   "Operation failed", revision,
                                   ErrorBody(response));
      } catch (const std::invalid_argument& exception) {
        self->EmitSessionOperation(
            operationId, operation, "failed", "Operation failed",
            self->store ? std::optional{self->store->Revision()} : std::nullopt,
            Json::object("code", "VALIDATION_ERROR", "message",
                         exception.what()));
      } catch (const std::exception& exception) {
        self->EmitSessionOperation(
            operationId, operation, "failed", "Operation failed",
            self->store ? std::optional{self->store->Revision()} : std::nullopt,
            Json::object("code", "INTERNAL_ERROR", "message",
                         exception.what()));
      } catch (...) {
        self->EmitSessionOperation(
            operationId, operation, "failed", "Operation failed",
            self->store ? std::optional{self->store->Revision()} : std::nullopt,
            Json::object("code", "INTERNAL_ERROR", "message",
                         "Unknown operation failure"));
      }
    };
    if (!Post(std::move(task))) {
      EmitSessionOperation(
          fallbackOperationId, fallbackOperation, "failed", "API is stopping",
          std::nullopt,
          Json::object("code", "INTERNAL_ERROR", "message", "API is stopping"));
    }
  }

  ApiResponse OpenSession(const choreo::api::HttpRequest& request) {
    std::string source;
    std::optional<std::filesystem::path> projectPath;
    try {
      auto body = Json::parse_or_throw(request.body);
      if (!body.is_object()) {
        throw std::invalid_argument("request body must be an object");
      }
      source = body.at("source").get_string();
      if (source == "path") {
        projectPath = NormalizeProjectPath(body.at("path").get_string());
      } else if (source != "picker") {
        throw std::invalid_argument("source must be picker or path");
      }
    } catch (const std::exception& error) {
      return ApiError(400, "VALIDATION_ERROR", error.what());
    }
    if (source == "picker" && !options.promptForProjectPath) {
      return ApiError(501, "PICKER_UNAVAILABLE",
                      "No project file picker is configured");
    }

    const auto operationId = NewUuid();
    EmitSessionOperation(operationId, "open", "running",
                         source == "picker" ? "Waiting for project selection"
                                            : "Opening project");
    if (projectPath) {
      auto self = shared_from_this();
      QueueSessionOperation(operationId, "open",
                            [self, path = std::move(*projectPath)] {
                              return self->OpenProject(path);
                            });
      return OperationAccepted(operationId, "open");
    }

    auto weak = weak_from_this();
    auto callbackUsed = std::make_shared<std::atomic_bool>(false);
    try {
      // The injected picker must schedule UI work and return promptly.
      options.promptForProjectPath(
          [weak, operationId,
           callbackUsed](std::optional<std::filesystem::path> path) mutable {
            if (callbackUsed->exchange(true)) {
              return;
            }
            if (!path) {
              WithOwner(weak, [operationId](std::shared_ptr<Impl> self) {
                self->EmitSessionOperation(operationId, "open", "cancelled",
                                           "Project selection cancelled");
              });
              return;
            }
            WithOwner(weak, [operationId, path = std::move(*path)](
                                std::shared_ptr<Impl> self) mutable {
              self->QueueSessionOperation(
                  operationId, "open", [self, path = std::move(path)] {
                    return self->OpenProject(
                        NormalizeProjectPath(path.string()));
                  });
            });
          });
    } catch (const std::exception& error) {
      if (!callbackUsed->exchange(true)) {
        EmitSessionOperation(
            operationId, "open", "failed", "Could not open project picker",
            std::nullopt,
            Json::object("code", "INTERNAL_ERROR", "message", error.what()));
      }
    }
    return OperationAccepted(operationId, "open");
  }

  ApiResponse OpenProject(const std::filesystem::path& projectPath,
                          bool notify = true) {
    FlushPersistence();
    auto files = DiscoverFiles(projectPath);
    auto document = ReadDocument(files);
    if (auto failure = PersistActiveSession()) {
      return *failure;
    }
    StopGenerations();
    auto replacement = std::make_unique<DocumentStore>(std::move(document));
    pendingDocument.reset();
    replacement->ReloadFiles(files);
    store = std::move(replacement);
    ++sessionGeneration;
    knownCodegenRoots.clear();
    documentFiles = std::move(files);
    archivedTrajectoryNames.clear();
    incompleteSaveFiles.clear();
    hasProjectPath.store(true, std::memory_order_release);
    PublishSnapshot(notify);
    return JsonResponse(200, Json::object("status", "opened"));
  }

  ApiResponse NewSession(const choreo::api::HttpRequest& request) {
    const auto operationId = NewUuid();
    const auto body = request.body;
    EmitSessionOperation(operationId, "new", "running",
                         "Creating project session");
    auto self = shared_from_this();
    QueueSessionOperation(operationId, "new", [self, body] {
      auto requestBody = Json::parse_or_throw(body);
      if (!requestBody.is_object()) {
        throw std::invalid_argument("request body must be an object");
      }
      std::optional<std::filesystem::path> path;
      if (requestBody.contains("projectPath")) {
        path = NormalizeProjectPath(requestBody.at("projectPath").get_string());
      }
      auto project = requestBody.at("project").get<Project>();
      if (auto failure = self->PersistActiveSession()) {
        return *failure;
      }
      self->StopGenerations();
      Document document;
      document.project = std::move(project);
      auto replacement = std::make_unique<DocumentStore>(std::move(document));
      self->pendingDocument.reset();
      DocumentFiles files;
      files.project = path.value_or(std::filesystem::path{});
      self->store = std::move(replacement);
      ++self->sessionGeneration;
      self->knownCodegenRoots.clear();
      self->documentFiles = std::move(files);
      self->archivedTrajectoryNames.clear();
      self->incompleteSaveFiles.clear();
      self->hasProjectPath.store(path.has_value(), std::memory_order_release);
      self->PublishSnapshot();
      return JsonResponse(201, Json::object("created", true));
    });
    return OperationAccepted(operationId, "new");
  }

  ApiResponse CloseSession() {
    const auto operationId = NewUuid();
    EmitSessionOperation(operationId, "close", "running", "Closing session");
    auto self = shared_from_this();
    QueueSessionOperation(operationId, "close", [self] {
      self->StopGenerations();
      if (auto failure = self->PersistActiveSession()) {
        return *failure;
      }
      self->ClearSession();
      return JsonResponse(200, Json::object("closed", true));
    });
    return OperationAccepted(operationId, "close");
  }

  void ClearSession() {
    store.reset();
    pendingDocument.reset();
    pendingShutdownPicker.reset();
    preparedShutdownRevision.reset();
    preparedShutdownProject.reset();
    ++sessionGeneration;
    knownCodegenRoots.clear();
    documentFiles = {};
    archivedTrajectoryNames.clear();
    incompleteSaveFiles.clear();
    hasProjectPath.store(false, std::memory_order_release);
    PublishSnapshot();
  }

  ApiResponse ShutdownSession(const choreo::api::HttpRequest& request) {
    bool discard = false;
    bool requestSavePath = false;
    bool prepare = false;
    bool finish = false;
    std::optional<std::string> resumeOperationId;
    std::optional<std::filesystem::path> projectPath;
    try {
      if (!request.body.empty()) {
        const auto body = Json::parse_or_throw(request.body);
        if (!body.is_object() ||
            (body.contains("discard") && !body.at("discard").is_bool())) {
          throw std::invalid_argument("discard must be a boolean");
        }
        if (body.contains("discard")) {
          discard = body.at("discard").get_bool();
        }
        if (body.contains("requestSavePath")) {
          if (!body.at("requestSavePath").is_bool()) {
            throw std::invalid_argument("requestSavePath must be a boolean");
          }
          requestSavePath = body.at("requestSavePath").get_bool();
        }
        if (body.contains("prepare")) {
          prepare = body.at("prepare").get_bool();
        }
        if (body.contains("finish")) {
          finish = body.at("finish").get_bool();
        }
        if (body.contains("resumeOperationId")) {
          resumeOperationId = body.at("resumeOperationId").get_string();
          if (resumeOperationId->empty()) {
            throw std::invalid_argument("resumeOperationId must not be empty");
          }
        }
        if (body.contains("projectPath")) {
          projectPath =
              NormalizeProjectPath(body.at("projectPath").get_string());
        }
      }
      if ((requestSavePath && (discard || resumeOperationId || projectPath)) ||
          (projectPath && (!resumeOperationId || discard)) ||
          (resumeOperationId && !discard && !projectPath && !finish) ||
          (finish &&
           (!resumeOperationId || discard || projectPath || prepare)) ||
          (prepare && discard)) {
        throw std::invalid_argument("invalid shutdown picker arguments");
      }
    } catch (const std::exception& error) {
      return ApiError(400, "VALIDATION_ERROR", error.what());
    }

    const auto operationId = NewUuid();
    EmitSessionOperation(operationId, "shutdown", "running",
                         "Closing application");
    auto self = shared_from_this();
    if (!Post([self, operationId, discard, requestSavePath, prepare, finish,
               resumeOperationId = std::move(resumeOperationId),
               projectPath = std::move(projectPath)]() mutable {
          try {
            if (resumeOperationId &&
                (!self->pendingShutdownPicker ||
                 self->pendingShutdownPicker->first != *resumeOperationId ||
                 self->pendingShutdownPicker->second !=
                     self->sessionGeneration)) {
              self->EmitSessionOperation(
                  operationId, "shutdown", "failed", "Project changed",
                  self->store ? std::optional{self->store->Revision()}
                              : std::nullopt,
                  Json::object(
                      "code", "SESSION_CHANGED", "message",
                      "The project changed while choosing a save path"));
              return;
            }
            if (!resumeOperationId) {
              self->pendingShutdownPicker =
                  std::pair{operationId, self->sessionGeneration};
              self->preparedShutdownRevision.reset();
              self->preparedShutdownProject.reset();
            }
            self->StopGenerations();
            const auto session = self->sessionGeneration;
            auto complete = [weak = self->weak_from_this(), operationId,
                             session, prepare,
                             finish](std::optional<std::filesystem::path> path,
                                     bool discardChanges) {
              WithOwner(weak, [operationId, session, path = std::move(path),
                               discardChanges, prepare,
                               finish](std::shared_ptr<Impl> owner) mutable {
                owner->QueueSessionOperation(
                    operationId, "shutdown",
                    [owner, session, path = std::move(path), discardChanges,
                     prepare, finish] {
                      if (owner->sessionGeneration != session) {
                        return ApiError(409, "SESSION_CHANGED",
                                        "The project changed while closing");
                      }
                      owner->StopGenerations();
                      if (finish) {
                        if (!owner->store || !owner->preparedShutdownRevision ||
                            !owner->preparedShutdownProject ||
                            *owner->preparedShutdownProject !=
                                owner->documentFiles.project ||
                            *owner->preparedShutdownRevision !=
                                owner->store->Revision()) {
                          return ApiError(409, "SESSION_CHANGED",
                                          "The project changed while closing");
                        }
                        owner->ClearSession();
                        return JsonResponse(200, Json::object("closed", true));
                      }
                      if (!discardChanges && owner->store) {
                        if (path) {
                          auto response = owner->SaveSessionFiles(
                              NormalizeProjectPath(path->string()));
                          if (response.status >= 400) {
                            return response;
                          }
                        } else if (auto failure =
                                       owner->PersistActiveSession()) {
                          return *failure;
                        }
                        if (prepare) {
                          owner->preparedShutdownRevision =
                              owner->store->Revision();
                          owner->preparedShutdownProject =
                              owner->documentFiles.project;
                          return JsonResponse(200,
                                              Json::object("prepared", true));
                        }
                      }
                      owner->ClearSession();
                      return JsonResponse(200, Json::object("closed", true));
                    });
              });
            };
            if (resumeOperationId) {
              complete(std::move(projectPath), discard);
              return;
            }
            if (discard || !self->store ||
                self->hasProjectPath.load(std::memory_order_acquire)) {
              complete(std::nullopt, discard);
              return;
            }
            if (requestSavePath) {
              self->EmitSessionOperation(
                  operationId, "shutdown", "needs_save_path",
                  "Choose a project save path", self->store->Revision());
              return;
            }
            if (!self->options.promptForSavePath) {
              self->EmitSessionOperation(
                  operationId, "shutdown", "failed", "Save picker unavailable",
                  self->store->Revision(),
                  Json::object("code", "PICKER_UNAVAILABLE", "message",
                               "No project save picker is configured"));
              return;
            }
            auto callbackUsed = std::make_shared<std::atomic_bool>(false);
            try {
              self->options.promptForSavePath(
                  [complete = std::move(complete), callbackUsed](
                      std::optional<std::filesystem::path> path) mutable {
                    if (callbackUsed->exchange(true)) {
                      return;
                    }
                    const bool cancelled = !path;
                    complete(std::move(path), cancelled);
                  });
            } catch (const std::exception& error) {
              if (!callbackUsed->exchange(true)) {
                self->EmitSessionOperation(
                    operationId, "shutdown", "failed", "Save picker failed",
                    self->store->Revision(),
                    Json::object("code", "INTERNAL_ERROR", "message",
                                 error.what()));
              }
            }
          } catch (const std::exception& error) {
            self->EmitSessionOperation(
                operationId, "shutdown", "failed", "Shutdown failed",
                self->store ? std::optional{self->store->Revision()}
                            : std::nullopt,
                Json::object("code", "INTERNAL_ERROR", "message",
                             error.what()));
          } catch (...) {
            self->EmitSessionOperation(
                operationId, "shutdown", "failed", "Shutdown failed",
                self->store ? std::optional{self->store->Revision()}
                            : std::nullopt,
                Json::object("code", "INTERNAL_ERROR", "message",
                             "Unknown shutdown failure"));
          }
        })) {
      return ApiError(503, "INTERNAL_ERROR", "API is stopping");
    }
    return OperationAccepted(operationId, "shutdown");
  }

  ApiResponse SaveSession(const choreo::api::HttpRequest& request) {
    std::optional<std::filesystem::path> saveAs;
    try {
      if (!request.body.empty()) {
        auto requestBody = Json::parse_or_throw(request.body);
        if (!requestBody.is_object()) {
          throw std::invalid_argument("request body must be an object");
        }
        if (requestBody.contains("projectPath") &&
            !requestBody.at("projectPath").is_null()) {
          saveAs =
              NormalizeProjectPath(requestBody.at("projectPath").get_string());
        }
      }
    } catch (const std::exception& error) {
      return ApiError(400, "VALIDATION_ERROR", error.what());
    }

    if (!saveAs && !hasProjectPath.load(std::memory_order_acquire) &&
        !options.promptForSavePath) {
      return ApiError(501, "PICKER_UNAVAILABLE",
                      "No project save picker is configured");
    }

    const auto operationId = NewUuid();
    EmitSessionOperation(operationId, "save", "running", "Saving session");
    auto self = shared_from_this();
    if (!saveAs && !hasProjectPath.load(std::memory_order_acquire)) {
      auto weak = weak_from_this();
      options.promptForSavePath(
          [weak,
           operationId](std::optional<std::filesystem::path> path) mutable {
            if (!path) {
              WithOwner(weak, [operationId](std::shared_ptr<Impl> owner) {
                owner->EmitSessionOperation(
                    operationId, "save", "cancelled",
                    "Save location selection cancelled");
              });
              return;
            }
            WithOwner(weak, [operationId, path = std::move(*path)](
                                std::shared_ptr<Impl> owner) mutable {
              owner->QueueSessionOperation(
                  operationId, "save", [owner, path = std::move(path)] {
                    return owner->SaveSessionFiles(path);
                  });
            });
          });
      return OperationAccepted(operationId, "save");
    }

    QueueSessionOperation(operationId, "save", [self, saveAs] {
      return self->SaveSessionFiles(saveAs);
    });
    return OperationAccepted(operationId, "save");
  }

  ApiResponse SaveSessionFiles(
      const std::optional<std::filesystem::path>& saveAs) {
    FlushPersistence();
    if (!store) {
      return ApiError(409, "SESSION_NOT_OPEN", "No project is open");
    }
    auto files = documentFiles;
    if (saveAs) {
      files.project = *saveAs;
      for (auto& [id, path] : files.trajectories) {
        path = saveAs->parent_path() / path.filename();
      }
    }
    for (const auto& [id, trajectory] : store->Snapshot()->trajectories) {
      static_cast<void>(trajectory);
      if (!files.trajectories.contains(id)) {
        files.trajectories.emplace(
            id, files.project.parent_path() / (id + ".traj"));
      }
    }
    if (files.project.empty()) {
      return ApiError(422, "VALIDATION_ERROR",
                      "A project path is required for the first save");
    }
    std::set<std::string> newTrajectories;
    for (const auto& [id, path] : files.trajectories) {
      const auto original = documentFiles.trajectories.find(id);
      const auto normalized =
          std::filesystem::absolute(path).lexically_normal();
      bool owned = incompleteSaveFiles.contains(normalized) &&
                   incompleteSaveFiles.at(normalized) == id;
      if (original != documentFiles.trajectories.end()) {
        std::error_code error;
        owned =
            owned ||
            std::filesystem::absolute(original->second).lexically_normal() ==
                normalized ||
            std::filesystem::equivalent(original->second, path, error);
      }
      if (!owned) {
        newTrajectories.insert(id);
      }
    }
    if (pendingDocument) {
      auto candidate = std::move(*pendingDocument);
      pendingDocument.reset();
      if (auto failure = PersistCandidate(candidate, files, store->Revision(),
                                          true, newTrajectories)) {
        return *failure;
      }
      documentFiles = std::move(files);
      incompleteSaveFiles.clear();
      hasProjectPath.store(true, std::memory_order_release);
      PublishSnapshot();
      return JsonResponse(
          200, Json::object("saved", true, "revision", store->Revision()));
    }
    if (auto failure = PersistFiles(files, newTrajectories)) {
      return *failure;
    }
    documentFiles = std::move(files);
    incompleteSaveFiles.clear();
    hasProjectPath.store(true, std::memory_order_release);
    PublishSnapshot();
    return JsonResponse(
        200, Json::object("saved", true, "revision", store->Revision()));
  }

  std::optional<ApiResponse> PersistActiveSession() {
    FlushPersistence();
    if (!store) {
      return std::nullopt;
    }
    if (documentFiles.project.empty()) {
      if (store->Revision() == 0) {
        return std::nullopt;
      }
      return ApiError(
          422, "VALIDATION_ERROR",
          "A project path is required before replacing the session");
    }
    if (pendingDocument) {
      return PersistCandidate(*pendingDocument, documentFiles,
                              store->Revision());
    }
    bool dirty = store->IsProjectDirty();
    for (const auto& [id, path] : documentFiles.trajectories) {
      static_cast<void>(path);
      dirty = dirty || store->IsTrajectoryDirty(id);
    }
    if (!dirty && !persistenceBlocked && !pendingDocument) {
      return std::nullopt;
    }
    return PersistFiles(documentFiles);
  }

  std::optional<ApiResponse> PersistCandidate(
      Document candidate, const DocumentFiles& files,
      std::uint64_t expectedRevision, bool retainOnFailure = true,
      const std::set<std::string>& newTrajectories = {}) {
    if (store->Revision() != expectedRevision) {
      throw std::invalid_argument("document revision is stale");
    }
    candidate = evaluation::EvaluateDocument(candidate);
    SerializedDocument serialized;
    SaveResult result;
    try {
      serialized = SerializeDocument(candidate);
      result = SaveSerializedFiles(files, serialized, newTrajectories);
      RememberCreatedFiles(files, newTrajectories, result);
    } catch (const std::exception& error) {
      result.projectError = error.what();
    }
    if (!result.Success()) {
      if (retainOnFailure) {
        pendingDocument = std::move(candidate);
      }
      persistenceBlocked = true;
      std::vector<Json> details;
      if (result.projectError) {
        details.push_back(Json::object("path", files.project.string(),
                                       "message", *result.projectError));
      }
      for (const auto& [id, error] : result.trajectoryErrors) {
        details.push_back(Json::object(
            "path", files.trajectories.at(id).string(), "message", error));
      }
      return JsonResponse(
          500, Json::object("code", "SAVE_FAILED", "message",
                            "One or more files could not be saved", "details",
                            std::move(details)));
    }
    store->Commit(std::move(candidate), expectedRevision);
    store->MarkSaved(std::move(serialized), result);
    pendingDocument.reset();
    persistenceBlocked = false;
    return std::nullopt;
  }

  void RememberCreatedFiles(const DocumentFiles& files,
                            const std::set<std::string>& newTrajectories,
                            const SaveResult& result) {
    for (const auto& id : newTrajectories) {
      if (!result.trajectoryErrors.contains(id)) {
        incompleteSaveFiles.insert_or_assign(
            std::filesystem::absolute(files.trajectories.at(id))
                .lexically_normal(),
            id);
      }
    }
  }

  std::optional<ApiResponse> PersistFiles(
      const DocumentFiles& files,
      const std::set<std::string>& newTrajectories = {}) {
    const auto result = store->SaveFiles(files, newTrajectories);
    RememberCreatedFiles(files, newTrajectories, result);
    lastAppliedPersistenceSequence = ++persistenceSequence;
    if (result.Success()) {
      persistenceBlocked = false;
      return std::nullopt;
    }
    persistenceBlocked = true;
    std::vector<Json> details;
    if (result.projectError) {
      details.push_back(Json::object("path", files.project.string(), "message",
                                     *result.projectError));
    }
    for (const auto& [id, error] : result.trajectoryErrors) {
      details.push_back(Json::object("path", files.trajectories.at(id).string(),
                                     "message", error));
    }
    return JsonResponse(
        500, Json::object("code", "SAVE_FAILED", "message",
                          "One or more files could not be saved", "details",
                          std::move(details)));
  }

  void PersistFilesIfNamedAsync() {
    if (!store || !hasProjectPath.load(std::memory_order_acquire)) {
      return;
    }
    auto document = store->Snapshot();
    auto files = documentFiles;
    const auto revision = store->Revision();
    const auto projectId = document->project.uuid;
    const auto session = sessionGeneration;
    const auto sequence = ++persistenceSequence;
    auto self = shared_from_this();
    if (!PostPersistence([self, document = std::move(document),
                          files = std::move(files), revision, projectId,
                          session, sequence]() mutable {
          SerializedDocument serialized;
          SaveResult result;
          try {
            serialized = SerializeDocument(*document);
            result = SaveSerializedFiles(files, serialized);
          } catch (const std::exception& error) {
            result.projectError = error.what();
          }
          self->Post([self, serialized = std::move(serialized),
                      result = std::move(result), files = std::move(files),
                      revision, projectId, session, sequence]() mutable {
            if (!self->store || self->sessionGeneration != session ||
                sequence < self->lastAppliedPersistenceSequence) {
              return;
            }
            if (!serialized.project.empty()) {
              self->store->MarkSaved(std::move(serialized), result);
            }
            self->lastAppliedPersistenceSequence = sequence;
            self->persistenceBlocked = !result.Success();
            Json event = Json::object("type", "session.persistence",
                                      "projectId", projectId, "revision",
                                      revision, "success", result.Success());
            if (!result.Success()) {
              std::vector<Json> details;
              if (result.projectError) {
                details.push_back(Json::object("path", files.project.string(),
                                               "message",
                                               *result.projectError));
              }
              for (const auto& [id, error] : result.trajectoryErrors) {
                details.push_back(
                    Json::object("path", files.trajectories.at(id).string(),
                                 "message", error));
              }
              event["error"] =
                  Json::object("code", "SAVE_FAILED", "message",
                               "One or more files could not be saved",
                               "details", std::move(details));
            }
            self->server.BroadcastText("/api/v1/events", event.to_string());
          });
        })) {
      persistenceBlocked = true;
    }
  }

  void ArchiveTrajectoryFile(const std::string& id) {
    const auto entry = documentFiles.trajectories.find(id);
    if (entry == documentFiles.trajectories.end()) {
      throw std::runtime_error("trajectory file path is missing");
    }
    const auto source = entry->second;
    if (!std::filesystem::is_regular_file(source)) {
      throw std::runtime_error("trajectory file is missing or not a file");
    }
    archivedTrajectoryNames.insert_or_assign(id, source.filename());
    std::filesystem::path archive;
    for (int attempt = 0; attempt < 100; ++attempt) {
      archive = source.parent_path() / (".choreo-deleted-" + NewUuid());
      std::error_code error;
      if (std::filesystem::create_directory(archive, error)) {
        break;
      }
      if (error) {
        throw std::system_error(error, "cannot create trajectory archive");
      }
      archive.clear();
    }
    if (archive.empty()) {
      throw std::runtime_error("cannot allocate trajectory archive");
    }
    std::error_code error;
    std::filesystem::rename(source, archive / source.filename(), error);
    if (error) {
      std::error_code ignored;
      std::filesystem::remove(archive, ignored);
      throw std::system_error(error, "cannot archive trajectory file");
    }
    documentFiles.trajectories.erase(entry);
  }

  void RestoreTrajectoryFile(const Trajectory& trajectory) {
    const auto found = archivedTrajectoryNames.find(trajectory.uuid);
    const auto filename = found == archivedTrajectoryNames.end()
                              ? std::filesystem::path{trajectory.uuid + ".traj"}
                              : found->second;
    const auto path = documentFiles.project.parent_path() / filename;
    const auto serialized = Json{trajectory}.to_string();
    documentFiles.trajectories.emplace(trajectory.uuid, path);
    try {
      SaveNewTrajectoryFile(path, serialized);
    } catch (...) {
      documentFiles.trajectories.erase(trajectory.uuid);
      throw;
    }
  }

  bool PersistMembershipChange(const Document& current,
                               const Document& candidate) {
    std::string removed;
    std::string added;
    for (const auto& [id, trajectory] : current.trajectories) {
      const auto* next = candidate.trajectories.find(id);
      if (!next) {
        if (!removed.empty()) {
          throw std::runtime_error("history changes multiple trajectories");
        }
        removed = id;
      } else if (Json{trajectory} != Json{*next}) {
        if (current.trajectories.size() != candidate.trajectories.size()) {
          throw std::runtime_error(
              "history changes trajectory membership and contents");
        }
      }
    }
    for (const auto& [id, trajectory] : candidate.trajectories) {
      if (!current.trajectories.find(id)) {
        if (!added.empty()) {
          throw std::runtime_error("history changes multiple trajectories");
        }
        added = id;
      }
    }
    if (removed.empty() && added.empty()) {
      return false;
    }
    if ((!removed.empty() && !added.empty()) ||
        Json{current.project} != Json{candidate.project}) {
      throw std::runtime_error("history changes multiple document files");
    }
    FlushPersistence();
    lastAppliedPersistenceSequence = ++persistenceSequence;
    if (!removed.empty()) {
      ArchiveTrajectoryFile(removed);
    } else {
      RestoreTrajectoryFile(candidate.trajectories.at(added));
    }
    return true;
  }

  ApiResponse DeleteTrajectory(const choreo::api::HttpRequest& request) {
    const auto expectedRevision = RevisionFromTag(request.Header("if-match"));
    const auto idempotencyKey = std::string{request.Header("idempotency-key")};
    if (!expectedRevision || idempotencyKey.empty()) {
      return ApiError(400, "VALIDATION_ERROR",
                      "If-Match and Idempotency-Key are required");
    }
    const auto projectId = request.pathParameters.at("projectId");
    const auto trajectoryId = request.pathParameters.at("trajectoryId");
    const auto fingerprint = "delete-trajectory/" + request.path + "/" +
                             std::to_string(*expectedRevision);
    auto self = shared_from_this();
    auto result = std::make_shared<std::promise<ApiResponse>>();
    auto response = result->get_future();
    if (!Post([self, expectedRevision = *expectedRevision, idempotencyKey,
               fingerprint, projectId, trajectoryId, result] {
          try {
            const auto cached = self->idempotentMutations.find(idempotencyKey);
            if (cached != self->idempotentMutations.end()) {
              if (cached->second.requestTarget != fingerprint) {
                result->set_value(
                    ApiError(409, "IDEMPOTENCY_KEY_REUSE",
                             "Idempotency key was reused for another request"));
              } else {
                result->set_value(cached->second.response);
              }
              return;
            }
            if (!self->store) {
              result->set_value(
                  ApiError(409, "SESSION_NOT_OPEN", "No project is open"));
              return;
            }
            if (self->persistenceBlocked) {
              result->set_value(ApiError(
                  409, "SAVE_FAILED",
                  "Save the active session before changing the document"));
              return;
            }
            const auto current = self->store->Snapshot();
            if (current->project.uuid != projectId ||
                !current->trajectories.find(trajectoryId)) {
              result->set_value(ApiError(404, "RESOURCE_NOT_FOUND",
                                         "Trajectory was not found"));
              return;
            }
            if (self->store->Revision() != expectedRevision) {
              result->set_value(JsonResponse(
                  409,
                  Json::object("code", "REVISION_CONFLICT", "message",
                               "Document revision is stale", "currentRevision",
                               self->store->Revision())));
              return;
            }
            if (self->IsTrajectoryRunning(trajectoryId)) {
              result->set_value(
                  ApiError(423, "TRAJECTORY_LOCKED",
                           "The trajectory cannot be edited while generating"));
              return;
            }
            auto candidate = *current;
            candidate.trajectories = candidate.trajectories.erase(trajectoryId);
            candidate = evaluation::EvaluateDocument(candidate);
            if (self->hasProjectPath.load(std::memory_order_acquire)) {
              if (auto failure = self->PersistActiveSession()) {
                self->PublishSnapshot();
                result->set_value(std::move(*failure));
                return;
              }
              self->PersistMembershipChange(*current, candidate);
            }
            self->store->Commit(std::move(candidate), expectedRevision);
            if (self->hasProjectPath.load(std::memory_order_acquire)) {
              self->store->MarkSaved(self->store->Serialize(), SaveResult{});
            }
            self->PublishSnapshot(true, idempotencyKey);
            ApiResponse mutation{
                200,
                "application/json",
                Json::object("requestId", idempotencyKey, "revision",
                             self->store->Revision())
                    .to_string(),
                {}};
            mutation.headers.emplace(
                "ETag",
                "\"revision-" + std::to_string(self->store->Revision()) + "\"");
            self->idempotentMutations.emplace(
                idempotencyKey, CachedMutation{fingerprint, mutation});
            result->set_value(std::move(mutation));
          } catch (const std::exception& error) {
            result->set_value(ApiError(500, "SAVE_FAILED", error.what()));
          } catch (...) {
            result->set_value(
                ApiError(500, "INTERNAL_ERROR", "Trajectory deletion failed"));
          }
        })) {
      return ApiError(503, "INTERNAL_ERROR", "API is stopping");
    }
    return response.get();
  }

  ApiResponse CreateTrajectory(const choreo::api::HttpRequest& request) {
    const auto expectedRevision = RevisionFromTag(request.Header("if-match"));
    const auto idempotencyKey = std::string{request.Header("idempotency-key")};
    const auto contentType = Lower(std::string{request.Header("content-type")});
    if (!expectedRevision || idempotencyKey.empty() ||
        !(contentType == "application/json" ||
          contentType.starts_with("application/json;"))) {
      return ApiError(
          400, "VALIDATION_ERROR",
          "If-Match, Idempotency-Key, and application/json are required");
    }

    const auto projectId = request.pathParameters.at("projectId");
    const auto fingerprint = "create-trajectory/" + request.path + "/" +
                             std::to_string(*expectedRevision) + "/" +
                             request.body;
    const auto body = request.body;
    auto self = shared_from_this();
    auto result = std::make_shared<std::promise<ApiResponse>>();
    auto response = result->get_future();
    if (!Post([self, expectedRevision = *expectedRevision, idempotencyKey,
               fingerprint, projectId, body, result] {
          try {
            const auto cached = self->idempotentMutations.find(idempotencyKey);
            if (cached != self->idempotentMutations.end()) {
              if (cached->second.requestTarget != fingerprint) {
                result->set_value(
                    ApiError(409, "IDEMPOTENCY_KEY_REUSE",
                             "Idempotency key was reused for another request"));
              } else {
                result->set_value(cached->second.response);
              }
              return;
            }
            if (!self->store) {
              result->set_value(
                  ApiError(409, "SESSION_NOT_OPEN", "No project is open"));
              return;
            }
            if (self->persistenceBlocked) {
              result->set_value(ApiError(
                  409, "SAVE_FAILED",
                  "Save the active session before changing the document"));
              return;
            }
            const auto snapshot = self->store->Snapshot();
            if (snapshot->project.uuid != projectId) {
              result->set_value(
                  ApiError(404, "RESOURCE_NOT_FOUND", "Project was not found"));
              return;
            }
            if (self->store->Revision() != expectedRevision) {
              result->set_value(JsonResponse(
                  409,
                  Json::object("code", "REVISION_CONFLICT", "message",
                               "Document revision is stale", "currentRevision",
                               self->store->Revision())));
              return;
            }

            Trajectory trajectory;
            try {
              trajectory = Json::parse_or_throw(body).get<Trajectory>();
            } catch (const std::exception& error) {
              result->set_value(
                  ApiError(400, "VALIDATION_ERROR", error.what()));
              return;
            }
            const auto trajectoryId = trajectory.uuid;
            if (trajectoryId.empty() ||
                snapshot->trajectories.find(trajectoryId)) {
              result->set_value(
                  ApiError(409, "RESOURCE_EXISTS",
                           "A trajectory with that UUID already exists"));
              return;
            }

            auto candidate = *snapshot;
            candidate.trajectories =
                candidate.trajectories.set(trajectoryId, std::move(trajectory));
            candidate = evaluation::EvaluateDocument(candidate);
            if (self->hasProjectPath.load(std::memory_order_acquire)) {
              if (auto failure = self->PersistActiveSession()) {
                self->PublishSnapshot();
                result->set_value(std::move(*failure));
                return;
              }
              self->PersistMembershipChange(*snapshot, candidate);
            }
            self->store->Commit(std::move(candidate), expectedRevision);
            if (self->hasProjectPath.load(std::memory_order_acquire)) {
              self->store->MarkSaved(self->store->Serialize(), SaveResult{});
            }
            self->PublishSnapshot(true, idempotencyKey);

            ApiResponse mutation{
                201,
                "application/json",
                Json::object(
                    "requestId", idempotencyKey, "revision",
                    self->store->Revision(), "resource",
                    Json::object("type", "trajectory", "id", trajectoryId))
                    .to_string(),
                {}};
            mutation.headers.emplace(
                "ETag",
                "\"revision-" + std::to_string(self->store->Revision()) + "\"");
            self->idempotentMutations.emplace(
                idempotencyKey, CachedMutation{fingerprint, mutation});
            result->set_value(std::move(mutation));
          } catch (const std::system_error& error) {
            result->set_value(ApiError(500, "SAVE_FAILED", error.what()));
          } catch (const std::exception& error) {
            result->set_value(ApiError(422, "VALIDATION_ERROR", error.what()));
          } catch (...) {
            result->set_value(
                ApiError(500, "INTERNAL_ERROR", "Trajectory creation failed"));
          }
        })) {
      return ApiError(503, "INTERNAL_ERROR", "API is stopping");
    }
    return response.get();
  }

  ApiResponse PatchResource(const choreo::api::HttpRequest& request,
                            bool projectResource) {
    const auto expectedRevision = RevisionFromTag(request.Header("if-match"));
    const auto idempotencyKey = std::string{request.Header("idempotency-key")};
    const auto contentType = Lower(std::string{request.Header("content-type")});
    constexpr std::string_view mergePatchContentType =
        "application/merge-patch+json";
    if (!expectedRevision || idempotencyKey.empty() ||
        !(contentType == mergePatchContentType ||
          contentType.starts_with(std::string{mergePatchContentType} + ";"))) {
      return ApiError(
          400, "VALIDATION_ERROR",
          "If-Match, Idempotency-Key, and merge-patch JSON are required");
    }

    const auto projectId = request.pathParameters.at("projectId");
    const auto trajectoryId = projectResource
                                  ? std::string{}
                                  : request.pathParameters.at("trajectoryId");
    const auto operation = projectResource ? std::string{"patch-project"}
                                           : std::string{"patch-trajectory"};
    const auto fingerprint = operation + "/" + request.path + "/" +
                             std::to_string(*expectedRevision) + "/" +
                             request.body;
    std::string body = request.body;
    auto self = shared_from_this();
    auto result = std::make_shared<std::promise<ApiResponse>>();
    auto response = result->get_future();
    if (!Post([self, expectedRevision = *expectedRevision, idempotencyKey,
               fingerprint, projectId, trajectoryId, projectResource,
               body = std::move(body), result] {
          try {
            const auto cached = self->idempotentMutations.find(idempotencyKey);
            if (cached != self->idempotentMutations.end()) {
              if (cached->second.requestTarget != fingerprint) {
                result->set_value(
                    ApiError(409, "IDEMPOTENCY_KEY_REUSE",
                             "Idempotency key was reused for another request"));
              } else {
                result->set_value(cached->second.response);
              }
              return;
            }

            if (!self->store) {
              result->set_value(
                  ApiError(409, "SESSION_NOT_OPEN", "No project is open"));
              return;
            }
            if (self->persistenceBlocked) {
              result->set_value(ApiError(
                  409, "SAVE_FAILED",
                  "Save the active session before changing the document"));
              return;
            }
            const auto snapshot = self->store->Snapshot();
            if (snapshot->project.uuid != projectId) {
              result->set_value(
                  ApiError(404, "RESOURCE_NOT_FOUND", "Project was not found"));
              return;
            }
            if (self->store->Revision() != expectedRevision) {
              result->set_value(JsonResponse(
                  409,
                  Json::object("code", "REVISION_CONFLICT", "message",
                               "Document revision is stale", "currentRevision",
                               self->store->Revision())));
              return;
            }

            Json patch;
            try {
              patch = Json::parse_or_throw(body);
            } catch (const std::exception& error) {
              result->set_value(
                  ApiError(400, "VALIDATION_ERROR", error.what()));
              return;
            }

            Document candidate = *snapshot;
            if (projectResource) {
              if (!HasOnlyKeys(patch, {"name", "type", "variables", "config",
                                       "codegen"})) {
                result->set_value(ApiError(
                    400, "VALIDATION_ERROR",
                    "Project patch must contain editable project fields"));
                return;
              }
              Json updated = snapshot->project;
              ApplyMergePatch(updated, patch);
              candidate.project = updated.get<Project>();
            } else {
              const auto* original = snapshot->trajectories.find(trajectoryId);
              if (!original) {
                result->set_value(ApiError(404, "RESOURCE_NOT_FOUND",
                                           "Trajectory was not found"));
                return;
              }
              if (self->IsTrajectoryRunning(trajectoryId)) {
                result->set_value(ApiError(
                    423, "TRAJECTORY_LOCKED",
                    "The trajectory cannot be edited while generating"));
                return;
              }
              if (!HasOnlyKeys(patch, {"name", "params", "events"})) {
                result->set_value(ApiError(400, "VALIDATION_ERROR",
                                           "Trajectory patch must contain "
                                           "editable trajectory fields"));
                return;
              }
              Json updated = *original;
              ApplyMergePatch(updated, patch);
              auto trajectory = updated.get<Trajectory>();
              if (trajectory.uuid != trajectoryId) {
                result->set_value(
                    ApiError(400, "VALIDATION_ERROR",
                             "Trajectory UUID cannot be changed"));
                return;
              }
              candidate.trajectories = candidate.trajectories.set(
                  trajectoryId, std::move(trajectory));
            }

            const auto previousRevision = self->store->Revision();
            if (self->hasProjectPath.load(std::memory_order_acquire)) {
              if (auto failure = self->PersistCandidate(
                      candidate, self->documentFiles, expectedRevision)) {
                self->PublishSnapshot(true, idempotencyKey);
                result->set_value(std::move(*failure));
                return;
              }
            } else {
              self->store->Commit(std::move(candidate), expectedRevision);
            }
            self->PublishSnapshot(true, idempotencyKey);

            ApiResponse mutation{
                200,
                "application/json",
                Json::object("requestId", idempotencyKey, "revision",
                             self->store->Revision())
                    .to_string(),
                {}};
            mutation.headers.emplace(
                "ETag",
                "\"revision-" + std::to_string(self->store->Revision()) + "\"");
            self->idempotentMutations.emplace(
                idempotencyKey, CachedMutation{fingerprint, mutation});
            result->set_value(std::move(mutation));
          } catch (const std::exception& error) {
            result->set_value(ApiError(422, "VALIDATION_ERROR", error.what()));
          } catch (...) {
            result->set_value(
                ApiError(500, "INTERNAL_ERROR", "Document update failed"));
          }
        })) {
      return ApiError(503, "INTERNAL_ERROR", "API is stopping");
    }
    return response.get();
  }

  ApiResponse PatchVariable(const choreo::api::HttpRequest& request) {
    const auto expectedRevision = RevisionFromTag(request.Header("if-match"));
    const auto idempotencyKey = std::string{request.Header("idempotency-key")};
    const auto contentType = Lower(std::string{request.Header("content-type")});
    constexpr std::string_view mergePatchContentType =
        "application/merge-patch+json";
    if (!expectedRevision || idempotencyKey.empty() ||
        !(contentType == mergePatchContentType ||
          contentType.starts_with(std::string{mergePatchContentType} + ";"))) {
      return ApiError(
          400, "VALIDATION_ERROR",
          "If-Match, Idempotency-Key, and merge-patch JSON are required");
    }

    const auto projectId = request.pathParameters.at("projectId");
    const auto variableId = request.pathParameters.at("variableId");
    const auto fingerprint = "patch-variable/" + request.path + "/" +
                             std::to_string(*expectedRevision) + "/" +
                             request.body;
    const auto body = request.body;
    auto self = shared_from_this();
    auto result = std::make_shared<std::promise<ApiResponse>>();
    auto response = result->get_future();
    if (!Post([self, expectedRevision = *expectedRevision, idempotencyKey,
               fingerprint, projectId, variableId, body, result] {
          try {
            const auto cached = self->idempotentMutations.find(idempotencyKey);
            if (cached != self->idempotentMutations.end()) {
              if (cached->second.requestTarget != fingerprint) {
                result->set_value(
                    ApiError(409, "IDEMPOTENCY_KEY_REUSE",
                             "Idempotency key was reused for another request"));
              } else {
                result->set_value(cached->second.response);
              }
              return;
            }
            if (!self->store) {
              result->set_value(
                  ApiError(409, "SESSION_NOT_OPEN", "No project is open"));
              return;
            }
            if (self->persistenceBlocked) {
              result->set_value(ApiError(
                  409, "SAVE_FAILED",
                  "Save the active session before changing the document"));
              return;
            }
            const auto snapshot = self->store->Snapshot();
            if (snapshot->project.uuid != projectId) {
              result->set_value(
                  ApiError(404, "RESOURCE_NOT_FOUND", "Project was not found"));
              return;
            }
            if (self->store->Revision() != expectedRevision) {
              result->set_value(JsonResponse(
                  409,
                  Json::object("code", "REVISION_CONFLICT", "message",
                               "Document revision is stale", "currentRevision",
                               self->store->Revision())));
              return;
            }
            if (!snapshot->project.variables.contains(variableId)) {
              result->set_value(ApiError(404, "RESOURCE_NOT_FOUND",
                                         "Variable was not found"));
              return;
            }

            Json patch;
            std::optional<std::string> name;
            std::optional<std::string> expression;
            try {
              patch = Json::parse_or_throw(body);
              if (!HasOnlyKeys(patch, {"name", "expression"})) {
                result->set_value(
                    ApiError(400, "VALIDATION_ERROR",
                             "Variable patch must contain name or expression"));
                return;
              }
              if (patch.contains("name")) {
                name = patch.at("name").get_string();
              }
              if (patch.contains("expression")) {
                expression = patch.at("expression").get_string();
              }
            } catch (const std::exception& error) {
              result->set_value(
                  ApiError(400, "VALIDATION_ERROR", error.what()));
              return;
            }

            const auto previousRevision = self->store->Revision();
            Document candidate = *snapshot;
            auto target = candidate.project.variables.find(variableId);
            if (target == candidate.project.variables.end()) {
              result->set_value(ApiError(404, "RESOURCE_NOT_FOUND",
                                         "Variable was not found"));
              return;
            }
            if (name) {
              if (*name != target->second.name) {
                candidate =
                    evaluation::RenameVariable(candidate, variableId, *name);
              }
            }
            if (expression) {
              candidate.project.variables.at(variableId).expression =
                  *expression;
            }
            candidate = evaluation::EvaluateDocument(candidate);
            if (self->hasProjectPath.load(std::memory_order_acquire)) {
              if (auto failure = self->PersistCandidate(
                      candidate, self->documentFiles, previousRevision)) {
                self->PublishSnapshot(true, idempotencyKey);
                result->set_value(std::move(*failure));
                return;
              }
            } else {
              self->store->Commit(std::move(candidate), previousRevision);
            }
            self->PublishSnapshot(true, idempotencyKey);
            ApiResponse mutation{
                200,
                "application/json",
                Json::object("requestId", idempotencyKey, "revision",
                             self->store->Revision())
                    .to_string(),
                {}};
            mutation.headers.emplace(
                "ETag",
                "\"revision-" + std::to_string(self->store->Revision()) + "\"");
            self->idempotentMutations.emplace(
                idempotencyKey, CachedMutation{fingerprint, mutation});
            result->set_value(std::move(mutation));
          } catch (const std::exception& error) {
            result->set_value(ApiError(422, "VALIDATION_ERROR", error.what()));
          } catch (...) {
            result->set_value(
                ApiError(500, "INTERNAL_ERROR", "Variable update failed"));
          }
        })) {
      return ApiError(503, "INTERNAL_ERROR", "API is stopping");
    }
    return response.get();
  }

  ApiResponse RobotMetrics(const choreo::api::HttpRequest& request) const {
    try {
      const auto published = publishedSnapshot.load();
      if (!published) {
        return ApiError(409, "SESSION_NOT_OPEN", "No project is open");
      }
      if (published->projectId != request.pathParameters.at("projectId")) {
        return ApiError(404, "RESOURCE_NOT_FOUND", "Project was not found");
      }
      const auto body = Json::parse_or_throw(request.body);
      if (!HasOnlyKeys(body, {"type", "config"}) || !body.contains("type") ||
          !body.contains("config")) {
        return ApiError(400, "VALIDATION_ERROR",
                        "A drive type and robot configuration are required");
      }
      auto projectJson = Json::parse_or_throw(published->body).at("project");
      projectJson["type"] = body.at("type");
      projectJson["config"] = body.at("config");
      const auto metrics =
          evaluation::EvaluateRobotMetrics(projectJson.get<Project>());
      return JsonResponse(
          200,
          Json::object("tractionAcceleration", metrics.tractionAcceleration,
                       "motorAcceleration", metrics.motorAcceleration,
                       "floorSpeed", metrics.floorSpeed, "floorAcceleration",
                       metrics.floorAcceleration, "angularSpeed",
                       metrics.angularSpeed, "angularAcceleration",
                       metrics.angularAcceleration));
    } catch (const std::exception& error) {
      return ApiError(422, "VALIDATION_ERROR", error.what());
    }
  }

  ApiResponse GenerateJava(const choreo::api::HttpRequest& request) {
    const auto revision = RevisionFromTag(request.Header("if-match"));
    if (!revision) {
      return ApiError(400, "VALIDATION_ERROR", "If-Match is required");
    }
    std::vector<std::string> obsoleteRoots;
    std::filesystem::path projectDirectory;
    try {
      const auto body = Json::parse_or_throw(request.body);
      if (!HasOnlyKeys(body, {"projectDirectory", "obsoleteRoots"})) {
        throw std::invalid_argument("Invalid Java generation request");
      }
      projectDirectory =
          std::filesystem::u8path(body.at("projectDirectory").get_string());
      for (const auto& root : body.at("obsoleteRoots").get_array()) {
        obsoleteRoots.push_back(root.get_string());
      }
    } catch (const std::exception& error) {
      return ApiError(400, "VALIDATION_ERROR", error.what());
    }
    const auto projectId = request.pathParameters.at("projectId");
    auto self = shared_from_this();
    auto result = std::make_shared<std::promise<ApiResponse>>();
    auto response = result->get_future();
    if (!Post([self, revision = *revision, projectId, projectDirectory,
               obsoleteRoots = std::move(obsoleteRoots), result] {
          try {
            if (!self->store) {
              result->set_value(
                  ApiError(409, "SESSION_NOT_OPEN", "No project is open"));
              return;
            }
            if (self->store->Snapshot()->project.uuid != projectId) {
              result->set_value(
                  ApiError(404, "RESOURCE_NOT_FOUND", "Project was not found"));
              return;
            }
            if (self->store->Revision() != revision ||
                self->documentFiles.project.empty() ||
                self->documentFiles.project.parent_path() != projectDirectory) {
              result->set_value(ApiError(409, "REVISION_CONFLICT",
                                         "The project snapshot is stale"));
              return;
            }
            if (self->persistenceBlocked) {
              result->set_value(ApiError(409, "SAVE_FAILED",
                                         "Save the active session first"));
              return;
            }
            for (const auto& root : obsoleteRoots) {
              if (!self->knownCodegenRoots.contains(root)) {
                result->set_value(
                    ApiError(400, "VALIDATION_ERROR",
                             "Unknown obsolete code generation folder"));
                return;
              }
            }
            const auto snapshot = self->SnapshotJson();
            java_codegen::WriteFiles(projectDirectory, snapshot.at("project"),
                                     snapshot.at("trajectories"),
                                     obsoleteRoots);
            result->set_value(
                JsonResponse(200, Json::object("generated", true)));
          } catch (const std::exception& error) {
            result->set_value(ApiError(422, "CODEGEN_FAILED", error.what()));
          }
        })) {
      return ApiError(503, "INTERNAL_ERROR", "API is stopping");
    }
    return response.get();
  }

  ApiResponse MutateTrajectorySubresource(
      const choreo::api::HttpRequest& request, std::string_view field,
      std::string_view itemParameter, std::string_view action) {
    const auto expectedRevision = RevisionFromTag(request.Header("if-match"));
    const auto idempotencyKey = std::string{request.Header("idempotency-key")};
    const auto contentType = Lower(std::string{request.Header("content-type")});
    constexpr std::string_view mergePatchContentType =
        "application/merge-patch+json";
    if (!expectedRevision || idempotencyKey.empty() ||
        (action == "patch" &&
         !(contentType == mergePatchContentType ||
           contentType.starts_with(std::string{mergePatchContentType} +
                                   ";"))) ||
        (action == "create" && contentType != "application/json" &&
         !contentType.starts_with("application/json;"))) {
      return ApiError(400, "VALIDATION_ERROR",
                      "If-Match, Idempotency-Key, and the expected JSON "
                      "content type are required");
    }

    const auto projectId = request.pathParameters.at("projectId");
    const auto trajectoryId = request.pathParameters.at("trajectoryId");
    const auto itemId =
        itemParameter.empty()
            ? std::string{}
            : request.pathParameters.at(std::string{itemParameter});
    const auto fingerprint = std::string{action} + "/" + request.path + "/" +
                             std::to_string(*expectedRevision) + "/" +
                             request.body;
    const auto body = request.body;
    auto self = shared_from_this();
    auto result = std::make_shared<std::promise<ApiResponse>>();
    auto response = result->get_future();
    if (!Post([self, expectedRevision = *expectedRevision, idempotencyKey,
               fingerprint, projectId, trajectoryId, itemId,
               field = std::string{field}, action = std::string{action}, body,
               result] {
          try {
            const auto cached = self->idempotentMutations.find(idempotencyKey);
            if (cached != self->idempotentMutations.end()) {
              if (cached->second.requestTarget != fingerprint) {
                result->set_value(
                    ApiError(409, "IDEMPOTENCY_KEY_REUSE",
                             "Idempotency key was reused for another request"));
              } else {
                result->set_value(cached->second.response);
              }
              return;
            }
            if (!self->store) {
              result->set_value(
                  ApiError(409, "SESSION_NOT_OPEN", "No project is open"));
              return;
            }
            if (self->persistenceBlocked) {
              result->set_value(ApiError(
                  409, "SAVE_FAILED",
                  "Save the active session before changing the document"));
              return;
            }
            const auto snapshot = self->store->Snapshot();
            if (snapshot->project.uuid != projectId) {
              result->set_value(
                  ApiError(404, "RESOURCE_NOT_FOUND", "Project was not found"));
              return;
            }
            if (self->store->Revision() != expectedRevision) {
              result->set_value(JsonResponse(
                  409,
                  Json::object("code", "REVISION_CONFLICT", "message",
                               "Document revision is stale", "currentRevision",
                               self->store->Revision())));
              return;
            }
            const auto* original = snapshot->trajectories.find(trajectoryId);
            if (!original) {
              result->set_value(ApiError(404, "RESOURCE_NOT_FOUND",
                                         "Trajectory was not found"));
              return;
            }
            if (self->IsTrajectoryRunning(trajectoryId)) {
              result->set_value(
                  ApiError(423, "TRAJECTORY_LOCKED",
                           "The trajectory cannot be edited while generating"));
              return;
            }

            Json item;
            Json patch;
            if (action == "create" || action == "patch") {
              try {
                item = Json::parse_or_throw(body);
              } catch (const std::exception& error) {
                result->set_value(
                    ApiError(400, "VALIDATION_ERROR", error.what()));
                return;
              }
            }
            if (action == "patch") {
              if (field == "waypoints" &&
                  !HasOnlyKeys(item,
                               {"pose", "intervals", "split", "fixTranslation",
                                "fixHeading", "overrideIntervals"})) {
                result->set_value(ApiError(400, "VALIDATION_ERROR",
                                           "Invalid waypoint patch fields"));
                return;
              }
              if (field == "constraints" &&
                  !HasOnlyKeys(item, {"from", "to", "data", "enabled"})) {
                result->set_value(ApiError(400, "VALIDATION_ERROR",
                                           "Invalid constraint patch fields"));
                return;
              }
              if (field == "events" && !HasOnlyKeys(item, {"name", "from"})) {
                result->set_value(
                    ApiError(400, "VALIDATION_ERROR",
                             "Invalid event-marker patch fields"));
                return;
              }
              patch = std::move(item);
            } else if (action == "create" && !item.is_object()) {
              result->set_value(
                  ApiError(400, "VALIDATION_ERROR",
                           "Created resource must be a JSON object"));
              return;
            }

            Json updated = *original;
            Json items = field == "events" ? updated.at("events")
                                           : updated.at("params").at(field);
            auto& itemList = items.get_array();
            if (action == "create") {
              std::string newId;
              try {
                newId = item.at("uuid").get_string();
              } catch (const std::exception& error) {
                result->set_value(
                    ApiError(400, "VALIDATION_ERROR", error.what()));
                return;
              }
              const auto duplicate = std::find_if(
                  itemList.begin(), itemList.end(),
                  [&newId](const Json& existing) {
                    return existing.at("uuid").get_string() == newId;
                  });
              if (duplicate != itemList.end()) {
                result->set_value(
                    ApiError(409, "RESOURCE_EXISTS",
                             "A resource with that UUID already exists"));
                return;
              }
              itemList.emplace_back(std::move(item));
            } else {
              const auto existing =
                  std::find_if(itemList.begin(), itemList.end(),
                               [&itemId](const Json& value) {
                                 return value.at("uuid").get_string() == itemId;
                               });
              if (existing == itemList.end()) {
                result->set_value(
                    ApiError(404, "RESOURCE_NOT_FOUND", "Item was not found"));
                return;
              }
              if (action == "patch") {
                ApplyMergePatch(*existing, patch);
                if (existing->at("uuid").get_string() != itemId) {
                  result->set_value(ApiError(400, "VALIDATION_ERROR",
                                             "Resource UUID cannot change"));
                  return;
                }
              } else {
                itemList.erase(existing);
              }
            }
            if (field == "events") {
              updated["events"] = std::move(items);
            } else {
              updated["params"][field] = std::move(items);
            }
            auto trajectory = updated.get<Trajectory>();
            auto candidate = *snapshot;
            candidate.trajectories =
                candidate.trajectories.set(trajectoryId, std::move(trajectory));
            const auto previousRevision = self->store->Revision();
            if (self->hasProjectPath.load(std::memory_order_acquire)) {
              if (auto failure = self->PersistCandidate(
                      candidate, self->documentFiles, expectedRevision)) {
                self->PublishSnapshot(true, idempotencyKey);
                result->set_value(std::move(*failure));
                return;
              }
            } else {
              self->store->Commit(std::move(candidate), expectedRevision);
            }
            self->PublishSnapshot(true, idempotencyKey);

            const int status = action == "create" ? 201 : 200;
            ApiResponse mutation{
                status,
                "application/json",
                Json::object("requestId", idempotencyKey, "revision",
                             self->store->Revision())
                    .to_string(),
                {}};
            mutation.headers.emplace(
                "ETag",
                "\"revision-" + std::to_string(self->store->Revision()) + "\"");
            self->idempotentMutations.emplace(
                idempotencyKey, CachedMutation{fingerprint, mutation});
            result->set_value(std::move(mutation));
          } catch (const std::exception& error) {
            result->set_value(ApiError(422, "VALIDATION_ERROR", error.what()));
          } catch (...) {
            result->set_value(
                ApiError(500, "INTERNAL_ERROR", "Resource update failed"));
          }
        })) {
      return ApiError(503, "INTERNAL_ERROR", "API is stopping");
    }
    return response.get();
  }

  ApiResponse HistoryAction(const choreo::api::HttpRequest& request,
                            bool undo) {
    const auto expectedRevision = RevisionFromTag(request.Header("if-match"));
    const auto idempotencyKey = std::string{request.Header("idempotency-key")};
    if (!expectedRevision || idempotencyKey.empty()) {
      return ApiError(400, "VALIDATION_ERROR",
                      "If-Match and Idempotency-Key are required");
    }

    const auto operation = undo ? std::string{"undo"} : std::string{"redo"};
    const auto fingerprint =
        operation + "/" + std::to_string(*expectedRevision);
    auto self = shared_from_this();
    auto result = std::make_shared<std::promise<ApiResponse>>();
    auto response = result->get_future();
    if (!Post([self, expectedRevision = *expectedRevision, idempotencyKey,
               fingerprint, undo, result] {
          try {
            const auto cached = self->idempotentMutations.find(idempotencyKey);
            if (cached != self->idempotentMutations.end()) {
              if (cached->second.requestTarget != fingerprint) {
                result->set_value(
                    ApiError(409, "IDEMPOTENCY_KEY_REUSE",
                             "Idempotency key was reused for another request"));
              } else {
                result->set_value(cached->second.response);
              }
              return;
            }

            if (!self->store) {
              result->set_value(
                  ApiError(409, "SESSION_NOT_OPEN", "No project is open"));
              return;
            }
            if (self->persistenceBlocked) {
              result->set_value(ApiError(
                  409, "SAVE_FAILED",
                  "Save the active session before changing document history"));
              return;
            }
            if (self->store->Revision() != expectedRevision) {
              result->set_value(JsonResponse(
                  409,
                  Json::object("code", "REVISION_CONFLICT", "message",
                               "Document revision is stale", "currentRevision",
                               self->store->Revision())));
              return;
            }

            const auto candidate = undo ? self->store->UndoSnapshot()
                                        : self->store->RedoSnapshot();
            if (!candidate) {
              result->set_value(
                  ApiError(409, "VALIDATION_ERROR",
                           undo ? "No document change is available to undo"
                                : "No document change is available to redo"));
              return;
            }
            const auto current = self->store->Snapshot();
            for (const auto& [id, generation] : self->generations) {
              if (!generation.process) {
                continue;
              }
              const auto* before =
                  current->trajectories.find(generation.trajectoryId);
              const auto* after =
                  candidate->trajectories.find(generation.trajectoryId);
              if (!before || !after ||
                  !SameTrajectoryForHistory(*before, *after)) {
                result->set_value(ApiError(
                    423, "TRAJECTORY_LOCKED",
                    "The trajectory cannot be edited while generating"));
                return;
              }
            }
            bool membershipChanged = false;
            if (self->hasProjectPath.load(std::memory_order_acquire)) {
              if (auto failure = self->PersistActiveSession()) {
                self->PublishSnapshot();
                result->set_value(std::move(*failure));
                return;
              }
              membershipChanged =
                  self->PersistMembershipChange(*current, *candidate);
            }
            if (undo) {
              self->store->Undo();
            } else {
              self->store->Redo();
            }
            if (self->hasProjectPath.load(std::memory_order_acquire)) {
              if (membershipChanged) {
                self->store->MarkSaved(self->store->Serialize(), SaveResult{});
              } else {
                Document candidate = *self->store->Snapshot();
                if (auto failure = self->PersistFiles(self->documentFiles)) {
                  if (undo) {
                    self->store->Redo();
                  } else {
                    self->store->Undo();
                  }
                  self->pendingDocument = std::move(candidate);
                  self->persistenceBlocked = true;
                  self->PublishSnapshot(true, idempotencyKey);
                  result->set_value(std::move(*failure));
                  return;
                }
              }
            }
            self->PublishSnapshot(true, idempotencyKey);
            ApiResponse mutation{
                200,
                "application/json",
                Json::object("requestId", idempotencyKey, "revision",
                             self->store->Revision())
                    .to_string(),
                {}};
            mutation.headers.emplace(
                "ETag",
                "\"revision-" + std::to_string(self->store->Revision()) + "\"");
            self->idempotentMutations.emplace(
                idempotencyKey, CachedMutation{fingerprint, mutation});
            result->set_value(std::move(mutation));
          } catch (const std::system_error& error) {
            result->set_value(ApiError(500, "SAVE_FAILED", error.what()));
          } catch (const std::exception& error) {
            result->set_value(ApiError(500, "INTERNAL_ERROR", error.what()));
          } catch (...) {
            result->set_value(
                ApiError(500, "INTERNAL_ERROR", "History operation failed"));
          }
        })) {
      return ApiError(503, "INTERNAL_ERROR", "API is stopping");
    }
    return response.get();
  }

  ApiResponse StartGeneration(const choreo::api::HttpRequest& request) {
    const auto projectId = request.pathParameters.at("projectId");
    const auto trajectoryId = request.pathParameters.at("trajectoryId");
    try {
      if (!request.body.empty()) {
        const auto body = Json::parse_or_throw(request.body);
        if (!body.is_object() ||
            (body.contains("priority") && !body.at("priority").is_bool())) {
          return ApiError(400, "VALIDATION_ERROR",
                          "Generation priority must be a boolean");
        }
      }
    } catch (const std::exception& error) {
      return ApiError(400, "VALIDATION_ERROR", error.what());
    }
    const auto idempotencyKey = std::string{request.Header("idempotency-key")};
    const auto expectedRevision = RevisionFromTag(request.Header("if-match"));
    if (!expectedRevision || idempotencyKey.empty()) {
      return ApiError(400, "VALIDATION_ERROR",
                      "If-Match and Idempotency-Key are required");
    }
    if (options.generatorExecutable.empty()) {
      return ApiError(503, "GENERATOR_UNAVAILABLE",
                      "No generator executable is configured");
    }
    const auto fingerprint = projectId + "/" + trajectoryId + "/" +
                             std::to_string(*expectedRevision) + "/" +
                             request.body;
    auto self = shared_from_this();
    auto result = std::make_shared<std::promise<ApiResponse>>();
    auto response = result->get_future();
    if (!Post([self, projectId, trajectoryId, idempotencyKey, fingerprint,
               expectedRevision = *expectedRevision, result] {
          try {
            auto cached = self->idempotentGenerations.find(idempotencyKey);
            if (cached != self->idempotentGenerations.end()) {
              if (cached->second.requestTarget != fingerprint) {
                result->set_value(
                    ApiError(409, "IDEMPOTENCY_KEY_REUSE",
                             "Idempotency key was reused for another request"));
              } else {
                result->set_value(cached->second.response);
              }
              return;
            }
            if (!self->store) {
              result->set_value(
                  ApiError(409, "SESSION_NOT_OPEN", "No project is open"));
              return;
            }
            if (self->persistenceBlocked) {
              result->set_value(ApiError(
                  409, "SAVE_FAILED",
                  "Save the active session before starting generation"));
              return;
            }
            auto snapshot = self->store->Snapshot();
            if (snapshot->project.uuid != projectId ||
                !snapshot->trajectories.find(trajectoryId)) {
              result->set_value(ApiError(404, "RESOURCE_NOT_FOUND",
                                         "Trajectory was not found"));
              return;
            }
            if (self->store->Revision() != expectedRevision) {
              result->set_value(JsonResponse(
                  409,
                  Json::object("code", "REVISION_CONFLICT", "message",
                               "Document revision is stale", "currentRevision",
                               self->store->Revision())));
              return;
            }
            for (auto it = self->generations.begin();
                 it != self->generations.end(); ++it) {
              auto& existing = it->second;
              if (existing.trajectoryId != trajectoryId ||
                  existing.cancelRequested) {
                continue;
              }
              if (existing.process) {
                auto accepted = JsonResponse(
                    202,
                    Json::object("operationId", it->first, "acceptedRevision",
                                 existing.revision, "deduplicated", true));
                self->idempotentGenerations.emplace(
                    idempotencyKey, CachedGeneration{fingerprint, accepted});
                result->set_value(std::move(accepted));
                return;
              }
              const auto replacedId = it->first;
              std::erase_if(self->generationQueue, [&](const auto& queued) {
                return queued.operationId == replacedId;
              });
              self->generations.erase(it);
              self->EmitStatus(replacedId, trajectoryId, "cancelled",
                               "Queued generation replaced", expectedRevision);
              break;
            }

            const auto operationId = NewUuid();
            auto accepted = JsonResponse(
                202, Json::object("operationId", operationId,
                                  "acceptedRevision", expectedRevision));
            self->idempotentGenerations.emplace(
                idempotencyKey, CachedGeneration{fingerprint, accepted});
            self->generations.emplace(
                operationId,
                Generation{operationId, trajectoryId, expectedRevision,
                           expectedRevision, snapshot, nullptr, false,
                           std::nullopt});
            QueuedGeneration queued{operationId, projectId, trajectoryId,
                                    expectedRevision};
            self->generationQueue.push_back(std::move(queued));
            self->EmitStatus(operationId, trajectoryId, "queued",
                             "Generation queued", expectedRevision);
            self->StartQueuedGenerations();
            result->set_value(std::move(accepted));
          } catch (const std::exception& error) {
            result->set_value(ApiError(500, "INTERNAL_ERROR", error.what()));
          } catch (...) {
            result->set_value(
                ApiError(500, "INTERNAL_ERROR", "Could not start generation"));
          }
        })) {
      return ApiError(503, "INTERNAL_ERROR", "API is stopping");
    }
    return response.get();
  }

  ApiResponse SelectTrajectory(const choreo::api::HttpRequest& request) {
    std::optional<std::string> trajectoryId;
    try {
      const auto body = Json::parse_or_throw(request.body);
      if (!body.is_object() || !body.contains("trajectoryId") ||
          (!body.at("trajectoryId").is_null() &&
           !body.at("trajectoryId").is_string())) {
        return ApiError(400, "VALIDATION_ERROR",
                        "trajectoryId must be a string or null");
      }
      if (!body.at("trajectoryId").is_null()) {
        trajectoryId = body.at("trajectoryId").get_string();
      }
    } catch (const std::exception& error) {
      return ApiError(400, "VALIDATION_ERROR", error.what());
    }
    const auto projectId = request.pathParameters.at("projectId");
    auto self = shared_from_this();
    auto result = std::make_shared<std::promise<ApiResponse>>();
    auto response = result->get_future();
    if (!Post([self, projectId, trajectoryId = std::move(trajectoryId),
               result] {
          if (!self->store ||
              self->store->Snapshot()->project.uuid != projectId) {
            result->set_value(
                ApiError(404, "RESOURCE_NOT_FOUND", "Project was not found"));
            return;
          }
          if (trajectoryId &&
              !self->store->Snapshot()->trajectories.find(*trajectoryId)) {
            result->set_value(ApiError(404, "RESOURCE_NOT_FOUND",
                                       "Trajectory was not found"));
            return;
          }
          self->selectedTrajectoryId = trajectoryId;
          result->set_value(JsonResponse(200, Json::object("selected", true)));
        })) {
      return ApiError(503, "INTERNAL_ERROR", "API is stopping");
    }
    return response.get();
  }

  ApiResponse CancelGeneration(const choreo::api::HttpRequest& request) {
    const auto projectId = request.pathParameters.at("projectId");
    const auto trajectoryId = request.pathParameters.at("trajectoryId");
    const auto operationId = request.pathParameters.at("operationId");
    auto self = shared_from_this();
    if (!Post([self, projectId, trajectoryId, operationId] {
          if (!self->store ||
              self->store->Snapshot()->project.uuid != projectId) {
            self->EmitStatus(operationId, trajectoryId, "failed",
                             "Cancellation failed", 0, "Project was not found");
            return;
          }
          auto operation = self->generations.find(operationId);
          if (operation == self->generations.end() ||
              operation->second.trajectoryId != trajectoryId) {
            self->EmitStatus(operationId, trajectoryId, "failed",
                             "Cancellation failed", self->store->Revision(),
                             "Operation was not found");
            return;
          }
          operation->second.cancelRequested = true;
          if (operation->second.process) {
            operation->second.process->Cancel();
          } else {
            for (auto queued = self->generationQueue.begin();
                 queued != self->generationQueue.end();) {
              if (queued->operationId == operationId) {
                queued = self->generationQueue.erase(queued);
              } else {
                ++queued;
              }
            }
            self->generations.erase(operation);
            self->EmitStatus(operationId, trajectoryId, "cancelled",
                             "Queued generation cancelled",
                             self->store->Revision());
            return;
          }
          self->EmitStatus(operationId, trajectoryId, "cancelling",
                           "Cancellation requested", self->store->Revision());
        })) {
      return ApiError(503, "INTERNAL_ERROR", "API is stopping");
    }
    return JsonResponse(202, Json::object("operationId", operationId, "status",
                                          "cancellation-requested"));
  }

  ApiResponse SnapshotResponse() const {
    auto snapshot = publishedSnapshot.load();
    if (!snapshot) {
      return ApiError(409, "SESSION_NOT_OPEN", "No project is open");
    }
    ApiResponse response{200, "application/json", snapshot->body, {}};
    response.headers.emplace(
        "ETag", "\"revision-" + std::to_string(snapshot->revision) + "\"");
    return response;
  }

  ApiResponse SessionStatusResponse() {
    auto self = shared_from_this();
    auto result = std::make_shared<std::promise<ApiResponse>>();
    auto response = result->get_future();
    if (!Post([self, result] {
          if (!self->store) {
            result->set_value(JsonResponse(
                200,
                Json::object("open", false, "projectId", nullptr, "revision",
                             nullptr, "dirty", false, "hasProjectPath", false,
                             "projectDirectory", nullptr, "persistenceBlocked",
                             false, "generations", std::vector<Json>{})));
            return;
          }
          auto snapshot = self->store->Snapshot();
          bool dirty = self->store->IsProjectDirty();
          dirty = dirty || self->pendingDocument.has_value();
          for (const auto& [id, trajectory] : snapshot->trajectories) {
            static_cast<void>(trajectory);
            dirty = dirty || self->store->IsTrajectoryDirty(id);
          }
          const auto published = self->publishedSnapshot.load();
          const auto revision = published ? published->revision : 0;
          Json projectDirectory = nullptr;
          if (self->hasProjectPath.load(std::memory_order_acquire)) {
            const auto directory =
                self->documentFiles.project.parent_path().u8string();
            projectDirectory = std::string{directory.begin(), directory.end()};
          }
          std::vector<Json> jobs;
          for (const auto& [id, generation] : self->generations) {
            Json job = Json::object("operationId", id, "trajectoryId",
                                    generation.trajectoryId, "status",
                                    generation.cancelRequested ? "cancelling"
                                    : generation.process       ? "running"
                                                               : "queued",
                                    "revision", generation.revision);
            job["progress"] =
                generation.progress ? *generation.progress : Json{nullptr};
            jobs.push_back(std::move(job));
          }
          result->set_value(JsonResponse(
              200, Json::object(
                       "open", true, "projectId", snapshot->project.uuid,
                       "revision", revision, "dirty", dirty, "hasProjectPath",
                       self->hasProjectPath.load(std::memory_order_acquire),
                       "projectDirectory", std::move(projectDirectory),
                       "persistenceBlocked", self->persistenceBlocked,
                       "generations", std::move(jobs))));
        })) {
      return ApiError(503, "INTERNAL_ERROR", "API is stopping");
    }
    return response.get();
  }

  ApiResponse TrajectoryResponse(
      const choreo::api::HttpRequest& request) const {
    auto snapshot = publishedSnapshot.load();
    if (!snapshot) {
      return ApiError(409, "SESSION_NOT_OPEN", "No project is open");
    }
    const auto projectId = request.pathParameters.at("projectId");
    const auto trajectoryId = request.pathParameters.at("trajectoryId");
    const auto snapshotJson = Json::parse_or_throw(snapshot->body);
    if (snapshotJson.at("project").at("uuid").get_string() != projectId) {
      return ApiError(404, "RESOURCE_NOT_FOUND", "Project was not found");
    }
    for (const auto& trajectory : snapshotJson.at("trajectories").get_array()) {
      if (trajectory.at("uuid").get_string() == trajectoryId) {
        ApiResponse response{
            200, "application/json", trajectory.to_string(), {}};
        response.headers.emplace(
            "ETag", "\"revision-" + std::to_string(snapshot->revision) + "\"");
        return response;
      }
    }
    return ApiError(404, "RESOURCE_NOT_FOUND", "Trajectory was not found");
  }

  ApiResponse TrajectorySubresourceResponse(
      const choreo::api::HttpRequest& request, std::string_view field,
      const std::optional<std::string>& itemId) const {
    auto snapshot = publishedSnapshot.load();
    if (!snapshot) {
      return ApiError(409, "SESSION_NOT_OPEN", "No project is open");
    }
    const auto projectId = request.pathParameters.at("projectId");
    const auto trajectoryId = request.pathParameters.at("trajectoryId");
    const auto snapshotJson = Json::parse_or_throw(snapshot->body);
    if (snapshotJson.at("project").at("uuid").get_string() != projectId) {
      return ApiError(404, "RESOURCE_NOT_FOUND", "Project was not found");
    }
    const Json* trajectory = nullptr;
    for (const auto& candidate : snapshotJson.at("trajectories").get_array()) {
      if (candidate.at("uuid").get_string() == trajectoryId) {
        trajectory = &candidate;
        break;
      }
    }
    if (trajectory == nullptr) {
      return ApiError(404, "RESOURCE_NOT_FOUND", "Trajectory was not found");
    }

    const auto& items = field == "events" ? trajectory->at("events")
                                          : trajectory->at("params").at(field);
    Json responseBody;
    int status = 200;
    if (itemId) {
      const auto item =
          std::find_if(items.get_array().begin(), items.get_array().end(),
                       [&itemId](const Json& value) {
                         return value.at("uuid").get_string() == *itemId;
                       });
      if (item == items.get_array().end()) {
        return ApiError(404, "RESOURCE_NOT_FOUND", "Item was not found");
      }
      responseBody = *item;
    } else {
      responseBody =
          Json::object("revision", snapshot->revision, "items", items);
    }
    ApiResponse response{
        status, "application/json", responseBody.to_string(), {}};
    response.headers.emplace(
        "ETag", "\"revision-" + std::to_string(snapshot->revision) + "\"");
    return response;
  }

  ApiResponse ProjectResponse(const choreo::api::HttpRequest& request) const {
    auto snapshot = publishedSnapshot.load();
    if (!snapshot) {
      return ApiError(409, "SESSION_NOT_OPEN", "No project is open");
    }
    const auto projectId = request.pathParameters.at("projectId");
    const auto snapshotJson = Json::parse_or_throw(snapshot->body);
    const auto& project = snapshotJson.at("project");
    if (project.at("uuid").get_string() != projectId) {
      return ApiError(404, "RESOURCE_NOT_FOUND", "Project was not found");
    }
    ApiResponse response{200, "application/json", project.to_string(), {}};
    response.headers.emplace(
        "ETag", "\"revision-" + std::to_string(snapshot->revision) + "\"");
    return response;
  }

  ApiResponse TrajectoriesResponse(
      const choreo::api::HttpRequest& request) const {
    auto snapshot = publishedSnapshot.load();
    if (!snapshot) {
      return ApiError(409, "SESSION_NOT_OPEN", "No project is open");
    }
    const auto projectId = request.pathParameters.at("projectId");
    const auto snapshotJson = Json::parse_or_throw(snapshot->body);
    if (snapshotJson.at("project").at("uuid").get_string() != projectId) {
      return ApiError(404, "RESOURCE_NOT_FOUND", "Project was not found");
    }
    auto items = snapshotJson.at("trajectories");
    ApiResponse response{
        200,
        "application/json",
        Json::object("revision", snapshot->revision, "items", std::move(items))
            .to_string(),
        {}};
    response.headers.emplace(
        "ETag", "\"revision-" + std::to_string(snapshot->revision) + "\"");
    return response;
  }

  Json SnapshotJson() const {
    auto snapshot = store->Snapshot();
    std::vector<Json> trajectories;
    for (const auto& [id, trajectory] : snapshot->trajectories) {
      trajectories.push_back(trajectory);
    }
    return Json::object("revision", store->Revision(), "project",
                        snapshot->project, "trajectories",
                        std::move(trajectories));
  }

  void PublishSnapshot(
      bool notify = true,
      std::optional<std::string_view> requestId = std::nullopt,
      std::optional<std::string_view> operationId = std::nullopt) {
    if (!store) {
      auto previous = publishedSnapshot.exchange({});
      if (previous && notify) {
        server.BroadcastText(
            "/api/v1/events",
            Json::object("type", "session.closed", "projectId",
                         previous->projectId, "revision", previous->revision)
                .to_string());
      }
      return;
    }
    auto document = SnapshotJson();
    const auto& codegen = document.at("project").at("codegen");
    if (codegen.contains("root") && !codegen.at("root").is_null()) {
      const auto root = codegen.at("root").get_string();
      if (!root.empty()) {
        knownCodegenRoots.insert(root);
      }
    }
    const auto revision = store->Revision();
    const auto projectId = document.at("project").at("uuid").get_string();
    auto body = document.to_string();
    const auto previous = publishedSnapshot.load();
    const bool changed = !previous || previous->body != body;
    auto snapshot = std::make_shared<const PublishedSnapshot>(
        PublishedSnapshot{revision, projectId, std::move(body)});
    publishedSnapshot.store(std::move(snapshot));
    if (changed && notify) {
      Json event = Json::object("type", "document.changed", "projectId",
                                projectId, "revision", revision);
      if (requestId) {
        event["requestId"] = *requestId;
      }
      if (operationId) {
        event["operationId"] = *operationId;
      }
      server.BroadcastText("/api/v1/events", event.to_string());
    }
  }

  DocumentFiles DiscoverFiles(const std::filesystem::path& projectPath) const {
    if (!std::filesystem::is_regular_file(projectPath)) {
      throw std::invalid_argument("project file does not exist");
    }
    DocumentFiles files;
    files.project = projectPath;
    std::error_code error;
    for (std::filesystem::directory_iterator
             it{projectPath.parent_path(), error},
         end;
         !error && it != end; it.increment(error)) {
      const auto path = it->path();
      if (!it->is_regular_file(error) || error ||
          Lower(path.extension().string()) != ".traj") {
        continue;
      }
      const auto trajectory =
          Json::parse_or_throw(ReadText(path)).get<Trajectory>();
      if (!files.trajectories.emplace(trajectory.uuid, path).second) {
        throw std::invalid_argument(
            "duplicate trajectory UUID in project folder");
      }
    }
    if (error) {
      throw std::runtime_error("cannot enumerate project directory: " +
                               error.message());
    }
    return files;
  }

  Document ReadDocument(const DocumentFiles& files) const {
    Document document;
    document.project =
        Json::parse_or_throw(ReadText(files.project)).get<Project>();
    for (const auto& [id, path] : files.trajectories) {
      auto trajectory = Json::parse_or_throw(ReadText(path)).get<Trajectory>();
      if (trajectory.uuid != id) {
        throw std::invalid_argument("trajectory ID changed while loading");
      }
      document.trajectories =
          document.trajectories.set(id, std::move(trajectory));
    }
    return document;
  }

  void ForwardGeneratorMessage(choreo::api::WebSocketId connection,
                               const std::string& message) {
    auto mapping = progressConnections.find(connection);
    if (mapping == progressConnections.end()) {
      return;
    }
    auto operation = generations.find(mapping->second);
    if (operation == generations.end()) {
      return;
    }
    try {
      auto payload = Json::parse_or_throw(message);
      const auto event = payload.at("event").get_string();
      if (event == "completeTrajectory") {
        return;
      }
      auto progress = Json::object("message", event, "data", payload);
      if (event == "incompleteTrajectory") {
        progress["samples"] = DecodeProgressSamples(payload);
      } else if (operation->second.progress &&
                 operation->second.progress->contains("samples")) {
        progress["samples"] = operation->second.progress->at("samples");
      }
      operation->second.progress = std::move(progress);
      Json update = Json::object("type", "generation.progress", "operationId",
                                 operation->first, "trajectoryId",
                                 operation->second.trajectoryId, "message",
                                 event, "data", std::move(payload));
      server.BroadcastText("/api/v1/events", update.to_string());
    } catch (const std::exception& error) {
      std::cerr << "Invalid generator progress: " << error.what() << '\n';
    }
  }

  void EmitStatus(const std::string& operationId,
                  const std::string& trajectoryId, std::string_view status,
                  std::string_view message, std::uint64_t revision,
                  std::string_view error = {}) {
    Json event = Json::object("type", "generation.finished", "operationId",
                              operationId, "trajectoryId", trajectoryId,
                              "status", status, "revision", revision);
    if (!error.empty()) {
      event["error"] =
          Json::object("code", "GENERATION_FAILED", "message", error);
    }
    if (status == "queued" || status == "running" || status == "cancelling") {
      event = Json::object("type", "generation.status", "operationId",
                           operationId, "trajectoryId", trajectoryId, "status",
                           status, "message", message, "revision", revision);
    }
    server.BroadcastText("/api/v1/events", event.to_string());
  }

  std::size_t RunningGenerationCount() const {
    std::size_t count = 0;
    for (const auto& [id, generation] : generations) {
      if (generation.process) {
        ++count;
      }
    }
    return count;
  }

  void StartQueuedGenerations() {
    if (!store) {
      return;
    }
    while (RunningGenerationCount() < options.maxGenerationWorkers &&
           !generationQueue.empty()) {
      auto next = generationQueue.begin();
      bool prioritized = false;
      if (selectedTrajectoryId && !lastDispatchPrioritized) {
        const auto selected =
            std::find_if(generationQueue.begin(), generationQueue.end(),
                         [&](const auto& queued) {
                           return queued.trajectoryId == *selectedTrajectoryId;
                         });
        if (selected != generationQueue.end() &&
            selected != generationQueue.begin()) {
          next = selected;
          prioritized = true;
        }
      }
      auto queued = std::move(*next);
      generationQueue.erase(next);
      auto operation = generations.find(queued.operationId);
      if (operation == generations.end()) {
        continue;
      }
      if (!GenerationInputsMatch(*operation->second.inputSnapshot,
                                 *store->Snapshot(), queued.trajectoryId)) {
        EmitStatus(queued.operationId, queued.trajectoryId, "cancelled",
                   "Generation cancelled because captured parameters changed",
                   store->Revision());
        generations.erase(operation);
        continue;
      }
      try {
        const auto progressUrl =
            "ws://127.0.0.1:" + std::to_string(server.Port()) +
            "/api/v1/generator-progress?operationId=" + queued.operationId;
        operation->second.process = std::make_unique<GenerationProcess>(
            options.generatorExecutable, *store, queued.trajectoryId,
            progressUrl, operation->second.inputSnapshot);
        lastDispatchPrioritized = prioritized;
        EmitStatus(queued.operationId, queued.trajectoryId, "running",
                   "Generation started", queued.revision);
      } catch (const std::exception& error) {
        EmitStatus(queued.operationId, queued.trajectoryId, "failed",
                   "Generation could not start", store->Revision(),
                   error.what());
        generations.erase(operation);
      }
    }
  }

  void PollGenerations() {
    for (auto it = generations.begin(); it != generations.end();) {
      auto& generation = it->second;
      if (store && store->Revision() != generation.checkedRevision &&
          !GenerationInputsMatch(*generation.inputSnapshot, *store->Snapshot(),
                                 generation.trajectoryId)) {
        generation.cancelRequested = true;
        if (generation.process) {
          generation.process->Cancel();
          generation.process->Wait();
        } else {
          const auto operationId = generation.operationId;
          std::erase_if(generationQueue, [&](const auto& queued) {
            return queued.operationId == operationId;
          });
        }
        EmitStatus(generation.operationId, generation.trajectoryId, "cancelled",
                   "Generation cancelled because captured parameters changed",
                   store->Revision());
        it = generations.erase(it);
        continue;
      }
      if (store) {
        generation.checkedRevision = store->Revision();
      }
      if (!generation.process) {
        ++it;
        continue;
      }
      try {
        if (!generation.process->Poll()) {
          ++it;
          continue;
        }
        if (generation.cancelRequested) {
          EmitStatus(generation.operationId, generation.trajectoryId,
                     "cancelled", "Generation cancelled", store->Revision());
        } else {
          try {
            if (hasProjectPath.load(std::memory_order_acquire)) {
              if (persistenceBlocked) {
                throw std::runtime_error(
                    "Save the active session before committing generation");
              }
              auto candidate = *store->Snapshot();
              auto generated = generation.process->TakeResult(*store);
              candidate.trajectories = candidate.trajectories.set(
                  generation.trajectoryId, std::move(generated));
              if (auto failure =
                      PersistCandidate(std::move(candidate), documentFiles,
                                       store->Revision(), false)) {
                const auto rollbackFailure = PersistFiles(documentFiles);
                PublishSnapshot(true, std::nullopt, generation.operationId);
                EmitStatus(generation.operationId, generation.trajectoryId,
                           "failed", "Generation failed", store->Revision(),
                           rollbackFailure
                               ? "Generated trajectory could not be saved; "
                                 "restoring existing files also failed"
                               : "Generated trajectory could not be saved");
              } else {
                PublishSnapshot(true, std::nullopt, generation.operationId);
                EmitStatus(generation.operationId, generation.trajectoryId,
                           "succeeded", "Generation completed",
                           store->Revision());
              }
            } else {
              generation.process->CommitResult(*store);
              PublishSnapshot(true, std::nullopt, generation.operationId);
              EmitStatus(generation.operationId, generation.trajectoryId,
                         "succeeded", "Generation completed",
                         store->Revision());
            }
          } catch (const std::exception& error) {
            EmitStatus(generation.operationId, generation.trajectoryId,
                       "failed", "Generation failed", store->Revision(),
                       error.what());
          }
        }
      } catch (const std::exception& error) {
        EmitStatus(generation.operationId, generation.trajectoryId,
                   generation.cancelRequested ? "cancelled" : "failed",
                   "Generation failed", store ? store->Revision() : 0,
                   error.what());
      }
      it = generations.erase(it);
    }
  }

  void StopGenerations() {
    for (auto& [id, generation] : generations) {
      generation.cancelRequested = true;
      if (generation.process) {
        generation.process->Cancel();
        generation.process->Wait();
      }
      EmitStatus(id, generation.trajectoryId, "cancelled",
                 "Generation cancelled because the session changed",
                 store ? store->Revision() : 0);
    }
    generations.clear();
    generationQueue.clear();
    selectedTrajectoryId.reset();
    lastDispatchPrioritized = false;
    progressConnections.clear();
  }

  void RunWorker() {
    while (true) {
      Task task;
      {
        std::unique_lock lock{queueMutex};
        queueCondition.wait_for(lock, std::chrono::milliseconds{25},
                                [&] { return stopping || !tasks.empty(); });
        if (!tasks.empty()) {
          task = std::move(tasks.front());
          tasks.pop_front();
        } else if (stopping) {
          break;
        }
      }
      if (task) {
        try {
          task();
        } catch (...) {
        }
      }
      PollGenerations();
      StartQueuedGenerations();
    }
    StopGenerations();
  }

  void Shutdown() {
    StopWorker();
    if (store && hasProjectPath.load(std::memory_order_acquire)) {
      if (auto failure = PersistActiveSession()) {
        std::cerr << "Failed to save the active session during shutdown: "
                  << failure->body << '\n';
      }
    }
    StopPersistenceWorker();
  }

  choreo::api::ApiServer& server;
  Options options;
  std::thread worker;
  std::thread persistenceWorker;
  std::mutex queueMutex;
  std::condition_variable queueCondition;
  std::deque<Task> tasks;
  bool stopping = false;
  std::mutex persistenceQueueMutex;
  std::condition_variable persistenceQueueCondition;
  std::deque<Task> persistenceTasks;
  bool persistenceStopping = false;
  std::unique_ptr<DocumentStore> store;
  std::optional<Document> pendingDocument;
  std::optional<std::pair<std::string, std::uint64_t>> pendingShutdownPicker;
  std::optional<std::uint64_t> preparedShutdownRevision;
  std::optional<std::filesystem::path> preparedShutdownProject;
  std::atomic<std::shared_ptr<const PublishedSnapshot>> publishedSnapshot;
  DocumentFiles documentFiles;
  std::set<std::string> knownCodegenRoots;
  std::map<std::filesystem::path, std::string> incompleteSaveFiles;
  std::map<std::string, std::filesystem::path> archivedTrajectoryNames;
  std::atomic_bool hasProjectPath{false};
  std::map<std::string, Generation, std::less<>> generations;
  std::deque<QueuedGeneration> generationQueue;
  std::optional<std::string> selectedTrajectoryId;
  bool lastDispatchPrioritized = false;
  std::map<choreo::api::WebSocketId, std::string> progressConnections;
  std::map<std::string, CachedGeneration, std::less<>> idempotentGenerations;
  std::map<std::string, CachedMutation, std::less<>> idempotentMutations;
  std::uint64_t sessionGeneration = 0;
  std::uint64_t persistenceSequence = 0;
  std::uint64_t lastAppliedPersistenceSequence = 0;
  bool persistenceBlocked = false;
};

ApplicationApi::ApplicationApi(choreo::api::ApiServer& server, Options options)
    : m_impl{std::make_shared<Impl>(server, std::move(options))} {
  m_impl->RegisterRoutes();
}

ApplicationApi::~ApplicationApi() {
  if (m_impl) {
    m_impl->Shutdown();
  }
}

}  // namespace choreo::document
