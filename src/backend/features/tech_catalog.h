#pragma once

#include <string>

#include "protocol/inspection.h"

namespace yrpp {
class TechnoTypeClass;
}

namespace yrtr::backend {
class Config;
}

namespace yrtr::backend::features {
class TechnologyUnlock;

// Game thread only. Cache the static rows by scenario and current house, but
// sample build eligibility and queue membership only for the requested row.
TechCatalog ReadTechCatalog(const Config& config);
yrpp::TechnoTypeClass* ResolveTechId(const std::string& id);
bool ProductionReady();
TechStatus ReadTechStatus(const TechnologyUnlock& unlock, const std::string& id);

}  // namespace yrtr::backend::features
