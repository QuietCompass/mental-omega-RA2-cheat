#pragma once

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

// Lets the local input layer select and issue native battlefield commands for
// another house's live units without changing HouseClass::CurrentPlayer or
// object ownership. The generated event still carries the source object's
// actual owner through the game's native command event path.
class UnitProxyControl {
 public:
  explicit UnitProxyControl(hook::MemoryAPI* memory);
  ~UnitProxyControl();

  bool SetEnabled(bool enabled);
  bool enabled() const { return enabled_; }

 private:
  hook::MemoryAPI* memory_;
  bool enabled_ = false;
};

}  // namespace yrtr::backend::features
