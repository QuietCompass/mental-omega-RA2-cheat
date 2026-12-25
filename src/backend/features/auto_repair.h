#pragma once

#include <cstdint>
#include <unordered_map>

namespace yrtr::backend::features::repair {

constexpr int kReserve = 3000;

// One native toggle per damage episode. A player can stop the wrench
// without the next periodic scan turning it back on. A failed enqueue
// (e.g. ring full) never counts as an order.
struct Episode {
  uint32_t owner = 0, type = 0;
  int seen = -1;
  bool covered = false;

  void Observe(uint32_t house, uint32_t kind, int frame, bool damaged,
               bool active, bool pending) {
    if (owner != house || type != kind || !damaged) covered = false;
    owner = house;
    type = kind;
    seen = frame;
    if (damaged && (active || pending)) covered = true;
  }
  bool Ready(bool enabled, bool eligible, long cash) const {
    return enabled && eligible && !covered && cash > kReserve;
  }
  void Submitted(bool posted) { covered |= posted; }
};

constexpr bool Eligible(bool own, bool wrench, bool garrison_enabled, bool occupied_wrench) {
  return (own && wrench) || (garrison_enabled && occupied_wrench);
}

class AutoRepair {
 public:
  void Update(uint32_t epoch, uint32_t original, bool enabled, bool garrison);
  void Clear() { *this = {}; }

 private:
  uint32_t epoch_ = 0, player_ = 0;
  int last_ = -1;
  std::unordered_map<uint32_t, Episode> episodes_;
};

}  // namespace yrtr::backend::features::repair
