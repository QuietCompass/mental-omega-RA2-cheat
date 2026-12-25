#include "backend/features/hidden_unit_display.h"

#include <algorithm>
#include <array>

#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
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

// YRpp's GetItem is an unchecked Items[i]. Refuse an incomplete vector
// during loading/teardown and keep each supplemental pass bounded.
template <typename T>
bool ValidList(const yrpp::DynamicVectorClass<T>& list) {
  return list.IsInitialized && list.Items && list.Count > 0 &&
         list.Count <= list.Capacity && list.Count <= 65536;
}

template <typename T>
bool IsCurrentType(const T* type) {
  const auto& types = *T::Array;
  if (!type || !ValidList(types)) return false;
  // A stale pointer must never be dereferenced to obtain its own index.
  return std::find(types.Items, types.Items + types.Count, type) !=
         types.Items + types.Count;
}

bool CanSupplement(const yrpp::TechnoClass* techno) {
  const auto& houses = *yrpp::HouseClass::Array;
  return ValidList(houses) && techno && techno->IsAlive && techno->Health > 0 &&
         !techno->InLimbo && !techno->IsSinking && !techno->IsCrashing && techno->Owner &&
         std::find(houses.Items, houses.Items + houses.Count, techno->Owner) !=
             houses.Items + houses.Count;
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

// Underground tunnel units are deliberately removed from the map layer lists
// while travelling, but remain in TechnoClass::Array with IsOnMap=false and
// InLimbo=false. Scan that vanilla collection rather than Phobos' private
// ScenarioExt ABI, and invoke only the normal renderer. This code never writes
// object, cell, locomotor, visibility, or pathfinding state; the renderer may
// still maintain its ordinary local redraw and selectable caches.
void __cdecl DrawUndergroundUnitsLocally() {
  const auto& units = *yrpp::TechnoClass::Array;
  if (!ValidList(units)) return;
  auto* const bounds =
      reinterpret_cast<yrpp::RectangleStruct*>(hook::kTacticalRenderBounds);
  const int count = units.Count;
  for (int index = 0; index < count && index < units.Count; ++index) {
    const auto* techno = units.Items[index];
    if (!CanSupplement(techno) || techno->IsOnMap ||
        techno->WhatAmI() != yrpp::AbstractType::Unit ||
        !IsCurrentType(static_cast<const yrpp::UnitClass*>(techno)->Type) ||
        techno->InWhichLayer() != yrpp::Layer::Underground) {
      continue;
    }
    techno->DrawIfVisible(bounds, true, 0);
  }
}

// Only the synchronous supplemental draw may substitute its SHP visual.
// No object address is retained past DrawIfVisible, even on nested draws.
static const yrpp::TechnoClass* volatile supplemental_shape = nullptr;

void DrawOneShape(const yrpp::TechnoClass* body, yrpp::RectangleStruct* bounds) {
  const auto* outer = supplemental_shape;
  supplemental_shape = body;
  body->DrawIfVisible(bounds, true, 0);
  supplemental_shape = outer;
}

// Infantry and UnitClass's non-voxel renderer both use the +0x50C dispatcher.
// DrawObject calls VisualCharacter at +0x24 and case 5 returns at 0x706602.
// ESI=this, EAX=visual. Replay the ECX load, preserving the caller's stack.
// No change to VisualCharacter, visibility flags or native draw submissions.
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

// Fully hidden infantry may no longer be submitted to DrawIfVisible because
// NeedsRedraw is clear. The former hook at 0x006F536F was not an SHP-body gate:
// Phobos' 0x006F534E DrawExtras hook skips that block, and vtable slot 0x454 is
// DrawVeterancyPips. After the native Ground layer, enumerate the live
// InfantryClass collection and submit only objects whose renderer-local
// VisualCharacter is actually Hidden. This excludes cloak transitions and
// detected/shadowy infantry, preventing a second draw of their native pass.
void __cdecl DrawHiddenInfantryLocally() {
  const auto& infantry_list = *yrpp::InfantryClass::Array;
  if (!ValidList(infantry_list)) return;
  auto* const bounds =
      reinterpret_cast<yrpp::RectangleStruct*>(hook::kTacticalRenderBounds);
  const int count = infantry_list.Count;
  for (int index = 0; index < count && index < infantry_list.Count; ++index) {
    const auto* infantry = infantry_list.Items[index];
    if (!CanSupplement(infantry) || !infantry->IsOnMap ||
        infantry->WhatAmI() != yrpp::AbstractType::Infantry ||
        !IsCurrentType(infantry->Type) ||
        infantry->VisualCharacter(VARIANT_FALSE, nullptr) !=
            yrpp::VisualType::Hidden) {
      continue;
    }
    DrawOneShape(infantry, bounds);
  }
}

// UnitClass::DrawIt dispatches non-voxel bodies through +0x558. Their SHP
// calls reach the same Hidden exit as infantry. Submit only a fully hidden
// live shape in the ground pass. Never send a SHP to the voxel renderer.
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

// ObjectClass::DrawIfVisible reads EvenIfCloaked at 0x005F4B2C. When the
// original caller did not already request drawing, replace only that local
// argument result for a cloaked or currently underground techno. The original
// InLimbo check at 0x005F4B3E and all later clipping/drawing code still run.
//
// At this point ESI is ObjectClass* and the argument is [esp + 0x2C].
// pushad preserves the renderer's registers; its saved EAX is at [esp + 0x1C],
// so writing AL there reproduces the original `mov al`/`test al` contract.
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

// UnitClass::DrawIt receives VisualCharacter's result in EAX and keeps the
// UnitClass pointer in ESI. Preserve the native Hidden exit for every object
// except a cloaked or currently underground techno. This is intentionally
// renderer-local: VisualCharacter itself remains untouched for selection,
// targeting, AI, and network simulation callers.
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

// TacticalClass::RenderLayers enters 0x006D95A1 with EAX equal to the layer it
// has just finished. Render the off-map underground list after Underground and
// the fully Hidden SHP bodies after Ground, then reproduce the overwritten
// instructions. pushad preserves the complete native layer-loop contract.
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

// UnitClass::DrawIt has already kept the real UnitTypeClass in EDI. The
// original block replaces EDI with GetDisguise(true), and the next block uses
// that replacement to choose VXL versus SHP. Omitting the lookup here keeps a
// Mirage-style vehicle on the real tank renderer instead of the tree renderer.
void __declspec(naked) __cdecl SelectOriginalUnitDrawType() {
  static constexpr uint32_t kJumpBack =
      hook::GetJumpBack(hook::kHpDisguisedUnitTypeSelection);
  __asm {
    jmp [kJumpBack]
  }
}

// DrawVXL immediately divides by the main HVA frame count and may do
// the same for a turret. Never pass a terrain SHP or incomplete art here.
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
  // Preserve valid deployed, water and other Ares art. Compare addresses
  // before touching an unfamiliar type, including a just-expired disguise.
  if (selected_type != unit->Type && selected_type) {
    const auto& types = *yrpp::UnitTypeClass::Array;
    if (ValidList(types) &&
        std::find(types.Items, types.Items + types.Count, selected_type) !=
            types.Items + types.Count && HasVoxelFrames(selected_type)) {
      return selected_type;
    }
  }
  return HasVoxelFrames(unit->Type) ? unit->Type : nullptr;
}

// Ares' hook at 0x0073B4A0 returns directly to 0x0073B4DA with UnitClass* in
// EBP and its effective draw type in EBX. pushad keeps the renderer state; its
// saved EBX slot is [esp + 0x10]. Correct only an actual disguise, reproduce
// the overwritten `mov eax,[ebp+0x538]`, then resume at 0x0073B4E0.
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

}  // namespace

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
  // Draw first, route clicks last. Undo only the changes made by this
  // transition, in reverse order, including a failed disable.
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

}  // namespace yrtr::backend::features
