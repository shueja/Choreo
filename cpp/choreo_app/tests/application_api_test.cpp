// Copyright (c) Choreo contributors

#if defined(_WIN32) && !defined(NOMINMAX)
#define NOMINMAX
#endif
#if defined(_WIN32) && !defined(WIN32_LEAN_AND_MEAN)
#define WIN32_LEAN_AND_MEAN
#endif

#include "choreo/document/application_api.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <wpi/math/trajectory/struct/DifferentialSampleStruct.hpp>
#include <wpi/math/trajectory/struct/HolonomicSampleStruct.hpp>
#include <wpi/util/Base64.hpp>
#include <wpi/util/json.hpp>

#ifdef _WIN32
#include <windows.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#include "choreo/document/evaluation.hpp"
#include "choreo/document/trajectory_output.hpp"
#include "document_test_fixture.hpp"

namespace {

using choreo::api::ApiServer;
using choreo::document::ApplicationApi;
using choreo::document::Project;
using choreo::document::Trajectory;
using choreo::document::TrajectoryOutput;
using Json = wpi::util::json;

constexpr std::string_view kProjectFileName = "Project.chor";
constexpr std::string_view kTrajectoryFileName = "Path.traj";
constexpr std::string_view kSlowGenerationName = "slow-generation";
constexpr std::string_view kHolonomicPreviewName = "holonomic-preview";
constexpr std::string_view kDifferentialPreviewName = "differential-preview";
constexpr std::string_view kInvalidPreviewName = "invalid-preview";
constexpr std::string_view kInvalidPreviewMetadataName =
    "invalid-preview-metadata";
constexpr std::string_view kDelayedGenerationName = "delayed-generation";
constexpr std::string_view kNewProjectFileName = "Created.chor";
constexpr std::string_view kSavedUntitledProjectFileName = "Untitled.chor";
constexpr std::string_view kSessionOpenPath = "/api/v1/session/open";
constexpr std::string_view kSessionNewPath = "/api/v1/session/new";
constexpr std::string_view kSessionClosePath = "/api/v1/session/close";
constexpr std::string_view kSessionShutdownPath = "/api/v1/session/shutdown";
constexpr std::string_view kSessionStatusPath = "/api/v1/session/status";
constexpr std::string_view kSnapshotPath = "/api/v1/snapshot";
constexpr std::string_view kSavePath = "/api/v1/session/save";
constexpr std::string_view kEventsPath = "/api/v1/events";
constexpr std::string_view kIdempotencyKey =
    "00000000-0000-4000-8000-000000009001";
constexpr std::string_view kNewSessionIdempotencyKey =
    "00000000-0000-4000-8000-000000009002";
constexpr std::string_view kUndoIdempotencyKey =
    "00000000-0000-4000-8000-000000009003";
constexpr std::string_view kRedoIdempotencyKey =
    "00000000-0000-4000-8000-000000009004";
constexpr std::string_view kFailedUndoIdempotencyKey =
    "00000000-0000-4000-8000-000000009005";
constexpr std::string_view kStaleUndoIdempotencyKey =
    "00000000-0000-4000-8000-000000009006";
constexpr std::string_view kProjectPatchIdempotencyKey =
    "00000000-0000-4000-8000-000000009007";
constexpr std::string_view kVariablePatchIdempotencyKey =
    "00000000-0000-4000-8000-000000009020";
constexpr std::string_view kVariableOrderPatchIdempotencyKey =
    "00000000-0000-4000-8000-000000009021";
constexpr std::string_view kTrajectoryPatchIdempotencyKey =
    "00000000-0000-4000-8000-000000009008";
constexpr std::string_view kFailedPatchIdempotencyKey =
    "00000000-0000-4000-8000-000000009009";
constexpr std::string_view kCreateWaypointIdempotencyKey =
    "00000000-0000-4000-8000-000000009010";
constexpr std::string_view kPatchWaypointIdempotencyKey =
    "00000000-0000-4000-8000-000000009011";
constexpr std::string_view kDeleteWaypointIdempotencyKey =
    "00000000-0000-4000-8000-000000009012";
constexpr std::string_view kCreateConstraintIdempotencyKey =
    "00000000-0000-4000-8000-000000009013";
constexpr std::string_view kPatchConstraintIdempotencyKey =
    "00000000-0000-4000-8000-000000009014";
constexpr std::string_view kDeleteConstraintIdempotencyKey =
    "00000000-0000-4000-8000-000000009015";
constexpr std::string_view kCreateEventIdempotencyKey =
    "00000000-0000-4000-8000-000000009016";
constexpr std::string_view kCreateTrajectoryIdempotencyKey =
    "00000000-0000-4000-8000-000000009019";
constexpr std::string_view kPatchEventIdempotencyKey =
    "00000000-0000-4000-8000-000000009017";
constexpr std::string_view kDeleteEventIdempotencyKey =
    "00000000-0000-4000-8000-000000009018";
constexpr std::string_view kCreatedWaypointUuid =
    "00000000-0000-4000-8000-000000009101";
constexpr std::string_view kCreatedConstraintUuid =
    "00000000-0000-4000-8000-000000009102";
constexpr std::string_view kCreatedEventUuid =
    "00000000-0000-4000-8000-000000009103";
constexpr int kHttpOk = 200;
constexpr int kHttpAccepted = 202;
constexpr int kHttpBadRequest = 400;
constexpr int kHttpConflict = 409;
constexpr int kHttpNotFound = 404;
constexpr std::size_t kExpectedTrajectoryCount = 1;
constexpr std::size_t kExpectedSingleItemCollectionCount = 1;
constexpr std::size_t kNoTrajectories = 0;
constexpr std::size_t kNoEvents = 0;
constexpr std::size_t kTemporaryDirectoryAttempts = 16;
constexpr std::size_t kMaximumSessionOperationEvents = 8;
constexpr std::size_t kMaximumGenerationEvents = 12;
constexpr std::size_t kMaximumWebSocketPayloadBytes = 1024 * 1024;

void Require(bool condition, std::string_view message) {
  if (!condition) {
    throw std::runtime_error(std::string{message});
  }
}

struct WinsockContext {
#ifdef _WIN32
  WSADATA data{};
  bool ready = WSAStartup(MAKEWORD(2, 2), &data) == 0;
  ~WinsockContext() {
    if (ready) {
      WSACleanup();
    }
  }
#else
  bool ready = true;
#endif
};

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket kInvalidSocket = INVALID_SOCKET;
void CloseSocket(Socket socket) {
  closesocket(socket);
}
#else
using Socket = int;
constexpr Socket kInvalidSocket = -1;
void CloseSocket(Socket socket) {
  close(socket);
}
#endif

class SocketHandle {
 public:
  SocketHandle() = default;
  explicit SocketHandle(Socket socket) : socket_{socket} {}
  ~SocketHandle() { Reset(); }

  SocketHandle(const SocketHandle&) = delete;
  SocketHandle& operator=(const SocketHandle&) = delete;

  SocketHandle(SocketHandle&& other) noexcept
      : socket_{std::exchange(other.socket_, kInvalidSocket)} {}

  SocketHandle& operator=(SocketHandle&& other) noexcept {
    if (this != &other) {
      Reset();
      socket_ = std::exchange(other.socket_, kInvalidSocket);
    }
    return *this;
  }

  explicit operator bool() const { return socket_ != kInvalidSocket; }
  Socket Get() const { return socket_; }

 private:
  void Reset() {
    if (socket_ != kInvalidSocket) {
      CloseSocket(socket_);
      socket_ = kInvalidSocket;
    }
  }

  Socket socket_ = kInvalidSocket;
};

void SetReceiveTimeout(Socket socket) {
#ifdef _WIN32
  DWORD timeout = 5000;
  setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO,
             reinterpret_cast<const char*>(&timeout), sizeof(timeout));
#else
  timeval timeout{5, 0};
  setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
#endif
}

Socket Connect(std::uint16_t port) {
  Socket socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (socket == kInvalidSocket) {
    return kInvalidSocket;
  }
  SetReceiveTimeout(socket);
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (connect(socket, reinterpret_cast<const sockaddr*>(&address),
              sizeof(address)) != 0) {
    CloseSocket(socket);
    return kInvalidSocket;
  }
  return socket;
}

bool SendAll(Socket socket, std::string_view text) {
  while (!text.empty()) {
#ifdef _WIN32
    auto amount = send(socket, text.data(), static_cast<int>(text.size()), 0);
    if (amount == SOCKET_ERROR && WSAGetLastError() == WSAEINTR) {
      continue;
    }
#else
    auto amount = send(socket, text.data(), text.size(), 0);
    if (amount < 0 && errno == EINTR) {
      continue;
    }
#endif
    if (amount <= 0) {
      return false;
    }
    text.remove_prefix(static_cast<std::size_t>(amount));
  }
  return true;
}

bool ReadExact(Socket socket, char* buffer, std::size_t size) {
  std::size_t read = 0;
  while (read < size) {
#ifdef _WIN32
    auto amount = recv(socket, buffer + read, static_cast<int>(size - read), 0);
    if (amount == SOCKET_ERROR && WSAGetLastError() == WSAEINTR) {
      continue;
    }
#else
    auto amount = recv(socket, buffer + read, size - read, 0);
    if (amount < 0 && errno == EINTR) {
      continue;
    }
#endif
    if (amount <= 0) {
      return false;
    }
    read += static_cast<std::size_t>(amount);
  }
  return true;
}

std::string ReadAll(Socket socket) {
  std::string response;
  char buffer[2048];
  while (true) {
#ifdef _WIN32
    auto amount = recv(socket, buffer, sizeof(buffer), 0);
#else
    auto amount = recv(socket, buffer, sizeof(buffer), 0);
#endif
    if (amount <= 0) {
#ifdef _WIN32
      if (amount == SOCKET_ERROR && WSAGetLastError() == WSAEINTR) {
        continue;
      }
#else
      if (amount < 0 && errno == EINTR) {
        continue;
      }
#endif
      break;
    }
    response.append(buffer, static_cast<std::size_t>(amount));
  }
  return response;
}

std::string ReadHeaders(Socket socket) {
  std::string response;
  char buffer[512];
  while (response.find("\r\n\r\n") == std::string::npos) {
#ifdef _WIN32
    auto amount = recv(socket, buffer, sizeof(buffer), 0);
#else
    auto amount = recv(socket, buffer, sizeof(buffer), 0);
#endif
    if (amount <= 0) {
#ifdef _WIN32
      if (amount == SOCKET_ERROR && WSAGetLastError() == WSAEINTR) {
        continue;
      }
#else
      if (amount < 0 && errno == EINTR) {
        continue;
      }
#endif
      break;
    }
    response.append(buffer, static_cast<std::size_t>(amount));
  }
  return response;
}

std::string ReadServerTextFrame(Socket socket) {
  while (true) {
    std::array<unsigned char, 2> header{};
    if (!ReadExact(socket, reinterpret_cast<char*>(header.data()),
                   header.size())) {
      return {};
    }
    std::uint64_t size = header[1] & 0x7f;
    if (size == 126) {
      std::array<unsigned char, 2> extended{};
      if (!ReadExact(socket, reinterpret_cast<char*>(extended.data()),
                     extended.size())) {
        return {};
      }
      size = (static_cast<std::uint64_t>(extended[0]) << 8) | extended[1];
    } else if (size == 127) {
      std::array<unsigned char, 8> extended{};
      if (!ReadExact(socket, reinterpret_cast<char*>(extended.data()),
                     extended.size())) {
        return {};
      }
      size = 0;
      for (auto byte : extended) {
        size = (size << 8) | byte;
      }
    }
    if ((header[1] & 0x80) != 0 || size > kMaximumWebSocketPayloadBytes) {
      return {};
    }
    std::string payload(static_cast<std::size_t>(size), '\0');
    if (!ReadExact(socket, payload.data(), payload.size())) {
      return {};
    }

    switch (header[0] & 0x0f) {
      case 0x1:
        return payload;
      case 0x8:
        return {};
      case 0x9: {
        if (payload.size() > 125) {
          return {};
        }
        constexpr std::array<unsigned char, 4> mask{0x13, 0x57, 0x9b, 0xdf};
        std::string pong;
        pong.reserve(payload.size() + 6);
        pong.push_back(static_cast<char>(0x8a));
        pong.push_back(static_cast<char>(0x80 | payload.size()));
        for (auto byte : mask) {
          pong.push_back(static_cast<char>(byte));
        }
        for (std::size_t index = 0; index < payload.size(); ++index) {
          pong.push_back(
              static_cast<char>(static_cast<unsigned char>(payload[index]) ^
                                mask[index % mask.size()]));
        }
        if (!SendAll(socket, pong)) {
          return {};
        }
        break;
      }
      case 0xa:
        break;
      default:
        return {};
    }
  }
}

std::string ReadFileContents(const std::filesystem::path& path) {
  std::ifstream input{path, std::ios::binary};
  if (!input) {
    throw std::runtime_error("cannot open test file: " + path.string());
  }
  std::string content{std::istreambuf_iterator<char>{input},
                      std::istreambuf_iterator<char>{}};
  if (input.bad()) {
    throw std::runtime_error("cannot read test file: " + path.string());
  }
  return content;
}

std::string ReadRequestBody(Socket socket) {
  const auto response = ReadAll(socket);
  const auto separator = response.find("\r\n\r\n");
  if (separator == std::string::npos) {
    throw std::runtime_error("HTTP response is missing its header terminator");
  }
  return response.substr(separator + 4);
}

std::pair<int, std::string> HttpRequest(
    std::uint16_t port, std::string_view method, std::string_view path,
    std::string_view body, std::string_view extraHeaders = {},
    std::string_view contentType = "application/json") {
  SocketHandle socket{Connect(port)};
  if (!socket) {
    return {0, {}};
  }
  std::string request = std::string{method} + " " + std::string{path} +
                        " HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) +
                        "\r\n";
  if (!body.empty()) {
    request += "Content-Type: " + std::string{contentType} +
               "\r\nContent-Length: " + std::to_string(body.size()) + "\r\n";
  }
  request += extraHeaders;
  request += "Connection: close\r\n\r\n";
  request += body;
  if (!SendAll(socket.Get(), request)) {
    return {0, {}};
  }
  const auto response = ReadAll(socket.Get());
  const auto separator = response.find("\r\n\r\n");
  if (separator == std::string::npos) {
    return {0, {}};
  }
  int status = 0;
  const auto firstSpace = response.find(' ');
  if (firstSpace != std::string::npos && firstSpace + 4 <= response.size()) {
    status = std::atoi(response.c_str() + firstSpace + 1);
  }
  return {status, response.substr(separator + 4)};
}

bool SendProgressMessage(std::string_view url, std::string_view payload) {
  constexpr std::string_view prefix = "ws://127.0.0.1:";
  if (!url.starts_with(prefix)) {
    return false;
  }
  url.remove_prefix(prefix.size());
  const auto pathStart = url.find('/');
  if (pathStart == std::string_view::npos) {
    return false;
  }
  unsigned int port = 0;
  const auto portText = url.substr(0, pathStart);
  const auto [portEnd, portError] =
      std::from_chars(portText.data(), portText.data() + portText.size(), port);
  if (portError != std::errc{} ||
      portEnd != portText.data() + portText.size() || port == 0 ||
      port > std::numeric_limits<std::uint16_t>::max() ||
      payload.size() > std::numeric_limits<std::uint16_t>::max()) {
    return false;
  }

  SocketHandle socket{Connect(static_cast<std::uint16_t>(port))};
  if (!socket) {
    return false;
  }
  const auto handshake =
      "GET " + std::string{url.substr(pathStart)} +
      " HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) +
      "\r\n"
      "Upgrade: websocket\r\nConnection: Upgrade\r\n"
      "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
      "Sec-WebSocket-Version: 13\r\n\r\n";
  if (!SendAll(socket.Get(), handshake) ||
      ReadHeaders(socket.Get()).find("101 Switching Protocols") ==
          std::string::npos) {
    return false;
  }

  std::array<std::uint8_t, 4> mask{};
  std::random_device random;
  for (auto& byte : mask) {
    byte = static_cast<std::uint8_t>(random());
  }
  std::string frame;
  frame.reserve(payload.size() + 8);
  frame.push_back(static_cast<char>(0x81));
  if (payload.size() < 126) {
    frame.push_back(static_cast<char>(0x80 | payload.size()));
  } else {
    frame.push_back(static_cast<char>(0x80 | 126));
    frame.push_back(static_cast<char>((payload.size() >> 8) & 0xff));
    frame.push_back(static_cast<char>(payload.size() & 0xff));
  }
  for (auto byte : mask) {
    frame.push_back(static_cast<char>(byte));
  }
  for (std::size_t index = 0; index < payload.size(); ++index) {
    frame.push_back(static_cast<char>(
        static_cast<std::uint8_t>(payload[index]) ^ mask[index % mask.size()]));
  }
  return SendAll(socket.Get(), frame);
}

template <typename Sample>
bool SendPreview(std::string_view url, std::string_view driveType,
                 bool invalid = false, bool invalidMetadata = false) {
  std::vector<Sample> samples(2);
  samples[1].time = wpi::units::second_t{2.0};
  std::string encoded;
  wpi::util::StructArrayBuffer<Sample> buffer;
  buffer.Write(samples, [&encoded](std::span<const std::uint8_t> bytes) {
    wpi::util::Base64Encode(bytes, &encoded);
  });
  if (invalid) {
    encoded[0] = '!';
  }
  return SendProgressMessage(
      url, Json::object(
               "version", 1, "event", "incompleteTrajectory", "driveType",
               driveType, "sampleCount", samples.size(), "sampleStructType",
               std::string{wpi::util::GetStructTypeString<Sample>()},
               "sampleStructSize",
               wpi::util::GetStructSize<Sample>() + (invalidMetadata ? 1 : 0),
               "samplesBase64", encoded)
               .to_string());
}

