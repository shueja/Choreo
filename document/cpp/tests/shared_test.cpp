// Copyright (c) Choreo contributors

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include <wpi/util/json.hpp>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "choreo/document/document.hpp"
#include "choreo/document/project.hpp"
#include "choreo/document/robot_trajectory.hpp"
#include "choreo/document/variable.hpp"

bool Rejects(const wpi::util::json& json) {
  try {
    choreo::document::LoadRobotTrajectory(json.to_string());
    return false;
  } catch (const std::exception&) {
    return true;
  }
}

bool TestEventCommandSerialization() {
  using choreo::document::EventCommand;
  using Json = wpi::util::json;
  const auto named =
      Json::object("type", "named", "data", Json::object("name", "Intake"));
  const auto unnamed =
      Json::object("type", "named", "data", Json::object("name", nullptr));
  const auto wait = Json::object(
      "type", "wait", "data",
      Json::object("waitTime", Json::object("exp", "1 s", "val", 1.0)));
  for (const auto& command : {named, unnamed, wait}) {
    if (Json{command.get<EventCommand>()} != command) {
      std::cerr << "Event command did not round-trip\n";
      return false;
    }
  }
  for (const std::string type :
       {"sequential", "parallel", "deadline", "race"}) {
    const auto nested =
        Json::object("type", type, "data",
                     Json::object("commands", std::vector<Json>{named, wait}));
    if (Json{nested.get<EventCommand>()} != nested) {
      std::cerr << type << " event command did not round-trip\n";
      return false;
    }
  }
  auto invalid = wait;
  invalid["data"]["unexpected"] = true;
  try {
    invalid.get<EventCommand>();
    std::cerr << "Event command accepted an unexpected property\n";
    return false;
  } catch (const std::exception&) {
  }
  invalid = named;
  invalid["type"] = "unknown";
  try {
    invalid.get<EventCommand>();
    std::cerr << "Event command accepted an unknown type\n";
    return false;
  } catch (const std::exception&) {
  }
  return true;
}

int main(int argc, char** argv) {
#ifdef _WIN32
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX |
               SEM_NOOPENFILEERRORBOX);
