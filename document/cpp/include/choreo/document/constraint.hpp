// Copyright (c) Choreo contributors

#pragma once

#include <optional>
#include <string>
#include <variant>

#include "choreo/document/heading_constraint.hpp"
#include "choreo/document/keep_in_circle.hpp"
#include "choreo/document/max_angular_velocity.hpp"
#include "choreo/document/max_linear_acceleration.hpp"
#include "choreo/document/max_linear_velocity.hpp"
#include "choreo/document/waypoint_id.hpp"

namespace choreo::document {

struct StopPoint {};

void to_json(wpi::util::json& json, const StopPoint& value);
void from_json(const wpi::util::json& json, StopPoint& value);

struct PointAt {
  Expression<dimension::Length> x;
  Expression<dimension::Length> y;
  Expression<dimension::Angle> tolerance;
  bool flip = false;
};

void to_json(wpi::util::json& json, const PointAt& value);
void from_json(const wpi::util::json& json, PointAt& value);

using ConstraintData =
    std::variant<MaxLinearVelocity, MaxAngularVelocity, KeepInCircle,
                 HeadingConstraint, MaxLinearAcceleration, StopPoint, PointAt>;

class Constraint {
 public:
  std::string uuid;
  WaypointId from;
  std::optional<WaypointId> to;
  ConstraintData data;
  bool enabled = true;
};

void to_json(wpi::util::json& json, const Constraint& value);
void from_json(const wpi::util::json& json, Constraint& value);

}  // namespace choreo::document
