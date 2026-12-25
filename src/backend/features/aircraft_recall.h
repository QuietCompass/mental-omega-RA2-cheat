#pragma once

namespace yrtr::backend::features {

struct AircraftRecallResult {
  int matched = 0;
  int queued = 0;
};

class AircraftRecall {
 public:
  bool IsAvailable(bool game_active) const;
  AircraftRecallResult RecallEnemies(bool game_active) const;
};

}
