#pragma once

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

// Extends only the local repair-mode ownership lookup. A neutral building
// occupied by CurrentPlayer's infantry is presented to the native UI as
// locally controlled, after which the game emits its ordinary REPAIR event.
// The building and its occupants keep their real owners at all times.
class GarrisonedBuildingRepair {
 public:
  explicit GarrisonedBuildingRepair(hook::MemoryAPI* memory);

  bool SetEnabled(bool enabled);
  bool enabled() const { return enabled_; }

 private:
  hook::MemoryAPI* memory_;
  bool enabled_ = false;
};

}  // namespace yrtr::backend::features
