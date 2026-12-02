#include "backend/features/hidden_unit_display.h"

#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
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
  auto* const bounds =
      reinterpret_cast<yrpp::RectangleStruct*>(hook::kTacticalRenderBounds);
  for (int index = 0; index < yrpp::TechnoClass::Array->Count; ++index) {
    yrpp::TechnoClass* const techno = yrpp::TechnoClass::Array->GetItem(index);
    if (techno == nullptr || techno->WhatAmI() != yrpp::AbstractType::Unit ||
        techno->IsOnMap || techno->InLimbo || !techno->IsAlive ||
        techno->Health <= 0 ||
        techno->InWhichLayer() != yrpp::Layer::Underground) {
      continue;
    }
    techno->DrawIfVisible(bounds, true, 0);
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
  if (yrpp::InfantryClass::Array == nullptr) {
    return;
  }
  auto* const bounds =
      reinterpret_cast<yrpp::RectangleStruct*>(hook::kTacticalRenderBounds);
  for (int index = 0; index < yrpp::InfantryClass::Array->Count; ++index) {
    yrpp::InfantryClass* const infantry =
        yrpp::InfantryClass::Array->GetItem(index);
    if (infantry == nullptr || !infantry->IsOnMap || infantry->InLimbo ||
        !infantry->IsAlive || infantry->Health <= 0 ||
        infantry->VisualCharacter(VARIANT_FALSE, nullptr) !=
            yrpp::VisualType::Hidden) {
      continue;
    }
    infantry->DrawIfVisible(bounds, true, 0);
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
// the fully Hidden infantry list after Ground, then reproduce the overwritten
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

yrpp::ObjectTypeClass* __cdecl ResolveAresUnitDrawType(
    const yrpp::UnitClass* unit, yrpp::ObjectTypeClass* selected_type) {
  if (unit == nullptr || unit->Type == nullptr) {
    return selected_type;
  }
  if (selected_type == nullptr) {
    return unit->Type;
  }

  // Ares selects deployed, water and custom art after its disguise lookup.
  // Preserve those choices. Only replace the exact synchronized disguise type
  // that would otherwise be interpreted by the already-selected VXL renderer.
  yrpp::ObjectTypeClass* const disguise = unit->GetDisguise(true);
  if (selected_type == disguise && selected_type != unit->Type) {
    return unit->Type;
  }
  return selected_type;
}

// Ares' hook at 0x0073B4A0 returns directly to 0x0073B4DA with UnitClass* in
// EBP and its effective draw type in EBX. pushad keeps the renderer state; its
// saved EBX slot is [esp + 0x10]. Correct only an actual disguise, reproduce
// the overwritten `mov eax,[ebp+0x538]`, then resume at 0x0073B4E0.
void __declspec(naked) __cdecl CorrectDisguisedUnitDrawTypeAfterAres() {
  static constexpr uint32_t kJumpBack =
      hook::GetJumpBack(hook::kHpDisguisedUnitAresContinuation);
  __asm {
    pushad
    push ebx
    push ebp
    call ResolveAresUnitDrawType
    add esp, 8
    mov dword ptr [esp + 0x10], eax
    popad
    mov eax, dword ptr [ebp + 0x538]
    jmp [kJumpBack]
  }
}

}  // namespace

HiddenUnitDisplay::HiddenUnitDisplay(hook::MemoryAPI* memory)
    : memory_(memory) {
  CHECK_NOTNULL(memory_);
}

bool HiddenUnitDisplay::SetEnabled(bool enabled) {
  const bool had_hidden = memory_->HasHook(hook::kHpHiddenUnitDisplay);
  const bool had_concrete_draw =
      memory_->HasHook(hook::kHpHiddenUnitConcreteDraw);
  const bool had_underground_pass =
      memory_->HasHook(hook::kHpUndergroundUnitRenderPass);
  const bool had_disguise_type =
      memory_->HasHook(hook::kHpDisguisedUnitTypeSelection);
  const bool had_disguise_continuation =
      memory_->HasHook(hook::kHpDisguisedUnitAresContinuation);
  bool ok = true;

  if (enabled) {
    ok = memory_->HookJump(hook::kHpHiddenUnitDisplay,
                           DrawHiddenTechnoLocally) &&
         memory_->HookJump(hook::kHpHiddenUnitConcreteDraw,
                           DrawHiddenUnitLocally) &&
         memory_->HookJump(hook::kHpUndergroundUnitRenderPass,
                           DrawSupplementalLayersLocally) &&
         memory_->HookJump(hook::kHpDisguisedUnitTypeSelection,
                           SelectOriginalUnitDrawType) &&
         memory_->HookJump(hook::kHpDisguisedUnitAresContinuation,
                           CorrectDisguisedUnitDrawTypeAfterAres);
    if (!ok) {
      if (!had_hidden) {
        memory_->RestoreHook(hook::kHpHiddenUnitDisplay);
      }
      if (!had_concrete_draw) {
        memory_->RestoreHook(hook::kHpHiddenUnitConcreteDraw);
      }
      if (!had_underground_pass) {
        memory_->RestoreHook(hook::kHpUndergroundUnitRenderPass);
      }
      if (!had_disguise_type) {
        memory_->RestoreHook(hook::kHpDisguisedUnitTypeSelection);
      }
      if (!had_disguise_continuation) {
        memory_->RestoreHook(hook::kHpDisguisedUnitAresContinuation);
      }
    }
  } else {
    const bool hidden_ok = memory_->RestoreHook(hook::kHpHiddenUnitDisplay);
    const bool concrete_draw_ok =
        memory_->RestoreHook(hook::kHpHiddenUnitConcreteDraw);
    const bool underground_pass_ok =
        memory_->RestoreHook(hook::kHpUndergroundUnitRenderPass);
    const bool disguise_type_ok =
        memory_->RestoreHook(hook::kHpDisguisedUnitTypeSelection);
    const bool disguise_continuation_ok =
        memory_->RestoreHook(hook::kHpDisguisedUnitAresContinuation);
    ok = hidden_ok && concrete_draw_ok && underground_pass_ok &&
         disguise_type_ok &&
         disguise_continuation_ok;
    if (!ok) {
      if (had_hidden) {
        memory_->HookJump(hook::kHpHiddenUnitDisplay, DrawHiddenTechnoLocally);
      }
      if (had_concrete_draw) {
        memory_->HookJump(hook::kHpHiddenUnitConcreteDraw,
                          DrawHiddenUnitLocally);
      }
      if (had_underground_pass) {
        memory_->HookJump(hook::kHpUndergroundUnitRenderPass,
                          DrawSupplementalLayersLocally);
      }
      if (had_disguise_type) {
        memory_->HookJump(hook::kHpDisguisedUnitTypeSelection,
                          SelectOriginalUnitDrawType);
      }
      if (had_disguise_continuation) {
        memory_->HookJump(hook::kHpDisguisedUnitAresContinuation,
                          CorrectDisguisedUnitDrawTypeAfterAres);
      }
    }
  }

  if (!ok) {
    LOG_F(WARNING, "Failed to change hidden/disguise display hooks");
  }
  enabled_ = memory_->HasHook(hook::kHpHiddenUnitDisplay) &&
             memory_->HasHook(hook::kHpHiddenUnitConcreteDraw) &&
             memory_->HasHook(hook::kHpUndergroundUnitRenderPass) &&
             memory_->HasHook(hook::kHpDisguisedUnitTypeSelection) &&
             memory_->HasHook(hook::kHpDisguisedUnitAresContinuation);
  return enabled_;
}

}  // namespace yrtr::backend::features
