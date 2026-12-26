#include "backend/hook/trainer.h"

#include <algorithm>
#include <thread>

#include "backend/features/display_assist.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "Unsorted.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "base/logging.h"

namespace yrtr::backend::hook {
namespace {

bool g_beep_enabled = true;

bool Persistent(FnLabel label) {
  return label != FnLabel::kUnlockSelectedTech && label != FnLabel::kAutoClear &&
         label != FnLabel::kTankSpin && label != FnLabel::kBuildingSweep;
}

void PlayActivationSound(bool enabled) {
  if (!g_beep_enabled) {
    return;
  }
  std::thread([enabled]() {
    Beep(enabled ? 600 : 1000, 100);
    Beep(enabled ? 1000 : 600, 100);
  }).detach();
}

}

Trainer::Trainer(Config* config)
    : memory_(std::make_unique<MemoryAPI>()),
      weapons_(*memory_, preferences_),
      build_anywhere_(memory_.get()),
      force_input_(memory_.get()),
      garrisoned_building_repair_(memory_.get()),
      inspection_(config),
      local_shroud_(memory_.get()),
      hidden_unit_display_(memory_.get()),
      map_boundary_(memory_.get()),
      select_all_units_(memory_.get()),
      technology_unlock_(config, memory_.get()),
      unit_proxy_control_(memory_.get()),
      overlay_(*memory_, *config, hidden_unit_display_, preferences_) {
  CHECK_NOTNULL(config);

  g_beep_enabled = false;
  for (const FeatureDefinition& feature : kFeatureDefinitions) {
    const auto label = feature.label;
    if (!Persistent(label)) continue;
    state_.ckbox_states.at(label).activate = false;
    if (!preferences_.Toggle(StrFnLabel(label), feature.default_active)) continue;
    if (label == FnLabel::kUnlockPlayerFactionTech) restore_faction_ = true;
    else ApplyFeatureState(label, true);
  }
  g_beep_enabled = true;
}

void Trainer::Update(double) {
  DCHECK(IsWithinGameLoopThread());
  const bool game_active = yrpp::Game::IsActive;
  force_input_.Update(game_active);
  local_shroud_.Update(game_active);
  if (house_control_.Update(game_active)) {
    SyncHouseControl();
  }
  SyncTechnologySession();
  unit_proxy_control_.ObserveSession(game_active ? state_.tech_epoch : 0,
                                     state_.house_control.original_house_id);
  if (restore_faction_ && game_active && state_.tech_epoch && state_.house_control.available &&
      state_.house_control.current_house_id == state_.house_control.original_house_id &&
      features::TechnologyUnlock::ReadyForFaction()) {
    restore_faction_ = false;
    if (technology_unlock_.SetFactionEnabled(true, true)) {
      state_.ckbox_states.at(FnLabel::kUnlockPlayerFactionTech).activate = true;
      state_dirty_ = true;
    }
  }
  technology_unlock_.Update(game_active && state_.tech_epoch != 0);
  const bool assist = state_.ckbox_states.at(FnLabel::kAutoRetreat).activate;
  const bool warn = state_.ckbox_states.at(FnLabel::kBattleWarning).activate;
  const auto epoch = game_active ? state_.tech_epoch : 0;
  const auto owner = state_.house_control.original_house_id;
  weapons_.Update(epoch, owner);
  if (assist || warn) warnings_.Update(epoch, owner);
  else warnings_.Reset();
  if (assist) auto_retreat_.Update(epoch, owner, warnings_.Items(), fire_, auto_clear_);
  if (state_.ckbox_states.at(FnLabel::kAutoClear).activate || auto_clear_.Stopping()) {
    const auto remaining = auto_clear_.Update(game_active ? state_.tech_epoch : 0,
                                              state_.house_control.original_house_id);
    if (remaining != state_.clearing_count) {
      state_.clearing_count = remaining;
      state_.ckbox_states.at(FnLabel::kAutoClear).activate = remaining != 0;
      state_dirty_ = true;
    }
  }
  const uint32_t sweeping = fire_.Update(epoch, owner, assist);
  if (state_.sweep_count != sweeping) {
    state_.sweep_count = sweeping;
    state_.ckbox_states.at(FnLabel::kBuildingSweep).activate = sweeping != 0;
    state_dirty_ = true;
  }
  SyncTankSpin();
  SyncAircraftRecallAvailability(game_active);
  if (on_state_updated_ && local_shroud_.enabled() && game_active &&
      !overlay_.CapturesMouse()) {
    local_shroud_.UpdateTarget();
  }
  SyncShroudTarget();
  if (overlay_.Update(*this, state_, warnings_)) state_dirty_ = true;
  PropagateStateIfDirty();
}

void Trainer::SyncTankSpin() {
  if (!state_.ckbox_states.at(FnLabel::kTankSpin).activate && !tank_spin_.Stopping())
    return;
  const auto count = tank_spin_.Update(yrpp::Game::IsActive ? state_.tech_epoch : 0,
                                       state_.house_control.original_house_id);
  if (count == state_.spinning_count) return;
  state_.spinning_count = count;
  state_.ckbox_states.at(FnLabel::kTankSpin).activate = count != 0;
  state_dirty_ = true;
}

void Trainer::UpdateInterface() {
  DCHECK(IsWithinGameLoopThread());
  if (!overlay_.WantsFrame()) {
    SyncTankSpin();
    PropagateStateIfDirty();
    return;
  }
  if (overlay_.HasInput()) {
    if (house_control_.Update(yrpp::Game::IsActive)) SyncHouseControl();
    SyncTechnologySession();
  }
  if (overlay_.Update(*this, state_, warnings_)) state_dirty_ = true;
  SyncTankSpin();
  PropagateStateIfDirty();
}

void Trainer::OnCheckboxEvent(FnLabel label, bool enabled) {
  DCHECK(IsWithinGameLoopThread());
  LOG_F(INFO, "Checkbox event label={} activate={}",
        StrFnLabel(label), enabled);
  label = CanonicalFeature(label);
  ApplyFeatureState(label, enabled);
  const auto it = state_.ckbox_states.find(label);
  if (it != state_.ckbox_states.end() && Persistent(label) && it->second.activate == enabled) {
    if (label == FnLabel::kUnlockPlayerFactionTech) restore_faction_ = false;
    if (!preferences_.SetToggle(StrFnLabel(label), enabled))
      LOG_F(WARNING, "Feature change is active for this session only: {}", StrFnLabel(label));
  }
  PropagateStateIfDirty();
}

void Trainer::OnHouseControlEvent(uint32_t unique_id) {
  DCHECK(IsWithinGameLoopThread());
  LOG_F(INFO, "House control event id={}", unique_id);
  house_control_.SetControlledHouse(unique_id, yrpp::Game::IsActive);
  SyncHouseControl();
  SyncTechnologySession();
  PropagateStateIfDirty();
}

void Trainer::SyncTechnologySession() {
  inspection_.Observe(house_control_.state().available);
  weapons_.ObserveControl(house_control_.session(), house_control_.takeover(),
                          unit_proxy_control_.enabled());
  local_radar_.Update(inspection_.epoch(), state_.house_control.current_house_id,
                      state_.ckbox_states.at(FnLabel::kHiddenUnitDisplay).activate);
  if (state_.tech_epoch == inspection_.epoch()) return;
  auto_retreat_.Reset();
  warnings_.Reset();
  fire_.Reset();
  state_.sweep_count = 0;
  state_.ckbox_states.at(FnLabel::kBuildingSweep).activate = false;
  auto_clear_.Reset();
  tank_spin_.Reset();
  state_.ckbox_states.at(FnLabel::kTankSpin).activate = false;
  state_.spinning_count = 0;
  state_.ckbox_states.at(FnLabel::kAutoClear).activate = false;
  state_.clearing_count = 0;
  technology_unlock_.ResetSessionSources();
  state_.tech_epoch = inspection_.epoch();
  state_.catalog_unlocks.clear();
  state_.ckbox_states.at(FnLabel::kUnlockSelectedTech).activate = false;
  state_dirty_ = true;
}

int Trainer::OnClearManualTech(uint32_t epoch) {
  DCHECK(IsWithinGameLoopThread());
  if (!yrpp::Game::IsActive || !epoch || epoch != inspection_.epoch()) return -1;
  const int count = technology_unlock_.ClearManualUnlocks();
  if (!state_.catalog_unlocks.empty()) {
    state_.catalog_unlocks.clear();
    state_dirty_ = true;
  }
  UpdateCheckboxState(FnLabel::kUnlockSelectedTech, false);
  return count;
}

TechActionResult Trainer::OnTechAction(const TechAction& request) {
  DCHECK(IsWithinGameLoopThread());
  auto result = TechActionResult::For(request);
  if (!yrpp::Game::IsActive || !inspection_.epoch() ||
      request.epoch != inspection_.epoch()) {
    result.reason = "stale";
    return result;
  }
  if (request.source == "catalog" && !inspection_.HasCatalogId(request.id)) {
    result.reason = "not_found";
    return result;
  }
  technology_unlock_.ApplyAction(result);
  if (!result.ok) return result;
  if (request.source == "selection") {
    state_.ckbox_states.at(FnLabel::kUnlockSelectedTech).activate = true;
  } else {
    auto& ids = state_.catalog_unlocks;
    if (!request.enabled) std::erase(ids, result.id);
    else if (!std::ranges::contains(ids, result.id)) ids.push_back(result.id);
  }
  return result;
}

InspectionReply Trainer::Inspect(const InspectionRequest& request) {
  DCHECK(IsWithinGameLoopThread());
  features::SelectionRefs refs;
  auto reply = inspection_.Read(request, technology_unlock_, refs);
  if (auto* selection = std::get_if<SelectionSnapshot>(&reply.data))
    weapons_.Describe(*selection, reply.epoch, state_.house_control.original_house_id, refs);
  return reply;
}

bool Trainer::OnWeaponMode(uint32_t epoch, uint32_t uid, int mode) {
  DCHECK(IsWithinGameLoopThread());
  return epoch && epoch == inspection_.epoch() &&
         weapons_.Configure(epoch, state_.house_control.original_house_id, uid, mode);
}

void Trainer::OnRecallEnemyAircraftEvent() {
  DCHECK(IsWithinGameLoopThread());
  AircraftRecallState& recall = state_.aircraft_recall;
  const auto original = state_.house_control.original_house_id;
  const auto result = aircraft_recall_.RecallEnemies(yrpp::Game::IsActive, original);
  recall.available = aircraft_recall_.IsAvailable(yrpp::Game::IsActive, original);
  ++recall.request_serial;
  recall.matched = result.matched;
  recall.queued = result.queued;
  state_dirty_ = true;
  PropagateStateIfDirty();
}

void Trainer::ApplyFeatureState(FnLabel label, bool enabled) {
  label = CanonicalFeature(label);

  const bool game_active = yrpp::Game::IsActive;
  bool actual = false;
  switch (label) {
    case FnLabel::kBuildEveryWhere:
      actual = build_anywhere_.SetEnabled(enabled);
      break;
    case FnLabel::kForceEnableInput:
      actual = force_input_.SetEnabled(enabled, game_active);
      break;
    case FnLabel::kRepairGarrisonedBuildings:
      actual = garrisoned_building_repair_.SetEnabled(enabled);
      break;
    case FnLabel::kProxyUnitControl:
      actual = unit_proxy_control_.SetEnabled(enabled);
      hidden_unit_display_.SetProxyControl(actual);
      weapons_.ObserveControl(house_control_.session(), house_control_.takeover(), actual);
      break;
    case FnLabel::kBuildingSweep:
      state_.sweep_count = fire_.Toggle(enabled, game_active ? state_.tech_epoch : 0,
                                        state_.house_control.original_house_id);
      actual = state_.sweep_count != 0;
      break;
    case FnLabel::kAutoClear:
      state_.clearing_count = auto_clear_.Toggle(enabled, game_active ? state_.tech_epoch : 0,
                                                 state_.house_control.original_house_id);
      actual = state_.clearing_count != 0;
      break;
    case FnLabel::kTankSpin:
      state_.spinning_count = tank_spin_.Toggle(enabled, game_active ? state_.tech_epoch : 0,
                                                state_.house_control.original_house_id);
      actual = state_.spinning_count != 0;
      break;
    case FnLabel::kAutoRetreat:
      if (!enabled) auto_retreat_.Reset();
      actual = enabled;
      break;
    case FnLabel::kPlayerOverview:
    case FnLabel::kBattleWarning:
    case FnLabel::kEnemyIntentLines:
      actual = enabled;
      break;
    case FnLabel::kHiddenUnitDisplay:
      actual = features::SetDisplayAssist(local_shroud_, hidden_unit_display_, enabled, game_active);
      local_radar_.Update(game_active ? state_.tech_epoch : 0, state_.house_control.current_house_id,
                          actual);
      SyncShroudTarget();
      break;
    case FnLabel::kLocalMapBoundary:
      actual = map_boundary_.SetEnabled(enabled);
      break;
    case FnLabel::kSelectAllUnits:
      actual = select_all_units_.SetEnabled(enabled);
      break;
    case FnLabel::kUnlockPlayerFactionTech:
      actual = technology_unlock_.SetFactionEnabled(
          enabled, game_active);
      break;
    case FnLabel::kUnlockSelectedTech:
      actual = technology_unlock_.SetSelectedEnabled(enabled, game_active);
      break;
    default:
      LOG_F(WARNING, "Rejected unsupported checkbox label={}",
            static_cast<int>(label));
      return;
  }
  UpdateCheckboxState(label, actual);
}

void Trainer::UpdateCheckboxState(FnLabel label, bool enabled) {
  CheckboxState& checkbox = state_.ckbox_states.at(label);
  if (checkbox.activate == enabled) {
    return;
  }
  PlayActivationSound(enabled);
  checkbox.activate = enabled;
  state_dirty_ = true;
}

void Trainer::SyncShroudTarget() {
  if (state_.local_shroud_target == local_shroud_.target_id()) {
    return;
  }
  state_.local_shroud_target = local_shroud_.target_id();
  state_dirty_ = true;
}

void Trainer::SyncHouseControl() {
  if (state_.house_control == house_control_.state()) {
    return;
  }
  state_.house_control = house_control_.state();
  state_dirty_ = true;
}

void Trainer::SyncAircraftRecallAvailability(bool game_active) {
  const bool available = aircraft_recall_.IsAvailable(game_active, state_.house_control.original_house_id);
  if (state_.aircraft_recall.available == available) {
    return;
  }
  state_.aircraft_recall.available = available;
  state_dirty_ = true;
}

void Trainer::PropagateStateIfDirty() {
  if (!state_dirty_) {
    return;
  }
  state_dirty_ = false;
  if (on_state_updated_) {
    on_state_updated_(state_);
  }
}

}
