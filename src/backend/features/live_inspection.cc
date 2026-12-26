#include "backend/features/live_inspection.h"

#include <algorithm>
#include "backend/features/cell_index.h"
#include <cstring>
#include <format>
#include <iterator>
#include <limits>
#include <span>
#include <unordered_map>
#include <utility>

#include "backend/features/hidden_click.h"
#include "backend/features/inspection_text.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
#include "BuildingClass.h"
#include "FactoryClass.h"
#include "FootClass.h"
#include "HouseClass.h"
#include "MapClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {
namespace {

constexpr int kProductionSteps = 54;

template <typename T>
std::span<T* const> Entries(const yrpp::DynamicVectorClass<T*>& list,
                            int limit = 65536) {
  if (!list.Items || !list.IsInitialized || list.Count <= 0 ||
      list.Count > list.Capacity || list.Count > limit) {
    return {};
  }
  return {list.Items, static_cast<size_t>(list.Count)};
}

bool IsHouseInArray(const yrpp::HouseClass* house) {
  return house && std::ranges::contains(Entries(*yrpp::HouseClass::Array),
                                       house);
}

std::string TypeId(const yrpp::TechnoTypeClass* type) {
  return InspectionText(type->ID, std::size(type->ID));
}

class SampleObjects {
 public:
  static const SampleObjects& Current() {
    static SampleObjects sample;
    sample.objects_.Refresh(Entries(*yrpp::TechnoClass::Array));
    sample.types_.Refresh(Entries(*yrpp::TechnoTypeClass::Array));
    return sample;
  }

  const yrpp::TechnoClass* Find(const yrpp::AbstractClass* ref) const {
    if (!objects_.contains(ref)) return nullptr;
    return static_cast<const yrpp::TechnoClass*>(ref);
  }

  bool HasType(const yrpp::TechnoTypeClass* type) const {
    return types_.contains(type);
  }

