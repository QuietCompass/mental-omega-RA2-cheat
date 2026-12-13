#pragma once

#include <cstdint>
#include <string>

#include "protocol/model.h"

namespace yrpp {
class HouseClass;
class ScenarioClass;
}

namespace yrtr::backend::features {

// Experimental local player-perspective switch. This changes only the local
// HouseClass::CurrentPlayer pointer; normal game input remains responsible for
// creating and broadcasting any synchronized commands.
class HouseControl {
 public:
  HouseControl() = default;
  ~HouseControl();

  bool Update(bool game_active);
  bool SetControlledHouse(uint32_t unique_id, bool game_active);

  const HouseControlState& state() const { return state_; }

 private:
  static yrpp::HouseClass* FindHouse(uint32_t unique_id);
  static bool IsHouseInCurrentArray(const yrpp::HouseClass* house);
  static std::string DisplayName(const yrpp::HouseClass* house);

  void ResetSession();
  void CaptureSession(yrpp::ScenarioClass* scenario,
                      yrpp::HouseClass* original);
  bool Restore(bool refresh_ui);
  void SwitchTo(yrpp::HouseClass* house, bool refresh_ui);
  HouseControlState MakeState(bool game_active) const;

  HouseControlState state_;
  uintptr_t scenario_identity_ = 0;
  std::string scenario_file_;
  uint32_t original_house_id_ = 0;
  uintptr_t original_house_identity_ = 0;
  int last_frame_ = 0;
  uint32_t override_house_id_ = 0;
};

}  // namespace yrtr::backend::features
