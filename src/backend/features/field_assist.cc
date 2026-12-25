#include "backend/features/field_assist.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <unordered_set>
#include "backend/features/native_move.h"
#include "backend/features/unit_activity.h"
#include "base/logging.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
#include "AircraftClass.h"
#include "BuildingClass.h"
#include "DisplayClass.h"
#include "FactoryClass.h"
#include "HouseTypeClass.h"
#include "InfantryClass.h"
#include "RulesClass.h"
#include "TacticalClass.h"
#include "UnitClass.h"
#include "Unsorted.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {
namespace {
using namespace yrpp;
using movement::Live;
using movement::Lookup;
using coast::Cell;

template <class T> auto Current() {
  const auto list = Live(*T::Array);
  return absl::flat_hash_set<const T*>(list.begin(), list.end());
}

bool Present(const TechnoClass* u) {
  return u && u->IsOnMap && u->IsAlive && !u->InLimbo && u->Health > 0 &&
         !u->IsSinking && !u->IsCrashing && !u->Transporter && !u->BeingWarpedOut;
}

bool Visible(const TechnoClass* u, bool reveal) {
  if (reveal) return true;
  auto* cell = u->GetCell();
  return cell && !cell->IsShrouded() && !cell->IsFogged();
}

Cell Position(const TechnoClass& u) {
  const auto p = CellClass::Coord2Cell(u.GetCenterCoords());
  return {p.X, p.Y};
}

HouseClass* Player(uint32_t owner) {
  auto* player = HouseClass::CurrentPlayer.get();
  const auto houses = Live(*HouseClass::Array);
  if (!owner || !player || !std::ranges::contains(houses, player) ||
      player->UniqueID != owner || player->IsObserver() || player->Defeated ||
      player->ArrayIndex < 0 || player->ArrayIndex >= std::ssize(houses) ||
      houses[player->ArrayIndex] != player) return nullptr;
  return player;
}

bool CommandsAllowed() {
  const auto* d = DisplayClass::Instance.get();
  return d && !d->PlanningMode && !d->DraggingRectangle && !d->CurrentBuilding &&
         !d->CurrentBuildingType && !d->RepairMode && !d->SellMode &&
         !d->PowerToggleMode && !d->PlaceBeaconMode && d->CurrentSWTypeIndex == -1;
}

bool Room() {
  const auto& out = EventClass::OutList.get();
  return out.Count >= 0 && out.Count < 128 && out.Tail >= 0 && out.Tail < 128;
}

using Approaches = std::vector<CellClass*>;

Approaches ApproachesTo(const BuildingClass& b, Cell center) {
  Approaches result;
  const auto edge = support::GarrisonEdges(center, b.Type->GetFoundationWidth(),
      b.Type->GetFoundationHeight(false), [&](Cell pos) {
        const auto* c = Lookup(pos);
        return c && c->GetBuilding() == &b;
      });
  for (const auto pos : edge) {
    auto* c = Lookup(pos);
    if (c && !c->GetBuilding()) result.push_back(c);
  }
  return result;
}

Approaches VehicleApproaches(Cell center) {
  Approaches cells;
  if (!center.Valid()) return cells;
  for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x) {
      auto* c = Lookup(center + Cell{x, y});
      if (c && !c->GetBuilding()) cells.push_back(c);
    }
  return cells;
}

bool CanApproach(FootClass& unit, const TechnoTypeClass& t, const Approaches& cells) {
  if (t.MovementZone < MovementZone::Normal || t.MovementZone > MovementZone::CrusherAll ||
      t.SpeedType < SpeedType::Foot || t.SpeedType > SpeedType::FloatBeach) return false;
  for (auto* c : cells) {
    const bool bridge = c->ContainsBridge();
    if (c->IsClearToMove(t.SpeedType, true, true, -1, t.MovementZone, -1, bridge) &&
        unit.IsInSameZoneAsCoords(c->GetCoordsWithBridge())) return true;
    if (bridge && c->IsClearToMove(t.SpeedType, true, true, -1, t.MovementZone, -1, false) &&
        unit.IsInSameZoneAsCoords(c->GetCoords())) return true;
  }
  return false;
}