 private:
  LiveIndex<yrpp::TechnoClass, absl::flat_hash_set<const yrpp::AbstractClass*>> objects_;
  LiveIndex<yrpp::TechnoTypeClass, absl::flat_hash_set<const yrpp::TechnoTypeClass*>> types_;
};

using CellLabels =
    std::unordered_multimap<const yrpp::AbstractClass*, std::string*>;

void ReadReference(const SampleObjects& sample, const yrpp::AbstractClass* ref,
                   std::string& label, CellLabels& cells) {
  if (!ref) return;
  const auto* object = sample.Find(ref);
  if (!object) {
    cells.emplace(ref, &label);
    return;
  }
  if (object->InLimbo || !object->IsAlive || !object->IsOnMap) return;
  const auto* type = object->GetTechnoType();
  if (!sample.HasType(type)) return;
  const auto pos = yrpp::CellClass::Coord2Cell(object->Location);
  label = std::format("{} ({}, {})", TypeId(type), pos.X, pos.Y);
}

void ResolveCells(CellLabels& labels) {
  if (labels.empty()) return;
  const auto& cells = yrpp::MapClass::Instance->Cells;
  if (!cells.Items || !cells.IsInitialized) return;
  constexpr int kMaxCells = yrpp::MapClass::MaxCells;
  const int count = std::min(cells.Capacity, kMaxCells);
  auto& index = SessionCells();
  index.Prepare(cells.Items, count);
  for (auto it = labels.begin(); it != labels.end();) {
    const auto* cell = index.Find(cells.Items, count, it->first);
    if (!cell) { ++it; continue; }
    const auto pos = cell->MapCoords;
    *it->second = std::format("({}, {})", pos.X, pos.Y);
    it = labels.erase(it);
  }
  for (int i = 0; i < count && !labels.empty(); ++i) {
    const auto* cell = cells.Items[i];
    if (!cell) continue;
    const auto [first, last] = labels.equal_range(cell);
    if (first == last) continue;
    index.Clear();
    const auto pos = cell->MapCoords;
    for (auto it = first; it != last; ++it) {
      *it->second = std::format("({}, {})", pos.X, pos.Y);
    }
    labels.erase(first, last);
  }
}

void ReadUnit(const SampleObjects& sample, const yrpp::TechnoClass* object,
              const yrpp::TechnoTypeClass* type, UnitInfo& unit,
              CellLabels& cells) {
  const auto kind = object->WhatAmI();
  unit.uid = object->UniqueID;
  unit.id = TypeId(type);
  unit.name = InspectionName(type);
  unit.kind = InspectionKind(kind);
  if (IsHouseInArray(object->Owner)) {
    unit.owner = InspectionOwner(object->Owner);
  }
  unit.health = object->Health;
  unit.max_health = type->Strength;
  unit.cost = std::max(0, type->Cost);
  unit.spawned = object->Spawned;
  unit.mission = static_cast<int>(object->CurrentMission);
  if (object->IsOnMap) {
    const auto pos = yrpp::CellClass::Coord2Cell(object->Location);
    unit.x = pos.X;
    unit.y = pos.Y;
  }
  if (type->Ammo > 0) {
    unit.ammo = object->Ammo;
    unit.max_ammo = type->Ammo;
  }
  if (type->Trainable && kind != yrpp::AbstractType::Building) {
    unit.rank = object->Veterancy.IsElite()
                    ? 2
                    : (object->Veterancy.IsVeteran() ? 1 : 0);
  }
  unit.passengers = std::max(0, object->Passengers.NumPassengers);
  unit.capacity = std::max(0, type->Passengers);
  ReadReference(sample, object->Target, unit.target, cells);
  if (kind == yrpp::AbstractType::Building &&
      type->WhatAmI() == yrpp::AbstractType::BuildingType) {
    const auto* building = static_cast<const yrpp::BuildingClass*>(object);
    const auto* building_type =
        static_cast<const yrpp::BuildingTypeClass*>(type);
    if (building_type->CanBeOccupied || building->Occupants.Count > 0) {
      unit.garrison = static_cast<int>(Entries(building->Occupants).size());
      unit.garrison_capacity = std::max(0, building_type->MaxNumberOccupants);
    }
  } else if ((object->AbstractFlags & yrpp::AbstractFlags::Foot) !=
             yrpp::AbstractFlags::None) {
    const auto* foot = static_cast<const yrpp::FootClass*>(object);
    ReadReference(sample, foot->Destination, unit.destination, cells);
  }
}

FactoryInfo ReadFactory(const SampleObjects& sample,
                        const yrpp::FactoryClass& factory) {
  FactoryInfo result;
  if (const auto* current = sample.Find(factory.Object)) {
    const auto* type = current->GetTechnoType();
    if (sample.HasType(type)) {
      result.kind = InspectionKind(type->WhatAmI());
      result.id = TypeId(type);
      result.name = InspectionName(type);
      result.progress =
          std::clamp(factory.Production.Value, 0, kProductionSteps);
      result.remaining_cost = std::max(0, factory.Balance);
      result.done = factory.IsDone();
    }
  }
  result.on_hold = factory.OnHold;
  result.suspended = factory.IsSuspended;
  result.manual = factory.IsManual;
  const yrpp::TechnoTypeClass* previous = nullptr;
  for (const auto* type : Entries(factory.QueuedObjects, 4096)) {
    if (!sample.HasType(type)) continue;
    if (type == previous) {
      ++result.queue.back().count;
      continue;
    }
    if (result.kind.empty()) result.kind = InspectionKind(type->WhatAmI());
    result.queue.push_back({TypeId(type), InspectionName(type), 1});
    previous = type;
  }
  return result;
}

}

SelectionSnapshot ReadSelection(SelectionRefs& refs) {
  SelectionSnapshot result;
  const auto selected = Entries(yrpp::ObjectClass::CurrentObjects.get());
  if (selected.empty()) return result;
  const auto& sample = SampleObjects::Current();
  CellLabels cells;
  result.units.reserve(selected.size());
  refs.reserve(selected.size());
  int64_t total_cost = 0;
  for (auto* entry : selected) {
    if (!sample.Find(entry)) continue;
    auto* object = static_cast<yrpp::TechnoClass*>(entry);
    if (!object->IsSelected || object->InLimbo ||
        !object->IsAlive || object->Health <= 0) {
      continue;
    }
    const auto* type = object->GetTechnoType();
    if (!sample.HasType(type)) continue;
    ++result.total;
    if (object->Health < type->Strength) ++result.damaged;
    total_cost += std::max(0, type->Cost);
    ReadUnit(sample, object, type, result.units.emplace_back(), cells);
    refs.push_back({object, type, sample.Find(object->Target)});
  }
  result.total_cost = static_cast<int>(
      std::min<int64_t>(total_cost, std::numeric_limits<int>::max()));
  ResolveCells(cells);
  return result;
}

