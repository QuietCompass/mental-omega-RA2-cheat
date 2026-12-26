#pragma once

#include <cstdint>

namespace yrtr::backend::features {

template<class House>
bool IsRecallEnemy(const House* owner, const House* current, const House* original) {
  if (!owner || !current || !original || owner == current || owner == original ||
      !owner->Type || owner->Defeated || owner->IsObserver()) return false;
  return !owner->IsNeutral() && !owner->IsControlledByCurrentPlayer() &&
         !current->IsAlliedWith(owner) && !owner->IsAlliedWith(current) &&
         (current == original ||
          (!original->IsAlliedWith(owner) && !owner->IsAlliedWith(original)));
}

struct AircraftRecallResult {
  int matched = 0;
  int queued = 0;
};

class AircraftRecall {
 public:
  bool IsAvailable(bool game_active, uint32_t original_house) const;
  AircraftRecallResult RecallEnemies(bool game_active, uint32_t original_house) const;
};

}
