#include "backend/features/instant_build.h"

#include <algorithm>

#include "backend/features/native_move.h"
#include "backend/hook/memory_api.h"
#include "base/logging.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "FactoryClass.h"
#include "SessionClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features::instant {
namespace {
using namespace yrpp;
using movement::Live;

// Only the original local house ID survives a callback. Recheck game mode
// in the factory loop too, even before the overlay sees a scenario change.
thread_local uint32_t armed_house = 0;

#ifdef YRTR_INERT_HOOK_TEST
bool Solo() { return true; }
bool Original(uint32_t id) { return id != 0; }
int probe_step = 0;
int __fastcall Step(const FactoryClass*) { return probe_step; }
#else
bool Solo() {
  return SessionClass::IsSingleplayer();
}

bool Original(uint32_t id) {
  if (!id || !Game::IsActive || !Solo()) return false;
  auto* p = HouseClass::CurrentPlayer.get();
  if (!p || !std::ranges::contains(Live(*HouseClass::Array), p)) return false;
  return Allowed({true, p->UniqueID == id, p->IsControlledByCurrentPlayer(),
                  p->IsControlledByHuman(), p->IsObserver(), p->Defeated});
}

int __fastcall Step(const FactoryClass* f) {
  if (!armed_house || !f || f->Owner != HouseClass::CurrentPlayer.get() ||
      !Original(armed_house) || !f->Object || f->SpecialItem != -1 ||
      f->IsSuspended || !std::ranges::contains(Live(*TechnoClass::Array), f->Object))
    return 0;
  // Unplaced products normally live in limbo. Check the factory's current
  // object, never a deployed unit, cameo, queued type, or superweapon timer.
  switch (f->Object->WhatAmI()) {
    case AbstractType::Building:
    case AbstractType::Infantry:
    case AbstractType::Unit:  // includes ships
    case AbstractType::Aircraft: break;
    default: return 0;
  }
  const auto& stage = f->Production;
  return Remaining(stage.Value, stage.Rate, stage.Step, f->Balance,
                   f->Owner->Available_Money(), f->IsSuspended,
                   f->Object->Owner == f->Owner, f->SpecialItem != -1);
}
#endif

static_assert(offsetof(FactoryClass, Production) + offsetof(StageClass, Timer) == 0x2C);
static_assert(offsetof(FactoryClass, Production) + offsetof(StageClass, Rate) == 0x38);
static_assert(offsetof(FactoryClass, Production) + offsetof(StageClass, Step) == 0x3C);
static_assert(offsetof(FactoryClass, Balance) == 0x60);
static_assert(offsetof(FactoryClass, Owner) == 0x6C);

// Factory update, after the native suspension/completion checks. ESI is the
// live factory. No original stack arguments. A zero result replays LEA/MOV
// and falls into the timer query. Otherwise supply ECX = remaining steps,
// EAX = native rate and EDI = timer, as at the original step addition.
// Native code still computes and debits the final balance, marks completion
// and handles placement, exit and the next item. No queue or timer writes.
__declspec(naked) void FactoryTick() {
  static constexpr uint32_t timer = hook::GetJumpBack(hook::kHpInstantBuild);
  static constexpr uint32_t apply = hook::kFactoryApplyStep;
  __asm {
    push eax
    push edx
    mov ecx, esi
    call Step
    mov ecx, eax
    pop edx
    pop eax
    lea edi, [esi+2Ch]
    test ecx, ecx
    jz normal
    mov eax, [esi+38h]
#ifdef YRTR_INERT_HOOK_TEST
    ret
#else
    jmp [apply]
#endif
  normal:
    mov ecx, edi
#ifdef YRTR_INERT_HOOK_TEST
    ret
#else
    jmp [timer]
#endif
  }
}
}  // namespace

InstantBuild::~InstantBuild() {
  Disable();
}

void InstantBuild::Disable() {
  armed_house = 0;
  epoch_ = original_ = 0;
  if (memory_.HasHook(hook::kHpInstantBuild) && !memory_.RestoreHook(hook::kHpInstantBuild))
    LOG_F(WARNING, "Instant build disarmed, factory timer restore failed");
}

bool InstantBuild::Sync(uint32_t epoch, uint32_t original) {
  if (enabled() && (epoch_ != epoch || original_ != original || !Original(original)))
    Disable();
  return enabled();
}

Result InstantBuild::Toggle(uint32_t epoch, uint32_t original) {
  if (enabled()) {
    Disable();
    return Result::Off;
  }
  if (!Solo()) return Result::NotSolo;
  if (!epoch || !Original(original)) return Result::NotOriginal;
  if (!memory_.HookJump(hook::kHpInstantBuild, FactoryTick)) return Result::Incompatible;
  epoch_ = epoch;
  original_ = armed_house = original;
  return Result::On;
}

#ifdef YRTR_INERT_HOOK_TEST
bool VerifyFactoryAdapter() {
  int buffer[32] = {};
  buffer[0x38 / 4] = 7;
  int rate, delta, pointer, saved, after, marker;
  for (int step : {0, 1, 23, 54}) {
    probe_step = step;
    __asm {
      push edi
      lea esi, buffer
      mov saved, esp
      mov eax, 99
      mov edx, 123
      call FactoryTick
      mov after, esp
      mov esp, saved
      mov rate, eax
      mov delta, ecx
      mov pointer, edi
      mov marker, edx
      pop edi
    }
    if (after != saved || marker != 123 || rate != (step ? 7 : 99) ||
        pointer != reinterpret_cast<int>(buffer) + 0x2C || delta != (step ? step : pointer))
      return false;
  }
  return true;
}
#endif
}  // namespace yrtr::backend::features::instant
