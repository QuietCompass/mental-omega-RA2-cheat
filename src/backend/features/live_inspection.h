#pragma once

#include "protocol/inspection.h"

namespace yrtr::backend::features {
namespace hidden { struct Pick; }

SelectionSnapshot ReadSelection();
SelectionSnapshot ReadHiddenPreview(const hidden::Pick& pick, uint32_t epoch);
ProductionSnapshot ReadProduction();
MapCounts ReadMapCounts();

}
