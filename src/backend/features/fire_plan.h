#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace yrtr::backend::features::fire {

struct Receipt {
  int stamp = 0, shooter = 0, target = 0;
  bool Matches(int time, int source, int goal) const {
    return shooter && stamp == time && shooter == source && target == goal;
  }
};

class Receipts {
 public:
  void Record(int slot, int stamp, int shooter, int target) {
    if (slot >= 0 && slot < int(slots_.size()))
      slots_[slot] = {stamp, shooter, target};
  }

  bool Issued(int slot, int stamp, int shooter, int target) const {
    return slot >= 0 && slot < int(slots_.size()) &&
           slots_[slot].Matches(stamp, shooter, target);
  }

 private:
  std::array<Receipt, 128> slots_{};
};

struct Input {
  int manual = 0, until = 0;
  void TakeOver(int frame, int target) {
    manual = target;
    until = frame + 90;
  }
  bool Protected(int frame, int target) const {
    return frame < until || (manual && manual == target);
  }
  bool Retain(int frame, bool pending, bool alive, bool planned, int target) const {
    return pending || (alive && (Protected(frame, target) || (manual && planned)));
  }
};

struct Assignment {
  uint32_t source = 0, target = 0;
  bool Matches(uint32_t uid, uint32_t goal) const {
    return source && target && source == uid && target == goal;
  }
};

constexpr int cell = 256;

inline int Radius(int range) {
  return std::clamp(range, 12 * cell, 24 * cell);
}

class Buildings {
 public:
  void Add(int x, int y, size_t index) {
    bins_[Bin(x) + columns * Bin(y)].push_back(index);
  }

  template <class Visit>
  void Near(int x, int y, int range, Visit visit) const {
    if (range <= 0 || bins_.empty()) return;
    const int radius = Radius(range);
    const int left = Bin(int64_t(x) - radius), right = Bin(int64_t(x) + radius);
    const int top = Bin(int64_t(y) - radius), bottom = Bin(int64_t(y) + radius);
    for (int row = top; row <= bottom; ++row) {
      for (int col = left; col <= right; ++col) {
        const auto it = bins_.find(col + columns * row);
        if (it != bins_.end())
          for (const auto index : it->second) visit(index);
      }
    }
  }

 private:
  static constexpr int width = 12 * cell, columns = (512 * cell + width - 1) / width;
  static int Bin(int64_t value) {
    return int(std::clamp<int64_t>(value, 0, 512 * cell - 1) / width);
  }
  std::unordered_map<int, std::vector<size_t>> bins_;
};

inline bool Local(int64_t origin_distance2, int64_t distance2, int range) {
  if (range <= 0 || distance2 < 0 || origin_distance2 < 0) return false;
  const int64_t radius = Radius(range);
  const int64_t reach = int64_t(range) + 4 * cell;
  return origin_distance2 <= radius * radius && distance2 <= reach * reach;
}

inline int Damage(int direct, double power, double armor, int burst, int ammo) {
  if (direct <= 0 || !(power > 0 && power <= 16) || !(armor > 0 && armor <= 16) ||
      burst <= 0 || burst > 4 || ammo == 0) return 0;
  const int shots = ammo > 0 ? std::min(ammo, burst) : burst;
  const double one = std::floor(direct * power / armor);
  return one >= 1 && one <= 1000000 ? int(one) * shots : 0;
}

struct Budget {
  int health = 0;
  bool Covered() const { return health <= 0; }
  void Book(int damage) { health -= std::clamp(damage, 0, std::max(0, health)); }
};

struct Salvo {
  Budget reserved, immediate;
  explicit Salvo(int hp) : reserved{hp}, immediate{hp} {}
  void Assign(int damage, bool ready) {
    reserved.Book(damage);
    if (ready) immediate.Book(damage);
  }
  bool Keep(int damage, bool ready = true) {
    if (immediate.Covered()) return false;
    if (ready) Assign(damage, true);
    return true;
  }
};

struct Option {
  size_t index;
  uint32_t id;
  int damage, threat;
  bool in_range;
  int64_t distance2;

  auto Score() const {
    return std::tuple{!in_range, -threat, distance2, id};
  }
};

struct Choice {
  std::optional<Option> best;
  bool covered = false, temporary = false;
  int retry_at = 0;

  bool CoolingDown(int due, int frame) {
    if (due < 0) return true;
    if (due <= frame) return false;
    if (!retry_at || due < retry_at) retry_at = due;
    return true;
  }

  void Consider(Option candidate, const Budget& budget) {
    if (!candidate.id || candidate.damage <= 0) return;
    if (budget.Covered()) {
      covered = true;
      return;
    }
    if (!best || candidate.Score() < best->Score()) best = candidate;
  }
};

struct Standby {
  int since = -1, unavailable_since = -1;

  int NextScan(const Choice& choice, int frame) {
    if (choice.retry_at > frame) {
      since = unavailable_since = -1;
      return std::min(frame + 15, choice.retry_at);
    }
    if (since < 0) since = frame;
    if (frame - since >= 360) return 0;
    if (choice.covered) {
      unavailable_since = -1;
    } else {
      if (!choice.temporary) return 0;
      if (unavailable_since < 0) unavailable_since = frame;
      if (frame - unavailable_since >= 90) return 0;
    }
    return frame + 15;
  }
};

template <class Unit, class Plans>
bool HasOrders(const Unit& unit, const Plans& plans) {
  using M = decltype(unit.CurrentMission);
  if (unit.NavQueue.Count || unit.QueuedMission != M::None || unit.Team ||
      unit.IsDeploying || unit.IsFallingDown || unit.IsImmobilized) return true;
  const auto* token = unit.PlanningToken;
  return token && (!std::ranges::contains(plans, token) ||
                   token->OwnerUnit != &unit || token->PlanningNodes.Count != 0);
}

enum class Cancellation { Release, Wait, Stop };

inline Cancellation Cancel(bool taken_over, bool pending, bool same_target) {
  if (taken_over) return Cancellation::Release;
  if (pending) return Cancellation::Wait;
  return same_target ? Cancellation::Stop : Cancellation::Release;
}

template <class Unit, class Plans>
bool CanEngage(const Unit& unit, const Plans& plans, bool demolition) {
  using M = decltype(unit.CurrentMission);
  if (unit.Destination || HasOrders(unit, plans)) return false;
  if (unit.CurrentMission != M::Guard && unit.CurrentMission != M::Sticky &&
      unit.CurrentMission != M::Attack && !(demolition &&
      (unit.CurrentMission == M::Stop || unit.CurrentMission == M::Sleep ||
       unit.CurrentMission == M::None))) return false;
  return true;
}

}
