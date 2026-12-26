#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "base/logging.h"
#include "nlohmann/json.hpp"
#include "protocol/tech_action.h"
using json = nlohmann::json;

namespace yrtr {

enum class FnLabel : int {
  kInvalid = -1,
  kLocalMapBoundary = 9,
  kBuildEveryWhere = 19,
  kForceEnableInput = 31,
  kLocalClearShroud = 32,
  kUnlockPlayerFactionTech = 34,
  kUnlockSelectedTech = 35,
  kSelectAllUnits = 36,
  kSpecialShroudMovement = 37,
  kHiddenUnitDisplay = 38,
  kShroudForceAttack = 39,
  kRepairGarrisonedBuildings = 41,
  kProxyUnitControl = 42,
  kEnemyIntentLines = 43,
  kAutoRetreat = 44,
  kTankSpin = 45,
  kAutoClear = 46,
  kCrateDisplay = 47,
  kBuildingSweep = 48,
  kBattleWarning = 49,
  kPlayerOverview = 50,
};

constexpr FnLabel CanonicalFeature(FnLabel label) {
  switch (label) {
    case FnLabel::kLocalClearShroud:
    case FnLabel::kSpecialShroudMovement:
    case FnLabel::kShroudForceAttack:
    case FnLabel::kCrateDisplay:
      return FnLabel::kHiddenUnitDisplay;
    default:
      return label;
  }
}

struct FeatureDefinition {
  FnLabel label;
  bool default_active;
};

inline constexpr std::array<FeatureDefinition, 16> kFeatureDefinitions = {{
    {FnLabel::kBuildEveryWhere, true},
    {FnLabel::kForceEnableInput, true},
    {FnLabel::kSelectAllUnits, true},
    {FnLabel::kHiddenUnitDisplay, true},
    {FnLabel::kPlayerOverview, true},
    {FnLabel::kLocalMapBoundary, false},
    {FnLabel::kUnlockPlayerFactionTech, false},
    {FnLabel::kUnlockSelectedTech, false},
    {FnLabel::kRepairGarrisonedBuildings, true},
    {FnLabel::kProxyUnitControl, false},
    {FnLabel::kEnemyIntentLines, true},
    {FnLabel::kAutoRetreat, true},
    {FnLabel::kTankSpin, false},
    {FnLabel::kAutoClear, false},
    {FnLabel::kBuildingSweep, false},
    {FnLabel::kBattleWarning, true},
}};

constexpr std::string_view StrFnLabel(FnLabel label) {
  switch (label) {
    case FnLabel::kLocalMapBoundary: return "LocalMapBoundary";
    case FnLabel::kBuildEveryWhere: return "BuildEveryWhere";
    case FnLabel::kForceEnableInput: return "ForceEnableInput";
    case FnLabel::kLocalClearShroud: return "LocalClearShroud";
    case FnLabel::kHiddenUnitDisplay: return "HiddenUnitDisplay";
    case FnLabel::kPlayerOverview: return "PlayerOverview";
    case FnLabel::kUnlockPlayerFactionTech:
      return "UnlockPlayerFactionTech";
    case FnLabel::kUnlockSelectedTech: return "UnlockSelectedTech";
    case FnLabel::kSelectAllUnits: return "SelectAllUnits";
    case FnLabel::kRepairGarrisonedBuildings:
      return "RepairGarrisonedBuildings";
    case FnLabel::kProxyUnitControl:
      return "ProxyUnitControl";
    case FnLabel::kAutoRetreat: return "AutoRetreat";
    case FnLabel::kAutoClear: return "AutoClear";
    case FnLabel::kCrateDisplay: return "CrateDisplay";
    case FnLabel::kBuildingSweep: return "BuildingSweep";
    case FnLabel::kBattleWarning: return "BattleWarning";
    case FnLabel::kTankSpin: return "TankSpin";
    case FnLabel::kEnemyIntentLines: return "EnemyIntentLines";
    case FnLabel::kSpecialShroudMovement:
      return "SpecialShroudMovement";
    case FnLabel::kShroudForceAttack: return "ShroudForceAttack";
    case FnLabel::kInvalid: return "Invalid";
    default: return "Unknown";
  }
}

inline FnLabel StrToFnLabel(std::string_view str) {
  if (str == "LocalMapBoundary") return FnLabel::kLocalMapBoundary;
  if (str == "BuildEveryWhere") return FnLabel::kBuildEveryWhere;
  if (str == "ForceEnableInput") return FnLabel::kForceEnableInput;
  if (str == "LocalClearShroud") return FnLabel::kLocalClearShroud;
  if (str == "HiddenUnitDisplay") return FnLabel::kHiddenUnitDisplay;
  if (str == "PlayerOverview") return FnLabel::kPlayerOverview;
  if (str == "UnlockPlayerFactionTech")
    return FnLabel::kUnlockPlayerFactionTech;
  if (str == "UnlockSelectedTech") return FnLabel::kUnlockSelectedTech;
  if (str == "SelectAllUnits") return FnLabel::kSelectAllUnits;
  if (str == "RepairGarrisonedBuildings")
    return FnLabel::kRepairGarrisonedBuildings;
  if (str == "ProxyUnitControl")
    return FnLabel::kProxyUnitControl;
  if (str == "AutoRetreat") return FnLabel::kAutoRetreat;
  if (str == "AutoClear") return FnLabel::kAutoClear;
  if (str == "CrateDisplay") return FnLabel::kCrateDisplay;
  if (str == "BuildingSweep") return FnLabel::kBuildingSweep;
  if (str == "BattleWarning") return FnLabel::kBattleWarning;
  if (str == "TankSpin") return FnLabel::kTankSpin;
  if (str == "EnemyIntentLines") return FnLabel::kEnemyIntentLines;
  if (str == "SpecialShroudMovement")
    return FnLabel::kSpecialShroudMovement;
  if (str == "ShroudForceAttack")
    return FnLabel::kShroudForceAttack;
  return FnLabel::kInvalid;
}

struct CheckboxState {
  bool enable = true;
  bool activate = false;
  NLOHMANN_DEFINE_TYPE_INTRUSIVE(CheckboxState, enable, activate);
};

using CheckboxStateMap = std::unordered_map<FnLabel, CheckboxState>;

struct HouseDescription {
  uint32_t unique_id = 0;
  int array_index = -1;
  std::string display_name;
  bool is_human = false;
  bool is_passive = false;
  bool is_defeated = false;
  bool is_observer = false;
  bool operator==(const HouseDescription&) const = default;
  NLOHMANN_DEFINE_TYPE_INTRUSIVE(
      HouseDescription, unique_id, array_index, display_name, is_human,
      is_passive, is_defeated, is_observer);
};

struct HouseControlState {
  bool available = false;
  uint32_t original_house_id = 0;
  uint32_t current_house_id = 0;
  std::vector<HouseDescription> houses;
  bool operator==(const HouseControlState&) const = default;
  NLOHMANN_DEFINE_TYPE_INTRUSIVE(
      HouseControlState, available, original_house_id, current_house_id,
      houses);
};

struct AircraftRecallState {
  bool available = false;
  uint32_t request_serial = 0;
  int matched = 0;
  int queued = 0;
  bool operator==(const AircraftRecallState&) const = default;
  NLOHMANN_DEFINE_TYPE_INTRUSIVE(
      AircraftRecallState, available, request_serial, matched, queued);
};

struct State {
  CheckboxStateMap ckbox_states;
  std::string local_shroud_target;
  HouseControlState house_control;
  AircraftRecallState aircraft_recall;
  int inspection_version = 0;
  uint32_t tech_epoch = 0;
  std::vector<std::string> catalog_unlocks;
  bool game_overlay = false;
  std::string overlay_key;
  bool selection_shortcut = false;
  uint32_t clearing_count = 0;
  uint32_t spinning_count = 0;
  uint32_t sweep_count = 0;
  NLOHMANN_DEFINE_TYPE_INTRUSIVE_WITH_DEFAULT(
      State, ckbox_states, local_shroud_target, house_control,
      aircraft_recall, inspection_version, tech_epoch, catalog_unlocks,
      game_overlay, overlay_key, selection_shortcut, clearing_count, spinning_count, sweep_count);
};

inline State MakeDefaultState() {
  State state;
  state.inspection_version = 1;
  for (const FeatureDefinition& feature : kFeatureDefinitions) {
    state.ckbox_states.emplace(
        feature.label,
        CheckboxState{
            .enable = true,
            .activate = feature.default_active,
        });
  }
  return state;
}

template <class T>
struct Event {
  std::string type;
  FnLabel label;
  T val;
  NLOHMANN_DEFINE_TYPE_INTRUSIVE(Event, type, label, val);
};

inline std::string MakeGetStateEvent() {
  return json(Event<State>{
      .type = "get_state", .label = FnLabel::kInvalid, .val = State{}})
      .dump();
}

inline std::string MakeGetStateEvent(State&& state) {
  return json(Event<State>{
      .type = "get_state",
      .label = FnLabel::kInvalid,
      .val = std::move(state)})
      .dump();
}

inline Event<State> ParseGetStateEvent(const json& data) {
  Event<State> event = data.get<Event<State>>();
  DCHECK_EQ(event.type, "get_state");
  DCHECK_EQ(static_cast<int>(event.label), -1);
  return event;
}

inline std::string MakeCheckboxEvent(FnLabel label, bool activate) {
  return json(Event<bool>{
      .type = "checkbox", .label = label, .val = activate})
      .dump();
}

inline Event<bool> ParseCheckboxEvent(const json& data) {
  Event<bool> event = data.get<Event<bool>>();
  DCHECK_EQ(event.type, "checkbox");
  DCHECK_NE(static_cast<int>(event.label),
            static_cast<int>(FnLabel::kInvalid));
  return event;
}

inline std::string MakeControlHouseEvent(uint32_t unique_id) {
  return json(Event<uint32_t>{
      .type = "control_house",
      .label = FnLabel::kInvalid,
      .val = unique_id})
      .dump();
}

inline Event<uint32_t> ParseControlHouseEvent(const json& data) {
  Event<uint32_t> event = data.get<Event<uint32_t>>();
  DCHECK_EQ(event.type, "control_house");
  DCHECK_EQ(static_cast<int>(event.label), -1);
  return event;
}

inline std::string MakeRecallEnemyAircraftEvent() {
  return json(Event<bool>{
      .type = "recall_enemy_aircraft",
      .label = FnLabel::kInvalid,
      .val = true})
      .dump();
}

inline Event<bool> ParseRecallEnemyAircraftEvent(const json& data) {
  Event<bool> event = data.get<Event<bool>>();
  DCHECK_EQ(event.type, "recall_enemy_aircraft");
  DCHECK_EQ(static_cast<int>(event.label), -1);
  DCHECK(event.val);
  return event;
}

}
