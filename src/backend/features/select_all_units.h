#pragma once

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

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

}
