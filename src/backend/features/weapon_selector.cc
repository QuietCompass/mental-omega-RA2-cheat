#include "backend/features/weapon_selector.h"

#include <array>
#include <bit>
#include <cstring>

#include "base/windows_shit.h"
#include "backend/hook/memory_api.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include <objbase.h>
#include "AircraftClass.h"
#include "BuildingClass.h"
#include "InfantryClass.h"
#include "SessionClass.h"
#include "UnitClass.h"
#include "Unsorted.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features::weapon {

#ifdef YRTR_INERT_HOOK_TEST
namespace test {
bool Solo() noexcept;
int Original(Kind kind, const yrpp::TechnoClass* source, yrpp::AbstractClass* target) noexcept;
}
#endif

namespace {
using hook::kWeaponSelectors;
using Native = int(__thiscall*)(const yrpp::TechnoClass*, yrpp::AbstractClass*);
static_assert(sizeof(Native) == 4);
static_assert(kWeaponSelectors[0].address == yrpp::UnitClass::AbsVTable + 0x2E4);
static_assert(kWeaponSelectors[1].address == yrpp::InfantryClass::AbsVTable + 0x2E4);
static_assert(kWeaponSelectors[2].address == yrpp::AircraftClass::AbsVTable + 0x2E4);
static_assert(kWeaponSelectors[3].address == yrpp::BuildingClass::AbsVTable + 0x2E4);

struct Binding {
  const Selector* owner;
  void* context;
  Callback callback;
};
thread_local std::array<Binding, kWeaponSelectors.size()> bindings{};
thread_local bool selecting = false;

bool Solo() noexcept {
#ifdef YRTR_INERT_HOOK_TEST
  return test::Solo();
#else
  return yrpp::Game::IsActive && yrpp::SessionClass::IsSingleplayer();
#endif
}

template <Kind kind>
int __fastcall Select(const yrpp::TechnoClass* source, void*, yrpp::AbstractClass* target) noexcept {
  if (!source) return -1;
  constexpr auto i = static_cast<size_t>(kind);
  const bool nested = selecting;
  selecting = true;
#ifdef YRTR_INERT_HOOK_TEST
  const int native = test::Original(kind, source, target);
#else
  Native original;
  std::memcpy(&original, kWeaponSelectors[i].expected, sizeof(original));
  const int native = original(source, target);
#endif
  const auto& binding = bindings[i];
  int result = native;
  if (!nested && target && binding.callback && (native == 0 || native == 1) && Solo()) {
    const int preferred = binding.callback(binding.context, source, target, native);
    if (preferred == 0 || preferred == 1) result = preferred;
  }
  selecting = nested;
  return result;
}

constexpr std::array adapters{&Select<Kind::Vehicle>, &Select<Kind::Infantry>,
                              &Select<Kind::Aircraft>, &Select<Kind::Building>};
static_assert(adapters.size() == kWeaponSelectors.size());
}

Selector::~Selector() {
  for (size_t i = 0; i < bindings.size(); ++i) Disable(static_cast<Kind>(i));
}

bool Selector::Enable(Kind kind, void* context, Callback callback) {
  const auto i = static_cast<size_t>(kind);
  if (i >= bindings.size() || !context || !callback || !Solo()) return false;
  auto& binding = bindings[i];
  const auto site = kWeaponSelectors[i];
  if (binding.owner)
    return binding.owner == this && binding.context == context &&
           binding.callback == callback && memory_.HasHook(site);
  if (memory_.HasHook(site)) return false;
  const auto bytes = std::bit_cast<std::array<uint8_t, 4>>(adapters[i]);
  if (!memory_.HookCode(site, bytes)) return false;
  binding = {this, context, callback};
  return true;
}

void Selector::Disable(Kind kind) {
  const auto i = static_cast<size_t>(kind);
  if (i >= bindings.size() || bindings[i].owner != this) return;
  bindings[i] = {};
  if (!memory_.RestoreHook(kWeaponSelectors[i]))
    LOG_F(WARNING, "Failed to restore weapon selection for kind {}", i);
}

}
