#pragma once

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "choreo/document/event_marker_data.hpp"

namespace choreo::document {

struct EventCommand;

struct NamedEventCommand {
  std::optional<std::string> name;
};

struct WaitEventCommand {
  Expression<dimension::Time> waitTime;
};

struct GroupEventCommand {
  std::string type;
  std::vector<EventCommand> commands;
};

struct EventCommand {
  std::variant<NamedEventCommand, WaitEventCommand, GroupEventCommand> data;
};

void to_json(wpi::util::json& json, const EventCommand& value);
void from_json(const wpi::util::json& json, EventCommand& value);

class EventMarker {
 public:
  std::string uuid;
  std::string name;
  EventMarkerData from;
  std::optional<EventCommand> event;
};

void to_json(wpi::util::json& json, const EventMarker& value);
void from_json(const wpi::util::json& json, EventMarker& value);

}  // namespace choreo::document