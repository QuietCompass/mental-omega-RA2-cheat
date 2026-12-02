#include "backend/features/map_boundary.h"

#include <array>
#include <cstdint>

#include "backend/hook/hook_point.h"
#include "backend/hook/memory_api.h"
#include "base/logging.h"

namespace yrtr::backend::features {
namespace {

constexpr std::array<uint8_t, 4> kMapRectX = {
    0xD4, 0xF8, 0x87, 0x00};
constexpr std::array<uint8_t, 4> kMapRectY = {
    0xD8, 0xF8, 0x87, 0x00};
constexpr std::array<uint8_t, 4> kMapRectWidth = {
    0xDC, 0xF8, 0x87, 0x00};
constexpr std::array<uint8_t, 4> kMapRectHeight = {
    0xE0, 0xF8, 0x87, 0x00};
constexpr std::array<hook::HookPoint, 4> kPatchPoints = {
    hook::kHpLocalMapBoundaryX,
    hook::kHpLocalMapBoundaryY,
    hook::kHpLocalMapBoundaryWidth,
    hook::kHpLocalMapBoundaryHeight};

bool AllInstalled(hook::MemoryAPI* memory) {
  for (const hook::HookPoint& point : kPatchPoints) {
    if (!memory->HasHook(point)) {
      return false;
    }
  }
  return true;
}

}  // namespace

MapBoundary::MapBoundary(hook::MemoryAPI* memory) : memory_(memory) {
  CHECK_NOTNULL(memory_);
}

bool MapBoundary::SetEnabled(bool enabled) {
  std::array<bool, kPatchPoints.size()> previously_installed{};
  for (size_t i = 0; i < kPatchPoints.size(); ++i) {
    previously_installed[i] = memory_->HasHook(kPatchPoints[i]);
  }

  bool ok = true;
  if (enabled) {
    ok = memory_->HookCode(kPatchPoints[0], kMapRectX) &&
         memory_->HookCode(kPatchPoints[1], kMapRectY) &&
         memory_->HookCode(kPatchPoints[2], kMapRectWidth) &&
         memory_->HookCode(kPatchPoints[3], kMapRectHeight);
    if (!ok) {
      for (size_t i = 0; i < kPatchPoints.size(); ++i) {
        if (!previously_installed[i]) {
          memory_->RestoreHook(kPatchPoints[i]);
        }
      }
    }
  } else {
    for (const hook::HookPoint& point : kPatchPoints) {
      ok = memory_->RestoreHook(point) && ok;
    }
    if (!ok) {
      if (previously_installed[0]) {
        memory_->HookCode(kPatchPoints[0], kMapRectX);
      }
      if (previously_installed[1]) {
        memory_->HookCode(kPatchPoints[1], kMapRectY);
      }
      if (previously_installed[2]) {
        memory_->HookCode(kPatchPoints[2], kMapRectWidth);
      }
      if (previously_installed[3]) {
        memory_->HookCode(kPatchPoints[3], kMapRectHeight);
      }
    }
  }

  if (!ok) {
    LOG_F(WARNING, "Failed to change all local camera-boundary operands");
  }
  enabled_ = AllInstalled(memory_);
  return enabled_;
}

}  // namespace yrtr::backend::features
