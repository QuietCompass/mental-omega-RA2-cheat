#pragma once

#include <chrono>
#include <string>
#include "backend/features/coast_plan.h"
#include "backend/features/intent_lines.h"
#include "backend/features/sale_plan.h"

namespace yrtr::backend::features {

class BuildingSale {
 public:
  using Clock = std::chrono::steady_clock;
  void Cancel() { *this = {}; }
  bool Active() const { return player_ && !watch_; }
  bool Pending() const { return click_.Pending(); }
  bool Pressed() const { return click_.Pressed(); }
  std::span<const intent::Marker> Markers() const { return markers_; }
  std::wstring Begin(uint32_t epoch, uint32_t original, bool reveal);
  void Press(int x, int y);
  void Release(int x, int y);
  std::wstring Tick(uint32_t epoch, uint32_t original, bool reveal, Clock::time_point now);

 private:
  uint32_t epoch_ = 0, player_ = 0;
  bool reveal_ = false;
  sale::Click click_;
  coast::Cell release_{-1,-1};
  std::vector<intent::Marker> markers_;
  std::wstring hint_;
  Clock::time_point next_{};
  sale::Identity watch_;
  int submitted_ = 0;
};
}  // namespace yrtr::backend::features
