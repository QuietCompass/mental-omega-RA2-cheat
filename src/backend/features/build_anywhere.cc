#include "backend/features/build_anywhere.h"

#include "backend/hook/hook_point.h"
#include "backend/hook/memory_api.h"
#include "base/logging.h"

namespace yrtr::backend::features {
namespace {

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
  const bool ok =
      enabled
          ? memory_->HookJump(hook::kHpBuildAnywhereAdjacency,
                              ReturnAdjacencyAllowed)
          : memory_->RestoreHook(hook::kHpBuildAnywhereAdjacency);
  if (!ok) {
    LOG_F(WARNING, "Failed to change build-adjacency hook");
  }
  enabled_ = memory_->HasHook(hook::kHpBuildAnywhereAdjacency);
  return enabled_;
}

}  // namespace yrtr::backend::features
