#pragma once

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

// Relax adjacency and local foundation shroud checks together. Terrain and
// occupancy, visibility data and the placement event remain game-owned.
class BuildAnywhere {
 public:
  explicit BuildAnywhere(hook::MemoryAPI* memory);

  bool SetEnabled(bool enabled);
  bool enabled() const { return enabled_; }

 private:
  hook::MemoryAPI* memory_;
  bool enabled_ = false;
};

}  // namespace yrtr::backend::features
