#include "choreo/document/event_marker.hpp"

#include <stdexcept>
#include <type_traits>
#include <utility>

#include "choreo/document/json_validation.hpp"

namespace choreo::document {

namespace {

bool IsGroupType(const std::string& type) {
  return type == "sequential" || type == "parallel" || type == "deadline" ||
         type == "race";
}

}  // namespace

void to_json(wpi::util::json& json, const EventCommand& value) {
  std::visit(
      [&](const auto& data) {
        using Data = std::remove_cvref_t<decltype(data)>;
        if constexpr (std::is_same_v<Data, NamedEventCommand>) {
          json = wpi::util::json::object(
              "type", "named", "data",
              wpi::util::json::object("name", data.name
                                                  ? wpi::util::json{*data.name}
                                                  : wpi::util::json{}));
        } else if constexpr (std::is_same_v<Data, WaitEventCommand>) {
          json = wpi::util::json::object(
              "type", "wait", "data",
              wpi::util::json::object("waitTime", data.waitTime));
        } else {
          if (!IsGroupType(data.type)) {
            throw std::invalid_argument("invalid event command group type");
          }
          json = wpi::util::json::object(
              "type", data.type, "data",
              wpi::util::json::object("commands", data.commands));
        }
      },
      value.data);
}

void from_json(const wpi::util::json& json, EventCommand& value) {
  detail::CheckProperties(json, {"type", "data"});
  const auto type = json.at("type").get_string();
  const auto& data = json.at("data");
  if (type == "named") {
    detail::CheckProperties(data, {"name"});
    NamedEventCommand named;
    if (!data.at("name").is_null()) {
      named.name = data.at("name").get_string();
    }
    value.data = std::move(named);
  } else if (type == "wait") {
    detail::CheckProperties(data, {"waitTime"});
    value.data = WaitEventCommand{
        data.at("waitTime").get<Expression<dimension::Time>>()};
  } else if (IsGroupType(type)) {
    detail::CheckProperties(data, {"commands"});
    GroupEventCommand group{type, {}};
    for (const auto& command : data.at("commands").get_array()) {
      group.commands.push_back(command.get<EventCommand>());
    }
    value.data = std::move(group);
  } else {
    throw std::invalid_argument("invalid event command type: " + type);
  }
}

void to_json(wpi::util::json& json, const EventMarker& value) {
  detail::CheckUuid(value.uuid);
  json = wpi::util::json::object("uuid", value.uuid, "name", value.name, "from",
                                 value.from);
  if (value.event) {
    json["event"] = *value.event;
  }
}

void from_json(const wpi::util::json& json, EventMarker& value) {
  detail::CheckProperties(json, {"uuid", "name", "from", "event"});
  EventMarker result{json.at("uuid").get_string(), json.at("name").get_string(),
                     json.at("from").get<EventMarkerData>()};
  if (json.contains("event") && !json.at("event").is_null()) {
    result.event = json.at("event").get<EventCommand>();
  }
  detail::CheckUuid(result.uuid);
  value = std::move(result);
}

}  // namespace choreo::document