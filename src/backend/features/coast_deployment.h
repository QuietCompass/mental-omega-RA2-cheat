#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "backend/features/square_plan.h"
#include "backend/features/intent_lines.h"
#include "backend/features/overlay_model.h"

namespace yrtr::backend::features {

// One explicit gesture on the game thread. Even a long drag retains only
// values; every preview and release resolves the current live selection.
class FormationDeployment {
 public:
  using Clock = std::chrono::steady_clock;
  bool Active() const { return epoch_ != 0; }
  bool Pending() const { return pending_; }
  bool Sending() const { return batch_.side != 0; }
  bool Dragging() const { return pressed_; }
  std::span<const intent::Marker> Markers() const { return markers_; }

  void Cancel() { *this = FormationDeployment{}; }
  bool CancelKey(unsigned key) const {
    return (mode_ == Formation::Coast && key == 'B') ||
           (mode_ == Formation::Square && key == 'S') ||
           (mode_ == Formation::Heart && key == 'H') ||
           (mode_ == Formation::Text && key == 'T');
  }
  std::wstring CancelMessage();
  std::wstring Begin(Formation mode, uint32_t epoch, uint32_t original_house,
                     std::wstring_view motto = {});
  void Press(int x, int y);
  void Release(int x, int y);
  std::wstring Tick(uint32_t epoch, Clock::time_point now);

 private:
  std::wstring Hint(std::wstring text);
  Formation mode_ = Formation::Coast;
  square::Batch batch_;
  std::vector<coast::Cell> pattern_;
  std::wstring label_;
  std::wstring hint_;
  uint32_t epoch_ = 0, house_ = 0;
  std::vector<uint32_t> selection_;
  bool pressed_ = false, pending_ = false;
  std::optional<coast::Cell> start_, finish_;
  Clock::time_point next_{};
  std::vector<intent::Marker> markers_;
};

}  // namespace yrtr::backend::features
