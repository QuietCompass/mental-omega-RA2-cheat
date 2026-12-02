#pragma once

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

// Repoints only the local camera clamp's VisibleRect reads to MapRect. It does
// not execute scenario action 40 or alter map/pathfinding state.
class MapBoundary {
 public:
  explicit MapBoundary(hook::MemoryAPI* memory);

  bool SetEnabled(bool enabled);
  bool enabled() const { return enabled_; }

 private:
  hook::MemoryAPI* memory_;
  bool enabled_ = false;
};

}  // namespace yrtr::backend::features
