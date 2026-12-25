#pragma once

#include <cstdint>
#include <string>

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features::air_ground {

// A projectile flag alone also matches scanners, dummy weapons and repairs.
struct Slot {
  bool damaging = false, air = false, ground = false;
};

struct Arsenal {
  bool air = false;
  void Add(Slot slot) { air |= slot.damaging && slot.air; }
  bool Trial(bool land_blocked, Slot selected) const {
    return air && (land_blocked || !selected.damaging || !selected.ground);
  }
};

struct Input {
  bool ctrl, other_modifier, plain_map, simulated, visible, land;
};
constexpr bool Eligible(Input i) {
  return i.ctrl && !i.other_modifier && i.plain_map && !i.simulated &&
         i.visible && i.land;
}

enum class Route { Native, Attack, Ignore };
constexpr Route Resolve(bool trial, bool move, bool mixed_trial) {
  if (trial) return Route::Attack;
  // An unarmed member must not drive into the bombardment cell.
  return move && mixed_trial ? Route::Ignore : Route::Native;
}

struct Report {
  int tried = 0, converted = 0, accepted = 0, queued = 0;
  int placeholder = 0, restricted = 0;
  int slot = -1, error = -1, x = 0, y = 0;
  char unit[25] = {}, chosen[25] = {}, anti_air[25] = {};
  void Begin(int cx, int cy, int index, bool changed, bool empty, int reason);
  void Finish(bool handled, bool posted);
  std::wstring Text() const;
};

#ifdef YRTR_INERT_HOOK_TEST
bool VerifyInputAdapters();
#endif

class GroundFire {
 public:
  explicit GroundFire(hook::MemoryAPI& memory) : memory_(memory) {}
  ~GroundFire();
  bool SetEnabled(bool enabled);
  void Sync(uint32_t epoch, uint32_t player, bool reveal);
  std::wstring TakeNotice();

 private:
  hook::MemoryAPI& memory_;
  bool enabled_ = false;
};
}  // namespace yrtr::backend::features::air_ground
