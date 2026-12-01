// Copyright (c) Choreo contributors

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <wpilib-expression/expression.hpp>

#include "choreo/document/evaluation.hpp"
#include "choreo/document/json_validation.hpp"

namespace choreo::document::evaluation {
namespace {

units::precise_unit RuntimeUnit(const std::map<std::string, int>& dimensions) {
  auto exponent = [&](const char* name) {
    auto found = dimensions.find(name);
    return found == dimensions.end() ? 0 : found->second;
  };
  const int meter = exponent("meter");
  const int kilogram = exponent("kilogram");
  const int second = exponent("second");
  const int ampere = exponent("ampere");
  const int kelvin = exponent("kelvin");
  const int mole = exponent("mole");
  const int candela = exponent("candela");
  const int currency = exponent("currency");
  const int count = exponent("count");
  const int radian = exponent("radian");
  units::precise_unit unit{
      units::detail::unit_data{meter, kilogram, second, ampere, kelvin, mole,
                               candela, currency, count, radian, 0, 0, 0, 0}};
  const auto base = unit.base_units();
  if (base.meter() != meter || base.kg() != kilogram ||
      base.second() != second || base.ampere() != ampere ||
      base.kelvin() != kelvin || base.mole() != mole ||
      base.candela() != candela || base.currency() != currency ||
      base.count() != count || base.radian() != radian) {
    throw std::invalid_argument(
        "variable dimension exponent is not representable");
  }
  for (const auto& [name, unused] : dimensions) {
    if (name != "meter" && name != "kilogram" && name != "second" &&
        name != "ampere" && name != "kelvin" && name != "mole" &&
        name != "candela" && name != "currency" && name != "count" &&
        name != "radian") {
      throw std::invalid_argument("unknown variable dimension: " + name);
    }
  }
  return unit;
}

wpilib::expression::VariableType RuntimeType(VariableType type) {
  switch (type) {
    case VariableType::Quantity:
      return wpilib::expression::VariableType::Quantity;
    case VariableType::Pose2d:
      return wpilib::expression::VariableType::Pose2d;
    case VariableType::Translation2d:
      return wpilib::expression::VariableType::Translation2d;
    case VariableType::Polygon2d:
      return wpilib::expression::VariableType::Polygon2d;
    case VariableType::Rotation2d:
      return wpilib::expression::VariableType::Rotation2d;
    case VariableType::Transform2d:
      return wpilib::expression::VariableType::Transform2d;
    case VariableType::Twist2d:
      return wpilib::expression::VariableType::Twist2d;
    case VariableType::Rectangle2d:
      return wpilib::expression::VariableType::Rectangle2d;
    case VariableType::Ellipse2d:
      return wpilib::expression::VariableType::Ellipse2d;
  }
  throw std::invalid_argument("unsupported variable type");
}

}  // namespace

struct EvaluatedVariables {
  Project project;
  wpilib::expression::EvaluationContext context;
};

EvaluatedVariables BuildVariables(const Project& project) {
  std::vector<wpilib::expression::VariableDefinition> definitions;
  definitions.reserve(project.variables.size());
  for (const auto& [id, variable] : project.variables) {
    if ((variable.type == VariableType::Quantity) !=
        variable.dimension.has_value()) {
      throw std::invalid_argument("variable dimension does not match type: " +
                                  id);
    }
    definitions.push_back({id, variable.namespacePath, variable.name,
                           variable.expression, RuntimeType(variable.type),
                           variable.dimension
                               ? std::optional{RuntimeUnit(*variable.dimension)}
                               : std::nullopt});
  }
  wpilib::expression::EvaluationContext context;
  try {
    context.SetVariables(std::move(definitions));
  } catch (const wpilib::expression::VariableEvaluationError& error) {
    throw EvaluationError{error.Id(), "expression", error.what()};
  }
  Project result = project;
  for (const auto& variable : context.GetVariables()) {
    result.variables.at(variable.definition.id).value = std::visit(
        [](const auto& value) -> VariableValue {
          using Value = std::remove_cvref_t<decltype(value)>;
          if constexpr (std::is_same_v<Value, units::precise_measurement>) {
            const double siValue = value.value() * value.units().multiplier();
            if (!std::isfinite(siValue)) {
              throw std::invalid_argument("variable value must be finite");
            }
            return siValue;
          } else {
            return value;
          }
        },
        variable.value);
  }
  return {std::move(result), std::move(context)};
}

template <typename Function>
auto EvaluateAt(const std::string& id, const std::string& field,
                Function&& function) {
  try {
    return function();
  } catch (const EvaluationError&) {
    throw;
  } catch (const std::exception& error) {
    throw EvaluationError{id, field, error.what()};
  }
}

template <typename Dimension>
void EvaluateScalar(Expression<Dimension>& expression,
                    const wpilib::expression::EvaluationContext& context,
                    const std::string& id, const std::string& field) {
  EvaluateAt(id, field, [&] {
    auto measurement =
        context.Evaluate(expression.source, RuntimeDimension<Dimension>::unit);
    auto value = FromMeasurement<Dimension>(measurement);
    if (!value) {
      throw std::invalid_argument("invalid scalar expression: " +
                                  expression.source);
    }
    expression.value = *value;
  });
}

void EvaluateConfig(RobotConfig& config,
                    const wpilib::expression::EvaluationContext& context,
                    const std::string& projectId) {
  EvaluateScalar(config.mass, context, projectId, "config.mass");
  EvaluateScalar(config.inertia, context, projectId, "config.inertia");
  EvaluateScalar(config.gearing, context, projectId, "config.gearing");
  EvaluateScalar(config.radius, context, projectId, "config.radius");
  EvaluateScalar(config.cof, context, projectId, "config.cof");
  if (config.wheels.differential) {
    EvaluateScalar(config.wheels.differential->trackwidth, context, projectId,
                   "config.wheels.differential.trackwidth");
  }
  if (config.wheels.swerve) {
    for (std::size_t index = 0; index < config.wheels.swerve->modules.size();
         ++index) {
      auto& module = config.wheels.swerve->modules[index];
      module.value = EvaluateAt(
          projectId,
          "config.wheels.swerve.modules[" + std::to_string(index) + "]",
          [&] { return context.EvaluateTranslation2d(module.source); });
    }
  }
  if (config.wheels.mecanum) {
    auto& wheels = *config.wheels.mecanum;
    wheels.frontLeft.value = EvaluateAt(
        projectId, "config.wheels.mecanum.frontLeft",
        [&] { return context.EvaluateTranslation2d(wheels.frontLeft.source); });
    wheels.frontRight.value =
        EvaluateAt(projectId, "config.wheels.mecanum.frontRight", [&] {
          return context.EvaluateTranslation2d(wheels.frontRight.source);
        });
    wheels.backLeft.value = EvaluateAt(
        projectId, "config.wheels.mecanum.backLeft",
        [&] { return context.EvaluateTranslation2d(wheels.backLeft.source); });
    wheels.backRight.value = EvaluateAt(
        projectId, "config.wheels.mecanum.backRight",
        [&] { return context.EvaluateTranslation2d(wheels.backRight.source); });
  }
  if (!config.wheels.differential && !config.wheels.swerve &&
      !config.wheels.mecanum) {
    throw EvaluationError{projectId, "config.wheels",
                          "robot requires at least one wheel configuration"};
  }
  EvaluateAt(projectId, "config.bumpers", [&] {
    config.bumpers.value = context.EvaluatePolygon2d(config.bumpers.source);
    detail::CheckPolygon(wpi::util::json{config.bumpers.value});
  });
  EvaluateScalar(config.motor.freeSpeed, context, projectId,
                 "config.motor.freeSpeed");
  EvaluateScalar(config.motor.stallTorque, context, projectId,
                 "config.motor.stallTorque");
  EvaluateScalar(config.motor.kT, context, projectId, "config.motor.kT");
  EvaluateScalar(config.motor.kV, context, projectId, "config.motor.kV");
  EvaluateScalar(config.motor.supplyLimit, context, projectId,
                 "config.motor.supplyLimit");
  EvaluateScalar(config.motor.statorLimit, context, projectId,
                 "config.motor.statorLimit");
}

RobotMetrics EvaluateRobotMetrics(const Project& project) {
  auto evaluated = BuildVariables(project);
  auto& config = evaluated.project.config;
  EvaluateConfig(config, evaluated.context, project.uuid);

  wpilib::expression::EvaluationContext metrics;
  auto set = [&](std::string name, double value) {
    if (!std::isfinite(value)) {
      throw std::invalid_argument("robot metric inputs must be finite");
    }
    metrics.SetVariable(std::move(name),
                        units::precise_measurement{value, units::precise::one});
  };
  const double mass = config.mass.value.value();
  const double inertia = config.inertia.value.value();
  const double radius = config.radius.value.value();
  const double gearing = config.gearing.value.value();
  const double friction = config.cof.value.value();
  const double speed = config.motor.freeSpeed.value.value();
  const double torque = config.motor.stallTorque.value.value();
  if (mass <= 0 || inertia <= 0 || radius <= 0 || gearing <= 0 ||
      friction < 0 || speed < 0 || torque < 0) {
    throw std::invalid_argument(
        "robot metrics require positive mass, inertia, wheel radius and "
        "gearing, and nonnegative motor and friction values");
  }
  set("mass", mass);
  set("inertia", inertia);
  set("radius", radius);
  set("gearing", gearing);
  set("friction", friction);
  set("speed", speed);
  set("torque", torque);
  if (project.type == DriveType::Swerve && config.wheels.swerve) {
    const auto& position = config.wheels.swerve->modules.front().value;
    set("moduleX", position.X().value());
    set("moduleY", position.Y().value());
  } else if (project.type == DriveType::Differential &&
             config.wheels.differential) {
    set("trackwidth", config.wheels.differential->trackwidth.value.value());
  } else {
    throw std::invalid_argument(
        "robot metrics require wheels for the selected drive type");
  }
  auto get = [&](std::string_view expression) {
    const auto value = metrics.Evaluate(expression);
    if (!std::isfinite(value.value())) {
      throw std::invalid_argument("robot metrics are not finite");
    }
    return value.value();
  };
  const auto driveRadius =
      get(project.type == DriveType::Swerve ? "hypot(moduleX, moduleY)"
                                            : "trackwidth / 2");
  if (driveRadius <= 0) {
    throw std::invalid_argument("robot drive radius must be positive");
  }
  set("driveRadius", driveRadius);
  return {get("9.81 * friction"),
          get("4 * torque * gearing / radius / mass"),
          get("speed / gearing * radius"),
          get("min(4 * torque * gearing / radius / mass, 9.81 * friction)"),
          get("speed / gearing * radius / driveRadius"),
          get("min(4 * torque * gearing / radius, mass * 9.81 * friction) * "
              "driveRadius / inertia")};
}

void EvaluateParameters(Parameters& parameters,
                        const wpilib::expression::EvaluationContext& context,
                        const std::string& trajectoryId) {
  std::set<std::string> waypointIds;
  for (const auto& waypoint : parameters.waypoints) {
    detail::CheckUuid(waypoint.uuid);
    if (waypoint.uuid.empty() || !waypointIds.insert(waypoint.uuid).second) {
      throw EvaluationError{
          trajectoryId, "params.waypoints",
          "waypoint UUID is empty or duplicated: " + waypoint.uuid};
    }
  }
  auto validateReference = [&](const WaypointId& reference) {
    if (const auto* uuid = std::get_if<std::string>(&reference)) {
      detail::CheckUuid(*uuid);
      if (!waypointIds.contains(*uuid)) {
        throw std::invalid_argument("unknown waypoint UUID: " + *uuid);
      }
    } else if (waypointIds.empty()) {
      throw std::invalid_argument(
          "waypoint boundary requires at least one waypoint");
    } else if (std::get<WaypointBoundary>(reference) !=
                   WaypointBoundary::First &&
               std::get<WaypointBoundary>(reference) !=
                   WaypointBoundary::Last) {
      throw std::invalid_argument("invalid waypoint boundary");
    }
  };
  EvaluateScalar(parameters.targetDt, context, trajectoryId, "params.targetDt");
  if (!std::isfinite(parameters.targetDt.value.value()) ||
      parameters.targetDt.value.value() <= 0) {
    throw EvaluationError{trajectoryId, "params.targetDt",
                          "target interval must be finite and positive"};
  }
  for (auto& waypoint : parameters.waypoints) {
    waypoint.pose.value = EvaluateAt(waypoint.uuid, "pose", [&] {
      return context.EvaluatePose2d(waypoint.pose.source);
    });
  }
  std::set<std::string> constraintIds;
  for (auto& constraint : parameters.constraints) {
    detail::CheckUuid(constraint.uuid);
    if (constraint.uuid.empty() ||
        !constraintIds.insert(constraint.uuid).second) {
      throw EvaluationError{
          trajectoryId, "params.constraints",
          "constraint UUID is empty or duplicated: " + constraint.uuid};
    }
    EvaluateAt(constraint.uuid, "from",
               [&] { validateReference(constraint.from); });
    if (constraint.to) {
      EvaluateAt(constraint.uuid, "to",
                 [&] { validateReference(*constraint.to); });
      if (std::holds_alternative<StopPoint>(constraint.data)) {
        throw EvaluationError{constraint.uuid, "to",
                              "stop point must apply to a single waypoint"};
      }
    }
    std::visit(
        [&](auto& data) {
          using Data = std::remove_cvref_t<decltype(data)>;
          if constexpr (std::is_same_v<Data, MaxLinearVelocity> ||
                        std::is_same_v<Data, MaxLinearAcceleration> ||
                        std::is_same_v<Data, MaxAngularVelocity>) {
            EvaluateScalar(data.max, context, constraint.uuid, "data.max");
            if (data.max.value.value() < 0) {
              throw EvaluationError{constraint.uuid, "data.max",
                                    "maximum magnitude must be nonnegative"};
            }
          } else if constexpr (std::is_same_v<Data, HeadingConstraint>) {
            data.heading.value =
                EvaluateAt(constraint.uuid, "data.heading", [&] {
                  return context.EvaluateRotation2d(data.heading.source);
                });
            EvaluateScalar(data.tolerance, context, constraint.uuid,
                           "data.tolerance");
          } else if constexpr (std::is_same_v<Data, PointAt>) {
            EvaluateScalar(data.x, context, constraint.uuid, "data.x");
            EvaluateScalar(data.y, context, constraint.uuid, "data.y");
            EvaluateScalar(data.tolerance, context, constraint.uuid,
                           "data.tolerance");
            if (data.tolerance.value.value() < 0 ||
                data.tolerance.value.value() > std::numbers::pi) {
              throw EvaluationError{
                  constraint.uuid, "data.tolerance",
                  "point-at tolerance must be between 0 and pi"};
            }
          } else if constexpr (std::is_same_v<Data, KeepInCircle>) {
            data.circle.value = EvaluateAt(constraint.uuid, "data.circle", [&] {
              auto ellipse = context.EvaluateEllipse2d(data.circle.source);
              const auto radius = ellipse.XSemiAxis().value();
              if (!std::isfinite(radius) || radius <= 0 ||
                  radius != ellipse.YSemiAxis().value() ||
                  !std::isfinite(ellipse.Center().X().value()) ||
                  !std::isfinite(ellipse.Center().Y().value()) ||
                  !std::isfinite(ellipse.Rotation().Radians().value())) {
                throw std::invalid_argument(
                    "circle expression must have equal finite positive radii");
              }
              return ellipse;
            });
          }
        },
        constraint.data);
  }
}

Project EvaluateVariables(const Project& project) {
  detail::CheckUuid(project.uuid);
  for (const auto& [id, unused] : project.variables) {
    detail::CheckUuid(id);
  }
  return EvaluateAt(project.uuid, "variables",
                    [&] { return BuildVariables(project).project; });
}

void EvaluateEventCommand(EventCommand& command,
                          const wpilib::expression::EvaluationContext& context,
                          const std::string& eventId,
                          const std::string& field) {
  std::visit(
      [&](auto& data) {
        using Data = std::remove_cvref_t<decltype(data)>;
        if constexpr (std::is_same_v<Data, WaitEventCommand>) {
          EvaluateScalar(data.waitTime, context, eventId, field + ".waitTime");
        } else if constexpr (std::is_same_v<Data, GroupEventCommand>) {
          for (std::size_t index = 0; index < data.commands.size(); ++index) {
            EvaluateEventCommand(
                data.commands[index], context, eventId,
                field + ".commands[" + std::to_string(index) + "]");
          }
        }
      },
      command.data);
}

Document EvaluateDocument(const Document& document) {
  detail::CheckUuid(document.project.uuid);
  for (const auto& [id, unused] : document.project.variables) {
    detail::CheckUuid(id);
  }
  if (document.project.uuid.empty() ||
      document.project.version != kProjectSchemaVersion) {
    throw EvaluationError{document.project.uuid, "project",
                          "project UUID or schema version is invalid"};
  }
  auto evaluated = EvaluateAt(document.project.uuid, "variables",
                              [&] { return BuildVariables(document.project); });
  Document result = document;
  result.project = std::move(evaluated.project);
  EvaluateConfig(result.project.config, evaluated.context, result.project.uuid);
  for (const auto& [id, original] : document.trajectories) {
    detail::CheckUuid(id);
    detail::CheckUuid(original.uuid);
    auto trajectory = original;
    if (id.empty() || id != trajectory.uuid ||
        trajectory.version != kTrajectorySchemaVersion) {
      throw EvaluationError{id, "trajectory",
                            "trajectory UUID or schema version is invalid"};
    }
    EvaluateParameters(trajectory.params, evaluated.context, trajectory.uuid);
    std::set<std::string> waypointIds;
    for (const auto& waypoint : trajectory.params.waypoints) {
      waypointIds.insert(waypoint.uuid);
    }
    std::set<std::string> eventIds;
    for (auto& event : trajectory.events) {
      detail::CheckUuid(event.uuid);
      if (event.uuid.empty() || !eventIds.insert(event.uuid).second) {
        throw EvaluationError{
            trajectory.uuid, "events",
            "event UUID is empty or duplicated: " + event.uuid};
      }
      EvaluateAt(event.uuid, "from.target", [&] {
        if (const auto* uuid = std::get_if<std::string>(&event.from.target)) {
          detail::CheckUuid(*uuid);
          if (!waypointIds.contains(*uuid)) {
            throw std::invalid_argument("unknown event waypoint UUID: " +
                                        *uuid);
          }
        } else if (waypointIds.empty() ||
                   (std::get<WaypointBoundary>(event.from.target) !=
                        WaypointBoundary::First &&
                    std::get<WaypointBoundary>(event.from.target) !=
                        WaypointBoundary::Last)) {
          throw std::invalid_argument("invalid event waypoint boundary");
        }
      });
      EvaluateScalar(event.from.offset, evaluated.context, event.uuid,
                     "from.offset");
      if (event.event) {
        EvaluateEventCommand(*event.event, evaluated.context, event.uuid,
                             "event");
      }
    }
    result.trajectories = result.trajectories.set(id, std::move(trajectory));
  }
  return result;
}

}  // namespace choreo::document::evaluation
