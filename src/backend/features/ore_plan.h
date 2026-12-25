#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

#include "backend/features/coast_plan.h"

namespace yrtr::backend::features::ore {

using coast::Cell;

struct Deposit {
  int cells = 0;
  int64_t value = 0;
};

inline constexpr int kWidth = 352, kHeight = 78;
inline constexpr int kCompactWidth = 226, kCompactHeight = 56;

struct Estimate {
  int64_t tile = 0, patch = 0;
  int cells = 0;  // Zero while a large deposit is still being surveyed.
  int64_t tile_base = 0, patch_base = 0;
  double bonus = 0;
  int Width() const { return bonus ? kWidth : kCompactWidth; }
  int Height() const { return bonus ? kHeight : kCompactHeight; }
  bool operator==(const Estimate&) const = default;
};

// Estimate the entire haul before individual deposit rounding. No harvester
// or refinery is required to inspect the current value of unmined ore.
inline std::optional<Estimate> Price(int tile, Deposit patch, double income,
                                     int purifiers, double per_purifier) {
  if (tile <= 0 || patch.cells < 0 || patch.value < 0 || purifiers < 0 ||
      !std::isfinite(income) || income < 0 || !std::isfinite(per_purifier)) return {};
  const double bonus = purifiers * per_purifier;
  const double scale = income * (1. + bonus);
  const double a = tile * scale, b = double(patch.value) * scale;
  const double tile_base = tile * income, patch_base = double(patch.value) * income;
  const auto valid = [](double n) { return n >= 0 && n < 0x1p63; };
  if (!valid(a) || !valid(b) || !valid(tile_base) || !valid(patch_base)) return {};
  // Subtract rounded base from rounded total for the displayed gain. This
  // keeps base + gain equal to the printed total even for fractional ores.
  return Estimate{std::llround(a), std::llround(b), patch.cells,
                  std::llround(tile_base), std::llround(patch_base), bonus};
}

// Grow just the hovered deposit, including diagonal contacts and mixed ores.
// Only indices and numeric values survive an update. Mark a neighbour before
// expanding it so even a dense field visits each cell at most once per pass.
class Survey {
 public:
  bool Contains(Cell p) const {
    return !keys_.empty() && p.Valid() && marks_[p.Key()] == 2;
  }
  void Clear() {
    keys_.clear();
    head_ = 0;
    sum_ = 0;
    previous_ = {};
  }
  void Start(Cell p, int value) {
    Clear();
    if (!p.Valid() || value <= 0) return;
    marks_.assign(512*512, 0);
    marks_[p.Key()] = 2;
    keys_.push_back(p.Key());
    sum_ = value;
  }
  // A large patch can take several ticks. Keep its last complete estimate
  // during a periodic resurvey, but never when switching to a different patch.
  void Refresh(Cell p, int value) {
    const Deposit complete = Contains(p) && Ready() ? Total() : Deposit{};
    Start(p, value);
    if (!keys_.empty()) previous_ = complete;
  }
  bool Ready() const { return !keys_.empty() && head_ == keys_.size(); }
  Deposit Total() const {
    return Ready() ? Deposit{int(keys_.size()), sum_} : previous_;
  }
  template<class Read>
  void Step(Read read, int budget = 1024) {
    while (head_ < keys_.size() && budget-- > 0) {
      const int key = keys_[head_++];
      const Cell at{key % 512, key / 512};
      for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
          const Cell p = at + Cell{x,y};
          if (!p.Valid() || marks_[p.Key()]) continue;
          const int value = read(p);
          marks_[p.Key()] = value > 0 ? 2 : 1;
          if (value <= 0) continue;
          keys_.push_back(p.Key());
          sum_ += value;
        }
      }
    }
  }

 private:
  std::vector<uint8_t> marks_;
  std::vector<int> keys_;
  Deposit previous_;
  size_t head_ = 0;
  int64_t sum_ = 0;
};

inline int Place(int mouse, int low, int span, int size) {
  const int high = low + span - size;
  return std::clamp(mouse + 20 <= high ? mouse + 20 : mouse - size - 12,
                    low, std::max(low, high));
}

}  // namespace yrtr::backend::features::ore
