#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include "nlohmann/json.hpp"

namespace yrtr {

// A command is a one-shot operation for the current house and scenario, not
// a desired checkbox state or an inspection request that may be superseded.
struct TechAction {
  uint32_t serial = 0;
  uint32_t epoch = 0;
  std::string source;
  std::string id;
  bool enabled = false;
};

struct TechActionResult {
  uint32_t serial = 0;
  uint32_t epoch = 0;
  std::string source;
  std::string id;
  bool enabled = false;
  bool ok = false;
  std::string reason;
  bool sidebar = false;
  bool retained = false;

  static TechActionResult For(const TechAction& request) {
    return {.serial = request.serial,
            .epoch = request.epoch,
            .source = request.source,
            .id = request.id,
            .enabled = request.enabled};
  }
};

inline std::optional<TechAction> ParseTechAction(const nlohmann::json& data) {
  const auto valid_counter = [&data](const char* key) {
    const auto it = data.find(key);
    return it != data.end() && it->is_number_integer() && *it > 0 &&
           it->get<uint64_t>() <= UINT32_MAX;
  };
  if (!data.is_object() || !data.contains("type") ||
      data.at("type") != "unlock_tech" || !valid_counter("serial") ||
      !valid_counter("epoch") || !data.contains("source") ||
      !data.at("source").is_string() || !data.contains("id") ||
      !data.at("id").is_string() || !data.contains("enabled") ||
      !data.at("enabled").is_boolean()) {
    return std::nullopt;
  }
  const auto& source = data.at("source").get_ref<const std::string&>();
  const auto& id = data.at("id").get_ref<const std::string&>();
  const bool enabled = data.at("enabled").get<bool>();
  if (source == "catalog") {
    if (id.empty() || id.size() > 96 || id.find('\0') != std::string::npos) {
      return std::nullopt;
    }
  } else if (source != "selection" || !id.empty() || !enabled) {
    return std::nullopt;
  }
  return TechAction{data.at("serial").get<uint32_t>(),
                    data.at("epoch").get<uint32_t>(), source, id, enabled};
}

constexpr bool TechActionExpired(std::chrono::steady_clock::duration queued_for) {
  return queued_for > std::chrono::seconds(4);
}

inline std::string MakeTechActionResult(const TechActionResult& result) {
  const nlohmann::json message = {
      {"type", "unlock_tech_result"}, {"serial", result.serial},
      {"epoch", result.epoch}, {"source", result.source}, {"id", result.id},
      {"enabled", result.enabled}, {"ok", result.ok}, {"reason", result.reason},
      {"sidebar", result.sidebar}, {"retained", result.retained}};
  return message.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

}  // namespace yrtr
