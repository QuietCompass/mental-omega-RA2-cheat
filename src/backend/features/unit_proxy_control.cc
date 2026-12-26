#include "backend/features/unit_proxy_control.h"

#include <algorithm>
#include <array>

#include "backend/features/battlefield_pick.h"
#include "backend/features/proxy_cursor.h"

#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "BuildingClass.h"
#include "HouseClass.h"
#include "HouseTypeClass.h"
#include "InputManagerClass.h"
#include "MapClass.h"
#include "ObjectClass.h"
#include "SessionClass.h"
#include "TechnoClass.h"
#include "UnitClass.h"
#include "Unsorted.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "backend/hook/hook_point.h"
#include "backend/hook/memory_api.h"
#include "base/logging.h"

namespace yrtr::backend::features {
namespace {

constexpr int kNativeCommandHouse = -1;
int g_command_house_index = kNativeCommandHouse;

bool IsHouseInCurrentArray(const yrpp::HouseClass* house) {
  if (house == nullptr || yrpp::HouseClass::Array == nullptr) {
    return false;
  }
  for (int index = 0; index < yrpp::HouseClass::Array->Count; ++index) {
    if (yrpp::HouseClass::Array->GetItem(index) == house) {
      return house->ArrayIndex == index;
    }
  }
  return false;
}

yrpp::TechnoClass* AsTechno(yrpp::ObjectClass* object) {
  if (object == nullptr ||
      (object->AbstractFlags & yrpp::AbstractFlags::Techno) ==
          yrpp::AbstractFlags::None) {
    return nullptr;
  }
  return static_cast<yrpp::TechnoClass*>(object);
}

const yrpp::TechnoClass* AsTechno(const yrpp::ObjectClass* object) {
  return AsTechno(const_cast<yrpp::ObjectClass*>(object));
}

bool IsSupportedProxyObject(const yrpp::TechnoClass* techno) {
  if (techno == nullptr || techno->InLimbo || !techno->IsAlive ||
      !techno->IsOnMap || techno->Health <= 0 ||
      !IsHouseInCurrentArray(techno->Owner)) {
    return false;
  }
  if ((techno->AbstractFlags & yrpp::AbstractFlags::Foot) !=
      yrpp::AbstractFlags::None) {
    return true;
  }
  return techno->WhatAmI() == yrpp::AbstractType::Building && techno->IsArmed();
}

const yrpp::HouseClass* SelectedGroupOwner() {
  for (int index = 0; index < yrpp::ObjectClass::CurrentObjects->Count;
       ++index) {
    const yrpp::TechnoClass* const selected =
        AsTechno(yrpp::ObjectClass::CurrentObjects->GetItem(index));
    if (selected != nullptr && IsHouseInCurrentArray(selected->Owner)) {
      return selected->Owner;
    }
  }
  return nullptr;
}

bool IsProxySource(const yrpp::TechnoClass* source) {
  if (!IsSupportedProxyObject(source) || !source->IsSelected ||
      source->Owner->IsControlledByCurrentPlayer()) {
    return false;
  }
  return SelectedGroupOwner() == source->Owner;
}

bool EnemyComputer(const yrpp::HouseClass* house) {
  const auto* player = yrpp::HouseClass::CurrentPlayer.get();
  if (!player || !house || house == player || !IsHouseInCurrentArray(player) ||
      !IsHouseInCurrentArray(house) || player->IsObserver() || player->Defeated ||
      player->IsGameOver || house->IsHumanPlayer || house->IsInPlayerControl ||
      house->LostConnection || house->IsResigner || house->IsGameOver ||
      house->Defeated || house->IsObserver() || !house->Type ||
      !std::ranges::contains(movement::Live(*yrpp::HouseTypeClass::Array), house->Type))
    return false;
  return !house->IsNeutral() && !player->IsAlliedWith(house) && !house->IsAlliedWith(player);
}

struct CursorTrace {
  int count = 0, remaining = 16;
  bool object = false;
  yrpp::Action original = yrpp::Action::None;
  proxy::GroupResult result{};
};
CursorTrace cursor_trace;

struct InfantryTrace {
  size_t count = 0;
  int remaining = 16;
  yrpp::Action leader = yrpp::Action::None, resolved = yrpp::Action::None;
};
InfantryTrace infantry_trace;
proxy::VehicleTrace vehicle_trace;
uint32_t local_epoch = 0, original_house = 0;

bool OriginalPlayer() {
  const auto* player = yrpp::HouseClass::CurrentPlayer.get();
  return local_epoch && original_house && IsHouseInCurrentArray(player) &&
         player->UniqueID == original_house && !player->IsObserver() &&
         !player->Defeated && !player->IsGameOver;
}

void TraceSingleVehicle(const yrpp::ObjectClass* leader, yrpp::Action action, bool fog) {
  if (!vehicle_trace.remaining || !yrpp::Game::IsActive) return;
  const auto selected = movement::Live(yrpp::ObjectClass::CurrentObjects.get());
  if (selected.size() != 1 || selected.front() != leader || !leader->IsSelected ||
      leader->WhatAmI() != yrpp::AbstractType::Unit || !OriginalPlayer()) return;
  const auto* u = static_cast<const yrpp::UnitClass*>(leader);
  if (!IsSupportedProxyObject(u)) return;
  proxy::VehicleState sample;
  sample.controlled = u->Owner->IsControlledByCurrentPlayer();
  if (!sample.controlled) {
    if (vehicle_trace.Record(sample))
      LOG_F(INFO, "Single vehicle: native_control=false");
    return;
  }
  sample.action = action;
  sample.disabled = u->Deactivated;
  sample.immobilized = u->IsImmobilized;
  sample.deployed = u->Deployed || u->Deploying || u->Undeploying;
  sample.fog = fog;
  sample.plain = battlefield::PlainMap();
  const auto* input = yrpp::InputManagerClass::Instance.get();
  sample.forced = input && (input->IsForceSelectKeyPressed() ||
      input->IsForceFireKeyPressed() || input->IsForceMoveKeyPressed());
  if (!vehicle_trace.Record(sample)) return;
  LOG_F(INFO, "Single vehicle: native_control=true action={} disabled={} immobilized={} "
              "deployed={} fog_check={} plain={} forced={}",
        static_cast<unsigned>(action), sample.disabled, sample.immobilized,
        sample.deployed, sample.fog, sample.plain, sample.forced);
}

void TraceCursor(int count, bool object, yrpp::Action original, proxy::GroupResult result) {
  auto& last = cursor_trace;
  if (last.remaining <= 0 || (last.count == count && last.object == object &&
      last.original == original && last.result.action == result.action &&
      last.result.checked == result.checked && last.result.complete == result.complete)) return;
  last = {count, last.remaining - 1, object, original, result};
  LOG_F(INFO, "Proxy cursor: selected={} object={} original={} resolved={} others={} valid={}",
        count, object, static_cast<unsigned>(original), static_cast<unsigned>(result.action),
        result.checked, result.complete);
}

template<class Query>
yrpp::Action GroupCursor(const yrpp::ObjectClass* leader, yrpp::Action original,
                         const yrpp::ObjectClass* target, const yrpp::CellStruct* cell,
                         bool ignore_force, Query query) {
  if (ignore_force || !proxy::NeedsGroup(original)) return original;
  const auto selected = movement::Live(yrpp::ObjectClass::CurrentObjects.get());
  if (selected.size() < 2 || !battlefield::PlainMap()) return original;
  const auto* first = AsTechno(leader);
  if (!first || !IsHouseInCurrentArray(first->Owner)) return original;
  const bool native_move = proxy::NativeGroundGroup(
      !target && cell, OriginalPlayer(), first->Owner->IsControlledByCurrentPlayer());
  if (!native_move && !EnemyComputer(first->Owner)) return original;
  const auto* input = yrpp::InputManagerClass::Instance.get();
  if (!input || input->IsForceSelectKeyPressed() || input->IsForceFireKeyPressed() ||
      input->IsForceMoveKeyPressed()) return original;
  const auto units = movement::Live(*yrpp::TechnoClass::Array);
  if (target) {
    const auto it = std::ranges::find(units, target);
    if (it == units.end() || !(*it)->IsAlive || !(*it)->IsOnMap || (*it)->InLimbo ||
        (*it)->Health <= 0) return original;
  } else if (!cell || !movement::Lookup({cell->X, cell->Y})) {
    return original;
  }
  auto eligible = [&](const yrpp::ObjectClass* member) {
    const auto it = std::ranges::find(units, member);
    if (it == units.end()) return false;
    const auto* u = *it;
    return u->Owner == first->Owner && u->IsSelected && u->IsOnMap && u->IsAlive &&
           u->Health > 0 && !u->InLimbo && !u->IsSinking && !u->IsCrashing &&
           (u->AbstractFlags & yrpp::AbstractFlags::Foot) != yrpp::AbstractFlags::None;
  };
  const auto result = proxy::Resolve(original, target != nullptr, leader, selected,
                                     eligible, query, native_move);
  TraceCursor(static_cast<int>(selected.size()), target != nullptr, original, result);
  return result.action;
}

yrpp::Action __fastcall GroupCell(const yrpp::ObjectClass* leader, void*,
                                   const yrpp::CellStruct* cell, bool fog, bool ignore_force) {
  if (!leader || !cell) return yrpp::Action::None;
  auto query = [&](const yrpp::ObjectClass* u) {
    return u->MouseOverCell(cell, fog, ignore_force);
  };
  const auto action = query(leader);
  TraceSingleVehicle(leader, action, fog);
  const auto resolved = GroupCursor(leader, action, nullptr, cell, ignore_force, query);
  auto& last = infantry_trace;
  if (last.remaining > 0 && leader->WhatAmI() == yrpp::AbstractType::Infantry) {
    const auto count = movement::Live(yrpp::ObjectClass::CurrentObjects.get()).size();
    if ((last.count != count || last.leader != action || last.resolved != resolved) &&
        IsProxySource(AsTechno(leader))) {
      last = {count, last.remaining - 1, action, resolved};
      LOG_F(INFO, "Proxy infantry cell: selected={} leader={} resolved={}",
            count, static_cast<unsigned>(action), static_cast<unsigned>(resolved));
    }
  }
  return resolved;
}

yrpp::Action __fastcall GroupObject(const yrpp::ObjectClass* leader, void*,
                                     const yrpp::ObjectClass* target, bool ignore_force) {
  if (!leader || !target) return yrpp::Action::None;
  auto query = [&](const yrpp::ObjectClass* u) {
    return u->MouseOverObject(target, ignore_force);
  };
  return GroupCursor(leader, query(leader), target, nullptr, ignore_force, query);
}

void __declspec(naked) __cdecl QueryGroupCell() {
  __asm {
    mov ecx, eax
    jmp GroupCell
  }
}

void __declspec(naked) __cdecl QueryGroupObject() {
  __asm {
    mov ecx, eax
    jmp GroupObject
  }
}

bool __cdecl SelectionHouseIsLocallyControllable(
    const yrpp::TechnoClass* candidate, const yrpp::HouseClass* queried_house) {
  if (queried_house == nullptr) {
    return false;
  }
  if (queried_house->IsControlledByCurrentPlayer()) {
    return true;
  }
  return IsSupportedProxyObject(candidate) &&
         candidate->Owner == queried_house &&
         (SelectedGroupOwner() == nullptr ||
          SelectedGroupOwner() == queried_house);
}

bool __cdecl SelectedHouseIsLocallyControllable(
    const yrpp::HouseClass* queried_house) {
  if (queried_house == nullptr) {
    return false;
  }
  if (queried_house->IsControlledByCurrentPlayer()) {
    return true;
  }
  const yrpp::HouseClass* const selected_owner = SelectedGroupOwner();
  if (selected_owner != queried_house) {
    return false;
  }
  for (int index = 0; index < yrpp::ObjectClass::CurrentObjects->Count;
       ++index) {
    const yrpp::TechnoClass* const selected =
        AsTechno(yrpp::ObjectClass::CurrentObjects->GetItem(index));
    if (selected != nullptr && selected->Owner == queried_house &&
        IsSupportedProxyObject(selected)) {
      return true;
    }
  }
  return false;
}

bool __cdecl SourceHouseIsLocallyControllable(
    const yrpp::TechnoClass* source, const yrpp::HouseClass* queried_house) {
  if (queried_house == nullptr) {
    return false;
  }
  if (!IsProxySource(source)) {
    return queried_house->IsControlledByCurrentPlayer();
  }
  return queried_house == source->Owner;
}

yrpp::HouseClass* __cdecl CommandHouseForSource(
    const yrpp::TechnoClass* source) {
  if (IsProxySource(source)) {
    return source->Owner;
  }
  return yrpp::HouseClass::CurrentPlayer;
}

int __cdecl CommandHouseIndexForSource(const yrpp::TechnoClass* source) {
  yrpp::HouseClass* const house = CommandHouseForSource(source);
  return IsHouseInCurrentArray(house) ? house->ArrayIndex : kNativeCommandHouse;
}

void __cdecl PrepareSelectionGroup(yrpp::ObjectClass* candidate) {
  const yrpp::TechnoClass* const incoming = AsTechno(candidate);
  const yrpp::HouseClass* const incoming_owner =
      incoming != nullptr && IsHouseInCurrentArray(incoming->Owner)
          ? incoming->Owner
          : nullptr;
  const yrpp::HouseClass* const selected_owner = SelectedGroupOwner();
  if (selected_owner != nullptr && selected_owner != incoming_owner) {
    yrpp::MapClass::UnselectAll();
  }
}

bool __fastcall FilterSameTypeSelection(const yrpp::TechnoClass* candidate) {
  if (!IsSupportedProxyObject(candidate)) {
    return candidate != nullptr && candidate->IsOnMap &&
           candidate->Owner != nullptr &&
           candidate->Owner->IsControlledByCurrentPlayer();
  }
  const yrpp::HouseClass* const selected_owner = SelectedGroupOwner();
  return candidate->Owner->IsControlledByCurrentPlayer() ||
         selected_owner == candidate->Owner;
}

void __declspec(naked) __cdecl CheckSelectionCandidateHouse() {
  __asm {
    push ecx
    push esi
    call SelectionHouseIsLocallyControllable
    add esp, 8
    ret
  }
}

void __declspec(naked) __cdecl CheckSelectedGroupHouse() {
  __asm {
    push ecx
    call SelectedHouseIsLocallyControllable
    add esp, 4
    ret
  }
}

bool __fastcall InfantryCellHouse(const yrpp::HouseClass* house,
                                  const yrpp::TechnoClass* source) {
  return proxy::InfantryCellControl(house, source, IsProxySource, EnemyComputer);
}

void __declspec(naked) __cdecl CheckInfantryCellHouse() {
  __asm {
    mov edx, edi
    jmp InfantryCellHouse
  }
}

void __declspec(naked) __cdecl CheckSourceHouse() {
  __asm {
    push ecx
    push esi
    call SourceHouseIsLocallyControllable
    add esp, 8
    ret
  }
}

void __declspec(naked) __cdecl SelectWithinOneHouse() {
  static constexpr uint32_t kJumpBack = 0x005F45FD;
  __asm {
    pushad
    push esi
    call PrepareSelectionGroup
    add esp, 4
    popad
    jmp [kJumpBack]
  }
}

void __declspec(naked) __cdecl ReadProxySourceHouse() {
  static constexpr uint32_t kJumpBack =
      hook::GetJumpBack(hook::kHpProxyActionHousePointer);
  __asm {
    pushad
    push esi
    call CommandHouseForSource
    add esp, 4
    mov dword ptr [esp + 0x18], eax
    popad
    jmp [kJumpBack]
  }
}

void __declspec(naked) __cdecl ReadProxySourceHouseForPlanning() {
  static constexpr uint32_t kJumpBack =
      hook::GetJumpBack(hook::kHpProxyPlanningHousePointer);
  __asm {
    pushad
    push esi
    call CommandHouseForSource
    add esp, 4
    mov dword ptr [esp + 0x18], eax
    popad
    jmp [kJumpBack]
  }
}

void __declspec(naked) __cdecl QueueProxyMegaMission() {
  static constexpr uint32_t kJumpBack =
      hook::GetJumpBack(hook::kHpProxyMegaMissionCall);
  __asm {
    pushad
    push esi
    call CommandHouseIndexForSource
    add esp, 4
    mov [g_command_house_index], eax
    popad

    mov edx, ebx
    mov eax, 0x00646E90
    call eax
    mov dword ptr [g_command_house_index], -1
    jmp [kJumpBack]
  }
}

void __declspec(naked) __cdecl ReadPreparedMegaMissionHouse() {
  static constexpr uint32_t kJumpBack =
      hook::GetJumpBack(hook::kHpProxyMegaMissionHouse);
  __asm {
    mov ecx, [g_command_house_index]
    cmp ecx, kNativeCommandHouse
    jne done
    mov eax, dword ptr ds:[0x00A83D4C]
    mov ecx, dword ptr [eax + 0x30]
  done:
    jmp [kJumpBack]
  }
}

void __declspec(naked) __cdecl ReadDirectMegaMissionHouse() {
  static constexpr uint32_t kJumpBack =
      hook::GetJumpBack(hook::kHpProxyDirectMegaMissionHouse);
  __asm {
    pushad
    push esi
    call CommandHouseIndexForSource
    add esp, 4
    mov dword ptr [esp + 0x14], eax
    popad
    jmp [kJumpBack]
  }
}

void __declspec(naked) __cdecl ReadTargetEventHouse() {
  static constexpr uint32_t kJumpBack =
      hook::GetJumpBack(hook::kHpProxyTargetEventHouse);
  __asm {
    mov eax, dword ptr [esp + 8]
    pushad
    push eax
    call CommandHouseForSource
    add esp, 4
    mov dword ptr [esp + 0x14], eax
    popad
    jmp [kJumpBack]
  }
}

constexpr std::array<hook::HookPoint, 7> kSelectionHouseHooks = {
    hook::kHpProxySelectedGroupHouse,
    hook::kHpProxyClickCandidateHouse,
    hook::kHpProxyEligibilityCandidateHouse,
    hook::kHpProxyCursorCandidateHouse,
    hook::kHpProxyModeCandidateHouse,
    hook::kHpProxyRectangleCandidateHouse,
    hook::kHpProxySameTypeSelectedHouse,
};

constexpr std::array<hook::HookPoint, 12> kActionHouseHooks = {
    hook::kHpProxyActionHouse01, hook::kHpProxyActionHouse02,
    hook::kHpProxyActionHouse03, hook::kHpProxyActionHouse04,
    hook::kHpProxyActionHouse05, hook::kHpProxyActionHouse06,
    hook::kHpProxyActionHouse07, hook::kHpProxyActionHouse08,
    hook::kHpProxyActionHouse09, hook::kHpProxyActionHouse10,
    hook::kHpProxyActionHouse11, hook::kHpProxyActionHouse12,
};

constexpr std::array<hook::HookPoint, 10> kUnitActionHouseHooks = {
    hook::kHpProxyUnitObjectActionHouse01,
    hook::kHpProxyUnitObjectActionHouse02,
    hook::kHpProxyUnitObjectActionHouse03,
    hook::kHpProxyUnitObjectActionHouse04,
    hook::kHpProxyUnitObjectActionHouse05,
    hook::kHpProxyUnitObjectActionHouse06,
    hook::kHpProxyUnitObjectActionHouse07,
    hook::kHpProxyUnitCellActionHouse01,
    hook::kHpProxyUnitCellActionHouse02,
    hook::kHpProxyUnitCellActionHouse03,
};

constexpr std::array kInfantryCellHooks = {
    hook::kHpProxyInfantryCellEntry,
    hook::kHpProxyInfantryCellWeapon,
    hook::kHpProxyInfantryCellDeployed,
};

constexpr std::array<hook::HookPoint, 9> kOtherHooks = {
    hook::kHpProxyObjectCursor,           hook::kHpProxyCellCursor,
    hook::kHpProxySelectionGroup,         hook::kHpProxySameTypeFilter,
    hook::kHpProxyActionHousePointer,     hook::kHpProxyPlanningHousePointer,
    hook::kHpProxyMegaMissionCall,        hook::kHpProxyMegaMissionHouse,
    hook::kHpProxyDirectMegaMissionHouse,
};

bool AllInstalled(hook::MemoryAPI* memory) {
  for (const hook::HookPoint point : kSelectionHouseHooks) {
    if (!memory->HasHook(point)) {
      return false;
    }
  }
  for (const hook::HookPoint point : kActionHouseHooks) {
    if (!memory->HasHook(point)) {
      return false;
    }
  }
  for (const hook::HookPoint point : kUnitActionHouseHooks) {
    if (!memory->HasHook(point)) {
      return false;
    }
  }
  for (const hook::HookPoint point : kInfantryCellHooks) {
    if (!memory->HasHook(point)) return false;
  }
  for (const hook::HookPoint point : kOtherHooks) {
    if (!memory->HasHook(point)) {
      return false;
    }
  }
  return memory->HasHook(hook::kHpProxyTargetEventHouse);
}

void RestoreAll(hook::MemoryAPI* memory) {
  for (const hook::HookPoint point : kSelectionHouseHooks) {
    memory->RestoreHook(point);
  }
  for (const hook::HookPoint point : kActionHouseHooks) {
    memory->RestoreHook(point);
  }
  for (const hook::HookPoint point : kUnitActionHouseHooks) {
    memory->RestoreHook(point);
  }
  for (const hook::HookPoint point : kInfantryCellHooks) {
    memory->RestoreHook(point);
  }
  for (const hook::HookPoint point : kOtherHooks) {
    memory->RestoreHook(point);
  }
  memory->RestoreHook(hook::kHpProxyTargetEventHouse);
  g_command_house_index = kNativeCommandHouse;
  cursor_trace = {};
  infantry_trace = {};
  vehicle_trace = {};
}

}

UnitProxyControl::UnitProxyControl(hook::MemoryAPI* memory) : memory_(memory) {
  CHECK_NOTNULL(memory_);
}

UnitProxyControl::~UnitProxyControl() {
#ifndef YRTR_INERT_HOOK_TEST
  if (enabled_ && yrpp::Game::IsActive) {
    yrpp::MapClass::UnselectAll();
  }
#endif
}

void UnitProxyControl::ObserveSession(uint32_t epoch, uint32_t owner) {
  if (local_epoch == epoch && original_house == owner) return;
  local_epoch = epoch;
  original_house = owner;
  cursor_trace = {};
  infantry_trace = {};
  vehicle_trace = {};
}

bool UnitProxyControl::IsSelectedEnemy(const yrpp::TechnoClass* unit, uint32_t epoch) {
  if (!epoch || epoch != local_epoch || !yrpp::Game::IsActive ||
      !yrpp::SessionClass::IsSingleplayer() || !unit || !unit->IsSelected) return false;
  const auto selected = movement::Live(yrpp::ObjectClass::CurrentObjects.get());
  if (!std::ranges::contains(selected, unit) ||
      !std::ranges::contains(movement::Live(*yrpp::TechnoClass::Array), unit) ||
      movement::Live(*yrpp::HouseClass::Array).empty() || !EnemyComputer(unit->Owner) ||
      unit->Owner->UniqueID == original_house || !IsProxySource(unit)) return false;
  return std::ranges::all_of(selected, [&](const auto* entry) {
    const auto* member = AsTechno(entry);
    return member && member->IsSelected && member->Owner == unit->Owner;
  });
}

bool UnitProxyControl::SetEnabled(bool enabled) {
  if (!enabled) {
#ifndef YRTR_INERT_HOOK_TEST
    if (enabled_ && yrpp::Game::IsActive) {
      yrpp::MapClass::UnselectAll();
    }
#endif
    RestoreAll(memory_);
    enabled_ = false;
    return false;
  }

  bool ok = true;
  ok &= memory_->HookCall(hook::kHpProxySelectedGroupHouse,
                          CheckSelectedGroupHouse);
  for (size_t index = 1; index < kSelectionHouseHooks.size(); ++index) {
    ok &= memory_->HookCall(kSelectionHouseHooks[index],
                            CheckSelectionCandidateHouse);
  }
  ok &= memory_->HookJump(hook::kHpProxySelectionGroup, SelectWithinOneHouse);
  ok &= memory_->HookJump(hook::kHpProxySameTypeFilter,
                          reinterpret_cast<void*>(FilterSameTypeSelection));
  for (const hook::HookPoint point : kActionHouseHooks) {
    ok &= memory_->HookCall(point, CheckSourceHouse);
  }
  for (const hook::HookPoint point : kUnitActionHouseHooks) {
    ok &= memory_->HookCall(point, CheckSourceHouse);
  }
  for (const hook::HookPoint point : kInfantryCellHooks) {
    ok &= memory_->HookCall(point, CheckInfantryCellHouse);
  }
  ok &=
      memory_->HookJump(hook::kHpProxyActionHousePointer, ReadProxySourceHouse);
  ok &= memory_->HookJump(hook::kHpProxyPlanningHousePointer,
                          ReadProxySourceHouseForPlanning);
  ok &= memory_->HookJump(hook::kHpProxyMegaMissionCall, QueueProxyMegaMission);
  ok &= memory_->HookJump(hook::kHpProxyMegaMissionHouse,
                          ReadPreparedMegaMissionHouse);
  ok &= memory_->HookJump(hook::kHpProxyDirectMegaMissionHouse,
                          ReadDirectMegaMissionHouse);
  ok &= memory_->HookJump(hook::kHpProxyTargetEventHouse, ReadTargetEventHouse);

  ok &= memory_->HookCall(hook::kHpProxyObjectCursor, QueryGroupObject);
  ok &= memory_->HookCall(hook::kHpProxyCellCursor, QueryGroupCell);

  if (!ok || !AllInstalled(memory_)) {
    LOG_F(WARNING, "Failed to install unit-proxy control transaction");
    RestoreAll(memory_);
    enabled_ = false;
    return false;
  }
  enabled_ = true;
  LOG_F(INFO,
        "Unit proxy enabled with verified native selection, InfantryClass cell, UnitClass "
        "movement/action and event paths");
  return true;
}

}
