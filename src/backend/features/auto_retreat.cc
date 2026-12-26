#include "backend/features/auto_retreat.h"

#include <algorithm>
#include <chrono>
#include <type_traits>

#include "backend/features/auto_clear.h"
#include "backend/features/combat_orders.h"
#include "backend/features/fire_control.h"
#include "backend/features/unit_activity.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
#include "BulletTypeClass.h"
#include "BuildingClass.h"
#include "DisplayClass.h"
#include "HouseTypeClass.h"
#include "InfantryClass.h"
#include "RulesClass.h"
#include "UnitClass.h"
#include "WarheadTypeClass.h"
#include "WeaponTypeClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {
namespace {
using movement::Live;
using movement::Lookup;
using retreat::Cell;
using retreat::Warnings;
using yrpp::EventType;

template <class T>
auto LiveTypes() {
  const auto all = Live(*T::Array);
  return absl::flat_hash_set<const T*>(all.begin(), all.end());
}

Cell Position(const yrpp::TechnoClass& unit) {
  const auto p = yrpp::CellClass::Coord2Cell(unit.Location);
  return {p.X, p.Y};
}

bool Present(const yrpp::TechnoClass& u) {
  return u.IsOnMap && u.IsAlive && !u.InLimbo && u.Health > 0 &&
         !u.IsSinking && !u.IsCrashing && !u.Transporter && !u.BeingWarpedOut &&
         !u.WarpingOut;
}

bool Mobile(const yrpp::FootClass& u, const yrpp::TechnoTypeClass& t) {
  using yrpp::MovementZone;
  using yrpp::SpeedType;
  return Present(u) && !u.Deactivated && !u.IsImmobilized && !u.InAir &&
         !u.IsFallingDown && !u.Spawned && !u.SpawnOwner && !t.Spawned &&
         !t.IsTrain && !t.ConsideredAircraft && !t.JumpJet && !t.BalloonHover &&
         t.Category != yrpp::Category::AirPower && t.Category != yrpp::Category::AirLift &&
         t.Speed > 0 && t.Strength > 0 && t.SpeedType >= SpeedType::Foot &&
         t.SpeedType <= SpeedType::FloatBeach && t.SpeedType != SpeedType::Winged &&
         t.MovementZone >= MovementZone::Normal && t.MovementZone <= MovementZone::CrusherAll &&
         t.MovementZone != MovementZone::Fly;
}

using orders::OrderSource;
using orders::OrderedTarget;

bool OurMove(const retreat::MoveReceipt& receipt, int slot) {
  const auto& out = yrpp::EventClass::OutList.get();
  const auto& e = out.List[slot];
  return e.Type == EventType::MEGAMISSION &&
         e.Data.MegaMission.Mission == static_cast<int>(yrpp::Mission::Move) &&
         receipt.Matches(slot, out.Timings[slot], e.Data.MegaMission.Destination.m_ID);
}

bool AutomaticFire(const yrpp::EventClass& e, int slot, int stamp, int id) {
  const int target = OrderedTarget(e);
  return (e.Type == EventType::IDLE || (e.Type == EventType::MEGAMISSION && target)) &&
         orders::issued.Issued(slot, stamp, id, target);
}

bool Pending(yrpp::FootClass* unit, const retreat::MoveReceipt* rotation = nullptr) {
  const auto& out = yrpp::EventClass::OutList.get();
  if (!out.Count) return false;
  if (out.Count < 0 || out.Count >= 128 || out.Head < 0 || out.Head >= 128)
    return true;
  const yrpp::TargetClass id(unit);
  for (int i = 0; i < out.Count; ++i) {
    const int slot = (out.Head + i) & 127;
    const auto& e = out.List[slot];
    const auto* who = OrderSource(e);
    if (!who || who->m_ID != id.m_ID || who->m_RTTI != id.m_RTTI) continue;
    if (rotation && (OurMove(*rotation, slot) ||
                     AutomaticFire(e, slot, out.Timings[slot], who->m_ID))) continue;
    return true;
  }
  return false;
}

struct Armament {
  const decltype(LiveTypes<yrpp::TechnoTypeClass>()) types = LiveTypes<yrpp::TechnoTypeClass>();
  const decltype(LiveTypes<yrpp::WeaponTypeClass>()) weapons = LiveTypes<yrpp::WeaponTypeClass>();
  const decltype(LiveTypes<yrpp::BulletTypeClass>()) shots = LiveTypes<yrpp::BulletTypeClass>();
};

void SamplePressure(std::span<yrpp::TechnoClass* const> enemies,
                    const Armament& arms, retreat::Pressure& field) {
  for (const auto* other : enemies) {
    const auto pos = Position(*other);
    const auto* type = other->GetTechnoType();
    if (!type || !arms.types.contains(type)) continue;
    const bool elite = other->Veterancy.IsElite();
    int radius = 1;
    if (!other->Deactivated) {
      const int n = std::clamp(type->WeaponCount, 2, int(type->MaxWeapons));
      for (int i = 0; i < n; ++i) {
        const auto* w = type->GetWeapon(i, elite).WeaponType;
        if (!w && elite) w = type->GetWeapon(i, false).WeaponType;
        if (!w || !arms.weapons.contains(w) || w->NeverUse || w->Camera ||
            w->Range <= 0 || (w->Damage <= 0 && !w->Spawner) ||
            !w->Projectile || !arms.shots.contains(w->Projectile) || !w->Projectile->AG)
          continue;
        radius = std::max(radius, 1 + (w->Range - 1) / 256);
      }
    }
    field.Add(pos, radius);
  }
}

struct Provider {
  yrpp::TechnoClass* object;
  bool hospital, depot, naval, crane;
  int range;
};

std::vector<Provider> Providers(yrpp::HouseClass* player, const Armament& arms) {
  std::vector<Provider> result;
  for (auto* u : Live(*yrpp::TechnoClass::Array)) {
    if (!u || u->Owner != player || !Present(*u) || u->Deactivated) continue;
    const auto* type = u->GetTechnoType();
    if (!type || !arms.types.contains(type)) continue;
    const bool building = u->WhatAmI() == yrpp::AbstractType::Building;
    if (building) {
      const auto* b = static_cast<const yrpp::BuildingClass*>(u);
      if (!b->Type || b->Type != type || !b->IsPowerOnline() ||
          b->CurrentMission == yrpp::Mission::Selling ||
          b->CurrentMission == yrpp::Mission::Construction) continue;
      if (b->Type->UnitRepair || b->Type->Hospital) {
        result.push_back({u, b->Type->Hospital, b->Type->UnitRepair, type->Naval, false, 4});
        continue;
      }
    }
    const int count = std::clamp(type->WeaponCount, 2, int(type->MaxWeapons));
    for (int i = 0; i < count; ++i) {
      const auto* w = type->GetWeapon(i, u->Veterancy.IsElite()).WeaponType;
      if (!w || !arms.weapons.contains(w) || w->NeverUse || w->Range < 256) continue;
      const bool crane = building && !w->Damage &&
          _strnicmp(type->ID, "NADRON", sizeof(type->ID)) == 0 &&
          _strnicmp(w->ID, "CraneWeapon", sizeof(w->ID)) == 0;
      if (!crane && w->Damage >= 0) continue;
      result.push_back({u, false, false, type->Naval, crane, w->Range/256});
      break;
    }
  }
  return result;
}

bool Accepts(const Provider& provider, yrpp::FootClass* unit, bool naval) {
  const bool infantry = unit->WhatAmI() == yrpp::AbstractType::Infantry;
  if (provider.object == unit) return false;
  if (provider.hospital || provider.depot) {
    if (infantry ? !provider.hospital : !provider.depot || naval != provider.naval)
      return false;
    return unit->MouseOverObject(provider.object, true) == yrpp::Action::Enter;
  }
  if (provider.crane) return !infantry && !naval;
  const auto action = provider.object->MouseOverObject(unit, true);
  return action == yrpp::Action::Heal || action == yrpp::Action::GRepair ||
         action == yrpp::Action::Repair;
}

struct SafeBoard final : retreat::Board {
  SafeBoard(yrpp::FootClass* u, const yrpp::TechnoTypeClass& t,
            const std::unordered_map<int, int>& taken, Warnings warnings = {})
      : unit(u), type(t), reserved(taken), warnings(warnings) {}
  yrpp::FootClass* unit;
  const yrpp::TechnoTypeClass& type;
  const std::unordered_map<int, int>& reserved;
  Warnings warnings;

