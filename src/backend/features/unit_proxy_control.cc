#include "backend/features/unit_proxy_control.h"

#include <array>

#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "BuildingClass.h"
#include "HouseClass.h"
#include "MapClass.h"
#include "ObjectClass.h"
#include "SessionClass.h"
#include "TechnoClass.h"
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
  // MouseOverCell/Object and the later click action use the same predicate
  // for both source and target houses. Evaluate those checks from the selected
  // proxy source's perspective without changing CurrentPlayer.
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
  // ObjectClass::Select's original block groups selections by whether their
  // owners are locally controlled, which immediately ejects a second foreign
  // object. We enforce the stricter exact-owner grouping above, then resume
  // after that native block.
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

constexpr std::array<hook::HookPoint, 7> kOtherHooks = {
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
  for (const hook::HookPoint point : kOtherHooks) {
    memory->RestoreHook(point);
  }
  memory->RestoreHook(hook::kHpProxyTargetEventHouse);
  g_command_house_index = kNativeCommandHouse;
}

}  // namespace

UnitProxyControl::UnitProxyControl(hook::MemoryAPI* memory) : memory_(memory) {
  CHECK_NOTNULL(memory_);
}

UnitProxyControl::~UnitProxyControl() {
  if (enabled_ && yrpp::Game::IsActive) {
    yrpp::MapClass::UnselectAll();
  }
}

bool UnitProxyControl::SetEnabled(bool enabled) {
  if (!enabled) {
    if (enabled_ && yrpp::Game::IsActive) {
      yrpp::MapClass::UnselectAll();
    }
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

  if (!ok || !AllInstalled(memory_)) {
    LOG_F(WARNING, "Failed to install unit-proxy control transaction");
    RestoreAll(memory_);
    enabled_ = false;
    return false;
  }
  enabled_ = true;
  LOG_F(INFO,
        "Unit proxy enabled with verified native selection, UnitClass "
        "movement/action and event paths");
  return true;
}

}  // namespace yrtr::backend::features
