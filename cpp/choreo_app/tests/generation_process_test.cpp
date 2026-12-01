// Copyright (c) Choreo contributors

#include "choreo/document/generation_process.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "document_test_fixture.hpp"

int FakeGenerator(int argc, char** argv) {
  if (argc != 7 || std::string{argv[1]} != "--chor" ||
      std::string{argv[3]} != "--trajectory" ||
      std::string{argv[5]} != "--output") {
    return EXIT_FAILURE;
  }
  auto read = [](const char* path) {
    std::ifstream input{std::filesystem::u8path(path), std::ios::binary};
    return std::string{std::istreambuf_iterator<char>{input},
                       std::istreambuf_iterator<char>{}};
  };
  auto project = wpi::util::json::parse_or_throw(read(argv[2]))
                     .get<choreo::document::Project>();
  auto trajectory = wpi::util::json::parse_or_throw(read(argv[4]))
                        .get<choreo::document::Trajectory>();
  if (trajectory.name == "fail-child") {
    return EXIT_FAILURE;
  }
  std::ofstream output{std::filesystem::u8path(argv[6]), std::ios::binary};
  if (trajectory.name == "invalid-child") {
    output << "not json";
  } else {
    trajectory.config = project.config;
    trajectory.snapshot = trajectory.params;
    trajectory.output = choreo::document::TrajectoryOutput{};
    trajectory.output->trajectory =
        std::optional<wpi::math::HolonomicTrajectory>{
            wpi::math::HolonomicTrajectory{
                std::vector<wpi::math::HolonomicSample>{
                    wpi::math::HolonomicSample{}}}};
    if (trajectory.name == "tampered-child") {
      trajectory.name = "changed by child";
    }
    if (trajectory.name == "changed-params") {
      trajectory.params.targetDt.source = "0.03 s";
    }
    if (trajectory.name == "changed-config") {
      trajectory.config->mass.source = "10 kg";
    }
    if (trajectory.name == "changed-snapshot") {
      trajectory.snapshot->targetDt.source = "0.03 s";
    }
    if (trajectory.name == "wrong-id") {
      trajectory.uuid = kTestWrongTrajectoryUuid;
    }
    if (trajectory.name == "missing-output") {
      trajectory.output.reset();
    }
    if (trajectory.name == "wrong-drive-child") {
      trajectory.output->trajectory =
          std::optional<wpi::math::DifferentialTrajectory>{
              wpi::math::DifferentialTrajectory{
                  std::vector<wpi::math::DifferentialSample>{
                      wpi::math::DifferentialSample{}}}};
    }
    output << wpi::util::json{trajectory}.to_string();
  }
  output.close();
  return output ? EXIT_SUCCESS : EXIT_FAILURE;
}

int main(int argc, char** argv) {
#ifdef _WIN32
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX |
               SEM_NOOPENFILEERRORBOX);
