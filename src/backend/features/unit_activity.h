#pragma once

#include <algorithm>

#include "backend/features/native_move.h"

namespace yrtr::backend::features::activity {

// A PlanningToken is allocated even for an idle Guard. Its presence does
// not mean the unit has waypoints. Validate the token against the current
// game table before inspecting its owner or outstanding planning nodes.
template <class Unit, class Plans>
bool Idle(const Unit& u, const Plans& plans) {
  using yrpp::Mission;
  if (u.Destination || u.Target || u.NavQueue.Count ||
      u.QueuedMission == Mission::Move || u.QueuedMission == Mission::Attack ||
      u.QueuedMission == Mission::AttackMove || u.QueuedMission == Mission::QMove)
    return false;
  switch (u.CurrentMission) {
    case Mission::None:
    case Mission::Sleep:
    case Mission::Guard:
    case Mission::Area_Guard:
    case Mission::Stop:
    case Mission::Sticky: break;
    default: return false;
  }
  const auto* token = u.PlanningToken;
  return !token || (std::ranges::contains(plans, token) &&
                    token->OwnerUnit == &u && token->PlanningNodes.Count == 0);
}

// An empty harvester can keep its Harvest mission and the destination
// of a depleted field. Only this mission may retain a stale destination.
// Actual movement and cargo changes are checked by the caller.
template <class Unit, class Plans>
bool MinerAvailable(const Unit& u, const Plans& plans) {
  using yrpp::Mission;
  if (u.Target || u.NavQueue.Count || u.QueuedMission != Mission::None ||
      u.CurrentMission == Mission::Stop) return false;
  if (u.CurrentMission != Mission::Harvest) return Idle(u, plans);
  const auto* token = u.PlanningToken;
  return !token || (std::ranges::contains(plans, token) &&
                    token->OwnerUnit == &u && token->PlanningNodes.Count == 0);
}

inline bool Idle(const yrpp::FootClass& u) {
  return Idle(u, movement::Live(*yrpp::PlanningTokenClass::Array));
}
}  // namespace yrtr::backend::features::activity
