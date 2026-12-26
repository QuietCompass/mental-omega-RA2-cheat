#pragma once

#include <functional>
#include <memory>

#include "backend/config.h"
#include "backend/preferences.h"
#include "backend/features/aircraft_recall.h"
#include "backend/features/auto_retreat.h"
#include "backend/features/battle_warning.h"
#include "backend/features/fire_control.h"
#include "backend/features/auto_clear.h"
#include "backend/features/tank_spin.h"
#include "backend/features/build_anywhere.h"
#include "backend/features/force_input.h"
#include "backend/features/game_overlay.h"
#include "backend/features/garrisoned_building_repair.h"
#include "backend/features/hidden_unit_display.h"
#include "backend/features/house_control.h"
#include "backend/features/inspection.h"
#include "backend/features/local_radar.h"
#include "backend/features/local_shroud.h"
#include "backend/features/map_boundary.h"
#include "backend/features/select_all_units.h"
#include "backend/features/technology_unlock.h"
#include "backend/features/unit_proxy_control.h"
#include "backend/features/weapon_modes.h"
#include "backend/hook/memory_api.h"
#include "base/macro.h"
#include "base/thread.h"
#include "protocol/model.h"

namespace yrtr::backend::hook {

class ITrainer {
 public:
  virtual ~ITrainer() = default;
  virtual State state() const = 0;
  virtual void set_on_state_updated(std::function<void(State)> callback) = 0;
  virtual void Update(double delta_seconds) = 0;
  virtual void OnCheckboxEvent(FnLabel label, bool enabled) = 0;
  virtual void OnHouseControlEvent(uint32_t unique_id) = 0;
  virtual void OnRecallEnemyAircraftEvent() = 0;
  virtual InspectionReply Inspect(const InspectionRequest& request) = 0;
  virtual TechActionResult OnTechAction(const TechAction& request) = 0;
  virtual bool OnWeaponMode(uint32_t epoch, uint32_t uid, int mode) = 0;
  virtual int OnClearManualTech(uint32_t epoch) = 0;
};

class Trainer final : public ITrainer {
 public:
  explicit Trainer(Config* config);
  ~Trainer() override = default;

  State state() const final {
    DCHECK(IsWithinGameLoopThread());
    return state_;
  }

  void set_on_state_updated(
      std::function<void(State)> callback) final {
    on_state_updated_ = std::move(callback);
  }

  void Update(double delta_seconds) final;
  void UpdateInterface();
  void OnCheckboxEvent(FnLabel label, bool enabled) final;
  void OnHouseControlEvent(uint32_t unique_id) final;
  void OnRecallEnemyAircraftEvent() final;
  InspectionReply Inspect(const InspectionRequest& request) final;
  TechActionResult OnTechAction(const TechAction& request) final;
  bool OnWeaponMode(uint32_t epoch, uint32_t uid, int mode) final;
  int OnClearManualTech(uint32_t epoch) final;

 private:
  void ApplyFeatureState(FnLabel label, bool enabled);
  void UpdateCheckboxState(FnLabel label, bool enabled);
  void SyncShroudTarget();
  void SyncHouseControl();
  void SyncTankSpin();
  void SyncTechnologySession();
  void SyncAircraftRecallAvailability(bool game_active);
  void PropagateStateIfDirty();

  State state_ = MakeDefaultState();
  std::function<void(State)> on_state_updated_;
  bool state_dirty_ = true;

  Preferences preferences_;
  bool restore_faction_ = false;
  std::unique_ptr<MemoryAPI> memory_;
  features::AircraftRecall aircraft_recall_;
  features::AutoRetreat auto_retreat_;
  features::warning::Monitor warnings_;
  features::FireControl fire_;
  features::weapon::Modes weapons_;
  features::AutoClear auto_clear_;
  features::TankSpin tank_spin_;
  features::BuildAnywhere build_anywhere_;
  features::ForceInput force_input_;
  features::GarrisonedBuildingRepair garrisoned_building_repair_;
  features::LocalShroud local_shroud_;
  features::LocalRadar local_radar_;
  features::HiddenUnitDisplay hidden_unit_display_;
  features::HouseControl house_control_;
  features::Inspection inspection_;
  features::MapBoundary map_boundary_;
  features::SelectAllUnits select_all_units_;
  features::TechnologyUnlock technology_unlock_;
  features::UnitProxyControl unit_proxy_control_;
  features::GameOverlay overlay_;

  DISALLOW_COPY_AND_ASSIGN(Trainer);
};

}
