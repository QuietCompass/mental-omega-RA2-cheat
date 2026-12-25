#include "backend/features/auto_clear.h"

#include <algorithm>
#include <type_traits>

#include "backend/features/native_move.h"
#include "backend/features/unit_activity.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
#include "AnimTypeClass.h"
#include "BuildingClass.h"
#include "BuildingTypeClass.h"
#include "BulletTypeClass.h"
#include "DisplayClass.h"
#include "HouseTypeClass.h"
#include "OverlayTypeClass.h"
#include "RulesClass.h"
#include "TerrainClass.h"
#include "UnitClass.h"
#include "UnitTypeClass.h"
#include "WarheadTypeClass.h"
#include "WeaponTypeClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {
namespace {
using movement::Live;
using movement::Lookup;
using clearing::Position;
using clearing::TargetKey;
using yrpp::CellClass;
using yrpp::OverlayTypeClass;
using yrpp::FootClass;
using yrpp::HouseClass;
using yrpp::ObjectClass;
using yrpp::TechnoClass;
using yrpp::EventClass;
using yrpp::EventType;
using yrpp::TargetClass;
using yrpp::Mission;

template <size_t N>
std::string_view Text(const char (&value)[N]) {
  return {value, strnlen_s(value, N)};
}

template <class T>
auto Valid() {
  const auto entries = Live(*T::Array);
  return absl::flat_hash_set<const T*>(entries.begin(), entries.end());
}

HouseClass* Player(uint32_t owner) {
  auto* p = HouseClass::CurrentPlayer.get();
  const auto houses = Live(*HouseClass::Array);
  if (!owner || !yrpp::Game::IsActive || !p || !std::ranges::contains(houses, p) ||
      p->UniqueID != owner || p->IsObserver() || p->Defeated ||
      p->ArrayIndex < 0 || p->ArrayIndex >= std::ssize(houses) ||
      houses[p->ArrayIndex] != p) return nullptr;
  return p;
}

bool LiveSource(const TechnoClass* u, const HouseClass* p) {
  return u && u->Owner == p && u->IsAlive && u->Health > 0 &&
      !u->IsSinking && !u->IsCrashing &&
      (u->AbstractFlags & yrpp::AbstractFlags::Foot) != yrpp::AbstractFlags::None;
}

bool Ready(const FootClass& u) {
  return u.IsOnMap && !u.InLimbo && !u.Transporter && !u.Deactivated &&
         !u.BeingWarpedOut && !u.WarpingOut && !u.IsFallingDown &&
         !u.SpawnOwner && !u.Spawned;
}

using activity::Idle;

Position Pos(const ObjectClass& u) {
  const auto p = u.GetCenterCoords();
  return {p.X, p.Y};
}

bool Present(const ObjectClass& o) {
  return o.Health > 0 && o.IsAlive && !o.InLimbo && o.IsOnMap && !o.AttachedTag;
}

bool Safe(const yrpp::TerrainClass& o, const HouseClass*) {
  if (!Present(o) || o.TimeToDie || o.Type->Immune) return false;
  const auto cell = yrpp::CellClass::Coord2Cell(o.Location);
  const auto* c = Lookup({cell.X, cell.Y});
  return c && !c->AttachedTag && c->GetTerrain(false) == &o;
}

bool Neutral(const HouseClass* owner, const HouseClass* player) {
  return owner && owner != player &&
      std::ranges::contains(Live(*HouseClass::Array), owner) &&
      owner->Type && std::ranges::contains(Live(*yrpp::HouseTypeClass::Array), owner->Type) &&
      !owner->IsHumanPlayer && !owner->IsObserver() && owner->IsNeutral();
}

bool Safe(const yrpp::UnitClass& u, const HouseClass* player) {
  if (!Present(u) || !Neutral(u.Owner, player) || u.Type->Immune ||
      u.Passengers.NumPassengers != 0 || u.Passengers.FirstPassenger ||
      u.Transporter || u.BunkerLinkedItem || u.SpawnOwner || u.Spawned ||
      u.BeingWarpedOut || u.WarpingOut || u.InAir || u.IsFallingDown ||
      u.IsCrashing || u.IsSinking || u.IsIronCurtained()) return false;
  const auto cell = yrpp::CellClass::Coord2Cell(u.Location);
  const auto* c = Lookup({cell.X, cell.Y});
  return c && !c->AttachedTag && c->GetUnit(u.OnBridge) == &u;
}

bool BuildingOwner(const yrpp::BuildingClass& b, const HouseClass* player) {
  const auto& t = *b.Type;
  if (!t.Wall && !(t.Nominal && !t.BaseNormal && t.Insignificant &&
                    clearing::WallType(Text(t.Name), false)))
    return Neutral(b.Owner, player);
  const auto houses = Live(*HouseClass::Array);
  const auto it = std::ranges::find(houses, b.Owner);
  return it != houses.end() && clearing::WallOwner(int(it - houses.begin()), player, houses);
}

bool Safe(const yrpp::BuildingClass& b, const HouseClass* player) {
  if (b.Type->CanBeOccupied || b.BunkerLinkedItem ||
      b.BeingWarpedOut || b.WarpingOut) return false;
  const clearing::Status status{b.Health > 0 && b.IsAlive && !b.InLimbo && b.IsOnMap,
                                b.Type->Immune, b.AttachedTag != nullptr,
                                BuildingOwner(b, player), b.Occupants.Count};
  if (!status.Open() || b.IsIronCurtained()) return false;
  const auto p = yrpp::CellClass::Coord2Cell(b.Location);
  const auto* base = Lookup({p.X, p.Y});
  if (!base || base->GetBuilding() != &b) return false;
  const int w = b.Type->GetFoundationWidth(), h = b.Type->GetFoundationHeight(false);
  if (w <= 0 || h <= 0 || w > 32 || h > 32) return false;
  for (int y = 1 - h; y < h; ++y)
    for (int x = 1 - w; x < w; ++x) {
      const auto* c = Lookup({p.X + x, p.Y + y});
      if (c && c->AttachedTag && c->GetBuilding() == &b) return false;
    }
  return true;
}

bool Armed(const yrpp::TechnoTypeClass& t) {
  const int count = std::clamp(t.WeaponCount, 2, int(t.MaxWeapons));
  for (int i = 0; i < count; ++i)
    if (t.GetWeapon(i, false).WeaponType || t.GetWeapon(i, true).WeaponType)
      return true;
  return false;
}

bool Explosive(const yrpp::TechnoTypeClass& t) {
  const auto* rules = yrpp::RulesClass::Instance.get();
  if (t.Explodes || (t.DeathWeapon && (!rules || t.DeathWeapon != rules->DeathWeapon)))
    return true;
  if (t.Explosion.Count == 0) return false;
  const auto effects = Live<yrpp::AnimTypeClass>(t.Explosion);
  if (effects.empty()) return true;
  const auto animations = Live(*yrpp::AnimTypeClass::Array);
  return std::ranges::any_of(effects, [&](const auto* effect) {
    return clearing::UnsafeEffect(effect, animations);
  });
}

bool Eligible(const yrpp::TerrainTypeClass& t) {
  return clearing::Scenery({Text(t.Name), t.WaterBound, t.SpawnsTiberium, t.IsVeinhole});
}

bool Eligible(const yrpp::BuildingTypeClass& t) {
  if ((!t.Insignificant && !t.Wall) || t.InvisibleInGame) return false;
  return clearing::Building({Text(t.Name), t.Nominal, t.Insignificant,
      t.CanBeOccupied, t.TechLevel,
      t.Capturable || t.NeedsEngineer, t.BridgeRepairHut,
      t.Bunker || t.IsBaseDefense || t.SecretLab || t.Hospital || t.Armory ||
      t.ProduceCashAmount > 0 || t.ConstructionYard || t.Refinery ||
      t.WeaponsFactory || t.HasSuperWeapon() || t.Gate ||
      t.LaserFence || t.LaserFencePost || t.FirestormWall ||
      t.PowerBonus > 0 || t.FactoryPlant || t.Radar || t.SpySat || t.Helipad ||
      t.UnitRepair || t.UnitReload || t.Cloning || t.Grinding || t.OrePurifier ||
      t.Factory != yrpp::AbstractType::None || Armed(t),
      Explosive(t), t.Selectable, t.BaseNormal, t.Wall});
}

bool Eligible(const yrpp::UnitTypeClass& t) {
  if (!t.Insignificant || t.Speed <= 0 || t.Invisible) return false;
  using yrpp::SpeedType;
  const bool ground = !t.Naval && !t.ConsideredAircraft && !t.BalloonHover &&
      !t.JumpJet && t.MovementZone != yrpp::MovementZone::Fly &&
      t.MovementZone != yrpp::MovementZone::Water &&
      t.MovementZone != yrpp::MovementZone::WaterBeach &&
      t.SpeedType != SpeedType::Winged && t.SpeedType != SpeedType::Float &&
      t.SpeedType != SpeedType::FloatBeach;
  const bool special = t.IsTrain || t.ResourceGatherer || t.Harvester ||
      t.Weeder || t.Spawned || t.Spawns || t.DeploysInto;
  return clearing::CivilianVehicle({Text(t.Name), t.TechLevel, t.Cost,
      t.Insignificant, ground, Armed(t), special, Explosive(t)});
}

const OverlayTypeClass* Overlay(const CellClass& cell) {
  const auto types = Live(*OverlayTypeClass::Array);
  const int i = cell.OverlayTypeIndex;
  return i >= 0 && i < std::ssize(types) ? types[i] : nullptr;
}

bool Eligible(const OverlayTypeClass& t) {
  return t.Wall && !t.Immune && !t.Explodes && !t.ChainReaction &&
         !t.Crate && !t.Tiberium && !t.IsRubble && !t.IsARock && !t.IsVeins &&
         !t.IsVeinholeMonster && clearing::WallType(Text(t.Name), true) &&
         (!t.CellAnim || !clearing::UnsafeEffect(t.CellAnim, Live(*yrpp::AnimTypeClass::Array)));
}

bool SafeWall(const CellClass& c, int overlay, const HouseClass* player) {
  return c.OverlayTypeIndex == overlay && !c.AttachedTag && !c.Rubble &&
         !c.ContainsBridge() && !c.ContainsBridgeEx() &&
         clearing::WallOwner(c.WallOwnerIndex, player, Live(*HouseClass::Array)) &&
         !c.GetBuilding() && !c.GetUnit(false) && !c.GetInfantry(false);
}

Position WallPos(const CellClass& c) {
  const auto center = CellClass::Cell2Coord(c.MapCoords);
  return {center.X, center.Y};
}

void RefreshWalls(clearing::WallIndex& walls) {
  const auto* map = yrpp::MapClass::Instance.get();
  const auto types = Live(*OverlayTypeClass::Array);
  if (!map || !map->Cells.IsInitialized || !map->Cells.Items ||
      map->Cells.Capacity <= 0 || types.empty()) {
    walls = {};
    return;
  }
  const int count = std::min(map->Cells.Capacity, int(yrpp::MapClass::MaxCells));
  walls.Refresh(count, [&](int key) {
    const auto* c = map->Cells.Items[key];
    if (!c) return false;
    const int i = c->OverlayTypeIndex;
    return i >= 0 && i < std::ssize(types) && types[i] && types[i]->Wall &&
           c->MapCoords.X == key % 512 && c->MapCoords.Y == key / 512;
  });
}

struct Entry {
  ObjectClass* object;
  yrpp::Armor armor;
  bool (*safe)(const ObjectClass&, const HouseClass*);
  CellClass* cell = nullptr;
  int overlay = -1;

