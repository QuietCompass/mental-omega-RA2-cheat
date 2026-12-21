#pragma once

#include <string>
#include <unordered_map>
#include "backend/features/clearing_plan.h"
#include "backend/features/intent_lines.h"
#include "backend/features/overlay_model.h"
#include "backend/features/support_plan.h"

namespace yrtr::backend::features {
std::wstring BoardSelected(Boarding mode, uint32_t original_house);

class FieldAssist {
 public:
  using Clock = std::chrono::steady_clock;
  std::wstring Update(uint32_t epoch, uint32_t owner, FieldOptions settings,
                      bool visible, bool reveal);
  std::span<const intent::Bar> Bars() const noexcept { return bars_; }
  void Clear() { *this = FieldAssist{}; }

 private:
  void Sample(FieldOptions settings, bool reveal);
  std::wstring Miners(uint32_t owner, int frame, bool visible);
  uint32_t epoch_ = 0;
  FieldOptions options_;
  Clock::time_point next_{};
  bool reveal_ = false;
  std::vector<intent::Bar> bars_;
  cameo::Cache icons_;
  int last_scan_ = -1;
  support::OreSurvey ore_;
  int miner_logs_ = 0;
  clearing::Outgoing commands_;
  std::unordered_map<uint32_t, support::Miner> miners_;
};
}  // namespace yrtr::backend::features
