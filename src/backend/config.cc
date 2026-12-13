#include "backend/config.h"

#include <algorithm>
#include <cctype>

#include "base/logging.h"
#include "formatter/std.h"
#include "gsl/narrow"

namespace yrtr {
namespace backend {

namespace {
std::string_view get_log_header() { return "Config "; }

template <class T>
T CheckLoad(const toml::table& tb, std::string_view key) {
  auto raw_val = tb.get_as<T>(key);
  CHECK_NOTNULL(raw_val);
  if constexpr (std::is_integral_v<std::remove_pointer_t<decltype(raw_val)>>) {
    return *raw_val;
  } else {
    return raw_val->get();
  }
}
}  // namespace

std::unique_ptr<Config> Config::inst_;

bool Config::Load(const fs::path& cfg_dir) {
  fs::path cfg_path = cfg_dir / kCfgFileName;
  if (!fs::exists(cfg_path)) {
    HLOG_F(ERROR, "Not found config file={}", fs::absolute(cfg_path));
    return false;
  }
  inst_ = std::make_unique<Config>();
  HLOG_F(INFO, "Load from path={}", fs::canonical(cfg_path));
  auto cfg = toml::parse_file(cfg_path.string());
  if (toml::table* global = cfg["ra2_trainer"].as_table()) {
    inst_->LoadGlobal(*global);
  } else {
    HLOG_F(ERROR, "Failed to load table [ra2_trainer]");
    return false;
  }
  if (toml::table* factions_tb = cfg["tech_factions"].as_table()) {
    inst_->MergeTechFactions(*factions_tb, "official roster");
  } else {
    HLOG_F(WARNING, "No [tech_factions] table; faction unlock is unavailable");
  }
  if (toml::table* additions_tb =
          cfg["tech_faction_additions"].as_table()) {
    inst_->MergeTechFactions(*additions_tb, "curated runtime additions");
  } else {
    HLOG_F(WARNING,
           "No [tech_faction_additions] table; curated runtime technology "
           "is unavailable");
  }
  if (toml::table* stolen_tb =
          cfg["tech_stolen_additions"].as_table()) {
    inst_->MergeTechFactions(*stolen_tb, "stolen-tech roster");
  } else {
    HLOG_F(WARNING,
           "No [tech_stolen_additions] table; infiltration technology is "
           "unavailable");
  }
  return true;
}

void Config::LoadGlobal(const toml::table& global) {
  port_ = gsl::narrow_cast<uint16_t>(CheckLoad<int64_t>(global, "port"));
  desktop_bridge_ = global["desktop_bridge"].value_or(false);
  const auto key = global["overlay_key"].value_or(std::string("Insert"));
  if (key == "Home" || key == "Insert" || key.empty()) overlay_key_ = key;
  selection_shortcut_ = global["unlock_selection_shortcut"].value_or(true);
}

void Config::MergeTechFactions(const toml::table& factions_tb,
                               std::string_view source) {
  size_t inserted = 0;
  for (auto [faction_key, faction_value] : factions_tb) {
    const toml::array* raw_ids = faction_value.as_array();
    CHECK_NOTNULL(raw_ids);
    TechList& ids = tech_factions_[std::string(faction_key.str())];
    for (const toml::node& raw_id : *raw_ids) {
      auto id = raw_id.value<std::string>();
      CHECK(id.has_value());
      std::ranges::transform(*id, id->begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
      });
      inserted += ids.emplace(std::move(*id)).second ? 1 : 0;
    }
  }
  HLOG_F(INFO, "Merged {} technology IDs from {} across {} factions",
         inserted, source, factions_tb.size());
}

}  // namespace backend
}  // namespace yrtr
