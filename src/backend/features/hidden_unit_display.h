#pragma once

#include <optional>
#include <utility>

#include "backend/features/hidden_click.h"

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

namespace hidden {

// Runtime art decides the drawing path. A SHP body has a second visual
// check after UnitClass::DrawIt. Voxel units keep their existing renderer.
template<class Visual>
bool SupplementUnitShape(bool carried, bool warping, bool voxel, Visual hidden) {
  return !carried && !warping && !voxel && hidden();
}

}  // namespace hidden

// One panel control owns the complete display and mouse transaction. Preview events
// carry values only and never become a game selection.
class HiddenUnitDisplay {
 public:
  explicit HiddenUnitDisplay(hook::MemoryAPI* memory);
  ~HiddenUnitDisplay();
  HiddenUnitDisplay(const HiddenUnitDisplay&) = delete;
  HiddenUnitDisplay& operator=(const HiddenUnitDisplay&) = delete;

  bool SetEnabled(bool enabled);
  bool enabled() const { return enabled_; }
  void SetEpoch(uint32_t epoch) {
    if (!enabled_) epoch = 0;
    if (!epoch || epoch_ != epoch) {
      epoch_ = epoch;
      move_samples_ = 0;
      pending_.reset();
      preview_ = false;
    }
  }
  uint32_t epoch() const { return epoch_; }
  bool Pending() const { return pending_.has_value(); }
  auto Take() { return std::exchange(pending_, std::nullopt); }
  void Publish(hidden::Click click) {
    if (!epoch_) return;
    if (click.result != hidden::Result::Native || preview_ || pending_)
      pending_ = click;
  }
  void Previewing(bool active) { preview_ = active && epoch_; }

  void SetProxyControl(bool active) {
    proxy_control_ = active;
    move_samples_ = 0;
  }

  // The original game had no secondary hidden-object hit test on release.
  // Keep an already resolved empty-cell move intact while proxy control is
  // active. Never turn a different cursor action into a move.
  template <class Forward>
  bool ForwardNativeMove(bool move, bool empty_cell, bool selected, Forward forward) {
    if (!proxy_control_ || !epoch_ || !move || !empty_cell || !selected ||
        hidden::ForceCell::current) return false;
    Publish({});
    const bool sample = move_samples_ < 4;
    if (sample) ++move_samples_;
    forward(sample);
    return true;
  }

 private:
  struct Handlers { void* force_key; void* cell_action; void* release; };
  static Handlers ClickHandlers();
  void BindListener(bool active);

  hook::MemoryAPI* memory_;
  bool enabled_ = false;
  uint32_t epoch_ = 0;
  bool preview_ = false;
  bool proxy_control_ = false;
  unsigned move_samples_ = 0;
  std::optional<hidden::Click> pending_;
};

}  // namespace yrtr::backend::features
