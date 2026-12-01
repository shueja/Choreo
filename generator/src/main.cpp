// Copyright (c) Choreo contributors

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <print>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include <choreo/document/document_store.hpp>
#include <choreo/document/generation_process.hpp>
#include <choreo/document/java_codegen.hpp>
#include <choreo/document/project.hpp>
#include <choreo/document/trajectory.hpp>
#include <generator.hpp>
#include <progress_update_sender/client.hpp>
#include <sleipnir/optimization/solver/exit_status.hpp>
#include <trajopt/swerve_trajectory_generator.hpp>
#include <uv.h>
#include <wpi/math/trajectory/DifferentialTrajectory.hpp>
#include <wpi/math/trajectory/HolonomicTrajectory.hpp>
#include <wpi/util/json.hpp>

#include "cli_parser.hpp"
#include "document_adapter.hpp"
#include "segment.hpp"
#include "split_to_segments.hpp"

///
/// @brief Validates the input trajectory and project files for trajectory
/// generation.
/// @param project The project file.
/// @param trajectory The trajectory file.
/// @throws std::runtime_error if the input trajectory is invalid.
void validate_generation_input(const choreo::document::Project& project,
                               const choreo::document::Trajectory& trajectory) {
  const auto& params = trajectory.params;
  if (params.waypoints.size() < 2) {
    throw std::runtime_error(
        "Input trajectory has " + std::to_string(params.waypoints.size()) +
        " waypoint(s); at least 2 are required for generation");
  }

  size_t invalid_enabled_constraints = 0;
  for (const auto& constraint : params.constraints) {
    if (!constraint.enabled) {
      continue;
    }
    const auto from = choreo::ResolveWaypointId(constraint.from, params.waypoints);
    const auto to = constraint.to
              ? choreo::ResolveWaypointId(*constraint.to,
                             params.waypoints)
              : std::nullopt;
    if (!from || (constraint.to && !to)) {
      invalid_enabled_constraints++;
    }
  }
  if (invalid_enabled_constraints > 0) {
    throw std::runtime_error(
        "Input trajectory contains " +
        std::to_string(invalid_enabled_constraints) +
        " enabled constraint(s) with invalid waypoint references");
  }

    if (trajectory.output.has_value()) {
    const bool sample_type_matches_project =
      (project.type == choreo::document::DriveType::Swerve &&
       std::holds_alternative<
         std::optional<wpi::math::HolonomicTrajectory>>(
         trajectory.output->trajectory)) ||
      (project.type == choreo::document::DriveType::Differential &&
       std::holds_alternative<
         std::optional<wpi::math::DifferentialTrajectory>>(
         trajectory.output->trajectory));

    if (!sample_type_matches_project) {
      throw std::runtime_error(
          "Input trajectory sample_type does not match project drive type");
    }
  }
}

/// @brief Generates a trajectory file using the specified trajectory generator.
/// @tparam Generator The trajectory generator type.
/// @param chor The project file.
/// @param originalTrajectory The original trajectory file.
/// @return The generated trajectory file, ready to be written to file, sent to
/// a client, etc.
template <choreo::ChoreoTrajectoryGenerator Generator>
choreo::document::Trajectory generate(
  const choreo::document::Project& chor,
  const choreo::document::Trajectory& originalTrajectory,
    const choreo::progress_update_sender::Client* sender = nullptr) {
  // Intentionally make two copies of the trajectory file
  auto traj_unscratch = choreo::document::Trajectory{originalTrajectory};
  using Sample = typename Generator::Sample;
  std::function<void(const std::vector<Sample>&)> progress_callback;
  if (sender != nullptr) {
    progress_callback = [sender](const std::vector<Sample>& samples) {
      sender->sendIncompleteTrajectory(samples);
    };
  }

  Generator generator(choreo::document::Project{chor},
                      choreo::document::Trajectory{traj_unscratch},
                      std::move(progress_callback));

  auto samplesExp = generator.generate();
  if (!samplesExp) {
    throw std::runtime_error("Trajectory generation failed");
  }
  auto samples = *samplesExp;
  if (samples.empty()) {
    throw std::runtime_error("Trajectory generation returned no samples");
  }
  std::vector<choreo::Segment> segments = generator.get_segments();

  // create a vector of timestamps for the interval matching each waypoint
  std::vector<double> waypoint_timestamps;
  waypoint_timestamps.reserve(segments.size());
  std::vector<std::uint32_t> splits;
  size_t timestamp_index = 0;
  for (size_t segment_index = 0; segment_index < segments.size();
       ++segment_index) {
    const auto& segment = segments[segment_index];
    if (segment_index + 1 == segments.size()) {
      waypoint_timestamps.push_back(samples.back().time.value());
      if (segment.start.split) {
        splits.push_back(static_cast<std::uint32_t>(samples.size() - 1));
      }
      continue;
    }
    if (timestamp_index >= samples.size()) {
      throw std::runtime_error("Waypoint sample index is out of range");
    }
    waypoint_timestamps.push_back(samples[timestamp_index].time.value());
    if (segment.start.split) {
      splits.push_back(static_cast<std::uint32_t>(timestamp_index));
    }
    timestamp_index += segment.start.intervals;
  }

  choreo::document::TrajectoryOutput output;
  output.waypoints = waypoint_timestamps;
  output.splits = std::move(splits);
  if constexpr (std::is_same_v<typename Generator::Sample,
                               wpi::math::HolonomicSample>) {
    output.trajectory =
        std::optional<wpi::math::HolonomicTrajectory>{
            wpi::math::HolonomicTrajectory{samples}};
  } else {
    output.trajectory =
        std::optional<wpi::math::DifferentialTrajectory>{
            wpi::math::DifferentialTrajectory{samples}};
  }
  traj_unscratch.output = std::move(output);
  traj_unscratch.snapshot = originalTrajectory.params;
  traj_unscratch.config = chor.config;

  traj_unscratch.events = originalTrajectory.events;
  for (auto& event : traj_unscratch.events) {
    const auto waypoint = choreo::ResolveWaypointId(
        event.from.target, originalTrajectory.params.waypoints);
    if (waypoint && *waypoint < waypoint_timestamps.size()) {
      event.from.targetTime = waypoint_timestamps[*waypoint];
    } else {
      event.from.targetTime.reset();
    }
  }
  return traj_unscratch;
}

