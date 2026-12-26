#pragma once

#include <cstdint>

#include "backend/features/radar_map.h"

namespace yrtr::backend::features {

namespace support {
struct RadarState {
  enum class Action { None, Show, Restore };
  uint32_t epoch = 0;

  Action Step(uint32_t session, bool enabled, bool ready, bool available) {
    if (epoch != session) epoch = 0;
    if (!session || !ready) return Action::None;
    if (enabled) {
      epoch = session;
      return available ? Action::None : Action::Show;
    }
    if (!epoch) return Action::None;
    epoch = 0;
    return Action::Restore;
  }
};
}

class LocalRadar {
 public:
  ~LocalRadar() { if (active_ == this) active_ = nullptr; }
  void Update(uint32_t epoch, uint32_t current_house, bool enabled);
  static void DrawMarkers() noexcept;

 private:
  void UpdateMap(uint32_t epoch, uint32_t current_house, bool enabled);
  support::RadarState state_;
  minimap::Layer map_;
  static inline LocalRadar* active_ = nullptr;
};

}
