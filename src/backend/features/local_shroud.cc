#include "backend/features/local_shroud.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cstring>
#include <string_view>

#include "base/windows_shit.h"
#define EAT_SHIT_FIRST  // prevent linter move windows shit down
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include <objbase.h>
#include "CellClass.h"
#include "DisplayClass.h"
#include "Helpers/VTable.h"
#include "LocomotionClass.h"
#include "ScenarioClass.h"
#include "SuperWeaponTypeClass.h"
#include "Surface.h"
#include "TacticalClass.h"
#include "TechnoClass.h"
#include "TechnoTypeClass.h"
#include "Unsorted.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "backend/hook/hook_point.h"
#include "backend/features/local_movement.h"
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

bool __cdecl LocalMoveResult(const yrpp::TechnoTypeClass* type) {
  using Locomotion = yrpp::LocomotionClass;
  return type && AllowsShroudedMove(type->MoveToShroud, type->IsSubterranean,
      type->Teleporter, type->Locomotor, Locomotion::CLSIDs::Tunnel.get(),
      Locomotion::CLSIDs::Teleport.get());
}

// EAX is the TechnoType from this mouse action. Return the result in the
// saved CL byte (pushad + 24). The caller pops the single cdecl argument.
// Resume at test cl,cl, leaving the native terrain and cell checks intact.
static_assert(offsetof(yrpp::TechnoTypeClass, MoveToShroud) == 0xC8D);
void __declspec(naked) __cdecl AllowSpecialShroudMove() {
  static constexpr uint32_t resume = hook::GetJumpBack(hook::kHpShroudSpecialMove);
  __asm {
    pushad
    push eax
    call LocalMoveResult
    add esp, 4
    mov byte ptr [esp + 018h], al
    popad
    jmp [resume]
  }
}

bool __cdecl LocalClickMoveResult(const yrpp::TechnoTypeClass* type,
                                  uint32_t caller, yrpp::Action action,
                                  uint32_t valid_cell) {
  return type && AllowsShroudedClick(type->MoveToShroud, LocalMoveResult(type),
                                    caller, action == yrpp::Action::Move,
                                    valid_cell != 0);
}

// FootClass's local destination query reserves 0x34 bytes and saves EBX,
// ESI and EDI. The return address, resolved action and valid-cell byte are
// at +40h, +10h and +48h. Read them relative to the pre-pushad frame.
// EAX is the type. Restore every register and leave only the flags of the
// displaced compare with BL for the original JNE. The four cdecl arguments
// are caller-cleaned. Native destination selection and orders run unchanged.
void __declspec(naked) __cdecl CheckSpecialMoveClick() {
  static constexpr uint32_t resume = hook::GetJumpBack(hook::kHpShroudMoveClick);
  __asm {
    pushad
    lea edx, [esp + 020h]
    movzx ecx, byte ptr [edx + 048h]
    push ecx
    push dword ptr [edx + 010h]
    push dword ptr [edx + 040h]
    push eax
    call LocalClickMoveResult
    add esp, 10h
    cmp al, bl
    popad
    jmp [resume]
  }
}

template <typename T>
bool ValidList(const yrpp::DynamicVectorClass<T>& list) {
  return list.IsInitialized && list.Items && list.Count > 0 &&
         list.Count <= list.Capacity && list.Count <= 65536;
}

template <size_t N>
std::string_view BoundedName(const char (&name)[N]) {
  const auto* end = static_cast<const char*>(std::memchr(name, 0, N));
  if (!end) return {};
  return {name, static_cast<size_t>(end - name)};
}

