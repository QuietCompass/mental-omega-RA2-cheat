#pragma once

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

// Keeps the local runtime input byte unlocked, suppresses presentation-only
// camera actions, and clears the local display's object-follow state. It never
// writes the scenario's synchronized UserInputLocked field or trigger state.
class ForceInput {
 public:
  explicit ForceInput(hook::MemoryAPI* memory);

  bool SetEnabled(bool enabled, bool game_active);
  void Update(bool game_active);
  bool enabled() const { return enabled_; }

 private:
  void ClearLocalControlLocks();

  hook::MemoryAPI* memory_;
  bool enabled_ = false;
};

}  // namespace yrtr::backend::features
