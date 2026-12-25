#include "backend/features/garrisoned_building_repair.h"

#include <algorithm>
#include <cstddef>

#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "BuildingClass.h"
#include "HouseClass.h"
#include "HouseTypeClass.h"
#include "InfantryClass.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "backend/hook/hook_point.h"
#include "backend/hook/memory_api.h"
#include "base/logging.h"

namespace yrtr::backend::features {
namespace {

template <class T>
bool Contains(const yrpp::DynamicVectorClass<T*>& list, const T* item) {
  return item && list.IsInitialized && list.Items && list.Count > 0 &&
         list.Count <= list.Capacity && list.Count <= 65536 &&
         std::find(list.Items, list.Items + list.Count, item) != list.Items + list.Count;
}

const yrpp::BuildingClass* LocalGarrison(const yrpp::ObjectClass* object,
                                       const yrpp::HouseClass* current) {
  // ESI can be any hovered object, including a civilian vehicle. Test its
  // class before accessing building-only fields. Occupants can be in limbo.
  if (!object || object->WhatAmI() != yrpp::AbstractType::Building ||
      !Contains(*yrpp::HouseClass::Array, current) || current->IsObserver())
    return nullptr;
  const auto* building = static_cast<const yrpp::BuildingClass*>(object);
  if (!Contains(*yrpp::BuildingClass::Array, building) || !building->IsOnMap ||
      !building->IsAlive || building->InLimbo || building->Health <= 0 ||
      building->IsSinking || building->IsCrashing || building->BeingWarpedOut ||
      building->WarpingOut || building->CurrentMission == yrpp::Mission::Selling ||
      building->CurrentMission == yrpp::Mission::Construction) return nullptr;
  const auto* owner = building->Owner;
  const auto* type = building->Type;
  if (!Contains(*yrpp::HouseClass::Array, owner) ||
      !Contains(*yrpp::HouseTypeClass::Array, owner->Type) ||
      (owner != current && !owner->IsNeutral()) ||
      !Contains(*yrpp::BuildingTypeClass::Array, type) || !type->CanBeOccupied)
    return nullptr;

  const auto& list = building->Occupants;
  if (!list.IsInitialized || !list.Items || list.Count <= 0 ||
      list.Count > list.Capacity || list.Count > type->MaxNumberOccupants)
    return nullptr;
  for (int i = 0; i < list.Count; ++i) {
    const auto* occupant = list.Items[i];
    if (Contains(*yrpp::InfantryClass::Array, occupant) && occupant->IsAlive &&
        occupant->Health > 0 && occupant->Owner == current) return building;
  }
  return nullptr;
}

yrpp::HouseClass* __cdecl ResolveRepairModeHouse(yrpp::ObjectClass* object) {
  if (!object) return nullptr;
  auto* owner = object->GetOwningHouse();
  auto* current = yrpp::HouseClass::CurrentPlayer.get();
  if (owner && owner != current) {
    const auto* building = LocalGarrison(object, current);
    if (building && owner == building->Owner) return current;
  }
  return owner;
}

// At the second site ECX already holds the hovered object. This replaces
// a no-argument thiscall, returns bool in AL and pops no stack arguments.
// Keep native successes and only supplement ClickRepairable=no. The
// underlying Repairable, damage and IsStrange checks remain effective.
bool __fastcall RepairCursor(yrpp::ObjectClass* object) {
  static_assert(offsetof(yrpp::BuildingTypeClass, ClickRepairable) == 0x157A);
  static_assert(offsetof(yrpp::TechnoTypeClass, Repairable) == 0xCCC);
  if (!object) return false;
  if (object->CanBeRepaired()) return true;
  return object->WhatAmI() == yrpp::AbstractType::Building &&
         garrison::OccupiedWrench(static_cast<const yrpp::BuildingClass*>(object),
                                  yrpp::HouseClass::CurrentPlayer.get());
}

void __declspec(naked) __cdecl ReadGarrisonRepairHouse() {
  // ESI is the hovered ObjectClass. Preserve the registers except the
  // original EAX result. The caller removes the cdecl helper argument.
  static constexpr uint32_t kJumpBack =
      hook::GetJumpBack(hook::kHpGarrisonRepairOwner);
  __asm {
    pushad
    push esi
    call ResolveRepairModeHouse
    add esp, 4
    mov dword ptr [esp + 0x1C], eax
    popad
    jmp [kJumpBack]
  }
}

}  // namespace

bool garrison::OccupiedWrench(const yrpp::BuildingClass* building,
                                const yrpp::HouseClass* player) {
  if (!LocalGarrison(building, player)) return false;
  const auto* type = building->Type;
  if (type->ClickRepairable) return building->CanBeRepaired();
  return garrison::OfferWrench({true, type->ClickRepairable, type->Repairable,
      building->IsStrange(), building->Health, type->Strength});
}

GarrisonedBuildingRepair::GarrisonedBuildingRepair(
    hook::MemoryAPI* memory)
    : memory_(memory) {
  CHECK_NOTNULL(memory_);
}

bool GarrisonedBuildingRepair::SetEnabled(bool enabled) {
  struct Binding { hook::HookPoint point; void* procedure; bool call; };
  const Binding sites[] = {
      {hook::kHpGarrisonRepairOwner, ReadGarrisonRepairHouse, false},
      {hook::kHpGarrisonRepairCursor, RepairCursor, true}};
  auto change = [&](const Binding& site, bool install) {
    if (!install) return memory_->RestoreHook(site.point);
    return site.call ? memory_->HookCall(site.point, site.procedure)
                     : memory_->HookJump(site.point, site.procedure);
  };
  const auto& first = sites[enabled ? 0 : 1];
  const auto& second = sites[enabled ? 1 : 0];
  const bool changed = memory_->HasHook(first.point) != enabled;
  if (changed && !change(first, enabled)) {
    LOG_F(WARNING, "Failed to change garrison repair at {:08X}", first.point.address);
  } else if (memory_->HasHook(second.point) != enabled && !change(second, enabled)) {
    LOG_F(WARNING, "Failed to change garrison repair at {:08X}", second.point.address);
    if (changed && !change(first, !enabled))
      LOG_F(WARNING, "Failed to roll back garrison repair");
  }
  enabled_ = memory_->HasHook(first.point) && memory_->HasHook(second.point);
  return enabled_;
}

}  // namespace yrtr::backend::features
