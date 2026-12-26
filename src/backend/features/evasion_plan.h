#pragma once

#include <algorithm>
#include <cmath>
#include <span>
#include <tuple>

#include "backend/features/battle_warning.h"
#include "backend/features/retreat_plan.h"

namespace yrtr::backend::features::retreat {

using Warnings = std::span<const warning::Threat>;

inline bool Confirmed(const warning::Threat& t) {
  return t.evacuate && t.frames >= 0 && t.frames <= 900 &&
         t.radius > 0 && t.radius <= 32 && Cell{t.x, t.y}.Valid();
}

inline bool Inside(Cell p, const warning::Threat& t) {
  const int x = p.x - t.x, y = p.y - t.y;
  const double radius = t.radius + 0.5;
  return x*x + y*y <= radius*radius;
}

inline bool InDanger(Cell p, Warnings warnings) {
  return std::ranges::any_of(warnings, [p](const auto& t) {
    return Confirmed(t) && Inside(p, t);
  });
}

inline bool ClearRoute(Cell from, Cell to, const Board& board, const Pressure& field,
                       int risk, Warnings warnings) {
  const auto d = to - from;
  const int n = std::max(std::abs(d.x), std::abs(d.y));
  if (n < 1 || n > 40) return false;
  for (int i = 1; i <= n; ++i) {
    const auto step = [&](int delta) { return int(std::round(double(i) * delta / n)); };
    const auto p = from + Cell{step(d.x), step(d.y)};
    if (!p.Valid() || board.Irradiated(p) || field.At(p) > risk ||
        !(i == n ? board.CanStop(p) : board.Passable(p))) return false;
    for (const auto& t : warnings)
      if (Confirmed(t) && Inside(p, t) && !Inside(from, t)) return false;
  }
  return true;
}

inline std::optional<Cell> Escape(Cell here, int speed, uint32_t id,
                                  Warnings warnings, const Board& board,
                                  const Pressure& field, std::span<const Cell> taken) {
  if (!here.Valid() || speed <= 0) return {};
  int frames = 901;
  double need = 0;
  for (const auto& t : warnings) {
    if (!Confirmed(t) || !Inside(here, t)) continue;
    frames = std::min(frames, t.frames);
    need = std::max(need, t.radius + 1.5 - std::hypot(here.x - t.x, here.y - t.y));
  }
  if (frames > 900) return {};
  const int limit = std::clamp(int(std::ceil(need)) + 4, 3, 38);
  const double budget = frames ? std::max(0, frames - 3) * double(speed) / 256 : limit;
  const int start = field.At(here);
  const auto exposure = [&](Cell p) {
    double total = 0;
    for (const auto& t : warnings) {
      if (!Confirmed(t) || !Inside(p, t)) continue;
      total += (t.radius + 1.0 - std::hypot(p.x - t.x, p.y - t.y)) / (t.frames + 10);
    }
    return total;
  };
  const double initial = exposure(here);
  std::optional<Cell> best;
  std::tuple<int, double, int, double> rank;
  for (int i = 0; i < 24; ++i) {
    const double angle = ((id + i) % 24) * (3.141592653589793 / 12);
    const double ax = std::cos(angle), ay = std::sin(angle);
    double previous = initial;
    Cell last = here;
    for (int step = 1; step <= limit; ++step) {
      const Cell p = here + Cell{int(std::round(step * ax)), int(std::round(step * ay))};
      if (p == last) continue;
      last = p;
      if (!p.Valid()) break;
      const double cost = exposure(p);
      if (cost > previous + 1e-6) break;
      previous = cost;
      if (cost >= initial) continue;
      const auto distance = std::hypot(p.x - here.x, p.y - here.y);
      const bool outside = cost == 0;
      const int risk = field.At(p);
      if (risk > start) continue;
      int crowd = 0;
      for (auto s : taken) {
        const auto d = p - s;
        if (d.x*d.x + d.y*d.y <= 2) ++crowd;
      }
      const auto score = std::tuple{outside ? (distance <= budget ? 0 : 1) : 2,
                                    cost, risk / 128 + 2*crowd, distance};
      if ((!best || score < rank) &&
          ClearRoute(here, p, board, field, start, warnings)) {
        rank = score;
        best = p;
      }
      if (outside && best && distance > budget + 2) break;
    }
  }
  return best;
}

struct Approach {
  uint32_t id = 0;
  Cell previous{};
  int seen = -1;

  bool Closing(uint32_t current, Cell here, Cell enemy, int frame) {
    const bool tracking = id == current && current && seen >= 0 &&
                          frame > seen && frame - seen <= 20;
    const auto prior = previous - here, now = enemy - here;
    id = current;
    previous = enemy;
    seen = frame;
    return tracking && prior.x*prior.x + prior.y*prior.y > now.x*now.x + now.y*now.y;
  }
};

inline std::optional<Cell> KeepRange(Cell here, Gun own, int opposing, bool reloading,
                                     bool closing, int speed, int opposing_speed,
                                     const Board& board, const Pressure& field) {
  if (!here.Valid() || !own.position.Valid() || speed <= 0 || opposing_speed <= 0 ||
      !closing || opposing <= 0 || own.range < 6 || own.range - opposing < 2 ||
      own.minimum >= own.range || own.minimum < 0) return {};
  const auto distance = [&](Cell p) {
    return std::hypot(p.x - own.position.x, p.y - own.position.y);
  };
  const double at = distance(here);
  if (at < 1 || at > own.range || at > std::max(own.minimum, opposing) + 2 ||
      (!reloading && at >= own.minimum) || (opposing_speed > 2 * speed && at < opposing))
    return {};
  const int initial = field.At(here);
  std::optional<Cell> best;
  std::tuple<int, double, double> rank;
  for (int x = -3; x <= 3; ++x) {
    for (int y = -3; y <= 3; ++y) {
      const int d2 = x*x + y*y;
      if (!d2 || d2 > 9) continue;
      const auto p = here + Cell{x,y};
      if (!p.Valid()) continue;
      const double after = distance(p);
      if (after < at + 0.9 || after < own.minimum || after > own.range ||
          after <= opposing || field.At(p) >= initial) continue;
      const auto score = std::tuple{field.At(p), std::abs(own.range - 0.5 - after),
                                    double(d2)};
      if ((!best || score < rank) && ClearRoute(here, p, board, field, initial, {})) {
        rank = score;
        best = p;
      }
    }
  }
  return best;
}

}
