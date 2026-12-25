#pragma once

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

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

}
