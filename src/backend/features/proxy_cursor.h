#pragma once

#include <span>

#include "backend/features/native_move.h"

namespace yrtr::backend::features::proxy {
using yrpp::Action;

template <class House, class Unit, class Selected, class Enemy>
bool InfantryCellControl(const House* house, const Unit* source,
                         Selected selected, Enemy enemy) {
  if (!house) return false;
  if (house->IsControlledByCurrentPlayer()) return true;
  return source && source->Owner == house && selected(source) && enemy(house);
}

constexpr bool NativeGroundGroup(bool ground, bool original_player, bool controlled) {
  return ground && original_player && controlled;
}

struct VehicleState {
  Action action = Action::None;
  bool controlled = false, disabled = false, immobilized = false, deployed = false;
  bool fog = false, plain = false, forced = false;
  bool operator==(const VehicleState&) const = default;
};

struct VehicleTrace {
  static constexpr int kLimit = 16;
  int remaining = kLimit;
  VehicleState last{};

  bool Record(VehicleState sample) {
    if (!remaining || (remaining < kLimit && last == sample)) return false;
    last = sample;
    --remaining;
    return true;
  }
};

struct GroupResult {
  Action action;
  int checked = 0;
  bool complete = false;
};

constexpr bool NeedsGroup(Action action) {
  return action == Action::None || action == Action::NoMove;
}

constexpr bool Useful(Action action, bool object) {
  if (!object) return action == Action::Move || action == Action::Attack;
  return action == Action::Attack || action == Action::Enter || action == Action::Capture;
}

template <class T, class Valid, class Query>
GroupResult Resolve(Action original, bool object, const T* leader,
                    std::span<T* const> selected, Valid valid, Query query,
                    bool move_only = false) {
  GroupResult result{original};
  if (!leader || selected.size() < 2 || !NeedsGroup(original)) return result;
  bool found = false;
  for (const auto* item : selected) {
    if (!item || !valid(item)) return result;
    found |= item == leader;
  }
  if (!found) return result;
  result.complete = true;
  for (const auto* item : selected) {
    if (item == leader) continue;
    ++result.checked;
    const auto action = query(item);
    if (move_only ? action == Action::Move : Useful(action, object)) {
      result.action = action;
      break;
    }
  }
  return result;
}
}