  yrpp::AbstractClass* Target() const {
    if (cell) return cell;
    return object;
  }
  int Health() const {
    return cell ? clearing::WallHealth(cell->OverlayData) : object->Health;
  }

  template <class Object>
  static Entry For(Object& o) {
    return {&o, o.Type->Armor, [](const ObjectClass& obj, const HouseClass* p) {
      return Safe(static_cast<const Object&>(obj), p);
    }};
  }

  bool SafeNow(const HouseClass* player) const {
    return cell ? SafeWall(*cell, overlay, player) : safe(*object, player);
  }
};

struct Scene {
  std::vector<Entry> entries;
  std::vector<clearing::Candidate> candidates;
  absl::flat_hash_map<TargetKey, ObjectClass*> tracked;
  absl::flat_hash_set<TargetKey> allowed;
  absl::flat_hash_set<TargetKey> requested;
  absl::flat_hash_map<const OverlayTypeClass*, bool> wall_types;

  const OverlayTypeClass* Wall(const CellClass& c, int overlay, const HouseClass* p) {
    const auto* t = Overlay(c);
    if (!t || !t->Wall) return nullptr;
    auto [it, fresh] = wall_types.try_emplace(t, false);
    if (fresh) it->second = Eligible(*t);
    return it->second && SafeWall(c, overlay, p) ? t : nullptr;
  }

