#include "backend/hook/hook_point.h"
#include "backend/hook/trainer.h"
#include "base/logging.h"
#include "nlohmann/json.hpp"
#include "protocol/model.h"

using json = nlohmann::json;

int main() {
  using namespace yrtr;
  using namespace yrtr::backend::hook;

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
  CHECK_EQ(static_cast<int>(FnLabel::kLockBuildTechnology), 40);
  CHECK_EQ(static_cast<int>(FnLabel::kRepairGarrisonedBuildings), 41);
  CHECK_EQ(static_cast<int>(FnLabel::kProxyUnitControl), 42);
  CHECK_EQ(static_cast<int>(StrToFnLabel("ForceEnableInput")),
           static_cast<int>(FnLabel::kForceEnableInput));
  CHECK_EQ(static_cast<int>(StrToFnLabel("LocalShroudInteraction")),
           static_cast<int>(FnLabel::kInvalid));
  CHECK_EQ(static_cast<int>(StrToFnLabel("ShroudForceAttack")),
           static_cast<int>(FnLabel::kShroudForceAttack));
  CHECK_EQ(static_cast<int>(StrToFnLabel("God")),
           static_cast<int>(FnLabel::kInvalid));

  State original = MakeDefaultState();
  CHECK_EQ(original.ckbox_states.size(), 11);
  CHECK(original.ckbox_states.at(FnLabel::kBuildEveryWhere).activate);
  CHECK(original.ckbox_states.at(FnLabel::kForceEnableInput).activate);
  CHECK(original.ckbox_states.at(FnLabel::kLocalClearShroud).activate);
  CHECK(original.ckbox_states.at(FnLabel::kSelectAllUnits).activate);
  CHECK(!original.ckbox_states.at(FnLabel::kHiddenUnitDisplay).activate);
  CHECK(!original.ckbox_states.at(FnLabel::kLocalMapBoundary).activate);
  CHECK(!original.ckbox_states.at(FnLabel::kUnlockPlayerFactionTech).activate);
  CHECK(!original.ckbox_states.at(FnLabel::kUnlockSelectedTech).activate);
  CHECK(!original.ckbox_states.at(FnLabel::kLockBuildTechnology).activate);
  CHECK(
      !original.ckbox_states.at(FnLabel::kRepairGarrisonedBuildings).activate);
  CHECK(!original.ckbox_states.at(FnLabel::kProxyUnitControl).activate);
  CHECK(!original.ckbox_states.contains(FnLabel::kSpecialShroudMovement));
  CHECK(!original.ckbox_states.contains(FnLabel::kShroudForceAttack));

  const std::string serialized = json(original).dump();
  State restored = json::parse(serialized);
  CHECK_EQ(restored.ckbox_states.size(), original.ckbox_states.size());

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
  CHECK_EQ(kHpLocalSelectAllUnitsRectangle.ExpectedBytes().size(),
           kHpLocalSelectAllUnitsRectangle.size);
  CHECK_EQ(kHpGarrisonRepairOwner.ExpectedBytes().size(),
           kHpGarrisonRepairOwner.size);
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
