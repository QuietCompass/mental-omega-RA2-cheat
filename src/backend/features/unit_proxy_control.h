#pragma once

#include <cstdint>

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

class UnitProxyControl {
 public:
  explicit UnitProxyControl(hook::MemoryAPI* memory);
  ~UnitProxyControl();

  void ObserveSession(uint32_t epoch, uint32_t original_house);
  bool SetEnabled(bool enabled);
  bool enabled() const { return enabled_; }

 private:
  hook::MemoryAPI* memory_;
  bool enabled_ = false;
};

}
