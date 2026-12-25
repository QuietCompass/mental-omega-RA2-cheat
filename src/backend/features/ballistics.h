#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>

namespace yrtr::backend::features::arc {

inline constexpr int cell = 256;
struct Coord {
  int x, y, z;
  bool operator==(const Coord&) const = default;
};
struct Velocity { double x, y, z; };
struct Ground { int floor; int bridge = 0; };
struct Gun {
  Coord center, muzzle;
  int minimum, range;
  double gravity;
  bool lobber;
  int barrel = 0;
};
struct Impact { Coord at; int frames; };

constexpr bool Supported(bool arcing, bool invisible, int turn_rate, bool vertical,
                         bool dropping, bool level) noexcept {
  return arcing && !invisible && turn_rate == 0 && !vertical && !dropping && !level;
}

constexpr bool Valid(Coord c) noexcept {
  return c.x >= 0 && c.x < 512 * cell && c.y >= 0 && c.y < 512 * cell &&
         c.z >= -32768 && c.z <= 262144;
}

inline double Distance2(Coord a, Coord b) noexcept {
  const double x = double(a.x) - b.x, y = double(a.y) - b.y;
  return x*x + y*y;
}

inline bool Reachable(const Gun& gun, Coord aim) noexcept {
  const auto d = Distance2(gun.center, aim);
  const double minimum = std::max(0, gun.minimum);
  return Valid(aim) && Valid(gun.center) && gun.range > 0 &&
         d >= minimum * minimum && d <= double(gun.range) * gun.range;
}

inline Coord Origin(const Gun& gun, Coord aim) noexcept {
  auto p = gun.muzzle;
  if (gun.barrel > 0 && Valid(gun.center) && Valid(p) && Valid(aim)) {
    const double d = std::sqrt(Distance2(gun.center, aim));
    if (d > 0) {
      p.x += int(std::round((aim.x - gun.center.x) * double(gun.barrel) / d));
      p.y += int(std::round((aim.y - gun.center.y) * double(gun.barrel) / d));
    }
  }
  return p;
}

inline std::optional<Velocity> Launch(const Gun& gun, Coord aim) noexcept {
  const double g = gun.gravity;
  if (!Reachable(gun, aim) || !(g > 0 && g <= 1024)) return {};
  const auto origin = Origin(gun, aim);
  if (!Valid(origin)) return {};
  const double dx = aim.x - origin.x, dy = aim.y - origin.y;
  const double dz = aim.z - origin.z;
  const double distance = std::hypot(dx, dy);
  const int d = int(distance);
  if (!d) return {};
  const double v = int(std::sqrt(1.2 * d * g));
  if (!v) return {};
  double angle = std::atan(1.);
  if (dz <= 0) {
    const double v2 = v*v;
    const double delta = v2*v2 - g*(g*d*d + 2*dz*v2);
    if (delta < 0) return {};
    angle = std::atan((v2 + (gun.lobber ? 1 : -1)*std::sqrt(delta)) / (g*d));
  }
  constexpr double unit = -9.587672516830327e-5;
  angle = (int((angle - 1.5707963267948966) / unit) - 16383) * unit;
  const double k = v * std::cos(angle) / distance;
  return Velocity{dx*k, dy*k, v*std::sin(angle)};
}

struct NoTrace { void operator()(Coord) const noexcept {} };

template<class Terrain, class Trace = NoTrace>
std::optional<Impact> Predict(Coord p, Velocity v, double gravity,
                              Terrain& terrain, Trace trace = {}) {
  if (!Valid(p) || !(gravity > 0 && gravity <= 1024) ||
      !(std::abs(v.x) <= 32768 && std::abs(v.y) <= 32768 &&
        std::abs(v.z) <= 32768)) return {};
  for (int frame = 1; frame <= 512; ++frame) {
    const auto previous = p;
    v.z -= gravity;
    p = {int(p.x + v.x), int(p.y + v.y), int(p.z + v.z)};
    if (!Valid(p)) return {};
    const auto ground = terrain(p);
    if (!ground) return {};
    const int deck = ground->floor + ground->bridge;
    const bool crosses = ground->bridge > 0 && previous.z >= deck && p.z < deck;
    if (p.z < ground->floor || crosses) {
      p.z = crosses ? deck : ground->floor;
      return Impact{p, frame};
    }
    trace(p);
  }
  return {};
}

inline double Error(Coord a, Coord target) noexcept {
  const double z = double(a.z) - target.z;
  return Distance2(a, target) + z*z;
}

struct AllVisible { bool operator()(Coord) const noexcept { return true; } };

template<class Terrain, class CellAt, class Visible = AllVisible>
Coord Recommend(std::span<const Gun> guns, Coord target, double original,
                Terrain& terrain, CellAt cell_at, Visible visible = {}) {
  if (guns.empty() || !Valid(target) || !std::isfinite(original)) return target;
  Coord best = target;
  double score = original;
  for (int radius = 1; radius <= 4 && score > guns.size()*16.*16.; ++radius) {
    for (int y = -radius; y <= radius; ++y) {
      for (int x = -radius; x <= radius; ++x) {
        if (std::max(std::abs(x), std::abs(y)) != radius) continue;
        const auto aim = cell_at(target.x / cell + x, target.y / cell + y);
        if (!aim) continue;
        double sum = 0;
        for (const auto& gun : guns) {
          const auto v = Launch(gun, *aim);
          if (!v) { sum = score; break; }
          const auto hit = Predict(Origin(gun, *aim), *v, gun.gravity, terrain);
          if (!hit || !visible(hit->at)) { sum = score; break; }
          sum += Error(hit->at, target);
          if (sum >= score) break;
        }
        if (sum < score) { best = *aim; score = sum; }
      }
    }
  }
  return std::sqrt(original / guns.size()) - std::sqrt(score / guns.size()) >= 12
      ? best : target;
}

}
