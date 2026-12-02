#include "backend/features/technology_unlock.h"

#include <algorithm>
#include <array>
#include <cctype>

#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "AircraftTypeClass.h"
#include "BuildingTypeClass.h"
#include "CCINIClass.h"
#include "FactoryClass.h"
#include "HouseClass.h"
#include "HouseTypeClass.h"
#include "InfantryTypeClass.h"
#include "ObjectClass.h"
#include "ScenarioClass.h"
#include "SessionClass.h"
#include "SidebarClass.h"
#include "TechnoTypeClass.h"
#include "UnitTypeClass.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "backend/hook/hook_point.h"
#include "backend/hook/memory_api.h"
#include "base/logging.h"

namespace yrtr::backend::features {
namespace {

constexpr std::array<hook::HookPoint, 9> kHookPoints = {
    hook::kHpLocalTechSidebarInfantry,
    hook::kHpLocalTechSidebarUnit,
    hook::kHpLocalTechSidebarAircraft,
    hook::kHpLocalTechSidebarBuilding,
    hook::kHpLocalTechSidebarStatus,
    hook::kHpLocalTechCameoRemoval,
    hook::kHpSingleplayerTechFactorySearch,
    hook::kHpLocalTechRecheckCameos,
    hook::kHpLocalTechPreventUnlockedCameoRemoval};

constexpr std::array<hook::HookPoint, 6> kCanBuildHookPoints = {
    hook::kHpLocalTechSidebarInfantry, hook::kHpLocalTechSidebarUnit,
    hook::kHpLocalTechSidebarAircraft, hook::kHpLocalTechSidebarBuilding,
    hook::kHpLocalTechSidebarStatus,   hook::kHpLocalTechCameoRemoval};

constexpr std::array<std::string_view, 4> kFactionNames = {"allied", "soviet",
                                                           "epsilon", "foehn"};

std::string NormalizeId(std::string_view id) {
  std::string normalized(id);
  std::ranges::transform(normalized, normalized.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return normalized;
}

yrpp::BuildType* FindSidebarCameo(yrpp::AbstractType type, int index) {
  yrpp::SidebarClass* sidebar = yrpp::SidebarClass::Instance;
  for (yrpp::StripClass& tab : sidebar->Tabs) {
    const int count =
        std::clamp(tab.CameoCount, 0, static_cast<int>(std::size(tab.Cameos)));
    for (int i = 0; i < count; ++i) {
      if (tab.Cameos[i].ItemType == type && tab.Cameos[i].ItemIndex == index) {
        return &tab.Cameos[i];
      }
    }
  }
  return nullptr;
}

bool SidebarContains(yrpp::AbstractType type, int index) {
  return FindSidebarCameo(type, index) != nullptr;
}

template <typename T>
yrpp::TechnoTypeClass* FindTypeAt(int index) {
  if (index < 0 || index >= T::Array->Count) {
    return nullptr;
  }
  return T::Array->Items[index];
}

yrpp::TechnoTypeClass* FindBuildType(yrpp::AbstractType type, int index) {
  switch (type) {
    case yrpp::AbstractType::AircraftType:
      return FindTypeAt<yrpp::AircraftTypeClass>(index);
    case yrpp::AbstractType::BuildingType:
      return FindTypeAt<yrpp::BuildingTypeClass>(index);
    case yrpp::AbstractType::InfantryType:
      return FindTypeAt<yrpp::InfantryTypeClass>(index);
    case yrpp::AbstractType::UnitType:
      return FindTypeAt<yrpp::UnitTypeClass>(index);
    default:
      return nullptr;
  }
}

}  // namespace

TechnologyUnlock* TechnologyUnlock::active_instance_ = nullptr;

TechnologyUnlock::TechnologyUnlock(Config* config, hook::MemoryAPI* memory)
    : config_(config), memory_(memory) {
  CHECK_NOTNULL(config_);
  CHECK_NOTNULL(memory_);
  CHECK(active_instance_ == nullptr);
  active_instance_ = this;
}

TechnologyUnlock::~TechnologyUnlock() {
  CHECK(active_instance_ == this);
  active_instance_ = nullptr;
}

yrpp::CanBuildResult __fastcall TechnologyUnlock::CanBuildHook(
    yrpp::HouseClass* house, void*, const yrpp::TechnoTypeClass* tech,
    bool build_limit_only, bool allow_if_in_production) {
  if (active_instance_ != nullptr && house == yrpp::HouseClass::CurrentPlayer &&
      active_instance_->IsExplicitlyUnlocked(tech)) {
    return yrpp::CanBuildResult::Buildable;
  }
  return house->CanBuild(tech, build_limit_only, allow_if_in_production);
}

yrpp::CanBuildResult __fastcall TechnologyUnlock::SingleplayerFactorySearchHook(
    yrpp::HouseClass* house, void*, const yrpp::TechnoTypeClass* tech,
    bool build_limit_only, bool allow_if_in_production) {
  // 0x5F79A3 runs again when a synchronized Produce event searches for a
  // compatible factory. Bypassing this call in LAN/Internet would let only
  // the modified peer create the production queue and desynchronize the
  // match, so map-level TechLevel/prerequisite overrides are bypassed only
  // when no remote simulation exists.
  if (yrpp::SessionClass::IsSingleplayer() && active_instance_ != nullptr &&
      house == yrpp::HouseClass::CurrentPlayer &&
      active_instance_->IsExplicitlyUnlocked(tech)) {
    return yrpp::CanBuildResult::Buildable;
  }
  return house->CanBuild(tech, build_limit_only, allow_if_in_production);
}

bool __fastcall TechnologyUnlock::RecheckCameosHook(yrpp::StripClass* strip,
                                                    void*) {
  using RecheckCameosFn = bool(__thiscall*)(yrpp::StripClass*);
  const bool changed = reinterpret_cast<RecheckCameosFn>(
      hook::kFnStripClassRecheckCameos)(strip);
  if (active_instance_ != nullptr) {
    active_instance_->sidebar_recheck_pending_ = true;
  }
  return changed;
}

bool __cdecl TechnologyUnlock::ShouldRetainBuildType(yrpp::AbstractType type,
                                                     int index) {
  return active_instance_ != nullptr &&
         yrpp::HouseClass::CurrentPlayer != nullptr &&
         active_instance_->ShouldRetain(FindBuildType(type, index));
}

namespace {

bool __cdecl ShouldRetainUnlockedBuildType(yrpp::AbstractType type, int index) {
  return TechnologyUnlock::ShouldRetainBuildType(type, index);
}

// All rejection paths in StripClass::RecheckCameos converge at 0x006AA7B6
// with ESI pointing to the current 0x34-byte BuildType and EDI equal to zero.
// The following native block may enqueue EventType::Abandon through
// BuildType::CurrentFactory, clear the row, and decrement CameoCount.
//
// Resolve the type from the stable ItemType/ItemIndex pair rather than EBX:
// the null-FindFactory path can arrive here without a usable EBX. Explicitly
// retained rows take the native keep exit before any queue or progress write.
// Otherwise reproduce the overwritten mov/cmp exactly. pushad protects the
// game's registers while the __cdecl predicate is evaluated; popad does not
// alter the flags produced by test.
void __declspec(naked) PreventUnlockedCameoRemovalHook() {
  static constexpr uint32_t kResumeOriginal =
      hook::GetJumpBack(hook::kHpLocalTechPreventUnlockedCameoRemoval);
  static constexpr uint32_t kRetainPath = 0x006AAA68;
  __asm {
    pushad
    mov eax, dword ptr [esi]
    mov ecx, dword ptr [esi + 4]
    push eax
    push ecx
    call ShouldRetainUnlockedBuildType
    add esp, 8
    test al, al
    popad
    jne Retain

    mov eax, dword ptr [esp + 0x2C]
    cmp dword ptr [eax], edi
    jmp [kResumeOriginal]

  Retain:
    jmp [kRetainPath]
  }
}

}  // namespace

bool TechnologyUnlock::IsExplicitlyUnlocked(
    const yrpp::TechnoTypeClass* tech) const {
  if (tech == nullptr) {
    return false;
  }
  const std::string id = NormalizeId(tech->ID);
  return faction_ids_.contains(id) || scenario_faction_ids_.contains(id) ||
         selected_ids_.contains(id) || locked_ids_.contains(id);
}

bool TechnologyUnlock::ShouldRetain(const yrpp::TechnoTypeClass* tech) const {
  if (tech == nullptr) {
    return false;
  }
  const std::string id = NormalizeId(tech->ID);
  return faction_ids_.contains(id) || scenario_faction_ids_.contains(id) ||
         selected_ids_.contains(id) || locked_ids_.contains(id) ||
         retiring_ids_.contains(id);
}

bool TechnologyUnlock::HasRetainedTech() const {
  return !faction_ids_.empty() || !scenario_faction_ids_.empty() ||
         !selected_ids_.empty() || !locked_ids_.empty() ||
         !retiring_ids_.empty() || build_technology_lock_enabled_;
}

bool TechnologyUnlock::HasProductionQueued(const yrpp::TechnoTypeClass* tech) {
  yrpp::HouseClass* player = yrpp::HouseClass::CurrentPlayer;
  if (tech == nullptr || player == nullptr) {
    return false;
  }
  // FindByOwnerAndProduct only reads FactoryClass::CountTotal. Do not copy its
  // result into BuildType::CurrentFactory or otherwise rebind a cameo: that
  // previously caused one factory to be shared by unrelated BuildType rows.
  return yrpp::FactoryClass::FindByOwnerAndProduct(player, tech) != nullptr;
}

bool TechnologyUnlock::EnsureHooks() {
  std::array<bool, kHookPoints.size()> already_installed{};
  for (size_t i = 0; i < kHookPoints.size(); ++i) {
    already_installed[i] = memory_->HasHook(kHookPoints[i]);
  }

  bool ok = true;
  for (const hook::HookPoint& point : kCanBuildHookPoints) {
    ok = memory_->HookCall(point, CanBuildHook) && ok;
  }
  ok = memory_->HookCall(hook::kHpSingleplayerTechFactorySearch,
                         SingleplayerFactorySearchHook) &&
       ok;
  ok = memory_->HookCall(hook::kHpLocalTechRecheckCameos, RecheckCameosHook) &&
       ok;
  ok = memory_->HookJump(hook::kHpLocalTechPreventUnlockedCameoRemoval,
                         PreventUnlockedCameoRemovalHook) &&
       ok;
  if (!ok) {
    for (size_t i = 0; i < kHookPoints.size(); ++i) {
      if (!already_installed[i]) {
        memory_->RestoreHook(kHookPoints[i]);
      }
    }
  }
  return ok;
}

bool TechnologyUnlock::Unlock(yrpp::TechnoTypeClass* tech, TechList& source) {
  if (tech == nullptr) {
    return false;
  }
  const yrpp::AbstractType type = tech->WhatAmI();
  if (type != yrpp::AbstractType::BuildingType &&
      type != yrpp::AbstractType::UnitType &&
      type != yrpp::AbstractType::InfantryType &&
      type != yrpp::AbstractType::AircraftType) {
    return false;
  }
  const int index = tech->GetArrayIndex();
  if (index < 0) {
    return false;
  }
  const std::string id = NormalizeId(tech->ID);
  retiring_ids_.erase(id);
  source.emplace(id);
  if (build_technology_lock_enabled_) {
    locked_ids_.emplace(id);
  }
  if (!SidebarContains(type, index)) {
    yrpp::SidebarClass::Instance->AddCameo(type, index);
  }
  return true;
}

bool TechnologyUnlock::CaptureBuildableSidebarTechnology() {
  yrpp::HouseClass* player = yrpp::HouseClass::CurrentPlayer;
  if (player == nullptr) {
    return false;
  }

  bool captured = false;
  for (yrpp::StripClass& tab : yrpp::SidebarClass::Instance->Tabs) {
    const int count =
        std::clamp(tab.CameoCount, 0, static_cast<int>(std::size(tab.Cameos)));
    for (int i = 0; i < count; ++i) {
      yrpp::TechnoTypeClass* tech =
          FindBuildType(tab.Cameos[i].ItemType, tab.Cameos[i].ItemIndex);
      if (tech == nullptr) {
        continue;
      }
      const std::string id = NormalizeId(tech->ID);
      const bool unlocked_by_existing_source =
          faction_ids_.contains(id) || scenario_faction_ids_.contains(id) ||
          selected_ids_.contains(id);
      if (!unlocked_by_existing_source && player->CanBuild(tech, false, true) !=
                                              yrpp::CanBuildResult::Buildable) {
        continue;
      }
      retiring_ids_.erase(id);
      captured = locked_ids_.emplace(id).second || captured;
    }
  }
  return captured;
}

bool TechnologyUnlock::EnsureRetainedCameos() {
  bool added = false;
  auto ensure_source = [this, &added](const TechList& source) {
    for (const std::string& id : source) {
      yrpp::TechnoTypeClass* tech = yrpp::TechnoTypeClass::Find(id.c_str());
      if (tech == nullptr) {
        continue;
      }
      const yrpp::AbstractType type = tech->WhatAmI();
      const int index = tech->GetArrayIndex();
      if (index >= 0 && !SidebarContains(type, index)) {
        added = yrpp::SidebarClass::Instance->AddCameo(type, index) || added;
      }
    }
  };
  ensure_source(faction_ids_);
  ensure_source(scenario_faction_ids_);
  ensure_source(selected_ids_);
  ensure_source(locked_ids_);
  ensure_source(retiring_ids_);
  return added;
}

bool TechnologyUnlock::FactionSourceIdentityMatchesCurrentScenario() const {
  const yrpp::ScenarioClass* scenario = yrpp::ScenarioClass::Instance;
  const yrpp::HouseClass* player = yrpp::HouseClass::CurrentPlayer;
  return faction_sources_loaded_ && scenario != nullptr && player != nullptr &&
         player->Type != nullptr &&
         faction_scenario_unique_id_ == scenario->UniqueID &&
         faction_scenario_file_ == scenario->FileName &&
         faction_side_index_ == player->Type->SideIndex;
}

void TechnologyUnlock::ClearFactionSourcesForUnloadedScenario() {
  faction_ids_.clear();
  scenario_faction_ids_.clear();
  faction_sources_loaded_ = false;
  faction_side_index_ = -1;
  faction_scenario_unique_id_ = 0;
  faction_scenario_file_.clear();
}

size_t TechnologyUnlock::UnlockScenarioOwnerTechnology(int side_index) {
  yrpp::ScenarioClass* scenario = yrpp::ScenarioClass::Instance;
  if (scenario == nullptr || scenario->FileName[0] == '\0') {
    return 0;
  }

  DWORD side_owner_mask = 0;
  for (yrpp::HouseTypeClass* house_type : *yrpp::HouseTypeClass::Array) {
    if (house_type == nullptr || house_type->SideIndex != side_index) {
      continue;
    }
    // Owner= is parsed as a HouseType bitfield. Match the exact parent
    // country index used by HouseClass::InOwners/CanExpectToBuild so custom
    // countries and Ares inheritance retain the game's own semantics.
    const int owner_index = house_type->FindParentCountryIndex();
    if (owner_index >= 0 && owner_index < 32) {
      side_owner_mask |= DWORD{1} << owner_index;
    }
  }
  if (side_owner_mask == 0) {
    LOG_F(WARNING, "No Owner= country mask for player side index={}",
          side_index);
    return 0;
  }

  yrpp::CCINIClass* map_ini = yrpp::CCINIClass::LoadINIFile(scenario->FileName);
  if (map_ini == nullptr) {
    LOG_F(WARNING, "Failed to open scenario INI file={}", scenario->FileName);
    return 0;
  }

  size_t owner_sections = 0;
  size_t unlocked = 0;
  for (yrpp::TechnoTypeClass* tech : *yrpp::TechnoTypeClass::Array) {
    if (tech == nullptr || tech->ID[0] == '\0' ||
        !map_ini->Exists(tech->ID, "Owner")) {
      continue;
    }
    ++owner_sections;
    if ((tech->GetOwners() & side_owner_mask) == 0) {
      continue;
    }
    unlocked += Unlock(tech, scenario_faction_ids_);
  }
  yrpp::CCINIClass::UnloadINIFile(map_ini);

  LOG_F(INFO,
        "Scenario Owner= technology file={} side={} sections={} "
        "unlocked={}",
        scenario->FileName, side_index, owner_sections, unlocked);
  return unlocked;
}

bool TechnologyUnlock::LoadFactionSourcesForCurrentScenario() {
  yrpp::HouseClass* player = yrpp::HouseClass::CurrentPlayer;
  yrpp::ScenarioClass* scenario = yrpp::ScenarioClass::Instance;
  if (player == nullptr || player->Type == nullptr || scenario == nullptr) {
    return false;
  }
  const int side_index = player->Type->SideIndex;
  if (side_index < 0 || side_index >= static_cast<int>(kFactionNames.size())) {
    LOG_F(WARNING, "Unsupported player side index={}", side_index);
    return false;
  }
  const auto faction = config_->tech_factions().find(kFactionNames[side_index]);
  if (faction == config_->tech_factions().end() || !EnsureHooks()) {
    return false;
  }

  size_t configured_unlocked = 0;
  for (const std::string& id : faction->second) {
    configured_unlocked +=
        Unlock(yrpp::TechnoTypeClass::Find(id.c_str()), faction_ids_);
  }
  const size_t scenario_unlocked = UnlockScenarioOwnerTechnology(side_index);
  if (configured_unlocked + scenario_unlocked == 0) {
    return false;
  }

  faction_sources_loaded_ = true;
  faction_side_index_ = side_index;
  faction_scenario_unique_id_ = scenario->UniqueID;
  faction_scenario_file_ = scenario->FileName;
  LOG_F(INFO, "Faction technology side={} configured={} scenario_owner={}",
        side_index, configured_unlocked, scenario_unlocked);
  yrpp::SidebarClass::Instance->SidebarNeedsRepaint();
  return true;
}

bool TechnologyUnlock::RemoveSidebarCameo(yrpp::TechnoTypeClass* tech) {
  if (tech == nullptr) {
    return false;
  }
  yrpp::HouseClass* player = yrpp::HouseClass::CurrentPlayer;
  if (player != nullptr && player->CanBuild(tech, false, true) !=
                               yrpp::CanBuildResult::Unbuildable) {
    return false;
  }

  const yrpp::AbstractType type = tech->WhatAmI();
  const int index = tech->GetArrayIndex();
  bool removed = false;
  for (yrpp::StripClass& tab : yrpp::SidebarClass::Instance->Tabs) {
    int count =
        std::clamp(tab.CameoCount, 0, static_cast<int>(std::size(tab.Cameos)));
    for (int i = 0; i < count;) {
      if (tab.Cameos[i].ItemType != type || tab.Cameos[i].ItemIndex != index) {
        ++i;
        continue;
      }
      for (int j = i; j + 1 < count; ++j) {
        tab.Cameos[j] = tab.Cameos[j + 1];
      }
      --count;
      tab.CameoCount = count;
      tab.Cameos[count] = yrpp::BuildType{};
      tab.TopRowIndex =
          std::clamp(tab.TopRowIndex, 0, std::max(0, (count - 1) / 2));
      tab.NeedsRedraw = true;
      removed = true;
    }
  }
  return removed;
}

void TechnologyUnlock::DisableHooksIfUnused() {
  if (HasRetainedTech()) {
    return;
  }
  for (const hook::HookPoint& point : kHookPoints) {
    if (!memory_->RestoreHook(point)) {
      LOG_F(WARNING, "Failed to restore local technology hook at={:08X}",
            point.address);
    }
  }
}

void TechnologyUnlock::Relock(TechList& source, bool game_active) {
  TechList removed;
  removed.swap(source);
  if (!game_active) {
    for (const std::string& id : removed) {
      retiring_ids_.erase(id);
    }
    DisableHooksIfUnused();
    return;
  }
  for (const std::string& id : removed) {
    yrpp::TechnoTypeClass* tech = yrpp::TechnoTypeClass::Find(id.c_str());
    if (IsExplicitlyUnlocked(tech)) {
      continue;
    }
    if (HasProductionQueued(tech)) {
      retiring_ids_.emplace(id);
      continue;
    }
    retiring_ids_.erase(id);
    RemoveSidebarCameo(tech);
  }
  DisableHooksIfUnused();
  yrpp::SidebarClass::Instance->SidebarNeedsRepaint();
}

void TechnologyUnlock::Update(bool game_active) {
  if (!game_active) {
    if (faction_unlock_enabled_) {
      ClearFactionSourcesForUnloadedScenario();
    }
    sidebar_recheck_pending_ = false;
    retiring_ids_.clear();
    DisableHooksIfUnused();
    return;
  }

  if (faction_unlock_enabled_) {
    if (!faction_sources_loaded_) {
      LoadFactionSourcesForCurrentScenario();
    } else if (!FactionSourceIdentityMatchesCurrentScenario()) {
      yrpp::ScenarioClass* scenario = yrpp::ScenarioClass::Instance;
      yrpp::HouseClass* player = yrpp::HouseClass::CurrentPlayer;
      const bool same_scenario =
          scenario != nullptr &&
          faction_scenario_unique_id_ == scenario->UniqueID &&
          faction_scenario_file_ == scenario->FileName;
      if (same_scenario && player != nullptr && player->Type != nullptr &&
          faction_side_index_ != player->Type->SideIndex) {
        Relock(faction_ids_, true);
        Relock(scenario_faction_ids_, true);
        faction_sources_loaded_ = false;
      } else {
        // A new scenario owns a new set of runtime type objects and a rebuilt
        // sidebar. Drop only stable IDs here; never resolve the previous
        // map's temporary types against the new arrays.
        ClearFactionSourcesForUnloadedScenario();
      }
      LoadFactionSourcesForCurrentScenario();
    }
  }

  bool removed_cameo = false;
  for (auto it = retiring_ids_.begin(); it != retiring_ids_.end();) {
    yrpp::TechnoTypeClass* tech = yrpp::TechnoTypeClass::Find(it->c_str());
    if (IsExplicitlyUnlocked(tech)) {
      const auto current = it++;
      retiring_ids_.erase(current);
      continue;
    }
    if (HasProductionQueued(tech)) {
      ++it;
      continue;
    }
    removed_cameo = RemoveSidebarCameo(tech) || removed_cameo;
    const auto current = it++;
    retiring_ids_.erase(current);
  }

  bool added_cameo = false;
  if (sidebar_recheck_pending_) {
    sidebar_recheck_pending_ = false;
    if (build_technology_lock_enabled_) {
      CaptureBuildableSidebarTechnology();
    }
    added_cameo = EnsureRetainedCameos();
  }
  DisableHooksIfUnused();
  if (removed_cameo || added_cameo) {
    yrpp::SidebarClass::Instance->SidebarNeedsRepaint();
  }
}

yrpp::TechnoTypeClass* TechnologyUnlock::FirstSelectedType() {
  for (int i = 0; i < yrpp::ObjectClass::CurrentObjects->Count; ++i) {
    if (yrpp::ObjectClass* object =
            yrpp::ObjectClass::CurrentObjects->GetItem(i)) {
      return object->GetTechnoType();
    }
  }
  return nullptr;
}

bool TechnologyUnlock::SetFactionEnabled(bool enabled, bool game_active) {
  if (!enabled) {
    faction_unlock_enabled_ = false;
    faction_sources_loaded_ = false;
    Relock(faction_ids_, game_active);
    Relock(scenario_faction_ids_, game_active);
    faction_side_index_ = -1;
    faction_scenario_unique_id_ = 0;
    faction_scenario_file_.clear();
    return false;
  }
  if (!game_active) {
    LOG_F(WARNING, "Faction technology unlock requires an active scenario");
    return false;
  }

  if (faction_unlock_enabled_ && faction_sources_loaded_ &&
      FactionSourceIdentityMatchesCurrentScenario()) {
    return true;
  }

  if (faction_unlock_enabled_ && faction_sources_loaded_) {
    yrpp::ScenarioClass* scenario = yrpp::ScenarioClass::Instance;
    yrpp::HouseClass* player = yrpp::HouseClass::CurrentPlayer;
    const bool same_scenario =
        scenario != nullptr &&
        faction_scenario_unique_id_ == scenario->UniqueID &&
        faction_scenario_file_ == scenario->FileName;
    if (same_scenario && player != nullptr && player->Type != nullptr &&
        faction_side_index_ != player->Type->SideIndex) {
      Relock(faction_ids_, true);
      Relock(scenario_faction_ids_, true);
      faction_sources_loaded_ = false;
    } else {
      ClearFactionSourcesForUnloadedScenario();
    }
  }

  faction_unlock_enabled_ = true;
  if (!LoadFactionSourcesForCurrentScenario()) {
    faction_unlock_enabled_ = false;
    ClearFactionSourcesForUnloadedScenario();
    DisableHooksIfUnused();
    return false;
  }
  return true;
}

bool TechnologyUnlock::SetSelectedEnabled(
    bool enabled, bool game_active, yrpp::TechnoTypeClass* shroud_target) {
  if (!enabled) {
    Relock(selected_ids_, game_active);
    return false;
  }
  if (!game_active) {
    return false;
  }
  yrpp::TechnoTypeClass* selected =
      shroud_target != nullptr ? shroud_target : FirstSelectedType();
  if (selected == nullptr || !EnsureHooks() ||
      !Unlock(selected, selected_ids_)) {
    DisableHooksIfUnused();
    return false;
  }
  yrpp::SidebarClass::Instance->SidebarNeedsRepaint();
  return true;
}

bool TechnologyUnlock::SetBuildTechnologyLockEnabled(bool enabled,
                                                     bool game_active) {
  if (!enabled) {
    build_technology_lock_enabled_ = false;
    Relock(locked_ids_, game_active);
    return false;
  }
  if (!game_active) {
    LOG_F(WARNING, "Build technology lock requires an active scenario");
    return false;
  }
  if (!EnsureHooks()) {
    return false;
  }

  build_technology_lock_enabled_ = true;
  const bool captured = CaptureBuildableSidebarTechnology();
  if (captured) {
    yrpp::SidebarClass::Instance->SidebarNeedsRepaint();
  }
  return true;
}

}  // namespace yrtr::backend::features
