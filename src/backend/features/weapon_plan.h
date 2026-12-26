#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace yrtr::backend::features::weapon {

enum class Scope { ReadOnly, Model, Unit };

struct Control {
  uint32_t session = 0, takeover = 0;
  bool proxy = false;
  bool operator==(const Control&) const = default;

  constexpr Scope Access(uint32_t original, uint32_t current, uint32_t owner, bool ai) const {
    if (!original || !owner || current != (takeover ? takeover : original))
      return Scope::ReadOnly;
    if (owner == original)
      return current == original ? Scope::Model : Scope::ReadOnly;
    return session && ai && (proxy || takeover == owner) ? Scope::Unit : Scope::ReadOnly;
  }
};

struct Gun {
  int damage = 0, rof = 0, burst = 0, range = 0, minimum = 0;
  uintptr_t effect = 0;
  bool ground = false, air = false;

  bool Usable() const {
    return damage > 0 && rof > 0 && burst > 0 && burst <= 256 &&
           range > 0 && minimum >= 0 && minimum < range && effect && (ground || air);
  }

  bool Upgrade(const Gun& from) const {
    return Usable() && effect == from.effect && ground == from.ground && air == from.air &&
           burst == from.burst && damage >= from.damage && range >= from.range &&
           minimum <= from.minimum && rof < from.rof;
  }
};

inline bool Overlap(const Gun& a, const Gun& b) {
  return a.Usable() && b.Usable() && ((a.ground && b.ground) || (a.air && b.air)) &&
         a.minimum < b.range && b.minimum < a.range;
}

inline std::string StageName(int mode) {
  constexpr std::array names{"自动", "一档", "二档", "三档", "四档", "五档", "六档"};
  return mode >= 0 && mode < std::ssize(names) ? names[mode] : names[0];
}

inline std::string Option(int mode, int count, int a, int b) {
  auto label = StageName(mode);
  if (mode == count) label += "（最高）";
  label += " · 间隔 " + std::to_string(a);
  if (a != b) label += "/" + std::to_string(b);
  return label;
}

struct Stages {
  int count = 0;
  std::array<int, 6> limit{};

  bool Continuous(std::span<const Gun> slots, int up, int down) const {
    if (count < 2 || count > 6 || std::ssize(slots) < count * 2 || up <= 0 || down <= 0)
      return false;
    int start = 0;
    for (int i = 0; i < count; ++i) {
      if (limit[i] <= start || limit[i] - start <= up || limit[i] > INT32_MAX - up)
        return false;
      for (int lane = 0; lane < 2; ++lane) {
        const int slot = i * 2 + lane;
        if (!slots[slot].Usable() || (i && !slots[slot].Upgrade(slots[slot-2]))) return false;
      }
      start = limit[i];
    }
    return true;
  }

  std::optional<int> Value(int mode) const {
    if (mode < 1 || mode > count || count > 6) return {};
    const int start = mode == 1 ? 0 : limit[mode-2];
    const int end = limit[mode-1];
    if (start < 0 || end <= start || end - start < 2) return {};
    return start + (end - start) / 2;
  }

  template<class Unit>
  void Apply(Unit& unit, int mode) const {
    if (auto value = Value(mode)) {
      unit.GattlingValue = *value;
      if (unit.CurrentGattlingStage != mode-1) unit.SetCurrentWeaponStage(mode-1);
    }
  }
};

struct Attack {
  int damage = 0, burst = 0, rof = 0;
  double Score() const {
    return damage > 0 && burst > 0 && rof > 0 ? double(damage) * burst / rof : 0;
  }
};

inline int Prefer(int native, int mode, Attack primary, Attack secondary) {
  if (native < 0 || native > 1 || mode < 1 || mode > 3) return native;
  const double a = primary.Score(), b = secondary.Score();
  if (mode == 1) return a > 0 ? 0 : native;
  if (mode == 2) return b > 0 ? 1 : native;
  return a == b ? native : a > b ? 0 : 1;
}

}
