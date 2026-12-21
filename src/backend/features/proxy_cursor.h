#pragma once

#include <span>

#include "backend/features/native_move.h"

namespace yrtr::backend::features::proxy {
using yrpp::Action;

struct GroupResult {
  Action action;
  int checked = 0;
  bool complete = false;
};

// The game chooses one representative for the cursor, but dispatches to
// each member. Preserve every usable result and every special cursor.
constexpr bool NeedsGroup(Action action) {
  return action == Action::None || action == Action::NoMove;
}

constexpr bool Useful(Action action, bool object) {
  if (!object) return action == Action::Move || action == Action::Attack;
  return action == Action::Attack || action == Action::Enter || action == Action::Capture;
}

// Check the whole selection before consulting an alternative. The returned
// action must come from a selected member's own query with the same target.
template <class T, class Valid, class Query>
GroupResult Resolve(Action original, bool object, const T* leader,
                    std::span<T* const> selected, Valid valid, Query query) {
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
    if (Useful(action, object)) {
      result.action = action;
      break;
    }
  }
  return result;
}
}  // namespace yrtr::backend::features::proxy
