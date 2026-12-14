#pragma once

#include "backend/features/clearing_plan.h"
#include "backend/features/spin_plan.h"

namespace yrtr::backend::features {

class TankSpin {
 public:
  uint32_t Toggle(bool enabled, uint32_t epoch, uint32_t owner);
  uint32_t Update(uint32_t epoch, uint32_t owner);
  void Reset();
  bool Stopping() const { return stopping_; }

 private:
  bool ObserveOrders(bool baseline);
  uint32_t epoch_ = 0, owner_ = 0;
  spin::Squad group_;
  clearing::Outgoing outgoing_;
  bool stopping_ = false;
  int last_frame_ = -1;
};

}  // namespace yrtr::backend::features