  bool Irradiated(Cell p) const override {
    const auto* c = Lookup(p);
    return !c || c->RadLevel > 0 || retreat::InDanger(p, warnings);
  }

  bool Passable(Cell p) const override {
    auto* c = Lookup(p);
    return c && !c->IsShrouded() && !c->ContainsBridge() && !c->ContainsBridgeEx() &&
           !c->Tile_Is_Cliff() && !c->Tile_Is_DestroyableCliff() && !c->GetBuilding() &&
           !c->GetTerrain(false) &&
           c->IsClearToMove(type.SpeedType, true, true, -1, type.MovementZone, -1, false) &&
           unit->IsInSameZoneAsCoords(c->GetCoords());
  }

  bool CanStop(Cell p) const override {
    auto* c = Lookup(p);
    return c && !reserved.contains(p.Key()) && !c->IsShrouded() &&
           !c->ContainsBridge() && !c->ContainsBridgeEx() &&
           !c->GetBuilding() && !c->GetTerrain(false) &&
           !c->GetUnit(false) && !c->GetInfantry(false) &&
           c->IsClearToMove(type.SpeedType, false, false, -1,
                            type.MovementZone, -1, false) &&
           unit->IsInSameZoneAsCoords(c->GetCoords());
  }
};

struct Front {
  yrpp::UnitClass* unit;
  retreat::RotationWatch* watch;
  Cell pos;
  double loss;
  int rank;
  std::vector<Cell> attackers;
};

struct FireSupport {
  explicit FireSupport(const Armament& catalog) : arms(catalog) {}
  const Armament& arms;
  const decltype(LiveTypes<yrpp::WarheadTypeClass>()) effects = LiveTypes<yrpp::WarheadTypeClass>();