  void ReadWalls(const clearing::WallIndex& walls, const HouseClass* player) {
    walls.Each([&](int key) {
      auto* cell = Lookup({key % 512, key / 512});
      if (!cell) return;
      const int overlay = cell->OverlayTypeIndex;
      const auto* t = Wall(*cell, overlay, player);
      if (!t) return;
      const auto id = clearing::WallKey(key, overlay);
      entries.push_back({nullptr, t->Armor, nullptr, cell, overlay});
      candidates.push_back({id, WallPos(*cell), requested.contains(id)});
    });
  }

  template <class Object, class Type>
  void Read(HouseClass* player, bool search) {
    const auto types = Valid<Type>();
    absl::flat_hash_map<const Type*, bool> eligible;
    for (auto* o : Live(*Object::Array)) {
      if (!o || !o->UniqueID) continue;
      const bool known = requested.contains(o->UniqueID);
      if (known) tracked.emplace(o->UniqueID, o);
      if ((!known && !search) || !o->Type || !types.contains(o->Type) ||
          !Present(*o) || o->Type->Immune) continue;
      auto [it, fresh] = eligible.try_emplace(o->Type, false);
      if (fresh) it->second = Eligible(*o->Type);
      if (!it->second) continue;
      if constexpr (std::is_same_v<Object, yrpp::BuildingClass>) {
        if (o->Occupants.Count != 0 || o->Owner == player) continue;
      }
      if (known || std::is_same_v<Object, yrpp::UnitClass>) {
        if (!Safe(*o, player)) continue;
        if (known) allowed.insert(o->UniqueID);
      }
      if (!search) continue;
      entries.push_back(Entry::For(*o));
      candidates.push_back({o->UniqueID, Pos(*o), known});
    }
  }
};

struct Abilities {
  const decltype(Valid<yrpp::TechnoTypeClass>()) types = Valid<yrpp::TechnoTypeClass>();
  const decltype(Valid<yrpp::WeaponTypeClass>()) weapons = Valid<yrpp::WeaponTypeClass>();
  const decltype(Valid<yrpp::BulletTypeClass>()) shots = Valid<yrpp::BulletTypeClass>();
  const decltype(Valid<yrpp::WarheadTypeClass>()) effects = Valid<yrpp::WarheadTypeClass>();

