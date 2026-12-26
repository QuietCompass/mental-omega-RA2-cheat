#pragma once

#include <filesystem>
#include <string_view>

#include "nlohmann/json.hpp"

namespace yrtr::backend {

class Preferences {
 public:
  Preferences();
  explicit Preferences(std::filesystem::path file);

  bool Toggle(std::string_view key, bool fallback) const;
  bool SetToggle(std::string_view key, bool enabled);
  int Weapon(std::string_view type_id, bool staged, int fallback) const;
  bool SetWeapon(std::string_view type_id, bool staged, int mode);
  bool HasDualWeapons() const;
  bool Unsaved() const { return !pending_.empty(); }

 private:
  bool Save();

  std::filesystem::path file_;
  nlohmann::json values_ = nlohmann::json::object();
  nlohmann::json pending_ = nlohmann::json::object();
};

}
