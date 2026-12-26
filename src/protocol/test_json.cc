#include "backend/hook/hook_point.h"
#include "backend/hook/trainer.h"
#include "base/logging.h"
#include "nlohmann/json.hpp"
#include "protocol/inspection.h"
#include "protocol/model.h"
#include "protocol/weapon_action.h"

using json = nlohmann::json;

namespace {
void CheckWeaponProtocol() {
  using namespace yrtr;
  const json valid = {{"type", "weapon_mode"}, {"serial", 42}, {"epoch", 21},
                      {"uid", 1000145}, {"mode", 3}};
  const auto request = ParseWeaponAction(valid);
  CHECK(request && request->serial == 42 && request->epoch == 21 &&
        request->uid == 1000145 && request->mode == 3);
  for (const char* key : {"type", "serial", "epoch", "uid", "mode"}) {
    auto invalid = valid;
    invalid.erase(key);
    CHECK(!ParseWeaponAction(invalid));
    for (const auto& bad : json::array({-1, 4294967296ULL, UINT64_MAX, 1.0, true, "2", nullptr})) {
      invalid[key] = bad;
      CHECK(!ParseWeaponAction(invalid));
    }
    invalid[key] = 0;
    CHECK_EQ(ParseWeaponAction(invalid).has_value(), std::string(key) == "mode");
    invalid[key] = UINT32_MAX;
    CHECK_EQ(ParseWeaponAction(invalid).has_value(),
             std::string(key) != "mode" && std::string(key) != "type");
  }
  for (const std::string reason : {"", "stale", "expired", "unavailable"}) {
    const auto result = json::parse(MakeWeaponActionResult(*request, reason));
    CHECK(result.at("type") == "weapon_mode_result");
    CHECK(result.at("ok") == reason.empty());
    CHECK(result.at("reason") == reason);
    for (const char* key : {"serial", "epoch", "uid", "mode"})
      CHECK(result.at(key) == valid.at(key));
  }
}

void CheckTechProtocol() {
  using namespace yrtr;
  const auto defaults = MakeDefaultState();
  CHECK_EQ(defaults.tech_epoch, 0u);
  CHECK(defaults.catalog_unlocks.empty());
  CHECK(!defaults.game_overlay && defaults.overlay_key.empty() &&
        !defaults.selection_shortcut);
  State state = defaults;
  state.game_overlay = true;
  state.overlay_key = "Insert";
  state.selection_shortcut = true;
  state.tech_epoch = 21;
  state.catalog_unlocks = {"ABRM", "测试单位"};
  auto message = json::parse(MakeGetStateEvent(std::move(state)));
  const auto roundtrip = ParseGetStateEvent(message).val;
  CHECK_EQ(roundtrip.tech_epoch, 21u);
  CHECK(roundtrip.game_overlay && roundtrip.selection_shortcut);
  CHECK_EQ(roundtrip.overlay_key, "Insert");
  CHECK_EQ(roundtrip.catalog_unlocks.at(1), "测试单位");
  message["val"].erase("game_overlay");
  message["val"].erase("overlay_key");
  message["val"].erase("selection_shortcut");
  message["val"].erase("tech_epoch");
  message["val"].erase("catalog_unlocks");
  const auto legacy = ParseGetStateEvent(message).val;
  CHECK_EQ(legacy.inspection_version, 1);
  CHECK_EQ(legacy.tech_epoch, 0u);
  CHECK(!legacy.game_overlay && legacy.overlay_key.empty() &&
        !legacy.selection_shortcut);
  CHECK(legacy.catalog_unlocks.empty());

  const auto add = json::parse(
      R"({"type":"unlock_tech","serial":42,"epoch":21,"source":"catalog","id":"ABRM","enabled":true})");
  const auto request = ParseTechAction(add);
  CHECK(request.has_value());
  CHECK_EQ(request->serial, 42u);
  CHECK_EQ(request->epoch, 21u);
  CHECK_EQ(request->source, "catalog");
  CHECK_EQ(request->id, "ABRM");
  CHECK(request->enabled);
  auto remove = add;
  remove["enabled"] = false;
  CHECK(ParseTechAction(remove).has_value());
  CHECK(!ParseTechAction(remove)->enabled);
  for (const char* key : {"type", "serial", "epoch", "source", "id", "enabled"}) {
    auto missing = add;
    missing.erase(key);
    CHECK(!ParseTechAction(missing));
  }
  for (const char* key : {"serial", "epoch"}) {
    auto values = add;
    values[key] = UINT32_MAX;
    CHECK(ParseTechAction(values).has_value());
    for (const auto& bad : json::array({0, -1, 4294967296ULL, 1.0, true, "2", nullptr})) {
      values[key] = bad;
      CHECK(!ParseTechAction(values));
    }
  }
  auto malformed = add;
  malformed["id"] = std::string(96, 'A');
  CHECK(ParseTechAction(malformed).has_value());
  for (const auto& bad : json::array({"", std::string(97, 'A'),
                                     std::string("A\0B", 3), 10, nullptr})) {
    malformed["id"] = bad;
    CHECK(!ParseTechAction(malformed));
  }
  auto selection = add;
  selection["source"] = "selection";
  CHECK(!ParseTechAction(selection));
  selection["id"] = "";
  CHECK(ParseTechAction(selection).has_value());
  selection["enabled"] = false;
  CHECK(!ParseTechAction(selection));
  for (const char* key : {"type", "source", "enabled"}) {
    auto invalid = add;
    invalid[key] = "unknown";
    CHECK(!ParseTechAction(invalid));
    invalid[key] = 1;
    CHECK(!ParseTechAction(invalid));
  }

  CHECK(!TechActionExpired(std::chrono::seconds(4)));
  CHECK(TechActionExpired(std::chrono::milliseconds(4001)));
  auto result = TechActionResult::For(*request);
  result.reason = "expired";
  const auto expired = json::parse(MakeTechActionResult(result));
  CHECK_EQ(expired.at("type").get<std::string>(), "unlock_tech_result");
  for (const char* key : {"serial", "epoch", "source", "id", "enabled"}) {
    CHECK(expired.at(key) == add.at(key));
  }
  CHECK(!expired.contains("val"));
  CHECK(!expired.at("ok").get<bool>());
  CHECK_EQ(expired.at("reason").get<std::string>(), "expired");
  result.ok = result.sidebar = result.retained = true;
  result.reason.clear();
  const auto success = json::parse(MakeTechActionResult(result));
  CHECK(success.at("ok").get<bool>());
  CHECK(success.at("sidebar").get<bool>());
  CHECK(success.at("retained").get<bool>());
}
}

