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
  bool explosive = false, selectable = true, base = false;
};

struct Vehicle {
  std::string_view name;
  int level, cost;
  bool insignificant, ground, armed, special, explosive;
};

bool Scenery(Terrain type);
bool Building(Structure type);
bool CivilianVehicle(Vehicle type);

// Explosion= can be purely visual. Only follow current animation references,
// and treat missing links or a non-terminating chain conservatively.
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
  bool alive, immune, tagged, neutral;
  int occupants;
  bool Open() const {
    return alive && !immune && !tagged && neutral && occupants == 0;
  }
};

struct Position {
  int x, y;
  int64_t Distance2(Position p) const {
    const int64_t a = int64_t(x) - p.x, b = int64_t(y) - p.y;
    return a * a + b * b;
  }
};

struct Candidate {
  uint32_t id;
  Position position;
  bool assigned = false;
};

struct Job {
  int event_id = 0;
  uint32_t target = 0;
  int sent = 0, progress = 0, health = 0, next_scan = 0;
  int64_t closest = 0;
  bool accepted = false;
  std::unordered_map<uint32_t, int> retry;

  void Start(uint32_t id, int frame, int hp, int64_t distance);
  void Release(int frame, bool failed);
  bool Stalled(int frame, int hp, int64_t distance);
};

// A different center for every unit. Prefer separate targets already within
// reach, then the nearest more distant object. A range is never a search cap.
template <class Accept>
std::optional<size_t> Choose(const Job& job, int frame, Position center, int range,
                             std::span<const Candidate> objects, Accept accept) {
  using Score = std::tuple<bool, bool, int64_t, uint32_t, size_t>;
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

// The game can drain its outbound list between two UI ticks. A slot
// crossed by the producer counts even when several events share a timestamp.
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

// A single captured group. Source identifiers and progress survive ticks,
// never live object pointers. Outgoing native commands cancel only the
// issuing member. A selection change alone is not an order.
struct Group {
  uint32_t epoch = 0, owner = 0;
  std::unordered_map<uint32_t, Job> units;
  void TakeOver(int event_id);
  bool Matches(uint32_t current_epoch, uint32_t player) const {
    return epoch && owner && epoch == current_epoch && owner == player;
  }
};

}  // namespace yrtr::backend::features::clearing
