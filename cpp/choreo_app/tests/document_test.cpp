// Copyright (c) Choreo contributors

#include "choreo/document/document.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <limits>
#include <map>
#include <numbers>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <wpilib-expression/expression.hpp>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "choreo/document/document_store.hpp"
#include "choreo/document/evaluation.hpp"
#include "choreo/document/history.hpp"
#include "document_test_fixture.hpp"

template <typename ExpressionType>
bool EvaluatesTo(wpilib::expression::EvaluationContext& context,
                 std::string_view source, double expected,
                 double tolerance = 1e-10) {
  using Dimension = typename ExpressionType::DimensionType;
  const auto measurement = context.Evaluate(
      source, choreo::document::evaluation::RuntimeDimension<Dimension>::unit);
  const auto value =
      choreo::document::evaluation::FromMeasurement<Dimension>(measurement);
  if (!value || std::abs(value->value() - expected) > tolerance) {
    std::cerr << "Expression '" << source << "' did not evaluate to "
              << expected << '\n';
    return false;
  }
  return true;
}

bool TestNonpositiveTargetIntervalIsRejected() {
  using namespace choreo::document;
  for (const auto* expression : {"0 s", "-1 s"}) {
    DocumentStore store{MakeTestDocument(MakeTestProject())};
    auto candidate = *store.Snapshot();
    auto trajectory = candidate.trajectories.at(kTestTrajectoryUuid);
    trajectory.params.targetDt.source = expression;
    candidate.trajectories =
        candidate.trajectories.set(kTestTrajectoryUuid, trajectory);
    const auto before = store.Snapshot();
    try {
      store.Commit(std::move(candidate));
      std::cerr << "Accepted nonpositive target interval " << expression
                << '\n';
      return false;
    } catch (const evaluation::EvaluationError& error) {
      if (error.Field() != "params.targetDt" || store.Snapshot() != before) {
        std::cerr
            << "Nonpositive target interval did not preserve the snapshot\n";
        return false;
      }
    }
  }
  return true;
}

bool TestRobotMetricsEvaluateDraftExpressions() {
  using namespace choreo::document;
  auto project = MakeTestDocument(MakeTestProject()).project;
  project.type = DriveType::Differential;
  project.config.radius.source = "length / 40";
  const auto metrics = evaluation::EvaluateRobotMetrics(project);
  if (std::abs(metrics.tractionAcceleration - 9.81) > 1e-10 ||
      std::abs(metrics.motorAcceleration - 96.0) > 1e-10 ||
      std::abs(metrics.floorSpeed - std::numbers::pi / 60) > 1e-10 ||
      std::abs(metrics.floorAcceleration - 9.81) > 1e-10 ||
      std::abs(metrics.angularSpeed - std::numbers::pi / 15) > 1e-10 ||
      std::abs(metrics.angularAcceleration - 4.0875) > 1e-10) {
    std::cerr << "Robot metrics did not use evaluated draft values\n";
    return false;
  }
  return true;
}

bool TestRobotMetricsRejectZeroDriveRadius() {
  using namespace choreo::document;
  auto project = MakeTestDocument(MakeTestProject()).project;
  project.type = DriveType::Differential;
  project.config.wheels.differential->trackwidth.source = "0 m";
  try {
    evaluation::EvaluateRobotMetrics(project);
    std::cerr << "Robot metrics accepted a zero drive radius\n";
    return false;
  } catch (const std::invalid_argument&) {
    return true;
  }
}

bool TestSwerveRobotMetricsUseModulePosition() {
  using namespace choreo::document;
  auto project = MakeTestDocument(MakeTestProject()).project;
  project.config.wheels.swerve = SwerveWheels{};
  for (auto& module : project.config.wheels.swerve->modules) {
    module.source = "Translation2d(0.3 m, 0.4 m)";
  }
  const auto metrics = evaluation::EvaluateRobotMetrics(project);
  if (std::abs(metrics.angularSpeed - std::numbers::pi / 30) > 1e-10) {
    std::cerr << "Swerve angular speed did not use the module position\n";
    return false;
  }
  return true;
}

