#include "backend/features/build_anywhere.h"

#include <algorithm>
#include <array>

#include "backend/hook/hook_point.h"
#include "backend/hook/memory_api.h"
#include "base/logging.h"

namespace yrtr::backend::features {
namespace {

constexpr auto kPoints = std::array{hook::kHpBuildAnywhereAdjacency,
                                    hook::kHpBuildPreviewShroud,
                                    hook::kHpBuildFootprintShroud};
constexpr auto kPreview = hook::IgnoreFoundationShroud(hook::kBytesBuildPreviewShroud);
constexpr auto kFootprint = hook::IgnoreFoundationShroud(hook::kBytesBuildFootprintShroud);

void __declspec(naked) __cdecl ReturnAdjacencyAllowed() {
  // This is the verified "adjacent to a valid base object" epilogue. Terrain
  // compatibility remains in the unmodified CellClass placement path.
  static constexpr uint32_t kAllowedEpilogue = 0x004A9063;
  __asm {
    mov eax, 1
    jmp [kAllowedEpilogue]
  }
}

}  // namespace

BuildAnywhere::BuildAnywhere(hook::MemoryAPI* memory) : memory_(memory) {
  CHECK_NOTNULL(memory_);
}

bool BuildAnywhere::SetEnabled(bool enabled) {
  // The cursor caches two independent decisions. The mouse-up handler
  // checks both. Install the preview before relaxing the footprint and
  // restore in reverse order, all on the game thread.
  auto change = [&](size_t i, bool install) {
    if (!install) return memory_->RestoreHook(kPoints[i]);
    if (i == 0) return memory_->HookJump(kPoints[i], ReturnAdjacencyAllowed);
    return memory_->HookCode(kPoints[i], i == 1 ? kPreview : kFootprint);
  };
  std::array<size_t, kPoints.size()> changed{};
  size_t count = 0;
  for (size_t n = 0; n < kPoints.size(); ++n) {
    const size_t i = enabled ? n : kPoints.size() - n - 1;
    if (memory_->HasHook(kPoints[i]) == enabled) continue;
    if (!change(i, enabled)) {
      LOG_F(WARNING, "Building UI change failed at {:08X}", kPoints[i].address);
      while (count) {
        const size_t prior = changed[--count];
        if (!change(prior, !enabled))
          LOG_F(WARNING, "Building UI rollback failed at {:08X}", kPoints[prior].address);
      }
      break;
    }
    changed[count++] = i;
  }
  enabled_ = std::ranges::all_of(kPoints, [&](const auto& point) {
    return memory_->HasHook(point);
  });
  LOG_F(INFO, "BuildEveryWhere adjacency and foundation checks active={}", enabled_);
  return enabled_;
}

}  // namespace yrtr::backend::features
