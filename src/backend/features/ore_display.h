#pragma once

#include <chrono>
#include "backend/features/ore_plan.h"
#include "backend/features/overlay_canvas.h"

namespace yrtr::backend::features::ore {

class Hover {
 public:
  void Update(bool enabled, uint32_t epoch, bool reveal, OverlayBox blocked);
  void Clear() noexcept;
  void Draw(yrpp::DSurface* surface) const noexcept {
    if (visible_) canvas_.Draw(surface, x_, y_);
  }

 private:
  Survey survey_;
  OverlayCanvas canvas_;
  std::chrono::steady_clock::time_point next_{};
  uint32_t epoch_ = 0;
  int frame_ = -1, x_ = 0, y_ = 0, key_ = -1, value_ = 0;
  bool reveal_ = false, visible_ = false;
};

}  // namespace yrtr::backend::features::ore