SelectionSnapshot ReadHiddenPreview(const hidden::Pick& pick, uint32_t epoch) {
  SelectionSnapshot result;
  const auto* player = yrpp::HouseClass::CurrentPlayer.get();
  if (!epoch || epoch != pick.epoch || !IsHouseInArray(player) ||
      player->UniqueID != pick.player) return result;
  const auto& current = yrpp::ObjectClass::CurrentObjects.get();
  const auto selected = Entries(current);
  if (std::ssize(selected) != current.Count) return result;
  const auto& sample = SampleObjects::Current();
  for (const auto* ref : selected) {
    const auto* unit = sample.Find(ref);
    if (!unit || unit->Owner == player) return result;
  }
  for (const auto* unit : Entries(*yrpp::TechnoClass::Array)) {
    if (!unit || unit->UniqueID != pick.unit || !unit->IsAlive ||
        !unit->IsOnMap || unit->InLimbo || unit->Health <= 0 ||
        unit->IsCrashing || unit->IsSinking || !IsHouseInArray(unit->Owner) ||
        unit->Owner->UniqueID != pick.owner) continue;
    const auto* type = unit->GetTechnoType();
    if (!sample.HasType(type) || type->UniqueID != pick.type ||
        unit->CloakState != yrpp::CloakState::Cloaked ||
        unit->VisualCharacter(VARIANT_FALSE, nullptr) != yrpp::VisualType::Hidden)
      return result;
    CellLabels cells;
    ReadUnit(sample, unit, type, result.units.emplace_back(), cells);
    ResolveCells(cells);
    result.total = 1;
    result.total_cost = result.units.front().cost;
    result.damaged = unit->Health < type->Strength;
    break;
  }
  return result;
}

ProductionSnapshot ReadProduction() {
  ProductionSnapshot result;
  const yrpp::HouseClass* player = yrpp::HouseClass::CurrentPlayer;
  if (!IsHouseInArray(player)) return result;
  result.owner = InspectionOwner(player);
  result.money = static_cast<int>(player->Available_Money());
  result.power_output = player->PowerOutput;
  result.power_drain = player->PowerDrain;
  const auto& sample = SampleObjects::Current();
  for (const auto* factory : Entries(*yrpp::FactoryClass::Array, 2048)) {
    if (!factory || factory->Owner != player) continue;
    auto info = ReadFactory(sample, *factory);
    if (!info.id.empty() || !info.queue.empty()) {
      result.factories.push_back(std::move(info));
    }
  }
  return result;
}

MapCounts ReadMapCounts() {
  MapCounts result;
  const auto objects = Entries(*yrpp::TechnoClass::Array);
  const auto types = Entries(*yrpp::TechnoTypeClass::Array);
  if (objects.empty() || types.empty()) return result;

  absl::flat_hash_map<const yrpp::TechnoTypeClass*, int> counts;
  counts.reserve(types.size());
  for (const auto* type : types) {
    if (type) counts.try_emplace(type, 0);
  }
  for (const auto* object : objects) {
    if (!object || object->InLimbo || !object->IsAlive || !object->IsOnMap ||
        object->Health <= 0 || object->IsSinking || object->IsCrashing) {
      continue;
    }
    const auto it = counts.find(object->GetTechnoType());
    if (it != counts.end()) ++it->second;
  }
  for (const auto& [type, count] : counts) {
    if (!count || !type->ID[0] || !std::memchr(type->ID, 0, sizeof(type->ID)) ||
        InspectionKind(type->WhatAmI()).empty()) {
      continue;
    }
    auto id = TypeId(type);
    if (!id.empty()) result[std::move(id)] += count;
  }
  return result;
}

}
