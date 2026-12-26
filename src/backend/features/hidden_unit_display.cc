#include "backend/features/hidden_unit_display.h"

#include <algorithm>
#include <array>

#include "backend/features/live_index.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "BuildingClass.h"
#include "HouseClass.h"
#include "InfantryClass.h"
#include "ObjectClass.h"
#include "ObjectTypeClass.h"
#include "TechnoClass.h"
#include "UnitClass.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "backend/hook/hook_point.h"
#include "backend/hook/memory_api.h"
#include "base/logging.h"

namespace yrtr::backend::features {
namespace {

template <typename T>
bool ValidList(const yrpp::DynamicVectorClass<T>& list) {
  return list.IsInitialized && list.Items && list.Count > 0 &&
         list.Count <= list.Capacity && list.Count <= 65536;
}

template <typename T>
bool IsCurrentType(const T* type) {
  return LiveContains(*T::Array, type);
}

bool CanSupplement(const yrpp::TechnoClass* techno) {
  return techno && techno->IsAlive && techno->Health > 0 &&
         !techno->InLimbo && !techno->IsSinking && !techno->IsCrashing &&
         LiveContains(*yrpp::HouseClass::Array, techno->Owner);
}

bool __cdecl ShouldDrawHiddenTechno(const yrpp::ObjectClass* object) {
  if (object == nullptr ||
      (object->AbstractFlags & yrpp::AbstractFlags::Techno) ==
          yrpp::AbstractFlags::None) {
    return false;
  }

  const auto* techno = static_cast<const yrpp::TechnoClass*>(object);
  return techno->CloakState != yrpp::CloakState::Uncloaked ||
         techno->InWhichLayer() == yrpp::Layer::Underground;
}

void __cdecl DrawUndergroundUnitsLocally() {
  const auto& units = *yrpp::TechnoClass::Array;
  if (!ValidList(units)) return;
  auto* const bounds =
      reinterpret_cast<yrpp::RectangleStruct*>(hook::kTacticalRenderBounds);
  const int count = units.Count;
  for (int index = 0; index < count && index < units.Count; ++index) {
    const auto* techno = units.Items[index];
    if (!techno || techno->IsOnMap || !CanSupplement(techno) ||
        techno->WhatAmI() != yrpp::AbstractType::Unit ||
        !IsCurrentType(static_cast<const yrpp::UnitClass*>(techno)->Type) ||
        techno->InWhichLayer() != yrpp::Layer::Underground) {
      continue;
    }
    techno->DrawIfVisible(bounds, true, 0);
  }
}

static const yrpp::TechnoClass* volatile supplemental_shape = nullptr;

void DrawOneShape(const yrpp::TechnoClass* body, yrpp::RectangleStruct* bounds) {
  const auto* outer = supplemental_shape;
  supplemental_shape = body;
  body->DrawIfVisible(bounds, true, 0);
  supplemental_shape = outer;
}

void __declspec(naked) __cdecl DrawHiddenShapeLocally() {
  static constexpr uint32_t kJumpBack =
      hook::GetJumpBack(hook::kHpInfantryShapeVisual);
  __asm {
    cmp eax, 5
    jne ResumeShape
    cmp esi, dword ptr [supplemental_shape]
    jne ResumeShape
    xor eax, eax
  ResumeShape:
    mov ecx, dword ptr [esp + 094h]
    jmp [kJumpBack]
  }
}

void __cdecl DrawHiddenInfantryLocally() {
  const auto& infantry_list = *yrpp::InfantryClass::Array;
  if (!ValidList(infantry_list)) return;
  auto* const bounds =
      reinterpret_cast<yrpp::RectangleStruct*>(hook::kTacticalRenderBounds);
  const int count = infantry_list.Count;
  for (int index = 0; index < count && index < infantry_list.Count; ++index) {
    const auto* infantry = infantry_list.Items[index];
    if (!infantry || !infantry->IsOnMap || !CanSupplement(infantry) ||
        infantry->WhatAmI() != yrpp::AbstractType::Infantry ||
        !IsCurrentType(infantry->Type) ||
        infantry->VisualCharacter(VARIANT_FALSE, nullptr) !=
            yrpp::VisualType::Hidden) {
      continue;
    }
    DrawOneShape(infantry, bounds);
  }
}

void __cdecl DrawHiddenDeploymentsLocally() {
  const auto& buildings = *yrpp::BuildingClass::Array;
  if (!ValidList(buildings)) return;
  auto* const bounds =
      reinterpret_cast<yrpp::RectangleStruct*>(hook::kTacticalRenderBounds);
  const int count = buildings.Count;
  for (int i = 0; i < count && i < buildings.Count; ++i) {
    const auto* b = buildings.Items[i];
    if (hidden::IsHiddenDeployment(b)) DrawOneShape(b, bounds);
  }
}

void __cdecl DrawHiddenUnitShapesLocally() {
  const auto& units = *yrpp::UnitClass::Array;
  if (!ValidList(units)) return;
  auto* const bounds =
      reinterpret_cast<yrpp::RectangleStruct*>(hook::kTacticalRenderBounds);
  const int count = units.Count;
  for (int i = 0; i < count && i < units.Count; ++i) {
    const auto* u = units.Items[i];
    if (!u || !u->IsOnMap || u->CloakState != yrpp::CloakState::Cloaked ||
        !CanSupplement(u) ||
        u->WhatAmI() != yrpp::AbstractType::Unit || !IsCurrentType(u->Type)) continue;
    if (hidden::SupplementUnitShape(u->Transporter != nullptr,
          u->BeingWarpedOut || u->WarpingOut, u->Type->Voxel, [&] {
            return u->VisualCharacter(VARIANT_FALSE, nullptr) == yrpp::VisualType::Hidden;
          })) DrawOneShape(u, bounds);
  }
}

void __declspec(naked) __cdecl DrawHiddenTechnoLocally() {
  static constexpr uint32_t kJumpBack =
      hook::GetJumpBack(hook::kHpHiddenUnitDisplay);
  __asm {
    mov al, byte ptr [esp + 0x2C]
    test al, al
    jne ResumeOriginal

    pushad
    push esi
    call ShouldDrawHiddenTechno
    add esp, 4
    mov byte ptr [esp + 0x1C], al
    popad
    test al, al

  ResumeOriginal:
    jmp [kJumpBack]
  }
}

void __declspec(naked) __cdecl DrawHiddenUnitLocally() {
  static constexpr uint32_t kContinueDrawing =
      hook::GetJumpBack(hook::kHpHiddenUnitConcreteDraw);
  static constexpr uint32_t kHiddenExit = 0x0073D43F;
  __asm {
    cmp eax, 5
    jne ContinueDrawing

    pushad
    push esi
    call ShouldDrawHiddenTechno
    add esp, 4
    test al, al
    popad
    jne ContinueDrawing
    jmp [kHiddenExit]

  ContinueDrawing:
    jmp [kContinueDrawing]
  }
}

void __declspec(naked) __cdecl DrawSupplementalLayersLocally() {
  static constexpr uint32_t kJumpBack =
      hook::GetJumpBack(hook::kHpUndergroundUnitRenderPass);
  __asm {
    test eax, eax
    jne CheckGroundLayer
    pushad
    call DrawUndergroundUnitsLocally
    popad
    jmp ResumeOriginal

  CheckGroundLayer:
    cmp eax, 2
    jne ResumeOriginal
    pushad
    call DrawHiddenDeploymentsLocally
    call DrawHiddenInfantryLocally
    call DrawHiddenUnitShapesLocally
    popad

  ResumeOriginal:
    inc eax
    cmp eax, 5
    mov dword ptr [esp + 0x2C], eax
    jmp [kJumpBack]
  }
}

void __declspec(naked) __cdecl SelectOriginalUnitDrawType() {
  static constexpr uint32_t kJumpBack =
      hook::GetJumpBack(hook::kHpDisguisedUnitTypeSelection);
  __asm {
    jmp [kJumpBack]
  }
}

bool HasVoxelFrames(const yrpp::ObjectTypeClass* type) {
  const auto& body = type->MainVoxel;
  const auto* turret = type->TurretVoxel.HVA;
  return body.VXL && body.HVA && body.HVA->FrameCount > 0 &&
         (!turret || turret->FrameCount > 0);
}

yrpp::ObjectTypeClass* __cdecl ResolveAresUnitDrawType(
    const yrpp::UnitClass* unit, yrpp::ObjectTypeClass* selected_type) {
  if (!unit || !IsCurrentType(unit->Type)) return nullptr;
  const auto* disguise = unit->Disguise;
  if (selected_type == disguise && selected_type != unit->Type) {
    selected_type = unit->Type;
  }
  if (selected_type != unit->Type && selected_type &&
      LiveContains(*yrpp::UnitTypeClass::Array, selected_type) && HasVoxelFrames(selected_type))
    return selected_type;
  return HasVoxelFrames(unit->Type) ? unit->Type : nullptr;
}

void __declspec(naked) __cdecl CorrectDisguisedUnitDrawTypeAfterAres() {
  static constexpr uint32_t kJumpBack =
      hook::GetJumpBack(hook::kHpDisguisedUnitAresContinuation);
  static constexpr uint32_t kSkipDraw = hook::kUnitVoxelDrawEpilogue;
  __asm {
    pushad
    push ebx
    push ebp
    call ResolveAresUnitDrawType
    add esp, 8
    mov dword ptr [esp + 0x10], eax
    popad
    test ebx, ebx
    jz SkipInvalidVoxel
    mov eax, dword ptr [ebp + 0x538]
    jmp [kJumpBack]
  SkipInvalidVoxel:
    jmp [kSkipDraw]
  }
}

}

bool hidden::IsCloakDeployment(const yrpp::BuildingClass* b) {
  return b && b->IsOnMap &&
         CanSupplement(b) && !b->Transporter && !b->BeingWarpedOut && !b->WarpingOut &&
         b->WhatAmI() == yrpp::AbstractType::Building &&
         LinkedDeployment(b->Type, [](const auto* t) { return IsCurrentType(t); });
}

bool hidden::IsHiddenDeployment(const yrpp::BuildingClass* b) {
  return b && b->CloakState == yrpp::CloakState::Cloaked && IsCloakDeployment(b) &&
         b->VisualCharacter(VARIANT_FALSE, nullptr) == yrpp::VisualType::Hidden;
}

HiddenUnitDisplay::HiddenUnitDisplay(hook::MemoryAPI* memory)
    : memory_(memory) {
  CHECK_NOTNULL(memory_);
}

HiddenUnitDisplay::~HiddenUnitDisplay() {
  SetEnabled(false);
  BindListener(false);
}

bool HiddenUnitDisplay::SetEnabled(bool enabled) {
  struct Binding {
    hook::HookPoint point;
    void* procedure;
    bool call = false;
  };
  const auto input = ClickHandlers();
  const Binding bindings[] = {
      {hook::kHpHiddenUnitDisplay, DrawHiddenTechnoLocally},
      {hook::kHpHiddenUnitConcreteDraw, DrawHiddenUnitLocally},
      {hook::kHpInfantryShapeVisual, DrawHiddenShapeLocally},
      {hook::kHpUndergroundUnitRenderPass, DrawSupplementalLayersLocally},
      {hook::kHpDisguisedUnitAresContinuation, CorrectDisguisedUnitDrawTypeAfterAres},
      {hook::kHpDisguisedUnitTypeSelection, SelectOriginalUnitDrawType},
      {hook::kHpHiddenForceKey, input.force_key, true},
      {hook::kHpHiddenCellAction, input.cell_action, true},
      {hook::kHpHiddenCloakDeselect, input.deselect, true},
      {hook::kHpHiddenUndetectedDeselect, input.deselect, true},
      {hook::kHpHiddenShroudDeselect, input.deselect, true},
      {hook::kHpHiddenRelease, input.release, true}};
  if (enabled && !std::ranges::equal(hook::kBytesUnitVoxelDrawEpilogue,
#ifdef YRTR_INERT_HOOK_TEST
          std::span(hook::TestImageBytes(hook::kUnitVoxelDrawEpilogue,
                                          hook::kBytesUnitVoxelDrawEpilogue.size()),
#else
          std::span(reinterpret_cast<const uint8_t*>(hook::kUnitVoxelDrawEpilogue),
#endif
                    hook::kBytesUnitVoxelDrawEpilogue.size()))) {
    LOG_F(WARNING, "Incompatible voxel draw epilogue");
    return enabled_;
  }
  auto change = [&](const Binding& item, bool install) {
    if (!install) return memory_->RestoreHook(item.point);
    return item.call ? memory_->HookCall(item.point, item.procedure)
                     : memory_->HookJump(item.point, item.procedure);
  };
  std::array<const Binding*, std::size(bindings)> changed{};
  size_t count = 0;
  for (size_t i = 0; i < std::size(bindings); ++i) {
    const auto& item = bindings[enabled ? i : std::size(bindings) - 1 - i];
    if (memory_->HasHook(item.point) == enabled) continue;
    if (!change(item, enabled)) {
      LOG_F(WARNING, "Hidden display and interaction failed at {:08X}", item.point.address);
      while (count) {
        if (!change(*changed[--count], !enabled))
          LOG_F(WARNING, "Failed to roll back hidden display and interaction");
      }
      break;
    }
    changed[count++] = &item;
  }
  enabled_ = std::ranges::all_of(bindings, [&](const Binding& item) {
    return memory_->HasHook(item.point);
  });
  BindListener(enabled_);
  if (!enabled_) SetEpoch(0);
  return enabled_;
}

}