// Only the local Ares tactical/radar resolver calls this adapter. The
// displaced thunk takes ECX=MapClass and one CoordStruct pointer (ret 4).
// Leave its real result intact outside a live power's valid target cell.
// The next Ares call still checks terrain, target, range and inhibitors.
static_assert(offsetof(yrpp::DisplayClass, CurrentSWTypeIndex) == 0x11B8);
static_assert(yrpp::MapClass::MaxCells == 512 * 512);
bool __fastcall SupportShroudQuery(const yrpp::MapClass* map, void*,
                                  const yrpp::CoordStruct* where) {
  if (!map || !where) return true;
  const bool native = map->IsLocationShrouded(*where);
  const bool local = yrpp::Game::IsActive && map == yrpp::MapClass::Instance.get();
  if (!native || !local) return native;
  const int selected = yrpp::DisplayClass::Instance->CurrentSWTypeIndex;
  const auto& powers = *yrpp::SuperWeaponTypeClass::Array;
  const bool active = ValidList(powers) && selected >= 0 &&
                      selected < powers.Count && powers.Items[selected];
  const auto& cells = map->Cells;
  const int index = support::CellIndex(where->X, where->Y, cells.Capacity);
  const auto* cell = index >= 0 && cells.IsInitialized && cells.Items
                         ? cells.Items[index] : nullptr;
  const auto pos = yrpp::CellClass::Coord2Cell(*where);
  const bool valid = cell && cell->MapCoords.X == pos.X &&
                     cell->MapCoords.Y == pos.Y;
  return support::Shrouded(native, local, active,
                           index >= 0 && map->CoordinatesLegal(pos), valid);
}

// Ares is relocated by the loader. Check both UI exports and their shared
// call path before changing either instruction. Keep no match pointers.
uint32_t ResolveSupportModule() {
#ifdef YRTR_INERT_HOOK_TEST
  const uint32_t base = hook::kImageBase;
#else
  const auto dll = GetModuleHandleW(L"Ares.dll");
  if (!dll) return 0;
  const auto base = reinterpret_cast<uint32_t>(dll);
  if (reinterpret_cast<uint32_t>(GetProcAddress(dll, "SuperWeaponTypeClass_GetAction")) !=
          base + hook::kAresSupportAction ||
      reinterpret_cast<uint32_t>(GetProcAddress(dll, "RadarClass_GetMouseAction_CustomSWAction")) !=
          base + hook::kAresSupportRadar) return 0;
#endif
  for (const auto& site : hook::AresSupportContext(base)) {
#ifdef YRTR_INERT_HOOK_TEST
    const auto* bytes = hook::TestImageBytes(site.address, site.size);
#else
    const auto* bytes = reinterpret_cast<const uint8_t*>(site.address);
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(bytes, &info, sizeof(info)) || info.AllocationBase != dll ||
        info.State != MEM_COMMIT || (info.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
        site.address - reinterpret_cast<uint32_t>(info.BaseAddress) + site.size >
            info.RegionSize) return 0;
#endif
    if (std::memcmp(bytes, site.expected, site.size) != 0) return 0;
  }
  return base;
}

}  // namespace

LocalShroud::LocalShroud(hook::MemoryAPI* memory) : memory_(memory) {
  CHECK_NOTNULL(memory_);
}

bool LocalShroud::SetEnabled(bool enabled, bool game_active) {
  if (enabled && !support_base_) {
    support_base_ = ResolveSupportModule();
    if (!support_base_) {
      LOG_F(WARNING, "Ares support targeting context mismatch");
      return enabled_;
    }
  }
  if (!support_base_) return false;
  const auto support_sites = hook::AresSupportChecks(support_base_);
  enum class Method { Jump, Cursor, Query };
  struct Binding {
    hook::HookPoint point;
    void* procedure;
    Method method = Method::Jump;
  };
  const Binding bindings[] = {
      {hook::kHpLocalClearShroud, SkipShroudRendering},
      {hook::kHpLocalShroudInteraction, AllowShroudedClick},
      {hook::kHpShroudForceAttackAction, AllowShroudedForceAttack},
      {hook::kHpShroudSpecialMove, AllowSpecialShroudMove},
      {hook::kHpShroudMoveClick, CheckSpecialMoveClick},
      {support_sites[1], nullptr, Method::Cursor},
      {support_sites[0], SupportShroudQuery, Method::Query}};
  auto change = [&](const Binding& item, bool install) {
    if (!install) return memory_->RestoreHook(item.point);
    if (item.method == Method::Cursor)
      return memory_->HookCode(item.point, hook::kAresSupportCursorVisible);
    if (item.method == Method::Query)
      return memory_->HookCall(item.point, item.procedure);
    return memory_->HookJump(item.point, item.procedure);
  };
  // The query goes in last and comes out first. Undo just this transition,
  // leaving the existing building toggle and hidden-unit controls alone.
  std::array<const Binding*, std::size(bindings)> changed{};
  size_t count = 0;
  for (size_t n = 0; n < std::size(bindings); ++n) {
    const auto& item = bindings[enabled ? n : std::size(bindings) - n - 1];
    if (memory_->HasHook(item.point) == enabled) continue;
    if (!change(item, enabled)) {
      LOG_F(WARNING, "Shroud transition failed at {:08X}", item.point.address);
      while (count) {
        if (!change(*changed[--count], !enabled))
          LOG_F(WARNING, "Failed to roll back shroud transaction");
      }
      break;
    }
    changed[count++] = &item;
  }
  const bool active = std::ranges::all_of(bindings, [&](const Binding& item) {
    return memory_->HasHook(item.point);
  });
  if (active != enabled_)
    LOG_F(INFO, "Local shroud and support targeting active={}", active);
  enabled_ = active;
  if (!enabled_ && !memory_->HasHook(support_sites[0]) &&
      !memory_->HasHook(support_sites[1])) support_base_ = 0;
  Update(game_active);
  return enabled_;
}