int RunFakeGenerator(int argc, char** argv) {
  std::filesystem::path projectPath;
  std::filesystem::path trajectoryPath;
  std::filesystem::path outputPath;
  std::string progressUrl;
  for (int index = 1; index + 1 < argc; ++index) {
    const std::string_view argument{argv[index]};
    if (argument == "--chor") {
      projectPath = std::filesystem::u8path(argv[++index]);
    } else if (argument == "--trajectory") {
      trajectoryPath = std::filesystem::u8path(argv[++index]);
    } else if (argument == "--output") {
      outputPath = std::filesystem::u8path(argv[++index]);
    } else if (argument == "--progress-url") {
      progressUrl = argv[++index];
    }
  }
  if (projectPath.empty() || trajectoryPath.empty() || outputPath.empty()) {
    return EXIT_FAILURE;
  }
  try {
    auto project =
        Json::parse_or_throw(ReadFileContents(projectPath)).get<Project>();
    auto trajectory = Json::parse_or_throw(ReadFileContents(trajectoryPath))
                          .get<Trajectory>();
    trajectory.config = project.config;
    trajectory.snapshot = trajectory.params;
    TrajectoryOutput output;
    output.waypoints.resize(trajectory.params.waypoints.size(), 0.0);
    output.splits = {0};
    output.trajectory = std::optional<wpi::math::HolonomicTrajectory>{
        wpi::math::HolonomicTrajectory{std::vector<wpi::math::HolonomicSample>{
            wpi::math::HolonomicSample{}}}};
    trajectory.output = std::move(output);
    WinsockContext winsock;
    if (!winsock.ready) {
      return EXIT_FAILURE;
    }
    if (!progressUrl.empty() &&
        !SendProgressMessage(
            progressUrl,
            Json::object("version", 1, "event", "diagnostic", "payload",
                         Json::object("text", "fake generator progress"))
                .to_string())) {
      return EXIT_FAILURE;
    }
    const bool preview = trajectory.name == kHolonomicPreviewName ||
                         trajectory.name == kDifferentialPreviewName ||
                         trajectory.name == kInvalidPreviewName ||
                         trajectory.name == kInvalidPreviewMetadataName;
    if (preview && !progressUrl.empty()) {
      const bool sent =
          trajectory.name == kDifferentialPreviewName
              ? SendPreview<wpi::math::DifferentialSample>(progressUrl,
                                                           "Differential")
              : SendPreview<wpi::math::HolonomicSample>(
                    progressUrl, "Swerve",
                    trajectory.name == kInvalidPreviewName,
                    trajectory.name == kInvalidPreviewMetadataName);
      if (!sent ||
          !SendProgressMessage(
              progressUrl,
              Json::object("version", 1, "event", "diagnostic", "payload",
                           Json::object("text", "preview completed"))
                  .to_string())) {
        return EXIT_FAILURE;
      }
    }
    if (trajectory.name == kSlowGenerationName || preview) {
      std::this_thread::sleep_for(std::chrono::seconds{20});
    } else if (trajectory.name == kDelayedGenerationName) {
      std::this_thread::sleep_for(std::chrono::seconds{1});
    }
    std::ofstream file{outputPath, std::ios::binary};
    file << Json{trajectory}.to_string();
    return file ? EXIT_SUCCESS : EXIT_FAILURE;
  } catch (...) {
    return EXIT_FAILURE;
  }
}

class TemporaryDirectory {
 public:
  TemporaryDirectory() {
    std::random_device random;
    for (std::size_t attempt = 0; attempt < kTemporaryDirectoryAttempts;
         ++attempt) {
      auto candidate = std::filesystem::temp_directory_path() /
                       ("choreo-application-api-" + std::to_string(random()) +
                        "-" + std::to_string(random()));
      std::error_code error;
      if (std::filesystem::create_directory(candidate, error)) {
        path_ = std::move(candidate);
        return;
      }
      if (error && error != std::errc::file_exists) {
        throw std::runtime_error("cannot create temporary test directory: " +
                                 error.message());
      }
    }
    throw std::runtime_error("cannot create unique temporary test directory");
  }

  ~TemporaryDirectory() {
    std::error_code error;
    std::filesystem::remove_all(path_, error);
  }

  const std::filesystem::path& Path() const { return path_; }

 private:
  std::filesystem::path path_;
};

enum class PickerMode { SelectImmediately, CancelImmediately, Deferred };

struct DeferredPicker {
  std::mutex mutex;
  ApplicationApi::ProjectPathCompletion completion;
};

class ApiTestFixture {
 public:
  explicit ApiTestFixture(const std::filesystem::path& executable,
                          PickerMode pickerMode = PickerMode::SelectImmediately,
                          bool openProjectAtStartup = false,
                          std::size_t maxGenerationWorkers = 0,
                          bool cancelSavePrompt = false)
      : projectPath_{directory_.Path() / kProjectFileName},
        trajectoryPath_{directory_.Path() / kTrajectoryFileName},
        saveProjectPath_{directory_.Path() / kSavedUntitledProjectFileName},
        deferredPicker_{std::make_shared<DeferredPicker>()} {
    Require(winsock_.ready, "Winsock initialization failed");
    WriteInitialDocuments();
    ApplicationApi::Options options;
    options.generatorExecutable = std::filesystem::absolute(executable);
    options.maxGenerationWorkers = maxGenerationWorkers;
    if (openProjectAtStartup) {
      options.initialProjectPath = projectPath_;
    }
    options.promptForProjectPath = [path = projectPath_, pickerMode,
                                    deferred = deferredPicker_](auto complete) {
      if (pickerMode == PickerMode::CancelImmediately) {
        complete(std::nullopt);
      } else if (pickerMode == PickerMode::SelectImmediately) {
        complete(path);
      } else {
        std::scoped_lock lock{deferred->mutex};
        deferred->completion = std::move(complete);
      }
    };
    options.promptForSavePath = [path = saveProjectPath_,
                                 cancelSavePrompt](auto complete) {
      complete(cancelSavePrompt ? std::nullopt
                                : std::optional<std::filesystem::path>{path});
    };
    application_ =
        std::make_unique<ApplicationApi>(server_, std::move(options));
    server_.Start();
  }

  ApiTestFixture(const ApiTestFixture&) = delete;
  ApiTestFixture& operator=(const ApiTestFixture&) = delete;

  ~ApiTestFixture() {
    application_.reset();
    server_.Stop();
  }

  std::uint16_t Port() const { return server_.Port(); }
  const std::filesystem::path& ProjectPath() const { return projectPath_; }
  const std::filesystem::path& TrajectoryPath() const {
    return trajectoryPath_;
  }
  const std::filesystem::path& SaveProjectPath() const {
    return saveProjectPath_;
  }

  std::pair<int, std::string> OpenPicker() const {
    return HttpRequest(Port(), "POST", kSessionOpenPath,
                       Json::object("source", "picker").to_string());
  }

  std::pair<int, std::string> OpenPath(
      const std::filesystem::path& path) const {
    return HttpRequest(
        Port(), "POST", kSessionOpenPath,
        Json::object("source", "path", "path", path.string()).to_string());
  }

  std::pair<int, std::string> NewSession(const std::filesystem::path& path,
                                         const Json& project) const {
    const auto body =
        Json::object("projectPath", path.string(), "project", project)
            .to_string();
    const auto headers =
        "Idempotency-Key: " + std::string{kNewSessionIdempotencyKey} + "\r\n";
    return HttpRequest(Port(), "POST", kSessionNewPath, body, headers);
  }

  std::pair<int, std::string> NewSessionWithoutPath(const Json& project) const {
    const auto body = Json::object("project", project).to_string();
    const auto headers =
        "Idempotency-Key: " + std::string{kNewSessionIdempotencyKey} + "\r\n";
    return HttpRequest(Port(), "POST", kSessionNewPath, body, headers);
  }

  std::pair<int, std::string> SaveSession() const {
    return HttpRequest(Port(), "POST", kSavePath, {});
  }

  std::pair<int, std::string> CreateTrajectory(
      std::string_view projectId, const Json& trajectory,
      std::uint64_t revision, std::string_view idempotencyKey) const {
    const auto path =
        "/api/v1/projects/" + std::string{projectId} + "/trajectories";
    const auto headers =
        "If-Match: \"revision-" + std::to_string(revision) + "\"\r\n" +
        "Idempotency-Key: " + std::string{idempotencyKey} + "\r\n";
    return HttpRequest(Port(), "POST", path, trajectory.to_string(), headers,
                       "application/json");
  }

  std::pair<int, std::string> Snapshot() const {
    return HttpRequest(Port(), "GET", kSnapshotPath, {});
  }

  std::pair<int, std::string> SessionStatus() const {
    return HttpRequest(Port(), "GET", kSessionStatusPath, {});
  }

  std::pair<int, std::string> GetTrajectory(
      std::string_view projectId, std::string_view trajectoryId) const {
    const auto path = "/api/v1/projects/" + std::string{projectId} +
                      "/trajectories/" + std::string{trajectoryId};
    return HttpRequest(Port(), "GET", path, {});
  }

  std::pair<int, std::string> GetProject(std::string_view projectId) const {
    const auto path = "/api/v1/projects/" + std::string{projectId};
    return HttpRequest(Port(), "GET", path, {});
  }

  std::pair<int, std::string> ListTrajectories(
      std::string_view projectId) const {
    const auto path =
        "/api/v1/projects/" + std::string{projectId} + "/trajectories";
    return HttpRequest(Port(), "GET", path, {});
  }

  std::pair<int, std::string> GetTrajectorySubresource(
      std::string_view projectId, std::string_view trajectoryId,
      std::string_view resource) const {
    const auto path = "/api/v1/projects/" + std::string{projectId} +
                      "/trajectories/" + std::string{trajectoryId} + "/" +
                      std::string{resource};
    return HttpRequest(Port(), "GET", path, {});
  }

  std::pair<int, std::string> GetTrajectorySubresourceItem(
      std::string_view projectId, std::string_view trajectoryId,
      std::string_view resource, std::string_view itemId) const {
    const auto path = "/api/v1/projects/" + std::string{projectId} +
                      "/trajectories/" + std::string{trajectoryId} + "/" +
                      std::string{resource} + "/" + std::string{itemId};
    return HttpRequest(Port(), "GET", path, {});
  }

  std::pair<int, std::string> Save() const {
    return HttpRequest(Port(), "POST", kSavePath, "{}");
  }

  std::pair<int, std::string> PatchProject(
      std::string_view projectId, const Json& patch, std::uint64_t revision,
      std::string_view idempotencyKey) const {
    const auto path = "/api/v1/projects/" + std::string{projectId};
    const auto headers =
        "If-Match: \"revision-" + std::to_string(revision) + "\"\r\n" +
        "Idempotency-Key: " + std::string{idempotencyKey} + "\r\n";
    return HttpRequest(Port(), "PATCH", path, patch.to_string(), headers,
                       "application/merge-patch+json");
  }

  std::pair<int, std::string> PatchVariable(
      std::string_view projectId, std::string_view variableId,
      const Json& patch, std::uint64_t revision,
      std::string_view idempotencyKey) const {
    const auto path = "/api/v1/projects/" + std::string{projectId} +
                      "/variables/" + std::string{variableId};
    const auto headers =
        "If-Match: \"revision-" + std::to_string(revision) + "\"\r\n" +
        "Idempotency-Key: " + std::string{idempotencyKey} + "\r\n";
    return HttpRequest(Port(), "PATCH", path, patch.to_string(), headers,
                       "application/merge-patch+json");
  }

  std::pair<int, std::string> PatchTrajectory(
      std::string_view projectId, std::string_view trajectoryId,
      const Json& patch, std::uint64_t revision,
      std::string_view idempotencyKey) const {
    const auto path = "/api/v1/projects/" + std::string{projectId} +
                      "/trajectories/" + std::string{trajectoryId};
    const auto headers =
        "If-Match: \"revision-" + std::to_string(revision) + "\"\r\n" +
        "Idempotency-Key: " + std::string{idempotencyKey} + "\r\n";
    return HttpRequest(Port(), "PATCH", path, patch.to_string(), headers,
                       "application/merge-patch+json");
  }

  std::pair<int, std::string> DeleteTrajectory(
      std::string_view projectId, std::string_view trajectoryId,
      std::uint64_t revision, std::string_view idempotencyKey) const {
    const auto path = "/api/v1/projects/" + std::string{projectId} +
                      "/trajectories/" + std::string{trajectoryId};
    const auto headers =
        "If-Match: \"revision-" + std::to_string(revision) + "\"\r\n" +
        "Idempotency-Key: " + std::string{idempotencyKey} + "\r\n";
    return HttpRequest(Port(), "DELETE", path, {}, headers);
  }

  std::pair<int, std::string> MutateSubresource(
      std::string_view method, std::string_view resource,
      std::optional<std::string_view> itemId, std::string_view body,
      std::string_view contentType, std::uint64_t revision,
      std::string_view idempotencyKey) const {
    auto path = "/api/v1/projects/" + std::string{kTestProjectUuid} +
                "/trajectories/" + std::string{kTestTrajectoryUuid} + "/" +
                std::string{resource};
    if (itemId) {
      path += "/" + std::string{*itemId};
    }
    const auto headers =
        "If-Match: \"revision-" + std::to_string(revision) + "\"\r\n" +
        "Idempotency-Key: " + std::string{idempotencyKey} + "\r\n";
    return HttpRequest(Port(), method, path, body, headers, contentType);
  }

  std::pair<int, std::string> HistoryAction(
      std::string_view action, std::uint64_t revision,
      std::string_view idempotencyKey) const {
    const auto path = "/api/v1/session/" + std::string{action};
    const auto headers =
        "If-Match: \"revision-" + std::to_string(revision) + "\"\r\n" +
        "Idempotency-Key: " + std::string{idempotencyKey} + "\r\n";
    return HttpRequest(Port(), "POST", path, {}, headers);
  }

  void CompletePicker(std::optional<std::filesystem::path> path) const {
    ApplicationApi::ProjectPathCompletion completion;
    {
      std::scoped_lock lock{deferredPicker_->mutex};
      completion = std::move(deferredPicker_->completion);
    }
    Require(static_cast<bool>(completion),
            "deferred picker callback should be available");
    completion(std::move(path));
  }

  SocketHandle ConnectEvents() const {
    SocketHandle socket{Connect(Port())};
    if (!socket) {
      return {};
    }
    const auto request =
        "GET " + std::string{kEventsPath} +
        " HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(Port()) +
        "\r\n"
        "Upgrade: websocket\r\nConnection: Upgrade\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
        "Sec-WebSocket-Version: 13\r\n\r\n";
    if (!SendAll(socket.Get(), request) ||
        ReadHeaders(socket.Get()).find("101 Switching Protocols") ==
            std::string::npos) {
      return {};
    }
    return socket;
  }

 private:
  void WriteInitialDocuments() const {
    auto document = MakeTestDocument(MakeTestProject());
    document.project.name = "Project";
    auto evaluated = choreo::document::evaluation::EvaluateDocument(document);
    auto trajectory = evaluated.trajectories.at(kTestTrajectoryUuid);
    trajectory.name = "Path";
    std::ofstream projectFile{projectPath_, std::ios::binary};
    projectFile << Json{evaluated.project}.to_string();
    std::ofstream trajectoryFile{trajectoryPath_, std::ios::binary};
    trajectoryFile << Json{trajectory}.to_string();
    Require(projectFile.good() && trajectoryFile.good(),
            "could not write initial project/trajectory files");
  }

  WinsockContext winsock_;
  TemporaryDirectory directory_;
  std::filesystem::path projectPath_;
  std::filesystem::path trajectoryPath_;
  std::filesystem::path saveProjectPath_;
  ApiServer server_;
  std::unique_ptr<ApplicationApi> application_;
  std::shared_ptr<DeferredPicker> deferredPicker_;
};

std::string AcceptedOperationId(int status, std::string_view body,
                                std::string_view expectedOperation) {
  Require(status == kHttpAccepted,
          "session request should return HTTP 202 Accepted (HTTP " +
              std::to_string(status) + "): " + std::string{body});
  const auto accepted = Json::parse_or_throw(body);
  Require(accepted.at("accepted").get_bool(),
          "accepted response should indicate the operation was queued");
  Require(accepted.at("operation").get_string() == expectedOperation,
          "accepted response should identify its operation");
  return accepted.at("operationId").get_string();
}

Json WaitForSessionOperation(Socket socket, std::string_view operationId,
                             std::string_view operation,
                             std::string_view expectedStatus,
                             Json* sessionClosedEvent = nullptr) {
  for (std::size_t attempt = 0; attempt < kMaximumSessionOperationEvents;
       ++attempt) {
    const auto frame = ReadServerTextFrame(socket);
    Require(!frame.empty(), "expected a session operation event");
    const auto event = Json::parse_or_throw(frame);
    if (sessionClosedEvent != nullptr &&
        event.at("type").get_string() == "session.closed") {
      *sessionClosedEvent = event;
      continue;
    }
    if (event.at("type").get_string() != "session.operation" ||
        event.at("operationId").get_string() != operationId ||
        event.at("operation").get_string() != operation) {
      continue;
    }
    const auto status = event.at("status").get_string();
    if (status == "failed" && expectedStatus == "failed") {
      return event;
    }
    if (status == "failed") {
      throw std::runtime_error("session operation failed: " +
                               event.at("error").at("message").get_string());
    }
    if (status == expectedStatus) {
      return event;
    }
  }
  throw std::runtime_error("expected terminal session operation event");
}

Json WaitForDocumentChanged(Socket socket, std::uint64_t revision,
                            std::string_view requestId) {
  for (std::size_t attempt = 0; attempt < kMaximumSessionOperationEvents;
       ++attempt) {
    const auto frame = ReadServerTextFrame(socket);
    Require(!frame.empty(), "expected a committed document event");
    const auto event = Json::parse_or_throw(frame);
    if (event.at("type").get_string() != "document.changed" ||
        static_cast<std::uint64_t>(event.at("revision").get_number()) !=
            revision) {
      continue;
    }
    Require(event.at("projectId").get_string() == kTestProjectUuid,
            "document event should identify the active project");
    Require(event.at("requestId").get_string() == requestId,
            "document event should correlate the originating request");
    return event;
  }
  throw std::runtime_error("expected document revision event");
}

void TestPickerOpenLoadsProjectSnapshot(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::Deferred};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPicker();
  const auto operationId = AcceptedOperationId(openStatus, openBody, "open");
  fixture.CompletePicker(fixture.ProjectPath());
  WaitForSessionOperation(events.Get(), operationId, "open", "succeeded");

  const auto [snapshotStatus, snapshotBody] = fixture.Snapshot();
  Require(snapshotStatus == kHttpOk, "snapshot should return HTTP 200");
  const auto snapshot = Json::parse_or_throw(snapshotBody);
  Require(snapshot.at("project").at("uuid").get_string() == kTestProjectUuid,
          "snapshot should contain the selected project");
  const auto trajectories = snapshot.at("trajectories").get_array();
  Require(trajectories.size() == kExpectedTrajectoryCount,
          "snapshot should contain its trajectory");
  Require(trajectories.front().at("uuid").get_string() == kTestTrajectoryUuid,
          "snapshot should preserve trajectory identity");
}

void TestPickerCancellationLeavesSessionClosed(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::CancelImmediately};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPicker();
  const auto operationId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), operationId, "open", "cancelled");
  const auto [snapshotStatus, snapshotBody] = fixture.Snapshot();
  Require(snapshotStatus == kHttpConflict,
          "cancelled picker should not create a session");
  Require(Json::parse_or_throw(snapshotBody).at("code").get_string() ==
              "SESSION_NOT_OPEN",
          "closed session should report SESSION_NOT_OPEN");
}

