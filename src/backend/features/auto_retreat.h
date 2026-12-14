#pragma once

#include <cstdint>
#include <unordered_map>

#include "backend/features/retreat_plan.h"

namespace yrtr::backend::features {

class AutoRetreat {
 public:
  void Reset();
  void Update(uint32_t epoch, uint32_t original_house);

 private:
  uint32_t epoch_ = 0;
  int frame_ = -1;
  std::unordered_map<uint32_t, retreat::Trip> trips_;
  std::unordered_map<int, int> reserved_;
};

}  // namespace yrtr::backend::features