int Distance(Cell a, Cell b) {
  const auto d = a-b;
  return d.x*d.x + d.y*d.y;
}

}

std::wstring BoardSelected(Boarding mode, uint32_t original_house) {
  const bool civil = mode == Boarding::Garrison;
  auto* player = Player(original_house);
  if (!player || !CommandsAllowed()) return L"请使用原阵营并退出当前指令模式";
  const auto selected = Live(ObjectClass::CurrentObjects.get());
  const absl::flat_hash_set<const ObjectClass*> wanted(selected.begin(), selected.end());
  if (wanted.empty()) return civil ? L"请先选中可驻军的步兵或工程师" : L"请混选运输工具和乘员";
  struct Person { FootClass* unit; Cell pos; int size; uint32_t kind; bool driver; };
  struct Target { TechnoClass* unit; Cell pos; double limit; bool vehicle = false; };
  size_t engineers = 0;
  std::vector<Person> people;
  std::vector<Target> targets;
  std::vector<Approaches> approaches;
  std::vector<support::Seat> seats;
  const auto types = Current<TechnoTypeClass>();
  const auto houses = Current<HouseClass>();
  const auto countries = Current<HouseTypeClass>();
  const auto infantry = Current<InfantryClass>();
  const auto live = Live(*TechnoClass::Array);
  const auto driver_target = [&](const TechnoClass* u) {
    if (!Present(u) || u->InAir || u->IsFallingDown || u->WarpingOut ||
        (u->WhatAmI() != AbstractType::Unit && u->WhatAmI() != AbstractType::Aircraft))
      return false;
    const auto* owner = u->Owner;
    if (!owner || owner == player || !houses.contains(owner) || !owner->Type ||
        !countries.contains(owner->Type) || owner->IsHumanPlayer || owner->IsObserver() ||
        !owner->IsNeutral()) return false;
    const auto* type = u->GetTechnoType();
    return type && types.contains(type);
  };
  const auto role = [&](const FootClass* u) {
    if (!infantry.contains(static_cast<const InfantryClass*>(u)))
      return support::GarrisonRole::Skip;
    const auto* t = static_cast<const InfantryClass*>(u)->Type;
    if (!t || !types.contains(t)) return support::GarrisonRole::Skip;
    return support::Role(t->Occupier, t->Engineer, t->VehicleThief);
  };
  absl::flat_hash_map<const TechnoTypeClass*, uint32_t> kinds;
  const auto kind = [&](const TechnoTypeClass* type) {
    return kinds.try_emplace(type, static_cast<uint32_t>(kinds.size())).first->second;
  };
  absl::flat_hash_set<const ObjectClass*> current_objects;
  const auto read_cargo = [&](const TechnoClass& carrier, support::Seat& seat) {
    const int count = carrier.Passengers.NumPassengers;
    if (count > std::ssize(live)) return false;
    if (count && current_objects.empty())
      current_objects.insert(live.begin(), live.end());
    const ObjectClass* entry = carrier.Passengers.FirstPassenger;
    for (int i = 0; i < count; ++i) {
      if (!entry || !current_objects.contains(entry) || entry == &carrier ||
          (entry->AbstractFlags & AbstractFlags::Foot) == AbstractFlags::None) return false;
      const auto* type = static_cast<const FootClass*>(entry)->GetTechnoType();
      if (!type || !types.contains(type)) return false;
      seat.aboard.push_back(kind(type));
      entry = entry->NextObject;
    }
    return !entry;
  };
  for (auto* u : live) {
    if (!Present(u) || u->Deactivated) continue;
    if (civil && u->WhatAmI() == AbstractType::Building) {
      auto* b = static_cast<BuildingClass*>(u);
      auto* t = b->Type;
      const auto* owner = b->Owner;
      if (!t || !types.contains(t) || !t->CanBeOccupied || !owner ||
          !houses.contains(owner) || !owner->Type || !countries.contains(owner->Type) ||
          (owner != player && !owner->IsNeutral()) || b->BunkerLinkedItem ||
          b->Occupants.Count < 0 || b->Occupants.Count >= t->MaxNumberOccupants ||
          b->Occupants.Count > b->Occupants.Capacity ||
          b->CurrentMission == Mission::Selling || t->InvisibleInGame) continue;
      if (b->Occupants.Count) {
        const auto occupants = Live(b->Occupants);
        if (occupants.empty() || !std::ranges::all_of(occupants, [&](auto* a) {
              return a && infantry.contains(a) && a->Owner == player;
            })) continue;
      }
      targets.push_back({b, Position(*b), 1.});
      seats.push_back({t->MaxNumberOccupants - b->Occupants.Count, !b->Occupants.Count});
      continue;
    }
    if (u->Owner != player || !u->IsSelected || !wanted.contains(u) ||
        (u->AbstractFlags & AbstractFlags::Foot) == AbstractFlags::None) continue;
    auto* foot = static_cast<FootClass*>(u);
    const auto* t = foot->GetTechnoType();
    if (!t || !types.contains(t) || foot->IsFallingDown || foot->IsImmobilized) continue;
    bool driver = false;
    if (civil) {
      if (u->WhatAmI() != AbstractType::Infantry) continue;
      const auto job = role(foot);
      if (job == support::GarrisonRole::Skip) continue;
      driver = job == support::GarrisonRole::Driver;
      if (driver) ++engineers;
    } else if (t->Passengers > 0 && u->WhatAmI() != AbstractType::Infantry) {
      if (u->InAir || t->IsTrain || t->SizeLimit <= 0 || !std::isfinite(t->SizeLimit) ||
          u->Passengers.NumPassengers < 0 || u->Passengers.NumPassengers >= t->Passengers ||
          (u->Passengers.NumPassengers > 0) != (u->Passengers.FirstPassenger != nullptr)) continue;
      support::Seat seat{0, !u->Passengers.NumPassengers};
      if (!read_cargo(*u, seat)) continue;
      const int used = u->Passengers.GetTotalSize();
      if (used < 0 || used >= t->Passengers) continue;
      targets.push_back({u, Position(*u), t->SizeLimit});
      seat.space = t->Passengers - used;
      seat.used = used;
      seats.push_back(std::move(seat));
    }
    if (!civil && (u->InAir || u->WhatAmI() == AbstractType::Aircraft ||
        !std::isfinite(t->Size) || t->Size <= 0 || t->Size > 65535)) continue;
    people.push_back({foot, Position(*foot), civil ? 1 : int(std::ceil(t->Size)),
                      civil ? 0u : kind(t), driver});
  }
  const size_t soldiers = people.size() - engineers;
  if (civil) {
    if (people.empty()) return L"请选中能驻军的己方步兵或工程师";
    if (!soldiers) {
      targets.clear();
      seats.clear();
    }
    if (engineers) {
      for (auto* u : live) {
        if (!driver_target(u)) continue;
        const auto pos = Position(*u);
        if (!Lookup(pos)) continue;
        targets.push_back({u, pos, 1., true});
        seats.push_back({1, true});
      }
    }
    if (targets.empty() && !engineers) return L"本局没有可用且有空位的民房";
    approaches.reserve(targets.size());
    for (const auto& target : targets)
      approaches.push_back(target.vehicle ? VehicleApproaches(target.pos) :
          ApproachesTo(*static_cast<BuildingClass*>(target.unit), target.pos));
  } else if (people.empty() || targets.empty()) {
    return L"请混选乘员和有空位的运输工具，空运需先降落";
  }
  size_t reachable = 0, drive_reachable = 0, drive_eligible = 0;
  std::vector<support::Choice> pairs;
  for (int i = 0; i < std::ssize(people); ++i) {
    const auto& p = people[i];
    const auto* mover = civil ? p.unit->GetTechnoType() : nullptr;
    if (civil && (!mover || !types.contains(mover))) continue;
    for (int j = 0; j < std::ssize(targets); ++j) {
      const auto& t = targets[j];
      if (civil && p.driver != t.vehicle) continue;
      const int distance = Distance(p.pos, t.pos);
      if (p.unit == t.unit || p.size > seats[j].space || p.size > t.limit) continue;
      if (civil) {
        if (!CanApproach(*p.unit, *mover, approaches[j])) continue;
        if (p.driver) {
          ++drive_reachable;
          if (!support::DriveCursor(p.unit->MouseOverObject(t.unit, true))) continue;
          ++drive_eligible;
        } else {
          ++reachable;
          if (!support::GarrisonCursor(p.unit->MouseOverObject(t.unit, true))) continue;
        }
      } else if (p.unit->MouseOverObject(t.unit, true) != Action::Enter) continue;
      pairs.push_back({i, j, p.size, distance, p.kind});
    }
  }
  if (!civil) {
    absl::flat_hash_set<const TechnoClass*> serving;
    for (auto c : pairs) serving.insert(targets[c.seat].unit);
    std::erase_if(pairs, [&](auto c) { return serving.contains(people[c.unit].unit); });
  }
  const int budget = civil ? 0 : (Room() ? 128 - EventClass::OutList->Count : 0);
  const size_t eligible = pairs.size();
  const auto plan = support::Assign(static_cast<int>(people.size()), std::move(seats),
                                    std::move(pairs), civil, budget);
  int sent = 0, driven = 0;
  bool full = false;
  std::unordered_set<int> used;
  for (auto item : plan) {
    auto* source = people[item.unit].unit;
    auto* target = targets[item.seat].unit;
    if (!Room()) { full = true; break; }
    if (!Present(source) || !Present(target) || !source->IsSelected || source->Owner != player)
      continue;
    bool accepted = false;
    if (civil) {
      const bool vehicle = targets[item.seat].vehicle;
      if (source->Deactivated || source->IsImmobilized || source->IsFallingDown) continue;
      if (vehicle) {
        const auto* mover = source->GetTechnoType();
        if (!mover || !types.contains(mover) ||
            role(source) != support::GarrisonRole::Driver || !driver_target(target) ||
            Position(*target) != targets[item.seat].pos ||
            !CanApproach(*source, *mover, approaches[item.seat])) continue;
      }
      const auto action = source->MouseOverObject(target, true);
      if (vehicle ? !support::DriveCursor(action) : !support::GarrisonCursor(action)) continue;
      accepted = source->ObjectClickedAction(action, target, true);
    } else {
      if (target->Owner != player || source->MouseOverObject(target, true) != Action::Enter)
        continue;
      accepted = source->ObjectClickedAction(Action::Enter, target, false);
    }
    if (accepted) {
      ++sent;
      if (targets[item.seat].vehicle) ++driven;
      used.insert(item.seat);
    }
  }
  if (civil) {
    const size_t cars = std::ranges::count_if(targets, &Target::vehicle);
    const size_t drive_plan = std::ranges::count_if(plan, [&](const auto& c) {
      return targets[c.seat].vehicle;
    });
    LOG_F(INFO, "Garrison: soldiers={} buildings={} reachable_pairs={} eligible_pairs={} planned={} sent={} assigned={} full={}",
          soldiers, targets.size() - cars, reachable, eligible - drive_eligible, plan.size() - drive_plan,
          sent - driven, used.size() - driven, full);
    if (engineers) {
      LOG_F(INFO, "Garrison drivers: engineers={} vehicles={} reachable_pairs={} capture_pairs={} planned={} sent={} full={}",
            engineers, cars, drive_reachable, drive_eligible, drive_plan, driven, full);
      if (!sent && full) return L"指令队列已满，请稍后再试";
      if (!soldiers && !driven) {
        if (!drive_reachable) return L"未找到工程师可到达的空车";
        if (!drive_eligible) return L"没有游戏允许工程师接管的空车";
        return L"游戏未受理工程师接管指令";
      }
      const auto suffix = full ? L"  ·  队列已满" : L"";
      if (!soldiers)
        return std::format(L"工程师  ·  已下令 {}/{} 人接管空车{}", driven, engineers, suffix);
      return std::format(L"已下令  ·  驻军 {}/{} 人（{} 栋）  ·  工程师接管空车 {}/{}{}",
                         sent - driven, soldiers, used.size() - driven, driven, engineers, suffix);
    }
    if (!reachable) return L"有空位的民房周围没有步兵可达的格子";
    if (!eligible) return L"可走到楼边，但游戏不允许这些步兵驻军";
    if (!sent) return full ? L"指令队列已满，请稍后再试" : L"游戏未受理驻军指令";
    return std::format(L"驻军  ·  已下令 {}/{} 人，分配到 {} 栋{}",
                       sent, people.size(), used.size(), full ? L"  ·  队列已满" : L"");
  }
  if (!sent) return L"无兼容空位或指令未受理，请检查载具体积和乘员限制";
  std::wstring names;
  for (int j = 0; j < std::ssize(targets); ++j) {
    if (!used.contains(j)) continue;
    const auto* type = targets[j].unit->GetTechnoType();
    if (!type || !types.contains(type)) continue;
    if (names.size() > 24) { names += L"…"; break; }
    if (!names.empty()) names += L"、";
    for (unsigned char ch : type->ID) {
      if (!ch) break;
      names += wchar_t(ch);
    }
  }
  return std::format(L"装载  ·  已下令 {} 个单位  ·  {} 个载具  {}", sent, used.size(), names);
}