void TestInvalidProjectPathIsRejected(const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  const auto invalidPath =
      fixture.ProjectPath().parent_path() / "not-project.txt";
  const auto [status, body] = fixture.OpenPath(invalidPath);
  Require(status == kHttpBadRequest, "non-.chor path should be rejected");
  Require(
      Json::parse_or_throw(body).at("code").get_string() == "VALIDATION_ERROR",
      "invalid path should report VALIDATION_ERROR");
}

void TestStartupProjectLoadsDocument(const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, true};
  const auto [snapshotStatus, snapshotBody] = fixture.Snapshot();
  Require(snapshotStatus == kHttpOk,
          "startup project should be available before serving requests");
  const auto snapshot = Json::parse_or_throw(snapshotBody);
  Require(snapshot.at("project").at("uuid").get_string() == kTestProjectUuid,
          "startup should load the requested project");
  Require(snapshot.at("trajectories").get_array().size() == 1,
          "startup should load sibling trajectory files");
  const auto [statusCode, statusBody] = fixture.SessionStatus();
  Require(statusCode == kHttpOk &&
              !Json::parse_or_throw(statusBody).at("dirty").get_bool(),
          "startup-loaded project should begin in a clean state");
}

void TestNewSessionCompletesAsynchronously(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto project =
      Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()));
  const auto newProjectPath =
      fixture.ProjectPath().parent_path() / kNewProjectFileName;
  const auto [status, responseBody] =
      fixture.NewSession(newProjectPath, project);
  const auto operationId = AcceptedOperationId(status, responseBody, "new");
  WaitForSessionOperation(events.Get(), operationId, "new", "succeeded");

  const auto [snapshotStatus, snapshotBody] = fixture.Snapshot();
  Require(snapshotStatus == kHttpOk,
          "new session should be available after its completion event");
  const auto snapshot = Json::parse_or_throw(snapshotBody);
  Require(snapshot.at("project").at("uuid").get_string() == kTestProjectUuid,
          "new session should load its supplied project");
  Require(snapshot.at("trajectories").get_array().empty(),
          "new session should begin without trajectories");
}

void TestUnsavedNewSessionUsesSavePicker(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto project =
      Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()));
  const auto [newStatus, newBody] = fixture.NewSessionWithoutPath(project);
  const auto newOperationId = AcceptedOperationId(newStatus, newBody, "new");
  WaitForSessionOperation(events.Get(), newOperationId, "new", "succeeded");
  Require(!Json::parse_or_throw(fixture.SessionStatus().second)
               .at("hasProjectPath")
               .get_bool(),
          "an untitled session should report that it needs a save path");

  const auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  const auto [createStatus, createBody] =
      fixture.CreateTrajectory(project.at("uuid").get_string(), trajectory, 0,
                               kCreateTrajectoryIdempotencyKey);
  Require(createStatus == 201,
          "new trajectory should be accepted before first project save: " +
              createBody);

  const auto [saveStatus, saveBody] = fixture.SaveSession();
  const auto saveOperationId =
      AcceptedOperationId(saveStatus, saveBody, "save");
  WaitForSessionOperation(events.Get(), saveOperationId, "save", "succeeded");

  Require(std::filesystem::is_regular_file(fixture.SaveProjectPath()),
          "first save should persist the project at the selected path");
  const auto savedTrajectoryPath =
      fixture.SaveProjectPath().parent_path() /
      (trajectory.at("uuid").get_string() + ".traj");
  Require(std::filesystem::is_regular_file(savedTrajectoryPath),
          "first save should persist trajectories created in memory");
  const auto [statusCode, statusBody] = fixture.SessionStatus();
  Require(statusCode == kHttpOk &&
              !Json::parse_or_throw(statusBody).at("dirty").get_bool() &&
              Json::parse_or_throw(statusBody).at("hasProjectPath").get_bool(),
          "saving an untitled project should clear its dirty state");
}

void TestUndoTrajectoryCreatedBeforeFirstSave(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto project =
      Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()));
  const auto [newStatus, newBody] = fixture.NewSessionWithoutPath(project);
  const auto newId = AcceptedOperationId(newStatus, newBody, "new");
  WaitForSessionOperation(events.Get(), newId, "new", "succeeded");
  const auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  const auto [createStatus, createBody] =
      fixture.CreateTrajectory(project.at("uuid").get_string(), trajectory, 0,
                               kCreateTrajectoryIdempotencyKey);
  Require(createStatus == 201,
          "creating the untitled trajectory should succeed");
  const auto [saveStatus, saveBody] = fixture.SaveSession();
  const auto saveId = AcceptedOperationId(saveStatus, saveBody, "save");
  WaitForSessionOperation(events.Get(), saveId, "save", "succeeded");

  const auto trajectoryPath = fixture.SaveProjectPath().parent_path() /
                              (trajectory.at("uuid").get_string() + ".traj");
  Require(std::filesystem::exists(trajectoryPath),
          "the first save should create the trajectory file");
  const auto revision = static_cast<std::uint64_t>(
      Json::parse_or_throw(createBody).at("revision").get_number());
  const auto [undoStatus, undoBody] =
      fixture.HistoryAction("undo", revision, kUndoIdempotencyKey);
  Require(undoStatus == kHttpOk && !std::filesystem::exists(trajectoryPath),
          "undo should archive a trajectory created before the first save");
  const auto undoRevision = static_cast<std::uint64_t>(
      Json::parse_or_throw(undoBody).at("revision").get_number());
  const auto [redoStatus, redoBody] =
      fixture.HistoryAction("redo", undoRevision, kRedoIdempotencyKey);
  Require(redoStatus == kHttpOk && std::filesystem::exists(trajectoryPath),
          "redo should restore the saved trajectory file");
}

void TestFirstSavePreservesConflictingTrajectoryAndAllowsRetry(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto project =
      Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()));
  const auto [newStatus, newBody] = fixture.NewSessionWithoutPath(project);
  const auto newId = AcceptedOperationId(newStatus, newBody, "new");
  WaitForSessionOperation(events.Get(), newId, "new", "succeeded");
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  const auto [firstStatus, firstBody] = fixture.CreateTrajectory(
      kTestProjectUuid, trajectory, 0, kCreateTrajectoryIdempotencyKey);
  Require(firstStatus == 201, "first trajectory should be created");
  const auto revision = static_cast<std::uint64_t>(
      Json::parse_or_throw(firstBody).at("revision").get_number());
  trajectory["uuid"] = kTestSecondTrajectoryUuid;
  const auto [secondStatus, secondBody] = fixture.CreateTrajectory(
      kTestProjectUuid, trajectory, revision, kTrajectoryPatchIdempotencyKey);
  Require(secondStatus == 201, "second trajectory should be created");

  const auto parent = fixture.SaveProjectPath().parent_path();
  const auto firstPath = parent / (std::string{kTestTrajectoryUuid} + ".traj");
  const auto conflictingPath =
      parent / (std::string{kTestSecondTrajectoryUuid} + ".traj");
  constexpr std::string_view replacement = "unrelated trajectory file";
  {
    std::ofstream file{conflictingPath, std::ios::binary};
    file << replacement;
    Require(file.good(), "conflicting trajectory file should be created");
  }
  const auto [saveStatus, saveBody] = fixture.SaveSession();
  const auto saveId = AcceptedOperationId(saveStatus, saveBody, "save");
  const auto failed =
      WaitForSessionOperation(events.Get(), saveId, "save", "failed");
  Require(failed.at("error").at("code").get_string() == "SAVE_FAILED",
          "the conflicting trajectory should cause a save failure");
  Require(ReadFileContents(conflictingPath) == replacement,
          "the first save must not overwrite an unrelated trajectory");
  Require(std::filesystem::exists(firstPath),
          "successful files from a partial save should be retained");
  std::filesystem::remove(conflictingPath);
  const auto [retryStatus, retryBody] = fixture.SaveSession();
  const auto retryId = AcceptedOperationId(retryStatus, retryBody, "save");
  WaitForSessionOperation(events.Get(), retryId, "save", "succeeded");
  Require(std::filesystem::is_regular_file(conflictingPath),
          "retry should save the remaining trajectory after collision removal");
}

void TestSaveAsDoesNotOverwriteUnrelatedTrajectory(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto directory = fixture.ProjectPath().parent_path() / "save-as";
  std::filesystem::create_directory(directory);
  const auto destination = directory / fixture.ProjectPath().filename();
  const auto conflictingPath = directory / fixture.TrajectoryPath().filename();
  constexpr std::string_view replacement = "unrelated trajectory file";
  {
    std::ofstream file{conflictingPath, std::ios::binary};
    file << replacement;
    Require(file.good(), "conflicting trajectory file should be created");
  }
  const auto [status, body] = HttpRequest(
      fixture.Port(), "POST", kSavePath,
      Json::object("projectPath", destination.string()).to_string());
  const auto id = AcceptedOperationId(status, body, "save");
  const auto failed =
      WaitForSessionOperation(events.Get(), id, "save", "failed");
  Require(failed.at("error").at("code").get_string() == "SAVE_FAILED",
          "save-as must report a conflicting trajectory file");
  Require(ReadFileContents(conflictingPath) == replacement,
          "save-as must not overwrite an unrelated trajectory");
}

void TestSessionStatusTracksProjectDirectory(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  Require(Json::parse_or_throw(fixture.SessionStatus().second)
              .at("projectDirectory")
              .is_null(),
          "a closed session must not expose a project directory");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto original = fixture.ProjectPath().parent_path().u8string();
  Require(
      Json::parse_or_throw(fixture.SessionStatus().second)
              .at("projectDirectory")
              .get_string() == std::string{original.begin(), original.end()},
      "an open session should report its project directory");
  const auto directory = fixture.ProjectPath().parent_path() / "save-as-status";
  std::filesystem::create_directory(directory);
  const auto destination = directory / fixture.ProjectPath().filename();
  const auto [status, body] = HttpRequest(
      fixture.Port(), "POST", kSavePath,
      Json::object("projectPath", destination.string()).to_string());
  const auto saveId = AcceptedOperationId(status, body, "save");
  WaitForSessionOperation(events.Get(), saveId, "save", "succeeded");
  const auto saved = directory.u8string();
  Require(Json::parse_or_throw(fixture.SessionStatus().second)
                  .at("projectDirectory")
                  .get_string() == std::string{saved.begin(), saved.end()},
          "save as should update the reported project directory");
}

void TestCloseSessionClearsSnapshot(const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto project =
      Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()));
  const auto [newStatus, newBody] =
      fixture.NewSession(fixture.ProjectPath(), project);
  const auto newOperationId = AcceptedOperationId(newStatus, newBody, "new");
  WaitForSessionOperation(events.Get(), newOperationId, "new", "succeeded");

  std::filesystem::remove(fixture.ProjectPath());
  const auto [closeStatus, closeBody] =
      HttpRequest(fixture.Port(), "POST", kSessionClosePath, {});
  const auto closeOperationId =
      AcceptedOperationId(closeStatus, closeBody, "close");
  Json closedEvent;
  WaitForSessionOperation(events.Get(), closeOperationId, "close", "succeeded",
                          &closedEvent);
  Require(closedEvent.at("type").get_string() == "session.closed" &&
              closedEvent.at("projectId").get_string() == kTestProjectUuid,
          "closing a session should publish its project identity");

  const auto [snapshotStatus, snapshotBody] = fixture.Snapshot();
  Require(snapshotStatus == kHttpConflict,
          "closed session should no longer have an available snapshot");
  Require(Json::parse_or_throw(snapshotBody).at("code").get_string() ==
              "SESSION_NOT_OPEN",
          "closed session should report SESSION_NOT_OPEN");
  Require(Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()))
                  .at("uuid")
                  .get_string() == kTestProjectUuid,
          "close should persist the project before releasing the session");
}

void TestSessionStatusTracksPersistenceRecovery(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");

  const auto [closedStatus, closedBody] = fixture.SessionStatus();
  Require(closedStatus == kHttpOk,
          "closed session status should return HTTP 200");
  auto status = Json::parse_or_throw(closedBody);
  Require(!status.at("open").get_bool() && status.at("projectId").is_null() &&
              status.at("revision").is_null() &&
              !status.at("dirty").get_bool() &&
              !status.at("persistenceBlocked").get_bool(),
          "closed session status should report no active document");

  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openOperationId =
      AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openOperationId, "open", "succeeded");
  const auto [cleanStatus, cleanBody] = fixture.SessionStatus();
  Require(cleanStatus == kHttpOk, "open session status should return HTTP 200");
  status = Json::parse_or_throw(cleanBody);
  Require(status.at("open").get_bool() &&
              status.at("projectId").get_string() == kTestProjectUuid &&
              !status.at("dirty").get_bool() &&
              !status.at("persistenceBlocked").get_bool(),
          "loaded session should be clean and writable");

  const auto revision =
      static_cast<std::uint64_t>(status.at("revision").get_number());
  std::filesystem::remove(fixture.ProjectPath());
  std::filesystem::create_directory(fixture.ProjectPath());
  const auto [patchStatus, patchBody] =
      fixture.PatchProject(kTestProjectUuid, Json::object("name", "Pending"),
                           revision, kFailedPatchIdempotencyKey);
  Require(patchStatus == 500 &&
              Json::parse_or_throw(patchBody).at("code").get_string() ==
                  "SAVE_FAILED",
          "failed persistence should reject the project mutation");
  const auto [blockedStatus, blockedBody] = fixture.SessionStatus();
  Require(blockedStatus == kHttpOk,
          "blocked session status should return HTTP 200");
  status = Json::parse_or_throw(blockedBody);
  Require(status.at("open").get_bool() && status.at("dirty").get_bool() &&
              status.at("persistenceBlocked").get_bool() &&
              static_cast<std::uint64_t>(status.at("revision").get_number()) ==
                  revision,
          "failed persistence should expose pending changes without advancing "
          "the published revision");

  std::filesystem::remove(fixture.ProjectPath());
  const auto [saveStatus, saveBody] = fixture.Save();
  const auto saveOperationId =
      AcceptedOperationId(saveStatus, saveBody, "save");
  WaitForSessionOperation(events.Get(), saveOperationId, "save", "succeeded");
  const auto [recoveredStatus, recoveredBody] = fixture.SessionStatus();
  Require(recoveredStatus == kHttpOk,
          "recovered session status should return HTTP 200");
  status = Json::parse_or_throw(recoveredBody);
  Require(status.at("open").get_bool() && !status.at("dirty").get_bool() &&
              !status.at("persistenceBlocked").get_bool() &&
              static_cast<std::uint64_t>(status.at("revision").get_number()) >
                  revision,
          "successful save should clear the persistence block and publish the "
          "pending revision");
}

void TestCloseSessionRetainsSessionWhenSaveFails(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto project =
      Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()));
  const auto [newStatus, newBody] =
      fixture.NewSession(fixture.ProjectPath(), project);
  const auto newOperationId = AcceptedOperationId(newStatus, newBody, "new");
  WaitForSessionOperation(events.Get(), newOperationId, "new", "succeeded");

  std::filesystem::remove(fixture.ProjectPath());
  std::filesystem::create_directory(fixture.ProjectPath());
  const auto [closeStatus, closeBody] =
      HttpRequest(fixture.Port(), "POST", kSessionClosePath, {});
  const auto closeOperationId =
      AcceptedOperationId(closeStatus, closeBody, "close");
  const auto closeEvent = WaitForSessionOperation(
      events.Get(), closeOperationId, "close", "failed");
  Require(closeEvent.at("error").at("code").get_string() == "SAVE_FAILED",
          "close should report the failed save");

  const auto [snapshotStatus, snapshotBody] = fixture.Snapshot();
  Require(snapshotStatus == kHttpOk,
          "session should remain open when saving before close fails");
  Require(!snapshotBody.empty(), "retained session should remain readable");
}

void TestSessionReplacementRetainsActiveSessionWhenSaveFails(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto project =
      Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()));
  const auto [initialNewStatus, initialNewBody] =
      fixture.NewSession(fixture.ProjectPath(), project);
  const auto initialNewOperationId =
      AcceptedOperationId(initialNewStatus, initialNewBody, "new");
  WaitForSessionOperation(events.Get(), initialNewOperationId, "new",
                          "succeeded");

  const auto alternateDirectory =
      fixture.ProjectPath().parent_path() / "alternate-project";
  std::filesystem::create_directory(alternateDirectory);
  const auto alternateProjectPath = alternateDirectory / kProjectFileName;
  std::filesystem::copy_file(fixture.ProjectPath(), alternateProjectPath);
  std::filesystem::copy_file(fixture.TrajectoryPath(),
                             alternateDirectory / kTrajectoryFileName);
  std::filesystem::remove(fixture.ProjectPath());
  std::filesystem::create_directory(fixture.ProjectPath());

  const auto [replacementStatus, replacementBody] =
      fixture.OpenPath(alternateProjectPath);
  const auto replacementOperationId =
      AcceptedOperationId(replacementStatus, replacementBody, "open");
  const auto replacementEvent = WaitForSessionOperation(
      events.Get(), replacementOperationId, "open", "failed");
  Require(replacementEvent.at("error").at("code").get_string() == "SAVE_FAILED",
          "open should report failure to persist the active session");

  const auto newProjectPath = alternateDirectory / kNewProjectFileName;
  const auto [replacementNewStatus, replacementNewBody] =
      fixture.NewSession(newProjectPath, project);
  const auto replacementNewOperationId =
      AcceptedOperationId(replacementNewStatus, replacementNewBody, "new");
  const auto newEvent = WaitForSessionOperation(
      events.Get(), replacementNewOperationId, "new", "failed");
  Require(newEvent.at("error").at("code").get_string() == "SAVE_FAILED",
          "new should report failure to persist the active session");

  const auto [snapshotStatus, snapshotBody] = fixture.Snapshot();
  Require(snapshotStatus == kHttpOk,
          "failed replacement should leave the active session readable");
  Require(Json::parse_or_throw(snapshotBody)
                  .at("project")
                  .at("uuid")
                  .get_string() == kTestProjectUuid,
          "failed replacement should preserve the original project");
}

void TestRemovedGeometryControlsRouteReturnsNotFound(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  const auto path = std::string{"/api/v1/projects/"} +
                    std::string{kTestProjectUuid} + "/geometry-controls";
  const auto status = HttpRequest(fixture.Port(), "POST", path, "{}").first;
  Require(status == kHttpNotFound,
          "removed geometry-controls route should return HTTP 404");
}

void TestTrajectoryReadReturnsDocumentAndRejectsUnknownIds(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openOperationId =
      AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openOperationId, "open", "succeeded");

  const auto [status, body] =
      fixture.GetTrajectory(kTestProjectUuid, kTestTrajectoryUuid);
  Require(status == kHttpOk, "existing trajectory should return HTTP 200");
  const auto trajectory = Json::parse_or_throw(body);
  Require(trajectory.at("uuid").get_string() == kTestTrajectoryUuid,
          "trajectory response should preserve the requested UUID");

  const auto [missingStatus, missingBody] =
      fixture.GetTrajectory(kTestProjectUuid, "missing-trajectory");
  Require(missingStatus == kHttpNotFound,
          "unknown trajectory should return HTTP 404");
  Require(Json::parse_or_throw(missingBody).at("code").get_string() ==
              "RESOURCE_NOT_FOUND",
          "unknown trajectory should report RESOURCE_NOT_FOUND");
}

