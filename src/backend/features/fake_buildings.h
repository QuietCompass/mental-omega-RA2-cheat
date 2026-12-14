#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "backend/features/intent_lines.h"

namespace yrtr::backend::features {

namespace decoy {

// A missing key inherits the previous value. An explicit empty map value
// clears it. Only the live building array can supply either end of FakeOf.
struct Definition {
  std::string_view id;
  std::optional<std::string> rule, map;
};
std::vector<size_t> FindTypes(std::span<const Definition> buildings);
std::vector<size_t> ReadTypes();

}  // namespace decoy

class FakeBuildings {
 public:
  void Update(bool enabled, uint64_t epoch, bool reveal);
  void Clear() noexcept;
  std::span<const intent::Point> Badges() const noexcept { return badges_; }

 private:
  uint64_t epoch_ = 0;
  size_t type_count_ = 0;
  std::vector<size_t> slots_;
  std::chrono::steady_clock::time_point next_{};
  std::vector<intent::Point> badges_;
};

}  // namespace yrtr::backend::features
