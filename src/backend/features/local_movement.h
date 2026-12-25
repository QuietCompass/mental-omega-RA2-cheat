#pragma once

#include "base/windows_shit.h"
#include "backend/hook/hook_point.h"

namespace yrtr::backend::features {

inline bool AllowsShroudedMove(bool native, bool underground, bool teleporter,
                              const GUID& locomotor, const GUID& tunnel,
                              const GUID& teleport) noexcept {
  return native || underground || teleporter ||
         InlineIsEqualGUID(locomotor, tunnel) ||
         InlineIsEqualGUID(locomotor, teleport);
}

inline bool AllowsShroudedClick(bool native, bool cursor_permission,
                                uint32_t caller, bool move, bool valid_cell) noexcept {
  return native || (caller == hook::kCellMoveClickReturn && move &&
                    valid_cell && cursor_permission);
}

}
