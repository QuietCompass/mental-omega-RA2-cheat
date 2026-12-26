#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

#include "backend/features/retreat_plan.h"

namespace yrtr::backend::features::retreat {

struct MoveReceipt {
  int slot = -1, stamp = 0, destination = 0;
  bool Matches(int index, int time, int dest) const {
    return slot >= 0 && slot == index && stamp == time && destination == dest;
  }
};

class RotationWatch {
 public:
  int seen = -1;
  int event_id = 0;
  MoveReceipt move;

  int Observe(int frame, int64_t now, int hp, int strength) {
    if (frame == seen) return 0;
    const bool fresh = seen < 0 || frame < seen || strength != strength_ || now < last_;
    if (fresh) {
      *this = {};
      strength_ = strength;
    }
    seen = frame;
    const int previous = hp_;
    hp_ = hp;
    const bool gap = now - last_ > 1000;
    last_ = now;
    if (gap) drops_.clear();
    if (fresh || gap || hp <= 0 || strength <= 0 || previous <= hp) return 0;
    std::erase_if(drops_, [now](auto d) { return now - d.when > 1000; });
    drops_.push_back({now, previous});
    int peak = previous;
    for (auto d : drops_) peak = std::max(peak, d.before);
    const int loss = peak - hp;
    return int64_t(loss) * 100 >= int64_t(strength) * 15 ? loss : 0;
  }

  void Command(int64_t now, int target) {
    manual_until_ = pause_until_ = now + 3000;
    escape_until_ = 0;
    ordered_target_ = target;
    drops_.clear();
  }

  bool CanYield(int64_t now, int target) const {
    return now >= pause_until_ && (!ordered_target_ || ordered_target_ != target);
  }

  bool PlayerControl(int64_t now, int target) const {
    return now < manual_until_ || (target && target == ordered_target_);
  }

  bool Escaping(int64_t now) const { return now < escape_until_; }

  void Sent(int64_t now, MoveReceipt receipt, bool escape = false) {
    pause_until_ = now + 3000;
    escape_until_ = escape ? now + 1800 : 0;
    drops_.clear();
    move = receipt;
  }

 private:
  struct Drop { int64_t when; int before; };
  int hp_ = 0, strength_ = 0, ordered_target_ = 0;
  int64_t last_ = 0, pause_until_ = 0, manual_until_ = 0, escape_until_ = 0;
  std::vector<Drop> drops_;
};

inline bool Nearby(Cell a, Cell b, int radius) {
  const auto d = a - b;
  return d.x * d.x + d.y * d.y <= radius * radius;
}

struct LocalRotations {
  struct Move { Cell from, to; int64_t when; };
  std::vector<Move> recent;

  void Expire(int64_t now) {
    std::erase_if(recent, [now](auto m) { return now - m.when >= 1000; });
  }

  bool Busy(Cell p) const {
    return std::ranges::any_of(recent, [p](const auto& m) {
      return Nearby(p, m.from, 6) || Nearby(p, m.to, 6);
    });
  }
};

template <class FireError>
constexpr bool CanEngage(FireError state, bool withdrawing) {
  return state == FireError::OK || state == FireError::REARM ||
         (withdrawing && (state == FireError::FACING || state == FireError::ROTATING ||
                          state == FireError::RANGE));
}

template <class Unit, class Plans>
bool CanShortMove(const Unit& unit, const Plans& plans) {
  using Mission = decltype(unit.CurrentMission);
  if (unit.Destination || unit.NavQueue.Count || unit.QueuedMission != Mission::None)
    return false;
  if (unit.CurrentMission != Mission::Guard && unit.CurrentMission != Mission::Sticky &&
      unit.CurrentMission != Mission::Attack) return false;
  const auto* token = unit.PlanningToken;
  return !token || (std::ranges::contains(plans, token) &&
                    token->OwnerUnit == &unit && token->PlanningNodes.Count == 0);
}

}
