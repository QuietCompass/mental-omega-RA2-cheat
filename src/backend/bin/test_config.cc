#include <filesystem>
namespace fs = std::filesystem;
#include <iostream>

#include "backend/config.h"
#include "base/logging.h"

int main(int argc, char* argv[]) {
  if (argc != 2) {
    std::cerr << "usage: test_config <configuration-directory>\n";
    return 2;
  }
  yrtr::logging::InitLogging();
  if (!yrtr::backend::Config::Load(fs::path(argv[1]))) {
    std::cerr << "failed to load backend configuration\n";
    return 1;
  }

  const auto& factions = yrtr::backend::Config::instance()->tech_factions();
  const auto& runtime = *yrtr::backend::Config::instance();
  CHECK(!runtime.desktop_bridge());
  CHECK_EQ(runtime.overlay_key(), "Insert");
  CHECK(runtime.selection_shortcut());
  std::cout << "official_tech_factions=" << factions.size() << '\n';
  bool valid_factions =
      factions.size() == 4 && factions.contains("allied") &&
      factions.at("allied").contains("e1") &&
      factions.at("allied").contains("aicleg") &&
      factions.at("allied").contains("cryoai") &&
      factions.at("allied").contains("sunb") &&
      factions.at("allied").contains("ztarget") &&
      factions.at("allied").contains("quick") &&
      factions.at("allied").contains("lionh") &&
      factions.at("allied").contains("chrp") &&
      factions.at("allied").contains("ahvybot2") &&
      factions.at("allied").contains("cycom") &&
      factions.contains("soviet") &&
      factions.at("soviet").contains("e2") &&
      factions.at("soviet").contains("aimora") &&
      factions.at("soviet").contains("grumble") &&
      factions.at("soviet").contains("mamm") &&
      factions.at("soviet").contains("syckle") &&
      factions.at("soviet").contains("idrag") &&
      factions.at("soviet").contains("cycom") &&
      factions.contains("epsilon") &&
      factions.at("epsilon").contains("init") &&
      factions.at("epsilon").contains("tractor") &&
      factions.at("epsilon").contains("wormq") &&
      factions.at("epsilon").contains("seizer") &&
      factions.at("epsilon").contains("sala") &&
      factions.at("epsilon").contains("cycom") &&
      factions.contains("foehn") &&
      factions.at("foehn").contains("knight") &&
      factions.at("foehn").contains("clairai") &&
      factions.at("foehn").contains("facldp_b") &&
      factions.at("foehn").contains("facybr_b") &&
      factions.at("foehn").contains("fanano_b") &&
      factions.at("foehn").contains("madai") &&
      factions.at("foehn").contains("phnt") &&
      factions.at("foehn").contains("seitaad") &&
      factions.at("foehn").contains("arch") &&
      factions.at("foehn").contains("ramw") &&
      factions.at("foehn").contains("cycom") &&
      !factions.at("foehn").contains("ailock") &&
      !factions.at("foehn").contains("facompai");
  return valid_factions ? 0 : 1;
}