  enum class Role { Firing, Withdrawing, Approaching };

  std::optional<retreat::Gun> Aim(const yrpp::TechnoClass& source,
                                  yrpp::TechnoClass* target, Role role = Role::Firing) const {
    if (!target || source.Deactivated || !Present(source) || !Present(*target)) return {};
    const auto* type = source.GetTechnoType();
    const auto* victim = target->GetTechnoType();
    if (!type || !arms.types.contains(type) || !victim || !arms.types.contains(victim)) return {};
    const int index = source.SelectWeapon(target);
    if (index < 0 || index >= yrpp::TechnoTypeClass::MaxWeapons) return {};
    const auto* slot = source.GetWeapon(index);
    const auto* w = slot ? slot->WeaponType : nullptr;
    if (!w || !arms.weapons.contains(w) || w->Damage <= 0 || w->Camera || w->NeverUse ||
        !w->Projectile || !arms.shots.contains(w->Projectile) ||
        !(target->InAir ? w->Projectile->AA : w->Projectile->AG) ||
        !w->Warhead || !effects.contains(w->Warhead) || w->Warhead->MindControl ||
        w->Warhead->IsLocomotor || w->Warhead->Parasite ||
        (role == Role::Firing && !source.IsCloseEnough(target, index)) ||
        yrpp::MapClass::GetTotalDamage(w->Damage, w->Warhead, victim->Armor, 0) <= 0)
      return {};
    const auto state = source.GetFireError(target, index, false);
    if (!retreat::CanEngage(state, role != Role::Firing) &&
        !(role == Role::Approaching && state == yrpp::FireError::MOVING)) return {};
    const int range = source.GetWeaponRange(index);
    if (range <= 0) return {};
    return retreat::Gun{Position(*target), 1 + (range - 1) / 256,
                        w->MinimumRange > 0 ? 1 + (w->MinimumRange - 1) / 256 : 0};
  }
};

class CombatFrame {
  using Contacts = retreat::Contacts<absl::flat_hash_map<
      const yrpp::AbstractClass*, yrpp::TechnoClass*>>;

 public:
  explicit CombatFrame(const yrpp::HouseClass* player) : player_(player) {}

  bool Known(const yrpp::AbstractClass* target) {
    if (!contacts_ && ++lookups_ <= 4)
      return std::ranges::contains(Live(*yrpp::TechnoClass::Array), target);
    return Targets().Known(target);
  }

