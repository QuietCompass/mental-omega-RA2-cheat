#pragma once

#include <cstdint>
#include <span>

namespace yrpp {
class HouseClass;
class TechnoClass;
}

namespace yrtr::backend::features::air_ground {

enum class PlanResult { None, Submitted, Busy, Full, Invalid };

constexpr bool RoomForPlan(int count, int head, int tail, int shooters) {
  return count >= 0 && count < 128 && head >= 0 && head < 128 &&
         tail == ((head + count) & 127) && shooters > 0 && shooters <= 127 - count;
}

// An explicit mouse hit is authoritative, even when it is ineligible.
// Only a tunnel vehicle in the exact cell may substitute for a missing hit.
constexpr bool Candidate(bool enemy, bool direct, bool same_cell, bool tunnel,
                         bool on_map, bool underground, bool airborne) {
  return enemy && !airborne && (on_map || (tunnel && underground)) &&
         (direct || (same_cell && tunnel));
}

PlanResult SubmitPlan(yrpp::HouseClass* player, yrpp::TechnoClass* target,
                      std::span<yrpp::TechnoClass* const> shooters);

// Evidence for one source and one specific target. Cell zero is valid.
// No shot is inferred from a weapon query, mission, ammo change or timer.
struct WatchKey {
  uint32_t source = 0, target = 0;
  int x = -1, y = -1;
  bool Matches(uint32_t unit, uint32_t object, int cx, int cy) const {
    return source && source == unit && target == object &&
           (target || (x == cx && y == cy));
  }
};

}  // namespace yrtr::backend::features::air_ground
