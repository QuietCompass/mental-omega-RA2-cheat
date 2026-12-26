#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "nlohmann/json.hpp"

namespace yrtr {

struct WeaponAction {
  uint32_t serial, epoch, uid;
  int mode;
};

inline std::optional<WeaponAction> ParseWeaponAction(const nlohmann::json& data) {
  if (!data.is_object() || !data.contains("type") || data.at("type") != "weapon_mode")
    return std::nullopt;
  for (const char* key : {"serial", "epoch", "uid"}) {
    auto it = data.find(key);
    if (it == data.end() || !it->is_number_integer() || *it <= 0 ||
        it->get<uint64_t>() > UINT32_MAX) return std::nullopt;
  }
  auto mode = data.find("mode");
  if (mode == data.end() || !mode->is_number_integer() || *mode < 0 ||
      mode->get<uint64_t>() > INT32_MAX) return std::nullopt;
  return WeaponAction{data.at("serial").get<uint32_t>(), data.at("epoch").get<uint32_t>(),
                      data.at("uid").get<uint32_t>(), mode->get<int>()};
}

inline std::string MakeWeaponActionResult(const WeaponAction& request, const std::string& reason) {
  const nlohmann::json result = {
      {"type", "weapon_mode_result"}, {"serial", request.serial}, {"epoch", request.epoch},
      {"uid", request.uid}, {"mode", request.mode}, {"ok", reason.empty()}, {"reason", reason}};
  return result.dump();
}

}