void TestProjectReadReturnsActiveDocument(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openOperationId =
      AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openOperationId, "open", "succeeded");

  const auto [status, body] = fixture.GetProject(kTestProjectUuid);
  Require(status == kHttpOk, "existing project should return HTTP 200");
  Require(
      Json::parse_or_throw(body).at("uuid").get_string() == kTestProjectUuid,
      "project response should preserve the requested UUID");

  const auto [missingStatus, missingBody] =
      fixture.GetProject("missing-project");
  Require(missingStatus == kHttpNotFound,
          "unknown project should return HTTP 404");
  Require(Json::parse_or_throw(missingBody).at("code").get_string() ==
              "RESOURCE_NOT_FOUND",
          "unknown project should report RESOURCE_NOT_FOUND");
}

void TestTrajectoryCollectionReturnsRevisionAndItems(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openOperationId =
      AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openOperationId, "open", "succeeded");

  const auto [status, body] = fixture.ListTrajectories(kTestProjectUuid);
  Require(status == kHttpOk, "trajectory collection should return HTTP 200");
  const auto collection = Json::parse_or_throw(body);
  Require(collection.at("revision").get_number() >= 0,
          "trajectory collection should include the current revision");
  const auto trajectories = collection.at("items").get_array();
  Require(trajectories.size() == kExpectedTrajectoryCount,
          "trajectory collection should include the active trajectories");
  Require(trajectories.front().at("uuid").get_string() == kTestTrajectoryUuid,
          "trajectory collection should preserve trajectory identity");

  const auto [missingStatus, missingBody] =
      fixture.ListTrajectories("missing-project");
  Require(missingStatus == kHttpNotFound,
          "unknown project collection should return HTTP 404");
  Require(Json::parse_or_throw(missingBody).at("code").get_string() ==
              "RESOURCE_NOT_FOUND",
          "unknown project collection should report RESOURCE_NOT_FOUND");
}

void TestTrajectorySubresourceReads(const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openOperationId =
      AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openOperationId, "open", "succeeded");

  const auto [waypointStatus, waypointBody] = fixture.GetTrajectorySubresource(
      kTestProjectUuid, kTestTrajectoryUuid, "waypoints");
  Require(waypointStatus == kHttpOk,
          "waypoint collection should return HTTP 200");
  const auto waypoints =
      Json::parse_or_throw(waypointBody).at("items").get_array();
  Require(waypoints.size() == kExpectedSingleItemCollectionCount,
          "waypoint collection should contain the trajectory waypoint");
  const auto [singleWaypointStatus, singleWaypointBody] =
      fixture.GetTrajectorySubresourceItem(kTestProjectUuid,
                                           kTestTrajectoryUuid, "waypoints",
                                           kTestWaypointUuid);
  Require(singleWaypointStatus == kHttpOk,
          "existing waypoint should return HTTP 200");
  Require(Json::parse_or_throw(singleWaypointBody).at("uuid").get_string() ==
              kTestWaypointUuid,
          "waypoint response should preserve the requested UUID");

  const auto [constraintStatus, constraintBody] =
      fixture.GetTrajectorySubresource(kTestProjectUuid, kTestTrajectoryUuid,
                                       "constraints");
  Require(constraintStatus == kHttpOk,
          "constraint collection should return HTTP 200");
  Require(Json::parse_or_throw(constraintBody).at("items").get_array().size() ==
              kExpectedSingleItemCollectionCount,
          "constraint collection should contain the trajectory constraint");
  const auto [singleConstraintStatus, singleConstraintBody] =
      fixture.GetTrajectorySubresourceItem(kTestProjectUuid,
                                           kTestTrajectoryUuid, "constraints",
                                           kTestConstraintUuid);
  Require(singleConstraintStatus == kHttpOk,
          "existing constraint should return HTTP 200");
  Require(Json::parse_or_throw(singleConstraintBody).at("uuid").get_string() ==
              kTestConstraintUuid,
          "constraint response should preserve the requested UUID");

  const auto [eventStatus, eventBody] = fixture.GetTrajectorySubresource(
      kTestProjectUuid, kTestTrajectoryUuid, "event-markers");
  Require(eventStatus == kHttpOk,
          "event-marker collection should return HTTP 200");
  Require(Json::parse_or_throw(eventBody).at("items").get_array().size() ==
              kNoEvents,
          "event-marker collection should be empty when none are configured");
  const auto [missingEventStatus, missingEventBody] =
      fixture.GetTrajectorySubresourceItem(kTestProjectUuid,
                                           kTestTrajectoryUuid, "event-markers",
                                           "missing-event");
  Require(missingEventStatus == kHttpNotFound,
          "unknown event marker should return HTTP 404");
  Require(Json::parse_or_throw(missingEventBody).at("code").get_string() ==
              "RESOURCE_NOT_FOUND",
          "unknown event marker should report RESOURCE_NOT_FOUND");
}

void TestSaveRestoresPersistedProjectFiles(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPicker();
  const auto openOperationId =
      AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openOperationId, "open", "succeeded");

  {
    std::ofstream corruptProject{fixture.ProjectPath(),
                                 std::ios::binary | std::ios::trunc};
    std::ofstream corruptTrajectory{fixture.TrajectoryPath(),
                                    std::ios::binary | std::ios::trunc};
    corruptProject << "corrupt project";
    corruptTrajectory << "corrupt trajectory";
    Require(corruptProject.good() && corruptTrajectory.good(),
            "could not prepare save test files");
  }

  const auto [saveStatus, saveBody] = fixture.Save();
  const auto saveOperationId =
      AcceptedOperationId(saveStatus, saveBody, "save");
  WaitForSessionOperation(events.Get(), saveOperationId, "save", "succeeded");
  Require(Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()))
                  .at("uuid")
                  .get_string() == kTestProjectUuid,
          "save should restore the project document");
  Require(Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()))
                  .at("uuid")
                  .get_string() == kTestTrajectoryUuid,
          "save should restore the trajectory document");
}

void TestProjectAndTrajectoryPatches(const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openOperationId =
      AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openOperationId, "open", "succeeded");

  const auto [initialSnapshotStatus, initialSnapshotBody] = fixture.Snapshot();
  Require(initialSnapshotStatus == kHttpOk,
          "snapshot should be available before patching");
  const auto initialRevision = static_cast<std::uint64_t>(
      Json::parse_or_throw(initialSnapshotBody).at("revision").get_number());
  const auto projectPatch = Json::object("name", "Updated project");
  const auto [projectPatchStatus, projectPatchBody] =
      fixture.PatchProject(kTestProjectUuid, projectPatch, initialRevision,
                           kProjectPatchIdempotencyKey);
  Require(projectPatchStatus == kHttpOk,
          "project patch should return HTTP 200");
  const auto projectPatchResult = Json::parse_or_throw(projectPatchBody);
  const auto projectRevision = static_cast<std::uint64_t>(
      projectPatchResult.at("revision").get_number());
  Require(projectRevision == initialRevision + 1,
          "project patch should advance the document revision");
  WaitForDocumentChanged(events.Get(), projectRevision,
                         kProjectPatchIdempotencyKey);
  const auto [projectRetryStatus, projectRetryBody] =
      fixture.PatchProject(kTestProjectUuid, projectPatch, initialRevision,
                           kProjectPatchIdempotencyKey);
  Require(projectRetryStatus == projectPatchStatus &&
              projectRetryBody == projectPatchBody,
          "project patch retry should replay its original response");
  const auto [stalePatchStatus, stalePatchBody] = fixture.PatchProject(
      kTestProjectUuid, Json::object("name", "Stale project"), initialRevision,
      kStaleUndoIdempotencyKey);
  Require(stalePatchStatus == kHttpConflict,
          "project patch with a stale revision should return HTTP 409");
  Require(Json::parse_or_throw(stalePatchBody).at("code").get_string() ==
              "REVISION_CONFLICT",
          "stale project patch should report REVISION_CONFLICT");
  const auto [invalidPatchStatus, invalidPatchBody] =
      fixture.PatchProject(kTestProjectUuid, Json::object("uuid", "changed"),
                           projectRevision, kFailedPatchIdempotencyKey);
  Require(invalidPatchStatus == kHttpBadRequest,
          "project patch should reject immutable fields");
  Require(Json::parse_or_throw(invalidPatchBody).at("code").get_string() ==
              "VALIDATION_ERROR",
          "invalid project patch should report VALIDATION_ERROR");
  const auto [projectStatus, projectBody] =
      fixture.GetProject(kTestProjectUuid);
  Require(projectStatus == kHttpOk &&
              Json::parse_or_throw(projectBody).at("name").get_string() ==
                  "Updated project",
          "project patch should publish and persist the updated name");

  const auto [variablePatchStatus, variablePatchBody] = fixture.PatchVariable(
      kTestProjectUuid, kTestLengthVariableUuid,
      Json::object("name", "distance", "expression", "3 m"), projectRevision,
      kVariablePatchIdempotencyKey);
  Require(variablePatchStatus == kHttpOk,
          "variable patch should return HTTP 200");
  const auto variableRevision = static_cast<std::uint64_t>(
      Json::parse_or_throw(variablePatchBody).at("revision").get_number());
  WaitForDocumentChanged(events.Get(), variableRevision,
                         kVariablePatchIdempotencyKey);
  const auto [updatedProjectStatus, updatedProjectBody] =
      fixture.GetProject(kTestProjectUuid);
  const auto updatedProject = Json::parse_or_throw(updatedProjectBody);
  const auto& updatedVariable = updatedProject.at("variables")
                                    .at("variables")
                                    .at(kTestLengthVariableUuid);
  Require(updatedProjectStatus == kHttpOk &&
              updatedVariable.at("name").get_string() == "distance" &&
              updatedVariable.at("expression").get_string() == "3 m" &&
              updatedVariable.at("value").get_number() == 3.0,
          "variable patch should update and evaluate only the target variable");
  const auto [waypointStatus, waypointBody] =
      fixture.GetTrajectorySubresourceItem(kTestProjectUuid,
                                           kTestTrajectoryUuid, "waypoints",
                                           kTestWaypointUuid);
  Require(waypointStatus == kHttpOk &&
              Json::parse_or_throw(waypointBody)
                      .at("pose")
                      .at("exp")
                      .get_string()
                      .find("distance") != std::string::npos,
          "renaming a variable should rewrite trajectory references");

  const auto requestedOrder = Json::parse_or_throw(
      "[\"" + std::string{kTestTwiceVariableUuid} + "\",\"" +
      std::string{kTestLengthVariableUuid} + "\"]");
  const auto orderingPatch =
      Json::object("variables", Json::object("order", requestedOrder));
  const auto [orderingStatus, orderingBody] =
      fixture.PatchProject(kTestProjectUuid, orderingPatch, variableRevision,
                           kVariableOrderPatchIdempotencyKey);
  Require(orderingStatus == kHttpOk,
          "project patch should accept variable declaration order");
  const auto orderingRevision = static_cast<std::uint64_t>(
      Json::parse_or_throw(orderingBody).at("revision").get_number());
  const auto [orderedProjectStatus, orderedProjectBody] =
      fixture.GetProject(kTestProjectUuid);
  Require(orderedProjectStatus == kHttpOk &&
              Json::parse_or_throw(orderedProjectBody)
                      .at("variables")
                      .at("order") == requestedOrder,
          "variable declaration order should persist in the project snapshot");
  WaitForDocumentChanged(events.Get(), orderingRevision,
                         kVariableOrderPatchIdempotencyKey);

  const auto [trajectoryPatchStatus, trajectoryPatchBody] =
      fixture.PatchTrajectory(kTestProjectUuid, kTestTrajectoryUuid,
                              Json::object("name", "Updated trajectory"),
                              orderingRevision, kTrajectoryPatchIdempotencyKey);
  Require(trajectoryPatchStatus == kHttpOk,
          "trajectory patch should return HTTP 200");
  const auto trajectoryRevision = static_cast<std::uint64_t>(
      Json::parse_or_throw(trajectoryPatchBody).at("revision").get_number());
  WaitForDocumentChanged(events.Get(), trajectoryRevision,
                         kTrajectoryPatchIdempotencyKey);
  const auto [trajectoryStatus, trajectoryBody] =
      fixture.GetTrajectory(kTestProjectUuid, kTestTrajectoryUuid);
  Require(trajectoryStatus == kHttpOk &&
              Json::parse_or_throw(trajectoryBody).at("name").get_string() ==
                  "Updated trajectory",
          "trajectory patch should publish and persist the updated name");

  std::filesystem::remove(fixture.TrajectoryPath());
  std::filesystem::create_directory(fixture.TrajectoryPath());
  const auto [failedPatchStatus, failedPatchBody] =
      fixture.PatchTrajectory(kTestProjectUuid, kTestTrajectoryUuid,
                              Json::object("name", "Pending trajectory"),
                              trajectoryRevision, kFailedPatchIdempotencyKey);
  Require(failedPatchStatus == 500,
          "trajectory patch should fail when persistence fails");
  Require(Json::parse_or_throw(failedPatchBody).at("code").get_string() ==
              "SAVE_FAILED",
          "failed trajectory patch should report SAVE_FAILED");
  const auto [unpublishedStatus, unpublishedBody] =
      fixture.GetTrajectory(kTestProjectUuid, kTestTrajectoryUuid);
  Require(unpublishedStatus == kHttpOk &&
              Json::parse_or_throw(unpublishedBody).at("name").get_string() ==
                  "Updated trajectory",
          "failed trajectory patch should not publish its candidate");

  std::filesystem::remove(fixture.TrajectoryPath());
  const auto [recoverySaveStatus, recoverySaveBody] = fixture.Save();
  const auto recoverySaveOperationId =
      AcceptedOperationId(recoverySaveStatus, recoverySaveBody, "save");
  WaitForSessionOperation(events.Get(), recoverySaveOperationId, "save",
                          "succeeded");
  const auto [recoveredStatus, recoveredBody] =
      fixture.GetTrajectory(kTestProjectUuid, kTestTrajectoryUuid);
  Require(recoveredStatus == kHttpOk &&
              Json::parse_or_throw(recoveredBody).at("name").get_string() ==
                  "Pending trajectory",
          "successful save should publish the persisted pending patch");
}

void TestInvalidWaypointExpressionDoesNotOverwriteFiles(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto operationId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), operationId, "open", "succeeded");

  const auto projectBefore = ReadFileContents(fixture.ProjectPath());
  const auto trajectoryBefore = ReadFileContents(fixture.TrajectoryPath());
  const auto [snapshotStatus, snapshotBody] = fixture.Snapshot();
  Require(snapshotStatus == kHttpOk, "snapshot should be available");
  const auto revision = static_cast<std::uint64_t>(
      Json::parse_or_throw(snapshotBody).at("revision").get_number());
  const auto patch =
      Json::object("pose", Json::object("exp", "Pose2d(length, 0 s, 0 rad)"));
  const auto [status, body] = fixture.MutateSubresource(
      "PATCH", "waypoints", kTestWaypointUuid, patch.to_string(),
      "application/merge-patch+json", revision, kPatchWaypointIdempotencyKey);
  Require(status == 422 && Json::parse_or_throw(body).at("code").get_string() ==
                               "VALIDATION_ERROR",
          "an invalid waypoint expression should be rejected");
  Require(ReadFileContents(fixture.ProjectPath()) == projectBefore &&
              ReadFileContents(fixture.TrajectoryPath()) == trajectoryBefore,
          "an invalid waypoint expression must not overwrite saved files");
  Require(fixture.Snapshot().second == snapshotBody,
          "an invalid waypoint expression must not change the snapshot");
}

void TestWaypointExpressionIsEvaluatedBeforeSaving(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto operationId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), operationId, "open", "succeeded");

  const auto snapshot = Json::parse_or_throw(fixture.Snapshot().second);
  const auto revision =
      static_cast<std::uint64_t>(snapshot.at("revision").get_number());
  const auto patch =
      Json::object("pose", Json::object("exp", "Pose2d(twice, 0 m, 0 rad)"));
  const auto [status, body] = fixture.MutateSubresource(
      "PATCH", "waypoints", kTestWaypointUuid, patch.to_string(),
      "application/merge-patch+json", revision, kPatchWaypointIdempotencyKey);
  Require(status == kHttpOk, "a valid waypoint expression should be accepted");
  const auto [waypointStatus, waypointBody] =
      fixture.GetTrajectorySubresourceItem(kTestProjectUuid,
                                           kTestTrajectoryUuid, "waypoints",
                                           kTestWaypointUuid);
  Require(waypointStatus == kHttpOk, "updated waypoint should be available");
  const auto saved =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  Require(saved.at("params").at("waypoints").get_array().front().at("pose") ==
              Json::parse_or_throw(waypointBody).at("pose"),
          "the saved expression and evaluated value must match the published "
          "waypoint");
}

void TestNamespacedVariableRenameUpdatesSavedExpressions(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto project = Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()));
  project["variables"]["variables"][kTestLengthVariableUuid]["namespacePath"] =
      "field";
  project["variables"]["variables"][kTestTwiceVariableUuid]["expression"] =
      "field.length * 2";
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["params"]["waypoints"][0]["pose"]["exp"] =
      "Pose2d(field.length, 0 m, 0 rad)";
  {
    std::ofstream projectFile{fixture.ProjectPath(), std::ios::binary};
    projectFile << project.to_string();
    Require(projectFile.good(), "could not prepare namespaced project");
    std::ofstream trajectoryFile{fixture.TrajectoryPath(), std::ios::binary};
    trajectoryFile << trajectory.to_string();
    Require(trajectoryFile.good(), "could not prepare namespaced trajectory");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  const auto [status, body] = fixture.PatchVariable(
      kTestProjectUuid, kTestLengthVariableUuid, Json::object("name", "width"),
      revision, kVariablePatchIdempotencyKey);
  Require(status == kHttpOk, "namespaced variable rename should succeed");
  const auto savedProject =
      Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()));
  const auto savedTrajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  Require(
      savedProject.at("variables")
                  .at("variables")
                  .at(kTestTwiceVariableUuid)
                  .at("expression")
                  .get_string() == "field.width * 2" &&
          savedTrajectory.at("params")
                  .at("waypoints")
                  .get_array()
                  .front()
                  .at("pose")
                  .at("exp")
                  .get_string() == "Pose2d(field.width, 0 m, 0 rad)",
      "renaming a namespaced variable should persist all editable references");
}

