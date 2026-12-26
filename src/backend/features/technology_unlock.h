#pragma once

#include <array>
#include <vector>

#include "backend/config.h"
#include "protocol/tech_action.h"

namespace yrtr {
struct TechStatus;
}

namespace yrpp {
class HouseClass;
class ObjectClass;
struct StripClass;
class TechnoTypeClass;
enum class AbstractType : unsigned int;
enum class CanBuildResult : int;
}

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

class TechnologyUnlock {
 public:
  TechnologyUnlock(Config* config, hook::MemoryAPI* memory);
  ~TechnologyUnlock();

  static bool __cdecl ShouldRetainBuildType(yrpp::AbstractType type, int index);

  void Update(bool game_active);
  void ResetSessionSources();
  void ApplyAction(TechActionResult& result);
  int ClearManualUnlocks();
  bool SetFactionEnabled(bool enabled, bool game_active);
  static bool ReadyForFaction();
  bool SetSelectedEnabled(bool enabled, bool game_active);

  static bool IsConfigured(const Config& config, int side, std::string_view id);
  void Inspect(const yrpp::TechnoTypeClass* type, TechStatus& status) const;
  bool Granted(std::string_view id) const;

 private:
  static TechnologyUnlock* active_instance_;
  static yrpp::CanBuildResult __fastcall CanBuildHook(
      yrpp::HouseClass* house, void*, const yrpp::TechnoTypeClass* tech,
      bool build_limit_only, bool allow_if_in_production);
  static yrpp::CanBuildResult __fastcall SingleplayerFactorySearchHook(
      yrpp::HouseClass* house, void*, const yrpp::TechnoTypeClass* tech,
      bool build_limit_only, bool allow_if_in_production);
  static bool __fastcall RecheckCameosHook(yrpp::StripClass* strip, void*);
  bool IsExplicitlyUnlocked(const yrpp::TechnoTypeClass* tech) const;
  bool ShouldRetain(const yrpp::TechnoTypeClass* tech) const;
  bool HasRetainedTech() const;
  static bool HasProductionQueued(const yrpp::TechnoTypeClass* tech);
  bool EnsureHooks();
  bool Unlock(yrpp::TechnoTypeClass* tech, TechList& source);
  bool EnsureRetainedCameos();
  bool SidebarChanged();
  bool LoadFactionSourcesForCurrentScenario();
  size_t UnlockScenarioOwnerTechnology(int side_index);
  void ClearFactionSourcesForUnloadedScenario();
  bool FactionSourceIdentityMatchesCurrentScenario() const;
  void Relock(TechList& source, bool game_active);
  bool RemoveSidebarCameo(yrpp::TechnoTypeClass* tech);
  void DisableHooksIfUnused();
  static yrpp::TechnoTypeClass* FirstSelectedType();

  Config* config_;
  hook::MemoryAPI* memory_;
  TechList faction_ids_;
  TechList scenario_faction_ids_;
  TechList selected_ids_;
  TechList catalog_ids_;
  TechList retiring_ids_;
  std::array<std::vector<uint64_t>, 4> sidebar_items_{};
  int sidebar_retry_ticks_ = 0;
  int sidebar_retry_delay_ = 1;
  bool sidebar_recheck_pending_ = false;
  bool faction_unlock_enabled_ = false;
  bool faction_sources_loaded_ = false;
  int faction_side_index_ = -1;
  uintptr_t faction_scenario_identity_ = 0;
  std::string faction_scenario_file_;
};

}
