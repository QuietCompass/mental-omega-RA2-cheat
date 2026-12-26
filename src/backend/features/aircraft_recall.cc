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

template<class T>
bool ValidArray(const T* list) {
  return list && list->IsInitialized && list->Count >= 0 && list->Count <= list->Capacity &&
         list->Count <= 65536 && (!list->Count || list->Items);
}

bool IsHouseInCurrentArray(const yrpp::HouseClass* house) {
  if (!house || !ValidArray(yrpp::HouseClass::Array.get())) return false;
  for (int index = 0; index < yrpp::HouseClass::Array->Count; ++index) {
    if (yrpp::HouseClass::Array->GetItem(index) == house) {
      return house->ArrayIndex == index;
    }
  }
  return false;
}

const yrpp::HouseClass* OriginalPlayer(bool game_active, uint32_t id) {
  if (!game_active || !id || !ValidArray(yrpp::AircraftClass::Array.get())) return nullptr;
  const auto* current = yrpp::HouseClass::CurrentPlayer.get();
  const auto active = [](const yrpp::HouseClass* h) {
    return h && h->Type && !h->IsObserver() && !h->Defeated && !h->IsNeutral();
  };
  if (!IsHouseInCurrentArray(current) || !active(current)) return nullptr;
  if (current->UniqueID == id) return current;
  const auto& houses = *yrpp::HouseClass::Array;
  for (int i = 0; i < houses.Count; ++i) {
    const auto* h = houses.Items[i];
    if (h && h->ArrayIndex == i && h->UniqueID == id && active(h)) return h;
  }
  return nullptr;
}

bool IsLiveOnMapAircraft(const yrpp::AircraftClass* aircraft) {
  if (aircraft == nullptr || aircraft->InLimbo || !aircraft->IsAlive ||
      !aircraft->IsOnMap || aircraft->Health <= 0 || !aircraft->Type ||
      aircraft->IsCrashing || aircraft->IsSinking) {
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

bool HasEventCapacity(int required) {
  const auto& queue = yrpp::EventClass::OutList.get();
  return required > 0 && queue.Count >= 0 && queue.Count <= 128 - required &&
         queue.Tail >= 0 && queue.Tail < 128;
}

bool QueueTargetEvent(const yrpp::AircraftClass* aircraft,
                      yrpp::EventType event_type) {
  const yrpp::TargetClass target(
      const_cast<yrpp::AircraftClass*>(aircraft));
  const volatile int target_rtti = static_cast<int>(target.m_RTTI);
  const yrpp::EventClass event(
      aircraft->Owner->ArrayIndex, event_type, target.m_ID, target_rtti);
  return yrpp::EventClass::AddEvent(event);
}

}

bool AircraftRecall::IsAvailable(bool game_active, uint32_t original_house) const {
  return OriginalPlayer(game_active, original_house) != nullptr;
}

AircraftRecallResult AircraftRecall::RecallEnemies(bool game_active, uint32_t original_house) const {
  AircraftRecallResult result;
  const auto* original = OriginalPlayer(game_active, original_house);
  if (!original) return result;
  const auto* current = yrpp::HouseClass::CurrentPlayer.get();
  int transports_matched = 0;
  int transports_queued = 0;
  for (int index = 0; index < yrpp::AircraftClass::Array->Count; ++index) {
    yrpp::AircraftClass* const aircraft =
        yrpp::AircraftClass::Array->GetItem(index);
    if (!IsLiveOnMapAircraft(aircraft) || !IsRecallEnemy(aircraft->Owner, current, original)) {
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

}
