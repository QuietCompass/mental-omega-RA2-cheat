#include "backend/features/technology_unlock.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>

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
#include "backend/features/inspection_text.h"
#include "backend/features/sidebar_cameos.h"
#include "backend/features/tech_catalog.h"
#include "backend/hook/hook_point.h"
#include "backend/hook/memory_api.h"
#include "base/logging.h"
#include "protocol/inspection.h"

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

bool Readable(const void* start, size_t bytes) {
  MEMORY_BASIC_INFORMATION region{};
  if (!VirtualQuery(start, &region, sizeof(region)) || region.State != MEM_COMMIT ||
      (region.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
  const size_t offset = reinterpret_cast<uintptr_t>(start) -
                        reinterpret_cast<uintptr_t>(region.BaseAddress);
  return offset < region.RegionSize && bytes <= region.RegionSize - offset;
}

struct SidebarModule {
  uint32_t base = 0;
  bool valid = true;

  const sidebar::DynamicStrip* Strips() const {
    return base ? reinterpret_cast<const sidebar::DynamicStrip*>(
                      base + hook::kAresCameoVectors) : nullptr;
  }
};

SidebarModule ResolveSidebarModule() {
  const auto dll = GetModuleHandleW(L"Ares.dll");
  if (!dll) return {};
  const auto base = reinterpret_cast<uint32_t>(dll);
  auto matches = [base](uint32_t rva, const void* bytes, size_t size) {
    const auto* p = reinterpret_cast<const void*>(base + rva);
    MEMORY_BASIC_INFORMATION info{};
    return Readable(p, size) && VirtualQuery(p, &info, sizeof(info)) &&
           reinterpret_cast<uint32_t>(info.AllocationBase) == base &&
           std::memcmp(p, bytes, size) == 0;
  };
  const uint32_t items = base + hook::kAresCameoVectors +
                         offsetof(sidebar::DynamicStrip, items);
  const uint32_t count = base + hook::kAresCameoVectors +
                         offsetof(sidebar::DynamicStrip, count);
  SidebarModule module{base};
  module.valid =
      reinterpret_cast<uint32_t>(GetProcAddress(dll, "StripClass_Draw_GetCameo1")) ==
          base + hook::kAresDrawCameo &&
      reinterpret_cast<uint32_t>(GetProcAddress(dll, "StripClass_RecheckCameos")) ==
          base + hook::kAresRecheckCameos &&
      matches(hook::kAresDrawItemsOperand, &items, sizeof(items)) &&
      matches(hook::kAresRecheckItemsOperand, &items, sizeof(items)) &&
      matches(hook::kAresRecheckCountOperand, &count, sizeof(count)) &&
      matches(hook::kAresRemovePredicate, hook::kAresPredicateEntry.data(),
              hook::kAresPredicateEntry.size()) &&
      Readable(module.Strips(), 4 * sizeof(sidebar::DynamicStrip));
  if (module.valid) {
    LOG_F(INFO, "Ares 3.0 dynamic sidebar verified");
  } else {
    LOG_F(WARNING, "Ares sidebar layout mismatch, deferring technology changes");
  }
  return module;
}

const SidebarModule& SidebarRuntime() {
  // Syringe loads all extensions before the first gameplay update. Only the
  // module base survives a match change, never a vector allocation or object.
  static const SidebarModule module = ResolveSidebarModule();
  return module;
}

std::optional<sidebar::View> ReadSidebar() {
  auto* bar = yrpp::SidebarClass::Instance.get();
  const auto& module = SidebarRuntime();
  if (!bar || !module.valid) return std::nullopt;
  return sidebar::Read(bar->Tabs, bar->ActiveTabIndex, module.Strips(), Readable);
}

bool SidebarContains(yrpp::AbstractType type, int index) {
  const auto view = ReadSidebar();
  return view && view->Find({type, index}) >= 0;
}

bool SidebarReady() { return ReadSidebar().has_value(); }

int TabOf(sidebar::Key key) {
  return yrpp::SidebarClass::GetObjectTabIdx(key.type, key.index, 0);
}

sidebar::AddResult AddMissingCameo(yrpp::AbstractType kind, int index) {
  return sidebar::Ensure({kind, index}, ReadSidebar, TabOf, [](sidebar::Key key) {
    yrpp::SidebarClass::Instance->AddCameo(key.type, key.index);
  });
}

using RecheckCameosFn = bool(__thiscall*)(yrpp::StripClass*);
thread_local std::optional<sidebar::Key> revoking_cameo;

// Ares's first-rejection scan and subsequent compaction each push one row.
// The original predicate returns bool in AL and pops four bytes (ret 4).
// Intercept only these two UI decisions, before the native removal path
// could abandon a retained order. All other checks retain their original ABI.
bool __stdcall AresShouldRemoveCameo(const yrpp::BuildType* row) {
  if (!row) return false;
  using Predicate = bool(__stdcall*)(const yrpp::BuildType*);
  const auto native = reinterpret_cast<Predicate>(
      SidebarRuntime().base + hook::kAresRemovePredicate);
  return sidebar::ShouldRemove(*row, revoking_cameo,
                               TechnologyUnlock::ShouldRetainBuildType, native);
}

template <typename T>
yrpp::TechnoTypeClass* FindTypeAt(int index) {
  const auto& types = *T::Array;
  if (!types.IsInitialized || !types.Items || types.Count > types.Capacity ||
      index < 0 || index >= types.Count) {
    return nullptr;
  }
  return types.Items[index];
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
  return tech && std::memchr(tech->ID, 0, sizeof(tech->ID)) && Granted(tech->ID);
}

bool TechnologyUnlock::Granted(std::string_view type_id) const {
  const std::string id = NormalizeId(type_id);
  return faction_ids_.contains(id) || scenario_faction_ids_.contains(id) ||
         selected_ids_.contains(id) || catalog_ids_.contains(id) ||
         locked_ids_.contains(id);
}

bool TechnologyUnlock::ShouldRetain(const yrpp::TechnoTypeClass* tech) const {
  if (!tech || !tech->ID[0] || !std::memchr(tech->ID, 0, sizeof(tech->ID))) {
    return false;
  }
  return IsExplicitlyUnlocked(tech) || retiring_ids_.contains(NormalizeId(tech->ID));
}

bool TechnologyUnlock::HasRetainedTech() const {
  return !faction_ids_.empty() || !scenario_faction_ids_.empty() ||
         !selected_ids_.empty() || !catalog_ids_.empty() || !locked_ids_.empty() ||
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
  return !ProductionReady() ||
         yrpp::FactoryClass::FindByOwnerAndProduct(player, tech) != nullptr;
}

bool TechnologyUnlock::IsConfigured(const Config& config, int side,
                                    std::string_view id) {
  if (side < 0 || side >= static_cast<int>(kFactionNames.size())) {
    return false;
  }
  const auto roster = config.tech_factions().find(kFactionNames[side]);
  return roster != config.tech_factions().end() &&
         roster->second.contains(NormalizeId(id));
}

void TechnologyUnlock::Inspect(const yrpp::TechnoTypeClass* type,
                               TechStatus& status) const {
  const auto* player = yrpp::HouseClass::CurrentPlayer.get();
  if (!type || !player || !player->Type) return;
  const auto kind = type->WhatAmI();
  const int index = type->GetArrayIndex();
  if (FindBuildType(kind, index) != type) return;

  const auto id = NormalizeId(type->ID);
  status.found = true;
  status.configured_unlock = faction_ids_.contains(id);
  status.scenario_unlock = scenario_faction_ids_.contains(id);
  status.selected_unlock = selected_ids_.contains(id);
  status.catalog_unlock = catalog_ids_.contains(id);
  status.locked = locked_ids_.contains(id);
  status.retiring = retiring_ids_.contains(id);
  status.sidebar = SidebarContains(kind, index);
  status.queued = HasProductionQueued(type);
  // The trainer replaces individual UI call sites only. A direct query here
  // preserves native/Ares checks, including build limits for a fresh order.
  status.can_build = static_cast<int>(player->CanBuild(type, false, false));
}

bool TechnologyUnlock::EnsureHooks() {
  const auto& module = SidebarRuntime();
  if (!module.valid) return false;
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
  if (module.base && ok) {
    ok = sidebar::InstallChecks(*memory_, module.base, AresShouldRemoveCameo);
  }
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
  if (index < 0 || FindBuildType(type, index) != tech || !tech->ID[0] ||
      !std::memchr(tech->ID, 0, sizeof(tech->ID))) {
    return false;
  }
  const std::string id = NormalizeId(tech->ID);
  retiring_ids_.erase(id);
  source.emplace(id);
  if (build_technology_lock_enabled_) {
    locked_ids_.emplace(id);
  }
  if (AddMissingCameo(type, index) == sidebar::AddResult::Deferred)
    sidebar_recheck_pending_ = true;
  return true;
}

bool TechnologyUnlock::CaptureBuildableSidebarTechnology() {
  yrpp::HouseClass* player = yrpp::HouseClass::CurrentPlayer;
  if (player == nullptr) {
    return false;
  }

  const auto view = ReadSidebar();
  if (!view) return false;
  bool captured = false;
  for (const auto rows : view->tabs) {
    for (const auto& row : rows) {
      auto* tech = FindBuildType(row.ItemType, row.ItemIndex);
      if (!tech || !tech->ID[0] || !std::memchr(tech->ID, 0, sizeof(tech->ID))) {
        continue;
      }
      const std::string id = NormalizeId(tech->ID);
      const bool unlocked_by_existing_source =
          faction_ids_.contains(id) || scenario_faction_ids_.contains(id) ||
          selected_ids_.contains(id) || catalog_ids_.contains(id);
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

bool TechnologyUnlock::SidebarChanged() {
  // Placement and production completion can rebuild a strip without going
  // through the RecheckCameos call site. Counts alone miss same-size swaps.
  const auto view = ReadSidebar();
  return view && view->Observe(sidebar_items_);
}

bool TechnologyUnlock::EnsureRetainedCameos() {
  bool added = false;
  bool deferred = false;
  // Reuse the validated view only while doing lookups. A native insertion
  // may sort or reallocate any strip, so always discard it before the call.
  auto view = ReadSidebar();
  auto ensure_source = [&added, &deferred, &view](const TechList& source) {
    for (const std::string& id : source) {
      if (!view) {
        deferred = true;
        return;
      }
      yrpp::TechnoTypeClass* tech = yrpp::TechnoTypeClass::Find(id.c_str());
      if (tech == nullptr) {
        continue;
      }
      const yrpp::AbstractType type = tech->WhatAmI();
      const int index = tech->GetArrayIndex();
      if (view->Find({type, index}) >= 0) continue;
      if (FindBuildType(type, index) != tech) {
        deferred = true;
        continue;
      }
      view.reset();
      const auto result = AddMissingCameo(type, index);
      view = ReadSidebar();
      added |= result == sidebar::AddResult::Added;
      deferred |= result == sidebar::AddResult::Deferred;
    }
  };
  ensure_source(faction_ids_);
  ensure_source(scenario_faction_ids_);
  ensure_source(selected_ids_);
  ensure_source(catalog_ids_);
  ensure_source(locked_ids_);
  ensure_source(retiring_ids_);
  sidebar_retry_ticks_ = deferred ? sidebar_retry_delay_ : 0;
  sidebar_retry_delay_ = deferred ? std::min(20, sidebar_retry_delay_ * 2) : 1;
  return added;
}

bool TechnologyUnlock::FactionSourceIdentityMatchesCurrentScenario() const {
  const yrpp::ScenarioClass* scenario = yrpp::ScenarioClass::Instance;
  const yrpp::HouseClass* player = yrpp::HouseClass::CurrentPlayer;
  return faction_sources_loaded_ && scenario != nullptr && player != nullptr &&
         player->Type != nullptr &&
         faction_scenario_identity_ == reinterpret_cast<uintptr_t>(scenario) &&
         faction_scenario_file_ == scenario->FileName &&
         faction_side_index_ == player->Type->SideIndex;
}

void TechnologyUnlock::ClearFactionSourcesForUnloadedScenario() {
  faction_ids_.clear();
  scenario_faction_ids_.clear();
  faction_sources_loaded_ = false;
  faction_side_index_ = -1;
  faction_scenario_identity_ = 0;
  faction_scenario_file_.clear();
}

size_t TechnologyUnlock::UnlockScenarioOwnerTechnology(int side_index) {
  yrpp::ScenarioClass* scenario = yrpp::ScenarioClass::Instance;
  if (scenario == nullptr || scenario->FileName[0] == '\0' ||
      !std::memchr(scenario->FileName, 0, sizeof(scenario->FileName))) {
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
    if (tech == nullptr || tech->ID[0] == '\0' || !std::memchr(tech->ID, 0, sizeof(tech->ID)) ||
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
  faction_scenario_identity_ = reinterpret_cast<uintptr_t>(scenario);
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
  if (SidebarRuntime().base) {
    // Ares owns the strip, scroll position and row lifetime. Ask it to
    // compact this idle key only, without evaluating any other order.
    const sidebar::Key key{type, index};
    for (const auto& check : hook::AresCameoChecks(SidebarRuntime().base)) {
      if (!memory_->HasHook(check)) return false;
    }
    auto view = ReadSidebar();
    const int tab = view ? view->Find(key) : -1;
    if (tab < 0 || revoking_cameo || ShouldRetain(tech) || HasProductionQueued(tech))
      return false;
    view.reset();
    revoking_cameo = key;
    reinterpret_cast<RecheckCameosFn>(hook::kFnStripClassRecheckCameos)(
        &yrpp::SidebarClass::Instance->Tabs[tab]);
    revoking_cameo.reset();
    return !SidebarContains(type, index);
  }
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
  sidebar_recheck_pending_ = false;
  sidebar_retry_ticks_ = 0;
  sidebar_retry_delay_ = 1;
  if (const auto base = SidebarRuntime().base; base && SidebarRuntime().valid) {
    for (const auto& check : hook::AresCameoChecks(base)) {
      if (!memory_->RestoreHook(check))
        LOG_F(WARNING, "Failed to restore Ares sidebar check at={:08X}", check.address);
    }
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
    if (!SidebarReady() || HasProductionQueued(tech)) {
      retiring_ids_.emplace(id);
      continue;
    }
    retiring_ids_.erase(id);
    RemoveSidebarCameo(tech);
  }
  DisableHooksIfUnused();
  if (SidebarReady()) yrpp::SidebarClass::Instance->SidebarNeedsRepaint();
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

  if (!HasRetainedTech() && !faction_unlock_enabled_) return;
  if (!SidebarReady()) return;
  if (faction_unlock_enabled_) {
    if (!faction_sources_loaded_) {
      LoadFactionSourcesForCurrentScenario();
    } else if (!FactionSourceIdentityMatchesCurrentScenario()) {
      yrpp::ScenarioClass* scenario = yrpp::ScenarioClass::Instance;
      yrpp::HouseClass* player = yrpp::HouseClass::CurrentPlayer;
      const bool same_scenario =
          scenario != nullptr &&
          faction_scenario_identity_ == reinterpret_cast<uintptr_t>(scenario) &&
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
    const auto current = it++;
    retiring_ids_.erase(current);
    removed_cameo = RemoveSidebarCameo(tech) || removed_cameo;
  }

  bool added_cameo = false;
  const bool retry = sidebar_retry_ticks_ > 0 && --sidebar_retry_ticks_ == 0;
  if (HasRetainedTech() && (SidebarChanged() || sidebar_recheck_pending_ || retry)) {
    sidebar_recheck_pending_ = false;
    if (build_technology_lock_enabled_) {
      CaptureBuildableSidebarTechnology();
    }
    added_cameo = EnsureRetainedCameos();
    if (added_cameo) SidebarChanged();
  }
  DisableHooksIfUnused();
  if (removed_cameo || added_cameo) {
    yrpp::SidebarClass::Instance->SidebarNeedsRepaint();
  }
}

yrpp::TechnoTypeClass* TechnologyUnlock::FirstSelectedType() {
  const auto& selected = yrpp::ObjectClass::CurrentObjects.get();
  const auto& live = *yrpp::TechnoClass::Array;
  if (!selected.IsInitialized || !selected.Items || selected.Count <= 0 ||
      selected.Count > selected.Capacity || !live.IsInitialized ||
      !live.Items || live.Count <= 0 || live.Count > live.Capacity) {
    return nullptr;
  }
  const auto* first = selected.Items[0];
  for (int i = 0; first && i < live.Count; ++i) {
    auto* object = live.Items[i];
    if (object == first && object->IsSelected && object->IsAlive &&
        object->Health > 0 && !object->InLimbo) return object->GetTechnoType();
  }
  return nullptr;
}

void TechnologyUnlock::ResetSessionSources() {
  // Do not resolve old IDs against new arrays or remove another house's rows.
  ClearFactionSourcesForUnloadedScenario();
  selected_ids_.clear();
  catalog_ids_.clear();
  locked_ids_.clear();
  retiring_ids_.clear();
  for (auto& tab : sidebar_items_) tab.clear();
  sidebar_retry_ticks_ = 0;
  sidebar_retry_delay_ = 1;
  sidebar_recheck_pending_ = build_technology_lock_enabled_;
  DisableHooksIfUnused();
}

void TechnologyUnlock::ApplyAction(TechActionResult& result) {
  const bool catalog = result.source == "catalog";
  auto* tech = catalog ? ResolveTechId(result.id) : FirstSelectedType();
  const auto& types = *yrpp::TechnoTypeClass::Array;
  if (!tech || !types.IsInitialized || !types.Items || types.Count <= 0 ||
      types.Count > types.Capacity ||
      std::find(types.Items, types.Items + types.Count, tech) == types.Items + types.Count ||
      !tech->ID[0] || !std::memchr(tech->ID, 0, sizeof(tech->ID))) {
    result.reason = catalog ? "not_found" : "no_selection";
    return;
  }
  const auto kind = tech->WhatAmI();
  const int index = tech->GetArrayIndex();
  auto* sidebar = yrpp::SidebarClass::Instance.get();
  if (FindBuildType(kind, index) != tech || !ProductionReady() || !SidebarReady()) {
    result.reason = "not_ready";
    return;
  }
  result.id = InspectionText(tech->ID, std::size(tech->ID));
  const auto key = NormalizeId(tech->ID);
  if (result.enabled) {
    if (!SidebarContains(kind, index)) {
      const auto view = ReadSidebar();
      if (!view || !view->CanAppend(TabOf({kind, index}))) {
        result.reason = "sidebar_full";
        return;
      }
    }
    TechList& source = catalog ? catalog_ids_ : selected_ids_;
    const bool already = source.contains(key);
    const bool locked = locked_ids_.contains(key);
    const bool retiring = retiring_ids_.contains(key);
    if (!EnsureHooks() || !Unlock(tech, source) || !SidebarContains(kind, index)) {
      if (!already) source.erase(key);
      if (!locked) locked_ids_.erase(key);
      if (retiring) retiring_ids_.emplace(key);
      DisableHooksIfUnused();
      result.reason = "unavailable";
      return;
    }
    sidebar->SidebarNeedsRepaint();
  } else if (catalog && catalog_ids_.erase(key)) {
    // Retire just this source. A queued product keeps its native factory
    // until the order drains, and independent permissions stay effective.
    TechList removed{key};
    Relock(removed, true);
  }
  result.sidebar = SidebarContains(kind, index);
  result.retained = ShouldRetain(tech);
  result.ok = true;
}

bool TechnologyUnlock::SetFactionEnabled(bool enabled, bool game_active) {
  if (!enabled) {
    faction_unlock_enabled_ = false;
    faction_sources_loaded_ = false;
    Relock(faction_ids_, game_active);
    Relock(scenario_faction_ids_, game_active);
    faction_side_index_ = -1;
    faction_scenario_identity_ = 0;
    faction_scenario_file_.clear();
    return false;
  }
  if (!game_active || !SidebarReady()) {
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
        faction_scenario_identity_ == reinterpret_cast<uintptr_t>(scenario) &&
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
  if (!game_active || !SidebarReady()) {
    return false;
  }
  yrpp::TechnoTypeClass* selected =
      shroud_target != nullptr ? shroud_target : FirstSelectedType();
  if (selected == nullptr || !EnsureHooks() ||
      !Unlock(selected, selected_ids_)) {
    DisableHooksIfUnused();
    return !selected_ids_.empty();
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
  if (!game_active || !SidebarReady()) {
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