bool TestNestedEventWaitEvaluationAndRename() {
  using namespace choreo::document;
  constexpr char kTimeVariableUuid[] = "00000000-0000-4000-8000-000000002010";
  auto document = MakeTestDocument(MakeTestProject());
  document.project.variables.emplace(
      kTimeVariableUuid,
      Variable{"delay", "timing", "2 s", VariableType::Quantity,
               std::map<std::string, int>{{"second", 1}}, 0.0});
  auto trajectory = document.trajectories.at(kTestTrajectoryUuid);
  EventCommand wait{WaitEventCommand{{"timing.delay", {}}}};
  EventCommand nestedCommand{GroupEventCommand{"race", {wait}}};
  EventCommand rootCommand{GroupEventCommand{"sequential", {nestedCommand}}};
  trajectory.events.push_back(EventMarker{
      kTestStartEventUuid, "Marker",
      EventMarkerData{WaypointBoundary::First, std::nullopt, {"0 s", {}}},
      rootCommand});
  document.trajectories =
      document.trajectories.set(kTestTrajectoryUuid, trajectory);
  DocumentStore store{document};
  auto getWait = [](const Document& snapshot) -> const WaitEventCommand& {
    const auto& root = std::get<GroupEventCommand>(
        snapshot.trajectories.at(kTestTrajectoryUuid).events[0].event->data);
    const auto& nested = std::get<GroupEventCommand>(root.commands[0].data);
    return std::get<WaitEventCommand>(nested.commands[0].data);
  };
  if (getWait(*store.Snapshot()).waitTime.value.value() != 2.0) {
    std::cerr << "Nested event wait did not evaluate its variable\n";
    return false;
  }
  store.RenameVariable(kTimeVariableUuid, "duration");
  if (getWait(*store.Snapshot()).waitTime.source != "timing.duration" ||
      getWait(*store.Snapshot()).waitTime.value.value() != 2.0) {
    std::cerr << "Variable rename did not update nested event wait\n";
    return false;
  }
  auto invalid = *store.Snapshot();
  auto invalidTrajectory = invalid.trajectories.at(kTestTrajectoryUuid);
  auto& root =
      std::get<GroupEventCommand>(invalidTrajectory.events[0].event->data);
  auto& nested = std::get<GroupEventCommand>(root.commands[0].data);
  std::get<WaitEventCommand>(nested.commands[0].data).waitTime.source = "1 m";
  invalid.trajectories =
      invalid.trajectories.set(kTestTrajectoryUuid, invalidTrajectory);
  const auto before = store.Snapshot();
  try {
    store.Commit(std::move(invalid));
    std::cerr << "Event wait accepted a non-time expression\n";
    return false;
  } catch (const std::exception&) {
  }
  return store.Snapshot() == before;
}

bool TestTransformChainExpressionEvaluation() {
  using namespace choreo::document;
  const std::string expression =
      "Pose2d(0 m, 0 m, 0 rad)"
      ".TransformBy(Transform2d(1 m, 0 m, 90 deg))"
      ".TransformBy(Transform2d(2 m, 0 m, 0 deg))";
  wpilib::expression::EvaluationContext context;
  return EvaluatesTo<decltype(RobotConfig{}.radius)>(
             context, expression + ".X()", 1.0) &&
         EvaluatesTo<decltype(RobotConfig{}.radius)>(context,
                                                     expression + ".Y()", 2.0);
}