void LocalShroud::Update(bool game_active) {
  if (!enabled_ || !game_active || (!target_id_.empty() && !target_type())) {
    target_index_ = -1;
    target_id_.clear();
    scenario_identity_ = 0;
    scenario_file_.clear();
    last_frame_ = 0;
    left_button_down_ = false;
  } else if (!target_id_.empty()) {
    last_frame_ = yrpp::Unsorted::CurrentFrame;
  }
}

yrpp::TechnoTypeClass* LocalShroud::target_type() const {
  if (!enabled_ || target_index_ < 0 || !yrpp::Game::IsActive) return nullptr;
  const auto* scenario = yrpp::ScenarioClass::Instance.get();
  const auto& types = *yrpp::TechnoTypeClass::Array;
  // Object creation advances Scenario::UniqueID. A frame rewind catches a
  // same-map restart even if the engine recycles the scenario address.
  if (!scenario || reinterpret_cast<uintptr_t>(scenario) != scenario_identity_ ||
      yrpp::Unsorted::CurrentFrame < last_frame_ ||
      BoundedName(scenario->FileName) != scenario_file_ ||
      !ValidList(types) || target_index_ >= types.Count) {
    return nullptr;
  }
  auto* type = types.Items[target_index_];
  return type && BoundedName(type->ID) == target_id_ ? type : nullptr;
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

  const auto* scenario = yrpp::ScenarioClass::Instance.get();
  const auto* tactical = yrpp::TacticalClass::Instance.get();
  const auto& objects = *yrpp::TechnoClass::Array;
  const auto& types = *yrpp::TechnoTypeClass::Array;
  if (!scenario || !tactical || !ValidList(objects) || !ValidList(types)) {
    return false;
  }

  int picked_index = -1;
  int best_distance_squared = INT_MAX;
  for (int i = 0; i < objects.Count; ++i) {
    const auto* techno = objects.Items[i];
    if (techno == nullptr || techno->InLimbo || !techno->IsAlive ||
        techno->Health <= 0) {
      continue;
    }
    yrpp::CellClass* cell = techno->GetCell();
    if (cell == nullptr || (!cell->IsShrouded() && !cell->IsFogged())) {
      continue;
    }

    const yrpp::CoordStruct coords = techno->GetRenderCoords();
    yrpp::Point2D screen{};
    if (!tactical->CoordsToClient(coords, &screen)) {
      continue;
    }
    const int dx = screen.X - mouse.X;
    const int dy = screen.Y - mouse.Y;
    const int distance_squared = dx * dx + dy * dy;
    const int radius =
        techno->WhatAmI() == yrpp::AbstractType::Building ? 48 : 28;
    if (distance_squared <= radius * radius &&
        distance_squared < best_distance_squared) {
      const auto* type = techno->GetTechnoType();
      if (!type) continue;
      for (int j = 0; j < types.Count; ++j) {
        if (types.Items[j] != type) continue;
        if (type->Selectable && !BoundedName(type->ID).empty()) {
          best_distance_squared = distance_squared;
          picked_index = j;
        }
        break;
      }
    }
  }

  target_index_ = picked_index;
  scenario_identity_ = reinterpret_cast<uintptr_t>(scenario);
  scenario_file_ = BoundedName(scenario->FileName);
  last_frame_ = yrpp::Unsorted::CurrentFrame;
  const auto picked_id = picked_index < 0 ? std::string_view{}
      : BoundedName(types.Items[picked_index]->ID);
  if (target_id_ == picked_id) return false;
  target_id_ = picked_id;
  return true;
}

}  // namespace yrtr::backend::features
