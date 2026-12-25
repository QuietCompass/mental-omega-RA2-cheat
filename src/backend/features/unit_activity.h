#pragma once

#include <algorithm>

#include "backend/features/native_move.h"

namespace yrtr::backend::features::activity {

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
}