int main() {
  using namespace yrtr;
  using namespace yrtr::backend::hook;

  CheckTechProtocol();
  CheckWeaponProtocol();
  CHECK_EQ(static_cast<int>(FnLabel::kLocalMapBoundary), 9);
  CHECK_EQ(static_cast<int>(FnLabel::kBuildEveryWhere), 19);
  CHECK_EQ(static_cast<int>(FnLabel::kForceEnableInput), 31);
  CHECK_EQ(static_cast<int>(FnLabel::kLocalClearShroud), 32);
  CHECK_EQ(static_cast<int>(FnLabel::kUnlockPlayerFactionTech), 34);
  CHECK_EQ(static_cast<int>(FnLabel::kUnlockSelectedTech), 35);
  CHECK_EQ(static_cast<int>(FnLabel::kSelectAllUnits), 36);
  CHECK_EQ(static_cast<int>(FnLabel::kSpecialShroudMovement), 37);
  CHECK_EQ(static_cast<int>(FnLabel::kHiddenUnitDisplay), 38);
  CHECK_EQ(static_cast<int>(FnLabel::kShroudForceAttack), 39);
  CHECK(StrToFnLabel("LockBuildTechnology") == FnLabel::kInvalid);
  CHECK_EQ(static_cast<int>(FnLabel::kRepairGarrisonedBuildings), 41);
  CHECK_EQ(static_cast<int>(FnLabel::kProxyUnitControl), 42);
  CHECK_EQ(static_cast<int>(FnLabel::kEnemyIntentLines), 43);
  CHECK(StrToFnLabel(StrFnLabel(FnLabel::kEnemyIntentLines)) ==
        FnLabel::kEnemyIntentLines);
  CHECK_EQ(static_cast<int>(StrToFnLabel("ForceEnableInput")),
           static_cast<int>(FnLabel::kForceEnableInput));
  CHECK_EQ(static_cast<int>(StrToFnLabel("LocalShroudInteraction")),
           static_cast<int>(FnLabel::kInvalid));
  CHECK_EQ(static_cast<int>(StrToFnLabel("ShroudForceAttack")),
           static_cast<int>(FnLabel::kShroudForceAttack));
  CHECK_EQ(static_cast<int>(StrToFnLabel("God")),
           static_cast<int>(FnLabel::kInvalid));

  State original = MakeDefaultState();
  CHECK_EQ(original.ckbox_states.size(), 16);
  CHECK_EQ(static_cast<int>(FnLabel::kPlayerOverview), 50);
  CHECK(StrFnLabel(FnLabel::kPlayerOverview) == "PlayerOverview");
  CHECK(StrToFnLabel("PlayerOverview") == FnLabel::kPlayerOverview);
  CHECK(original.ckbox_states.at(FnLabel::kPlayerOverview).activate);
  constexpr std::array switches{FnLabel::kHiddenUnitDisplay, FnLabel::kPlayerOverview,
                                FnLabel::kProxyUnitControl};
  for (int mask = 0; mask < 8; ++mask) {
    State state = original;
    for (int i = 0; i < 3; ++i) {
      const bool enabled = mask & (1 << i);
      const auto event = ParseCheckboxEvent(json::parse(MakeCheckboxEvent(switches[i], enabled)));
      CHECK(CanonicalFeature(event.label) == switches[i]);
      state.ckbox_states.at(event.label).activate = event.val;
    }
    const auto snapshot = ParseGetStateEvent(json::parse(MakeGetStateEvent(std::move(state)))).val;
    for (int i = 0; i < 3; ++i)
      CHECK_EQ(snapshot.ckbox_states.at(switches[i]).activate, bool(mask & (1 << i)));
  }
  CHECK_EQ(static_cast<int>(FnLabel::kBuildingSweep), 48);
  CHECK_EQ(static_cast<int>(FnLabel::kBattleWarning), 49);
  for (auto label : {FnLabel::kBuildingSweep, FnLabel::kBattleWarning}) {
    CHECK(StrToFnLabel(StrFnLabel(label)) == label);
    CHECK_EQ(original.ckbox_states.at(label).activate, label == FnLabel::kBattleWarning);
  }
  CHECK_EQ(original.sweep_count, 0u);
  CHECK_EQ(static_cast<int>(FnLabel::kCrateDisplay), 47);
  CHECK(StrToFnLabel(StrFnLabel(FnLabel::kCrateDisplay)) == FnLabel::kCrateDisplay);
  CHECK(!original.ckbox_states.contains(FnLabel::kCrateDisplay));
  CHECK_EQ(original.clearing_count, 0u);
  CHECK_EQ(original.spinning_count, 0u);
  CHECK_EQ(static_cast<int>(FnLabel::kAutoClear), 46);
  CHECK_EQ(static_cast<int>(FnLabel::kAutoRetreat), 44);
  CHECK_EQ(static_cast<int>(FnLabel::kTankSpin), 45);
  for (const auto label : {FnLabel::kAutoRetreat, FnLabel::kTankSpin, FnLabel::kAutoClear}) {
    CHECK(StrToFnLabel(StrFnLabel(label)) == label);
    CHECK_EQ(original.ckbox_states.at(label).activate, label == FnLabel::kAutoRetreat);
  }
  CHECK(original.ckbox_states.at(FnLabel::kEnemyIntentLines).activate);
  CHECK(original.ckbox_states.at(FnLabel::kBuildEveryWhere).activate);
  CHECK(original.ckbox_states.at(FnLabel::kForceEnableInput).activate);
  CHECK(!original.ckbox_states.contains(FnLabel::kLocalClearShroud));
  CHECK(original.ckbox_states.at(FnLabel::kSelectAllUnits).activate);
  CHECK(original.ckbox_states.at(FnLabel::kHiddenUnitDisplay).activate);
  for (auto label : {FnLabel::kLocalClearShroud, FnLabel::kSpecialShroudMovement,
                     FnLabel::kShroudForceAttack, FnLabel::kCrateDisplay,
                     FnLabel::kHiddenUnitDisplay})
    CHECK(CanonicalFeature(label) == FnLabel::kHiddenUnitDisplay);
  CHECK(CanonicalFeature(FnLabel::kEnemyIntentLines) == FnLabel::kEnemyIntentLines);
  CHECK(CanonicalFeature(FnLabel::kBattleWarning) == FnLabel::kBattleWarning);
  CHECK(!original.ckbox_states.at(FnLabel::kLocalMapBoundary).activate);
  CHECK(!original.ckbox_states.at(FnLabel::kUnlockPlayerFactionTech).activate);
  CHECK(!original.ckbox_states.at(FnLabel::kUnlockSelectedTech).activate);
  CHECK(!original.ckbox_states.contains(static_cast<FnLabel>(40)));
  CHECK(original.ckbox_states.at(FnLabel::kRepairGarrisonedBuildings).activate);
  CHECK(!original.ckbox_states.at(FnLabel::kProxyUnitControl).activate);
  CHECK(!original.ckbox_states.contains(FnLabel::kSpecialShroudMovement));
  CHECK(!original.ckbox_states.contains(FnLabel::kShroudForceAttack));

  const std::string serialized = json(original).dump();
  State restored = json::parse(serialized);
  CHECK_EQ(restored.ckbox_states.size(), original.ckbox_states.size());
  CHECK_EQ(restored.inspection_version, 1);
  json legacy = json::parse(serialized);
  legacy.erase("inspection_version");
  CHECK_EQ(legacy.get<State>().inspection_version, 0);
  CHECK(ParseInspectionRequest(json::parse(
      R"({"view":"selection","serial":1})")).has_value());
  CHECK(ParseInspectionRequest(json::parse(
      R"({"view":"catalog","serial":2,"refresh":true})"))->refresh);
  CHECK(!ParseInspectionRequest(json::parse(
      R"({"view":"production","serial":0})")));
  CHECK(!ParseInspectionRequest(json::parse(
      R"({"view":"status","serial":-1})")));
  CHECK(!ParseInspectionRequest(json::parse(
      R"({"view":"status","serial":1,"id":"a\u0000b"})")));
  CHECK(!ParseInspectionRequest(json::parse(
      R"({"view":"unknown","serial":1})")));
  CHECK(!ParseInspectionRequest(json::parse(
      R"({"view":"selection","serial":3,"refresh":true})")));
  CHECK(!ParseInspectionRequest(json::parse(
      R"({"view":"status","serial":4294967296})")));

  InspectionReply reply{.serial = 5, .view = "selection"};
  CHECK(json::parse(MakeInspectionReply(reply))["val"].is_null());
  reply.epoch = 2;
  reply.frame = 122;
  reply.data = SelectionSnapshot{.total = 1, .damaged = 1, .total_cost = 1500,
      .units = {{.uid = 15, .id = "DEMO", .name = "测试单位", .health = 240,
                 .max_health = 360, .mission = 2, .x = 80, .y = 131,
                 .weapon = "二档", .weapon_mode = 2, .weapon_options = {"自动", "一档", "二档"},
                 .weapon_temporary = true}}};
  auto read = json::parse(MakeInspectionReply(reply));
  CHECK(!read.contains("present"));
  CHECK_EQ(read.at("serial").get<int>(), 5);
  CHECK_EQ(read.at("epoch").get<int>(), 2);
  const auto unit = read.at("val").get<SelectionSnapshot>().units.at(0);
  CHECK_EQ(unit.name, "测试单位");
  CHECK_EQ(unit.weapon, "二档");
  CHECK_EQ(unit.weapon_mode, 2);
  CHECK_EQ(unit.weapon_options.at(0), "自动");
  CHECK_EQ(unit.weapon_options.at(2), "二档");
  CHECK(unit.weapon_temporary);
  auto old_unit = read.at("val").at("units").at(0);
  old_unit.erase("weapon_temporary");
  const auto previous_unit = old_unit.get<UnitInfo>();
  CHECK(!previous_unit.weapon_temporary && previous_unit.weapon_mode == 2 &&
        previous_unit.weapon_options == unit.weapon_options);
  for (const char* key : {"weapon", "weapon_mode", "weapon_options"}) old_unit.erase(key);
  const auto legacy_unit = old_unit.get<UnitInfo>();
  CHECK(legacy_unit.weapon.empty() && legacy_unit.weapon_mode == 0 &&
        legacy_unit.weapon_options.empty() && !legacy_unit.weapon_temporary);
  reply.view = "production";
  reply.data = ProductionSnapshot{.owner = "玩家", .power_output = 100,
      .power_drain = 130, .factories = {{.id = "A", .progress = 27,
          .queue = {{"B", "乙", 2}, {"C", "丙", 1}, {"B", "乙", 3}}}}};
  auto prod = json::parse(MakeInspectionReply(reply))["val"].get<ProductionSnapshot>();
  CHECK_EQ(prod.factories.at(0).queue.at(2).count, 3);
  CHECK_EQ(prod.factories.at(0).progress, 27);
  reply.view = "catalog";
  reply.present = MapCounts{{"ABRM", 3}, {"ABRMSTORYB", 1}};
  reply.data = std::make_shared<const TechCatalog>(TechCatalog{
      .map_read = true, .rules_read = true, .entries = {{.id = "ABRM",
          .cost = 4000, .map_defined = true, .rules_defined = true,
          .rules_cost = 1500}}});
  auto catalog_reply = json::parse(MakeInspectionReply(reply));
  CHECK_EQ(catalog_reply.at("present").at("ABRM").get<int>(), 3);
  auto catalog = catalog_reply.at("val").get<TechCatalog>();
  CHECK_EQ(catalog.entries.at(0).rules_cost, 1500);
  CHECK_EQ(catalog.entries.at(0).cost, 4000);
  reply.view = "status";
  reply.present = MapCounts{};
  reply.data = TechStatus{.id = "ABRM", .found = true, .sidebar = true,
                          .catalog_unlock = true, .can_build = -1};
  auto status_reply = json::parse(MakeInspectionReply(reply));
  CHECK(status_reply.at("present") == json::object());
  auto status = status_reply.at("val").get<TechStatus>();
  CHECK(!status_reply.at("val").contains("locked"));
  CHECK(!status.queued && status.sidebar && status.catalog_unlock);
  CHECK_EQ(status.can_build, -1);

  original.house_control = HouseControlState{
      .available = true,
      .original_house_id = 1000001,
      .current_house_id = 1000002,
      .houses =
          {
              HouseDescription{
                  .unique_id = 1000001,
                  .array_index = 0,
                  .display_name = "Original",
                  .is_human = true,
              },
              HouseDescription{
                  .unique_id = 1000002,
                  .array_index = 1,
                  .display_name = "AI",
              },
          },
  };
  const State house_state = json::parse(json(original).dump()).get<State>();
  CHECK(house_state.house_control.available);
  CHECK_EQ(house_state.house_control.original_house_id, 1000001u);
  CHECK_EQ(house_state.house_control.current_house_id, 1000002u);
  CHECK_EQ(house_state.house_control.houses.size(), 2u);
  CHECK_EQ(house_state.house_control.houses[1].display_name, "AI");

  const Event<uint32_t> control_event =
      ParseControlHouseEvent(json::parse(MakeControlHouseEvent(1000002)));
  CHECK_EQ(control_event.val, 1000002u);
  const Event<uint32_t> restore_event =
      ParseControlHouseEvent(json::parse(MakeControlHouseEvent(0)));
  CHECK_EQ(restore_event.val, 0u);

  original.aircraft_recall = AircraftRecallState{
      .available = true,
      .request_serial = 3,
      .matched = 5,
      .queued = 4,
  };
  const State recall_state = json::parse(json(original).dump()).get<State>();
  CHECK(recall_state.aircraft_recall.available);
  CHECK_EQ(recall_state.aircraft_recall.request_serial, 3u);
  CHECK_EQ(recall_state.aircraft_recall.matched, 5);
  CHECK_EQ(recall_state.aircraft_recall.queued, 4);
  const Event<bool> recall_event = ParseRecallEnemyAircraftEvent(
      json::parse(MakeRecallEnemyAircraftEvent()));
  CHECK(recall_event.val);

  CHECK_EQ(kHpLocalClearShroud.ExpectedBytes().size(),
           kHpLocalClearShroud.size);
  CHECK_EQ(kHpLocalShroudInteraction.ExpectedBytes().size(),
           kHpLocalShroudInteraction.size);
  CHECK_EQ(kHpShroudForceAttackAction.ExpectedBytes().size(),
           kHpShroudForceAttackAction.size);
  CHECK_EQ(kHpHiddenUnitDisplay.ExpectedBytes().size(),
           kHpHiddenUnitDisplay.size);
  CHECK_EQ(kHpHiddenUnitConcreteDraw.ExpectedBytes().size(),
           kHpHiddenUnitConcreteDraw.size);
  CHECK_EQ(kHpUndergroundUnitRenderPass.ExpectedBytes().size(),
           kHpUndergroundUnitRenderPass.size);
  CHECK_EQ(kHpDisguisedUnitTypeSelection.ExpectedBytes().size(),
           kHpDisguisedUnitTypeSelection.size);
  CHECK_EQ(kHpDisguisedUnitAresContinuation.ExpectedBytes().size(),
           kHpDisguisedUnitAresContinuation.size);
  CHECK_EQ(kHpLocalSelectAllUnits.ExpectedBytes().size(),
           kHpLocalSelectAllUnits.size);
  CHECK_EQ(kHpLocalSelectAllUnitsSpawnedAction.ExpectedBytes().size(),
           kHpLocalSelectAllUnitsSpawnedAction.size);
  CHECK_EQ(kHpLocalSelectAllUnitsSpawnedSelect.ExpectedBytes().size(),
           kHpLocalSelectAllUnitsSpawnedSelect.size);
  CHECK_EQ(kHpLocalSelectAllUnitsRectangle.ExpectedBytes().size(),
           kHpLocalSelectAllUnitsRectangle.size);
  CHECK_EQ(kHpGarrisonRepairOwner.ExpectedBytes().size(),
           kHpGarrisonRepairOwner.size);
  CHECK_EQ(kHpGarrisonRepairCursor.ExpectedBytes().size(),
           kHpGarrisonRepairCursor.size);
  CHECK_LE(GetJumpBack(kHpGarrisonRepairOwner), kHpProxyCursorCandidateHouse.address);
  CHECK_LE(GetJumpBack(kHpProxyCursorCandidateHouse), kHpGarrisonRepairCursor.address);
  constexpr std::array proxy_hooks = {
      kHpProxySelectedGroupHouse,
      kHpProxyClickCandidateHouse,
      kHpProxyEligibilityCandidateHouse,
      kHpProxyCursorCandidateHouse,
      kHpProxyModeCandidateHouse,
      kHpProxyRectangleCandidateHouse,
      kHpProxySameTypeSelectedHouse,
      kHpProxySelectionGroup,
      kHpProxySameTypeFilter,
      kHpProxyActionHouse01,
      kHpProxyActionHouse02,
      kHpProxyActionHouse03,
      kHpProxyActionHouse04,
      kHpProxyActionHouse05,
      kHpProxyActionHouse06,
      kHpProxyActionHouse07,
      kHpProxyActionHouse08,
      kHpProxyActionHouse09,
      kHpProxyActionHouse10,
      kHpProxyActionHouse11,
      kHpProxyActionHouse12,
      kHpProxyUnitObjectActionHouse01,
      kHpProxyUnitObjectActionHouse02,
      kHpProxyUnitObjectActionHouse03,
      kHpProxyUnitObjectActionHouse04,
      kHpProxyUnitObjectActionHouse05,
      kHpProxyUnitObjectActionHouse06,
      kHpProxyUnitObjectActionHouse07,
      kHpProxyUnitCellActionHouse01,
      kHpProxyUnitCellActionHouse02,
      kHpProxyUnitCellActionHouse03,
      kHpProxyActionHousePointer,
      kHpProxyPlanningHousePointer,
      kHpProxyMegaMissionCall,
      kHpProxyMegaMissionHouse,
      kHpProxyDirectMegaMissionHouse,
      kHpProxyTargetEventHouse,
  };
  for (const HookPoint& point : proxy_hooks) {
    CHECK_EQ(point.ExpectedBytes().size(), point.size);
  }
  CHECK_EQ(kHpLocalTechCameoRemoval.ExpectedBytes().size(),
           kHpLocalTechCameoRemoval.size);
  CHECK_EQ(kHpLocalTechRecheckCameos.ExpectedBytes().size(),
           kHpLocalTechRecheckCameos.size);
  CHECK_EQ(kHpLocalTechPreventUnlockedCameoRemoval.ExpectedBytes().size(),
           kHpLocalTechPreventUnlockedCameoRemoval.size);
  CHECK_EQ(kHpSingleplayerTechFactorySearch.ExpectedBytes().size(),
           kHpSingleplayerTechFactorySearch.size);
  return 0;
}