void FieldAssist::Sample(FieldOptions settings, bool reveal) {
  using namespace yrpp;
  using intent::Gauge;
  bars_.clear();
  const auto* view = TacticalClass::Instance.get();
  if (!view) return;
  const auto project = [&](const CoordStruct& position, int lift) {
    Point2D screen{};
    view->CoordsToClient(position, &screen);
    return intent::Point{screen.X + view->TacticalPos.X,
                         screen.Y + view->TacticalPos.Y - lift};
  };
  const auto* rules = RulesClass::Instance.get();
  const double red = rules && rules->ConditionRed > 0 && rules->ConditionRed < 1 ?
                     rules->ConditionRed : 0.35;
  const auto houses = Current<HouseClass>();
  absl::flat_hash_set<const TechnoClass*> products;
  if (settings.production) {
    for (const auto* f : Live(*FactoryClass::Array))
      if (f && f->Object && f->Owner && houses.contains(f->Owner)) products.insert(f->Object);
  }
  if (!settings.red && products.empty()) return;
  const auto list = Live(*TechnoClass::Array);
  const auto types = Current<TechnoTypeClass>();
  std::vector<const BuildingClass*> producers;
  absl::flat_hash_map<const TechnoClass*, const TechnoTypeClass*> verified;
  for (const auto* u : list) {
    if (!u) continue;
    if (products.contains(u)) {
      const auto* t = u->GetTechnoType();
      if (t && types.contains(t)) verified.emplace(u, t);
    }
    if (!Present(u)) continue;
    if (u->WhatAmI() == AbstractType::Building) {
      if (!settings.production || products.empty()) continue;
      const auto* b = static_cast<const BuildingClass*>(u);
      if (b->Type && types.contains(b->Type) && !b->Type->InvisibleInGame &&
          (b->Factory || b->Type->Factory != AbstractType::None) &&
          b->CurrentMission != Mission::Selling) producers.push_back(b);
    } else if (settings.red && (u->AbstractFlags & AbstractFlags::Foot) != AbstractFlags::None) {
      const auto* t = u->GetTechnoType();
      if (t && types.contains(t) && support::LowHealth(u->Health, t->Strength, red) &&
          Visible(u, reveal))
        bars_.push_back({project(u->GetRenderCoords(), 23), Gauge::Critical});
    }
  }
  if (verified.empty()) return;
  std::vector<int> offsets(producers.size());
  absl::flat_hash_set<const FactoryClass*> seen;
  for (const auto* f : Live(*FactoryClass::Array)) {
    if (!f || !f->Object || !seen.insert(f).second || !f->Owner || !houses.contains(f->Owner))
      continue;
    auto product = verified.find(f->Object);
    if (product == verified.end() || f->Object->Owner != f->Owner) continue;
    const auto kind = product->second->WhatAmI();
    support::Producer match;
    for (int i = 0; i < std::ssize(producers); ++i) {
      const auto* b = producers[i];
      if (b->Owner != f->Owner) continue;
      const bool compatible = b->Type->Factory == kind &&
          (kind != AbstractType::UnitType || b->Type->Naval == product->second->Naval);
      match.Consider(i, b->Factory == f, b->IsPrimaryFactory, compatible);
    }
    const int i = match.Pick();
    if (i < 0) continue;
    const auto* b = producers[i];
    if (!Visible(b, reveal)) continue;
    auto center = b->GetCenterCoords();
    center.Z = b->Location.Z;
    auto icon = icons_.For(*product->second);
    const int lift = 16 + 15*std::clamp(b->Type->Height, 1, 20) + offsets[i];
    const auto at = project(center, lift + (icon ? cameo::Icon::height/2 : 3));
    offsets[i] += icon ? cameo::Icon::height + 4 : 9;
    const auto state = f->IsDone() ? Gauge::Done :
        f->IsSuspended || f->IsManual || f->OnHold ? Gauge::Paused : Gauge::Making;
    bars_.push_back({at, state, state == Gauge::Done ? 54 : f->Production.Value,
                     std::move(icon)});
  }
}

