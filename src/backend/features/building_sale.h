#pragma once

#include <chrono>
#include <string>
#include <utility>
#include <vector>
#include "backend/features/coast_plan.h"
#include "backend/features/intent_lines.h"
#include "backend/features/sale_plan.h"

namespace yrtr::backend::features {

class BuildingSale {
 public:
  using Clock = std::chrono::steady_clock;
  // Cancelling the cursor cannot withdraw a request already in the game.
  void Cancel() {
    epoch_ = player_ = 0;
    reveal_ = false;
    click_ = {};
    release_ = {-1,-1};
    markers_.clear();
    hint_.clear();
    next_ = {};
  }
  void Reset() { *this = {}; }
  bool Active() const { return player_ != 0; }
  void Poll(uint32_t epoch, uint32_t original);
  std::wstring TakeReport() { return std::exchange(report_, {}); }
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
  struct Tracked {
    sale::Watch watch;
    std::wstring name;
    sale::Local local = sale::Local::Unknown;
  };
  std::vector<Tracked> tracking_;
  int last_frame_ = -1;
  std::wstring report_;
};
}  // namespace yrtr::backend::features