void TestDeletingTrajectorySupportsUndoRedoAndReopen(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto original = ReadFileContents(fixture.TrajectoryPath());
  auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  const auto [deleteStatus, deleteBody] =
      fixture.DeleteTrajectory(kTestProjectUuid, kTestTrajectoryUuid, revision,
                               kTrajectoryPatchIdempotencyKey);
  Require(deleteStatus == kHttpOk, "trajectory deletion should succeed");
  revision = static_cast<std::uint64_t>(
      Json::parse_or_throw(deleteBody).at("revision").get_number());
  Require(!std::filesystem::exists(fixture.TrajectoryPath()),
          "deleted trajectory must not remain discoverable as a path");
  bool archived = false;
  for (const auto& entry : std::filesystem::directory_iterator(
           fixture.ProjectPath().parent_path())) {
    if (entry.is_directory() &&
        entry.path().filename().string().starts_with(".choreo-deleted-")) {
      const auto backup = entry.path() / fixture.TrajectoryPath().filename();
      if (std::filesystem::exists(backup)) {
        archived = ReadFileContents(backup) == original;
      }
    }
  }
  Require(archived, "deleting a trajectory must retain its original file");
  const auto [undoStatus, undoBody] =
      fixture.HistoryAction("undo", revision, kUndoIdempotencyKey);
  Require(undoStatus == kHttpOk &&
              std::filesystem::exists(fixture.TrajectoryPath()),
          "undo must restore the trajectory file");
  revision = static_cast<std::uint64_t>(
      Json::parse_or_throw(undoBody).at("revision").get_number());
  const auto [redoStatus, redoBody] =
      fixture.HistoryAction("redo", revision, kRedoIdempotencyKey);
  Require(redoStatus == kHttpOk &&
              !std::filesystem::exists(fixture.TrajectoryPath()),
          "redo must archive the trajectory again");
  const auto [reopenStatus, reopenBody] =
      fixture.OpenPath(fixture.ProjectPath());
  const auto reopenId = AcceptedOperationId(reopenStatus, reopenBody, "open");
  WaitForSessionOperation(events.Get(), reopenId, "open", "succeeded");
  Require(Json::parse_or_throw(fixture.Snapshot().second)
              .at("trajectories")
              .get_array()
              .empty(),
          "reopening the project must not resurrect the deleted trajectory");
}

void TestUndoDeletionDoesNotOverwriteExistingFile(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  const auto [status, body] =
      fixture.DeleteTrajectory(kTestProjectUuid, kTestTrajectoryUuid, revision,
                               kTrajectoryPatchIdempotencyKey);
  Require(status == kHttpOk, "trajectory deletion should succeed");
  revision = static_cast<std::uint64_t>(
      Json::parse_or_throw(body).at("revision").get_number());
  constexpr std::string_view replacement = "unrelated file";
  {
    std::ofstream file{fixture.TrajectoryPath(), std::ios::binary};
    file << replacement;
    Require(file.good(), "could not prepare conflicting file");
  }
  const auto [undoStatus, undoBody] =
      fixture.HistoryAction("undo", revision, kUndoIdempotencyKey);
  Require(undoStatus == 500 &&
              Json::parse_or_throw(undoBody).at("code").get_string() ==
                  "SAVE_FAILED",
          "undo must report a conflicting file");
  Require(ReadFileContents(fixture.TrajectoryPath()) == replacement,
          "undo must never overwrite a file created after deletion");
  Require(
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number()) == revision,
      "a failed undo must not change the document revision");
}

void TestCreatedTrajectorySupportsUndoAndRedo(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["uuid"] = kTestSecondTrajectoryUuid;
  const auto createdPath = fixture.ProjectPath().parent_path() /
                           (std::string{kTestSecondTrajectoryUuid} + ".traj");
  const auto [createStatus, createBody] = fixture.CreateTrajectory(
      kTestProjectUuid, trajectory, revision, kTrajectoryPatchIdempotencyKey);
  Require(createStatus == 201 && std::filesystem::exists(createdPath),
          "creating a trajectory must persist its file");
  revision = static_cast<std::uint64_t>(
      Json::parse_or_throw(createBody).at("revision").get_number());
  const auto [undoStatus, undoBody] =
      fixture.HistoryAction("undo", revision, kUndoIdempotencyKey);
  Require(undoStatus == kHttpOk && !std::filesystem::exists(createdPath),
          "undoing creation must remove the path from the project");
  revision = static_cast<std::uint64_t>(
      Json::parse_or_throw(undoBody).at("revision").get_number());
  const auto [redoStatus, redoBody] =
      fixture.HistoryAction("redo", revision, kRedoIdempotencyKey);
  Require(redoStatus == kHttpOk && std::filesystem::exists(createdPath),
          "redoing creation must restore its file");
}

void TestCreatingTrajectoryDoesNotOverwriteExistingFile(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["uuid"] = kTestSecondTrajectoryUuid;
  const auto path = fixture.ProjectPath().parent_path() /
                    (std::string{kTestSecondTrajectoryUuid} + ".traj");
  constexpr std::string_view replacement = "unrelated file";
  {
    std::ofstream file{path, std::ios::binary};
    file << replacement;
    Require(file.good(), "could not prepare conflicting file");
  }
  const auto [status, body] = fixture.CreateTrajectory(
      kTestProjectUuid, trajectory, revision, kTrajectoryPatchIdempotencyKey);
  Require(status == 500 && Json::parse_or_throw(body).at("code").get_string() ==
                               "SAVE_FAILED",
          "creation must report a conflicting file");
  Require(ReadFileContents(path) == replacement,
          "creation must not overwrite an existing file");
  Require(
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number()) == revision,
      "failed creation must preserve the document revision");
}

void TestDeletingMissingTrajectoryFilePreservesDocument(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  std::filesystem::remove(fixture.TrajectoryPath());
  std::filesystem::create_directory(fixture.TrajectoryPath());
  const auto [status, body] =
      fixture.DeleteTrajectory(kTestProjectUuid, kTestTrajectoryUuid, revision,
                               kTrajectoryPatchIdempotencyKey);
  Require(status == 500 && Json::parse_or_throw(body).at("code").get_string() ==
                               "SAVE_FAILED",
          "deletion must report a missing trajectory file");
  Require(std::filesystem::is_directory(fixture.TrajectoryPath()),
          "deletion must not move an unrelated directory");
  const auto snapshot = Json::parse_or_throw(fixture.Snapshot().second);
  Require(static_cast<std::uint64_t>(snapshot.at("revision").get_number()) ==
                  revision &&
              snapshot.at("trajectories").get_array().size() == 1,
          "failed deletion must preserve the document and revision");
}

void TestCreatingTrajectorySavesNewNamedProject(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto project =
      Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()));
  const auto newDirectory = fixture.ProjectPath().parent_path() / "new-project";
  std::filesystem::create_directory(newDirectory);
  const auto newProjectPath = newDirectory / fixture.ProjectPath().filename();
  const auto [newStatus, newBody] = fixture.NewSession(newProjectPath, project);
  const auto newId = AcceptedOperationId(newStatus, newBody, "new");
  WaitForSessionOperation(events.Get(), newId, "new", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  const auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  const auto [status, body] = fixture.CreateTrajectory(
      kTestProjectUuid, trajectory, revision, kTrajectoryPatchIdempotencyKey);
  Require(status == 201 && std::filesystem::exists(newProjectPath),
          "creating the first trajectory must save a new named project");
}

void TestEventCommandReplacementAndRevisionSafety(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto operationId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), operationId, "open", "succeeded");
  auto snapshot = Json::parse_or_throw(fixture.Snapshot().second);
  const auto revision =
      static_cast<std::uint64_t>(snapshot.at("revision").get_number());
  auto marker = Json::object(
      "uuid", kCreatedEventUuid, "name", "Marker", "from",
      Json::object("target", "first", "targetTime", nullptr, "offset",
                   Json::object("exp", "0 s", "val", 0.0)),
      "event",
      Json::object("type", "named", "data", Json::object("name", "Intake")));
  const auto [createStatus, createBody] = fixture.MutateSubresource(
      "POST", "event-markers", std::nullopt, marker.to_string(),
      "application/json", revision, "event-command-create");
  Require(createStatus == 201, "command marker creation should succeed");
  const auto createRevision = static_cast<std::uint64_t>(
      Json::parse_or_throw(createBody).at("revision").get_number());
  marker["event"] = Json::object(
      "type", "wait", "data",
      Json::object("waitTime", Json::object("exp", "2 s", "val", 0.0)));
  auto patch = Json::object("events", std::vector<Json>{marker});
  const auto [status, body] =
      fixture.PatchTrajectory(kTestProjectUuid, kTestTrajectoryUuid, patch,
                              createRevision, "event-command-replace");
  Require(status == kHttpOk, "replacing a marker command should succeed");
  const auto saved =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  const auto& command = saved.at("events").get_array()[0].at("event");
  Require(command.at("type").get_string() == "wait" &&
              !command.at("data").contains("name") &&
              command.at("data").at("waitTime").at("val").get_number() == 2.0,
          "command replacement must discard stale data and evaluate the wait");
  const auto savedSnapshot = fixture.Snapshot().second;
  const auto [staleStatus, staleBody] =
      fixture.PatchTrajectory(kTestProjectUuid, kTestTrajectoryUuid, patch,
                              createRevision, "event-command-stale");
  Require(staleStatus == kHttpConflict &&
              Json::parse_or_throw(staleBody).at("code").get_string() ==
                  "REVISION_CONFLICT" &&
              fixture.Snapshot().second == savedSnapshot,
          "a stale event array must not overwrite newer changes");
  const auto nextRevision = static_cast<std::uint64_t>(
      Json::parse_or_throw(body).at("revision").get_number());
  marker["event"]["data"]["waitTime"]["exp"] = "1 m";
  patch = Json::object("events", std::vector<Json>{marker});
  const auto [invalidStatus, invalidBody] =
      fixture.PatchTrajectory(kTestProjectUuid, kTestTrajectoryUuid, patch,
                              nextRevision, "event-command-invalid");
  Require(invalidStatus == 422 &&
              Json::parse_or_throw(invalidBody).at("code").get_string() ==
                  "VALIDATION_ERROR" &&
              fixture.Snapshot().second == savedSnapshot &&
              Json::parse_or_throw(
                  ReadFileContents(fixture.TrajectoryPath())) == saved,
          "an invalid wait must not change the snapshot or saved trajectory");
}

void TestWaypointConstraintAndEventMarkerMutations(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openOperationId =
      AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openOperationId, "open", "succeeded");

  const auto revisionFromSnapshot = [&fixture] {
    const auto [status, body] = fixture.Snapshot();
    Require(status == kHttpOk, "snapshot should be available");
    return static_cast<std::uint64_t>(
        Json::parse_or_throw(body).at("revision").get_number());
  };
  const auto revisionFromMutation = [](const std::string& body) {
    return static_cast<std::uint64_t>(
        Json::parse_or_throw(body).at("revision").get_number());
  };

  auto snapshot = Json::parse_or_throw(fixture.Snapshot().second);
  auto waypoint = snapshot.at("trajectories")
                      .get_array()
                      .front()
                      .at("params")
                      .at("waypoints")
                      .get_array()
                      .front();
  waypoint["uuid"] = kCreatedWaypointUuid;
  const auto createWaypointBaseRevision = revisionFromSnapshot();
  auto [status, body] = fixture.MutateSubresource(
      "POST", "waypoints", std::nullopt, waypoint.to_string(),
      "application/json", createWaypointBaseRevision,
      kCreateWaypointIdempotencyKey);
  Require(status == 201, "waypoint creation should return HTTP 201");
  const auto createdWaypointRevision = revisionFromMutation(body);
  const auto [waypointRetryStatus, waypointRetryBody] =
      fixture.MutateSubresource("POST", "waypoints", std::nullopt,
                                waypoint.to_string(), "application/json",
                                createWaypointBaseRevision,
                                kCreateWaypointIdempotencyKey);
  Require(waypointRetryStatus == status && waypointRetryBody == body,
          "retrying waypoint creation should replay its original response");
  auto [waypointPatchStatus, waypointPatchBody] = fixture.MutateSubresource(
      "PATCH", "waypoints", kCreatedWaypointUuid,
      Json::object("intervals", 7).to_string(), "application/merge-patch+json",
      createdWaypointRevision, kPatchWaypointIdempotencyKey);
  Require(waypointPatchStatus == kHttpOk,
          "waypoint update should return HTTP 200");
  auto waypointRevision = revisionFromMutation(waypointPatchBody);
  auto [staleWaypointStatus, staleWaypointBody] = fixture.MutateSubresource(
      "PATCH", "waypoints", kCreatedWaypointUuid,
      Json::object("intervals", 8).to_string(), "application/merge-patch+json",
      createdWaypointRevision, kFailedPatchIdempotencyKey);
  Require(staleWaypointStatus == kHttpConflict &&
              Json::parse_or_throw(staleWaypointBody).at("code").get_string() ==
                  "REVISION_CONFLICT",
          "stale waypoint updates should be rejected");
  auto [waypointDeleteStatus, waypointDeleteBody] = fixture.MutateSubresource(
      "DELETE", "waypoints", kCreatedWaypointUuid, {}, {}, waypointRevision,
      kDeleteWaypointIdempotencyKey);
  Require(waypointDeleteStatus == kHttpOk,
          "waypoint deletion should return HTTP 200");
  waypointRevision = revisionFromMutation(waypointDeleteBody);
  auto waypointCollection = Json::parse_or_throw(
      fixture
          .GetTrajectorySubresource(kTestProjectUuid, kTestTrajectoryUuid,
                                    "waypoints")
          .second);
  Require(waypointCollection.at("items").get_array().size() ==
              kExpectedSingleItemCollectionCount,
          "waypoint deletion should remove only the selected waypoint");

  snapshot = Json::parse_or_throw(fixture.Snapshot().second);
  auto constraint = snapshot.at("trajectories")
                        .get_array()
                        .front()
                        .at("params")
                        .at("constraints")
                        .get_array()
                        .front();
  constraint["uuid"] = kCreatedConstraintUuid;
  auto [constraintCreateStatus, constraintCreateBody] =
      fixture.MutateSubresource("POST", "constraints", std::nullopt,
                                constraint.to_string(), "application/json",
                                waypointRevision,
                                kCreateConstraintIdempotencyKey);
  Require(constraintCreateStatus == 201,
          "constraint creation should return HTTP 201");
  const auto constraintRevision = revisionFromMutation(constraintCreateBody);
  auto [constraintPatchStatus, constraintPatchBody] = fixture.MutateSubresource(
      "PATCH", "constraints", kCreatedConstraintUuid,
      Json::object("enabled", false).to_string(),
      "application/merge-patch+json", constraintRevision,
      kPatchConstraintIdempotencyKey);
  Require(constraintPatchStatus == kHttpOk,
          "constraint update should return HTTP 200");
  auto [constraintDeleteStatus, constraintDeleteBody] =
      fixture.MutateSubresource("DELETE", "constraints", kCreatedConstraintUuid,
                                {}, {},
                                revisionFromMutation(constraintPatchBody),
                                kDeleteConstraintIdempotencyKey);
  Require(constraintDeleteStatus == kHttpOk,
          "constraint deletion should return HTTP 200");

  const auto event = Json::object(
      "uuid", kCreatedEventUuid, "name", "Added event", "from",
      Json::object("target", "first", "targetTime", nullptr, "offset",
                   Json::object("exp", "0 s", "val", 0.0)));
  auto [eventCreateStatus, eventCreateBody] = fixture.MutateSubresource(
      "POST", "event-markers", std::nullopt, event.to_string(),
      "application/json", revisionFromMutation(constraintDeleteBody),
      kCreateEventIdempotencyKey);
  Require(eventCreateStatus == 201,
          "event-marker creation should return HTTP 201");
  auto [eventPatchStatus, eventPatchBody] = fixture.MutateSubresource(
      "PATCH", "event-markers", kCreatedEventUuid,
      Json::object("name", "Renamed event").to_string(),
      "application/merge-patch+json", revisionFromMutation(eventCreateBody),
      kPatchEventIdempotencyKey);
  Require(eventPatchStatus == kHttpOk,
          "event-marker update should return HTTP 200");
  const auto [eventGetStatus, eventGetBody] =
      fixture.GetTrajectorySubresourceItem(kTestProjectUuid,
                                           kTestTrajectoryUuid, "event-markers",
                                           kCreatedEventUuid);
  Require(eventGetStatus == kHttpOk &&
              Json::parse_or_throw(eventGetBody).at("name").get_string() ==
                  "Renamed event",
          "event-marker update should be visible in the document snapshot");
  const auto [eventDeleteStatus, eventDeleteBody] = fixture.MutateSubresource(
      "DELETE", "event-markers", kCreatedEventUuid, {}, {},
      revisionFromMutation(eventPatchBody), kDeleteEventIdempotencyKey);
  Require(eventDeleteStatus == kHttpOk,
          "event-marker deletion should return HTTP 200");
  Require(Json::parse_or_throw(eventDeleteBody).at("revision").get_number() >
              revisionFromMutation(eventPatchBody),
          "successful resource mutations should advance the document revision");
}

std::pair<int, std::string> RequestGeneration(const ApiTestFixture& fixture,
                                              std::string_view trajectoryId,
                                              std::uint64_t revision,
                                              std::string_view key) {
  const auto path = "/api/v1/projects/" + std::string{kTestProjectUuid} +
                    "/trajectories/" + std::string{trajectoryId} +
                    "/generations";
  const auto headers = "If-Match: \"revision-" + std::to_string(revision) +
                       "\"\r\n" + "Idempotency-Key: " + std::string{key} +
                       "\r\n";
  return HttpRequest(fixture.Port(), "POST", path, "{}", headers);
}

void TestRunningGenerationStatusRestoresProgressAndCancellation(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, false, 1};
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["name"] = kSlowGenerationName;
  {
    std::ofstream file{fixture.TrajectoryPath(), std::ios::binary};
    file << trajectory.to_string();
    Require(file.good(), "could not prepare slow generator input");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  const auto [status, body] = RequestGeneration(fixture, kTestTrajectoryUuid,
                                                revision, kIdempotencyKey);
  Require(status == kHttpAccepted, "generation request should be accepted");
  const auto operationId =
      Json::parse_or_throw(body).at("operationId").get_string();
  bool receivedProgress = false;
  for (std::size_t index = 0; index < kMaximumGenerationEvents; ++index) {
    const auto frame = ReadServerTextFrame(events.Get());
    Require(!frame.empty(), "expected generation progress");
    const auto event = Json::parse_or_throw(frame);
    if (event.at("type").get_string() == "generation.progress") {
      receivedProgress = event.at("operationId").get_string() == operationId;
      break;
    }
  }
  Require(receivedProgress, "generator progress should identify its operation");
  const auto [statusCode, statusBody] = fixture.SessionStatus();
  const auto jobs =
      Json::parse_or_throw(statusBody).at("generations").get_array();
  Require(
      statusCode == kHttpOk && jobs.size() == 1 &&
          jobs.front().at("operationId").get_string() == operationId &&
          jobs.front().at("trajectoryId").get_string() == kTestTrajectoryUuid &&
          jobs.front().at("status").get_string() == "running" &&
          jobs.front().at("progress").at("message").get_string() ==
              "diagnostic",
      "session status should restore the running job and latest progress");
  const auto cancelPath = "/api/v1/projects/" + std::string{kTestProjectUuid} +
                          "/trajectories/" + std::string{kTestTrajectoryUuid} +
                          "/generations/" + operationId;
  Require(HttpRequest(fixture.Port(), "DELETE", cancelPath, {}).first ==
              kHttpAccepted,
          "running generation cancellation should be accepted");
}

