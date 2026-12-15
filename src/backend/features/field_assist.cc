#include "backend/features/field_assist.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <unordered_set>
#include "backend/features/native_move.h"
#include "backend/features/unit_activity.h"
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

int Distance(Cell a, Cell b) {
  const auto d = a-b;
  return d.x*d.x + d.y*d.y;
}

}  // namespace

std::wstring BoardSelected(Boarding mode, uint32_t original_house) {
  const bool civil = mode == Boarding::Garrison;
  auto* player = Player(original_house);
  if (!player || !CommandsAllowed()) return L"请使用原阵营并退出当前指令模式";
  const auto selected = Live(ObjectClass::CurrentObjects.get());
  const absl::flat_hash_set<const ObjectClass*> wanted(selected.begin(), selected.end());
  if (wanted.empty()) return civil ? L"请先选中可驻军的步兵" : L"请混选运输工具和乘员";
  struct Person { FootClass* unit; Cell pos; int size; };
  struct Target { TechnoClass* unit; Cell pos; double limit; };
  std::vector<Person> people;
  std::vector<Target> targets;
  std::vector<support::Seat> seats;
  const auto types = Current<TechnoTypeClass>();
  const auto houses = Current<HouseClass>();
  const auto countries = Current<HouseTypeClass>();
  const auto infantry = Current<InfantryClass>();
  for (auto* u : Live(*TechnoClass::Array)) {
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
      if (b->Occupants.Count && owner != player) {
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
    if (civil) {
      if (u->WhatAmI() != AbstractType::Infantry ||
          !static_cast<const InfantryTypeClass*>(t)->Occupier) continue;
    } else if (t->Passengers > 0 && u->WhatAmI() != AbstractType::Infantry) {
      // A capacity alone is insufficient (e.g. internal passengers). Every
      // candidate must also return the native Enter cursor for this exact pair.
      if (u->InAir || t->IsTrain || t->SizeLimit <= 0 || !std::isfinite(t->SizeLimit) ||
          u->Passengers.NumPassengers < 0 || u->Passengers.NumPassengers >= t->Passengers ||
          (u->Passengers.NumPassengers > 0) != (u->Passengers.FirstPassenger != nullptr)) continue;
      const int used = u->Passengers.GetTotalSize();
      if (used < 0 || used >= t->Passengers) continue;
      targets.push_back({u, Position(*u), t->SizeLimit});
      seats.push_back({t->Passengers - used, !used});
    }
    if (!civil && (u->InAir || u->WhatAmI() == AbstractType::Aircraft ||
        !std::isfinite(t->Size) || t->Size <= 0 || t->Size > 65535)) continue;
    people.push_back({foot, Position(*foot), civil ? 1 : int(std::ceil(t->Size))});
  }
  if (people.empty() || targets.empty())
    return civil ? L"没有可驻军步兵或可用民房" : L"请混选乘员和有空位的运输工具，空运需先降落";
  std::vector<support::Choice> pairs;
  for (int i = 0; i < std::ssize(people); ++i) {
    const auto& p = people[i];
    for (int j = 0; j < std::ssize(targets); ++j) {
      const auto& t = targets[j];
      const int distance = Distance(p.pos, t.pos);
      if (p.unit == t.unit || (civil && distance > 12*12) || p.size > seats[j].space || p.size > t.limit)
        continue;
      if (p.unit->MouseOverObject(t.unit, true) == Action::Enter)
        pairs.push_back({i, j, p.size, distance});
    }
  }
  if (!civil) {
    // An empty IFV can itself board a transport. Never order a vehicle to
    // board and pick up somebody else in the same gesture.
    absl::flat_hash_set<const TechnoClass*> serving;
    for (auto c : pairs) serving.insert(targets[c.seat].unit);
    std::erase_if(pairs, [&](auto c) { return serving.contains(people[c.unit].unit); });
  }
  const auto plan = support::Assign(static_cast<int>(people.size()), seats, std::move(pairs), civil);
  int sent = 0;
  std::unordered_set<int> used;
  for (auto item : plan) {
    auto* source = people[item.unit].unit;
    auto* target = targets[item.seat].unit;
    if (!Room()) break;
    if (!Present(source) || !Present(target) || !source->IsSelected || source->Owner != player ||
        (!civil && target->Owner != player) ||
        source->MouseOverObject(target, true) != Action::Enter) continue;
    if (source->ObjectClickedAction(Action::Enter, target, false)) {
      ++sent;
      used.insert(item.seat);
    }
  }
  if (!sent) return civil ? L"12 格内没有能进入的民房或指令未受理" :
                            L"无兼容空位或指令未受理，请检查载具体积和乘员限制";
  if (civil) return std::format(L"驻军  ·  已下令 {}/{} 人，分配到 {} 栋", sent, people.size(), used.size());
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

// One sampling pass for all factions. Hold object references only during the
// update, and produce world pixels so camera pans need no extra sampling.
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
  // With production on by default, idle factories need no unit or type scan.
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
// Perform this search only when a miner has been idle for a full interval.
// Check successive rings, never scan the entire map on a simulation tick.
bool Restart(UnitClass& unit, Cell start) {
  if (!Room()) return false;
  for (int d = 0; d <= 24; ++d) {
    for (int y = -d; y <= d; ++y) {
      const int delta = std::abs(y) == d ? 1 : 2*d;
      for (int x = -d; x <= d; x += delta) {
        auto* cell = Lookup(start + Cell{x,y});
        if (!cell || cell->OverlayTypeIndex < 0 || cell->IsShrouded() ||
            cell->RadLevel > 0 || cell->GetContainedTiberiumIndex() < 0 ||
            cell->GetContainedTiberiumValue() <= 0 ||
            !unit.IsInSameZoneAsCoords(cell->GetCoords())) continue;
        auto dest = cell->MapCoords;
        if (unit.MouseOverCell(&dest, false, false) != Action::Harvest) continue;
        return unit.CellClickedAction(Action::Harvest, &dest, &dest, false);
      }
    }
  }
  return false;
}
}  // namespace

std::wstring FieldAssist::Miners(uint32_t owner, int frame, bool visible) {
  using namespace yrpp;
  auto* p = Player(owner);
  const auto& out = EventClass::OutList.get();
  if (!p || frame <= 0 || out.Tail < 0 || out.Tail >= 128 || frame < last_scan_) {
    miners_.clear();
    commands_ = {};
    last_scan_ = -1;
    return {};
  }
  // Preserve player overrides even when the commands have already drained.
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
    // The engine can encode a unit using Abstract RTTI. Match the native
    // event ID as the other captured groups do, not a presumed RTTI tag.
    const bool harvest = (e.Type == EventType::MEGAMISSION &&
        e.Data.MegaMission.Mission == static_cast<int>(Mission::Harvest)) ||
        (e.Type == EventType::MEGAMISSION_F &&
         e.Data.MegaMission_F.Mission == static_cast<int>(Mission::Harvest));
    if (source && source->m_ID) miners_[source->m_ID].TakeOver(harvest);
  });
  if (!visible || !CommandsAllowed() || (last_scan_ >= 0 && frame-last_scan_ < 15)) return {};
  last_scan_ = frame;
  int failed = 0, attempts = 0;
  const auto types = Current<UnitTypeClass>();
  for (auto* u : Live(*UnitClass::Array)) {
    if (!u || u->Owner != p || !Present(u) || !u->Type ||
        !types.contains(u->Type) || !u->Type->Harvester) continue;
    const auto pos = Position(*u);
    if (!pos.Valid()) continue;
    auto& state = miners_[TargetClass(u).m_ID];
    const bool mining = u->IsHarvesting || u->CurrentMission == Mission::Harvest ||
                        u->CurrentMission == Mission::Unload;
    if (u->CurrentMission == Mission::Stop && u->QueuedMission != Mission::Harvest)
      state.TakeOver();
    const bool free = !u->Deactivated && !u->IsImmobilized && !u->Unloading &&
        !u->Deployed && !u->InAir && !u->IsSelected && !u->Target &&
        u->QueuedMission == Mission::None && activity::Idle(*u);
    auto result = state.Observe(frame, pos.Key(), free, mining);
    if (result == support::Miner::Failed) ++failed;
    if (result != support::Miner::Try || attempts >= 2 || !Room()) continue;
    ++attempts;
    const bool ok = Restart(*u, pos);
    state.Attempt(frame, ok);
    if (!ok) ++failed;
  }
  std::erase_if(miners_, [frame](const auto& e) { return e.second.seen != frame; });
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
    commands_ = {};
    last_scan_ = -1;
  }
  options_ = settings;
  return settings.harvest ? Miners(owner, yrpp::Unsorted::CurrentFrame, visible) : L"";
}
}  // namespace yrtr::backend::features
