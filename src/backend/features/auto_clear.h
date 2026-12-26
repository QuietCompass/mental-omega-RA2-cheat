#pragma once

#include "backend/features/clearing_plan.h"

namespace yrpp {
class AbstractClass;
}

namespace yrtr::backend::features {
class AutoClear {
 public:
  uint32_t Toggle(bool enabled, uint32_t epoch, uint32_t owner);
  uint32_t Update(uint32_t epoch, uint32_t owner);
  void Reset();
  bool Stopping() const { return stopping_; }
  bool Owns(uint32_t uid, int event_id, const yrpp::AbstractClass* target,
            uint32_t techno_id) const;

 private:
  void ObserveOrders(bool baseline);
  void Tick(uint32_t epoch, uint32_t owner, bool stop);
  clearing::Group group_;
  clearing::WallIndex walls_;
  clearing::Outgoing outgoing_;
  int frame_ = -1;
  bool stopping_ = false;
};
}
