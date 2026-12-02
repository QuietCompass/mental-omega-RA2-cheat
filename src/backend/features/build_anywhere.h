#pragma once

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

// Removes only the player's base-adjacency requirement. Terrain compatibility
// remains entirely in the game's original placement path.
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
