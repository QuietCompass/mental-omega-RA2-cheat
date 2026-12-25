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

TechCatalog ReadTechCatalog(const Config& config);
yrpp::TechnoTypeClass* ResolveTechId(const std::string& id);
bool ProductionReady();
TechStatus ReadTechStatus(const TechnologyUnlock& unlock, const std::string& id);

}