  const yrpp::WeaponTypeClass* Slot(const FootClass& u, int i) const {
    if (i < 0 || i >= yrpp::TechnoTypeClass::MaxWeapons) return nullptr;
    const auto* slot = u.GetWeapon(i);
    const auto* w = slot ? slot->WeaponType : nullptr;
    if (!w || !weapons.contains(w) || w->NeverUse || w->Camera || w->Damage <= 0 ||
        !w->Projectile || !shots.contains(w->Projectile) || !w->Projectile->AG ||
        !w->Warhead || !effects.contains(w->Warhead) || w->Warhead->MindControl ||
        w->Warhead->IsLocomotor || w->Warhead->Parasite) return nullptr;
    return w;
  }

  int Range(const FootClass& u, bool* walls = nullptr) const {
    const auto* t = u.GetTechnoType();
    if (!t || !types.contains(t)) return 0;
    int result = 0;
    const int count = std::clamp(t->WeaponCount, 2, int(t->MaxWeapons));
    for (int i = 0; i < count; ++i) {
      const auto* w = Slot(u, i);
      if (!w) continue;
      result = std::max(result, u.GetWeaponRange(i));
      const auto* wh = w->Warhead;
      if (walls && (wh->Wall || wh->WallAbsoluteDestroyer || wh->Wood)) *walls = true;
    }
    return result;
  }

