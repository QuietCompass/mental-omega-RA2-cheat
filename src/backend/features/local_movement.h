#pragma once

#include "base/windows_shit.h"
#include "backend/hook/hook_point.h"

namespace yrtr::backend::features {

// Pure local MouseOverCell decision. The native terrain check runs afterwards.
inline bool AllowsShroudedMove(bool native, bool underground, bool teleporter,
                              const GUID& locomotor, const GUID& tunnel,
                              const GUID& teleport) noexcept {
  return native || underground || teleporter ||
         InlineIsEqualGUID(locomotor, tunnel) ||
         InlineIsEqualGUID(locomotor, teleport);
}

// The destination helper also handles other actions. Only extend a ground
// move which the native mouse resolver already accepted for a valid cell.
inline bool AllowsShroudedClick(bool native, bool cursor_permission,
                                uint32_t caller, bool move, bool valid_cell) noexcept {
  return native || (caller == hook::kCellMoveClickReturn && move &&
                    valid_cell && cursor_permission);
}

}  // namespace yrtr::backend::features
