#include "backend/features/tech_catalog.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <iterator>
#include <memory>
#include <string_view>
#include <unordered_set>

#include "backend/features/fake_buildings.h"
#include "backend/features/inspection_text.h"
#include "backend/features/technology_unlock.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "AircraftTypeClass.h"
#include "BuildingTypeClass.h"
#include "CCINIClass.h"
#include "FactoryClass.h"
#include "HouseClass.h"
#include "HouseTypeClass.h"
#include "InfantryTypeClass.h"
#include "ScenarioClass.h"
#include "TechnoTypeClass.h"
#include "UnitTypeClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {
namespace {

struct UnloadIni {
  void operator()(yrpp::CCINIClass* ini) const {
    yrpp::CCINIClass::UnloadINIFile(ini);
  }
};
using ScopedIni = std::unique_ptr<yrpp::CCINIClass, UnloadIni>;

// The engine also serves files from MIX archives. LoadINIFile can return an
// empty object for a missing file, so check the scenario header separately.
ScopedIni ReadMap() {
  const auto* scenario = yrpp::ScenarioClass::Instance.get();
  if (!scenario || !scenario->FileName[0] ||
      !std::memchr(scenario->FileName, 0, sizeof(scenario->FileName))) {
    return {};
  }
  ScopedIni map(yrpp::CCINIClass::LoadINIFile(scenario->FileName));
  if (map && !map->Exists("Map", nullptr) && !map->Exists("Basic", nullptr)) {
    map.reset();
  }
  return map;
}

template <typename T>
bool ValidList(const yrpp::DynamicVectorClass<T>& list) {
  return list.IsInitialized && list.Items && list.Count > 0 &&
         list.Count <= list.Capacity && list.Count <= 65536;
}

std::string Lower(std::string text) {
  std::ranges::transform(text, text.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return text;
}

using TypeIds = std::unordered_set<std::string>;

TypeIds ListedIds(yrpp::CCINIClass* map, const char* section) {
  TypeIds ids;
  if (!map || !map->Exists(section, nullptr)) return ids;

  // Keys need not be contiguous numeric indices. Read actual keys and store
  // their values, e.g. AircraftTypes/15000=PDPLANELIBRA.
  const int count = std::min(map->GetKeyCount(section), 65536);
  for (int i = 0; i < count; ++i) {
    const char* key = map->GetKeyName(section, i);
    if (!key || !*key) continue;
    char id[128]{};
    if (map->ReadString(section, key, "", id) > 0) {
      ids.insert(Lower(InspectionText(id, std::size(id))));
    }
  }
  return ids;
}

void Append(std::string& list, const std::string& id) {
  if (id.empty()) return;
  if (!list.empty()) list += ',';
  list += id;
}

// Owner bits refer to the parent country's index in HouseTypeClass::Array.
// RequiredHouses and ForbiddenHouses use CountryIndex instead (HouseClass.h).
struct CountryNames {
  std::array<std::string, 32> owners, countries;
  std::array<DWORD, 4> side_masks{};

  std::string Sides(DWORD mask) const {
    constexpr std::array names{"盟军", "苏军", "厄普西隆", "焚风"};
    std::string result;
    for (size_t i = 0; i < names.size(); ++i) {
      if (mask & side_masks[i]) Append(result, names[i]);
    }
    return result;
  }

  CountryNames() {
    const auto& types = *yrpp::HouseTypeClass::Array;
    if (!ValidList(types)) return;
    for (int i = 0; i < types.Count; ++i) {
      const auto* country = types.Items[i];
      if (!country) continue;
      auto id = InspectionText(country->ID, std::size(country->ID));
      if (i < 32) owners[i] = id;
      const int parent = country->FindParentCountryIndex();
      const int side = country->SideIndex;
      if (side >= 0 && side < 4 && parent >= 0 && parent < 32)
        side_masks[side] |= DWORD{1} << parent;
      const int index = country->CountryIndex;
      if (index >= 0 && index < 32 && countries[index].empty()) {
        countries[index] = std::move(id);
      }
    }
  }

  static std::string Decode(const std::array<std::string, 32>& names,
                            DWORD mask) {
    std::string result;
    for (size_t bit = 0; bit < names.size(); ++bit) {
      if (mask & (DWORD{1} << bit)) Append(result, names[bit]);
    }
    return result;
  }
};

std::string ReadIds(yrpp::CCINIClass& ini, const char* id, const char* key) {
  char value[512]{};
  ini.ReadString(id, key, "", value);
  return InspectionText(value, std::size(value));
}

std::string NativePrerequisites(const yrpp::TechnoTypeClass& type) {
  const auto& list = type.Prerequisite;
  if (!ValidList<int>(list) || list.Count > 256) return {};
  const auto& buildings = *yrpp::BuildingTypeClass::Array;
  constexpr std::array groups{"POWER", "FACTORY", "BARRACKS",
                              "RADAR", "TECH", "PROC"};
  std::string result;
  for (int i = 0; i < list.Count; ++i) {
    const int index = list.Items[i];
    if (index < 0 && index >= -static_cast<int>(groups.size())) {
      Append(result, groups[-index - 1]);
    } else if (index >= 0 && ValidList(buildings) && index < buildings.Count &&
               buildings.Items[index]) {
      const auto& id = buildings.Items[index]->ID;
      Append(result, InspectionText(id, std::size(id)));
    } else {
      Append(result, "#" + std::to_string(index));
    }
  }
  return result;
}

void ReadSources(TechEntry& entry, const yrpp::TechnoTypeClass& type,
                 yrpp::CCINIClass* map, yrpp::CCINIClass* rules) {
  entry.map_defined = map && map->Exists(type.ID, nullptr);
  entry.map_owner = entry.map_defined && map->Exists(type.ID, "Owner");
  entry.rules_defined = rules && rules->Exists(type.ID, nullptr);
  if (entry.rules_defined) {
    entry.rules_cost = rules->ReadInteger(type.ID, "Cost", -1);
    entry.rules_strength = rules->ReadInteger(type.ID, "Strength", -1);
    entry.rules_owners = ReadIds(*rules, type.ID, "Owner");
    entry.rules_prerequisite = ReadIds(*rules, type.ID, "Prerequisite");
  }
  // MO defines named Ares groups such as ALLWEAP, which the original six
  // prerequisite enum values cannot represent. Preserve their INI names
  // where available, including an explicitly cleared map prerequisite.
  if (entry.map_defined && map->Exists(type.ID, "Prerequisite")) {
    entry.prerequisite = ReadIds(*map, type.ID, "Prerequisite");
  } else if (entry.rules_defined && rules->Exists(type.ID, "Prerequisite")) {
    entry.prerequisite = entry.rules_prerequisite;
  } else {
    entry.prerequisite = NativePrerequisites(type);
  }
}

bool HasId(const yrpp::TechnoTypeClass* type) {
  return type && type->ID[0] && std::memchr(type->ID, 0, sizeof(type->ID));
}

}  // namespace

std::vector<size_t> decoy::ReadTypes() {
  const auto& types = *yrpp::BuildingTypeClass::Array;
  if (!ValidList(types)) return {};
  const ScopedIni map = ReadMap();
  const ScopedIni rules(yrpp::CCINIClass::LoadINIFile("rulesmo.ini"));
  const auto read = [](yrpp::CCINIClass* ini, const char* id)
      -> std::optional<std::string> {
    if (!ini || !ini->Exists(id, "FakeOf")) return std::nullopt;
    return ReadIds(*ini, id, "FakeOf");
  };

  // Keep slot numbers aligned even when the loader leaves holes in the list.
  std::vector<Definition> definitions(types.Count);
  for (int i = 0; i < types.Count; ++i) {
    const auto* type = types.Items[i];
    if (!HasId(type)) continue;
    definitions[i] = {type->ID, read(rules.get(), type->ID),
                      read(map.get(), type->ID)};
  }
  return FindTypes(definitions);
}

// YRpp's FindByOwnerAndProduct assumes every element is a live factory.
// During a list rebuild defer the status query rather than walking partial
// queues or reporting a product as absent.
bool ProductionReady() {
  const auto& factories = *yrpp::FactoryClass::Array;
  if (!factories.IsInitialized) return false;
  if (factories.Count == 0) return true;
  if (!ValidList(factories) || factories.Count > 2048) return false;
  for (int i = 0; i < factories.Count; ++i) {
    const auto* factory = factories.Items[i];
    if (!factory) return false;
    if (factory->Owner != yrpp::HouseClass::CurrentPlayer.get()) continue;
    const auto& queue = factory->QueuedObjects;
    if (queue.Count != 0 && (!ValidList(queue) || queue.Count > 4096)) {
      return false;
    }
  }
  return true;
}

TechCatalog ReadTechCatalog(const Config& config) {
  TechCatalog result;
  const auto* house = yrpp::HouseClass::CurrentPlayer.get();
  if (!house || !house->Type) return result;
  const int side = house->Type->SideIndex;
  const ScopedIni map = ReadMap();
  // CCINIClass::LoadINIFile tests CCFileClass::Exists before opening. An
  // installation with no accessible rules file still has usable live types.
  ScopedIni rules(yrpp::CCINIClass::LoadINIFile("rulesmo.ini"));
  if (rules && !rules->Exists("BuildingTypes", nullptr) &&
      !rules->Exists("InfantryTypes", nullptr)) {
    rules.reset();
  }
  result.map_read = map != nullptr;
  result.rules_read = rules != nullptr;
  const CountryNames names;

  // Enumerate the merged live arrays even if the map is missing, packed or
  // contains no Owner= overrides. The INI only supplies provenance and labels.
  const auto append_types = [&](const auto& types, yrpp::AbstractType kind,
                                const char* section) {
    if (!ValidList(types)) return;
    const auto listed = ListedIds(map.get(), section);
    const auto category = InspectionKind(kind);
    for (int i = 0; i < types.Count; ++i) {
      const auto* type = types.Items[i];
      if (!HasId(type)) continue;
      auto& entry = result.entries.emplace_back();
      entry.id = InspectionText(type->ID, std::size(type->ID));
      entry.name = InspectionName(type);
      entry.kind = category;
      entry.cost = type->Cost;
      entry.tech_level = type->TechLevel;
      entry.strength = type->Strength;
      entry.build_limit = type->BuildLimit;
      if (std::isfinite(type->BuildTimeMultiplier)) {
        entry.build_time_multiplier = type->BuildTimeMultiplier;
      }
      const auto mask = type->GetOwners();
      entry.owners = CountryNames::Decode(names.owners, mask);
      entry.sides = names.Sides(mask);
      if (type->RequiredHouses != MAXDWORD) {
        entry.required_houses =
            CountryNames::Decode(names.countries, type->RequiredHouses);
      }
      if (type->ForbiddenHouses != MAXDWORD) {
        entry.forbidden_houses =
            CountryNames::Decode(names.countries, type->ForbiddenHouses);
      }
      entry.map_listed = listed.contains(Lower(entry.id));
      entry.configured = TechnologyUnlock::IsConfigured(config, side, type->ID);
      ReadSources(entry, *type, map.get(), rules.get());
    }
  };
  append_types(*yrpp::InfantryTypeClass::Array, yrpp::AbstractType::InfantryType,
               "InfantryTypes");
  append_types(*yrpp::UnitTypeClass::Array, yrpp::AbstractType::UnitType,
               "VehicleTypes");
  append_types(*yrpp::AircraftTypeClass::Array, yrpp::AbstractType::AircraftType,
               "AircraftTypes");
  append_types(*yrpp::BuildingTypeClass::Array, yrpp::AbstractType::BuildingType,
               "BuildingTypes");
  return result;
}

yrpp::TechnoTypeClass* ResolveTechId(const std::string& id) {
  const auto& types = *yrpp::TechnoTypeClass::Array;
  if (id.empty() || !ValidList(types)) return nullptr;
  const bool ascii = std::ranges::all_of(id, [](unsigned char c) {
    return c < 0x80;
  });
  for (int i = 0; i < types.Count; ++i) {
    auto* type = types.Items[i];
    if (!HasId(type)) continue;
    if (ascii ? id == type->ID
              : id == InspectionText(type->ID, std::size(type->ID))) {
      return type;
    }
  }
  return nullptr;
}

TechStatus ReadTechStatus(const TechnologyUnlock& unlock, const std::string& id) {
  TechStatus result;
  result.id = id;
  if (ProductionReady()) unlock.Inspect(ResolveTechId(id), result);
  return result;
}

}  // namespace yrtr::backend::features
