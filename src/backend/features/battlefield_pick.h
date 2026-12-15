#pragma once

#include <optional>
#include "backend/features/native_move.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "DisplayClass.h"
#include "Surface.h"
#include "TacticalClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features::battlefield {
using coast::Cell;
using movement::Lookup;

inline bool PlainMap() {
  const auto* d = yrpp::DisplayClass::Instance.get();
  return yrpp::Game::IsActive && d && !d->DraggingRectangle &&
         !d->CurrentBuilding && !d->CurrentBuildingType && !d->RepairMode &&
         !d->SellMode && !d->PowerToggleMode && !d->PlanningMode &&
         !d->PlaceBeaconMode && d->CurrentSWTypeIndex == -1;
}

inline std::optional<Cell> Pick(int x, int y) {
  auto* view = yrpp::TacticalClass::Instance.get();
  const yrpp::RectangleStruct& bounds = yrpp::DSurface::ViewBounds;
  if (!view || x < bounds.X || y < bounds.Y ||
      x - bounds.X >= bounds.Width || y - bounds.Y >= bounds.Height) return {};
  // The native display adds the viewport origin before CoordsToCell.
  // WWMouse already supplies full surface pixels. The thiscall takes an
  // output cell and a screen point (ret 8), including the height correction.
  yrpp::CoordStruct screen{x, y, 0};
  yrpp::CellStruct hit{-1, -1};
  view->CoordsToCell(&hit, &screen);
  Cell p{hit.X, hit.Y};
  return Lookup(p) ? std::optional{p} : std::nullopt;
}

}  // namespace yrtr::backend::features::battlefield
