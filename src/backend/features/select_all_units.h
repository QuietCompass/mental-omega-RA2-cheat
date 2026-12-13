#pragma once

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

// Overrides the Selectable type flag and the two local Spawned selection gates
// only for FootClass candidates in verified input/UI paths. Buildings retain
// their native selection checks. Runtime type definitions, instance flags and
// synchronized game state are never modified.
class SelectAllUnits {
 public:
  explicit SelectAllUnits(hook::MemoryAPI* memory);

  bool SetEnabled(bool enabled);
  bool enabled() const {
    return enabled_;
  }

 private:
  hook::MemoryAPI* memory_;
  bool enabled_ = false;
};

}  // namespace yrtr::backend::features
