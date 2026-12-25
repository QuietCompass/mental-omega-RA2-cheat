#include "backend/hook/trainer.h"

#include <algorithm>
#include <thread>

#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "Unsorted.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "base/logging.h"

namespace yrtr::backend::hook {
namespace {

bool g_beep_enabled = true;

void PlayActivationSound(bool enabled) {
  if (!g_beep_enabled) {
    return;
  }
  std::thread([enabled]() {
    Beep(enabled ? 600 : 1000, 100);
    Beep(enabled ? 1000 : 600, 100);
  }).detach();
}

}  // namespace

Trainer::Trainer(Config* config)
    : memory_(std::make_unique<MemoryAPI>()),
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
      overlay_(*memory_, *config, hidden_unit_display_) {
  CHECK_NOTNULL(config);

  // Defaults are installed silently. A failed installation updates the public
  // state to the feature's actual state before the first client connects.
  g_beep_enabled = false;
  for (const FeatureDefinition& feature : kFeatureDefinitions) {
    if (feature.default_active) {
      ApplyFeatureState(feature.label, true);
    }
  }
  g_beep_enabled = true;
}

void Trainer::Update(double /*delta_seconds*/) {
  DCHECK(IsWithinGameLoopThread());
  const bool game_active = yrpp::Game::IsActive;
  force_input_.Update(game_active);
  local_shroud_.Update(game_active);
  if (house_control_.Update(game_active)) {
    SyncHouseControl();
  }
  SyncTechnologySession();
  technology_unlock_.Update(game_active && state_.tech_epoch != 0);
  if (state_.ckbox_states.at(FnLabel::kAutoRetreat).activate)
    auto_retreat_.Update(game_active ? state_.tech_epoch : 0,
                         state_.house_control.original_house_id);
  if (state_.ckbox_states.at(FnLabel::kAutoClear).activate || auto_clear_.Stopping()) {
    const auto remaining = auto_clear_.Update(game_active ? state_.tech_epoch : 0,
                                              state_.house_control.original_house_id);
    if (remaining != state_.clearing_count) {
      state_.clearing_count = remaining;
      state_.ckbox_states.at(FnLabel::kAutoClear).activate = remaining != 0;
      state_dirty_ = true;
    }
  }
  SyncTankSpin();
  SyncAircraftRecallAvailability(game_active);
  // Only the optional desktop status display consumes the picked ID.
  if (on_state_updated_ && local_shroud_.enabled() && game_active &&
      !overlay_.CapturesMouse()) {
    local_shroud_.UpdateTarget();
  }
  SyncShroudTarget();
  if (overlay_.Update(*this, state_)) state_dirty_ = true;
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
  // Sampling only at the slower world interval can miss an entire turn.
  // Use the existing fast callback even while the menu is closed. The
  // controller debounces repeated observations of the same game frame.
  if (!overlay_.WantsFrame()) {
    SyncTankSpin();
    PropagateStateIfDirty();
    return;
  }
  // Validate a pending mouse/key action against the current match. The
  // regular update remains responsible for production and world features.
  if (overlay_.HasInput()) {
    if (house_control_.Update(yrpp::Game::IsActive)) SyncHouseControl();
    SyncTechnologySession();
  }
  if (overlay_.Update(*this, state_)) state_dirty_ = true;
  SyncTankSpin();
  PropagateStateIfDirty();
}

void Trainer::OnCheckboxEvent(FnLabel label, bool enabled) {
  DCHECK(IsWithinGameLoopThread());
  LOG_F(INFO, "Checkbox event label={} activate={}",
        StrFnLabel(label), enabled);
  ApplyFeatureState(label, enabled);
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
  if (state_.tech_epoch == inspection_.epoch()) return;
  auto_retreat_.Reset();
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
  // The server publishes the updated state only after acknowledging the action.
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
  return inspection_.Read(request, technology_unlock_);
}

void Trainer::OnRecallEnemyAircraftEvent() {
  DCHECK(IsWithinGameLoopThread());
  AircraftRecallState& recall = state_.aircraft_recall;
  const features::AircraftRecallResult result =
      aircraft_recall_.RecallEnemies(yrpp::Game::IsActive);
  recall.available =
      aircraft_recall_.IsAvailable(yrpp::Game::IsActive);
  ++recall.request_serial;
  recall.matched = result.matched;
  recall.queued = result.queued;
  state_dirty_ = true;
  PropagateStateIfDirty();
}

void Trainer::ApplyFeatureState(FnLabel label, bool enabled) {
  // Protocol IDs 37 and 39 were published by former standalone shroud
  // switches. Preserve older client compatibility by routing both to the
  // combined shroud feature while keeping them out of newly published state.
  if (label == FnLabel::kSpecialShroudMovement ||
      label == FnLabel::kShroudForceAttack) {
    label = FnLabel::kLocalClearShroud;
  }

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
    case FnLabel::kCrateDisplay:
    case FnLabel::kEnemyIntentLines:
      // The in-game overlay samples this flag on the game thread.
      actual = enabled;
      break;
    case FnLabel::kLocalClearShroud:
      actual = local_shroud_.SetEnabled(enabled, game_active);
      SyncShroudTarget();
      break;
    case FnLabel::kHiddenUnitDisplay:
      actual = hidden_unit_display_.SetEnabled(enabled);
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
  const bool available = aircraft_recall_.IsAvailable(game_active);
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

}  // namespace yrtr::backend::hook