void TestGenerationPreview(const std::filesystem::path& executable,
                           std::string_view name, bool valid,
                           bool differential) {
  ApiTestFixture fixture{executable};
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["name"] = name;
  auto input = trajectory.get<Trajectory>();
  TrajectoryOutput previousOutput;
  previousOutput.waypoints.resize(input.params.waypoints.size(), 0.0);
  previousOutput.splits = {0};
  previousOutput.trajectory = wpi::math::HolonomicTrajectory{
      std::vector<wpi::math::HolonomicSample>{wpi::math::HolonomicSample{}}};
  trajectory["snapshot"] = trajectory.at("params");
  trajectory["output"] = Json{previousOutput};
  {
    std::ofstream file{fixture.TrajectoryPath(), std::ios::binary};
    file << trajectory.to_string();
    Require(file.good(), "could not prepare preview generator input");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto snapshot = Json::parse_or_throw(fixture.Snapshot().second);
  const auto revision =
      static_cast<std::uint64_t>(snapshot.at("revision").get_number());
  const auto previous =
      snapshot.at("trajectories").get_array().front().at("output").to_string();
  const auto [status, body] = RequestGeneration(fixture, kTestTrajectoryUuid,
                                                revision, kIdempotencyKey);
  Require(status == kHttpAccepted, "generation request should be accepted");
  const auto operationId =
      Json::parse_or_throw(body).at("operationId").get_string();
  bool receivedFinalDiagnostic = false;
  for (std::size_t index = 0; index < kMaximumGenerationEvents; ++index) {
    const auto frame = ReadServerTextFrame(events.Get());
    Require(!frame.empty(), "expected preview progress");
    const auto event = Json::parse_or_throw(frame);
    if (event.at("type").get_string() == "generation.progress" &&
        event.at("message").get_string() == "diagnostic" &&
        event.at("data").at("payload").at("text").get_string() ==
            "preview completed") {
      receivedFinalDiagnostic = true;
      break;
    }
  }
  Require(receivedFinalDiagnostic, "preview diagnostic should arrive");
  const auto jobs = Json::parse_or_throw(fixture.SessionStatus().second)
                        .at("generations")
                        .get_array();
  Require(jobs.size() == 1, "preview generation should remain active");
  const auto& progress = jobs.front().at("progress");
  Require(progress.contains("samples") == valid,
          "only a valid preview should be retained after another update");
  if (valid) {
    const auto& samples = progress.at("samples").get_array();
    Require(samples.size() == 2 && samples[1].at("time").get_number() == 2.0,
            "preview samples should preserve their serialized timestamps");
    Require(samples[0].contains("leftVelocity") == differential,
            "preview samples should preserve their drivetrain type");
  }
  const auto cancelPath = "/api/v1/projects/" + std::string{kTestProjectUuid} +
                          "/trajectories/" + std::string{kTestTrajectoryUuid} +
                          "/generations/" + operationId;
  Require(HttpRequest(fixture.Port(), "DELETE", cancelPath, {}).first ==
              kHttpAccepted,
          "preview generation should be cancellable");
  bool cancelled = false;
  for (std::size_t index = 0; index < kMaximumGenerationEvents; ++index) {
    const auto frame = ReadServerTextFrame(events.Get());
    Require(!frame.empty(), "expected generation cancellation");
    const auto event = Json::parse_or_throw(frame);
    if (event.at("type").get_string() == "generation.finished" &&
        event.at("operationId").get_string() == operationId) {
      Require(event.at("status").get_string() == "cancelled",
              "preview generation should finish as cancelled");
      cancelled = true;
      break;
    }
  }
  Require(cancelled, "preview cancellation should finish");
  const auto afterCancellation = Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("trajectories")
                                     .get_array()
                                     .front()
                                     .at("output")
                                     .to_string();
  Require(afterCancellation == previous,
          "cancellation must preserve the last successful output");
}

void TestHolonomicGenerationPreview(const std::filesystem::path& executable) {
  TestGenerationPreview(executable, kHolonomicPreviewName, true, false);
}

void TestDifferentialGenerationPreview(
    const std::filesystem::path& executable) {
  TestGenerationPreview(executable, kDifferentialPreviewName, true, true);
}

void TestInvalidGenerationPreview(const std::filesystem::path& executable) {
  TestGenerationPreview(executable, kInvalidPreviewName, false, false);
}

void TestInvalidGenerationPreviewMetadata(
    const std::filesystem::path& executable) {
  TestGenerationPreview(executable, kInvalidPreviewMetadataName, false, false);
}

void TestDuplicateQueuedGenerationIsReplaced(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, false, 1};
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["name"] = kSlowGenerationName;
  {
    std::ofstream first{fixture.TrajectoryPath(), std::ios::binary};
    first << trajectory.to_string();
    Require(first.good(), "could not prepare running trajectory");
  }
  trajectory["uuid"] = kTestSecondTrajectoryUuid;
  {
    std::ofstream second{fixture.TrajectoryPath().parent_path() / "Second.traj",
                         std::ios::binary};
    second << trajectory.to_string();
    Require(second.good(), "could not prepare queued trajectory");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  Require(
      RequestGeneration(fixture, kTestTrajectoryUuid, revision, kIdempotencyKey)
              .first == kHttpAccepted,
      "first generation should occupy the worker");
  const auto [queuedStatus, queuedBody] =
      RequestGeneration(fixture, kTestSecondTrajectoryUuid, revision,
                        kProjectPatchIdempotencyKey);
  const auto [replacementStatus, replacementBody] =
      RequestGeneration(fixture, kTestSecondTrajectoryUuid, revision,
                        kTrajectoryPatchIdempotencyKey);
  Require(queuedStatus == kHttpAccepted && replacementStatus == kHttpAccepted,
          "queued generation and replacement should be accepted");
  const auto queuedId =
      Json::parse_or_throw(queuedBody).at("operationId").get_string();
  const auto replacementId =
      Json::parse_or_throw(replacementBody).at("operationId").get_string();
  Require(queuedId != replacementId,
          "queued replacement should get a new operation");
  const auto jobs = Json::parse_or_throw(fixture.SessionStatus().second)
                        .at("generations")
                        .get_array();
  const auto queued =
      std::find_if(jobs.begin(), jobs.end(), [&](const Json& job) {
        return job.at("trajectoryId").get_string() == kTestSecondTrajectoryUuid;
      });
  Require(jobs.size() == 2 && queued != jobs.end() &&
              queued->at("operationId").get_string() == replacementId &&
              queued->at("status").get_string() == "queued",
          "only the replacement should remain queued");
}

void TestUnrelatedProjectEditDoesNotCancelGeneration(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, false, 1};
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["name"] = kSlowGenerationName;
  {
    std::ofstream file{fixture.TrajectoryPath(), std::ios::binary};
    file << trajectory.to_string();
    Require(file.good(), "could not prepare running trajectory");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  const auto [generationStatus, generationBody] = RequestGeneration(
      fixture, kTestTrajectoryUuid, revision, kIdempotencyKey);
  Require(generationStatus == kHttpAccepted, "generation should be accepted");
  const auto operationId =
      Json::parse_or_throw(generationBody).at("operationId").get_string();
  const auto [patchStatus, patchBody] = fixture.PatchProject(
      kTestProjectUuid, Json::object("name", "Renamed project"), revision,
      kProjectPatchIdempotencyKey);
  Require(patchStatus == kHttpOk, "unrelated project edit should succeed");
  const auto jobs = Json::parse_or_throw(fixture.SessionStatus().second)
                        .at("generations")
                        .get_array();
  Require(jobs.size() == 1 &&
              jobs.front().at("operationId").get_string() == operationId &&
              jobs.front().at("status").get_string() == "running",
          "an unrelated edit must not cancel the running generation");
}

void TestRunningTrajectoryRejectsEdits(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, false, 1};
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["name"] = kSlowGenerationName;
  {
    std::ofstream file{fixture.TrajectoryPath(), std::ios::binary};
    file << trajectory.to_string();
    Require(file.good(), "could not prepare running trajectory");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  Require(
      RequestGeneration(fixture, kTestTrajectoryUuid, revision, kIdempotencyKey)
              .first == kHttpAccepted,
      "generation should be accepted");
  const auto [status, body] = fixture.MutateSubresource(
      "PATCH", "waypoints", kTestWaypointUuid,
      Json::object("intervals", 9).to_string(), "application/merge-patch+json",
      revision, kPatchWaypointIdempotencyKey);
  Require(status == 423 && Json::parse_or_throw(body).at("code").get_string() ==
                               "TRAJECTORY_LOCKED",
          "waypoint edits must be rejected while their trajectory is running");
  const auto [pathStatus, pathBody] = fixture.PatchTrajectory(
      kTestProjectUuid, kTestTrajectoryUuid, Json::object("name", "Renamed"),
      revision, kTrajectoryPatchIdempotencyKey);
  Require(pathStatus == 423 &&
              Json::parse_or_throw(pathBody).at("code").get_string() ==
                  "TRAJECTORY_LOCKED",
          "trajectory edits must be rejected while generation is running");
}

void TestRunningTrajectoryRejectsDeletion(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, false, 1};
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["name"] = kSlowGenerationName;
  {
    std::ofstream file{fixture.TrajectoryPath(), std::ios::binary};
    file << trajectory.to_string();
    Require(file.good(), "could not prepare running trajectory");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  Require(
      RequestGeneration(fixture, kTestTrajectoryUuid, revision, kIdempotencyKey)
              .first == kHttpAccepted,
      "generation should be accepted");
  const auto [status, body] =
      fixture.DeleteTrajectory(kTestProjectUuid, kTestTrajectoryUuid, revision,
                               kTrajectoryPatchIdempotencyKey);
  Require(status == 423 &&
              Json::parse_or_throw(body).at("code").get_string() ==
                  "TRAJECTORY_LOCKED" &&
              std::filesystem::exists(fixture.TrajectoryPath()),
          "running trajectories must not be deleted");
}

void TestCloseCancelsGenerationWhenSaveFails(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, false, 1};
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["name"] = kSlowGenerationName;
  {
    std::ofstream file{fixture.TrajectoryPath(), std::ios::binary};
    file << trajectory.to_string();
    Require(file.good(), "could not prepare running trajectory");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  Require(
      RequestGeneration(fixture, kTestTrajectoryUuid, revision, kIdempotencyKey)
              .first == kHttpAccepted,
      "generation should be accepted");
  std::filesystem::remove(fixture.ProjectPath());
  std::filesystem::create_directory(fixture.ProjectPath());
  const auto [patchStatus, patchBody] =
      fixture.PatchProject(kTestProjectUuid, Json::object("name", "Pending"),
                           revision, kProjectPatchIdempotencyKey);
  Require(patchStatus == 500, "project edit should create a save failure");
  const auto [closeStatus, closeBody] =
      HttpRequest(fixture.Port(), "POST", kSessionClosePath, {});
  const auto closeId = AcceptedOperationId(closeStatus, closeBody, "close");
  WaitForSessionOperation(events.Get(), closeId, "close", "failed");
  const auto status = Json::parse_or_throw(fixture.SessionStatus().second);
  Require(status.at("open").get_bool() &&
              status.at("generations").get_array().empty(),
          "a failed close must retain the session after cancelling its jobs");
}

void TestShutdownPromptsToSaveUntitledProject(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto project =
      Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()));
  const auto [newStatus, newBody] = fixture.NewSessionWithoutPath(project);
  const auto newId = AcceptedOperationId(newStatus, newBody, "new");
  WaitForSessionOperation(events.Get(), newId, "new", "succeeded");
  const auto [status, body] =
      HttpRequest(fixture.Port(), "POST", kSessionShutdownPath, "{}");
  const auto id = AcceptedOperationId(status, body, "shutdown");
  WaitForSessionOperation(events.Get(), id, "shutdown", "succeeded");
  Require(std::filesystem::exists(fixture.SaveProjectPath()),
          "shutdown should save an untitled project to the selected path");
  Require(!Json::parse_or_throw(fixture.SessionStatus().second)
               .at("open")
               .get_bool(),
          "successful shutdown should close the session");
}

void TestShutdownAcceptsDesktopSavePath(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto project =
      Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()));
  const auto [newStatus, newBody] = fixture.NewSessionWithoutPath(project);
  const auto newId = AcceptedOperationId(newStatus, newBody, "new");
  WaitForSessionOperation(events.Get(), newId, "new", "succeeded");
  const auto [status, body] =
      HttpRequest(fixture.Port(), "POST", kSessionShutdownPath,
                  Json::object("requestSavePath", true).to_string());
  const auto id = AcceptedOperationId(status, body, "shutdown");
  WaitForSessionOperation(events.Get(), id, "shutdown", "needs_save_path");
  const auto [resumeStatus, resumeBody] =
      HttpRequest(fixture.Port(), "POST", kSessionShutdownPath,
                  Json::object("resumeOperationId", id, "projectPath",
                               fixture.SaveProjectPath().string())
                      .to_string());
  const auto resumeId =
      AcceptedOperationId(resumeStatus, resumeBody, "shutdown");
  WaitForSessionOperation(events.Get(), resumeId, "shutdown", "succeeded");
  Require(std::filesystem::is_regular_file(fixture.SaveProjectPath()),
          "desktop-selected project path should be saved before shutdown");
}

void TestPreparedShutdownSavesAndKeepsSessionOpen(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  const auto project =
      Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()));
  const auto [newStatus, newBody] = fixture.NewSessionWithoutPath(project);
  WaitForSessionOperation(events.Get(),
                          AcceptedOperationId(newStatus, newBody, "new"), "new",
                          "succeeded");
  const auto [status, body] = HttpRequest(
      fixture.Port(), "POST", kSessionShutdownPath,
      Json::object("requestSavePath", true, "prepare", true).to_string());
  const auto id = AcceptedOperationId(status, body, "shutdown");
  WaitForSessionOperation(events.Get(), id, "shutdown", "needs_save_path");
  const auto [prepareStatus, prepareBody] = HttpRequest(
      fixture.Port(), "POST", kSessionShutdownPath,
      Json::object("resumeOperationId", id, "projectPath",
                   fixture.SaveProjectPath().string(), "prepare", true)
          .to_string());
  const auto prepared = WaitForSessionOperation(
      events.Get(), AcceptedOperationId(prepareStatus, prepareBody, "shutdown"),
      "shutdown", "succeeded");
  const auto session = Json::parse_or_throw(fixture.SessionStatus().second);
  Require(session.at("open").get_bool() && prepared.contains("revision") &&
              std::filesystem::is_regular_file(fixture.SaveProjectPath()),
          "prepared shutdown must save and preserve the session and revision");
  const auto [finishStatus, finishBody] = HttpRequest(
      fixture.Port(), "POST", kSessionShutdownPath,
      Json::object("resumeOperationId", id, "finish", true).to_string());
  WaitForSessionOperation(
      events.Get(), AcceptedOperationId(finishStatus, finishBody, "shutdown"),
      "shutdown", "succeeded");
  Require(!Json::parse_or_throw(fixture.SessionStatus().second)
               .at("open")
               .get_bool(),
          "finishing prepared shutdown should close the session");
}

void TestPreparedShutdownRejectsSubsequentEdits(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, true};
  auto events = fixture.ConnectEvents();
  const auto [status, body] =
      HttpRequest(fixture.Port(), "POST", kSessionShutdownPath,
                  Json::object("prepare", true).to_string());
  const auto id = AcceptedOperationId(status, body, "shutdown");
  const auto prepared =
      WaitForSessionOperation(events.Get(), id, "shutdown", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(prepared.at("revision").get_number());
  Require(fixture.PatchProject(kTestProjectUuid,
                               Json::object("name", "Changed during close"),
                               revision, kProjectPatchIdempotencyKey)
                  .first == kHttpOk,
          "edit after preparation should succeed");
  const auto [finishStatus, finishBody] = HttpRequest(
      fixture.Port(), "POST", kSessionShutdownPath,
      Json::object("resumeOperationId", id, "finish", true).to_string());
  const auto result = WaitForSessionOperation(
      events.Get(), AcceptedOperationId(finishStatus, finishBody, "shutdown"),
      "shutdown", "failed");
  Require(result.at("error").at("code").get_string() == "SESSION_CHANGED" &&
              Json::parse_or_throw(fixture.SessionStatus().second)
                  .at("open")
                  .get_bool(),
          "changed session must remain open after a stale prepared shutdown");
}

void TestCancelledDesktopShutdownPickerDiscardsUntitledProject(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto project =
      Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()));
  const auto [newStatus, newBody] = fixture.NewSessionWithoutPath(project);
  const auto newId = AcceptedOperationId(newStatus, newBody, "new");
  WaitForSessionOperation(events.Get(), newId, "new", "succeeded");
  const auto [status, body] =
      HttpRequest(fixture.Port(), "POST", kSessionShutdownPath,
                  Json::object("requestSavePath", true).to_string());
  const auto id = AcceptedOperationId(status, body, "shutdown");
  WaitForSessionOperation(events.Get(), id, "shutdown", "needs_save_path");
  const auto [resumeStatus, resumeBody] = HttpRequest(
      fixture.Port(), "POST", kSessionShutdownPath,
      Json::object("resumeOperationId", id, "discard", true).to_string());
  const auto resumeId =
      AcceptedOperationId(resumeStatus, resumeBody, "shutdown");
  WaitForSessionOperation(events.Get(), resumeId, "shutdown", "succeeded");
  Require(!std::filesystem::exists(fixture.SaveProjectPath()) &&
              !Json::parse_or_throw(fixture.SessionStatus().second)
                   .at("open")
                   .get_bool(),
          "cancelled desktop picker should close without saving");
}

