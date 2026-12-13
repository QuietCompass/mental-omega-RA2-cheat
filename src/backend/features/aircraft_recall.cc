#include "backend/features/aircraft_recall.h"

#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "AircraftClass.h"
#include "AircraftTypeClass.h"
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

bool IsLiveOnMapAircraft(const yrpp::AircraftClass* aircraft) {
  if (aircraft == nullptr || aircraft->InLimbo || !aircraft->IsAlive ||
      !aircraft->IsOnMap || aircraft->Health <= 0) {
    return false;
  }

  return IsHouseInCurrentArray(aircraft->Owner);
}

bool IsActiveParadropTransport(const yrpp::AircraftClass* aircraft) {
  if (aircraft == nullptr || aircraft->Type == nullptr ||
      aircraft->Type->Category != yrpp::Category::AirLift) {
    return false;
  }
  return aircraft->HasPassengers ||
         aircraft->CurrentMission == yrpp::Mission::ParadropApproach ||
         aircraft->CurrentMission == yrpp::Mission::ParadropOverfly;
}

bool IsEnemyAircraft(const yrpp::AircraftClass* aircraft,
                     const yrpp::HouseClass* current) {
  if (!IsLiveOnMapAircraft(aircraft) || current == nullptr) {
    return false;
  }

  const yrpp::HouseClass* const owner = aircraft->Owner;
  return !owner->IsNeutral() &&
         !owner->IsControlledByCurrentPlayer() &&
         !current->IsAlliedWith(owner);
}

bool IsRecallTarget(const yrpp::AircraftClass* aircraft,
                    const yrpp::HouseClass* current) {
  if (!IsLiveOnMapAircraft(aircraft)) {
    return false;
  }
  return IsEnemyAircraft(aircraft, current) ||
         (aircraft->Owner->IsNeutral() &&
          IsActiveParadropTransport(aircraft));
}

bool HasEventCapacity(int required) {
  return required > 0 &&
         yrpp::EventClass::OutList->Count <= 128 - required;
}

bool QueueTargetEvent(const yrpp::AircraftClass* aircraft,
                      yrpp::EventType event_type) {
  const yrpp::TargetClass target(
      const_cast<yrpp::AircraftClass*>(aircraft));
  // YRpp also declares an unrelated (int, const int&) event overload.
  // Keeping the RTTI source volatile makes only the native Target
  // constructor viable, without bypassing EventClass' own initializer.
  const volatile int target_rtti = static_cast<int>(target.m_RTTI);
  const yrpp::EventClass event(
      aircraft->Owner->ArrayIndex, event_type, target.m_ID, target_rtti);
  return yrpp::EventClass::AddEvent(event);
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
  int transports_matched = 0;
  int transports_queued = 0;
  for (int index = 0; index < yrpp::AircraftClass::Array->Count; ++index) {
    yrpp::AircraftClass* const aircraft =
        yrpp::AircraftClass::Array->GetItem(index);
    if (!IsRecallTarget(aircraft, current)) {
      continue;
    }
    ++result.matched;

    const bool is_transport = IsActiveParadropTransport(aircraft);
    if (is_transport) {
      ++transports_matched;
    }
    const int required_events = is_transport ? 2 : 1;
    if (!HasEventCapacity(required_events)) {
      continue;
    }

    // IDLE is the native target event used by the stop command. Processing it
    // before DEPLOY lets the game clear a paradrop aircraft's destination
    // without this module writing CurrentMission, targets, or locomotor state.
    if (is_transport &&
        !QueueTargetEvent(aircraft, yrpp::EventType::IDLE)) {
      continue;
    }
    if (QueueTargetEvent(aircraft, yrpp::EventType::DEPLOY)) {
      ++result.queued;
      if (is_transport) {
        ++transports_queued;
      }
    }
  }

  LOG_F(INFO,
        "Aircraft recall/deploy requested matched={} fully_queued={} "
        "transports_matched={} transports_fully_queued={}",
        result.matched, result.queued, transports_matched, transports_queued);
  return result;
}

}  // namespace yrtr::backend::features
