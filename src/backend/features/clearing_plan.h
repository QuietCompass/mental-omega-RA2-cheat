#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace yrtr::backend::features::clearing {

struct Terrain {
  std::string_view name;
  bool water, ore, vein;
};

struct Structure {
  std::string_view name;
  bool nominal, insignificant, garrisonable;
  int level;
  bool capturable, bridge, facility;
  bool explosive = false, selectable = true, base = false, wall = false;
};

struct Vehicle {
  std::string_view name;
  int level, cost;
  bool insignificant, ground, armed, special, explosive;
};

bool WallType(std::string_view name, bool native_wall);
bool Scenery(Terrain type);
bool Building(Structure type);
bool CivilianVehicle(Vehicle type);

template <class Effect>
bool UnsafeEffect(const Effect* effect, std::span<Effect* const> live) {
  if (!effect) return true;
  int remaining = 16;
  for (; effect; effect = effect->Next) {
    if (!remaining-- || !std::ranges::contains(live, effect) ||
        !(effect->Damage <= 0)) return true;
  }
  return false;
}

struct Status {
  bool alive, immune, tagged, owner_allowed;
  int occupants;
  bool Open() const {
    return alive && !immune && !tagged && owner_allowed && occupants == 0;
  }
};

struct Position {
  int x, y;
  int64_t Distance2(Position p) const {
    const int64_t a = int64_t(x) - p.x, b = int64_t(y) - p.y;
    return a * a + b * b;
  }
};

using TargetKey = uint64_t;
constexpr TargetKey WallKey(int cell, int type) {
  return ((TargetKey(type) + 1) << 32) | uint32_t(cell);
}
constexpr bool IsCellWall(TargetKey key) { return (key >> 32) != 0; }
constexpr int WallCell(TargetKey key) { return int(uint32_t(key)); }
constexpr int WallOverlay(TargetKey key) { return int((key >> 32) - 1); }

template <class House>
bool WallOwner(int index, const House* player, std::span<House* const> houses) {
  if (!player || houses.empty()) return false;
  if (index == -1) return true;
  if (index < 0 || index >= std::ssize(houses)) return false;
  const auto* owner = houses[index];
  return owner && owner->ArrayIndex == index && owner != player &&
         !owner->IsObserver() && !player->IsAlliedWith(owner) &&
         !owner->IsAlliedWith(player);
}

constexpr bool BreaksWall(bool wall, bool absolute, bool wood, bool wooden) {
  return wall || absolute || (wood && wooden);
}

constexpr int WallHealth(unsigned char data) { return 15 - (data >> 4); }

class WallIndex {
 public:
  static constexpr int kStripes = 32;
  template <class Test>
  void Refresh(int count, Test test) {
    const bool seed = count != count_;
    count_ = count;
    for (int n = 0; n < (seed ? kStripes : 1); ++n) {
      auto& keys = stripes_[next_];
      keys.clear();
      const int end = count * (next_ + 1) / kStripes;
      for (int i = count * next_ / kStripes; i < end; ++i)
        if (test(i)) keys.push_back(i);
      next_ = (next_ + 1) % kStripes;
    }
  }
  template <class Visit>
  void Each(Visit visit) const {
    for (const auto& keys : stripes_)
      for (int key : keys) visit(key);
  }
 private:
  int count_ = 0, next_ = 0;
  std::array<std::vector<int>, kStripes> stripes_;
};

struct Candidate {
  TargetKey id;
  Position position;
  bool assigned = false;
};

enum class RetryPolicy { Repeat, Once };

struct Job {
  int event_id = 0;
  TargetKey target = 0;
  int sent = 0, progress = 0, health = 0, next_scan = 0;
  int64_t closest = 0;
  bool accepted = false;
  std::unordered_map<TargetKey, int> retry;

  void Start(TargetKey id, int frame, int hp, int64_t distance);
  void Release(int frame, bool failed, RetryPolicy policy = RetryPolicy::Repeat);
  bool Stalled(int frame, int hp, int64_t distance);
};

template <class Accept>
std::optional<size_t> Choose(const Job& job, int frame, Position center, int range,
                             std::span<const Candidate> objects, Accept accept) {
  using Score = std::tuple<bool, bool, int64_t, TargetKey, size_t>;
  std::vector<Score> scores;
  scores.reserve(objects.size());
  for (size_t i = 0; i < objects.size(); ++i) {
    const auto& c = objects[i];
    if (const auto it = job.retry.find(c.id); it != job.retry.end() && frame < it->second)
      continue;
    const auto d = center.Distance2(c.position);
    const bool outside = d > int64_t(range) * range;
    scores.emplace_back(outside, !outside && c.assigned, d, c.id, i);
  }
  std::ranges::make_heap(scores, std::greater{});
  while (!scores.empty()) {
    const auto i = std::get<4>(scores.front());
    if (accept(i)) return i;
    std::ranges::pop_heap(scores, std::greater{});
    scores.pop_back();
  }
  return {};
}

struct Outgoing {
  std::array<int, 128> times{};
  int tail = -1;
  template <class Visit>
  void Read(int current, std::span<const int, 128> ticks, bool baseline, Visit visit) {
    for (int i = 0; i < 128; ++i) {
      const bool passed = ((i - tail) & 127) < ((current - tail) & 127);
      if (!baseline && tail >= 0 && (passed || times[i] != ticks[i])) visit(i);
      times[i] = ticks[i];
    }
    tail = current;
  }
};

struct Group {
  uint32_t epoch = 0, owner = 0;
  std::unordered_map<uint32_t, Job> units;
  void TakeOver(int event_id);
  bool Matches(uint32_t current_epoch, uint32_t player) const {
    return epoch && owner && epoch == current_epoch && owner == player;
  }
};

}