choreo::document::Trajectory generate_trajectory(
    const choreo::document::Project& chor,
    const choreo::document::Trajectory& traj,
    const choreo::progress_update_sender::Client* sender = nullptr) {
  validate_generation_input(chor, traj);

  // This copy will not be modified unless generation is successful.
  auto driveType = chor.type;
  switch (driveType) {
    case choreo::document::DriveType::Swerve:
      return generate<choreo::TrajectoryGenerator<
          wpi::math::HolonomicSample, trajopt::SwerveSolution,
          trajopt::SwerveDrivetrain, trajopt::SwerveTrajectoryGenerator,
          trajopt::SwerveTrajectory>>(chor, traj, sender);
    case choreo::document::DriveType::Differential:
      return generate<choreo::TrajectoryGenerator<
          wpi::math::DifferentialSample, trajopt::DifferentialSolution,
          trajopt::DifferentialDrivetrain,
          trajopt::DifferentialTrajectoryGenerator,
          trajopt::DifferentialTrajectory>>(chor, traj, sender);
    default:
      throw std::runtime_error("Unsupported drive type");
  }
}

std::string read_file(const std::filesystem::path& path) {
  std::ifstream file{path, std::ios::binary};
  if (!file) {
    throw std::runtime_error("Cannot open input file: " + path.string());
  }
  std::string contents{std::istreambuf_iterator<char>{file},
                       std::istreambuf_iterator<char>{}};
  if (file.bad()) {
    throw std::runtime_error("Cannot read input file: " + path.string());
  }
  return contents;
}

choreo::document::Trajectory read_and_generate(
    const CliArgs& args,
    const choreo::progress_update_sender::Client* sender = nullptr) {
  std::println("Generating trajectories from: {}", args.chor_path.string());
  std::println("Trajectory to generate: {}", args.traj_path.string());
  if (sender != nullptr) {
    sender->sendDiagnosticText("generator: loading input files");
  }
  const auto chor = wpi::util::json::parse_or_throw(read_file(args.chor_path))
                        .get<choreo::document::Project>();
  const auto traj = wpi::util::json::parse_or_throw(read_file(args.traj_path))
                        .get<choreo::document::Trajectory>();
  return generate_trajectory(chor, traj, sender);
}

std::filesystem::path executable_path() {
  std::vector<char> buffer(1024);
  while (buffer.size() <= 1024 * 1024) {
    std::size_t size = buffer.size();
    const auto result = uv_exepath(buffer.data(), &size);
    if (result == 0 && size < buffer.size() - 1) {
      if (size == 0) {
        throw std::runtime_error("Generator executable path is empty");
      }
      return std::filesystem::u8path(buffer.begin(), buffer.begin() + size);
    }
    if (result != 0 && result != UV_ENOBUFS) {
      throw std::runtime_error(std::string{"Cannot find generator executable: "} +
                               uv_strerror(result));
    }
    buffer.resize(buffer.size() * 2);
  }
  throw std::runtime_error("Generator executable path is too long");
}

