#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

#include "backend/features/disguise_badges.h"

namespace yrtr::backend::features {
namespace crate {

enum class Kind {
  Money, Firepower, Armor, Speed, Veteran, Heal, Unit, Reveal, Cloak,
  Shield, Darkness, Danger, Random, Other, Count
};

// The category describes the crate, before collector-specific substitutions.
Kind Decode(unsigned data) noexcept;
const disguise::Label& GetLabel(Kind kind);

// The engine tracks spawned crates in a fixed table. Map authors can also
// place overlays directly on terrain. Index these once, in bounded slices.
// Keys are cell numbers only. Both sources are rechecked before projection.
class Locations {
 public:
  void Clear() noexcept {
    cursor_ = 0;
    placed_.clear();
    keys_.clear();
  }

  template<class Slots, class IsCrate>
  std::span<const int> Sample(const Slots& slots, int count, IsCrate is_crate) {
    const int end = std::min(count, cursor_ + 4096);
    for (; cursor_ < end; ++cursor_)
      if (is_crate(cursor_)) placed_.push_back(cursor_);
    std::erase_if(placed_, [&](int key) { return key >= count || !is_crate(key); });
    keys_.assign(placed_.begin(), placed_.end());
    for (const auto& entry : slots) {
      const int x = entry.Location.X, y = entry.Location.Y;
      if (x < 0 || y < 0 || x >= 512 || y >= 512 || (!x && !y)) continue;
      const int key = y * 512 + x;
      if (key < count && is_crate(key)) keys_.push_back(key);
    }
    std::ranges::sort(keys_);
    keys_.erase(std::unique(keys_.begin(), keys_.end()), keys_.end());
    return keys_;
  }

 private:
  int cursor_ = 0;
  std::vector<int> placed_, keys_;
};

}  // namespace crate

class CrateDisplay {
 public:
  void Update(bool enabled, uint64_t epoch, bool reveal);
  void Clear() noexcept;
  std::span<const disguise::Badge> Items() const noexcept { return items_; }

 private:
  uint64_t epoch_ = 0;
  int frame_ = -1;
  bool reveal_ = false;
  crate::Locations locations_;
  std::vector<disguise::Badge> items_;
};

}  // namespace yrtr::backend::features
