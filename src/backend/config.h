#pragma once
#include <filesystem>
namespace fs = std::filesystem;
#include <memory>
#include <string>
#include <string_view>

#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "toml++/toml.hpp"

namespace yrtr {
namespace backend {

// Keep technology IDs as data instead of a compiled enum. Mods such as Mental
// Omega add hundreds of TechnoType IDs that cannot be known by the trainer at
// compile time.
using TechList = absl::flat_hash_set<std::string>;
using TechFactionMap = absl::flat_hash_map<std::string, TechList>;

class Config {
 public:
  static constexpr std::string_view kCfgFileName = "ra2_trainer_backend.toml";
  static constexpr std::string_view kLogFileName = "ra2_trainer_backend.log";

  static Config* instance() { return inst_.get(); }
  static bool Load(const fs::path& cfg_dir);

  Config() = default;

  uint16_t port() const { return port_; }
  bool desktop_bridge() const { return desktop_bridge_; }
  const std::string& overlay_key() const { return overlay_key_; }
  bool selection_shortcut() const { return selection_shortcut_; }
  const TechFactionMap& tech_factions() const { return tech_factions_; }

 private:
  static std::unique_ptr<Config> inst_;
  uint16_t port_ = 35271;
  bool desktop_bridge_ = false;
  std::string overlay_key_ = "Insert";
  bool selection_shortcut_ = true;
  TechFactionMap tech_factions_;

  void LoadGlobal(const toml::table& global);
  void MergeTechFactions(const toml::table& factions_tb,
                         std::string_view source);

  DISALLOW_COPY_AND_ASSIGN(Config);
};

}  // namespace backend
}  // namespace yrtr
