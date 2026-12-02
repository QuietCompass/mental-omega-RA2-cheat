#include "backend/features/garrisoned_building_repair.h"

#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "BuildingClass.h"
#include "HouseClass.h"
#include "InfantryClass.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "backend/hook/hook_point.h"
#include "backend/hook/memory_api.h"
#include "base/logging.h"

namespace yrtr::backend::features {
namespace {

yrpp::HouseClass* __cdecl ResolveRepairModeHouse(
    yrpp::BuildingClass* building) {
  if (building == nullptr) {
    return nullptr;
  }

  yrpp::HouseClass* const owner = building->Owner;
  yrpp::HouseClass* const current = yrpp::HouseClass::CurrentPlayer;
  if (owner == nullptr || owner->Type == nullptr || !owner->IsNeutral() ||
      current == nullptr || owner == current) {
    return owner;
  }

  for (int index = 0; index < building->Occupants.Count; ++index) {
    const yrpp::InfantryClass* const occupant =
        building->Occupants.GetItem(index);
    if (occupant != nullptr && occupant->Owner == current) {
      return current;
    }
  }
  return owner;
}

void __declspec(naked) __cdecl ReadGarrisonRepairHouse() {
  // DisplayClass::DecideAction has the hovered BuildingClass in ESI. The
  // overwritten virtual GetOwningHouse call supplies EAX to the immediately
  // following native CurrentPlayer-control check. Substitute only that return
  // value; no game object or HouseClass field is written.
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

GarrisonedBuildingRepair::GarrisonedBuildingRepair(
    hook::MemoryAPI* memory)
    : memory_(memory) {
  CHECK_NOTNULL(memory_);
}

bool GarrisonedBuildingRepair::SetEnabled(bool enabled) {
  const bool ok =
      enabled
          ? memory_->HookJump(
                hook::kHpGarrisonRepairOwner, ReadGarrisonRepairHouse)
          : memory_->RestoreHook(hook::kHpGarrisonRepairOwner);
  if (!ok) {
    LOG_F(WARNING, "Failed to change garrisoned-building repair hook");
  }
  enabled_ = memory_->HasHook(hook::kHpGarrisonRepairOwner);
  return enabled_;
}

}  // namespace yrtr::backend::features
