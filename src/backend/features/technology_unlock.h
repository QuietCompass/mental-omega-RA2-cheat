#pragma once

#include "backend/config.h"

namespace yrpp {
class HouseClass;
class ObjectClass;
struct StripClass;
class TechnoTypeClass;
enum class AbstractType : unsigned int;
enum class CanBuildResult : int;
}  // namespace yrpp

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

// Owns both technology-unlock sources. The two public toggles share the same
// local CanBuild hooks, while their ID sets remain independent.
class TechnologyUnlock {
 public:
  TechnologyUnlock(Config* config, hook::MemoryAPI* memory);
  ~TechnologyUnlock();

  // Assembly-bridge predicate; public only because MSVC permits __declspec
  // (naked) on a non-member function but not on a static member function.
  static bool __cdecl ShouldRetainBuildType(yrpp::AbstractType type, int index);

  void Update(bool game_active);
  bool SetFactionEnabled(bool enabled, bool game_active);
  bool SetSelectedEnabled(bool enabled, bool game_active,
                          yrpp::TechnoTypeClass* shroud_target);
  bool SetBuildTechnologyLockEnabled(bool enabled, bool game_active);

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
  bool CaptureBuildableSidebarTechnology();
  bool EnsureRetainedCameos();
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
  // Static roster selected from the configured Allied/Soviet/Epsilon/Foehn
  // table for the current player's side.
  TechList faction_ids_;
  // Types whose sections in the current map explicitly contain Owner= and
  // whose runtime GetOwners mask belongs to the current player's side. This
  // is separate so temporary map IDs never leak into the next scenario.
  TechList scenario_faction_ids_;
  TechList selected_ids_;
  // Snapshot of native/build-unlocked sidebar technology protected by the
  // independent lock toggle. It is another permission source, not a copy of
  // BuildType and never owns factory or queue state.
  TechList locked_ids_;
  // IDs removed from both public unlock sources but still present in a real
  // FactoryClass queue. They retain only their existing cameo until the
  // native queue drains; build-permission hooks deliberately ignore them.
  TechList retiring_ids_;
  // Set by the native RecheckCameos call wrapper and consumed once from the
  // normal game-loop update. This is event-driven repair, not a timer.
  bool sidebar_recheck_pending_ = false;
  bool build_technology_lock_enabled_ = false;
  bool faction_unlock_enabled_ = false;
  bool faction_sources_loaded_ = false;
  int faction_side_index_ = -1;
  int faction_scenario_unique_id_ = 0;
  std::string faction_scenario_file_;
};

}  // namespace yrtr::backend::features
