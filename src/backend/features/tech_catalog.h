#pragma once

#include <string>
#include <unordered_set>

#include "protocol/inspection.h"

namespace yrpp {
class TechnoTypeClass;
}

namespace yrtr::backend {
class Config;
}

namespace yrtr::backend::features {
class TechnologyUnlock;

TechCatalog ReadTechCatalog(const Config& config);
yrpp::TechnoTypeClass* ResolveTechId(const std::string& id);
std::unordered_set<uint32_t> ReadCyclingWeapons();
bool ProductionReady();
TechStatus ReadTechStatus(const TechnologyUnlock& unlock, const std::string& id);

}
