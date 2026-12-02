#pragma once

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

// Locally allows cloaked technos through the generic and concrete vehicle draw
// gates, submits fully Hidden infantry once after the native Ground layer,
// renders off-map tunnel units from the vanilla techno collection, and keeps
// the real type through both disguised vehicle renderer choices. The hooks
// change renderer-local choices only; they never alter cloak, disguise,
// locomotor, visibility, or map state.
class HiddenUnitDisplay {
 public:
  explicit HiddenUnitDisplay(hook::MemoryAPI* memory);

  bool SetEnabled(bool enabled);
  bool enabled() const { return enabled_; }

 private:
  hook::MemoryAPI* memory_;
  bool enabled_ = false;
};

}  // namespace yrtr::backend::features
