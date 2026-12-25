#pragma once

namespace yrpp {
class BuildingClass;
class HouseClass;
}

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

namespace garrison {
bool OccupiedWrench(const yrpp::BuildingClass* building, const yrpp::HouseClass* player);
// The two UI queries may run separately. Neither keeps a target or a
// passenger pointer, and the second one must recheck the current garrison.
struct CursorFacts {
  bool occupied_by_player, click_repairable, repairable, strange;
  int health, strength;
};
constexpr bool OfferWrench(CursorFacts f) {
  return f.occupied_by_player && !f.click_repairable && f.repairable &&
         !f.strange && f.health > 0 && f.health < f.strength;
}
}  // namespace garrison

// Only affects the local wrench cursor. The native click, REPAIR event,
// cost and actual repair remain under the game's control.
class GarrisonedBuildingRepair {
 public:
  explicit GarrisonedBuildingRepair(hook::MemoryAPI* memory);

  bool SetEnabled(bool enabled);
  bool enabled() const { return enabled_; }

 private:
  hook::MemoryAPI* memory_;
  bool enabled_ = false;
};

}  // namespace yrtr::backend::features
