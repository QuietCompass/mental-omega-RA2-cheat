#pragma once

#include <string>
#include <unordered_map>

namespace yrpp {
class TechnoTypeClass;
}

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

// Combines the presentation-only shroud renderer patch with local click and
// force-attack paths plus special-mover destination permission. These must
// always be enabled or disabled as one feature.
class LocalShroud {
 public:
  explicit LocalShroud(hook::MemoryAPI* memory);
  ~LocalShroud();

  bool SetEnabled(bool enabled, bool game_active);
  void Update(bool game_active);
  bool UpdateTarget();

  bool enabled() const { return enabled_; }
  const std::string& target_id() const { return target_id_; }
  yrpp::TechnoTypeClass* target_type() const { return target_type_; }

 private:
  struct OriginalMovementState {
    std::string id;
    bool move_to_shroud;
  };

  void ApplySpecialMovement();
  void RestoreSpecialMovement();
  void ResetForScenarioIfNeeded();

  hook::MemoryAPI* memory_;
  std::unordered_map<yrpp::TechnoTypeClass*, OriginalMovementState>
      movement_originals_;
  std::string scenario_file_;
  int scenario_unique_id_ = 0;
  bool scenario_initialized_ = false;
  bool enabled_ = false;
  bool left_button_down_ = false;
  yrpp::TechnoTypeClass* target_type_ = nullptr;
  std::string target_id_;
};

}  // namespace yrtr::backend::features
