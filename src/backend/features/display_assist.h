#pragma once

#include "backend/features/hidden_unit_display.h"
#include "backend/features/local_shroud.h"

namespace yrtr::backend::features {

inline bool SetDisplayAssist(LocalShroud& shroud, HiddenUnitDisplay& hidden,
                             bool enabled, bool game_active) {
  const bool previous = shroud.enabled();
  if (shroud.SetEnabled(enabled, game_active) == enabled &&
      hidden.SetEnabled(enabled) != enabled)
    shroud.SetEnabled(previous, game_active);
  return shroud.enabled() && hidden.enabled();
}

}
