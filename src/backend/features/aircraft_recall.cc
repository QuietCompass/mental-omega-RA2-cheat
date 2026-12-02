#include "backend/features/aircraft_recall.h"

#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "AircraftClass.h"
#include "EventClass.h"
#include "HouseClass.h"
#include "TargetClass.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "base/logging.h"

namespace yrtr::backend::features {
namespace {

bool IsHouseInCurrentArray(const yrpp::HouseClass* house) {
  if (house == nullptr || yrpp::HouseClass::Array == nullptr) {
    return false;
  }
  for (int index = 0; index < yrpp::HouseClass::Array->Count; ++index) {
    if (yrpp::HouseClass::Array->GetItem(index) == house) {
      return house->ArrayIndex == index;
    }
  }
  return false;
}

bool IsEnemyAircraft(const yrpp::AircraftClass* aircraft,
                     const yrpp::HouseClass* current) {
  if (aircraft == nullptr || current == nullptr || aircraft->InLimbo ||
      !aircraft->IsAlive || !aircraft->IsOnMap || aircraft->Health <= 0) {
    return false;
  }

  const yrpp::HouseClass* const owner = aircraft->Owner;
  return IsHouseInCurrentArray(owner) && !owner->IsNeutral() &&
         !owner->IsControlledByCurrentPlayer() &&
         !current->IsAlliedWith(owner);
}

}  // namespace

bool AircraftRecall::IsAvailable(bool game_active) const {
  return game_active && yrpp::AircraftClass::Array != nullptr &&
         IsHouseInCurrentArray(yrpp::HouseClass::CurrentPlayer);
}

AircraftRecallResult AircraftRecall::RecallEnemies(bool game_active) const {
  AircraftRecallResult result;
  if (!IsAvailable(game_active)) {
    return result;
  }

  yrpp::HouseClass* const current = yrpp::HouseClass::CurrentPlayer;
  bool queue_has_capacity = true;
  for (int index = 0; index < yrpp::AircraftClass::Array->Count; ++index) {
    yrpp::AircraftClass* const aircraft =
        yrpp::AircraftClass::Array->GetItem(index);
    if (!IsEnemyAircraft(aircraft, current)) {
      continue;
    }
    ++result.matched;
    if (!queue_has_capacity) {
      continue;
    }

    const yrpp::TargetClass target(aircraft);
    // YRpp also declares an unrelated (int, const int&) event overload.
    // Keeping the RTTI source volatile makes only the native Target
    // constructor viable, without bypassing EventClass' own initializer.
    const volatile int target_rtti = static_cast<int>(target.m_RTTI);
    const yrpp::EventClass deploy_event(
        aircraft->Owner->ArrayIndex, yrpp::EventType::DEPLOY,
        target.m_ID, target_rtti);
    if (yrpp::EventClass::AddEvent(deploy_event)) {
      ++result.queued;
    } else {
      queue_has_capacity = false;
    }
  }

  LOG_F(INFO, "Enemy aircraft deploy requested matched={} queued={}",
        result.matched, result.queued);
  return result;
}

}  // namespace yrtr::backend::features