bool TestEllipseRotationExpressionEvaluation() {
  using namespace choreo::document;
  const std::string expression =
      "Ellipse2d(Pose2d(0 m, 0 m, 0 rad), 2 m, 1 m)"
      ".TransformBy(Transform2d(0 m, 0 m, 45 deg))";
  wpilib::expression::EvaluationContext context;
  return EvaluatesTo<decltype(HeadingConstraint{}.tolerance)>(
      context, expression + ".Rotation().Radians()", std::acos(-1.0) / 4.0);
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
  if (argc != 2) {
    return EXIT_FAILURE;
  }
  using namespace choreo::document;

  static_assert(std::is_constructible_v<wpi::units::meter_t,
                                        decltype(RobotConfig{}.radius)::Value>);
  static_assert(
      std::is_constructible_v<wpi::units::radians_per_second_t,
                              decltype(MotorConfig{}.freeSpeed)::Value>);
  static_assert(
      evaluation::RuntimeDimension<dimension::Angle>::unit.base_units()
          .radian() == 1);
  static_assert(std::is_same_v<decltype(MotorConfig{}.freeSpeed),
                               Expression<dimension::AngularVelocity>>);
  static_assert(std::is_same_v<decltype(MotorConfig{}.kT),
                               Expression<dimension::TorqueConstant>>);
  static_assert(std::is_same_v<decltype(MotorConfig{}.kV),
                               Expression<dimension::BackEmfConstant>>);

  wpilib::expression::EvaluationContext context;
  auto length = evaluation::FromMeasurement<dimension::Length>(context.Evaluate(
      "2 ft", evaluation::RuntimeDimension<dimension::Length>::unit));
  auto angularSpeed =
      evaluation::FromMeasurement<dimension::AngularVelocity>(context.Evaluate(
          "60 RPM",
          evaluation::RuntimeDimension<dimension::AngularVelocity>::unit));
  auto wrongDimension =
      evaluation::FromMeasurement<dimension::Length>(context.Evaluate("2 s"));
  const units::precise_unit currencyUnit{
      units::detail::unit_data{0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0}};
  const units::precise_unit countUnit{
      units::detail::unit_data{0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0}};
  if (!length || std::abs(length->value() - 0.6096) > 1e-12 || !angularSpeed ||
      std::abs(angularSpeed->value() - 6.283185307179586) > 1e-12 ||
      wrongDimension ||
      evaluation::FromMeasurement<dimension::Dimensionless>(
          units::precise_measurement{1.0, currencyUnit}) ||
      evaluation::FromMeasurement<dimension::Dimensionless>(
          units::precise_measurement{1.0, countUnit}) ||
      evaluation::FromMeasurement<dimension::Length>(units::precise_measurement{
          std::numeric_limits<double>::infinity(),
          evaluation::RuntimeDimension<dimension::Length>::unit})) {
    return EXIT_FAILURE;
  }
  if (!EvaluatesTo<decltype(MotorConfig{}.stallTorque)>(context, "3 N*m",
                                                        3.0) ||
      !EvaluatesTo<decltype(MotorConfig{}.kT)>(context, "0.018 N*m/A", 0.018) ||
      !EvaluatesTo<decltype(MotorConfig{}.kV)>(context, "0.02 V*s/rad", 0.02) ||
      !EvaluatesTo<decltype(MotorConfig{}.supplyLimit)>(context, "40 A",
                                                        40.0) ||
      !EvaluatesTo<decltype(RobotConfig{}.mass)>(context, "5 kg", 5.0) ||
      !EvaluatesTo<decltype(RobotConfig{}.inertia)>(context, "3 kg*m^2", 3.0) ||
      !EvaluatesTo<decltype(RobotConfig{}.gearing)>(context, "6.5", 6.5) ||
      !EvaluatesTo<decltype(MaxLinearVelocity{}.max)>(context, "3 m/s", 3.0) ||
      !EvaluatesTo<decltype(MaxLinearAcceleration{}.max)>(context, "2 m/s^2",
                                                          2.0) ||
      !EvaluatesTo<decltype(MaxAngularVelocity{}.max)>(context, "2 rad/s",
                                                       2.0) ||
      !EvaluatesTo<decltype(HeadingConstraint{}.tolerance)>(
          context, "90 deg", 1.5707963267948966) ||
      !EvaluatesTo<decltype(Parameters{}.targetDt)>(context, "20 ms", 0.02) ||
      !EvaluatesTo<decltype(EventMarkerData{}.offset)>(context, "1 s", 1.0)) {
    return EXIT_FAILURE;
  }

  Waypoint waypoint{kTestWaypointUuid,
                    {"Pose2d()", wpi::math::Pose2d{}},
                    10,
                    false,
                    true,
                    true,
                    false};
  auto restoredWaypoint = Waypoint::FromJson(waypoint.ToJson());
  if (restoredWaypoint.uuid != waypoint.uuid ||
      restoredWaypoint.pose.source != waypoint.pose.source ||
      restoredWaypoint.pose.value != waypoint.pose.value ||
      restoredWaypoint.intervals != waypoint.intervals ||
      restoredWaypoint.fixTranslation != waypoint.fixTranslation) {
    return EXIT_FAILURE;
  }
  Expression<dimension::Length> lengthExpression{"2 ft", *length};
  auto restoredLength =
      Expression<dimension::Length>::FromJson(lengthExpression.ToJson());
  if (restoredLength.source != lengthExpression.source ||
      restoredLength.value != lengthExpression.value) {
    return EXIT_FAILURE;
  }
  RobotConfig config;
  config.wheels.differential = DifferentialWheels{lengthExpression};
  config.wheels.swerve = SwerveWheels{};
  config.wheels.mecanum = MecanumWheels{};
  config.bumpers = {"polygon",
                    wpi::math::Polygon2d{std::vector<wpi::math::Translation2d>{
                        wpi::math::Translation2d{},
                        wpi::math::Translation2d{wpi::units::meter_t{1},
                                                 wpi::units::meter_t{0}},
                        wpi::math::Translation2d{wpi::units::meter_t{0},
                                                 wpi::units::meter_t{1}}}}};
  const auto configJson = config.ToJson();
  if (RobotConfig::FromJson(configJson).ToJson() != configJson) {
    return EXIT_FAILURE;
  }
  CodeGenConfig codegen;
  codegen.genVars = false;
  if (CodeGenConfig::FromJson(codegen.ToJson()).ToJson() != codegen.ToJson()) {
    return EXIT_FAILURE;
  }
  Project variablesProject = MakeTestProject();
  auto evaluated = evaluation::EvaluateVariables(variablesProject);
  if (std::get<double>(evaluated.variables.at(kTestTwiceVariableUuid).value) !=
          4.0 ||
      std::get<double>(
          variablesProject.variables.at(kTestTwiceVariableUuid).value) != 0.0) {
    return EXIT_FAILURE;
  }
  variablesProject.variables.at(kTestLengthVariableUuid).expression = "twice";
  try {
    evaluation::EvaluateVariables(variablesProject);
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }
  if (std::get<double>(
          variablesProject.variables.at(kTestLengthVariableUuid).value) !=
      0.0) {
    return EXIT_FAILURE;
  }
  variablesProject.variables.at(kTestLengthVariableUuid).expression = "1 s";
  try {
    evaluation::EvaluateVariables(variablesProject);
    return EXIT_FAILURE;
  } catch (const evaluation::EvaluationError& error) {
    if (error.ObjectId() != kTestLengthVariableUuid ||
        error.Field() != "expression") {
      return EXIT_FAILURE;
    }
  }
  variablesProject.variables.at(kTestLengthVariableUuid).expression = "2 m";
  Document candidate = MakeTestDocument(variablesProject);
  Trajectory candidateTrajectory =
      candidate.trajectories.at(kTestTrajectoryUuid);
  const auto evaluatedDocument = evaluation::EvaluateDocument(candidate);
  const auto& evaluatedTrajectory =
      evaluatedDocument.trajectories.at(kTestTrajectoryUuid);
  if (evaluatedTrajectory.params.waypoints[0].pose.value.X().value() != 2.0 ||
      std::get<KeepInCircle>(evaluatedTrajectory.params.constraints[0].data)
              .circle.value.XSemiAxis()
              .value() != 2.0 ||
      evaluatedTrajectory.snapshot->waypoints[0].pose.value.X().value() !=
          0.0 ||
      candidate.trajectories.at(kTestTrajectoryUuid)
              .params.waypoints[0]
              .pose.value.X()
              .value() != 0.0) {
    return EXIT_FAILURE;
  }
  auto accelerationDocument = candidate;
  auto accelerationTrajectory = candidateTrajectory;
  accelerationTrajectory.params.constraints[0].data =
      MaxLinearAcceleration{{"length / (1 s^2)", {}}};
  accelerationDocument.trajectories = accelerationDocument.trajectories.set(
      kTestTrajectoryUuid, accelerationTrajectory);
  const auto evaluatedAcceleration =
      evaluation::EvaluateDocument(accelerationDocument);
  if (std::get<MaxLinearAcceleration>(
          evaluatedAcceleration.trajectories.at(kTestTrajectoryUuid)
              .params.constraints[0]
              .data)
          .max.value.value() != 2.0) {
    std::cerr << "acceleration expression did not evaluate in m/s^2\n";
    return EXIT_FAILURE;
  }
  for (const auto* invalidExpression : {"-1 m/s^2", "1 m/s"}) {
    std::get<MaxLinearAcceleration>(
        accelerationTrajectory.params.constraints[0].data)
        .max.source = invalidExpression;
    accelerationDocument.trajectories = accelerationDocument.trajectories.set(
        kTestTrajectoryUuid, accelerationTrajectory);
    try {
      evaluation::EvaluateDocument(accelerationDocument);
      std::cerr << "invalid acceleration expression was accepted: "
                << invalidExpression << '\n';
      return EXIT_FAILURE;
    } catch (const evaluation::EvaluationError& error) {
      if (error.ObjectId() != kTestConstraintUuid ||
          error.Field() != "data.max") {
        return EXIT_FAILURE;
      }
    }
  }
  accelerationTrajectory.params.constraints[0].data =
      MaxLinearAcceleration{{"length / (1 s^2)", {}}};
  accelerationDocument.trajectories = accelerationDocument.trajectories.set(
      kTestTrajectoryUuid, accelerationTrajectory);
  DocumentStore accelerationStore{accelerationDocument};
  accelerationStore.RenameVariable(kTestLengthVariableUuid, "width");
  if (std::get<MaxLinearAcceleration>(accelerationStore.Snapshot()
                                          ->trajectories.at(kTestTrajectoryUuid)
                                          .params.constraints[0]
                                          .data)
          .max.source != "width / (1 s^2)") {
    std::cerr << "renaming a variable did not update acceleration\n";
    return EXIT_FAILURE;
  }
  auto stopDocument = candidate;
  auto stopTrajectory = candidateTrajectory;
  stopTrajectory.params.constraints[0].data = StopPoint{};
  stopTrajectory.params.constraints[0].to = WaypointBoundary::Last;
  stopDocument.trajectories =
      stopDocument.trajectories.set(kTestTrajectoryUuid, stopTrajectory);
  try {
    evaluation::EvaluateDocument(stopDocument);
    std::cerr << "stop point accepted a range\n";
    return EXIT_FAILURE;
  } catch (const evaluation::EvaluationError& error) {
    if (error.ObjectId() != kTestConstraintUuid || error.Field() != "to") {
      return EXIT_FAILURE;
    }
  }
  auto pointDocument = candidate;
  auto pointTrajectory = candidateTrajectory;
  pointTrajectory.params.constraints[0].data =
      PointAt{{"length", {}}, {"1 m", {}}, {"1 deg", {}}, false};
  pointDocument.trajectories =
      pointDocument.trajectories.set(kTestTrajectoryUuid, pointTrajectory);
  const auto evaluatedPoint = evaluation::EvaluateDocument(pointDocument);
  if (std::get<PointAt>(evaluatedPoint.trajectories.at(kTestTrajectoryUuid)
                            .params.constraints[0]
                            .data)
          .x.value.value() != 2.0) {
    std::cerr << "point-at position did not evaluate\n";
    return EXIT_FAILURE;
  }
  DocumentStore pointStore{pointDocument};
  pointStore.RenameVariable(kTestLengthVariableUuid, "width");
  if (std::get<PointAt>(pointStore.Snapshot()
                            ->trajectories.at(kTestTrajectoryUuid)
                            .params.constraints[0]
                            .data)
          .x.source != "width") {
    std::cerr << "renaming a variable did not update point-at position\n";
    return EXIT_FAILURE;
  }
  for (const auto* invalidTolerance : {"-1 deg", "181 deg"}) {
    std::get<PointAt>(pointTrajectory.params.constraints[0].data)
        .tolerance.source = invalidTolerance;
    pointDocument.trajectories =
        pointDocument.trajectories.set(kTestTrajectoryUuid, pointTrajectory);
    try {
      evaluation::EvaluateDocument(pointDocument);
      std::cerr << "invalid point-at tolerance was accepted\n";
      return EXIT_FAILURE;
    } catch (const evaluation::EvaluationError& error) {
      if (error.ObjectId() != kTestConstraintUuid ||
          error.Field() != "data.tolerance") {
        return EXIT_FAILURE;
      }
    }
  }
  auto invalidCircle = candidateTrajectory;
  std::get<KeepInCircle>(invalidCircle.params.constraints[0].data)
      .circle.source = "Ellipse2d(Translation2d(), -1.0)";
  auto invalidCircleDocument = candidate;
  invalidCircleDocument.trajectories = invalidCircleDocument.trajectories.set(
      kTestTrajectoryUuid, invalidCircle);
  try {
    evaluation::EvaluateDocument(invalidCircleDocument);
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }
  std::get<KeepInCircle>(invalidCircle.params.constraints[0].data)
      .circle.source = "Ellipse2d(Translation2d(), 0.0)";
  invalidCircleDocument.trajectories = invalidCircleDocument.trajectories.set(
      kTestTrajectoryUuid, invalidCircle);
  try {
    evaluation::EvaluateDocument(invalidCircleDocument);
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }
  std::get<KeepInCircle>(invalidCircle.params.constraints[0].data)
      .circle.source = "Ellipse2d(Pose2d(), 1 m, 2 m)";
  invalidCircleDocument.trajectories = invalidCircleDocument.trajectories.set(
      kTestTrajectoryUuid, invalidCircle);
  try {
    evaluation::EvaluateDocument(invalidCircleDocument);
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }
  DocumentStore store{candidate};
  DocumentStore generatedStore{candidate};
  std::size_t generationNotifications = 0;
  generatedStore.Subscribe([&](std::shared_ptr<const Document>, std::uint64_t) {
    ++generationNotifications;
  });
  auto generated =
      generatedStore.Snapshot()->trajectories.at(kTestTrajectoryUuid);
  generated.config = generatedStore.Snapshot()->project.config;
  generated.snapshot = generated.params;
  generated.output = TrajectoryOutput{};
  generated.output->trajectory = std::optional<wpi::math::HolonomicTrajectory>{
      wpi::math::HolonomicTrajectory{std::vector<wpi::math::HolonomicSample>{
          wpi::math::HolonomicSample{}}}};
  generatedStore.CommitGeneratedTrajectory(generated, 0);
  if (generatedStore.Revision() != 1 || generationNotifications != 1 ||
      !generatedStore.Snapshot()->trajectories.at(kTestTrajectoryUuid).output ||
      !generatedStore.Undo() ||
      generatedStore.Snapshot()->trajectories.at(kTestTrajectoryUuid).output ||
      !generatedStore.Redo()) {
    std::cerr << "generated trajectory commit or history failed\n";
    return EXIT_FAILURE;
  }
  const auto beforeStaleGeneration = generatedStore.Snapshot();
  try {
    generatedStore.CommitGeneratedTrajectory(generated, 0);
    return EXIT_FAILURE;
  } catch (const std::invalid_argument&) {
  }
  if (generatedStore.Snapshot() != beforeStaleGeneration) {
    std::cerr << "stale generation changed the document\n";
    return EXIT_FAILURE;
  }
  DocumentStore notificationStore{candidate};
  std::vector<std::uint64_t> observedRevisions;
  std::vector<std::uint64_t> otherRevisions;
  const auto listenerId = notificationStore.Subscribe(
      [&](std::shared_ptr<const Document> snapshot, std::uint64_t revision) {
        observedRevisions.push_back(revision);
        if (revision == 1) {
          auto nested = *snapshot;
          nested.project.name = "nested";
          notificationStore.Commit(std::move(nested));
        }
      });
  notificationStore.Subscribe(
      [](std::shared_ptr<const Document>, std::uint64_t) {
        throw std::runtime_error("listener error");
      });
  notificationStore.Subscribe(
      [&](std::shared_ptr<const Document>, std::uint64_t revision) {
        otherRevisions.push_back(revision);
      });
  auto notified = *notificationStore.Snapshot();
  notified.project.name = "first";
  notificationStore.Commit(notified);
  if (observedRevisions != std::vector<std::uint64_t>{1, 2} ||
      otherRevisions != std::vector<std::uint64_t>{1, 2} ||
      notificationStore.TakeNotificationErrors().size() != 2 ||
      notificationStore.Snapshot()->project.name != "nested") {
    return EXIT_FAILURE;
  }
  notificationStore.Unsubscribe(listenerId);
  if (!notificationStore.Undo() || observedRevisions.size() != 2 ||
      otherRevisions != std::vector<std::uint64_t>{1, 2, 3} ||
      notificationStore.TakeNotificationErrors().size() != 1) {
    return EXIT_FAILURE;
  }
  auto namespaced = candidate;
  namespaced.project.variables.at(kTestLengthVariableUuid).namespacePath =
      "field";
  namespaced.project.variables.at(kTestTwiceVariableUuid).expression =
      "field.length * 2";
  namespaced.project.variables.emplace(
      kTestOccupiedVariableUuid,
      Variable{"occupied", "field", "1 m", VariableType::Quantity,
               std::map<std::string, int>{{"meter", 1}}, 0.0});
  namespaced.project.config.wheels.differential->trackwidth.source =
      "field.length / 4";
  auto namespacedTrajectory = namespaced.trajectories.at(kTestTrajectoryUuid);
  namespacedTrajectory.params.waypoints[0].pose.source =
      "Pose2d(field.length + 0 m, 0 m, 0 rad)";
  namespaced.trajectories =
      namespaced.trajectories.set(kTestTrajectoryUuid, namespacedTrajectory);
  auto secondTrajectory = namespacedTrajectory;
  secondTrajectory.uuid = kTestSecondTrajectoryUuid;
  namespaced.trajectories =
      namespaced.trajectories.set(secondTrajectory.uuid, secondTrajectory);
  DocumentStore renameStore{namespaced};
  const auto beforeRename = renameStore.Snapshot();
  renameStore.RenameVariable(kTestLengthVariableUuid, "width");
  const auto renamed = renameStore.Snapshot();
  if (renamed->project.variables.at(kTestLengthVariableUuid).name != "width" ||
      renamed->project.variables.at(kTestTwiceVariableUuid).expression !=
          "field.width * 2" ||
      renamed->project.config.wheels.differential->trackwidth.source !=
          "field.width / 4" ||
      renamed->trajectories.at(kTestSecondTrajectoryUuid)
              .params.waypoints[0]
              .pose.source != "Pose2d(field.width + 0 m, 0 m, 0 rad)" ||
      renamed->trajectories.at(kTestTrajectoryUuid)
              .snapshot->waypoints[0]
              .pose.source != beforeRename->trajectories.at(kTestTrajectoryUuid)
                                  .snapshot->waypoints[0]
                                  .pose.source ||
      !renameStore.Undo() ||
      renameStore.Snapshot()
              ->project.variables.at(kTestLengthVariableUuid)
              .name != "length" ||
      !renameStore.Redo()) {
    return EXIT_FAILURE;
  }
  const auto beforeCollision = renameStore.Snapshot();
  const auto beforeCollisionRevision = renameStore.Revision();
  try {
    renameStore.RenameVariable(kTestLengthVariableUuid, "occupied");
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }
  if (renameStore.Snapshot() != beforeCollision ||
      renameStore.Revision() != beforeCollisionRevision) {
    return EXIT_FAILURE;
  }
  const auto oldSnapshot = store.Snapshot();
  auto invalidReference = *oldSnapshot;
  auto invalidTrajectory =
      invalidReference.trajectories.at(kTestTrajectoryUuid);
  invalidTrajectory.params.constraints[0].from = std::string{"missing"};
  invalidReference.trajectories =
      invalidReference.trajectories.set(kTestTrajectoryUuid, invalidTrajectory);
  try {
    store.Commit(invalidReference);
    return EXIT_FAILURE;
  } catch (const evaluation::EvaluationError& error) {
    if (error.ObjectId() != kTestConstraintUuid || error.Field() != "from") {
      return EXIT_FAILURE;
    }
  }
  if (store.Snapshot() != oldSnapshot || store.Revision() != 0) {
    return EXIT_FAILURE;
  }
  store.Commit(*oldSnapshot);
  if (store.Revision() != 0 || store.CanUndo()) {
    return EXIT_FAILURE;
  }
  auto changed = *oldSnapshot;
  changed.project.variables.at(kTestLengthVariableUuid).expression = "3 m";
  store.Commit(changed, store.Revision());
  if (store.Snapshot()
              ->trajectories.at(kTestTrajectoryUuid)
              .params.waypoints[0]
              .pose.value.X()
              .value() != 3.0 ||
      oldSnapshot->trajectories.at(kTestTrajectoryUuid)
              .params.waypoints[0]
              .pose.value.X()
              .value() != 2.0 ||
      !store.Undo() || !store.Redo()) {
    return EXIT_FAILURE;
  }
  const auto serialized = store.Serialize();
  const auto revisionBeforeReload = store.Revision();
  store.Reload(serialized);
  if (store.Revision() <= revisionBeforeReload || store.CanUndo() ||
      store.Snapshot()
              ->trajectories.at(kTestTrajectoryUuid)
              .params.waypoints[0]
              .pose.value.X()
              .value() != 3.0) {
    return EXIT_FAILURE;
  }
  try {
    store.Commit(changed, revisionBeforeReload);
    return EXIT_FAILURE;
  } catch (const std::invalid_argument&) {
  }
  auto invalidSerialized = serialized;
  invalidSerialized.project = "{}";
  const auto beforeFailedReload = store.Snapshot();
  try {
    store.Reload(invalidSerialized);
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }
  if (store.Snapshot() != beforeFailedReload) {
    return EXIT_FAILURE;
  }
  const std::filesystem::path testDirectory{argv[1]};
  DocumentFiles files{
      testDirectory / "document-test.chor",
      {{kTestTrajectoryUuid, testDirectory / "document-test.traj"}}};
  auto duplicateFiles = files;
  duplicateFiles.trajectories[kTestTrajectoryUuid] = files.project;
  try {
    store.SaveFiles(duplicateFiles);
    return EXIT_FAILURE;
  } catch (const std::invalid_argument&) {
  }
#if defined(_WIN32)
  duplicateFiles.project = testDirectory / "document-case.chor";
  duplicateFiles.trajectories[kTestTrajectoryUuid] =
      testDirectory / "DOCUMENT-CASE.CHOR";
  try {
    store.SaveFiles(duplicateFiles);
    return EXIT_FAILURE;
  } catch (const std::invalid_argument&) {
  }
#endif
  if (!store.SaveFiles(files).Success()) {
    return EXIT_FAILURE;
  }
  if (store.IsProjectDirty() || store.IsTrajectoryDirty(kTestTrajectoryUuid)) {
    std::cerr << "dirty immediately after save\n";
    return EXIT_FAILURE;
  }
  auto unsaved = *store.Snapshot();
  unsaved.project.variables.at(kTestLengthVariableUuid).expression = "4 m";
  store.Commit(unsaved);
  if (!store.IsProjectDirty() ||
      !store.IsTrajectoryDirty(kTestTrajectoryUuid) || !store.Undo() ||
      store.IsProjectDirty() || store.IsTrajectoryDirty(kTestTrajectoryUuid)) {
    std::cerr << "dirty tracking failed across edit and undo\n";
    return EXIT_FAILURE;
  }
  store.ReloadFiles(files);
  if (store.Snapshot()
          ->trajectories.at(kTestTrajectoryUuid)
          .params.waypoints[0]
          .pose.value.X()
          .value() != 3.0) {
    return EXIT_FAILURE;
  }
  auto brokenFiles = files;
  brokenFiles.trajectories[kTestTrajectoryUuid] =
      testDirectory / "missing-directory" / "document-test.traj";
  const auto partialSave = store.SaveFiles(brokenFiles);
  if (partialSave.projectError ||
      !partialSave.trajectoryErrors.contains(kTestTrajectoryUuid)) {
    return EXIT_FAILURE;
  }
  if (store.IsProjectDirty() || !store.IsTrajectoryDirty(kTestTrajectoryUuid)) {
    std::cerr << "incorrect dirty state after partial save\n";
    return EXIT_FAILURE;
  }
  const auto beforeFailedFileReload = store.Snapshot();
  try {
    store.ReloadFiles(brokenFiles);
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }
  if (store.Snapshot() != beforeFailedFileReload) {
    return EXIT_FAILURE;
  }
  std::filesystem::remove(files.project);
  std::filesystem::remove(files.trajectories.at(kTestTrajectoryUuid));
  candidateTrajectory.params.waypoints[0].pose.source =
      "Pose2d(length, 0 s, 0 rad)";
  candidate.trajectories =
      candidate.trajectories.set(kTestTrajectoryUuid, candidateTrajectory);
  try {
    evaluation::EvaluateDocument(candidate);
    return EXIT_FAILURE;
  } catch (const evaluation::EvaluationError& error) {
    if (error.ObjectId() != kTestWaypointUuid || error.Field() != "pose") {
      return EXIT_FAILURE;
    }
  }
  if (candidate.project.config.mass.value.value() != 0.0) {
    return EXIT_FAILURE;
  }
  Trajectory trajectory;
  trajectory.uuid = kTestStandaloneTrajectoryUuid;
  trajectory.name = "Path";
  trajectory.params.waypoints = std::vector<Waypoint>{waypoint};
  Document original;
  original.trajectories =
      original.trajectories.set(trajectory.uuid, trajectory);

  trajectory.name = "Updated";
  Document updated = original;
  updated.trajectories = original.trajectories.set(trajectory.uuid, trajectory);
  if (original.trajectories.at(trajectory.uuid).name != "Path" ||
      updated.trajectories.at(trajectory.uuid).name != "Updated" ||
      original.trajectories.at(trajectory.uuid)
              .params.waypoints[0]
              .pose.source != "Pose2d()") {
    return EXIT_FAILURE;
  }

  TrajectoryOutput emptyDifferential{
      {}, {}, std::optional<wpi::math::DifferentialTrajectory>{}};
  trajectory.output = emptyDifferential;
  updated.trajectories = updated.trajectories.set(trajectory.uuid, trajectory);
  const auto& output = updated.trajectories.at(trajectory.uuid).output;
  if (original.trajectories.at(trajectory.uuid).output || !output ||
      !std::holds_alternative<std::optional<wpi::math::DifferentialTrajectory>>(
          output->trajectory) ||
      std::get<std::optional<wpi::math::DifferentialTrajectory>>(
          output->trajectory)) {
    return EXIT_FAILURE;
  }

  SnapshotHistory history{original, 1};
  auto initial = history.Snapshot();
  history.Commit(updated);
  if (!history.CanUndo() || history.Revision() != 1 || !history.Undo() ||
      history.Snapshot()->trajectories.at(trajectory.uuid).name != "Path" ||
      !history.Redo() ||
      history.Snapshot()->trajectories.at(trajectory.uuid).name != "Updated") {
    return EXIT_FAILURE;
  }
  Document next = *history.Snapshot();
  next.project.name = "New project";
  history.Commit(next);
  if (!history.Undo() || history.Undo() || !history.CanRedo() ||
      initial->trajectories.at(trajectory.uuid).name != "Path") {
    return EXIT_FAILURE;
  }
  history.Commit(original);
  if (history.CanRedo() || history.Redo()) {
    return EXIT_FAILURE;
  }

  SnapshotHistory noHistory{original, 0};
  noHistory.Commit(updated);
  if (noHistory.CanUndo() || noHistory.Undo()) {
    return EXIT_FAILURE;
  }

  if (!TestNonpositiveTargetIntervalIsRejected() ||
      !TestRobotMetricsEvaluateDraftExpressions() ||
      !TestRobotMetricsRejectZeroDriveRadius() ||
      !TestSwerveRobotMetricsUseModulePosition() ||
      !TestNestedEventWaitEvaluationAndRename() ||
      !TestTransformChainExpressionEvaluation() ||
      !TestEllipseRotationExpressionEvaluation()) {
    return EXIT_FAILURE;
  }

  return EXIT_SUCCESS;
}
