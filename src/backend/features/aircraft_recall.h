#pragma once

namespace yrtr::backend::features {

struct AircraftRecallResult {
  int matched = 0;
  int queued = 0;
};

// Queues the same per-object DEPLOY event used by native input for every live,
// on-map enemy aircraft. Active neutral paradrop transports are also included;
// they receive native IDLE then DEPLOY target events so their existing route is
// cancelled before the game handles the deployment.
class AircraftRecall {
 public:
  bool IsAvailable(bool game_active) const;
  AircraftRecallResult RecallEnemies(bool game_active) const;
};

}  // namespace yrtr::backend::features
