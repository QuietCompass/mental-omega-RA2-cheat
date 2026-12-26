#pragma once

#include <cstdint>
#include <optional>
#include <unordered_map>

#include "backend/features/clearing_plan.h"
#include "backend/features/rotation.h"
#include "backend/features/evasion_plan.h"
#include "backend/features/rejoin.h"

namespace yrtr::backend::features {

class AutoClear;
class FireControl;

namespace retreat {
template <class Owns, class Identify>
std::optional<int> ObserveTarget(RotationWatch& watch, int64_t now, bool first_attack,
                                 bool techno, Owns owns, Identify identify) {
  const bool automatic = (first_attack || !techno) && owns();
  if (!techno && !automatic) return {};
  const int target = identify();
  if (first_attack && !automatic) watch.Command(now, target);
  return target;
}
}

class AutoRetreat {
 public:
  void Reset();
  void Update(uint32_t epoch, uint32_t original_house,
              std::span<const warning::Threat> warnings, const FireControl& fire,
              const AutoClear& clearing);

 private:
  uint32_t epoch_ = 0;
  int frame_ = -1;
  std::unordered_map<uint32_t, retreat::Trip> trips_;
  std::unordered_map<int, int> reserved_;
  std::unordered_map<uint32_t, retreat::RotationWatch> rotation_;
  retreat::LocalRotations local_;
  clearing::Outgoing orders_;
  Rejoin rejoin_;
  int range_frame_ = -1;
  std::unordered_map<uint32_t, retreat::Approach> approaches_;
};

}
