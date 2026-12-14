#pragma once

#include <optional>
#include <utility>

#include "backend/features/hidden_click.h"

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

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

 private:
  struct Handlers { void* force_key; void* cell_action; void* release; };
  static Handlers ClickHandlers();
  void BindListener(bool active);

  hook::MemoryAPI* memory_;
  bool enabled_ = false;
  uint32_t epoch_ = 0;
  bool preview_ = false;
  std::optional<hidden::Click> pending_;
};

}  // namespace yrtr::backend::features
