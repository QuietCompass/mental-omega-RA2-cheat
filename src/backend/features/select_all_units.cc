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
    cmp edx, 004ABDFBh
    je allow
    cmp edx, 004AC2D1h
    je allow
    cmp edx, 005F454Ah
    je allow
    cmp edx, 00692748h
    je allow
    cmp edx, 0069285Dh
    je allow
    cmp edx, 006DA6D3h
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

}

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

}
