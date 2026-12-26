#pragma once

#include <cstdint>
#include <unordered_map>

#include "backend/features/clearing_plan.h"
#include "backend/features/fire_plan.h"

namespace yrtr::backend::features {

class FireControl {
 public:
  int Toggle(bool enabled, uint32_t epoch, uint32_t original_house);
  int Update(uint32_t epoch, uint32_t original_house, bool assist);
  void Reset();
  bool Owns(uint32_t uid, int event_id, uint32_t target) const;

 private:
  struct Member {
    clearing::Job job;
    clearing::Position anchor;
    fire::Standby standby;
  };

  void Observe(int frame, int house);
  std::unordered_map<uint32_t, Member> crew_;
  std::unordered_map<int, fire::Input> commands_;
  std::unordered_map<int, fire::Assignment> directed_;
  clearing::Outgoing outgoing_;
  uint32_t epoch_ = 0, owner_ = 0;
  int frame_ = -1, scan_ = -1, prune_ = 0;
  bool stop_ = false, assisting_ = false;
};

}
