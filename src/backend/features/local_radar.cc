#include "backend/features/local_radar.h"

#include <cstddef>
#include <cstring>
#include "base/windows_shit.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include <objbase.h>
#include "HouseClass.h"
#include "RadarClass.h"
#include "ScenarioClass.h"
#include "Unsorted.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "base/logging.h"

namespace yrtr::backend::features {
namespace {

constexpr uintptr_t kSetRadar = 0x656DF0;
constexpr uintptr_t kRecalculateRadar = 0x508DF0;
static_assert(offsetof(yrpp::RadarClass, IsAvailableNow) == 0x14D8);
static_assert(offsetof(yrpp::HouseClass, RecheckRadar) == 0x5779);

bool RadarAvailable() {
  constexpr uint8_t setter[] = {0x53, 0x8B, 0x5C, 0x24, 0x08, 0x56, 0x8B, 0xF1,
                                0x38, 0x9E, 0xD8, 0x14, 0x00, 0x00};
  constexpr uint8_t recalc[] = {0xC6, 0x81, 0x79, 0x57, 0x00, 0x00, 0x00,
                                0xA1, 0x4C, 0x3D, 0xA8, 0x00};
  if (reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) == 0x400000 &&
      !std::memcmp(reinterpret_cast<const void*>(kSetRadar), setter, sizeof(setter)) &&
      !std::memcmp(reinterpret_cast<const void*>(kRecalculateRadar), recalc, sizeof(recalc)))
    return true;
  LOG_F(WARNING, "Local radar unavailable for this game build");
  return false;
}

}

void LocalRadar::Update(uint32_t epoch, uint32_t current_house, bool enabled) {
  using namespace yrpp;
  if (!epoch || !current_house || !Game::IsActive || !ScenarioClass::Instance.get()) {
    state_ = {};
    map_ = {};
    active_ = nullptr;
    return;
  }
  if (!enabled && !state_.epoch && !map_.view.epoch) return;
  static const bool supported = RadarAvailable();
  if (!supported) return;
  auto* player = HouseClass::CurrentPlayer.get();
  const auto& houses = *HouseClass::Array;
  const bool ready = Unsorted::CurrentFrame > 0 && !Unsorted::MuteSWLaunches &&
      player && houses.IsInitialized && houses.Items && houses.Count > 0 &&
      houses.Count <= houses.Capacity && player->ArrayIndex >= 0 &&
      player->ArrayIndex < houses.Count && houses.Items[player->ArrayIndex] == player &&
      player->UniqueID == current_house && player->Type && !player->IsObserver() && !player->Defeated;
  auto* radar = RadarClass::Instance.get();
  switch (state_.Step(epoch, enabled, ready, radar->IsAvailableNow)) {
    case support::RadarState::Action::Show:
      reinterpret_cast<void(__thiscall*)(RadarClass*, bool)>(kSetRadar)(radar, true);
      break;
    case support::RadarState::Action::Restore: {
      const bool pending = player->RecheckRadar;
      reinterpret_cast<void(__thiscall*)(HouseClass*)>(kRecalculateRadar)(player);
      if (pending) player->RecheckRadar = true;
      break;
    }
    case support::RadarState::Action::None:
      break;
  }
  if (ready) UpdateMap(epoch, current_house, enabled);
  else active_ = nullptr;
}

}