#endif
  if (argc != 2 || !TestEventCommandSerialization()) {
    return EXIT_FAILURE;
  }
  choreo::document::Waypoint waypoint{"550e8400-e29b-41d4-a716-446655440000",
                                      {"Pose2d()", wpi::math::Pose2d{}},
                                      10,
                                      false,
                                      true,
                                      true,
                                      false};
  const auto restored =
      wpi::util::json{waypoint}.get<choreo::document::Waypoint>();
  if (restored.uuid != waypoint.uuid ||
      restored.pose.source != waypoint.pose.source ||
      restored.pose.value != waypoint.pose.value ||
      restored.intervals != waypoint.intervals) {
    return EXIT_FAILURE;
  }
  auto invalidWaypoint = wpi::util::json{waypoint};
  invalidWaypoint["uuid"] = "not-a-uuid";
  try {
    invalidWaypoint.get<choreo::document::Waypoint>();
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }
  auto invalidWaypointModel = waypoint;
  invalidWaypointModel.uuid = "not-a-uuid";
  try {
    invalidWaypointModel.ToJson();
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }

  choreo::document::Project project;
  project.uuid = "00000000-0000-4000-8000-000000000001";
  project.name = "Project";
  project.config.wheels.differential = choreo::document::DifferentialWheels{};
  const std::vector<wpi::math::Translation2d> triangle{
      wpi::math::Translation2d{},
      wpi::math::Translation2d{wpi::units::meter_t{1}, wpi::units::meter_t{0}},
      wpi::math::Translation2d{wpi::units::meter_t{0}, wpi::units::meter_t{1}}};
  project.config.bumpers.value = wpi::math::Polygon2d{triangle};
  if (wpi::util::json{wpi::util::json{project.config}
                          .get<choreo::document::RobotConfig>()} !=
      wpi::util::json{project.config}) {
    return EXIT_FAILURE;
  }
  project.variables.emplace(
      "00000000-0000-4000-8000-000000000002",
      choreo::document::Variable{
          "length", "field", "2 m", choreo::document::VariableType::Quantity,
          std::map<std::string, int>{{"meter", 1}}, 2.0});
  project.variables.emplace(
      "00000000-0000-4000-8000-000000000003",
      choreo::document::Variable{"pose", "", "Pose2d()",
                                 choreo::document::VariableType::Pose2d,
                                 std::nullopt, wpi::math::Pose2d{}});
  project.variables.emplace(
      "00000000-0000-4000-8000-000000000004",
      choreo::document::Variable{"translation", "", "Translation2d()",
                                 choreo::document::VariableType::Translation2d,
                                 std::nullopt, wpi::math::Translation2d{}});
  project.variables.emplace(
      "00000000-0000-4000-8000-000000000005",
      choreo::document::Variable{"polygon", "", "vertices",
                                 choreo::document::VariableType::Polygon2d,
                                 std::nullopt, wpi::math::Polygon2d{triangle}});
  project.variables.emplace(
      "00000000-0000-4000-8000-000000000006",
      choreo::document::Variable{"rotation", "", "Rotation2d()",
                                 choreo::document::VariableType::Rotation2d,
                                 std::nullopt, wpi::math::Rotation2d{}});
  project.variables.emplace(
      "00000000-0000-4000-8000-000000000007",
      choreo::document::Variable{"transform", "", "Transform2d()",
                                 choreo::document::VariableType::Transform2d,
                                 std::nullopt, wpi::math::Transform2d{}});
  project.variables.emplace(
      "00000000-0000-4000-8000-000000000008",
      choreo::document::Variable{"twist", "", "Twist2d()",
                                 choreo::document::VariableType::Twist2d,
                                 std::nullopt, wpi::math::Twist2d{}});
  project.variables.emplace(
      "00000000-0000-4000-8000-000000000009",
      choreo::document::Variable{
          "rectangle", "", "Rectangle2d()",
          choreo::document::VariableType::Rectangle2d, std::nullopt,
          wpi::math::Rectangle2d{wpi::math::Pose2d{}, wpi::units::meter_t{2},
                                 wpi::units::meter_t{1}}});
  project.variables.emplace(
      "00000000-0000-4000-8000-00000000000a",
      choreo::document::Variable{
          "ellipse", "", "Ellipse2d()",
          choreo::document::VariableType::Ellipse2d, std::nullopt,
          wpi::math::Ellipse2d{wpi::math::Pose2d{}, wpi::units::meter_t{2},
                               wpi::units::meter_t{1}}});
  project.variableOrder = {"00000000-0000-4000-8000-00000000000a",
                           "00000000-0000-4000-8000-000000000009",
                           "00000000-0000-4000-8000-000000000008",
                           "00000000-0000-4000-8000-000000000007",
                           "00000000-0000-4000-8000-000000000006",
                           "00000000-0000-4000-8000-000000000005",
                           "00000000-0000-4000-8000-000000000004",
                           "00000000-0000-4000-8000-000000000003",
                           "00000000-0000-4000-8000-000000000002"};
  const wpi::util::json projectJson{project};
  const auto restoredProject = projectJson.get<choreo::document::Project>();
  if (wpi::util::json{restoredProject} != projectJson ||
      restoredProject.variableOrder != project.variableOrder ||
      std::get<double>(
          restoredProject.variables.at("00000000-0000-4000-8000-000000000002")
              .value) != 2.0) {
    return EXIT_FAILURE;
  }
  auto legacyProjectJson = projectJson;
  legacyProjectJson["variables"].erase("order");
  const auto restoredLegacyProject =
      legacyProjectJson.get<choreo::document::Project>();
  if (restoredLegacyProject.variableOrder !=
      std::vector<std::string>{"00000000-0000-4000-8000-000000000002",
                               "00000000-0000-4000-8000-000000000003",
                               "00000000-0000-4000-8000-000000000004",
                               "00000000-0000-4000-8000-000000000005",
                               "00000000-0000-4000-8000-000000000006",
                               "00000000-0000-4000-8000-000000000007",
                               "00000000-0000-4000-8000-000000000008",
                               "00000000-0000-4000-8000-000000000009",
                               "00000000-0000-4000-8000-00000000000a"}) {
    return EXIT_FAILURE;
  }
  auto invalidProjectIdentity = projectJson;
  invalidProjectIdentity["uuid"] = "not-a-uuid";
  try {
    invalidProjectIdentity.get<choreo::document::Project>();
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }
  invalidProjectIdentity = projectJson;
  invalidProjectIdentity["variables"]["variables"]["length"] = nullptr;
  try {
    invalidProjectIdentity.get<choreo::document::Project>();
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }
  auto invalidProject = projectJson;
  invalidProject["config"]["mass"]["unexpected"] = 1;
  try {
    invalidProject.get<choreo::document::Project>();
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }
  invalidProject = projectJson;
  invalidProject["config"]["bumpers"]["val"]["vertices"] =
      std::vector<wpi::math::Translation2d>(2);
  try {
    invalidProject.get<choreo::document::Project>();
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }
  invalidProject = projectJson;
  invalidProject["config"]["bumpers"]["val"]["vertices"] =
      std::vector<wpi::math::Translation2d>{triangle[0], triangle[2],
                                            triangle[1]};
  try {
    invalidProject.get<choreo::document::Project>();
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }
  invalidProject = projectJson;
  invalidProject["variables"]["variables"]["length"]["namespacePath"] =
      "bad..path";
  try {
    invalidProject.get<choreo::document::Project>();
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }

  wpi::math::HolonomicSample first;
  first.time = wpi::units::second_t{7.0};
  wpi::math::HolonomicSample second;
  second.time = wpi::units::second_t{5.0};
  auto output = wpi::util::json::object(
      "sampleType", "Swerve", "waypoints", std::vector<double>{5.0, 7.0},
      "splits", std::vector<int>{0}, "trajectory",
      wpi::util::json::object(
          "samples", std::vector<wpi::math::HolonomicSample>{first, second}));
  auto event = wpi::util::json::object(
      "uuid", "00000000-0000-4000-8000-000000000010", "name", "Marker", "from",
      wpi::util::json::object(
          "target", "first", "targetTime", 6.0, "offset",
          wpi::util::json::object("exp", "0.1 s", "val", 0.1)));
  event["event"] = wpi::util::json::object(
      "type", "sequential", "data",
      wpi::util::json::object(
          "commands",
          std::vector<wpi::util::json>{
              wpi::util::json::object("type", "named", "data",
                                      wpi::util::json::object("name", nullptr)),
              wpi::util::json::object(
                  "type", "wait", "data",
                  wpi::util::json::object(
                      "waitTime",
                      wpi::util::json::object("exp", "1 s", "val", 1.0)))}));
  auto invalidEventIdentity = event;
  invalidEventIdentity["uuid"] = "not-a-uuid";
  try {
    invalidEventIdentity.get<choreo::document::EventMarker>();
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }
  auto unresolved = event;
  unresolved["uuid"] = "00000000-0000-4000-8000-000000000011";
  unresolved["from"]["targetTime"] = nullptr;
  auto root = wpi::util::json::object(
      "uuid", "00000000-0000-4000-8000-000000000012", "version", 4, "name",
      "Path", "config", nullptr, "snapshot", nullptr, "params",
      wpi::util::json::object(
          "waypoints", wpi::util::json::array(), "constraints",
          wpi::util::json::array(), "targetDt",
          wpi::util::json::object("exp", "0.02 s", "val", 0.02)),
      "output", output, "events",
      std::vector<wpi::util::json>{event, unresolved});
  auto linear = wpi::util::json::object(
      "uuid", "00000000-0000-4000-8000-000000000020", "from", "first", "to",
      "last", "enabled", true, "data",
      wpi::util::json::object(
          "type", "MaxLinearVelocity", "max",
          wpi::util::json::object("exp", "3 m/s", "val", 3.0)));
  auto angular = wpi::util::json::object(
      "uuid", "00000000-0000-4000-8000-000000000021", "from", "first",
      "enabled", true, "data",
      wpi::util::json::object(
          "type", "MaxAngularVelocity", "max",
          wpi::util::json::object("exp", "2 rad/s", "val", 2.0)));
  auto acceleration = wpi::util::json::object(
      "uuid", "00000000-0000-4000-8000-000000000024", "from", "first",
      "enabled", true, "data",
      wpi::util::json::object(
          "type", "MaxLinearAcceleration", "max",
          wpi::util::json::object("exp", "2 m/s^2", "val", 2.0)));
  auto stop = wpi::util::json::object(
      "uuid", "00000000-0000-4000-8000-000000000025", "from", "first",
      "enabled", true, "data", wpi::util::json::object("type", "StopPoint"));
  auto pointAt = wpi::util::json::object(
      "uuid", "00000000-0000-4000-8000-000000000026", "from", "first",
      "enabled", true, "data",
      wpi::util::json::object(
          "type", "PointAt", "x",
          wpi::util::json::object("exp", "2 m", "val", 2.0), "y",
          wpi::util::json::object("exp", "3 m", "val", 3.0), "tolerance",
          wpi::util::json::object("exp", "0 rad", "val", 0.0), "flip", true));
  auto rangedStop = stop;
  rangedStop["to"] = "last";
  try {
    rangedStop.get<choreo::document::Constraint>();
    std::cerr << "stop point accepted a waypoint range\n";
    return EXIT_FAILURE;
  } catch (const std::invalid_argument&) {
  }
  auto heading = wpi::util::json::object(
      "uuid", "00000000-0000-4000-8000-000000000022", "from", "first",
      "enabled", true, "data",
      wpi::util::json::object(
          "type", "Heading", "heading",
          wpi::util::json::object("exp", "Rotation2d()", "val",
                                  wpi::math::Rotation2d{}),
          "tolerance", wpi::util::json::object("exp", "0.1 rad", "val", 0.1)));
  auto circle = wpi::util::json::object(
      "uuid", "00000000-0000-4000-8000-000000000023", "from", "first",
      "enabled", true, "data",
      wpi::util::json::object(
          "type", "KeepInCircle", "circle",
          choreo::document::EllipseExpression{
              "Ellipse2d(Translation2d(), 1 m)",
              wpi::math::Ellipse2d{wpi::math::Translation2d{}, 1.0}}));
  const auto circleExpression =
      circle.at("data").at("circle").get<choreo::document::EllipseExpression>();
  if (wpi::util::json{circleExpression} != circle.at("data").at("circle")) {
    return EXIT_FAILURE;
  }
  choreo::document::EllipseExpression ellipseExpression{
      "ellipse",
      wpi::math::Ellipse2d{
          wpi::math::Pose2d{wpi::math::Translation2d{},
                            wpi::math::Rotation2d{wpi::units::radian_t{0.25}}},
          wpi::units::meter_t{2.0}, wpi::units::meter_t{1.0}}};
  const auto ellipseJson = wpi::util::json{ellipseExpression};
  if (wpi::util::json{ellipseJson.get<choreo::document::EllipseExpression>()} !=
      ellipseJson) {
    return EXIT_FAILURE;
  }
  root["params"]["constraints"] = std::vector<wpi::util::json>{
      linear, acceleration, angular, heading, circle, stop, pointAt};
  for (const auto& serializedConstraint :
       root["params"]["constraints"].get_array()) {
    if (wpi::util::json{
            serializedConstraint.get<choreo::document::Constraint>()} !=
        serializedConstraint) {
      return EXIT_FAILURE;
    }
  }
  auto invalidConstraintIdentity = linear;
  invalidConstraintIdentity["uuid"] = "not-a-uuid";
  try {
    invalidConstraintIdentity.get<choreo::document::Constraint>();
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }
  try {
    choreo::document::ReadWaypointId(
        wpi::util::json::object("uuid", "not-a-uuid"));
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }
  root["params"]["waypoints"] = std::vector<wpi::util::json>{waypoint.ToJson()};
  root["snapshot"] = root["params"];
  if (wpi::util::json{root.at("params").get<choreo::document::Parameters>()} !=
          root.at("params") ||
      wpi::util::json{root.at("events")
                          .get_array()[0]
                          .get<choreo::document::EventMarker>()} != event ||
      wpi::util::json{
          event.at("from").get<choreo::document::EventMarkerData>()} !=
          event.at("from")) {
    return EXIT_FAILURE;
  }
  auto invalidTrajectoryIdentity = root;
  invalidTrajectoryIdentity["uuid"] = "not-a-uuid";
  try {
    invalidTrajectoryIdentity.get<choreo::document::Trajectory>();
    return EXIT_FAILURE;
  } catch (const std::exception&) {
  }
  const auto document = root.get<choreo::document::Trajectory>();
  const wpi::util::json normalizedOutput{*document.output};
  if (wpi::util::json{
          normalizedOutput.get<choreo::document::TrajectoryOutput>()} !=
      normalizedOutput) {
    return EXIT_FAILURE;
  }
  const wpi::util::json normalized{document};
  {
    std::ofstream projectFile{std::filesystem::path{argv[1]} /
                              "schema-project.json"};
    std::ofstream trajectoryFile{std::filesystem::path{argv[1]} /
                                 "schema-trajectory.json"};
    projectFile << projectJson.to_string();
    trajectoryFile << normalized.to_string();
    if (!projectFile || !trajectoryFile) {
      return EXIT_FAILURE;
    }
  }
  if (wpi::util::json{normalized.get<choreo::document::Trajectory>()} !=
          normalized ||
      document.params.constraints.size() != 7 || !document.snapshot ||
      document.events.size() != 2 || document.events[1].from.targetTime) {
    return EXIT_FAILURE;
  }
  const auto trajectory =
      choreo::document::LoadRobotTrajectory(root.to_string());
  const auto& samples = std::get<std::optional<wpi::math::HolonomicTrajectory>>(
                            trajectory.output.trajectory)
                            ->Samples();
  if (samples.size() != 2 || samples[0].time.value() != 0.0 ||
      samples[1].time.value() != 2.0 || trajectory.output.waypoints[0] != 0.0 ||
      trajectory.events.size() != 1 ||
      *trajectory.events[0].from.targetTime != 1.0 ||
      std::abs(trajectory.events[0].from.offset.value.value() - 0.1) > 1e-12 ||
      trajectory.warnings.size() != 1) {
    return EXIT_FAILURE;
  }
  auto invalid = root;
  invalid["version"] = 3;
  if (!Rejects(invalid)) {
    return EXIT_FAILURE;
  }
  invalid = root;
  invalid["params"]["constraints"][0]["data"]["unexpected"] = 1;
  if (!Rejects(invalid)) {
    return EXIT_FAILURE;
  }
  invalid = root;
  invalid["events"][0]["from"]["targetExtra"] = 1;
  if (!Rejects(invalid)) {
    return EXIT_FAILURE;
  }
  invalid = root;
  invalid["output"]["trajectory"]["samples"][0]["pose"]["translation"]
         ["extra"] = 1;
  if (!Rejects(invalid)) {
    return EXIT_FAILURE;
  }
  invalid = root;
  invalid["output"] = nullptr;
  if (!Rejects(invalid) || invalid.get<choreo::document::Trajectory>().output) {
    return EXIT_FAILURE;
  }
  invalid = root;
  invalid["params"]["constraints"][3]["data"]["circle"]["val"]["ySemiAxis"] =
      2.0;
  if (!Rejects(invalid)) {
    return EXIT_FAILURE;
  }
  invalid = root;
  invalid["params"]["constraints"][3]["data"]["circle"]["val"]["xSemiAxis"] =
      0.0;
  invalid["params"]["constraints"][3]["data"]["circle"]["val"]["ySemiAxis"] =
      0.0;
  if (!Rejects(invalid)) {
    return EXIT_FAILURE;
  }
  invalid = root;
  invalid["output"]["trajectory"]["samples"] =
      std::vector<wpi::math::HolonomicSample>{};
  invalid["output"]["splits"] = std::vector<int>{0};
  const auto emptyOutput = invalid.get<choreo::document::Trajectory>().output;
  if (!emptyOutput || std::get<std::optional<wpi::math::HolonomicTrajectory>>(
                          emptyOutput->trajectory)) {
    return EXIT_FAILURE;
  }
  if (!Rejects(invalid)) {
    return EXIT_FAILURE;
  }
  invalid = root;
  invalid["output"]["splits"] = std::vector<int>{0, 1};
  if (!Rejects(invalid)) {
    return EXIT_FAILURE;
  }
  wpi::math::HolonomicSample splitStart;
  splitStart.time = wpi::units::second_t{3.0};
  wpi::math::HolonomicSample withinSplit;
  withinSplit.time = wpi::units::second_t{1.0};
  wpi::math::HolonomicSample trajectoryStart;
  invalid = root;
  invalid["output"]["trajectory"]["samples"] =
      std::vector<wpi::math::HolonomicSample>{trajectoryStart, splitStart,
                                              withinSplit};
  invalid["output"]["splits"] = std::vector<int>{0, 1};
  if (!Rejects(invalid)) {
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
