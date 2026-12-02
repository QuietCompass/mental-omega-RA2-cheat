#include "backend/features/local_shroud.h"

#include <climits>
#include <unordered_set>

#include "base/windows_shit.h"
#define EAT_SHIT_FIRST  // prevent linter move windows shit down
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "AircraftTypeClass.h"
#include "BuildingTypeClass.h"
#include "CellClass.h"
#include "Helpers/VTable.h"
#include "InfantryTypeClass.h"
#include "LocomotionClass.h"
#include "ScenarioClass.h"
#include "Surface.h"
#include "TacticalClass.h"
#include "TechnoClass.h"
#include "TechnoTypeClass.h"
#include "UnitTypeClass.h"
#include "Unsorted.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "backend/hook/hook_point.h"
#include "backend/hook/memory_api.h"
#include "base/logging.h"

namespace yrtr::backend::features {
namespace {

// CellClass::DrawShroudFog at 0x004801F0 has two verified exits,
// 0x00480281 and 0x00480299. Both use `ret 8`. The nearby `ret 0x0C` at
// 0x00480502 belongs to a different function; using it corrupts the stack.
void __declspec(naked) __cdecl SkipShroudRendering() {
  __asm {
    ret 8
  }
}

// ProcessClickCoords has already computed caller-owned shroud/fog bytes here.
// Clearing them affects only this local input path.
void __declspec(naked) __cdecl AllowShroudedClick() {
  static constexpr uint32_t kJumpBack =
      hook::GetJumpBack(hook::kHpLocalShroudInteraction);
  __asm {
    mov byte ptr [esi], 0
    mov byte ptr [edi], 0
    jmp [kJumpBack]
  }
}

// FootClass's shared MouseOverCell wrapper has already called the concrete
// techno's action resolver when execution reaches 0x004DDE73. AL is the
// actual-shroud result and EBX is that resolver's Action. Vanilla replaces
// every nonzero action over shroud with Move/NoMove; preserving EBX only when
// it is Action::Attack (5) retains the resolver's weapon, target-layer,
// NoManualFire, and configured force-fire-key checks.
//
// The cursor pass and the later CellClickedAction pass share this wrapper, so
// the normal click path emits the synchronized ground-attack order. This hook
// changes no visibility, weapon, damage, target, or event state.
void __declspec(naked) __cdecl AllowShroudedForceAttack() {
  static constexpr uint32_t kJumpBack =
      hook::GetJumpBack(hook::kHpShroudForceAttackAction);
  static constexpr uint32_t kReturnAction =
      hook::kFootMouseOverCellReturnAction;
  __asm {
    test al, al
    je ReturnAction
    cmp ebx, 5
    je ReturnAction
    test ebx, ebx
    jmp [kJumpBack]

  ReturnAction:
    jmp [kReturnAction]
  }
}

bool IsSpecialMover(const yrpp::TechnoTypeClass* type) {
  return type != nullptr &&
         (type->IsSubterranean || type->Teleporter ||
          InlineIsEqualGUID(
              type->Locomotor,
              yrpp::LocomotionClass::CLSIDs::Tunnel.get()) ||
          InlineIsEqualGUID(
              type->Locomotor,
              yrpp::LocomotionClass::CLSIDs::Teleport.get()));
}

}  // namespace

LocalShroud::LocalShroud(hook::MemoryAPI* memory) : memory_(memory) {
  CHECK_NOTNULL(memory_);
}

LocalShroud::~LocalShroud() {
  if (enabled_) {
    RestoreSpecialMovement();
  }
}

bool LocalShroud::SetEnabled(bool enabled, bool game_active) {
  const bool had_render = memory_->HasHook(hook::kHpLocalClearShroud);
  const bool had_interaction =
      memory_->HasHook(hook::kHpLocalShroudInteraction);
  const bool had_force_attack =
      memory_->HasHook(hook::kHpShroudForceAttackAction);
  bool ok = true;

  if (enabled) {
    ok = memory_->HookJump(hook::kHpLocalClearShroud,
                           SkipShroudRendering) &&
         memory_->HookJump(hook::kHpLocalShroudInteraction,
                           AllowShroudedClick) &&
         memory_->HookJump(hook::kHpShroudForceAttackAction,
                           AllowShroudedForceAttack);
    if (!ok) {
      if (!had_render) {
        memory_->RestoreHook(hook::kHpLocalClearShroud);
      }
      if (!had_interaction) {
        memory_->RestoreHook(hook::kHpLocalShroudInteraction);
      }
      if (!had_force_attack) {
        memory_->RestoreHook(hook::kHpShroudForceAttackAction);
      }
    }
  } else {
    const bool render_ok =
        memory_->RestoreHook(hook::kHpLocalClearShroud);
    const bool interaction_ok =
        memory_->RestoreHook(hook::kHpLocalShroudInteraction);
    const bool force_attack_ok =
        memory_->RestoreHook(hook::kHpShroudForceAttackAction);
    ok = render_ok && interaction_ok && force_attack_ok;
    if (!ok) {
      if (had_render) {
        memory_->HookJump(hook::kHpLocalClearShroud,
                          SkipShroudRendering);
      }
      if (had_interaction) {
        memory_->HookJump(hook::kHpLocalShroudInteraction,
                          AllowShroudedClick);
      }
      if (had_force_attack) {
        memory_->HookJump(hook::kHpShroudForceAttackAction,
                          AllowShroudedForceAttack);
      }
    }
  }

  if (!ok) {
    LOG_F(WARNING, "Failed to change combined local shroud hooks");
  }
  enabled_ =
      memory_->HasHook(hook::kHpLocalClearShroud) &&
      memory_->HasHook(hook::kHpLocalShroudInteraction) &&
      memory_->HasHook(hook::kHpShroudForceAttackAction);
  if (enabled_) {
    if (game_active) {
      ApplySpecialMovement();
    }
  } else if (game_active) {
    RestoreSpecialMovement();
  } else {
    movement_originals_.clear();
  }
  if (!enabled_) {
    target_type_ = nullptr;
    target_id_.clear();
    left_button_down_ = false;
  }
  return enabled_;
}

void LocalShroud::Update(bool game_active) {
  if (enabled_ && game_active) {
    ApplySpecialMovement();
  }
}

void LocalShroud::ResetForScenarioIfNeeded() {
  yrpp::ScenarioClass* scenario = yrpp::ScenarioClass::Instance;
  if (scenario == nullptr) {
    return;
  }
  const std::string file(scenario->FileName);
  if (scenario_initialized_ &&
      scenario_unique_id_ == scenario->UniqueID &&
      scenario_file_ == file) {
    return;
  }

  // Scenario-local type objects have already been unloaded or re-read. Never
  // dereference the previous map's pointers while establishing new baselines.
  movement_originals_.clear();
  scenario_file_ = file;
  scenario_unique_id_ = scenario->UniqueID;
  scenario_initialized_ = true;
}

void LocalShroud::ApplySpecialMovement() {
  ResetForScenarioIfNeeded();

  std::unordered_set<yrpp::TechnoTypeClass*> current_types;
  const auto apply_type = [this, &current_types](
                              yrpp::TechnoTypeClass* type) {
    if (!IsSpecialMover(type)) {
      return;
    }
    current_types.insert(type);
    const std::string current_id(type->ID);
    auto [record, inserted] = movement_originals_.try_emplace(
        type, OriginalMovementState{current_id, type->MoveToShroud});
    if (!inserted && record->second.id != current_id) {
      // Scenario-local types may reuse an address after being unloaded.
      record->second =
          OriginalMovementState{current_id, type->MoveToShroud};
    }
    type->MoveToShroud = true;
  };

  for (yrpp::InfantryTypeClass* type :
       *yrpp::InfantryTypeClass::Array) {
    apply_type(type);
  }
  for (yrpp::UnitTypeClass* type : *yrpp::UnitTypeClass::Array) {
    apply_type(type);
  }
  for (yrpp::AircraftTypeClass* type :
       *yrpp::AircraftTypeClass::Array) {
    apply_type(type);
  }
  for (yrpp::BuildingTypeClass* type :
       *yrpp::BuildingTypeClass::Array) {
    apply_type(type);
  }

  for (auto record = movement_originals_.begin();
       record != movement_originals_.end();) {
    if (!current_types.contains(record->first)) {
      record = movement_originals_.erase(record);
    } else {
      ++record;
    }
  }
}

void LocalShroud::RestoreSpecialMovement() {
  const auto restore_type = [this](yrpp::TechnoTypeClass* type) {
    if (type == nullptr) {
      return;
    }
    const auto record = movement_originals_.find(type);
    if (record != movement_originals_.end() &&
        record->second.id == type->ID) {
      type->MoveToShroud = record->second.move_to_shroud;
    }
  };

  for (yrpp::InfantryTypeClass* type :
       *yrpp::InfantryTypeClass::Array) {
    restore_type(type);
  }
  for (yrpp::UnitTypeClass* type : *yrpp::UnitTypeClass::Array) {
    restore_type(type);
  }
  for (yrpp::AircraftTypeClass* type :
       *yrpp::AircraftTypeClass::Array) {
    restore_type(type);
  }
  for (yrpp::BuildingTypeClass* type :
       *yrpp::BuildingTypeClass::Array) {
    restore_type(type);
  }
  movement_originals_.clear();
}

bool LocalShroud::UpdateTarget() {
  const SHORT button_state = GetAsyncKeyState(VK_LBUTTON);
  const bool button_down = (button_state & 0x8000) != 0;
  const bool button_pressed =
      (button_state & 0x0001) != 0 ||
      (button_down && !left_button_down_);
  left_button_down_ = button_down;
  if (!button_pressed || GetForegroundWindow() != yrpp::Game::hWnd) {
    return false;
  }

  POINT cursor{};
  if (!GetCursorPos(&cursor) ||
      !ScreenToClient(yrpp::Game::hWnd, &cursor)) {
    return false;
  }
  const yrpp::RectangleStruct& view = yrpp::DSurface::ViewBounds;
  const yrpp::Point2D mouse{
      static_cast<int>(cursor.x) - view.X,
      static_cast<int>(cursor.y) - view.Y};
  if (mouse.X < 0 || mouse.Y < 0 ||
      mouse.X >= view.Width || mouse.Y >= view.Height) {
    return false;
  }

  yrpp::TechnoTypeClass* picked_type = nullptr;
  int best_distance_squared = INT_MAX;
  for (int i = 0; i < yrpp::TechnoClass::Array->Count; ++i) {
    yrpp::TechnoClass* techno =
        yrpp::TechnoClass::Array->GetItem(i);
    if (techno == nullptr || techno->InLimbo || !techno->IsAlive ||
        techno->Health <= 0) {
      continue;
    }
    yrpp::TechnoTypeClass* type = techno->GetTechnoType();
    if (type == nullptr || !type->Selectable) {
      continue;
    }
    yrpp::CellClass* cell = techno->GetCell();
    if (cell == nullptr || (!cell->IsShrouded() && !cell->IsFogged())) {
      continue;
    }

    const yrpp::CoordStruct coords = techno->GetRenderCoords();
    yrpp::Point2D screen{};
    if (!yrpp::TacticalClass::Instance->CoordsToClient(coords, &screen)) {
      continue;
    }
    const int dx = screen.X - mouse.X;
    const int dy = screen.Y - mouse.Y;
    const int distance_squared = dx * dx + dy * dy;
    const int radius =
        techno->WhatAmI() == yrpp::AbstractType::Building ? 48 : 28;
    if (distance_squared <= radius * radius &&
        distance_squared < best_distance_squared) {
      best_distance_squared = distance_squared;
      picked_type = type;
    }
  }

  target_type_ = picked_type;
  const std::string picked_id =
      picked_type == nullptr ? std::string() : std::string(picked_type->ID);
  if (target_id_ == picked_id) {
    return false;
  }
  target_id_ = picked_id;
  return true;
}

}  // namespace yrtr::backend::features
