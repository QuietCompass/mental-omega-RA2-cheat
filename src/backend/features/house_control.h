#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>

#include "protocol/model.h"

namespace yrpp {
class HouseClass;
class ScenarioClass;
}

namespace yrtr::backend::features {

class HouseControl {
 public:
  HouseControl() = default;
  ~HouseControl();

  bool Update(bool game_active);
  bool SetControlledHouse(uint32_t unique_id, bool game_active);

  const HouseControlState& state() const { return state_; }
  uint32_t session() const { return state_.available ? session_ : 0; }
  uint32_t takeover() const { return override_house_id_; }

 private:
  struct CachedName {
    int index = -1;
    std::string plain, country, display;
    std::wstring ui;
  };

  static yrpp::HouseClass* FindHouse(uint32_t unique_id);
  static bool IsHouseInCurrentArray(const yrpp::HouseClass* house);
  const std::string& DisplayName(const yrpp::HouseClass* house);

  void ResetSession();
  void CaptureSession(yrpp::ScenarioClass* scenario,
                      yrpp::HouseClass* original);
  bool Restore(bool refresh_ui);
  void SwitchTo(yrpp::HouseClass* house, bool refresh_ui);
  HouseControlState MakeState(bool game_active);

  HouseControlState state_;
  std::unordered_map<uint32_t, CachedName> names_;
  uint32_t session_ = 0;
  uintptr_t scenario_identity_ = 0;
  std::string scenario_file_;
  uint32_t original_house_id_ = 0;
  uintptr_t original_house_identity_ = 0;
  int last_frame_ = 0;
  uint32_t override_house_id_ = 0;
};

}
