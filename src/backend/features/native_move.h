#pragma once

#include <span>

#include "backend/features/coast_plan.h"
#include "base/windows_shit.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include <objbase.h>
#include "EventClass.h"
#include "FootClass.h"
#include "HouseClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features::movement {
using coast::Cell;
using yrpp::CellClass;

template <class T>
std::span<T* const> Live(const yrpp::DynamicVectorClass<T*>& list) {
  if (!list.IsInitialized || !list.Items || list.Count <= 0 ||
      list.Count > list.Capacity || list.Count > 65536) return {};
  return {list.Items, static_cast<size_t>(list.Count)};
}

inline CellClass* Lookup(Cell p) {
  const auto* map = yrpp::MapClass::Instance.get();
  if (!p.Valid() || !map || !map->Cells.IsInitialized ||
      !map->Cells.Items || p.Key() >= map->Cells.Capacity) return nullptr;
  auto* cell = map->Cells.Items[p.Key()];
  return cell && cell->MapCoords.X == p.x && cell->MapCoords.Y == p.y &&
                 map->IsWithinUsableArea(cell->MapCoords, false)
             ? cell : nullptr;
}

// The YRpp MegaMission constructor uses the native thiscall (ret 28h).
// The native Move event has a null target and follow object. The destination
// is a cell, never a shared group center. Only post to the local outgoing
// event ring. Execution, pathfinding and subsequent player orders stay native.
inline bool PostMove(yrpp::FootClass* unit, yrpp::HouseClass* player, Cell to) {
  auto* dest = Lookup(to);
  auto& out = yrpp::EventClass::OutList.get();
  if (!unit || !dest || !player || unit->Owner != player ||
      player != yrpp::HouseClass::CurrentPlayer.get() ||
      out.Count < 0 || out.Count >= 128 || out.Tail < 0 || out.Tail >= 128)
    return false;
  static_assert(offsetof(yrpp::EventClass, Data) == 7);
  static_assert(offsetof(yrpp::EventData, MegaMission.Destination) == 12);
  yrpp::EventClass event(player->ArrayIndex, yrpp::TargetClass(unit),
                         yrpp::Mission::Move, yrpp::TargetClass{},
                         yrpp::TargetClass(dest), yrpp::TargetClass{});
  event.IsExecuted = false;
  event.Data.MegaMission._gap_ = 0;
  return event.Type == yrpp::EventType::MEGAMISSION &&
         event.Data.MegaMission.Destination.m_RTTI ==
             static_cast<int>(yrpp::AbstractType::Cell) &&
         yrpp::EventClass::AddEvent(event);
}

}  // namespace yrtr::backend::features::movement