void TestShutdownRejectsDesktopPickerAfterSessionChanges(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto project =
      Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()));
  const auto [newStatus, newBody] = fixture.NewSessionWithoutPath(project);
  const auto newId = AcceptedOperationId(newStatus, newBody, "new");
  WaitForSessionOperation(events.Get(), newId, "new", "succeeded");
  const auto [status, body] =
      HttpRequest(fixture.Port(), "POST", kSessionShutdownPath,
                  Json::object("requestSavePath", true).to_string());
  const auto id = AcceptedOperationId(status, body, "shutdown");
  WaitForSessionOperation(events.Get(), id, "shutdown", "needs_save_path");
  const auto [replaceStatus, replaceBody] =
      fixture.NewSessionWithoutPath(project);
  const auto replaceId = AcceptedOperationId(replaceStatus, replaceBody, "new");
  WaitForSessionOperation(events.Get(), replaceId, "new", "succeeded");
  const auto [resumeStatus, resumeBody] = HttpRequest(
      fixture.Port(), "POST", kSessionShutdownPath,
      Json::object("resumeOperationId", id, "discard", true).to_string());
  const auto resumeId =
      AcceptedOperationId(resumeStatus, resumeBody, "shutdown");
  const auto event =
      WaitForSessionOperation(events.Get(), resumeId, "shutdown", "failed");
  Require(event.at("error").at("code").get_string() == "SESSION_CHANGED",
          "stale picker must report a changed session");
  Require(Json::parse_or_throw(fixture.SessionStatus().second)
              .at("open")
              .get_bool(),
          "stale picker must not close the replacement session");
}

void TestShutdownWithCancelledSavePickerDiscardsUntitledProject(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, false, 1,
                         true};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto project =
      Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()));
  const auto [newStatus, newBody] = fixture.NewSessionWithoutPath(project);
  const auto newId = AcceptedOperationId(newStatus, newBody, "new");
  WaitForSessionOperation(events.Get(), newId, "new", "succeeded");
  const auto [status, body] =
      HttpRequest(fixture.Port(), "POST", kSessionShutdownPath, "{}");
  const auto id = AcceptedOperationId(status, body, "shutdown");
  WaitForSessionOperation(events.Get(), id, "shutdown", "succeeded");
  Require(!std::filesystem::exists(fixture.SaveProjectPath()) &&
              !Json::parse_or_throw(fixture.SessionStatus().second)
                   .at("open")
                   .get_bool(),
          "cancelling the save picker should close without saving");
}

void TestShutdownRequiresExplicitDiscardAfterSaveFailure(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  std::filesystem::remove(fixture.ProjectPath());
  std::filesystem::create_directory(fixture.ProjectPath());
  const auto [patchStatus, patchBody] =
      fixture.PatchProject(kTestProjectUuid, Json::object("name", "Pending"),
                           revision, kProjectPatchIdempotencyKey);
  Require(patchStatus == 500, "project edit should create a save failure");
  const auto [status, body] =
      HttpRequest(fixture.Port(), "POST", kSessionShutdownPath, "{}");
  const auto id = AcceptedOperationId(status, body, "shutdown");
  WaitForSessionOperation(events.Get(), id, "shutdown", "failed");
  Require(Json::parse_or_throw(fixture.SessionStatus().second)
              .at("open")
              .get_bool(),
          "shutdown must retain the session after save failure");
  const auto [discardStatus, discardBody] =
      HttpRequest(fixture.Port(), "POST", kSessionShutdownPath,
                  Json::object("discard", true).to_string());
  const auto discardId =
      AcceptedOperationId(discardStatus, discardBody, "shutdown");
  WaitForSessionOperation(events.Get(), discardId, "shutdown", "succeeded");
  Require(!Json::parse_or_throw(fixture.SessionStatus().second)
               .at("open")
               .get_bool(),
          "explicit discard should close after save failure");
}

void TestDeletingQueuedTrajectoryCancelsGeneration(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, false, 1};
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["name"] = kSlowGenerationName;
  {
    std::ofstream file{fixture.TrajectoryPath(), std::ios::binary};
    file << trajectory.to_string();
    Require(file.good(), "could not prepare running trajectory");
  }
  trajectory["uuid"] = kTestSecondTrajectoryUuid;
  {
    std::ofstream file{fixture.ProjectPath().parent_path() / "Second.traj",
                       std::ios::binary};
    file << trajectory.to_string();
    Require(file.good(), "could not prepare queued trajectory");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  Require(
      RequestGeneration(fixture, kTestTrajectoryUuid, revision, kIdempotencyKey)
                  .first == kHttpAccepted &&
          RequestGeneration(fixture, kTestSecondTrajectoryUuid, revision,
                            kProjectPatchIdempotencyKey)
                  .first == kHttpAccepted,
      "running and queued jobs should be accepted");
  const auto [status, body] =
      fixture.DeleteTrajectory(kTestProjectUuid, kTestSecondTrajectoryUuid,
                               revision, kTrajectoryPatchIdempotencyKey);
  Require(status == kHttpOk, "a queued trajectory should remain deletable");
  const auto jobs = Json::parse_or_throw(fixture.SessionStatus().second)
                        .at("generations")
                        .get_array();
  Require(jobs.size() == 1 && jobs.front().at("trajectoryId").get_string() ==
                                  kTestTrajectoryUuid,
          "deleting a queued trajectory must cancel only its generation");
}

void TestHistoryRejectsRunningTrajectoryChange(
    const std::filesystem::path& executable, bool redo) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, false, 1};
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["name"] = kSlowGenerationName;
  {
    std::ofstream file{fixture.TrajectoryPath(), std::ios::binary};
    file << trajectory.to_string();
    Require(file.good(), "could not prepare running trajectory");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  const auto [patchStatus, patchBody] = fixture.PatchTrajectory(
      kTestProjectUuid, kTestTrajectoryUuid,
      Json::object("params",
                   Json::object("targetDt", Json::object("exp", "0.03 s"))),
      revision, kTrajectoryPatchIdempotencyKey);
  Require(patchStatus == kHttpOk,
          "trajectory edit should succeed before generation");
  revision = static_cast<std::uint64_t>(
      Json::parse_or_throw(patchBody).at("revision").get_number());
  if (redo) {
    const auto [undoStatus, undoBody] =
        fixture.HistoryAction("undo", revision, kUndoIdempotencyKey);
    Require(undoStatus == kHttpOk, "preparing redo should succeed");
    revision = static_cast<std::uint64_t>(
        Json::parse_or_throw(undoBody).at("revision").get_number());
  }
  Require(
      RequestGeneration(fixture, kTestTrajectoryUuid, revision, kIdempotencyKey)
              .first == kHttpAccepted,
      "generation should be accepted");
  const auto before = fixture.Snapshot().second;
  const auto [status, body] =
      fixture.HistoryAction(redo ? "redo" : "undo", revision,
                            redo ? kRedoIdempotencyKey : kUndoIdempotencyKey);
  Require(status == 423 && Json::parse_or_throw(body).at("code").get_string() ==
                               "TRAJECTORY_LOCKED",
          "history must reject changes to a running trajectory");
  Require(fixture.Snapshot().second == before,
          "a rejected history action must preserve the snapshot and revision");
}

void TestUndoRejectsRunningTrajectoryChange(
    const std::filesystem::path& executable) {
  TestHistoryRejectsRunningTrajectoryChange(executable, false);
}

void TestRedoRejectsRunningTrajectoryChange(
    const std::filesystem::path& executable) {
  TestHistoryRejectsRunningTrajectoryChange(executable, true);
}

void TestHistoryAllowsUnrelatedChangeDuringGeneration(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, false, 1};
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["name"] = kSlowGenerationName;
  {
    std::ofstream file{fixture.TrajectoryPath(), std::ios::binary};
    file << trajectory.to_string();
    Require(file.good(), "could not prepare running trajectory");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  const auto [patchStatus, patchBody] =
      fixture.PatchProject(kTestProjectUuid, Json::object("name", "Renamed"),
                           revision, kProjectPatchIdempotencyKey);
  Require(patchStatus == kHttpOk, "project rename should succeed");
  revision = static_cast<std::uint64_t>(
      Json::parse_or_throw(patchBody).at("revision").get_number());
  Require(
      RequestGeneration(fixture, kTestTrajectoryUuid, revision, kIdempotencyKey)
              .first == kHttpAccepted,
      "generation should be accepted");
  const auto [status, body] =
      fixture.HistoryAction("undo", revision, kUndoIdempotencyKey);
  Require(
      status == kHttpOk,
      "unrelated project history should remain available during generation");
}

void TestUndoDependencyChangeCancelsGeneration(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, false, 1};
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["name"] = kSlowGenerationName;
  {
    std::ofstream file{fixture.TrajectoryPath(), std::ios::binary};
    file << trajectory.to_string();
    Require(file.good(), "could not prepare running trajectory");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  const auto [patchStatus, patchBody] =
      fixture.PatchVariable(kTestProjectUuid, kTestLengthVariableUuid,
                            Json::object("expression", "3 m"), revision,
                            kVariablePatchIdempotencyKey);
  Require(patchStatus == kHttpOk, "dependency change should succeed");
  revision = static_cast<std::uint64_t>(
      Json::parse_or_throw(patchBody).at("revision").get_number());
  Require(
      RequestGeneration(fixture, kTestTrajectoryUuid, revision, kIdempotencyKey)
              .first == kHttpAccepted,
      "generation should be accepted");
  const auto [status, body] =
      fixture.HistoryAction("undo", revision, kUndoIdempotencyKey);
  Require(status == kHttpOk, "undoing a shared dependency should succeed");
  const auto jobs = Json::parse_or_throw(fixture.SessionStatus().second)
                        .at("generations")
                        .get_array();
  Require(jobs.empty(),
          "undoing a dependency change must cancel the affected job");
}

void TestQueuedTrajectoryRemainsEditableAndInputEditCancelsJob(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, false, 1};
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["name"] = kSlowGenerationName;
  {
    std::ofstream first{fixture.TrajectoryPath(), std::ios::binary};
    first << trajectory.to_string();
    Require(first.good(), "could not prepare running trajectory");
  }
  trajectory["uuid"] = kTestSecondTrajectoryUuid;
  {
    std::ofstream second{fixture.TrajectoryPath().parent_path() / "Second.traj",
                         std::ios::binary};
    second << trajectory.to_string();
    Require(second.good(), "could not prepare queued trajectory");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  Require(
      RequestGeneration(fixture, kTestTrajectoryUuid, revision, kIdempotencyKey)
                  .first == kHttpAccepted &&
          RequestGeneration(fixture, kTestSecondTrajectoryUuid, revision,
                            kProjectPatchIdempotencyKey)
                  .first == kHttpAccepted,
      "running and queued jobs should be accepted");
  const auto [status, body] = fixture.PatchTrajectory(
      kTestProjectUuid, kTestSecondTrajectoryUuid,
      Json::object("params",
                   Json::object("targetDt", Json::object("exp", "0.03 s"))),
      revision, kTrajectoryPatchIdempotencyKey);
  Require(status == kHttpOk, "a queued trajectory must remain editable");
  const auto jobs = Json::parse_or_throw(fixture.SessionStatus().second)
                        .at("generations")
                        .get_array();
  Require(jobs.size() == 1 && jobs.front().at("trajectoryId").get_string() ==
                                  kTestTrajectoryUuid,
          "editing queued parameters must cancel only the queued job");
}

void TestDependencyEditCancelsGenerationEvenWhenValueIsUnchanged(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, false, 1};
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["name"] = kSlowGenerationName;
  {
    std::ofstream file{fixture.TrajectoryPath(), std::ios::binary};
    file << trajectory.to_string();
    Require(file.good(), "could not prepare running trajectory");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  Require(
      RequestGeneration(fixture, kTestTrajectoryUuid, revision, kIdempotencyKey)
              .first == kHttpAccepted,
      "generation should be accepted");
  const auto [patchStatus, patchBody] =
      fixture.PatchVariable(kTestProjectUuid, kTestLengthVariableUuid,
                            Json::object("expression", "1 m + 1 m"), revision,
                            kVariablePatchIdempotencyKey);
  Require(patchStatus == kHttpOk, "shared dependency edit should succeed");
  const auto jobs = Json::parse_or_throw(fixture.SessionStatus().second)
                        .at("generations")
                        .get_array();
  Require(jobs.empty(),
          "changing a referenced variable must cancel generation");
}

void TestConcurrentTrajectoriesBothCommit(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, false, 2};
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["name"] = kDelayedGenerationName;
  {
    std::ofstream first{fixture.TrajectoryPath(), std::ios::binary};
    first << trajectory.to_string();
    Require(first.good(), "could not prepare first trajectory");
  }
  trajectory["uuid"] = kTestSecondTrajectoryUuid;
  {
    std::ofstream second{fixture.TrajectoryPath().parent_path() / "Second.traj",
                         std::ios::binary};
    second << trajectory.to_string();
    Require(second.good(), "could not prepare second trajectory");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  Require(
      RequestGeneration(fixture, kTestTrajectoryUuid, revision, kIdempotencyKey)
                  .first == kHttpAccepted &&
          RequestGeneration(fixture, kTestSecondTrajectoryUuid, revision,
                            kProjectPatchIdempotencyKey)
                  .first == kHttpAccepted,
      "both trajectory generations should be accepted");
  std::set<std::string> succeeded;
  for (std::size_t index = 0;
       index < kMaximumGenerationEvents * 2 && succeeded.size() < 2; ++index) {
    const auto frame = ReadServerTextFrame(events.Get());
    Require(!frame.empty(), "expected concurrent generation events");
    const auto event = Json::parse_or_throw(frame);
    if (event.at("type").get_string() == "generation.finished") {
      Require(event.at("status").get_string() == "succeeded",
              "both concurrent generations should succeed");
      succeeded.insert(event.at("trajectoryId").get_string());
    }
  }
  Require(succeeded.contains(kTestTrajectoryUuid) &&
              succeeded.contains(kTestSecondTrajectoryUuid),
          "committing one result must not cancel the other trajectory");
}

void TestSelectionReprioritizesQueueWithoutStarvingFifo(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, false, 1};
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["name"] = kSlowGenerationName;
  {
    std::ofstream first{fixture.TrajectoryPath(), std::ios::binary};
    first << trajectory.to_string();
    Require(first.good(), "could not prepare running trajectory");
  }
  const std::array<std::string_view, 3> queuedIds{kTestSecondTrajectoryUuid,
                                                  kTestStandaloneTrajectoryUuid,
                                                  kTestWrongTrajectoryUuid};
  for (std::size_t index = 0; index < queuedIds.size(); ++index) {
    trajectory["uuid"] = queuedIds[index];
    std::ofstream file{fixture.TrajectoryPath().parent_path() /
                           ("Queued" + std::to_string(index) + ".traj"),
                       std::ios::binary};
    file << trajectory.to_string();
    Require(file.good(), "could not prepare queued trajectory");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  const auto [runningStatus, runningBody] = RequestGeneration(
      fixture, kTestTrajectoryUuid, revision, kIdempotencyKey);
  Require(runningStatus == kHttpAccepted, "first generation should start");
  const auto runningId =
      Json::parse_or_throw(runningBody).at("operationId").get_string();
  const std::array<std::string_view, 3> keys{kProjectPatchIdempotencyKey,
                                             kTrajectoryPatchIdempotencyKey,
                                             kVariablePatchIdempotencyKey};
  std::array<std::string, 3> operations;
  for (std::size_t index = 0; index < queuedIds.size(); ++index) {
    const auto [status, body] =
        RequestGeneration(fixture, queuedIds[index], revision, keys[index]);
    Require(status == kHttpAccepted, "queued generation should be accepted");
    operations[index] =
        Json::parse_or_throw(body).at("operationId").get_string();
  }
  const auto selectionPath =
      "/api/v1/projects/" + std::string{kTestProjectUuid} + "/selection";
  auto select = [&](std::string_view id) {
    return HttpRequest(fixture.Port(), "POST", selectionPath,
                       Json::object("trajectoryId", id).to_string())
        .first;
  };
  auto cancel = [&](std::string_view trajectoryId,
                    std::string_view operationId) {
    const auto path = "/api/v1/projects/" + std::string{kTestProjectUuid} +
                      "/trajectories/" + std::string{trajectoryId} +
                      "/generations/" + std::string{operationId};
    return HttpRequest(fixture.Port(), "DELETE", path, {}).first;
  };
  auto waitForRunning = [&](std::string_view expected) {
    for (int attempt = 0; attempt < 100; ++attempt) {
      const auto jobs = Json::parse_or_throw(fixture.SessionStatus().second)
                            .at("generations")
                            .get_array();
      for (const auto& job : jobs) {
        if (job.at("status").get_string() == "running") {
          return job.at("trajectoryId").get_string() == expected;
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds{20});
    }
    return false;
  };
  Require(select(queuedIds[2]) == kHttpOk &&
              cancel(kTestTrajectoryUuid, runningId) == kHttpAccepted,
          "selection and running cancellation should succeed");
  Require(waitForRunning(queuedIds[2]),
          "the currently selected queued trajectory should run next");
  Require(select(queuedIds[1]) == kHttpOk &&
              cancel(queuedIds[2], operations[2]) == kHttpAccepted,
          "selection should be changeable while a job runs");
  Require(waitForRunning(queuedIds[0]),
          "a FIFO job must run after a prioritized job to prevent starvation");
}

std::uint64_t GenerateOutput(ApiTestFixture& fixture,
                             const SocketHandle& events) {
  const auto [openStatus, openBody] = fixture.OpenPicker();
  const auto openOperationId =
      AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openOperationId, "open", "succeeded");

  const auto [snapshotStatus, snapshotBody] = fixture.Snapshot();
  Require(snapshotStatus == kHttpOk, "snapshot should return HTTP 200");
  const auto revision = static_cast<std::uint64_t>(
      Json::parse_or_throw(snapshotBody).at("revision").get_number());
  const auto generationPath = "/api/v1/projects/" +
                              std::string{kTestProjectUuid} + "/trajectories/" +
                              std::string{kTestTrajectoryUuid} + "/generations";
  const auto requestHeaders =
      "If-Match: \"revision-" + std::to_string(revision) + "\"\r\n" +
      "Idempotency-Key: " + std::string{kIdempotencyKey} + "\r\n";
  const auto [generationStatus, generationBody] = HttpRequest(
      fixture.Port(), "POST", generationPath,
      Json::object("options", Json::object()).to_string(), requestHeaders);
  Require(generationStatus == kHttpAccepted,
          "generation should return HTTP 202");
  const auto operationId =
      Json::parse_or_throw(generationBody).at("operationId").get_string();

  bool receivedQueued = false;
  bool receivedRunning = false;
  bool receivedProgress = false;
  bool receivedSuccess = false;
  for (std::size_t attempt = 0;
       attempt < kMaximumGenerationEvents && !receivedSuccess; ++attempt) {
    const auto frame = ReadServerTextFrame(events.Get());
    Require(!frame.empty(), "expected a generation event");
    const auto event = Json::parse_or_throw(frame);
    if (!event.contains("operationId") ||
        event.at("operationId").get_string() != operationId) {
      continue;
    }
    const auto type = event.at("type").get_string();
    if (type == "generation.status") {
      const auto status = event.at("status").get_string();
      receivedQueued = receivedQueued || status == "queued";
      receivedRunning = receivedRunning || status == "running";
    } else if (type == "generation.progress") {
      receivedProgress =
          receivedProgress ||
          event.at("data").at("event").get_string() == "diagnostic";
    } else if (type == "generation.finished") {
      receivedSuccess = event.at("status").get_string() == "succeeded";
    }
  }
  Require(receivedQueued, "accepted generation should publish queued status");
  Require(receivedRunning, "generation should publish its running status");
  Require(receivedProgress,
          "generator diagnostic should be forwarded as a progress event");
  Require(receivedSuccess, "generation should publish its successful result");
  Require(!Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()))
               .at("output")
               .is_null(),
          "generation should persist output before publishing success");
  const auto [generatedSnapshotStatus, generatedSnapshotBody] =
      fixture.Snapshot();
  Require(generatedSnapshotStatus == kHttpOk,
          "generated snapshot should return HTTP 200");
  return static_cast<std::uint64_t>(
      Json::parse_or_throw(generatedSnapshotBody).at("revision").get_number());
}

