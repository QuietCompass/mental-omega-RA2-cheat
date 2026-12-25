#pragma once

#include <chrono>
#include <cstdint>
#include <span>
#include <vector>

namespace yrtr::backend::features::arc {

enum class Symbol { Path, Target, Estimate, Aim, Friendly, Enemy, Other };

// Only viewport-independent pixels survive a sample. No object references
// or scenario-specific type indices reach the render callback.
struct Mark {
  int x, y;
  Symbol kind;
  int radius = 0;
  bool scattered = false;
};

class Display {
 public:
  void Update(bool enabled, uint64_t epoch, bool reveal, bool preview);
  void Clear() noexcept;
  std::span<const Mark> Items() const noexcept { return marks_; }

 private:
  uint64_t epoch_ = 0;
  bool reveal_ = false;
  int frame_ = -1, cursor_ = -1;
  std::chrono::steady_clock::time_point next_{};
  std::vector<Mark> flight_, preview_, marks_;
};

}  // namespace yrtr::backend::features::arc
