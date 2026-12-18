#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <span>
#include <vector>

#include "backend/features/production_icon.h"
#include "backend/features/disguise_badges.h"

namespace yrpp {
class DSurface;
}

namespace yrtr::backend::features {

namespace intent {

struct Point {
  int x, y;
  bool operator==(const Point&) const = default;
};

enum class Gauge { Critical, Making, Paused, Done };
struct Bar {
  Point at;
  Gauge state;
  int step = 0;
  cameo::Thumbnail icon{};
};

enum class Mark { Assigned, Open, Blocked };
struct Marker {
  int x, y;
  Mark state = Mark::Assigned;
  bool anchor = false;
};

enum class Kind { Move, Attack, Both };
struct Line {
  Point from, to;
  Kind kind;
};

struct View {
  int x, y, width, height;
};

struct Traits {
  bool enemy, air, naval, siege;
  int range;
};

inline constexpr int kCell = 256;
inline constexpr int kLongRange = 10 * kCell;

constexpr bool Eligible(Traits unit) {
  return unit.enemy && (unit.air || unit.naval || unit.siege ||
                        unit.range > kLongRange);
}

// Values from a single live slot. Never combine an anti-air slot's range
// with another slot's ground effects, or an elite variant with a veteran.
struct SiegeSlot {
  int range = 0;
  bool ground_attack = false;
  bool indirect = false;
  int minimum = 0;
  bool area = false;
  bool walls = false;
  bool salvo = false;
  bool missile_spawn = false;
  bool high_arc = false;
  bool destroys_walls = false;
  bool extra_stage = false;
};

// The three values are sums over three standard armor classes per group,
// normalized to a base of 100. A general-purpose gun is not a siege role.
constexpr bool StructureFocused(int64_t buildings, int64_t infantry,
                                int64_t vehicles) noexcept {
  return buildings >= 150 && 4 * buildings > 5 * std::max(infantry, vehicles);
}

constexpr bool SiegeSlotMatches(SiegeSlot slot, bool deploy_to_fire,
                               bool deployed, bool structure_focused) noexcept {
  if (!slot.ground_attack || slot.range <= 0) return false;
  if (slot.missile_spawn || deploy_to_fire || (deployed && slot.range > kLongRange))
    return true;
  // Exclude contact demolition from the indirect-fire / armor heuristics.
  if (slot.range <= 2 * kCell) return false;
  if (structure_focused) return true;
  // A grenade arc or a tank's splash by itself is insufficient. A large
  // dead zone is useful evidence for either indirect fire or a barrage.
  const bool stand_off = slot.minimum >= 2 * kCell;
  if (stand_off && slot.area && slot.walls && slot.salvo) return true;
  if (!slot.indirect) return false;
  if (slot.minimum > 0 && (slot.high_arc || slot.destroys_walls || stand_off))
    return slot.area || slot.walls;
  // A secondary support shot can have no dead zone. Do not classify a
  // staged tank by the high-arc visual of a later burst alone.
  return slot.high_arc && slot.area && slot.walls && !slot.extra_stage;
}

// World pixel positions, independent of camera and of game object lifetimes.
void Append(std::vector<Line>& lines, Point from, const Point* attack,
            const Point* move);
void Paint(std::span<uint16_t> surface, int stride, View bounds, Point camera,
           bool rgb565, std::span<const Line> lines,
           std::span<const Marker> markers = {},
           std::span<const Point> badges = {},
           std::span<const Bar> bars = {},
           std::span<const disguise::Badge> alerts = {}) noexcept;

}  // namespace intent

class IntentLines {
 public:
  void Update(bool enabled, uint64_t epoch);
  void Clear() noexcept;
  void Draw(yrpp::DSurface* surface,
            std::span<const intent::Marker> markers = {},
            std::span<const intent::Point> badges = {},
            std::span<const intent::Bar> bars = {},
            std::span<const disguise::Badge> alerts = {}) const noexcept;

 private:
  uint64_t epoch_ = 0;
  std::chrono::steady_clock::time_point next_{};
  std::vector<intent::Line> lines_;
};

}  // namespace yrtr::backend::features