void generate_project(const CliArgs& args) {
  namespace fs = std::filesystem;
  using namespace choreo::document;
  using Json = wpi::util::json;

  Document document;
  document.project =
      Json::parse_or_throw(read_file(args.chor_path)).get<Project>();
  std::map<std::string, fs::path> paths;
  std::map<std::string, std::set<std::string>> names;
  for (const auto& entry : fs::directory_iterator(args.chor_path.parent_path())) {
    auto extension = entry.path().extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char ch) { return std::tolower(ch); });
    if (!entry.is_regular_file() || extension != ".traj") {
      continue;
    }
    auto trajectory =
        Json::parse_or_throw(read_file(entry.path())).get<Trajectory>();
    const auto id = trajectory.uuid;
    if (!paths.emplace(id, entry.path()).second) {
      throw std::invalid_argument("Duplicate trajectory UUID in project folder");
    }
    if (!trajectory.name.empty()) {
      names[trajectory.name].insert(id);
    }
    const auto stem = entry.path().stem().u8string();
    names[std::string{stem.begin(), stem.end()}].insert(id);
    document.trajectories = document.trajectories.set(id, std::move(trajectory));
  }
  if (paths.empty()) {
    throw std::invalid_argument("No trajectory files found in project folder");
  }
  std::set<std::string> selected;
  if (args.all_trajectories) {
    for (const auto& [id, path] : paths) {
      selected.insert(id);
    }
  } else {
    for (const auto& name : args.trajectory_names) {
      const auto found = names.find(name);
      if (found == names.end()) {
        throw std::invalid_argument("Trajectory not found: " + name);
      }
      if (found->second.size() != 1) {
        throw std::invalid_argument("Ambiguous trajectory name: " + name);
      }
      selected.insert(*found->second.begin());
    }
  }
  DocumentStore store{std::move(document)};
  const auto input = store.Snapshot();
  const auto executable = executable_path();
  struct RunningGeneration {
    std::string id;
    std::unique_ptr<GenerationProcess> process;
  };
  std::vector<RunningGeneration> running;
  auto next = selected.begin();
  const auto workerLimit = DefaultGenerationWorkerCount();
  while (next != selected.end() || !running.empty()) {
    while (next != selected.end() && running.size() < workerLimit) {
      const auto& trajectory = input->trajectories.at(*next);
      auto process = std::make_unique<GenerationProcess>(
          executable, store, *next, std::string{}, input, true);
      std::println("Generating trajectory: {} (worker PID {})", trajectory.name,
                   process->ProcessId());
      running.push_back({*next, std::move(process)});
      ++next;
    }
    bool finished = false;
    for (auto it = running.begin(); it != running.end();) {
      if (!it->process->Poll()) {
        ++it;
        continue;
      }
      try {
        it->process->CommitResult(store);
      } catch (const std::exception& error) {
        throw std::runtime_error("Generation failed for trajectory " +
                                 input->trajectories.at(it->id).name + ": " +
                                 error.what());
      }
      it = running.erase(it);
      finished = true;
    }
    if (!finished && !running.empty()) {
      std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
  }
  const auto snapshot = store.Snapshot();
  for (const auto& id : selected) {
    WriteDocumentFileAtomically(paths.at(id),
                                Json{snapshot->trajectories.at(id)}.to_string());
  }
  std::vector<Json> trajectories;
  for (const auto& [id, trajectory] : snapshot->trajectories) {
    trajectories.emplace_back(trajectory);
  }
  java_codegen::WriteFiles(args.chor_path.parent_path(), Json{snapshot->project},
                           Json{trajectories}, {});
  std::println("Project generation complete");
}

int RunGenerator(int argc, char** argv) {
  std::println("Choreo Generator CLI");

  try {
    CliArgs args = parse_arguments(argc, argv);
    std::optional<choreo::progress_update_sender::Client> progress_sender;

    if (!args.progress_url.empty()) {
      progress_sender.emplace();
      progress_sender->open(args.progress_url);
      progress_sender->sendDiagnosticText(
          "generator: progress sender initialized");
    }

    if (!args.error_message.empty()) {
      std::println(stderr, "Error: {}", args.error_message);
      if (progress_sender.has_value()) {
        progress_sender->sendError(args.error_message);
      }
      return 1;
    }
    if (args.generate_project) {
      generate_project(args);
      return 0;
    }
    const choreo::document::Trajectory traj = read_and_generate(
        args, progress_sender.has_value() ? &*progress_sender : nullptr);

    // at this point the traj is fully edited. Send it where it needs to go.
    const auto serialized_traj = wpi::util::json(traj).to_string();

    if (!args.output_path.empty()) {
      std::ofstream output_file(args.output_path);
      output_file << wpi::util::json(traj).to_string_pretty();
      output_file.close();
      if (!output_file) {
        throw std::runtime_error("Cannot write output trajectory file");
      }
    }

    if (progress_sender.has_value()) {
      progress_sender->sendCompleteTrajectory(serialized_traj);
    }
    std::println("Trajectory generation complete");
    return 0;
  } catch (const std::exception& e) {
    std::println(stderr, "Generator runtime error: {}", e.what());
    return 2;
  } catch (...) {
    std::println(stderr, "Generator runtime error: unknown exception");
    return 3;
  }
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
  std::vector<std::string> arguments;
  arguments.reserve(argc);
  for (int index = 0; index < argc; ++index) {
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                                         argv[index], -1, nullptr, 0, nullptr,
                                         nullptr);
    if (size == 0) {
      std::println(stderr, "Invalid command line argument");
      return 1;
    }
    std::string argument(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, argv[index], -1,
                        argument.data(), size, nullptr, nullptr);
    argument.pop_back();
    arguments.push_back(std::move(argument));
  }
  std::vector<char*> pointers;
  pointers.reserve(arguments.size());
  for (auto& argument : arguments) {
    pointers.push_back(argument.data());
  }
  return RunGenerator(argc, pointers.data());
}
#else
int main(int argc, char** argv) {
  return RunGenerator(argc, argv);
}
#endif
