#pragma once

namespace yrtr::backend::features {

struct AircraftRecallResult {
  int matched = 0;
  int queued = 0;
};

// Queues the same per-object DEPLOY event used by native input for every live,
// on-map enemy aircraft. Fighters may return to base while transports may
// deploy their passengers; the native event handler decides the exact action.
class AircraftRecall {
 public:
  bool IsAvailable(bool game_active) const;
  AircraftRecallResult RecallEnemies(bool game_active) const;
};

}  // namespace yrtr::backend::features
