#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "backend/features/overlay_model.h"

namespace yrpp {
class DSurface;
}

namespace yrtr::backend::features {

// Main-thread only. The render path owns no GDI resources or game pointers.
class OverlayCanvas {
 public:
  void Prepare(const OverlayFrame& frame);
  bool Draw(yrpp::DSurface* surface, int x, int y) const noexcept;

  // Top-down, tightly packed PixelWidth() * PixelHeight() pixels. This entry
  // point can run in a standalone Win32 preview without loading the game.
  // Returns an empty vector if the format or GDI drawing is unavailable.
  static std::vector<uint16_t> Rasterize(const OverlayFrame& frame,
                                         uint16_t red_mask = 0xF800,
                                         uint16_t green_mask = 0x07E0,
                                         uint16_t blue_mask = 0x001F);

 private:
  std::optional<OverlayFrame> frame_;
  std::array<uint16_t, 3> masks_{};
  std::vector<uint16_t> pixels_;
};

}  // namespace yrtr::backend::features
