#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "backend/features/coast_plan.h"
#include "backend/features/intent_lines.h"

namespace yrtr::backend::features {

// One explicit gesture on the game thread. Even a long drag retains only
// values; every preview and release resolves the current live selection.
class CoastDeployment {
 public:
  using Clock = std::chrono::steady_clock;
  bool Active() const { return epoch_ != 0; }
  bool Pending() const { return pending_; }
  bool Dragging() const { return pressed_; }
  std::span<const intent::Point> Markers() const { return markers_; }

  void Cancel() { *this = CoastDeployment{}; }
  std::wstring Begin(uint32_t epoch, uint32_t original_house);
  void Press(int x, int y);
  void Release(int x, int y);
  std::wstring Tick(uint32_t epoch, Clock::time_point now);

 private:
  std::wstring Hint(std::wstring text);
  std::wstring hint_;
  uint32_t epoch_ = 0, house_ = 0;
  std::vector<uint32_t> selection_;
  bool pressed_ = false, pending_ = false;
  std::optional<coast::Cell> start_, finish_;
  Clock::time_point next_{};
  std::vector<intent::Point> markers_;
};

}  // namespace yrtr::backend::features