#endif
  std::set_terminate([] {
    if (const auto error = std::current_exception()) {
      try {
        std::rethrow_exception(error);
      } catch (const std::exception& exception) {
        std::cerr << "Unhandled test exception: " << exception.what() << '\n';
      } catch (...) {
        std::cerr << "Unhandled non-standard test exception\n";
      }
    } else {
      std::cerr << "Test terminated without an active exception\n";
    }
    std::_Exit(EXIT_FAILURE);
  });
  if (argc == 3 && std::string{argv[1]} == "--write-cli-fixture") {
    using namespace choreo::document;
    const auto directory = std::filesystem::u8path(argv[2]);
    std::filesystem::create_directories(directory / "src" / "main" / "java" /
                                        "example");
    auto document = MakeTestDocument(MakeTestProject());
    document.project.name = "Fixture";
    document.project.type = DriveType::Differential;
    document.project.codegen.root = "src/main/java/example";
    auto trajectory = document.trajectories.at(kTestTrajectoryUuid);
    trajectory.name = "First";
    trajectory.params.constraints.clear();
    trajectory.params.waypoints[0].overrideIntervals = true;
    trajectory.params.waypoints[0].intervals = 8;
    auto end = trajectory.params.waypoints[0];
    end.uuid = kTestEndWaypointUuid;
    end.pose.source = "Pose2d(length + 1 m, 0 m, 0 rad)";
    trajectory.params.waypoints.push_back(end);
    trajectory.snapshot.reset();
    document.trajectories =
        document.trajectories.set(trajectory.uuid, trajectory);
    DocumentStore fixtureStore{std::move(document)};
    const auto fixture = fixtureStore.Snapshot();
    trajectory = fixture->trajectories.at(kTestTrajectoryUuid);
    trajectory.params.waypoints[0].pose.value = wpi::math::Pose2d{};
    auto second = trajectory;
    second.uuid = kTestSecondTrajectoryUuid;
    second.name = "Second";
    WriteDocumentFileAtomically(directory / "Fixture.chor",
                                wpi::util::json{fixture->project}.to_string());
    WriteDocumentFileAtomically(directory / "First.traj",
                                wpi::util::json{trajectory}.to_string());
    WriteDocumentFileAtomically(directory / (second.uuid + ".traj"),
                                wpi::util::json{second}.to_string());
    return EXIT_SUCCESS;
  }
  if (argc > 1 && std::string{argv[1]} == "--chor") {
    return FakeGenerator(argc, argv);
  }
  if (argc != 2) {
    return EXIT_FAILURE;
  }
  using namespace choreo::document;
  Document candidate = MakeTestDocument(MakeTestProject());
  const std::string mode{argv[1]};
  if (mode.starts_with("--inputs-")) {
    if (mode == "--inputs-transitive") {
      auto trajectory = candidate.trajectories.at(kTestTrajectoryUuid);
      trajectory.params.waypoints[0].pose.source = "Pose2d(twice, 0 m, 0 rad)";
      candidate.trajectories = candidate.trajectories.set(
          kTestTrajectoryUuid, std::move(trajectory));
    }
    if (mode == "--inputs-event-command") {
      candidate.project.variables.emplace(
          kTestOccupiedVariableUuid,
          Variable{"delay", "", "1 s", VariableType::Quantity,
                   std::map<std::string, int>{{"second", 1}}, 0.0});
      auto trajectory = candidate.trajectories.at(kTestTrajectoryUuid);
      trajectory.events.push_back(EventMarker{
          kTestStartEventUuid, "Marker",
          EventMarkerData{WaypointBoundary::First, std::nullopt, {"0 s", {}}},
          EventCommand{WaitEventCommand{{"delay", {}}}}});
      candidate.trajectories = candidate.trajectories.set(
          kTestTrajectoryUuid, std::move(trajectory));
    }
    DocumentStore baseline{candidate};
    auto changed = *baseline.Snapshot();
    bool expectedMatch = false;
    if (mode == "--inputs-unrelated") {
      changed.project.name = "Renamed project";
      changed.project.variables.at(kTestTwiceVariableUuid).expression = "4 m";
      auto trajectory = changed.trajectories.at(kTestTrajectoryUuid);
      trajectory.name = "Renamed trajectory";
      changed.trajectories =
          changed.trajectories.set(kTestTrajectoryUuid, std::move(trajectory));
      expectedMatch = true;
    } else if (mode == "--inputs-event-command") {
      changed.project.variables.at(kTestOccupiedVariableUuid).expression =
          "2 s";
      auto trajectory = changed.trajectories.at(kTestTrajectoryUuid);
      trajectory.events[0].event =
          EventCommand{NamedEventCommand{std::string{"Intake"}}};
      changed.trajectories =
          changed.trajectories.set(kTestTrajectoryUuid, std::move(trajectory));
      expectedMatch = true;
    } else if (mode == "--inputs-dependent" || mode == "--inputs-transitive") {
      changed.project.variables.at(kTestLengthVariableUuid).expression =
          "1 m + 1 m";
    } else if (mode == "--inputs-parameters") {
      auto trajectory = changed.trajectories.at(kTestTrajectoryUuid);
      trajectory.params.targetDt.source = "0.03 s";
      changed.trajectories =
          changed.trajectories.set(kTestTrajectoryUuid, std::move(trajectory));
    } else {
      std::cerr << "Unknown generation input test\n";
      return EXIT_FAILURE;
    }
    DocumentStore changedStore{changed};
    if (GenerationInputsMatch(*baseline.Snapshot(), *changedStore.Snapshot(),
                              kTestTrajectoryUuid) != expectedMatch) {
      std::cerr << "Generation input dependency comparison failed for " << mode
                << '\n';
      return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
  }
  if (std::string{argv[1]} == "--handoff") {
    DocumentStore processStore{candidate};
    std::size_t processNotifications = 0;
    processStore.Subscribe([&](std::shared_ptr<const Document>, std::uint64_t) {
      ++processNotifications;
    });
    GenerationProcess process{std::filesystem::u8path(argv[0]), processStore,
                              kTestTrajectoryUuid};
    try {
      process.CommitResult(processStore);
      return EXIT_FAILURE;
    } catch (const std::runtime_error&) {
    }
    process.Wait();
    if (!process.Poll() || processStore.Revision() != 0) {
      return EXIT_FAILURE;
    }
    process.CommitResult(processStore);
    if (processStore.Revision() != 1 || processNotifications != 1 ||
        !processStore.Snapshot()->trajectories.at(kTestTrajectoryUuid).output ||
        !processStore.Undo() ||
        processStore.Snapshot()->trajectories.at(kTestTrajectoryUuid).output ||
        !processStore.Redo()) {
      return EXIT_FAILURE;
    }
    try {
      process.CommitResult(processStore);
      return EXIT_FAILURE;
    } catch (const std::runtime_error&) {
    }
    GenerationProcess staleProcess{std::filesystem::u8path(argv[0]),
                                   processStore, kTestTrajectoryUuid};
    auto changedDuringGeneration = *processStore.Snapshot();
    auto changedTrajectory =
        changedDuringGeneration.trajectories.at(kTestTrajectoryUuid);
    changedTrajectory.params.targetDt.source = "0.03 s";
    changedDuringGeneration.trajectories =
        changedDuringGeneration.trajectories.set(kTestTrajectoryUuid,
                                                 std::move(changedTrajectory));
    processStore.Commit(std::move(changedDuringGeneration));
    staleProcess.Wait();
    const auto beforeStaleProcess = processStore.Snapshot();
    try {
      staleProcess.CommitResult(processStore);
      return EXIT_FAILURE;
    } catch (const std::invalid_argument&) {
    }
    if (processStore.Snapshot() != beforeStaleProcess) {
      return EXIT_FAILURE;
    }
    DocumentStore otherStore{candidate};
    GenerationProcess wrongOwner{std::filesystem::u8path(argv[0]), processStore,
                                 kTestTrajectoryUuid};
    wrongOwner.Wait();
    try {
      wrongOwner.CommitResult(otherStore);
      return EXIT_FAILURE;
    } catch (const std::invalid_argument&) {
    }
    if (otherStore.Revision() != 0) {
      return EXIT_FAILURE;
    }
    for (const auto* failure :
         {"fail-child", "invalid-child", "tampered-child", "wrong-drive-child",
          "changed-params", "changed-config", "changed-snapshot", "wrong-id",
          "missing-output"}) {
      auto failureDocument = candidate;
      auto failureTrajectory =
          failureDocument.trajectories.at(kTestTrajectoryUuid);
      failureTrajectory.name = failure;
      failureDocument.trajectories = failureDocument.trajectories.set(
          kTestTrajectoryUuid, failureTrajectory);
      DocumentStore failureStore{failureDocument};
      GenerationProcess failureProcess{std::filesystem::u8path(argv[0]),
                                       failureStore, kTestTrajectoryUuid};
      failureProcess.Wait();
      try {
        failureProcess.CommitResult(failureStore);
        return EXIT_FAILURE;
      } catch (const std::exception&) {
      }
      if (failureStore.Revision() != 0) {
        return EXIT_FAILURE;
      }
    }
    GenerationProcess cancelledProcess{std::filesystem::u8path(argv[0]),
                                       processStore, kTestTrajectoryUuid};
    cancelledProcess.Cancel();
    cancelledProcess.Wait();
    try {
      cancelledProcess.CommitResult(processStore);
      return EXIT_FAILURE;
    } catch (const std::runtime_error&) {
    }
    return EXIT_SUCCESS;
  }
  if (mode == "--real-differential" || mode == "--real-swerve" ||
      mode == "--real-split" || mode == "--real-acceleration" ||
      mode == "--real-stop" || mode == "--real-point" ||
      mode == "--real-point_flip" || mode == "--real-target-interval") {
    const char* realGenerator = std::getenv("CHOREO_GENERATOR_TEST_EXECUTABLE");
    if (!realGenerator || !*realGenerator) {
      std::cerr << "Real generator path not configured\n";
      return 77;
    }
    auto realDocument = candidate;
    realDocument.project.type = DriveType::Differential;
    auto realTrajectory = realDocument.trajectories.at(kTestTrajectoryUuid);
    realTrajectory.params.constraints.clear();
    realTrajectory.params.waypoints[0].overrideIntervals = true;
    realTrajectory.params.waypoints[0].intervals = 8;
    auto endWaypoint = realTrajectory.params.waypoints[0];
    endWaypoint.uuid = kTestEndWaypointUuid;
    endWaypoint.pose.source = "Pose2d(length + 1 m, 0 m, 0 rad)";
    realTrajectory.params.waypoints.push_back(endWaypoint);
    realTrajectory.events.push_back(
        EventMarker{kTestStartEventUuid, "start",
                    EventMarkerData{WaypointBoundary::First,
                                    std::nullopt,
                                    {"0.1 s", wpi::units::second_t{0.1}}}});
    realTrajectory.events.push_back(
        EventMarker{kTestEndEventUuid, "end",
                    EventMarkerData{WaypointBoundary::Last,
                                    std::nullopt,
                                    {"0.2 s", wpi::units::second_t{0.2}}}});
    realDocument.trajectories =
        realDocument.trajectories.set(kTestTrajectoryUuid, realTrajectory);
    if (mode == "--real-target-interval") {
      auto trajectory = realDocument.trajectories.at(kTestTrajectoryUuid);
      trajectory.params.targetDt.source = "1e-300 s";
      trajectory.params.waypoints[0].overrideIntervals = false;
      realDocument.trajectories =
          realDocument.trajectories.set(kTestTrajectoryUuid, trajectory);
      DocumentStore realStore{realDocument};
      GenerationProcess realProcess{std::filesystem::u8path(realGenerator),
                                    realStore, kTestTrajectoryUuid};
      realProcess.Wait();
      try {
        realProcess.CommitResult(realStore);
        std::cerr << "Generator accepted an unrepresentable interval count\n";
        return EXIT_FAILURE;
      } catch (const std::exception& error) {
        if (std::string{error.what()}.find("exit status 2, signal 0") ==
                std::string::npos ||
            realStore.Revision() != 0) {
          std::cerr << "Invalid interval was not safely rejected: "
                    << error.what() << '\n';
          return EXIT_FAILURE;
        }
      }
    }
    if (mode == "--real-point" || mode == "--real-point_flip") {
      constexpr double kPointX = 10.0;
      constexpr double kPointY = 4.0;
      constexpr double kTolerance = 0.2;
      constexpr double kSolverTolerance = 0.01;
      const bool flip = mode == "--real-point_flip";
      realDocument.project.type = DriveType::Swerve;
      realDocument.project.config.motor.freeSpeed.source = "600 RPM";
      realDocument.project.config.wheels.swerve = SwerveWheels{};
      auto& modules = realDocument.project.config.wheels.swerve->modules;
      modules[0].source = "Translation2d(0.25 m, 0.25 m)";
      modules[1].source = "Translation2d(0.25 m, -0.25 m)";
      modules[2].source = "Translation2d(-0.25 m, 0.25 m)";
      modules[3].source = "Translation2d(-0.25 m, -0.25 m)";
      for (auto& waypoint : realTrajectory.params.waypoints) {
        waypoint.fixHeading = false;
        if (flip) {
          waypoint.pose.source = "Pose2d(length + 1 m, 0 m, 180 deg)";
        }
      }
      if (flip) {
        realTrajectory.params.waypoints.front().pose.source =
            "Pose2d(length, 0 m, 180 deg)";
      }
      realTrajectory.params.constraints.push_back(Constraint{
          kTestConstraintUuid, WaypointBoundary::First, WaypointBoundary::Last,
          PointAt{{"10 m", wpi::units::meter_t{kPointX}},
                  {"4 m", wpi::units::meter_t{kPointY}},
                  {"0.2 rad", wpi::units::radian_t{kTolerance}},
                  flip},
          true});
      realDocument.trajectories =
          realDocument.trajectories.set(kTestTrajectoryUuid, realTrajectory);
      DocumentStore pointStore{realDocument};
      GenerationProcess pointProcess{std::filesystem::u8path(realGenerator),
                                     pointStore, kTestTrajectoryUuid};
      pointProcess.Wait();
      pointProcess.CommitResult(pointStore);
      const auto& result =
          pointStore.Snapshot()->trajectories.at(kTestTrajectoryUuid);
      if (!result.output) {
        std::cerr << "point-at trajectory has no output\n";
        return EXIT_FAILURE;
      }
      const auto* trajectory =
          std::get_if<std::optional<wpi::math::HolonomicTrajectory>>(
              &result.output->trajectory);
      if (!trajectory || !*trajectory || (*trajectory)->Samples().empty()) {
        std::cerr << "point-at trajectory has no samples\n";
        return EXIT_FAILURE;
      }
      for (const auto& sample : (*trajectory)->Samples()) {
        const double desired = std::atan2(kPointY - sample.pose.Y().value(),
                                          kPointX - sample.pose.X().value()) +
                               (flip ? std::numbers::pi : 0.0);
        const double error =
            std::remainder(sample.pose.Rotation().Radians().value() - desired,
                           2.0 * std::numbers::pi);
        if (std::abs(error) > kTolerance + kSolverTolerance) {
          std::cerr << "point-at sample exceeds heading tolerance\n";
          return EXIT_FAILURE;
        }
      }
    }
    if (mode == "--real-stop") {
      constexpr double kStoppedTolerance = 1e-4;
      constexpr char kEndStopConstraint[] =
          "00000000-0000-4000-8000-000000002011";
      realDocument.project.type = DriveType::Swerve;
      realDocument.project.config.motor.freeSpeed.source = "600 RPM";
      realDocument.project.config.wheels.swerve = SwerveWheels{};
      auto& modules = realDocument.project.config.wheels.swerve->modules;
      modules[0].source = "Translation2d(0.25 m, 0.25 m)";
      modules[1].source = "Translation2d(0.25 m, -0.25 m)";
      modules[2].source = "Translation2d(-0.25 m, 0.25 m)";
      modules[3].source = "Translation2d(-0.25 m, -0.25 m)";
      realTrajectory.params.waypoints.back().pose.source =
          "Pose2d(length + 1 m, 0 m, 90 deg)";
      realTrajectory.params.constraints.push_back(
          Constraint{kTestConstraintUuid, WaypointBoundary::First, std::nullopt,
                     StopPoint{}, true});
      realTrajectory.params.constraints.push_back(
          Constraint{kEndStopConstraint, WaypointBoundary::Last, std::nullopt,
                     StopPoint{}, true});
      realDocument.trajectories =
          realDocument.trajectories.set(kTestTrajectoryUuid, realTrajectory);
      DocumentStore stopStore{realDocument};
      GenerationProcess stopProcess{std::filesystem::u8path(realGenerator),
                                    stopStore, kTestTrajectoryUuid};
      stopProcess.Wait();
      stopProcess.CommitResult(stopStore);
      const auto& result =
          stopStore.Snapshot()->trajectories.at(kTestTrajectoryUuid);
      if (!result.output) {
        std::cerr << "stop-point trajectory has no output\n";
        return EXIT_FAILURE;
      }
      const auto* trajectory =
          std::get_if<std::optional<wpi::math::HolonomicTrajectory>>(
              &result.output->trajectory);
      if (!trajectory || !*trajectory || (*trajectory)->Samples().size() < 3) {
        std::cerr << "stop-point trajectory has insufficient samples\n";
        return EXIT_FAILURE;
      }
      const auto& samples = (*trajectory)->Samples();
      for (const auto* sample : {&samples.front(), &samples.back()}) {
        if (std::hypot(sample->velocity.vx.value(),
                       sample->velocity.vy.value()) > kStoppedTolerance ||
            std::abs(sample->velocity.omega.value()) > kStoppedTolerance) {
          std::cerr << "stop point did not stop linear and angular velocity\n";
          return EXIT_FAILURE;
        }
      }
      bool rotatedWhileMoving = false;
      for (const auto& sample : samples) {
        if (std::abs(sample.velocity.omega.value()) > kStoppedTolerance) {
          rotatedWhileMoving = true;
        }
      }
      if (!rotatedWhileMoving) {
        std::cerr << "stop-point test trajectory never rotated\n";
        return EXIT_FAILURE;
      }
    }
    if (mode == "--real-acceleration") {
      constexpr double kMaximumAcceleration = 0.01;
      constexpr double kSolverTolerance = 0.0001;
      constexpr double kActiveLimitFraction = 0.9;
      constexpr char kStartStopConstraint[] =
          "00000000-0000-4000-8000-000000002010";
      constexpr char kEndStopConstraint[] =
          "00000000-0000-4000-8000-000000002011";
      realTrajectory.params.constraints.push_back(Constraint{
          kStartStopConstraint, WaypointBoundary::First, std::nullopt,
          MaxLinearVelocity{{"0 m/s", wpi::units::meters_per_second_t{0}}},
          true});
      realTrajectory.params.constraints.push_back(Constraint{
          kEndStopConstraint, WaypointBoundary::Last, std::nullopt,
          MaxLinearVelocity{{"0 m/s", wpi::units::meters_per_second_t{0}}},
          true});
      realTrajectory.params.constraints.push_back(Constraint{
          kTestConstraintUuid, WaypointBoundary::First, WaypointBoundary::Last,
          MaxLinearAcceleration{
              {"0.01 m/s^2",
               wpi::units::meters_per_second_squared_t{kMaximumAcceleration}}},
          true});
      realDocument.trajectories =
          realDocument.trajectories.set(kTestTrajectoryUuid, realTrajectory);
      DocumentStore realStore{realDocument};
      GenerationProcess realProcess{std::filesystem::u8path(realGenerator),
                                    realStore, kTestTrajectoryUuid};
      realProcess.Wait();
      realProcess.CommitResult(realStore);
      const auto& result =
          realStore.Snapshot()->trajectories.at(kTestTrajectoryUuid);
      if (!result.output) {
        std::cerr << "acceleration-constrained output was not generated\n";
        return EXIT_FAILURE;
      }
      const auto* samples =
          std::get_if<std::optional<wpi::math::DifferentialTrajectory>>(
              &result.output->trajectory);
      if (!samples || !*samples || (*samples)->Samples().empty()) {
        std::cerr << "acceleration-constrained output has no samples\n";
        return EXIT_FAILURE;
      }
      double maximumObserved = 0.0;
      for (const auto& sample : (*samples)->Samples()) {
        const auto magnitude = std::hypot(sample.acceleration.ax.value(),
                                          sample.acceleration.ay.value());
        maximumObserved = std::max(maximumObserved, magnitude);
        if (magnitude > kMaximumAcceleration + kSolverTolerance) {
          std::cerr << "generated sample exceeds the acceleration limit\n";
          return EXIT_FAILURE;
        }
      }
      if (maximumObserved < kMaximumAcceleration * kActiveLimitFraction) {
        std::cerr << "test trajectory did not reach the acceleration limit; "
                  << "maximum observed was " << maximumObserved << '\n';
        return EXIT_FAILURE;
      }
    }
    if (mode == "--real-differential") {
      DocumentStore realStore{realDocument};
      const auto originalDocument = realStore.Snapshot();
      std::size_t realNotifications = 0;
      realStore.Subscribe([&](std::shared_ptr<const Document>, std::uint64_t) {
        ++realNotifications;
      });
      GenerationProcess realProcess{std::filesystem::u8path(realGenerator),
                                    realStore, kTestTrajectoryUuid};
      realProcess.Wait();
      realProcess.CommitResult(realStore);
      const auto& result =
          realStore.Snapshot()->trajectories.at(kTestTrajectoryUuid);
      const auto& original =
          originalDocument->trajectories.at(kTestTrajectoryUuid);
      if (realStore.Revision() != 1 || realNotifications != 1 ||
          !result.output || !result.snapshot || !result.config ||
          result.name != original.name || result.version != original.version ||
          result.uuid != original.uuid ||
          wpi::util::json{result.params} != wpi::util::json{original.params} ||
          wpi::util::json{*result.snapshot} !=
              wpi::util::json{original.params} ||
          wpi::util::json{*result.config} !=
              wpi::util::json{originalDocument->project.config} ||
          wpi::util::json{realStore.Snapshot()->project} !=
              wpi::util::json{originalDocument->project} ||
          result.output->waypoints.size() != original.params.waypoints.size() ||
          std::abs(result.output->waypoints.front()) > 1e-9 ||
          result.output->splits != std::vector<std::uint32_t>{0} ||
          result.events.size() != 2 || !result.events[0].from.targetTime ||
          !result.events[1].from.targetTime ||
          std::abs(*result.events[0].from.targetTime -
                   result.output->waypoints.front()) > 1e-9 ||
          std::abs(*result.events[1].from.targetTime -
                   result.output->waypoints.back()) > 1e-9 ||
          result.events[0].from.offset.source != "0.1 s" ||
          result.events[1].from.offset.source != "0.2 s") {
        std::cerr << "real generator document invariants failed\n";
        return EXIT_FAILURE;
      }
      const auto* samples =
          std::get_if<std::optional<wpi::math::DifferentialTrajectory>>(
              &result.output->trajectory);
      if (!samples || !*samples || (*samples)->Samples().size() != 9 ||
          std::abs((*samples)->Samples().front().time.value() -
                   result.output->waypoints.front()) > 1e-9 ||
          std::abs((*samples)->Samples().back().time.value() -
                   result.output->waypoints.back()) > 1e-9 ||
          !realStore.Undo() || realNotifications != 2 ||
          wpi::util::json{realStore.Snapshot()->trajectories.at(
              kTestTrajectoryUuid)} != wpi::util::json{original}) {
        std::cerr << "real generator samples or undo failed\n";
        return EXIT_FAILURE;
      }
    }

    if (mode == "--real-swerve") {
      realDocument.project.type = DriveType::Swerve;
      realDocument.project.config.wheels.swerve = SwerveWheels{};
      auto& modules = realDocument.project.config.wheels.swerve->modules;
      modules[0].source = "Translation2d(0.25 m, 0.25 m)";
      modules[1].source = "Translation2d(0.25 m, -0.25 m)";
      modules[2].source = "Translation2d(-0.25 m, 0.25 m)";
      modules[3].source = "Translation2d(-0.25 m, -0.25 m)";
      DocumentStore swerveStore{realDocument};
      const auto originalSwerve = swerveStore.Snapshot();
      GenerationProcess swerveProcess{std::filesystem::u8path(realGenerator),
                                      swerveStore, kTestTrajectoryUuid};
      swerveProcess.Wait();
      swerveProcess.CommitResult(swerveStore);
      const auto& swerve =
          swerveStore.Snapshot()->trajectories.at(kTestTrajectoryUuid);
      if (swerveStore.Revision() != 1 || !swerve.output || !swerve.snapshot ||
          !swerve.config || swerve.output->waypoints.size() != 2 ||
          swerve.output->splits != std::vector<std::uint32_t>{0} ||
          wpi::util::json{swerve.params} !=
              wpi::util::json{
                  originalSwerve->trajectories.at(kTestTrajectoryUuid)
                      .params} ||
          wpi::util::json{*swerve.snapshot} != wpi::util::json{swerve.params} ||
          wpi::util::json{*swerve.config} !=
              wpi::util::json{originalSwerve->project.config} ||
          swerve.events.size() != 2 || !swerve.events[0].from.targetTime ||
          !swerve.events[1].from.targetTime ||
          std::abs(*swerve.events[0].from.targetTime -
                   swerve.output->waypoints.front()) > 1e-9 ||
          std::abs(*swerve.events[1].from.targetTime -
                   swerve.output->waypoints.back()) > 1e-9) {
        std::cerr << "swerve generator document invariants failed\n";
        return EXIT_FAILURE;
      }
      const auto* swerveSamples =
          std::get_if<std::optional<wpi::math::HolonomicTrajectory>>(
              &swerve.output->trajectory);
      if (!swerveSamples || !*swerveSamples ||
          (*swerveSamples)->Samples().size() != 9 || !swerveStore.Undo() ||
          wpi::util::json{
              swerveStore.Snapshot()->trajectories.at(kTestTrajectoryUuid)} !=
              wpi::util::json{
                  originalSwerve->trajectories.at(kTestTrajectoryUuid)} ||
          !swerveStore.Redo() ||
          !swerveStore.Snapshot()
               ->trajectories.at(kTestTrajectoryUuid)
               .output) {
        std::cerr << "swerve generator samples or history failed\n";
        return EXIT_FAILURE;
      }
    }

    if (mode == "--real-split") {
      realDocument.project.type = DriveType::Differential;
      auto splitTrajectory = realDocument.trajectories.at(kTestTrajectoryUuid);
      auto middle = splitTrajectory.params.waypoints.front();
      middle.uuid = kTestMiddleWaypointUuid;
      middle.pose.source = "Pose2d(length + 0.5 m, 0 m, 0 rad)";
      middle.split = true;
      splitTrajectory.params.waypoints.insert(
          splitTrajectory.params.waypoints.begin() + 1, middle);
      splitTrajectory.events.push_back(
          EventMarker{kTestMiddleEventUuid, "middle",
                      EventMarkerData{std::string{kTestMiddleWaypointUuid},
                                      std::nullopt,
                                      {"0.3 s", wpi::units::second_t{0.3}}}});
      realDocument.trajectories =
          realDocument.trajectories.set(kTestTrajectoryUuid, splitTrajectory);
      DocumentStore splitStore{realDocument};
      const auto originalSplit = splitStore.Snapshot();
      GenerationProcess splitProcess{std::filesystem::u8path(realGenerator),
                                     splitStore, kTestTrajectoryUuid};
      splitProcess.Wait();
      splitProcess.CommitResult(splitStore);
      const auto& splitResult =
          splitStore.Snapshot()->trajectories.at(kTestTrajectoryUuid);
      if (!splitResult.output || !splitResult.snapshot ||
          splitResult.output->waypoints.size() != 3 ||
          splitResult.output->splits != std::vector<std::uint32_t>{0, 8} ||
          splitResult.events.size() != 3 ||
          !splitResult.events[2].from.targetTime ||
          std::abs(*splitResult.events[2].from.targetTime -
                   splitResult.output->waypoints[1]) > 1e-9 ||
          wpi::util::json{splitResult.params} !=
              wpi::util::json{
                  originalSplit->trajectories.at(kTestTrajectoryUuid).params}) {
        std::cerr << "intermediate split or UUID event invariant failed\n";
        return EXIT_FAILURE;
      }
      const auto* splitSamples =
          std::get_if<std::optional<wpi::math::DifferentialTrajectory>>(
              &splitResult.output->trajectory);
      if (!splitSamples || !*splitSamples ||
          (*splitSamples)->Samples().size() != 17 ||
          std::abs((*splitSamples)->Samples()[8].time.value() -
                   splitResult.output->waypoints[1]) > 1e-9 ||
          !splitStore.Undo() ||
          wpi::util::json{
              splitStore.Snapshot()->trajectories.at(kTestTrajectoryUuid)} !=
              wpi::util::json{
                  originalSplit->trajectories.at(kTestTrajectoryUuid)}) {
        std::cerr << "intermediate split samples or undo failed\n";
        return EXIT_FAILURE;
      }
    }
    return EXIT_SUCCESS;
  }
  return EXIT_FAILURE;
}
