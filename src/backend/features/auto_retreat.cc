#include "backend/features/auto_retreat.h"

#include <algorithm>
#include <type_traits>
#include <unordered_set>

#include "backend/features/native_move.h"
#include "backend/features/unit_activity.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "absl/container/flat_hash_set.h"
#include "BulletTypeClass.h"
#include "BuildingClass.h"
#include "DisplayClass.h"
#include "HouseTypeClass.h"
#include "InfantryClass.h"
#include "RulesClass.h"
#include "UnitClass.h"
#include "WeaponTypeClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {
namespace {
using movement::Live;
using movement::Lookup;
using retreat::Cell;
using yrpp::EventType;

template <class T>
auto LiveTypes() {
  const auto all = Live(*T::Array);
  return std::unordered_set<const T*>(all.begin(), all.end());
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

// Match native TargetClass identities. Pending user input takes precedence.
// Read the outgoing ring only, never edit or cancel a queued event.
bool Pending(yrpp::FootClass* unit) {
  const auto& out = yrpp::EventClass::OutList.get();
  if (!out.Count) return false;
  if (out.Count < 0 || out.Count >= 128 || out.Head < 0 || out.Head >= 128)
    return true;
  const yrpp::TargetClass id(unit);
  for (int i = 0; i < out.Count; ++i) {
    const auto& e = out.List[(out.Head + i) & 127];
    const yrpp::TargetClass* who;
    switch (e.Type) {
      case EventType::MEGAMISSION: who = &e.Data.MegaMission.Whom; break;
      case EventType::MEGAMISSION_F: who = &e.Data.MegaMission_F.Whom; break;
      case EventType::IDLE:
      case EventType::SCATTER:
      case EventType::DEPLOY: who = &e.Data.Target.Whom; break;
      default: continue;
    }
    if (id.m_ID == who->m_ID && id.m_RTTI == who->m_RTTI) return true;
  }
  return false;
}

// Build only on a red transition. Count nearby hostile bodies even if they
// have no ground attack. Read ranges from the current scenario's live types.
void SamplePressure(const yrpp::HouseClass* player, retreat::Pressure& field) {
  const auto countries = LiveTypes<yrpp::HouseTypeClass>();
  std::unordered_set<const yrpp::HouseClass*> enemies;
  for (const auto* h : Live(*yrpp::HouseClass::Array)) {
    if (h && h != player && h->Type && countries.contains(h->Type) &&
        !h->IsNeutral() && !h->IsObserver() && !player->IsAlliedWith(h))
      enemies.insert(h);
  }
  if (enemies.empty()) return;
  const auto types = LiveTypes<yrpp::TechnoTypeClass>();
  const auto weapons = LiveTypes<yrpp::WeaponTypeClass>();
  const auto shots = LiveTypes<yrpp::BulletTypeClass>();
  for (const auto* other : Live(*yrpp::TechnoClass::Array)) {
    if (!other || !enemies.contains(other->Owner) || !Present(*other)) continue;
    const auto pos = Position(*other);
    if (!pos.Valid()) continue;
    const auto* type = other->GetTechnoType();
    if (!type || !types.contains(type)) continue;
    const bool elite = other->Veterancy.IsElite();
    int radius = 1;
    if (!other->Deactivated) {
      const int n = std::clamp(type->WeaponCount, 2, int(type->MaxWeapons));
      for (int i = 0; i < n; ++i) {
        const auto* w = type->GetWeapon(i, elite).WeaponType;
        if (!w && elite) w = type->GetWeapon(i, false).WeaponType;
        if (!w || !weapons.contains(w) || w->NeverUse || w->Camera ||
            w->Range <= 0 || (w->Damage <= 0 && !w->Spawner) ||
            !w->Projectile || !shots.contains(w->Projectile) || !w->Projectile->AG)
          continue;
        radius = std::max(radius, 1 + (w->Range - 1) / 256);
      }
    }
    field.Add(pos, radius);
  }
}

// Only numerical service points go to the planner. Provider pointers never
// leave this tick. An intact dock must accept this unit's native Enter action.
struct Provider {
  yrpp::TechnoClass* object;
  bool hospital, depot, naval, crane;
  int range;
};

std::vector<Provider> Providers(yrpp::HouseClass* player) {
  std::vector<Provider> result;
  const auto types = LiveTypes<yrpp::TechnoTypeClass>();
  const auto weapons = LiveTypes<yrpp::WeaponTypeClass>();
  for (auto* u : Live(*yrpp::TechnoClass::Array)) {
    if (!u || u->Owner != player || !Present(*u) || u->Deactivated) continue;
    const auto* type = u->GetTechnoType();
    if (!type || !types.contains(type)) continue;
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
      if (!w || !weapons.contains(w) || w->NeverUse || w->Range < 256) continue;
      // MO's Repair Crane applies maintenance via an effect, with zero
      // direct healing. Other repair units must offer a friendly repair cursor.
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
            const std::unordered_map<int, int>& taken)
      : unit(u), type(t), reserved(taken) {}
  yrpp::FootClass* unit;
  const yrpp::TechnoTypeClass& type;
  const std::unordered_map<int, int>& reserved;

  bool Irradiated(Cell p) const override {
    const auto* c = Lookup(p);
    return !c || c->RadLevel > 0;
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
}  // namespace

void AutoRetreat::Reset() {
  epoch_ = 0;
  frame_ = -1;
  trips_.clear();
  reserved_.clear();
}

void AutoRetreat::Update(uint32_t epoch, uint32_t original_house) {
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
  const auto limits = retreat::Thresholds::FromRules(
      rules ? rules->ConditionRed : 0.35, rules ? rules->ConditionYellow : 0.67);
  const auto* display = yrpp::DisplayClass::Instance.get();
  std::optional<retreat::Pressure> pressure;
  std::optional<std::vector<Provider>> providers;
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
      const uint32_t id = u->UniqueID;
      auto& trip = trips_[id];
      const bool check_input = trip.armed &&
          static_cast<double>(u->Health) / t.Strength <= limits.red;
      if (!trip.Observe({pos, frame, u->Health, t.Strength, !activity::Idle(*u),
                         check_input && (!display || display->PlanningMode || Pending(u))},
                        limits)) continue;
      if (!Lookup(pos)) continue;
      if (!pressure) SamplePressure(player, pressure.emplace());
      else pressure->UseCache();  // Only a second retreat in this update pays for the cache.
      const SafeBoard board(u, t, reserved_);
      if (!providers) providers = Providers(player);
      std::vector<retreat::Service> services;
      std::vector<yrpp::TechnoClass*> docks;
      for (const auto& provider : *providers) {
        auto* target = provider.object;
        if (!Accepts(provider, u, t.Naval)) continue;
        const auto center = yrpp::CellClass::Coord2Cell(target->GetCenterCoords());
        services.push_back({{center.X, center.Y}, provider.range});
        docks.push_back(provider.hospital || provider.depot ? target : nullptr);
      }
      int choice = -1;
      const auto dest = retreat::Choose(pos, trip.home, board, *pressure, services, &choice);
      if (!dest || u->UniqueID != id || !Present(*u) || !board.CanStop(*dest)) continue;
      auto* dock = choice >= 0 ? docks[choice] : nullptr;
      // Normal player commands only. Keep group and selection on rejection.
      if (dock && (dock->Owner != player || !Present(*dock) ||
          u->MouseOverObject(dock, true) != yrpp::Action::Enter)) dock = nullptr;
      const bool accepted = dock
          ? u->ObjectClickedAction(yrpp::Action::Enter, dock, false)
          : movement::PostMove(u, player, *dest);
      if (!accepted) continue;
      reserved_[dest->Key()] = frame;
      // Only the original player's local Ctrl+digit group. Never edit Team,
      // AI TeamType entries, destinations or the global selection container.
      if (u->Group >= 0 && u->Group <= 9) u->Group = -1;
      if (u->IsSelected) u->Deselect();
    }
  };
  scan(Live(*yrpp::UnitClass::Array), Live(*yrpp::UnitTypeClass::Array));
  scan(Live(*yrpp::InfantryClass::Array), Live(*yrpp::InfantryTypeClass::Array));
  std::erase_if(trips_, [frame](const auto& pair) { return pair.second.seen != frame; });
}

}  // namespace yrtr::backend::features
