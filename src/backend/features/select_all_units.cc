#include "backend/features/select_all_units.h"

#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "ObjectClass.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "backend/hook/hook_point.h"
#include "backend/hook/memory_api.h"
#include "base/logging.h"

namespace yrtr::backend::features {
namespace {

bool __cdecl IsUnitSelectionCandidate(const yrpp::ObjectClass* candidate) {
  return candidate != nullptr &&
         (candidate->AbstractFlags & yrpp::AbstractFlags::Foot) !=
             yrpp::AbstractFlags::None;
}

void __declspec(naked) __cdecl ReadSelectableForLocalSelection() {
  // ObjectClass::IsSelectable has saved ESI, so the original virtual caller's
  // return address is at [ESP + 4]. FootClass tail-jumps into the same base
  // implementation and preserves that address. ESI is the candidate object.
  // The cdecl helper is caller-cleaned; pushad preserves the type pointer and
  // all native registers while its test flags survive popad. Only FootClass
  // candidates from verified input/UI callers may override a false type flag;
  // buildings, targeting and simulation callers retain the native value.
  static constexpr uint32_t kReturn =
      hook::GetJumpBack(hook::kHpLocalSelectAllUnits);
  __asm {
    mov al, byte ptr [eax + 230h]
    test al, al
    jne done

    pushad
    push esi
    call IsUnitSelectionCandidate
    add esp, 4
    test al, al
    popad
    je done

    push edx
    mov edx, dword ptr [esp + 8]
    cmp edx, 004ABDFBh  // Display input selection dispatch
    je allow
    cmp edx, 004AC2D1h  // Display selection eligibility
    je allow
    cmp edx, 005F454Ah  // ObjectClass::Select
    je allow
    cmp edx, 00692748h  // DisplayClass::DecideAction selection cursor
    je allow
    cmp edx, 0069285Dh  // DisplayClass::DecideAction mode selection
    je allow
    cmp edx, 006DA6D3h  // Tactical rectangle selection
    jne restore_edx
  allow:
    mov al, 1
  restore_edx:
    pop edx
  done:
    jmp [kReturn]
  }
}

void __declspec(naked) __cdecl ReadSpawnedForLocalSelectionAction() {
  // DisplayClass::DecideAction has already resolved ESI to the hovered object
  // and EDI to its TechnoClass view. The covered instruction reads the
  // instance-only Spawned byte before assigning Action::Select. Preserve the
  // native result unless the current UI candidate is a FootClass object.
  static constexpr uint32_t kReturn =
      hook::GetJumpBack(hook::kHpLocalSelectAllUnitsSpawnedAction);
  __asm {
    mov al, byte ptr [edi + 3D4h]
    test al, al
    je done

    pushad
    push esi
    call IsUnitSelectionCandidate
    add esp, 4
    test al, al
    popad
    je done

    xor al, al
  done:
    jmp [kReturn]
  }
}

void __declspec(naked) __cdecl ReadSpawnedForObjectSelect() {
  // ObjectClass::Select keeps the candidate in ESI and its verified
  // TechnoClass view in EDI. This second Spawned read only controls insertion
  // into the local selection list. Returning false for FootClass objects does
  // not alter Spawned, ownership, missions or native command validation.
  static constexpr uint32_t kReturn =
      hook::GetJumpBack(hook::kHpLocalSelectAllUnitsSpawnedSelect);
  __asm {
    mov al, byte ptr [edi + 3D4h]
    test al, al
    je done

    pushad
    push esi
    call IsUnitSelectionCandidate
    add esp, 4
    test al, al
    popad
    je done

    xor al, al
  done:
    jmp [kReturn]
  }
}

void __declspec(naked) __cdecl AllowRectangleSelectionCandidate() {
  // The callback at 0x004AC2B0 has already accepted the object's owner and
  // IsSelectable result. ESI is its candidate. Skip CanBeSelectedNow only for
  // FootClass objects so campaign instance restrictions cannot exclude units
  // from a local drag box. Buildings replay the covered virtual call exactly.
  // The cdecl helper is caller-cleaned and popad preserves its test flags.
  static constexpr uint32_t kReturn =
      hook::GetJumpBack(hook::kHpLocalSelectAllUnitsRectangle);
  __asm {
    pushad
    push esi
    call IsUnitSelectionCandidate
    add esp, 4
    test al, al
    popad
    jz native_call

    mov al, 1
    jmp [kReturn]

  native_call:
    mov eax, dword ptr [esi]
    mov ecx, esi
    call dword ptr [eax + 13Ch]
    jmp [kReturn]
  }
}

bool AllInstalled(hook::MemoryAPI* memory) {
  return memory->HasHook(hook::kHpLocalSelectAllUnits) &&
         memory->HasHook(hook::kHpLocalSelectAllUnitsSpawnedAction) &&
         memory->HasHook(hook::kHpLocalSelectAllUnitsSpawnedSelect) &&
         memory->HasHook(hook::kHpLocalSelectAllUnitsRectangle);
}

}  // namespace

SelectAllUnits::SelectAllUnits(hook::MemoryAPI* memory) : memory_(memory) {
  CHECK_NOTNULL(memory_);
}

bool SelectAllUnits::SetEnabled(bool enabled) {
  const bool had_selectable = memory_->HasHook(hook::kHpLocalSelectAllUnits);
  const bool had_spawned_action =
      memory_->HasHook(hook::kHpLocalSelectAllUnitsSpawnedAction);
  const bool had_spawned_select =
      memory_->HasHook(hook::kHpLocalSelectAllUnitsSpawnedSelect);
  const bool had_rectangle =
      memory_->HasHook(hook::kHpLocalSelectAllUnitsRectangle);
  bool ok = true;
  if (enabled) {
    ok = memory_->HookJump(hook::kHpLocalSelectAllUnits,
                           ReadSelectableForLocalSelection) &&
         memory_->HookJump(hook::kHpLocalSelectAllUnitsSpawnedAction,
                           ReadSpawnedForLocalSelectionAction) &&
         memory_->HookJump(hook::kHpLocalSelectAllUnitsSpawnedSelect,
                           ReadSpawnedForObjectSelect) &&
         memory_->HookJump(hook::kHpLocalSelectAllUnitsRectangle,
                           AllowRectangleSelectionCandidate);
    if (!ok) {
      if (!had_selectable) {
        memory_->RestoreHook(hook::kHpLocalSelectAllUnits);
      }
      if (!had_spawned_action) {
        memory_->RestoreHook(hook::kHpLocalSelectAllUnitsSpawnedAction);
      }
      if (!had_spawned_select) {
        memory_->RestoreHook(hook::kHpLocalSelectAllUnitsSpawnedSelect);
      }
      if (!had_rectangle) {
        memory_->RestoreHook(hook::kHpLocalSelectAllUnitsRectangle);
      }
    }
  } else {
    const bool selectable_ok =
        memory_->RestoreHook(hook::kHpLocalSelectAllUnits);
    const bool spawned_action_ok =
        memory_->RestoreHook(hook::kHpLocalSelectAllUnitsSpawnedAction);
    const bool spawned_select_ok =
        memory_->RestoreHook(hook::kHpLocalSelectAllUnitsSpawnedSelect);
    const bool rectangle_ok =
        memory_->RestoreHook(hook::kHpLocalSelectAllUnitsRectangle);
    ok =
        selectable_ok && spawned_action_ok && spawned_select_ok && rectangle_ok;
    if (!ok) {
      if (had_selectable) {
        memory_->HookJump(hook::kHpLocalSelectAllUnits,
                          ReadSelectableForLocalSelection);
      }
      if (had_spawned_action) {
        memory_->HookJump(hook::kHpLocalSelectAllUnitsSpawnedAction,
                          ReadSpawnedForLocalSelectionAction);
      }
      if (had_spawned_select) {
        memory_->HookJump(hook::kHpLocalSelectAllUnitsSpawnedSelect,
                          ReadSpawnedForObjectSelect);
      }
      if (had_rectangle) {
        memory_->HookJump(hook::kHpLocalSelectAllUnitsRectangle,
                          AllowRectangleSelectionCandidate);
      }
    }
  }
  if (!ok) {
    LOG_F(WARNING, "Failed to change all local selection hooks");
  }
  enabled_ = AllInstalled(memory_);
  return enabled_;
}

}  // namespace yrtr::backend::features
