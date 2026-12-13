#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

#include "nlohmann/json.hpp"

namespace yrtr {

// Value snapshots only. No game object can outlive the main-thread read.
struct UnitInfo {
  uint32_t uid = 0;
  std::string id, name, kind, owner;
  int health = 0, max_health = 0, rank = -1, ammo = -1, max_ammo = -1;
  int passengers = 0, capacity = 0, mission = -1, x = -1, y = -1, cost = 0;
  std::string target, destination;
  bool spawned = false;
  int garrison = 0, garrison_capacity = 0;
  NLOHMANN_DEFINE_TYPE_INTRUSIVE_WITH_DEFAULT(UnitInfo, uid, id, name, kind, owner, health,
      max_health, rank, ammo, max_ammo, passengers, capacity, mission, x, y,
      cost, target, destination, spawned, garrison, garrison_capacity);
};

struct SelectionSnapshot {
  int total = 0, damaged = 0, total_cost = 0;
  std::vector<UnitInfo> units;
  NLOHMANN_DEFINE_TYPE_INTRUSIVE(SelectionSnapshot, total, damaged, total_cost,
                                 units);
};

struct QueueItem {
  std::string id, name;
  int count = 0;
  NLOHMANN_DEFINE_TYPE_INTRUSIVE(QueueItem, id, name, count);
};

struct FactoryInfo {
  std::string kind, id, name;
  int progress = 0, remaining_cost = 0;
  bool on_hold = false, suspended = false, manual = false, done = false;
  std::vector<QueueItem> queue;
  NLOHMANN_DEFINE_TYPE_INTRUSIVE(FactoryInfo, kind, id, name, progress,
      remaining_cost, on_hold, suspended, manual, done, queue);
};

struct ProductionSnapshot {
  std::string owner;
  int money = 0, power_output = 0, power_drain = 0;
  std::vector<FactoryInfo> factories;
  NLOHMANN_DEFINE_TYPE_INTRUSIVE(ProductionSnapshot, owner, money, power_output,
                                 power_drain, factories);
};

struct TechEntry {
  std::string id, name, kind;
  int cost = 0, tech_level = -1, strength = 0, build_limit = 0;
  double build_time_multiplier = 0;
  std::string owners, prerequisite, required_houses, forbidden_houses;
  bool map_defined = false, map_owner = false, map_listed = false;
  bool configured = false;
  bool rules_defined = false;
  int rules_cost = -1, rules_strength = -1;
  std::string rules_owners, rules_prerequisite;
  std::string sides;
  NLOHMANN_DEFINE_TYPE_INTRUSIVE_WITH_DEFAULT(TechEntry, id, name, kind, cost, tech_level,
      strength, build_limit, build_time_multiplier, owners, prerequisite,
      required_houses, forbidden_houses, map_defined, map_owner, map_listed,
      configured, rules_defined, rules_cost, rules_strength, rules_owners,
      rules_prerequisite, sides);
};

struct TechCatalog {
  bool map_read = false;
  bool rules_read = false;
  std::vector<TechEntry> entries;
  NLOHMANN_DEFINE_TYPE_INTRUSIVE(TechCatalog, map_read, rules_read, entries);
};

struct TechStatus {
  std::string id;
  bool found = false, sidebar = false;
  bool configured_unlock = false, scenario_unlock = false;
  bool selected_unlock = false, catalog_unlock = false;
  bool locked = false, retiring = false, queued = false;
  int can_build = -2;
  NLOHMANN_DEFINE_TYPE_INTRUSIVE(TechStatus, id, found, sidebar,
      configured_unlock, scenario_unlock, selected_unlock, catalog_unlock,
      locked, retiring, queued, can_build);
};

struct InspectionRequest {
  uint32_t serial = 0;
  std::string view;
  std::string id;
  bool refresh = false;
};

inline std::optional<InspectionRequest> ParseInspectionRequest(
    const nlohmann::json& data) {
  if (!data.is_object() || !data.contains("serial") ||
      !data.at("serial").is_number_unsigned() ||
      data.at("serial").get<uint64_t>() > UINT32_MAX ||
      !data.contains("view") || !data.at("view").is_string() ||
      (data.contains("id") && !data.at("id").is_string()) ||
      (data.contains("refresh") && !data.at("refresh").is_boolean())) {
    return std::nullopt;
  }
  InspectionRequest request{data.at("serial").get<uint32_t>(),
                            data.at("view").get<std::string>(),
                            data.value("id", ""), data.value("refresh", false)};
  if (request.serial == 0 ||
      (request.view != "selection" && request.view != "production" &&
       request.view != "catalog" && request.view != "status") ||
      (request.refresh && request.view != "catalog") ||
      (!request.id.empty() && request.view != "status") ||
      request.id.size() > 96 || request.id.find('\0') != std::string::npos) {
    return std::nullopt;
  }
  return request;
}

using MapCounts = std::map<std::string, int>;

// A catalog may have thousands of rows. Hold an immutable snapshot through
// serialization on the WebSocket thread without copying it on the game loop.
struct InspectionReply {
  uint32_t serial = 0;
  std::string view;
  uint32_t epoch = 0;
  int frame = 0;
  std::string map, owner;
  std::variant<std::monostate, SelectionSnapshot, ProductionSnapshot,
               std::shared_ptr<const TechCatalog>, TechStatus> data;
  // Live counts are independent of the cached catalog. An empty object
  // clears old counts; absence means this reply did not sample the map.
  std::optional<MapCounts> present;
  // Used in process by the game menu. Keep the external v1 JSON unchanged.
  std::set<std::string> grants;
};

inline std::string MakeInspectionReply(const InspectionReply& reply) {
  nlohmann::json message = {{"type", "inspection"}, {"serial", reply.serial},
      {"view", reply.view}, {"epoch", reply.epoch}, {"frame", reply.frame},
      {"map", reply.map}, {"owner", reply.owner}, {"val", nullptr}};
  if (reply.present) message["present"] = *reply.present;
  std::visit([&](const auto& value) {
    using T = std::decay_t<decltype(value)>;
    if constexpr (std::is_same_v<T, std::shared_ptr<const TechCatalog>>) {
      if (value) message["val"] = *value;
    } else if constexpr (!std::is_same_v<T, std::monostate>) {
      message["val"] = value;
    }
  }, reply.data);
  return message.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

}  // namespace yrtr
