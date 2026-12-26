#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "backend/features/intent_lines.h"

namespace yrtr::backend::features {

namespace decoy {

struct Definition {
  std::string_view id;
  std::optional<std::string> rule, map;
};
std::vector<size_t> FindTypes(std::span<const Definition> types);
std::vector<size_t> ReadTypes();

struct Defense {
  bool cloakable, radar_invisible, selectable, insignificant, base, defense;
};
constexpr bool Pillbox(Defense d) noexcept {
  return d.cloakable && d.radar_invisible && d.selectable &&
         !d.insignificant && !d.base && d.defense;
}

struct Hazard {
  bool cloaked, insignificant, selectable, base, defense, sensor;
  bool area, disabled;
  int damage, range;
};
constexpr bool Trap(Hazard h) noexcept {
  return h.cloaked && h.insignificant && !h.selectable && !h.base &&
         (h.defense || h.sensor) && h.area && !h.disabled &&
         h.damage > 0 && h.range > 0 && h.range <= 4 * intent::kCell;
}
}

class FakeBuildings {
 public:
  void Update(bool enabled, uint64_t epoch, bool reveal);
  void Clear() noexcept;
  std::span<const disguise::Badge> Alerts() const noexcept { return alerts_; }
  std::span<const intent::DecoyMark> Badges() const noexcept { return badges_; }

 private:
  uint64_t epoch_ = 0;
  bool reveal_ = false;
  size_t type_count_ = 0;
  std::vector<size_t> slots_;
  std::chrono::steady_clock::time_point next_{};
  std::vector<intent::DecoyMark> badges_;
  std::vector<disguise::Badge> alerts_;
};

}
