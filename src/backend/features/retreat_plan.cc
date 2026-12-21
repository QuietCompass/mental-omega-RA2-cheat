#include "backend/features/retreat_plan.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>

namespace yrtr::backend::features::retreat {
namespace {
int Distance2(Cell a, Cell b) {
  const Cell d = a - b;
  return d.x * d.x + d.y * d.y;
}

constexpr int kMargin = 5;
constexpr int kExposed = 1024;
constexpr int kSettleFrames = 90;
}  // namespace

Thresholds Thresholds::FromRules(double red, double yellow) {
  if (!(red > 0 && red < 1)) red = 0.35;
  if (!(yellow >= red && yellow < 1)) yellow = std::max(red, 0.67);
  return {red, yellow};
}

bool Trip::Observe(Sample s, Thresholds thresholds) {
  if (!s.position.Valid() || s.health <= 0 || s.strength <= 0 || s.frame < 0) {
    *this = {};
    return false;
  }
  if (s.frame < seen) *this = {};
  if (s.frame == seen) return false;
  const bool first = seen < 0;
  const double ratio = static_cast<double>(s.health) / s.strength;
  const bool red = ratio <= thresholds.red;
  const bool quiet = !s.busy && !s.pending_order && !red &&
                     s.health >= previous_hp;
  if (!quiet) quiet_since = -1;
  else if (first || s.position != last || quiet_since < 0)
    quiet_since = s.frame;
  // Stopping briefly to fire or wait for the next waypoint does not end
  // an excursion. Enabling in transit cannot recover a historical origin.
  if (quiet && (first || s.frame - quiet_since >= kSettleFrames))
    home = s.position;
  last = s.position;
  seen = s.frame;
  previous_hp = s.health;
  if (first) armed = !red;
  if (ratio > thresholds.yellow) armed = true;
  if (!armed || !red) return false;
  armed = false;  // Consume the crossing even if the player takes over.
  return !s.pending_order;
}

void Pressure::Add(Cell p, int radius) {
  if (!p.Valid() || radius < 0) return;
  cache_.clear();
  radius = std::min(radius, 725);
  // Some scenario types have a map-wide range. Store those once instead
  // of allocating an entry in every spatial bin on the 32-bit game heap.
  if (radius > 48) {
    wide_.push_back({p, radius});
    return;
  }
  const int edge = radius + kMargin;
  auto bin = [](int x) { return std::clamp(x, 0, 511) / 16; };
  for (int y = bin(p.y - edge); y <= bin(p.y + edge); ++y)
    for (int x = bin(p.x - edge); x <= bin(p.x + edge); ++x)
      bins_[y * kSide + x].push_back({p, radius});
}

void Pressure::UseCache() {
  if (cache_.empty()) cache_.resize(4096);
}

int Pressure::At(Cell p) const {
  if (cache_.empty() || !p.Valid()) return Raw(p);
  // Keep only the score. Passability and reservations vary by unit.
  const int key = p.Key();
  auto& slot = cache_[(static_cast<uint32_t>(key) * 2654435761u) >> 20];
  if (slot.key != key) slot = Entry{key, Raw(p)};
  return slot.value;
}

int Pressure::Raw(Cell p) const {
  if (!p.Valid()) return std::numeric_limits<int>::max();
  int risk = 0;
  auto add = [&](const Source& source) {
    const int r = source.radius;
    const int d = Distance2(source.center, p);
    const int outer = (r + kMargin) * (r + kMargin);
    if (d > outer) return;
    // A tile in range is worse than a nearby one just outside range.
    risk += (d <= r * r ? kExposed : 0) + 1 + 255 * (outer - d) / outer;
  };
  for (const auto& source : bins_[p.y / 16 * kSide + p.x / 16]) add(source);
  for (const auto& source : wide_) add(source);
  return risk;
}

std::optional<Cell> Choose(Cell current, std::optional<Cell> home,
                           const Board& board, const Pressure& pressure,
                           std::span<const Service> services, int* selected) {
  if (!current.Valid()) return {};
  if (home && !home->Valid()) home.reset();
  const int here = pressure.At(current);
  const bool hot = board.Irradiated(current);
  auto viable = [&](Cell to, bool origin) {
    if (!to.Valid() || to == current || !board.CanStop(to) ||
        board.Irradiated(to)) return false;
    const int risk = pressure.At(to);
    // Never choose another exposed tile. With no threat evidence, only
    // return to a known safe origin or an empty tile immediately beside it.
    if (risk >= kExposed || (risk >= here && !hot && !(origin && !risk)))
      return false;
    // Sample the direct corridor only. The engine owns the actual route.
    const Cell delta = to - current;
    const int steps = std::max(std::abs(delta.x), std::abs(delta.y));
    for (int i = 1; i < steps; ++i) {
      Cell p = current + Cell{delta.x * i / steps, delta.y * i / steps};
      // Sliding past a diagonally adjacent source at a map corner can
      // require one orthogonal step with a tiny rise in proximity.
      const int slack = (i == 1 && here >= kExposed) ? 4 : 0;
      if ((!hot && board.Irradiated(p)) || pressure.At(p) > here + slack)
        return false;
    }
    return true;
  };
  if (selected) *selected = -1;
  // The center and the actual parking cell must both be outside enemy
  // pressure. Sample the approach with the same rule as an ordinary retreat.
  int best_service = -1;
  std::optional<Cell> stop;
  int best_distance = std::numeric_limits<int>::max();
  for (int i = 0; i < std::ssize(services); ++i) {
    const auto& s = services[i];
    if (!s.at.Valid() || pressure.At(s.at) || board.Irradiated(s.at)) continue;
    const int r = std::clamp(s.radius, 1, 12);
    for (int y = -r; y <= r; ++y)
      for (int x = -r; x <= r; ++x) {
        if ((!x && !y) || x*x+y*y > r*r) continue;
        const auto to = s.at + Cell{x,y};
        const int distance = Distance2(current, to);
        if (distance >= best_distance || !to.Valid() || pressure.At(to) ||
            !viable(to, true)) continue;
        best_distance = distance;
        best_service = i;
        stop = to;
      }
  }
  if (stop) {
    if (selected) *selected = best_service;
    return stop;
  }
  if (home && viable(*home, true)) return home;
  // A blocked departure tile is common after production or for a group.
  // Offset around it only when it is itself calm.
  if (home && !pressure.At(*home) && !board.Irradiated(*home) &&
      Distance2(*home, current) > 4) {
    for (int d = 1; d <= 2; ++d)
      for (int y = -d; y <= d; ++y)
        for (int x = -d; x <= d; ++x) {
          Cell to = *home + Cell{x, y};
          if (std::max(std::abs(x), std::abs(y)) == d &&
              !pressure.At(to) && viable(to, true)) return to;
        }
  }
  if (!here && !hot) return {};
  std::optional<Cell> best;
  std::tuple<int, int, int> rank;
  // Bounded search in 16 directions. Prefer less danger, then a shorter
  // move, breaking ties toward home. Never issue a blind move.
  constexpr Cell directions[] = {
      {2,0}, {2,1}, {2,2}, {1,2}, {0,2}, {-1,2}, {-2,2}, {-2,1},
      {-2,0}, {-2,-1}, {-2,-2}, {-1,-2}, {0,-2}, {1,-2}, {2,-2}, {2,-1}};
  for (const int step : {2, 3, 4, 6, 8, 12}) {
    for (Cell v : directions) {
      Cell to = current + Cell{step * v.x, step * v.y};
      if (!to.Valid()) continue;
      auto score = std::tuple{pressure.At(to), Distance2(current, to),
                              home ? Distance2(*home, to) : 0};
      if ((!best || score < rank) && viable(to, false)) {
        best = to;
        rank = score;
      }
    }
  }
  return best;
}

}  // namespace yrtr::backend::features::retreat