  bool Accept(const FootClass& u, const Entry& e) const {
    if (!e.SafeNow(u.Owner)) return false;
    auto* target = e.Target();
    const int index = u.SelectWeapon(target);
    const auto* w = Slot(u, index);
    if (!w) return false;
    if (e.cell && !clearing::BreaksWall(w->Warhead->Wall, w->Warhead->WallAbsoluteDestroyer,
                                        w->Warhead->Wood, e.armor == yrpp::Armor::Wood))
      return false;
    if ((!e.cell || !w->Warhead->WallAbsoluteDestroyer) &&
        yrpp::MapClass::GetTotalDamage(w->Damage, w->Warhead, e.armor, 0) <= 0)
      return false;
    if ((u.IsImmobilized || u.GetTechnoType()->Speed <= 0) &&
        !u.IsCloseEnough(target, index)) return false;
    using F = yrpp::FireError;
    switch (u.GetFireErrorWithoutRange(target, index)) {
      case F::OK: case F::REARM: case F::ROTATING: case F::FACING:
      case F::CLOAKED: case F::RANGE: return true;
      default: return false;
    }
  }
};

bool Room() {
  const auto& q = EventClass::OutList.get();
  return q.Count >= 0 && q.Count < 128 && q.Tail >= 0 && q.Tail < 128;
}

bool Send(FootClass* u, HouseClass* p, const Entry* target) {
  if (!Room() || !LiveSource(u, p) || p != HouseClass::CurrentPlayer.get())
    return false;
  const TargetClass source(u);
  if (!target) {
    const volatile int rtti = source.m_RTTI;
    const EventClass stop(p->ArrayIndex, EventType::IDLE, source.m_ID, rtti);
    return EventClass::AddEvent(stop);
  }
  const TargetClass to(target->Target());
  const bool cell = to.m_RTTI == static_cast<int>(yrpp::AbstractType::Cell);
  if (!to.m_ID || cell != (target->cell != nullptr)) return false;
  EventClass event(p->ArrayIndex, source, Mission::Attack, to,
                   TargetClass{}, TargetClass{});
  event.IsExecuted = false;
  event.Data.MegaMission._gap_ = 0;
  return event.Type == EventType::MEGAMISSION &&
      event.Data.MegaMission.Target.m_ID == to.m_ID &&
      event.Data.MegaMission.Target.m_RTTI == to.m_RTTI &&
      EventClass::AddEvent(event);
}

}

void AutoClear::Reset() {
  group_ = {};
  walls_ = {};
  outgoing_ = {};
  frame_ = -1;
  stopping_ = false;
}

void AutoClear::ObserveOrders(bool baseline) {
  const auto& q = EventClass::OutList.get();
  if (q.Tail < 0 || q.Tail >= 128) { Reset(); return; }
  outgoing_.Read(q.Tail, q.Timings, baseline, [&](int i) {
    const auto& e = q.List[i];
    switch (e.Type) {
      case EventType::MEGAMISSION:
        group_.TakeOver(e.Data.MegaMission.Whom.m_ID);
        break;
      case EventType::MEGAMISSION_F:
        group_.TakeOver(e.Data.MegaMission_F.Whom.m_ID);
        break;
      case EventType::IDLE: case EventType::SCATTER: case EventType::DEPLOY:
      case EventType::DETONATE:
        group_.TakeOver(e.Data.Target.Whom.m_ID);
        break;
      default: break;
    }
  });
}

uint32_t AutoClear::Toggle(bool enabled, uint32_t epoch, uint32_t owner) {
  if (!enabled) {
    stopping_ = true;
    return Update(epoch, owner);
  }
  if (!stopping_ && !group_.units.empty() && group_.Matches(epoch, owner))
    return static_cast<uint32_t>(group_.units.size());
  Reset();
  auto* p = Player(owner);
  if (!epoch || !p) return 0;
  const auto selected = Live(ObjectClass::CurrentObjects.get());
  if (selected.empty()) return 0;
  const absl::flat_hash_set<const ObjectClass*> wanted(selected.begin(), selected.end());
  const Abilities abilities;
  group_.epoch = epoch;
  group_.owner = owner;
  for (auto* t : Live(*TechnoClass::Array)) {
    if (!LiveSource(t, p) || !wanted.contains(t) || !t->IsSelected) continue;
    auto* u = static_cast<FootClass*>(t);
    if (!Ready(*u) || abilities.Range(*u) <= 0) continue;
    group_.units[u->UniqueID].event_id = TargetClass(u).m_ID;
  }
  ObserveOrders(true);
  return static_cast<uint32_t>(group_.units.size());
}

uint32_t AutoClear::Update(uint32_t epoch, uint32_t owner) {
  if (!group_.units.empty()) Tick(epoch, owner, stopping_);
  if (stopping_) {
    std::erase_if(group_.units, [](const auto& m) { return !m.second.target; });
    if (group_.units.empty()) Reset();
    return 0;
  }
  return static_cast<uint32_t>(group_.units.size());
}