  const Contacts& Targets() {
    if (!contacts_) {
      const auto countries = LiveTypes<yrpp::HouseTypeClass>();
      absl::flat_hash_set<const yrpp::HouseClass*> hostile;
      for (const auto* h : Live(*yrpp::HouseClass::Array))
        if (h && h != player_ && h->Type && countries.contains(h->Type) &&
            !h->IsNeutral() && !h->IsObserver() && !player_->IsAlliedWith(h))
          hostile.insert(h);
      contacts_.emplace(Live(*yrpp::TechnoClass::Array), [&](const auto& u) {
        return hostile.contains(u.Owner) && Present(u) && Position(u).Valid();
      });
    }
    return *contacts_;
  }

  const Armament& Arms() {
    if (!arms_) arms_.emplace();
    return *arms_;
  }

  const FireSupport& Fire() {
    if (!fire_) fire_.emplace(Arms());
    return *fire_;
  }

  const retreat::Pressure& Pressure(bool cache = true) {
    if (!pressure_) {
      pressure_.emplace();
      const auto enemies = Targets().Enemies();
      if (!enemies.empty()) SamplePressure(enemies, Arms(), *pressure_);
    } else {
      cache = true;
    }
    if (cache) pressure_->UseCache();
    return *pressure_;
  }

 private:
  const yrpp::HouseClass* player_;
  int lookups_ = 0;
  std::optional<Contacts> contacts_;
  std::optional<Armament> arms_;
  std::optional<FireSupport> fire_;
  std::optional<retreat::Pressure> pressure_;
};

bool GatherPending(int house, absl::flat_hash_set<int>& ids) {
  const auto& queue = yrpp::EventClass::DoList.get();
  const int size = static_cast<int>(std::size(queue.List));
  if (queue.Count < 0 || queue.Count > size || queue.Head < 0 || queue.Head >= size)
    return false;
  for (int i = 0; i < queue.Count; ++i) {
    const auto& e = queue.List[(queue.Head + i) % size];
    if (e.IsExecuted || e.HouseIndex != house) continue;
    if (const auto* who = OrderSource(e)) ids.insert(who->m_ID);
  }
  return true;
}

void Rotate(yrpp::HouseClass* player, int64_t now, int frame,
            std::vector<Front>& front, std::span<yrpp::UnitClass* const> vehicles,
            retreat::LocalRotations& local, std::unordered_map<int, int>& reserved,
            CombatFrame& sample, Warnings warnings) {
  if (front.empty()) return;
  absl::flat_hash_set<int> pending;
  if (!GatherPending(player->ArrayIndex, pending)) return;

  absl::flat_hash_map<const yrpp::AbstractClass*, Front*> threatened;
  for (auto& f : front)
    if (!pending.contains(f.watch->event_id)) threatened.emplace(f.unit, &f);
  if (threatened.empty()) return;
  const auto& targets = sample.Targets();
  for (auto* enemy : targets.Enemies()) {
    const auto it = threatened.find(enemy->Target);
    if (it != threatened.end() && sample.Fire().Aim(*enemy, it->second->unit))
      it->second->attackers.push_back(Position(*enemy));
  }
  std::erase_if(front, [](const Front& f) { return f.attackers.size() < 2; });
  if (front.empty()) return;
  const auto& fire = sample.Fire();
  std::ranges::sort(front, [](const Front& a, const Front& b) {
    const auto priority = [](const Front& f) { return f.loss * (1.0 + f.rank * 0.15); };
    if (priority(a) != priority(b)) return priority(a) > priority(b);
    if (a.attackers.size() != b.attackers.size()) return a.attackers.size() > b.attackers.size();
    return a.unit->UniqueID < b.unit->UniqueID;
  });
  const auto plans = Live(*yrpp::PlanningTokenClass::Array);
  std::vector<Cell> covering;
  for (auto& f : front) {
    auto* u = f.unit;
    auto* target = targets.Enemy(u->Target);
    if (!target || local.Busy(f.pos) || !retreat::CanShortMove(*u, plans) ||
        !f.watch->CanYield(now, yrpp::TargetClass(target).m_ID) || Pending(u)) continue;
    const auto gun = fire.Aim(*u, target, FireSupport::Role::Withdrawing);
    if (!gun) continue;
    covering.clear();
    for (auto* ally : vehicles) {
      if (ally == u || !ally->Target || !retreat::Nearby(f.pos, Position(*ally), 6) ||
          !retreat::CanShortMove(*ally, plans)) continue;
      auto* goal = targets.Enemy(ally->Target);
      if (!goal || (goal != target && !std::ranges::any_of(f.attackers, [&](Cell enemy) {
            return retreat::Nearby(enemy, Position(*goal), 3);
          }))) continue;
      if (!pending.contains(yrpp::TargetClass(ally).m_ID) && !Pending(ally) &&
          fire.Aim(*ally, goal)) covering.push_back(Position(*ally));
    }
    if (covering.empty()) continue;
    const SafeBoard board(u, *u->Type, reserved, warnings);
    const auto dest = retreat::ChooseRotation(f.pos, f.attackers, covering, gun,
                                               board, sample.Pressure());
    if (!dest || !board.CanStop(*dest) || !Mobile(*u, *u->Type) ||
        u->Owner != player || u->Target != target || Position(*u) != f.pos ||
        Pending(u)) continue;
    const auto& out = yrpp::EventClass::OutList.get();
    const int slot = out.Tail;
    if (slot < 0 || slot >= 128 || !movement::PostMove(u, player, *dest)) continue;
    f.watch->Sent(now, {slot, out.Timings[slot], out.List[slot].Data.MegaMission.Destination.m_ID});
    local.recent.push_back({f.pos, *dest, now});
    reserved[dest->Key()] = frame;
  }
}

struct Fighter {
  yrpp::FootClass* unit;
  const yrpp::TechnoTypeClass* type;
  Cell pos;
  int rank;
  bool tank;
};

void PreserveRange(yrpp::HouseClass* player, int64_t now, int frame,
                   std::span<const Fighter> shooters,
                   std::unordered_map<uint32_t, retreat::RotationWatch>& watches,
                   std::unordered_map<uint32_t, retreat::Approach>& approaches,
                   std::unordered_map<int, int>& reserved,
                   CombatFrame& sample, Warnings warnings) {
  std::erase_if(approaches, [frame](const auto& item) { return frame - item.second.seen > 20; });
  if (shooters.empty()) return;
  absl::flat_hash_set<int> pending;
  if (!GatherPending(player->ArrayIndex, pending)) return;
  const auto plans = Live(*yrpp::PlanningTokenClass::Array);
  const auto& targets = sample.Targets();
  for (const auto& f : shooters) {
    auto* u = f.unit;
    auto* enemy = targets.Enemy(u->Target);
    if (!enemy || enemy->Target != u || enemy->InAir ||
        (enemy->AbstractFlags & yrpp::AbstractFlags::Foot) == yrpp::AbstractFlags::None ||
        !retreat::CanShortMove(*u, plans) ||
        u->IsFiring || u->CurrentBurstIndex > 0 || Pending(u)) continue;
    auto& watch = watches.at(u->UniqueID);
    if (pending.contains(watch.event_id) ||
        !watch.CanYield(now, yrpp::TargetClass(enemy).m_ID)) continue;
    if (!approaches[u->UniqueID].Closing(enemy->UniqueID, f.pos, Position(*enemy), frame))
      continue;
    const auto& fire = sample.Fire();
    const auto own = fire.Aim(*u, enemy, FireSupport::Role::Withdrawing);
    if (!own || own->range < 6) continue;
    const auto counter = fire.Aim(*enemy, u, FireSupport::Role::Approaching);
    if (!counter || counter->range > own->range - 2) continue;
    const bool reload = u->GetFireError(enemy, u->SelectWeapon(enemy), false) == yrpp::FireError::REARM;
    const SafeBoard board(u, *f.type, reserved, warnings);
    const auto to = retreat::KeepRange(f.pos, *own, counter->range, reload, true,
        f.type->Speed, enemy->GetTechnoType()->Speed, board, sample.Pressure());
    if (!to || u->Target != enemy || !Mobile(*u, *f.type) || Pending(u)) continue;
    const auto& out = yrpp::EventClass::OutList.get();
    const int slot = out.Tail;
    if (!movement::PostMove(u, player, *to)) continue;
    watch.Sent(now, {slot, out.Timings[slot], out.List[slot].Data.MegaMission.Destination.m_ID});
    reserved[to->Key()] = frame;
  }
}
}