namespace {
using namespace yrpp;
Cell OreCell(int key) {
  return {key % support::OreSurvey::kSide, key / support::OreSurvey::kSide};
}

bool HasOre(const CellClass* cell) {
  return cell && cell->OverlayTypeIndex >= 0 &&
         cell->GetContainedTiberiumIndex() >= 0 &&
         cell->GetContainedTiberiumValue() > 0;
}

void ScanOre(support::OreSurvey& survey, int frame) {
  static_assert(MapClass::MaxCells == support::OreSurvey::kCells);
  const auto* map = MapClass::Instance.get();
  if (!map || !map->Cells.IsInitialized || !map->Cells.Items ||
      map->Cells.Capacity <= 0) return;
  survey.Step(frame, [&](int key) {
    if (key >= map->Cells.Capacity) return false;
    const auto* cell = map->Cells.Items[key];
    if (!cell || cell->OverlayTypeIndex < 0) return false;
    const auto pos = OreCell(key);
    return cell->MapCoords.X == pos.x && cell->MapCoords.Y == pos.y &&
           HasOre(cell) && !cell->IsShrouded();
  });
}

bool Harvestable(UnitClass& unit, Cell pos) {
  auto* cell = Lookup(pos);
  if (!HasOre(cell) || cell->IsShrouded() || cell->RadLevel > 0 ||
      !unit.IsInSameZoneAsCoords(cell->GetCoords())) return false;
  auto dest = cell->MapCoords;
  return unit.MouseOverCell(&dest, false, false) == Action::Harvest;
}

int FindOre(UnitClass& unit, Cell start, support::OreSearch& search,
            support::OreSurvey& survey) {
  if (!search.waiting) {
    for (int d = 0; d <= 24; ++d) {
      for (int y = -d; y <= d; ++y) {
        const int delta = std::abs(y) == d ? 1 : 2*d;
        for (int x = -d; x <= d; x += delta) {
          const auto pos = start + Cell{x, y};
          if (Harvestable(unit, pos)) return pos.Key();
        }
      }
    }
    survey.Start();
    search.waiting = true;
  }
  return search.Nearest(survey, start.Key(), [&](int key) {
    return Harvestable(unit, OreCell(key));
  });
}

bool Restart(UnitClass& unit, int key) {
  if (key < 0 || !Room()) return false;
  auto* cell = Lookup(OreCell(key));
  if (!cell) return false;
  auto dest = cell->MapCoords;
  return unit.CellClickedAction(Action::Harvest, &dest, &dest, false);
}
}