void AutoClear::Tick(uint32_t epoch, uint32_t owner, bool stop) {
  auto* p = Player(owner);
  const int now = yrpp::Unsorted::CurrentFrame;
  if (!p || !group_.Matches(epoch, owner) || now < frame_) {
    Reset();
    return;
  }
  ObserveOrders(false);
  if (group_.units.empty() || (!stop && frame_ == now)) return;
  frame_ = now;
  const auto* d = yrpp::DisplayClass::Instance.get();
  const bool search_allowed = !stop && d && !d->PlanningMode;
  absl::flat_hash_map<uint32_t, FootClass*> sources;
  for (auto* o : Live(*TechnoClass::Array)) {
    if (LiveSource(o, p) && group_.units.contains(o->UniqueID))
      sources.emplace(o->UniqueID, static_cast<FootClass*>(o));
  }
  std::erase_if(group_.units, [&](const auto& m) { return !sources.contains(m.first); });
  Scene scene;
  bool search = false, track_objects = false;
  for (const auto& [id, job] : group_.units) {
    if (job.target) {
      scene.requested.insert(job.target);
      track_objects |= !clearing::IsCellWall(job.target);
    } else if (search_allowed && now >= job.next_scan &&
             Ready(*sources.at(id)) && Idle(*sources.at(id))) search = true;
  }
  if (search_allowed) RefreshWalls(walls_);
  if (scene.requested.empty() && !search) return;
  if (search || track_objects) {
    scene.Read<yrpp::TerrainClass, yrpp::TerrainTypeClass>(p, search);
    scene.Read<yrpp::BuildingClass, yrpp::BuildingTypeClass>(p, search);
    scene.Read<yrpp::UnitClass, yrpp::UnitTypeClass>(p, search);
  }
  const size_t object_count = scene.candidates.size();
  bool walls_read = false;
  std::optional<Abilities> abilities;
  for (auto& [id, job] : group_.units) {
    auto* u = sources.at(id);
    if (!Ready(*u)) {
      if (stop) job.Release(now, false);
      continue;
    }
    if (job.target) {
      CellClass* cell = nullptr;
      ObjectClass* object = nullptr;
      bool allowed = false;
      if (clearing::IsCellWall(job.target)) {
        const int key = clearing::WallCell(job.target);
        cell = Lookup({key % 512, key / 512});
        allowed = cell && scene.Wall(*cell, clearing::WallOverlay(job.target), p);
      } else {
        const auto it = scene.tracked.find(job.target);
        if (it != scene.tracked.end()) object = it->second;
        allowed = scene.allowed.contains(job.target);
      }
      if (!cell && !object) {
        job.Release(now, false);
        continue;
      }
      const bool ours = cell ? u->Target == cell : u->Target == object;
      if (ours) job.accepted = true;
      const bool pending = !job.accepted && now - job.sent < 45 && !u->Target;
      if (stop || !allowed) {
        if ((ours || pending) && !Send(u, p, nullptr)) continue;
        job.Release(now, false);
        continue;
      }
      if (ours) {
        const int hp = cell ? clearing::WallHealth(cell->OverlayData) : object->Health;
        const auto position = cell ? WallPos(*cell) : Pos(*object);
        if (job.Stalled(now, hp, Pos(*u).Distance2(position)) &&
            Send(u, p, nullptr)) job.Release(now, true);
        continue;
      }
      if (!pending) job.Release(now, true);
      continue;
    }
    if (!search || now < job.next_scan || !Idle(*u) || !Room()) continue;
    if (!abilities) abilities.emplace();
    bool can_breach = false;
    const int range = abilities->Range(*u, &can_breach);
    if (range <= 0) { job.next_scan = now + 15; continue; }
    if (can_breach && !walls_read) {
      scene.ReadWalls(walls_, p);
      walls_read = true;
    }
    const Position here = Pos(*u);
    const auto candidates = std::span(scene.candidates);
    const auto pick = clearing::Choose(job, now, here, range,
        can_breach ? candidates : candidates.first(object_count),
        [&](size_t i) { return abilities->Accept(*u, scene.entries[i]); });
    if (!pick) { job.next_scan = now + 15; continue; }
    const auto& e = scene.entries[*pick];
    auto& choice = scene.candidates[*pick];
    const bool safe = e.cell
        ? scene.Wall(*e.cell, clearing::WallOverlay(choice.id), p) != nullptr
        : e.object->UniqueID == choice.id && e.SafeNow(p);
    if (safe && Send(u, p, &e)) {
      job.Start(choice.id, now, e.Health(), here.Distance2(choice.position));
      choice.assigned = true;
    }
  }
  ObserveOrders(true);
}
}