void AutoRetreat::Reset() {
  epoch_ = 0;
  frame_ = -1;
  trips_.clear();
  reserved_.clear();
  rotation_.clear();
  approaches_.clear();
  range_frame_ = -1;
  rejoin_.Reset();
  local_ = {};
  orders_ = {};
}

void AutoRetreat::Update(uint32_t epoch, uint32_t original_house, Warnings warnings,
                         const FireControl& fire, const AutoClear& clearing) {
  const int frame = yrpp::Unsorted::CurrentFrame;
  if (epoch_ != epoch || frame < frame_) Reset();
  auto* player = yrpp::HouseClass::CurrentPlayer.get();
  const auto houses = Live(*yrpp::HouseClass::Array);
  if (!epoch || !original_house || frame <= 0 || !yrpp::Game::IsActive ||
      !player || !std::ranges::contains(houses, player) ||
      player->UniqueID != original_house || player->IsObserver() || player->Defeated ||
      player->ArrayIndex < 0 || player->ArrayIndex >= std::ssize(houses) ||
      houses[player->ArrayIndex] != player) {
    Reset();
    return;
  }
  if (frame == frame_) return;
  epoch_ = epoch;
  frame_ = frame;
  std::erase_if(reserved_, [frame](const auto& pair) {
    return frame - pair.second >= 60;
  });
  static_assert(offsetof(yrpp::RulesClass, ConditionRed) == 0x1708);
  static_assert(offsetof(yrpp::RulesClass, ConditionYellow) == 0x1700);
  const auto* rules = yrpp::RulesClass::Instance.get();
  const double red = rules ? rules->ConditionRed : 0.35;
  const double yellow = rules ? rules->ConditionYellow : 0.67;
  const retreat::Thresholds lines[]{retreat::Thresholds::FromRules(red, yellow),
      retreat::Thresholds::FromRules(red, yellow, 1), retreat::Thresholds::FromRules(red, yellow, 2)};
  const auto* display = yrpp::DisplayClass::Instance.get();
  const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count();
  local_.Expire(now);
  const auto& out = yrpp::EventClass::OutList.get();
  const bool valid_queue = out.Tail >= 0 && out.Tail < 128 &&
                           out.Count >= 0 && out.Count < 128;
  std::unordered_map<int, int> orders;
  if (valid_queue) {
    orders_.Read(out.Tail, out.Timings, false, [&](int i) {
      const auto& e = out.List[i];
      if (e.HouseIndex != player->ArrayIndex) return;
      const auto* who = OrderSource(e);
      if (!who || AutomaticFire(e, i, out.Timings[i], who->m_ID)) return;
      const auto existing = orders.find(who->m_ID);
      if (existing == orders.end() || ((out.Tail - i - 1) & 127) <
          ((out.Tail - existing->second - 1) & 127)) orders[who->m_ID] = i;
    });
  } else {
    orders_ = {};
  }
  const bool can_rotate = valid_queue && display && !display->PlanningMode &&
                          !display->DraggingRectangle && !display->CurrentBuilding &&
                          !display->CurrentBuildingType && !display->RepairMode && !display->SellMode;
  const bool range_due = can_rotate && (range_frame_ < 0 || frame - range_frame_ >= 4);
  if (range_due) range_frame_ = frame;
  std::vector<Fighter> fighters, shooters;
  std::vector<Front> front;
  std::vector<yrpp::UnitClass*> vehicles;
  std::vector<Cell> escaped;
  absl::flat_hash_set<int> pending;
  const bool queued = valid_queue && GatherPending(player->ArrayIndex, pending);
  const bool evacuate = can_rotate && queued && std::ranges::any_of(warnings, retreat::Confirmed);
  const auto plans = Live(*yrpp::PlanningTokenClass::Array);
  const auto effects = Live(*yrpp::WarheadTypeClass::Array);
  CombatFrame sample(player);
  std::optional<std::vector<Provider>> providers;
  std::vector<retreat::Service> services;
  std::vector<yrpp::TechnoClass*> docks;
  auto scan = [&]<class Object, class Type>(std::span<Object* const> units,
                                            std::span<Type* const> types) {
    if (units.empty()) return;
    const absl::flat_hash_set<const Type*> valid(types.begin(), types.end());
    for (auto* u : units) {
      if (!u || u->Owner != player || !u->Type || !valid.contains(u->Type) ||
          !Mobile(*u, *u->Type)) continue;
      const auto& t = *u->Type;
      if constexpr (std::is_same_v<Object, yrpp::UnitClass>) {
        if (t.Harvester || t.Weeder || u->IsHarvesting || u->Deployed ||
            u->Deploying || u->Undeploying || u->Unloading) continue;
      }
      const auto pos = Position(*u);
      if (!pos.Valid()) continue;
      const int rank = u->Veterancy.IsElite() ? 2 : u->Veterancy.IsVeteran() ? 1 : 0;
      using yrpp::SpeedType;
      const bool tank = std::is_same_v<Object, yrpp::UnitClass> && !t.Naval &&
          (t.SpeedType == SpeedType::Track || t.SpeedType == SpeedType::Wheel ||
           t.SpeedType == SpeedType::Amphibious || t.SpeedType == SpeedType::Hover ||
           t.SpeedType == SpeedType::Foot);
      fighters.push_back({u, &t, pos, rank, tank});
    }
  };
  scan(Live(*yrpp::UnitClass::Array), Live(*yrpp::UnitTypeClass::Array));
  scan(Live(*yrpp::InfantryClass::Array), Live(*yrpp::InfantryTypeClass::Array));
  std::stable_sort(fighters.begin(), fighters.end(), [](const auto& a, const auto& b) {
    return a.rank > b.rank;
  });
  for (const auto& f : fighters) {
    auto* u = f.unit;
    const auto& t = *f.type;
    const auto pos = f.pos;
    const auto& limits = lines[f.rank];
    const uint32_t id = u->UniqueID;
    auto& trip = trips_[id];
    const bool low = limits.AtRetreatLine(u->Health, t.Strength);
    auto& watch = rotation_[id];
    const int loss = watch.Observe(frame, now, u->Health, t.Strength);
    const bool first_attack = !watch.event_id && u->CurrentMission == yrpp::Mission::Attack;
    if (!watch.event_id) watch.event_id = yrpp::TargetClass(u).m_ID;
    const bool hazard = evacuate && retreat::InDanger(pos, warnings);
    std::optional<int> target_id = 0;
    if (u->Target && (first_attack || hazard || trip.CheckInput(low))) {
      const bool techno = sample.Known(u->Target);
      target_id = retreat::ObserveTarget(watch, now, first_attack, techno, [&] {
        const auto target = techno ? u->Target->UniqueID : 0;
        return (techno && fire.Owns(id, watch.event_id, target)) ||
               clearing.Owns(id, watch.event_id, u->Target, target);
      }, [&] { return yrpp::TargetClass(u->Target).m_ID; });
    }
    const auto* sent = &watch.move;
    const auto input = orders.find(watch.event_id);
    if (input != orders.end() && !OurMove(watch.move, input->second) &&
        !rejoin_.Issued(id, input->second))
      watch.Command(now, OrderedTarget(out.List[input->second]));
    if (hazard && watch.Escaping(now)) {
      if (trip.seen >= 0) trip.seen = frame;
      continue;
    }
    if (hazard && watch.event_id && !pending.contains(watch.event_id) &&
        !Pending(u) && retreat::CanShortMove(*u, plans) && escaped.size() < 48 &&
        !u->IsDeploying && !u->IronCurtainTimer.GetTimeLeft() &&
        (u->WhatAmI() != yrpp::AbstractType::Infantry ||
         !static_cast<yrpp::InfantryClass*>(u)->IsDeployed())) {
      const bool threatened = std::ranges::any_of(warnings, [&](const auto& w) {
        if (!retreat::Confirmed(w) || !retreat::Inside(pos, w)) return false;
        if (!w.warhead_id || w.damage <= 0) return true;
        const auto wh = std::ranges::find_if(effects, [&](const auto* item) {
          return item && item->UniqueID == w.warhead_id;
        });
        return wh != effects.end() &&
               yrpp::MapClass::GetTotalDamage(w.damage, *wh, t.Armor, 0) > 0;
      });
      if (target_id && threatened && !watch.PlayerControl(now, *target_id)) {
        const SafeBoard board(u, t, reserved_);
        const auto to = retreat::Escape(pos, t.Speed, id, warnings, board, sample.Pressure(), escaped);
        const int slot = out.Tail;
        if (to && !Pending(u) && movement::PostMove(u, player, *to)) {
          watch.Sent(now, {slot, out.Timings[slot], out.List[slot].Data.MegaMission.Destination.m_ID},
                     true);
          if (rejoin_.Contains(id) && u->Group == -1) rejoin_.Remember(u, player, frame);
          escaped.push_back(*to);
          reserved_[to->Key()] = frame;
          if (trip.seen >= 0) trip.seen = frame;
          continue;
        }
      }
    }
    if (can_rotate && !low && trip.Ready() && u->Target && watch.event_id &&
        !hazard && !rejoin_.Contains(id)) {
      if (f.tank) {
        auto* tank = static_cast<yrpp::UnitClass*>(u);
        vehicles.push_back(tank);
        if (loss && watch.CanYield(now, 0) && !local_.Busy(pos))
          front.push_back({tank, &watch, pos, double(loss) / u->Health, f.rank, {}});
      }
      if (range_due && watch.CanYield(now, 0) && !u->IsDeploying &&
          (u->WhatAmI() != yrpp::AbstractType::Infantry ||
           !static_cast<yrpp::InfantryClass*>(u)->IsDeployed()))
        shooters.push_back(f);
    }
    bool manual = false;
    if (trip.CheckInput(low)) {
      const auto* token = u->PlanningToken;
      const bool plan = token && (!std::ranges::contains(plans, token) ||
          token->OwnerUnit != u || token->PlanningNodes.Count);
      manual = !display || display->PlanningMode || plan || u->NavQueue.Count || !target_id ||
          watch.PlayerControl(now, *target_id) || Pending(u, sent);
      if (!manual && (!queued || pending.contains(watch.event_id))) {
        if (trip.seen >= 0) trip.seen = frame;
        continue;
      }
    }
    if (!trip.Observe({pos, frame, u->Health, t.Strength, !activity::Idle(*u), manual},
                      limits)) continue;
    if (!Lookup(pos)) continue;
    const auto& pressure = sample.Pressure(false);
    const SafeBoard board(u, t, reserved_, warnings);
    if (!providers) providers = Providers(player, sample.Arms());
    services.clear();
    docks.clear();
    for (const auto& provider : *providers) {
      auto* target = provider.object;
      if (!Accepts(provider, u, t.Naval)) continue;
      const auto center = yrpp::CellClass::Coord2Cell(target->GetCenterCoords());
      services.push_back({{center.X, center.Y}, provider.range});
      docks.push_back(provider.hospital || provider.depot ? target : nullptr);
    }
    int choice = -1;
    const auto dest = retreat::Choose(pos, trip.home, board, pressure, services, &choice);
    if (!dest || u->UniqueID != id || !Present(*u) || !board.CanStop(*dest)) continue;
    auto* dock = choice >= 0 ? docks[choice] : nullptr;
    if (dock && (dock->Owner != player || !Present(*dock) ||
        u->MouseOverObject(dock, true) != yrpp::Action::Enter)) dock = nullptr;
    const bool accepted = dock
        ? u->ObjectClickedAction(yrpp::Action::Enter, dock, false)
        : movement::PostMove(u, player, *dest);
    if (!accepted) continue;
    trip.Accepted();
    rejoin_.Remember(u, player, frame);
    reserved_[dest->Key()] = frame;
    if (u->Group >= 0 && u->Group <= 9) u->Group = -1;
    if (u->IsSelected) u->Deselect();
  }
  Rotate(player, now, frame, front, vehicles, local_, reserved_, sample, warnings);
  if (range_due)
    PreserveRange(player, now, frame, shooters, rotation_, approaches_, reserved_, sample, warnings);
  rejoin_.Update(player, frame, orders, reserved_, [&](Cell p) {
    return sample.Pressure().At(p) >= 1024 || retreat::InDanger(p, warnings);
  });
  std::erase_if(rotation_, [frame](const auto& pair) { return pair.second.seen != frame; });
  std::erase_if(trips_, [frame](const auto& pair) { return pair.second.seen != frame; });
}

}
