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
}

Thresholds Thresholds::FromRules(double red, double yellow, int rank) {
  if (!(red > 0 && red < 1)) red = 0.35;
  if (!(yellow >= red && yellow < 1)) yellow = std::max(red, 0.67);
  constexpr double advance[] = {0.05, 0.07, 0.10};
  const double line = red + advance[std::clamp(rank, 0, 2)];
  return {red, yellow, std::min(yellow, std::nextafter(line, 1.0))};
}

bool Trip::Observe(Sample s, Thresholds thresholds) {
  if (!s.position.Valid() || s.health <= 0 || s.strength <= 0 || s.frame < 0) {
    *this = {};
    return false;
  }
  if (s.frame < seen) *this = {};
  if (s.frame == seen) return false;
  const bool first = seen < 0;
  const bool low = thresholds.AtRetreatLine(s.health, s.strength);
  const bool damaged = s.health < previous_hp;
  const bool quiet = !s.busy && !s.pending_order && !low &&
                     s.health >= previous_hp;
  if (!quiet) quiet_since = -1;
  else if (first || s.position != last || quiet_since < 0)
    quiet_since = s.frame;
  if (quiet && (first || s.frame - quiet_since >= kSettleFrames))
    home = s.position;
  last = s.position;
  seen = s.frame;
  previous_hp = s.health;
  const double ratio = static_cast<double>(s.health) / s.strength;
  if (ratio > thresholds.yellow || (first && !low)) {
    next_ = Trigger::Early;
    return false;
  }
  if (s.pending_order && (low || next_ == Trigger::Red)) {
    next_ = Trigger::None;
    return false;
  }
  if (!low) return false;
  const bool red = ratio <= thresholds.red;
  if (first) {
    next_ = red ? Trigger::None : Trigger::Red;
    return false;
  }
  if (!damaged || next_ == Trigger::None || (!red && !Ready())) return false;
  next_ = red ? Trigger::None : Trigger::Red;
  return true;
}

void Pressure::Add(Cell p, int radius) {
  if (!p.Valid() || radius < 0) return;
  cache_.clear();
  radius = std::min(radius, 725);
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
    if (risk >= kExposed || (risk >= here && !hot && !(origin && !risk)))
      return false;
    const Cell delta = to - current;
    const int steps = std::max(std::abs(delta.x), std::abs(delta.y));
    for (int i = 1; i < steps; ++i) {
      Cell p = current + Cell{delta.x * i / steps, delta.y * i / steps};
      const int slack = (i == 1 && here >= kExposed) ? 4 : 0;
      if ((!hot && board.Irradiated(p)) || pressure.At(p) > here + slack)
        return false;
    }
    return true;
  };
  if (selected) *selected = -1;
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

std::optional<Cell> ChooseRotation(Cell here, std::span<const Cell> attackers,
                                   std::span<const Cell> covering,
                                   std::optional<Gun> engagement,
                                   const Board& board, const Pressure& pressure) {
  if (!here.Valid() || attackers.size() < 2 || covering.empty() ||
      !std::ranges::all_of(covering, &Cell::Valid)) return {};
  if (engagement && (!engagement->position.Valid() || engagement->range <= 0 ||
                     engagement->minimum < 0 ||
                     engagement->minimum > engagement->range)) return {};
  const int danger = pressure.At(here);
  if (!danger) return {};
  double dx = 0, dy = 0;
  for (Cell enemy : attackers) {
    if (!enemy.Valid() || enemy == here) return {};
    const Cell away = here - enemy;
    const double length = std::hypot(away.x, away.y);
    dx += away.x / length;
    dy += away.y / length;
  }
  const double weight = std::hypot(dx, dy);
  if (weight < 0.5 * attackers.size()) return {};
  const auto behind = [&](Cell p) {
    const Cell d = p - here;
    return dx * d.x + dy * d.y >= 0.5 * weight * std::hypot(d.x, d.y);
  };
  std::vector<Cell> rear;
  for (Cell ally : covering) {
    if (ally != here && Distance2(ally, here) <= 36 && behind(ally))
      rear.push_back(ally);
  }
  if (rear.empty()) return {};
  const auto clear = [&](Cell delta) {
    const int steps = std::max(std::abs(delta.x), std::abs(delta.y));
    for (int i = 1; i <= steps; ++i) {
      const auto step = [=](int n) {
        return (n * i + (n < 0 ? -steps : steps) / 2) / steps;
      };
      const Cell p = here + Cell{step(delta.x), step(delta.y)};
      if (!board.CanStop(p) || board.Irradiated(p) || pressure.At(p) > danger ||
          std::ranges::contains(covering, p)) return false;
    }
    return true;
  };
  std::optional<Cell> best;
  std::tuple<bool, int, int, int> rank;
  for (int y = -4; y <= 4; ++y) {
    for (int x = -4; x <= 4; ++x) {
      const int length2 = x*x + y*y;
      if (length2 < 4 || length2 > 16) continue;
      const Cell to = here + Cell{x, y};
      if (!to.Valid() || !behind(to)) continue;
      const int risk = pressure.At(to);
      if (risk >= danger || std::ranges::any_of(attackers, [&](Cell enemy) {
            return Distance2(to, enemy) <= Distance2(here, enemy);
          })) continue;
      int gap = 17;
      for (Cell ally : rear) {
        const Cell d = ally - here;
        if (x * d.x + y * d.y > 0) gap = std::min(gap, Distance2(to, ally));
      }
      if (gap > 16) continue;
      bool out = false;
      if (engagement) {
        const int distance = Distance2(to, engagement->position);
        const int64_t lo = engagement->minimum, hi = engagement->range;
        out = distance < lo*lo || distance > hi*hi;
      }
      const auto score = std::tuple{out, risk, gap, length2};
      if ((!best || score < rank) && clear({x, y})) {
        rank = score;
        best = to;
      }
    }
  }
  return best;
}

}
