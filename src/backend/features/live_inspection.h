#pragma once

#include "protocol/inspection.h"

namespace yrtr::backend::features {
namespace hidden { struct Pick; }

// Call only from the game loop. Each sample owns all of its display data.
SelectionSnapshot ReadSelection();
SelectionSnapshot ReadHiddenPreview(const hidden::Pick& pick, uint32_t epoch);
ProductionSnapshot ReadProduction();
MapCounts ReadMapCounts();

}  // namespace yrtr::backend::features
