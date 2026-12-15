#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

namespace yrpp {
class TechnoTypeClass;
}

namespace yrtr::backend::features::cameo {

// Owned RGB565 thumbnail. No game pointers survive the sampling pass.
struct Icon {
  static constexpr int width = 30, height = 24;
  std::array<uint16_t, width * height> pixels{};
};
using Thumbnail = std::shared_ptr<const Icon>;

bool SafeName(std::string_view name);
Thumbnail Decode(std::span<const uint8_t> file);

class Cache {
 public:
  Thumbnail For(const yrpp::TechnoTypeClass& type);

 private:
  std::unordered_map<std::string, Thumbnail> by_type_;
  std::unordered_map<std::string, std::string> fallback_;
  bool tried_art_ = false;
};

}  // namespace yrtr::backend::features::cameo
