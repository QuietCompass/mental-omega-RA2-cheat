#include "backend/features/force_input.h"

#include <array>
#include <cstdint>

#include "base/windows_shit.h"
#define EAT_SHIT_FIRST  // prevent linter move windows shit down
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "DisplayClass.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "backend/hook/hook_point.h"
#include "backend/hook/memory_api.h"
#include "base/logging.h"

namespace yrtr::backend::features {
namespace {

// Runtime copy used by keyboard, mouse and tactical input in the supported
// Mental Omega 3.3.6 executable.
constexpr uint32_t kRuntimeInputLocked = 0x00A8ED9C;

// The standalone TAction camera functions are __thiscall methods with four
// stack arguments. Their native success paths return true in AL and clean
// 16 argument bytes. Returning the same result leaves synchronized trigger
// execution unchanged and omits only local camera presentation.
void __declspec(naked) __cdecl ReturnNarrativeActionSuccess() {
  __asm {
    mov al, 1
    ret 0x10
  }
}

void* TriggerActionSuccessEpilogue() {
  return reinterpret_cast<void*>(
      static_cast<uintptr_t>(hook::kTriggerActionSuccessEpilogue));
}

// DisplayClass::SetFollowObject is a void __thiscall setter with one stack
// argument and native `ret 4` cleanup. Ignoring it while the feature is active
// blocks campaign and player follow requests before they can affect a frame.
void __declspec(naked) __cdecl IgnoreFollowObjectRequest() {
  __asm {
    ret 4
  }
}

// Replay the verified __thiscall prologue. The original epilogue after FocusOn
// owns the script transition, restores ESI, releases 0x18 bytes and does ret 8.
void __declspec(naked) __cdecl CompleteCenterMapOnTeamAction() {
  static constexpr uint32_t resume = hook::kTeamCameraNativeEpilogue;
  __asm {
    sub esp, 0x18
    push esi
    mov esi, ecx
    jmp [resume]
  }
}

struct NarrativeCameraPatch {
  const hook::HookPoint* point;
  void* destination;
};

constexpr size_t kNarrativeCameraPatchCount = 9;

std::array<NarrativeCameraPatch, kNarrativeCameraPatchCount>
NarrativeCameraPatches() {
  void* const inline_success = TriggerActionSuccessEpilogue();
  void* const standalone_success =
      reinterpret_cast<void*>(&ReturnNarrativeActionSuccess);
  return {{
      {&hook::kHpNarrativeMoveCamera, inline_success},
      {&hook::kHpNarrativeCenterCamera, inline_success},
      {&hook::kHpNarrativeJumpCameraHome, inline_success},
      {&hook::kHpNarrativeMoveCameraStandalone, standalone_success},
      {&hook::kHpNarrativeCenterCameraStandalone, standalone_success},
      {&hook::kHpNarrativeJumpCameraHomeStandalone, standalone_success},
      {&hook::kHpNarrativeSetFollowObject,
       reinterpret_cast<void*>(&IgnoreFollowObjectRequest)},
      {&hook::kHpNarrativeCenterMapOnTeam,
       reinterpret_cast<void*>(
           static_cast<uintptr_t>(
               hook::kNarrativeCenterMapOnTeamComplete))},
      {&hook::kHpNarrativeCenterMapOnTeamStandalone,
       reinterpret_cast<void*>(&CompleteCenterMapOnTeamAction)},
  }};
}

bool AllNarrativeCameraPathsSuppressed(hook::MemoryAPI* memory) {
  for (const NarrativeCameraPatch& patch : NarrativeCameraPatches()) {
    if (!memory->HasHook(*patch.point)) {
      return false;
    }
  }
  return true;
}

}  // namespace

ForceInput::ForceInput(hook::MemoryAPI* memory) : memory_(memory) {
  CHECK_NOTNULL(memory_);
}

bool ForceInput::SetEnabled(bool enabled, bool game_active) {
  const std::array<NarrativeCameraPatch, kNarrativeCameraPatchCount> patches =
      NarrativeCameraPatches();
  std::array<bool, kNarrativeCameraPatchCount> previously_installed{};
  for (size_t i = 0; i < patches.size(); ++i) {
    previously_installed[i] = memory_->HasHook(*patches[i].point);
  }

  bool ok = true;
  if (enabled) {
    for (const NarrativeCameraPatch& patch : patches) {
      ok = memory_->HookJump(*patch.point, patch.destination) && ok;
    }
    if (!ok) {
      for (size_t i = 0; i < patches.size(); ++i) {
        if (!previously_installed[i]) {
          memory_->RestoreHook(*patches[i].point);
        }
      }
    }
  } else {
    for (const NarrativeCameraPatch& patch : patches) {
      ok = memory_->RestoreHook(*patch.point) && ok;
    }
    if (!ok) {
      for (size_t i = 0; i < patches.size(); ++i) {
        if (previously_installed[i]) {
          memory_->HookJump(*patches[i].point, patches[i].destination);
        }
      }
    }
  }

  if (!ok) {
    LOG_F(WARNING, "Failed to change all narrative camera path hooks");
  }
  enabled_ = AllNarrativeCameraPathsSuppressed(memory_);
  if (enabled_ && game_active) {
    ClearLocalControlLocks();
  }
  return enabled_;
}

void ForceInput::Update(bool game_active) {
  if (enabled_ && game_active) {
    ClearLocalControlLocks();
  }
}

void ForceInput::ClearLocalControlLocks() {
  if (!memory_->WriteMemory(kRuntimeInputLocked, static_cast<uint8_t>(0))) {
    LOG_F(WARNING, "Failed to clear the local input lock");
  }

  // Clear any follow state that predates hook installation. New requests are
  // rejected synchronously by kHpNarrativeSetFollowObject, avoiding the
  // trainer update's 50 ms race. DisplayClass is local tactical UI state;
  // neither field is serialized or sent as a multiplayer event.
  yrpp::DisplayClass::Instance->ObjectToFollow = nullptr;
  yrpp::DisplayClass::Instance->FollowObject = false;
}

}  // namespace yrtr::backend::features
