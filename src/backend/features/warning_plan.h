#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <tuple>
#include <utility>

#include "backend/features/battle_warning.h"

namespace yrtr::backend::features::warning {

enum class Kind {
  Other, Missile, Storm, Domination, EMP, Airborne, Airstrike, Scout,
  Pods, Delivery, Warhead, Shift, Seeker, Support
};

inline std::wstring_view SkillTitle(std::wstring_view value) {
  const auto first = value.find_first_not_of(L" \t\r\n");
  if (first == value.npos) return {};
  value.remove_prefix(first);
  value = value.substr(0, value.find_first_of(L"\r\n\t"));
  if (value.starts_with(L"MISSING:")) return {};
  return value.substr(0, std::min<size_t>(14, value.find_last_not_of(L' ') + 1));
}

inline Kind Category(std::string_view type, std::string_view mission) {
  if (type == "multimissile") return Kind::Missile;
  if (type == "lightningstorm") return Kind::Storm;
  if (type == "psychicdominator") return Kind::Domination;
  if (type == "empulse") return Kind::EMP;
  if (type == "paradrop" || type == "amerparadrop") return Kind::Airborne;
  if (type == "spyplane") return mission == "attack" ? Kind::Airstrike : Kind::Scout;
  if (type == "droppod") return Kind::Pods;
  if (type == "unitdelivery") return Kind::Delivery;
  if (type == "genericwarhead") return Kind::Warhead;
  if (type == "chronowarp" || type == "chronosphere") return Kind::Shift;
  if (type == "hunterseeker") return Kind::Seeker;
  return type.empty() ? Kind::Other : Kind::Support;
}

inline bool NoEffect(Kind kind, std::string_view affects, int damage) {
  return kind == Kind::Warhead && affects == "none" && damage == 0;
}

inline bool HarmfulEffect(int damage, bool hits_enemies, bool captures) {
  return captures || (hits_enemies && damage > 0);
}

inline bool ValidPosition(int x, int y) {
  return x >= 0 && y >= 0 && x < 512 && y < 512 && (x || y);
}

inline bool LocalArea(double radius) {
  return std::isfinite(radius) && radius > 0 && radius <= 32;
}

template<class Unit, class Surface>
bool Parachuting(const Unit& unit, bool mobile_ground, Surface surface) {
  if (!mobile_ground || !unit.HasParachute || !unit.IsFallingDown || unit.FallRate >= 0 ||
      unit.IsABomb || unit.IsOnFloor()) return false;
  const auto floor = surface();
  return floor && unit.Location.Z > *floor;
}

template<class Mission>
constexpr bool ParadropFlight(bool aircraft, Mission mission) {
  return aircraft && (mission == Mission::ParadropApproach || mission == Mission::ParadropOverfly);
}

inline bool NotifyCast(Kind kind, int age) {
  return kind != Kind::Support && kind != Kind::Other && age >= 0 && age <= 42;
}

inline bool StormTiming(int age, int delay, int wait) {
  if (age < 0 || age > 9012 || delay < 0 || delay > 9000 || wait < 0 || wait > 9000)
    return false;
  return std::abs(age + wait - delay) <= 12;
}

inline int AnimationFrames(int end, int percent, int value, int rate) {
  if (end <= 0 || end >= 10000 || percent <= 0 || percent > 100 ||
      value < 0 || rate <= 0 || rate >= 300) return -1;
  const int count = (end * percent + 99) / 100 - value;
  return count > 0 ? count * rate : -1;
}

struct MissilePath {
  uint32_t owner = 0, payload = 0;
  int observed = -1;

  bool Recent(int frame) const {
    return owner && observed >= 0 && frame >= observed && frame - observed <= 240;
  }

  bool Match(int frame, uint32_t id) {
    if (!Recent(frame) || !id || (payload && payload != id)) return false;
    payload = id;
    observed = frame;
    return true;
  }
};

inline int Remaining(int frame, int start, int duration) {
  if (start < 0 || frame < start || duration <= 0 || duration > 1000000) return -1;
  return std::max(0, duration - (frame - start));
}

struct ChargeSample {
  int start = -1, left = -1;
  bool ready = false;

  bool Restarted(ChargeSample next, int frame) const {
    if (next.ready || next.left <= 0 || next.start == start ||
        next.start < 0 || next.start > frame || frame - next.start > 8) return false;
    return ready || (left >= 0 && left <= 3 && next.left > 3);
  }
};

inline int TravelFrames(double distance, double closing_speed) {
  if (!std::isfinite(distance) || !std::isfinite(closing_speed) ||
      distance < 0 || closing_speed < 1 || closing_speed > 8192) return -1;
  const double frames = std::ceil(distance / closing_speed);
  return frames <= 3600 ? static_cast<int>(frames) : -1;
}

inline int FallFrames(double height, double speed, double acceleration) {
  if (!std::isfinite(height) || !std::isfinite(speed) || !std::isfinite(acceleration) ||
      height <= 0 || height > 262144 || speed < 0 || speed > 8192 ||
      acceleration < 0 || acceleration > 1024) return -1;
  if (acceleration == 0) return TravelFrames(height, speed);
  const double v = speed + 0.5 * acceleration;
  const double mean = (v + std::sqrt(v*v + 2 * acceleration * height)) * 0.5;
  return TravelFrames(height, mean);
}

struct Flight {
  int frame = -1, x = 0, y = 0, z = 0;
  int Arrival(const Flight& current, int dest_x, int dest_y) const {
    if (frame < 0 || current.frame <= frame) return -1;
    const int dt = current.frame - frame;
    if (dt > 16) return -1;
    const auto distance = [&](const Flight& f) {
      return std::hypot(double(f.x) - dest_x, double(f.y) - dest_y);
    };
    const double left = distance(current);
    return TravelFrames(left, (distance(*this) - left) / dt);
  }
};

struct Blast {
  bool enemy, friendly_fire, certain, dispersed;
  int damage;
  double radius;
  int frames;

  bool Dangerous() const {
    return (enemy || friendly_fire) && certain && !dispersed && damage > 0 &&
           LocalArea(radius) && radius >= 1.5 && frames > 0 && frames <= 900;
  }
};

inline void Consolidate(std::vector<Threat>& items) {
  std::erase_if(items, [](const Threat& t) {
    return !ValidPosition(t.x, t.y) || !LocalArea(t.radius) || t.label.empty();
  });
  for (auto& t : items)
    if (t.frames < 0) t.evacuate = false;
  const auto key = [](const Threat& t) {
    return std::tie(t.x, t.y, t.label, t.evacuate, t.warhead_id);
  };
  std::ranges::sort(items, [&](const Threat& a, const Threat& b) {
    if (key(a) != key(b)) return key(a) < key(b);
    if (a.radius != b.radius) return a.radius > b.radius;
    if (a.frames != b.frames) return unsigned(a.frames) < unsigned(b.frames);
    return a.damage > b.damage;
  });
  items.erase(std::ranges::unique(items, {}, key).begin(), items.end());
  std::ranges::sort(items, [](const Threat& a, const Threat& b) {
    if (a.evacuate != b.evacuate) return a.evacuate;
    if (a.frames != b.frames) return unsigned(a.frames) < unsigned(b.frames);
    return a.radius > b.radius;
  });
  if (items.size() > 128) items.resize(128);
}

}