std::wstring FieldAssist::Miners(uint32_t owner, int frame, bool visible) {
  using namespace yrpp;
  auto* p = Player(owner);
  const auto& out = EventClass::OutList.get();
  if (!p || frame <= 0 || out.Tail < 0 || out.Tail >= 128 || frame < last_scan_) {
    miners_.clear();
    ore_.Reset();
    commands_ = {};
    last_scan_ = -1;
    return {};
  }
  commands_.Read(out.Tail, out.Timings, false, [&](int i) {
    const auto& e = out.List[i];
    if (e.HouseIndex != p->ArrayIndex) return;
    const TargetClass* source = nullptr;
    switch (e.Type) {
      case EventType::MEGAMISSION: source = &e.Data.MegaMission.Whom; break;
      case EventType::MEGAMISSION_F: source = &e.Data.MegaMission_F.Whom; break;
      case EventType::IDLE: case EventType::SCATTER: case EventType::DEPLOY:
        source = &e.Data.Target.Whom; break;
      default: break;
    }
    const bool harvest = (e.Type == EventType::MEGAMISSION &&
        e.Data.MegaMission.Mission == static_cast<int>(Mission::Harvest)) ||
        (e.Type == EventType::MEGAMISSION_F &&
         e.Data.MegaMission_F.Mission == static_cast<int>(Mission::Harvest));
    if (source && source->m_ID) miners_[source->m_ID].TakeOver(harvest);
  });
  if (!visible || !CommandsAllowed()) return {};
  ScanOre(ore_, frame);
  if (last_scan_ >= 0 && frame-last_scan_ < 15) return {};
  last_scan_ = frame;
  int failed = 0, attempts = 0;
  const auto plans = Live(*PlanningTokenClass::Array);
  const auto types = Current<UnitTypeClass>();
  for (auto* u : Live(*UnitClass::Array)) {
    if (!u || u->Owner != p || !Present(u) || !u->Type ||
        !types.contains(u->Type) || !u->Type->Harvester) continue;
    const auto pos = Position(*u);
    if (!pos.Valid()) continue;
    auto& state = miners_[TargetClass(u).m_ID];
    if (u->CurrentMission == Mission::Stop && u->QueuedMission != Mission::Harvest)
      state.TakeOver();
    const bool free = !u->Deactivated && !u->IsImmobilized && !u->Unloading &&
        !u->Deployed && !u->Deploying && !u->Undeploying && !u->InAir &&
        !u->IsSelected && activity::MinerAvailable(*u, plans);
    const bool working = free && (u->Tiberium.GetTotalAmount() != 0.0f ||
        ((u->IsHarvesting || u->CurrentMission == Mission::Harvest) &&
         HasOre(Lookup(pos))));
    const auto result = state.Observe(frame, pos.Key(), free, working);
    if (result == support::Miner::Failed) {
      ++failed;
      if (miner_logs_ < 32) {
        ++miner_logs_;
        LOG_F(INFO, "Miner recovery: unit={} no progress after order", u->UniqueID);
      }
    }
    if (result != support::Miner::Try || attempts >= 2 || !Room()) continue;
    if (state.search.waiting && !ore_.Ready()) continue;
    ++attempts;
    const int key = FindOre(*u, pos, state.search, ore_);
    if (key == support::OreSearch::kPending) continue;
    const bool ok = Restart(*u, key);
    if (miner_logs_ < 32) {
      ++miner_logs_;
      LOG_F(INFO, "Miner recovery: unit={} mission={} wide={} target={} accepted={}",
            u->UniqueID, static_cast<int>(u->CurrentMission),
            state.search.waiting, key, ok);
    }
    state.Attempt(frame, ok);
    if (!ok) ++failed;
  }
  std::erase_if(miners_, [frame](const auto& e) { return e.second.seen != frame; });
  if (std::ranges::none_of(miners_, [](const auto& e) { return e.second.search.waiting; }))
    ore_.Reset();
  if (attempts) commands_.Read(out.Tail, out.Timings, true, [](int) {});
  return failed ? std::format(L"{} 辆矿车复工未成功，请检查矿区或通路", failed) : L"";
}

std::wstring FieldAssist::Update(uint32_t epoch, uint32_t owner, FieldOptions settings,
                                 bool visible, bool reveal) {
  if (epoch_ != epoch) { Clear(); epoch_ = epoch; }
  if (!epoch) return {};
  const auto now = Clock::now();
  if (!visible || (!settings.production && !settings.red)) {
    bars_.clear();
    next_ = {};
  } else if (now >= next_ || reveal != reveal_ ||
             settings.production != options_.production || settings.red != options_.red) {
    Sample(settings, reveal);
    reveal_ = reveal;
    next_ = now + std::chrono::milliseconds(120);
  }
  if (!settings.harvest && options_.harvest) {
    miners_.clear();
    ore_.Reset();
    commands_ = {};
    last_scan_ = -1;
  }
  options_ = settings;
  return settings.harvest ? Miners(owner, yrpp::Unsorted::CurrentFrame, visible) : L"";
}
}