void TestGenerationPublishesStatusAndSavesOutput(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  GenerateOutput(fixture, events);
  const auto [saveStatus, saveBody] = fixture.Save();
  const auto saveOperationId =
      AcceptedOperationId(saveStatus, saveBody, "save");
  WaitForSessionOperation(events.Get(), saveOperationId, "save", "succeeded");
  Require(!Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()))
               .at("output")
               .is_null(),
          "saved trajectory should contain generated output");
}

void TestFailedGenerationSavePreservesPreviousOutput(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable, PickerMode::SelectImmediately, false, 1};
  auto trajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  trajectory["name"] = kDelayedGenerationName;
  {
    std::ofstream file{fixture.TrajectoryPath(), std::ios::binary};
    file << trajectory.to_string();
    Require(file.good(), "could not prepare delayed generator input");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto revision =
      static_cast<std::uint64_t>(Json::parse_or_throw(fixture.Snapshot().second)
                                     .at("revision")
                                     .get_number());
  Require(
      RequestGeneration(fixture, kTestTrajectoryUuid, revision, kIdempotencyKey)
              .first == kHttpAccepted,
      "generation should be accepted");
  const auto originalProject = ReadFileContents(fixture.ProjectPath());
  std::filesystem::remove(fixture.ProjectPath());
  std::filesystem::create_directory(fixture.ProjectPath());
  bool failed = false;
  for (int i = 0; i < 50 && !failed; ++i) {
    const auto frame = ReadServerTextFrame(events.Get());
    Require(!frame.empty(), "expected generation completion event");
    const auto event = Json::parse_or_throw(frame);
    if (event.at("type").get_string() == "generation.finished") {
      Require(event.at("status").get_string() == "failed",
              "a failed output save must report generation failure");
      failed = true;
    }
  }
  Require(failed, "generation failure should be reported");
  const auto snapshot = Json::parse_or_throw(fixture.Snapshot().second);
  Require(static_cast<std::uint64_t>(snapshot.at("revision").get_number()) ==
                  revision &&
              snapshot.at("trajectories")
                  .get_array()
                  .front()
                  .at("output")
                  .is_null(),
          "failed generation must not publish output or advance history");
  const auto savedTrajectory =
      Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()));
  Require(savedTrajectory.at("output").is_null(),
          "failed generation must restore the previous saved trajectory");
  std::filesystem::remove(fixture.ProjectPath());
  {
    std::ofstream projectFile{fixture.ProjectPath(), std::ios::binary};
    projectFile << originalProject;
    Require(projectFile.good(), "could not restore project fixture");
  }
  const auto [saveStatus, saveBody] = fixture.Save();
  const auto saveId = AcceptedOperationId(saveStatus, saveBody, "save");
  WaitForSessionOperation(events.Get(), saveId, "save", "succeeded");
  Require(Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()))
              .at("output")
              .is_null(),
          "recovering persistence must not save the discarded output");
  const auto [redoStatus, redoBody] =
      fixture.HistoryAction("redo", revision, kRedoIdempotencyKey);
  Require(redoStatus == kHttpConflict &&
              Json::parse_or_throw(redoBody).at("code").get_string() ==
                  "VALIDATION_ERROR",
          "failed output must not become available through redo");
}

void TestHistoryAndPersistenceLifecycle(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto generatedRevision = GenerateOutput(fixture, events);

  const auto [undoStatus, undoBody] =
      fixture.HistoryAction("undo", generatedRevision, kUndoIdempotencyKey);
  Require(undoStatus == kHttpOk, "undo should return HTTP 200");
  const auto undoResult = Json::parse_or_throw(undoBody);
  Require(undoResult.at("requestId").get_string() == kUndoIdempotencyKey,
          "undo should return its idempotency key as request ID");
  const auto undoRevision =
      static_cast<std::uint64_t>(undoResult.at("revision").get_number());
  const auto [undoneSnapshotStatus, undoneSnapshotBody] = fixture.Snapshot();
  Require(undoneSnapshotStatus == kHttpOk,
          "snapshot should be available after undo");
  Require(Json::parse_or_throw(undoneSnapshotBody)
              .at("trajectories")
              .get_array()
              .front()
              .at("output")
              .is_null(),
          "undo should remove generated output");
  Require(Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()))
              .at("output")
              .is_null(),
          "undo should persist the document before acknowledging");

  const auto [retryStatus, retryBody] =
      fixture.HistoryAction("undo", generatedRevision, kUndoIdempotencyKey);
  Require(retryStatus == undoStatus && retryBody == undoBody,
          "retrying undo with the same key should replay the original result");
  const auto [staleUndoStatus, staleUndoBody] = fixture.HistoryAction(
      "undo", generatedRevision, kStaleUndoIdempotencyKey);
  Require(staleUndoStatus == kHttpConflict,
          "undo with a stale revision should return HTTP 409");
  Require(Json::parse_or_throw(staleUndoBody).at("code").get_string() ==
              "REVISION_CONFLICT",
          "stale undo should report REVISION_CONFLICT");
  const auto [reusedKeyStatus, reusedKeyBody] =
      fixture.HistoryAction("redo", undoRevision, kUndoIdempotencyKey);
  Require(reusedKeyStatus == kHttpConflict,
          "reusing an undo key for redo should return HTTP 409");
  Require(Json::parse_or_throw(reusedKeyBody).at("code").get_string() ==
              "IDEMPOTENCY_KEY_REUSE",
          "cross-operation key reuse should be rejected");

  const auto [redoStatus, redoBody] =
      fixture.HistoryAction("redo", undoRevision, kRedoIdempotencyKey);
  Require(redoStatus == kHttpOk, "redo should return HTTP 200");
  const auto redoResult = Json::parse_or_throw(redoBody);
  const auto redoRevision =
      static_cast<std::uint64_t>(redoResult.at("revision").get_number());
  const auto [redoneSnapshotStatus, redoneSnapshotBody] = fixture.Snapshot();
  Require(redoneSnapshotStatus == kHttpOk,
          "snapshot should be available after redo");
  Require(!Json::parse_or_throw(redoneSnapshotBody)
               .at("trajectories")
               .get_array()
               .front()
               .at("output")
               .is_null(),
          "redo should restore generated output");
  Require(Json::parse_or_throw(ReadFileContents(fixture.TrajectoryPath()))
              .at("output")
              .is_object(),
          "redo should persist restored output before acknowledging");

  std::filesystem::remove(fixture.ProjectPath());
  std::filesystem::create_directory(fixture.ProjectPath());
  const auto [failedUndoStatus, failedUndoBody] =
      fixture.HistoryAction("undo", redoRevision, kFailedUndoIdempotencyKey);
  Require(failedUndoStatus == 500,
          "undo should fail when persistence cannot write the project file");
  Require(Json::parse_or_throw(failedUndoBody).at("code").get_string() ==
              "SAVE_FAILED",
          "persistence failure should report SAVE_FAILED");
  Require(Json::parse_or_throw(fixture.Snapshot().second)
              .at("trajectories")
              .get_array()
              .front()
              .at("output")
              .is_object(),
          "failed undo must not publish the unpersisted document");

  std::filesystem::remove(fixture.ProjectPath());
  const auto [recoverySaveStatus, recoverySaveBody] = fixture.Save();
  const auto recoverySaveOperationId =
      AcceptedOperationId(recoverySaveStatus, recoverySaveBody, "save");
  WaitForSessionOperation(events.Get(), recoverySaveOperationId, "save",
                          "succeeded");
  Require(Json::parse_or_throw(fixture.Snapshot().second)
              .at("trajectories")
              .get_array()
              .front()
              .at("output")
              .is_null(),
          "successful save should publish the pending undo and unblock edits");
}

void TestJavaCodegenUsesCurrentSession(
    const std::filesystem::path& executable) {
  ApiTestFixture fixture{executable};
  const auto output = fixture.ProjectPath().parent_path() / "src" / "main" /
                      "java" / "frc" / "robot";
  std::filesystem::create_directories(output);
  auto project = Json::parse_or_throw(ReadFileContents(fixture.ProjectPath()));
  project["codegen"] =
      Json::object("root", "src/main/java/frc/robot", "genVars", true,
                   "genTrajData", true, "useChoreoLib", false);
  {
    std::ofstream file{fixture.ProjectPath(), std::ios::binary};
    file << project.to_string();
    Require(file.good(), "could not prepare Java code generation settings");
  }
  auto events = fixture.ConnectEvents();
  Require(static_cast<bool>(events), "event WebSocket should connect");
  const auto [openStatus, openBody] = fixture.OpenPath(fixture.ProjectPath());
  const auto openId = AcceptedOperationId(openStatus, openBody, "open");
  WaitForSessionOperation(events.Get(), openId, "open", "succeeded");
  const auto snapshot = Json::parse_or_throw(fixture.Snapshot().second);
  const auto revision =
      static_cast<std::uint64_t>(snapshot.at("revision").get_number());
  const auto path =
      "/api/v1/projects/" + std::string{kTestProjectUuid} + "/java-codegen";
  const auto request = [&](std::uint64_t version, const Json& roots,
                           const std::filesystem::path& directory) {
    const auto body = Json::object("projectDirectory", directory.string(),
                                   "obsoleteRoots", roots);
    const auto headers =
        "If-Match: \"revision-" + std::to_string(version) + "\"\r\n";
    return HttpRequest(fixture.Port(), "POST", path, body.to_string(), headers);
  };
  Require(
      request(revision + 1, Json::array(), fixture.ProjectPath().parent_path())
              .first == kHttpConflict,
      "Java generation must reject stale revisions");
  Require(request(revision, Json::array("unobserved/root"),
                  fixture.ProjectPath().parent_path())
                  .first == kHttpBadRequest,
          "Java generation must reject unobserved obsolete roots");
  Require(request(revision, Json::array(), output).first == kHttpConflict,
          "Java generation must reject another project directory");
  const auto [status, body] =
      request(revision, Json::array(), fixture.ProjectPath().parent_path());
  Require(status == kHttpOk,
          "Java generation must accept the current session snapshot");
  Require(
      ReadFileContents(output / "ChoreoVars.java").find("package frc.robot;") !=
              std::string::npos &&
          std::filesystem::exists(output / "ChoreoTraj.java"),
      "Java generation must write both files to the configured package");
}

struct TestCase {
  std::string_view name;
  void (*run)(const std::filesystem::path&);
};

constexpr std::array<TestCase, 63> kTestCases{{
    {"java codegen uses current session", TestJavaCodegenUsesCurrentSession},
    {"picker open loads project snapshot", TestPickerOpenLoadsProjectSnapshot},
    {"picker cancellation leaves session closed",
     TestPickerCancellationLeavesSessionClosed},
    {"invalid project path is rejected", TestInvalidProjectPathIsRejected},
    {"startup project loads document", TestStartupProjectLoadsDocument},
    {"new session completes asynchronously",
     TestNewSessionCompletesAsynchronously},
    {"unsaved new session uses save picker",
     TestUnsavedNewSessionUsesSavePicker},
    {"undo trajectory created before first save",
     TestUndoTrajectoryCreatedBeforeFirstSave},
    {"first save preserves conflicting trajectory and allows retry",
     TestFirstSavePreservesConflictingTrajectoryAndAllowsRetry},
    {"save as does not overwrite unrelated trajectory",
     TestSaveAsDoesNotOverwriteUnrelatedTrajectory},
    {"session status tracks project directory",
     TestSessionStatusTracksProjectDirectory},
    {"close session clears snapshot", TestCloseSessionClearsSnapshot},
    {"session status tracks persistence recovery",
     TestSessionStatusTracksPersistenceRecovery},
    {"close retains session when saving fails",
     TestCloseSessionRetainsSessionWhenSaveFails},
    {"session replacement retains current document when save fails",
     TestSessionReplacementRetainsActiveSessionWhenSaveFails},
    {"removed geometry controls route returns not found",
     TestRemovedGeometryControlsRouteReturnsNotFound},
    {"trajectory read returns document and rejects unknown IDs",
     TestTrajectoryReadReturnsDocumentAndRejectsUnknownIds},
    {"project read returns active document",
     TestProjectReadReturnsActiveDocument},
    {"trajectory collection returns revision and items",
     TestTrajectoryCollectionReturnsRevisionAndItems},
    {"trajectory subresource reads", TestTrajectorySubresourceReads},
    {"save restores persisted project files",
     TestSaveRestoresPersistedProjectFiles},
    {"project and trajectory patches persist before publication",
     TestProjectAndTrajectoryPatches},
    {"invalid waypoint expression does not overwrite files",
     TestInvalidWaypointExpressionDoesNotOverwriteFiles},
    {"waypoint expression is evaluated before saving",
     TestWaypointExpressionIsEvaluatedBeforeSaving},
    {"namespaced variable rename updates saved expressions",
     TestNamespacedVariableRenameUpdatesSavedExpressions},
    {"deleting trajectory supports undo redo and reopen",
     TestDeletingTrajectorySupportsUndoRedoAndReopen},
    {"undo deletion does not overwrite existing file",
     TestUndoDeletionDoesNotOverwriteExistingFile},
    {"created trajectory supports undo and redo",
     TestCreatedTrajectorySupportsUndoAndRedo},
    {"creating trajectory does not overwrite existing file",
     TestCreatingTrajectoryDoesNotOverwriteExistingFile},
    {"deleting missing trajectory file preserves document",
     TestDeletingMissingTrajectoryFilePreservesDocument},
    {"creating trajectory saves new named project",
     TestCreatingTrajectorySavesNewNamedProject},
    {"waypoint, constraint, and event-marker mutations",
     TestWaypointConstraintAndEventMarkerMutations},
    {"event command replacement validates expressions and revisions",
     TestEventCommandReplacementAndRevisionSafety},
    {"running generation status restores progress and cancellation",
     TestRunningGenerationStatusRestoresProgressAndCancellation},
    {"holonomic generation preview survives later progress",
     TestHolonomicGenerationPreview},
    {"differential generation preview survives later progress",
     TestDifferentialGenerationPreview},
    {"invalid generation preview is rejected", TestInvalidGenerationPreview},
    {"invalid generation preview metadata is rejected",
     TestInvalidGenerationPreviewMetadata},
    {"duplicate queued generation is replaced",
     TestDuplicateQueuedGenerationIsReplaced},
    {"unrelated project edit does not cancel generation",
     TestUnrelatedProjectEditDoesNotCancelGeneration},
    {"running trajectory rejects edits", TestRunningTrajectoryRejectsEdits},
    {"running trajectory rejects deletion",
     TestRunningTrajectoryRejectsDeletion},
    {"close cancels generation when save fails",
     TestCloseCancelsGenerationWhenSaveFails},
    {"shutdown prompts to save untitled project",
     TestShutdownPromptsToSaveUntitledProject},
    {"shutdown accepts desktop save path", TestShutdownAcceptsDesktopSavePath},
    {"prepared shutdown saves and keeps session open",
     TestPreparedShutdownSavesAndKeepsSessionOpen},
    {"prepared shutdown rejects subsequent edits",
     TestPreparedShutdownRejectsSubsequentEdits},
    {"cancelled desktop shutdown picker discards untitled project",
     TestCancelledDesktopShutdownPickerDiscardsUntitledProject},
    {"shutdown rejects desktop picker after session changes",
     TestShutdownRejectsDesktopPickerAfterSessionChanges},
    {"shutdown with cancelled save picker discards untitled project",
     TestShutdownWithCancelledSavePickerDiscardsUntitledProject},
    {"shutdown requires explicit discard after save failure",
     TestShutdownRequiresExplicitDiscardAfterSaveFailure},
    {"deleting queued trajectory cancels generation",
     TestDeletingQueuedTrajectoryCancelsGeneration},
    {"undo rejects running trajectory change",
     TestUndoRejectsRunningTrajectoryChange},
    {"redo rejects running trajectory change",
     TestRedoRejectsRunningTrajectoryChange},
    {"history allows unrelated change during generation",
     TestHistoryAllowsUnrelatedChangeDuringGeneration},
    {"undo dependency change cancels generation",
     TestUndoDependencyChangeCancelsGeneration},
    {"queued trajectory remains editable and input edit cancels job",
     TestQueuedTrajectoryRemainsEditableAndInputEditCancelsJob},
    {"dependency edit cancels generation even when value is unchanged",
     TestDependencyEditCancelsGenerationEvenWhenValueIsUnchanged},
    {"concurrent trajectories both commit",
     TestConcurrentTrajectoriesBothCommit},
    {"selection reprioritizes queue without starving FIFO",
     TestSelectionReprioritizesQueueWithoutStarvingFifo},
    {"generation publishes status and saves output",
     TestGenerationPublishesStatusAndSavesOutput},
    {"failed generation save preserves previous output",
     TestFailedGenerationSavePreservesPreviousOutput},
    {"history and persistence lifecycle", TestHistoryAndPersistenceLifecycle},
}};

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX |
               SEM_NOOPENFILEERRORBOX);
#endif
  if (argc > 1 && std::string_view{argv[1]} == "--chor") {
    return RunFakeGenerator(argc, argv);
  }
  std::size_t failures = 0;
  std::size_t selected = 0;
  const auto executable = std::filesystem::absolute(argv[0]);
  for (const auto& test : kTestCases) {
    if (argc > 2 && std::string_view{argv[1]} == "--test" &&
        test.name != argv[2]) {
      continue;
    }
    ++selected;
    try {
      test.run(executable);
      std::cout << "PASS " << test.name << '\n';
    } catch (const std::exception& error) {
      ++failures;
      std::cerr << "FAIL " << test.name << ": " << error.what() << '\n';
    } catch (...) {
      ++failures;
      std::cerr << "FAIL " << test.name << ": unknown exception\n";
    }
  }
  if (selected == 0) {
    std::cerr << "No matching test case\n";
    return EXIT_FAILURE;
  }
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
