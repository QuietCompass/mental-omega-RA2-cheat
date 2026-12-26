#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <unordered_map>

#include "backend/features/rejoin_plan.h"

namespace yrpp {
class FootClass;
class HouseClass;
}

namespace yrtr::backend::features {

class Rejoin {
 public:
  void Reset();
  bool Contains(uint32_t id) const { return pending_.contains(id); }
  bool Issued(uint32_t id, int slot) const;
  void Remember(yrpp::FootClass* unit, yrpp::HouseClass* player, int frame);
  void Update(yrpp::HouseClass* player, int frame, const std::unordered_map<int, int>& orders,
              std::unordered_map<int, int>& reserved,
              const std::function<bool(coast::Cell)>& danger);

 private:
  uint32_t owner_ = 0;
  std::array<rejoin::Roster, 10> groups_;
  std::unordered_map<uint32_t, rejoin::Job> pending_;
};

}
