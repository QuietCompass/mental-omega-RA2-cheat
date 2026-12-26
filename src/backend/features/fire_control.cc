#include "backend/features/fire_control.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_set>
#include <vector>

#include "backend/features/combat_orders.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
#include "BuildingClass.h"
#include "BulletClass.h"
#include "BulletTypeClass.h"
#include "DisplayClass.h"
#include "HouseTypeClass.h"
#include "RulesClass.h"
#include "UnitClass.h"
#include "WarheadTypeClass.h"
#include "WeaponTypeClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {
namespace {
using namespace yrpp;
using movement::Live;
using clearing::Position;

template <class T>
auto Valid() {
  const auto all = Live(*T::Array);
  return absl::flat_hash_set<const T*>(all.begin(), all.end());
}

HouseClass* Player(uint32_t owner) {
  auto* p = HouseClass::CurrentPlayer.get();
  const auto houses = Live(*HouseClass::Array);
  if (!owner || !Game::IsActive || !p || !std::ranges::contains(houses, p) ||
      p->UniqueID != owner || p->IsObserver() || p->Defeated ||
      p->ArrayIndex < 0 || p->ArrayIndex >= std::ssize(houses) ||
      houses[p->ArrayIndex] != p) return nullptr;
  return p;
}

Position Center(const ObjectClass& object) {
  const auto p = object.GetCenterCoords();
  return {p.X, p.Y};
}

bool Present(const TechnoClass& u) {
  return u.UniqueID && u.IsOnMap && !u.InLimbo && u.IsAlive && u.Health > 0 &&
      !u.IsCrashing && !u.IsSinking && !u.Transporter && !u.BeingWarpedOut && !u.WarpingOut;
}

bool Source(const TechnoClass* u, const HouseClass* player, bool allow_disabled = false) {
  if (!u || u->Owner != player || !Present(*u) || u->InAir || u->Spawned ||
      u->SpawnOwner || (u->Deactivated && !allow_disabled) || u->BunkerLinkedItem || u->SlaveOwner ||
      (u->AbstractFlags & AbstractFlags::Foot) == AbstractFlags::None) return false;
  if (u->WhatAmI() == AbstractType::Infantry) return true;
  if (u->WhatAmI() != AbstractType::Unit) return false;
  const auto* car = static_cast<const UnitClass*>(u);
  return !car->IsHarvesting && !car->Deploying && !car->Undeploying && !car->Unloading;
}

bool VisibleEnemy(const TechnoClass& u, const HouseClass& player) {
  const auto* h = u.Owner;
  if (!h || h == &player || !Present(u) || u.AttachedTag || u.IsIronCurtained() ||
      h->IsNeutral() || h->IsObserver() || h->Defeated ||
      player.IsAlliedWith(h) || h->IsAlliedWith(&player) ||
      u.VisualCharacter(VARIANT_FALSE, nullptr) == VisualType::Hidden) return false;
  const auto p = CellClass::Coord2Cell(u.Location);
  auto* c = movement::Lookup({p.X, p.Y});
  return c && !c->IsShrouded() && !c->IsFogged();
}

bool Structure(const BuildingClass& b, const TechnoTypeClass* type) {
  const auto* t = b.Type;
  if (!t || type != t || t->InvisibleInGame || t->Wall || t->BridgeRepairHut ||
      b.CurrentMission == Mission::Selling) return false;
  const auto p = CellClass::Coord2Cell(b.Location);
  const auto* base = movement::Lookup({p.X, p.Y});
  return base && !base->AttachedTag && base->GetBuilding() == &b;
}

struct Candidate {
  TechnoClass* object;
  Position pos;
  fire::Salvo salvo;
  int threat;
  bool building;
};

struct Shot {
  int damage, range;
  bool in_range, ready, reloading;
};

struct Arsenal {
  const decltype(Valid<TechnoTypeClass>()) types = Valid<TechnoTypeClass>();
  const decltype(Valid<WeaponTypeClass>()) weapons = Valid<WeaponTypeClass>();
  const decltype(Valid<BulletTypeClass>()) projectiles = Valid<BulletTypeClass>();
  const decltype(Valid<WarheadTypeClass>()) effects = Valid<WarheadTypeClass>();

  bool Direct(const WeaponTypeClass* w) const {
    if (!w || !weapons.contains(w) || w->NeverUse || w->Damage <= 0 || w->Range <= 0 ||
        w->Burst < 1 || w->Burst > 4 || w->Camera || w->Suicide || w->Spawner ||
        w->AreaFire || w->LimboLaunch || w->IsSonic || w->IsMagBeam || w->IsRailgun ||
        w->IsRadBeam || w->IsRadEruption || w->RadLevel || w->DrainWeapon ||
        w->AmbientDamage > 0 || w->DistributedWeaponFire) return false;
    const auto* shot = w->Projectile;
    if (!shot || !projectiles.contains(shot) || shot->Cluster > 1 || shot->Airburst ||
        shot->ShrapnelWeapon || shot->Inaccurate || shot->FlakScatter || shot->Dropping ||
        shot->Vertical || shot->Bouncy || shot->Degenerates) return false;
    const auto* wh = w->Warhead;
    return wh && effects.contains(wh) && wh->CellSpread <= 0.5f &&
        !wh->MindControl && !wh->Temporal && !wh->IsLocomotor && !wh->Parasite &&
        !wh->CausesDelayKill && !wh->EMEffect && !wh->IvanBomb && !wh->Airstrike &&
        !wh->Psychedelic && !wh->Poison && !wh->Radiation && !wh->NukeMaker &&
        !wh->MakesDisguise && !wh->BombDisarm;
  }

  const WeaponTypeClass* Slot(const FootClass& u, int index) const {
    if (index < 0 || index >= TechnoTypeClass::MaxWeapons) return nullptr;
    const auto* slot = u.GetWeapon(index);
    return slot && Direct(slot->WeaponType) ? slot->WeaponType : nullptr;
  }

  int Range(const FootClass& u, bool ground) const {
    const auto* t = u.GetTechnoType();
    if (!t || !types.contains(t) || t->ResourceGatherer ||
        t->ConsideredAircraft || t->Spawned || t->IsTrain) return 0;
    if (u.WhatAmI() == AbstractType::Unit) {
      const auto* unit = static_cast<const UnitTypeClass*>(t);
      if (unit->Harvester || unit->Weeder) return 0;
    }
    const int n = std::clamp(t->WeaponCount, 2, int(TechnoTypeClass::MaxWeapons));
    int range = 0;
    for (int i = 0; i < n; ++i) {
      const auto* w = Slot(u, i);
      if (w && (!ground || w->Projectile->AG))
        range = std::max(range, u.GetWeaponRange(i));
    }
    return range;
  }

  int Damage(const WeaponTypeClass& w, const TechnoClass& source,
             const TechnoClass& target, bool flying) const {
    const auto* type = source.GetTechnoType();
    if (!type || !types.contains(type)) return 0;
    const auto* victim = target.GetTechnoType();
    if (!victim || !types.contains(victim)) return 0;
    const int direct = MapClass::GetTotalDamage(w.Damage, w.Warhead, victim->Armor, 0);
    const auto* rules = RulesClass::Instance.get();
    double power = source.FirepowerMultiplier;
    double armor = target.ArmorMultiplier;
    if (rules && source.HasAbility(Ability::Firepower)) power *= rules->VeteranCombat;
    if (rules && target.HasAbility(Ability::Stronger)) armor *= rules->VeteranArmor;
    const int ammo = flying || type->Ammo <= 0 ? -1 : source.Ammo;
    return fire::Damage(direct, power, armor, flying ? 1 : w.Burst, ammo);
  }

  std::optional<Shot> Aim(const FootClass& unit, TechnoClass* target,
                          bool demolition, bool* temporary = nullptr) const {
    const auto* type = unit.GetTechnoType();
    if (!type || !types.contains(type)) return {};
    const int i = unit.SelectWeapon(target);
    const auto* w = Slot(unit, i);
    if (!w || !(target->InAir ? w->Projectile->AA : w->Projectile->AG)) return {};
    const bool close = unit.IsCloseEnough(target, i);
    if (!close && (!demolition || unit.IsImmobilized || type->Speed <= 0))
      return {};
    const auto state = close ? unit.GetFireError(target, i, false)
                             : unit.GetFireErrorWithoutRange(target, i);
    if (state != FireError::OK && state != FireError::REARM &&
        state != FireError::FACING && state != FireError::ROTATING &&
        !(demolition && !close && state == FireError::RANGE)) {
      if (temporary && (state == FireError::AMMO || state == FireError::MOVING ||
                        state == FireError::BUSY || state == FireError::CLOAKED))
        *temporary = true;
      return {};
    }
    if (temporary && type->Ammo > 0 && !unit.Ammo) *temporary = true;
    const int damage = Damage(*w, unit, *target, false);
    if (!damage) return {};
    return Shot{damage, unit.GetWeaponRange(i), close,
                close && state == FireError::OK && !unit.CurrentBurstIndex,
                state == FireError::REARM || unit.CurrentBurstIndex != 0};
  }
};

template <size_t N>
bool Pending(const EventList<N>& q, int house, std::unordered_set<int>& busy) {
  if (q.Count < 0 || q.Count > int(N) || q.Head < 0 || q.Head >= int(N)) return false;
  for (int i = 0; i < q.Count; ++i) {
    const auto& e = q.List[(q.Head + i) % N];
    if (e.HouseIndex != house || e.IsExecuted) continue;
    if (const auto* who = orders::OrderSource(e); who && who->m_ID) busy.insert(who->m_ID);
  }
  return true;
}

bool Send(FootClass* u, HouseClass* p, TechnoClass* target) {
  if (p != HouseClass::CurrentPlayer.get() || !Source(u, p)) return false;
  const TargetClass shooter(u);
  if (!target) return orders::Post(p->ArrayIndex, shooter, nullptr);
  if (!VisibleEnemy(*target, *p)) return false;
  const TargetClass goal(target);
  return goal.m_ID && goal.m_RTTI == int(AbstractType::Abstract) &&
         orders::Post(p->ArrayIndex, shooter, &goal);
}

using LiveUnits = absl::flat_hash_map<const AbstractClass*, TechnoClass*>;

struct Field {
  fire::Buildings buildings;
  std::vector<Candidate> targets;
  std::unordered_map<const AbstractClass*, size_t> index;

  Candidate* Find(const AbstractClass* target) {
    const auto it = index.find(target);
    return it == index.end() ? nullptr : &targets[it->second];
  }

  void Read(HouseClass* player, const Arsenal& guns, const LiveUnits& live,
            bool free_fire, bool demolition) {
    const auto countries = Valid<HouseTypeClass>();
    absl::flat_hash_set<const HouseClass*> enemies;
    for (auto* h : Live(*HouseClass::Array))
      if (h && h != player && h->Type && countries.contains(h->Type) &&
          !h->IsObserver() && !h->IsNeutral() && !h->Defeated &&
          !player->IsAlliedWith(h) && !h->IsAlliedWith(player)) enemies.insert(h);
    if (enemies.empty()) return;
    const auto consider = [&](TechnoClass* t) {
      if (!t || !enemies.contains(t->Owner) || !Present(*t)) return;
      const auto* type = t->GetTechnoType();
      if (!type || !guns.types.contains(type) || type->Immune || type->Invisible ||
          !type->Selectable || !VisibleEnemy(*t, *player)) return;
      const bool building = t->WhatAmI() == AbstractType::Building;
      if (building && !Structure(*static_cast<const BuildingClass*>(t), type)) return;
      const auto pos = Center(*t);
      if (pos.x < 0 || pos.y < 0 || pos.x >= 512 * fire::cell || pos.y >= 512 * fire::cell ||
          !index.emplace(t, targets.size()).second) return;
      const int threat = (t->Target ? 200 : 0) + (t->IsArmed() ? 100 : 0) +
                         std::clamp(type->ThreatPosed, 0, 99);
      if (building && demolition) buildings.Add(pos.x, pos.y, targets.size());
      targets.push_back({t, pos, fire::Salvo(t->Health), threat, building});
    };
    if (free_fire) {
      for (auto* t : Live(*TechnoClass::Array)) consider(t);
    } else {
      for (auto* b : Live(*BuildingClass::Array))
        if (live.contains(b)) consider(b);
    }
    if (targets.empty()) return;
    for (const auto* b : Live(*BulletClass::Array)) {
      if (!b || !b->IsAlive || b->InLimbo || !b->Owner || !live.contains(b->Owner) ||
          b->Owner->Owner != player || !b->Target) continue;
      auto* hit = Find(b->Target);
      const auto* w = b->WeaponType;
      if (!hit || !guns.Direct(w) || b->WH != w->Warhead || b->Type != w->Projectile ||
          b->Type->Inviso || b->Speed <= 0) continue;
      const auto d2 = Position{b->Location.X, b->Location.Y}.Distance2(hit->pos);
      const int64_t reach = int64_t(std::min(1024, b->Speed)) * 30;
      if (d2 > reach * reach) continue;
      if (b->Type->ROT <= 0 && !hit->building &&
          ((hit->object->AbstractFlags & AbstractFlags::Foot) == AbstractFlags::None ||
           static_cast<const FootClass*>(hit->object)->Destination)) continue;
      hit->salvo.Assign(guns.Damage(*w, *b->Owner, *hit->object, true), true);
    }
  }

  fire::Choice Pick(const Arsenal& guns, FootClass& u, int range,
                    const clearing::Job* job, Position origin, int frame,
                    bool reloading = false) const {
    const auto here = Center(u);
    const int64_t reach = int64_t(range) + 4 * fire::cell;
    fire::Choice choice;
    const auto consider = [&](size_t i) {
      const auto& t = targets[i];
      if (!job && (u.Target == t.object || t.salvo.reserved.Covered())) return;
      const auto distance = here.Distance2(t.pos);
      if (distance > reach * reach) return;
      if (job) {
        if (!fire::Local(origin.Distance2(t.pos), distance, range)) return;
        const auto bad = job->retry.find(t.object->UniqueID);
        if (bad != job->retry.end() && choice.CoolingDown(bad->second, frame)) return;
      }
      const auto shot = guns.Aim(u, t.object, job != nullptr, job ? &choice.temporary : nullptr);
      if (!shot || (!job && !reloading && shot->reloading) ||
          (job && !fire::Local(origin.Distance2(t.pos), distance, shot->range))) return;
      choice.Consider({i, t.object->UniqueID, shot->damage, t.threat,
                       shot->in_range, distance}, t.salvo.reserved);
    };
    if (job) buildings.Near(origin.x, origin.y, range, consider);
    else for (size_t i = 0; i < targets.size(); ++i) consider(i);
    return choice;
  }
};

}

bool FireControl::Owns(uint32_t uid, int event_id, uint32_t target) const {
  if (!uid || !event_id || !target) return false;
  const auto it = crew_.find(uid);
  const bool sweeping = it != crew_.end() && it->second.job.event_id == event_id &&
                        it->second.job.target == target;
  const auto assigned = directed_.find(event_id);
  return (sweeping || (assigned != directed_.end() && assigned->second.Matches(uid, target))) &&
         orders::Unchanged(outgoing_, event_id);
}

void FireControl::Reset() {
  crew_.clear();
  commands_.clear();
  directed_.clear();
  outgoing_ = {};
  orders::issued = {};
  epoch_ = owner_ = 0;
  frame_ = scan_ = -1;
  prune_ = 0;
  stop_ = assisting_ = false;
}

void FireControl::Observe(int frame, int house) {
  const auto& q = EventClass::OutList.get();
  std::array<bool, 128> changed{};
  bool any = false;
  outgoing_.Read(q.Tail, q.Timings, false, [&](int slot) {
    any = changed[slot] = true;
  });
  if (!any) return;
  for (int i = 0; i < 128; ++i) {
    const int slot = (q.Tail + i) & 127;
    if (!changed[slot]) continue;
    const auto& e = q.List[slot];
    if (e.HouseIndex != house) continue;
    const auto* who = orders::OrderSource(e);
    if (!who || !who->m_ID) continue;
    commands_[who->m_ID].TakeOver(frame, orders::OrderedTarget(e));
    directed_.erase(who->m_ID);
    std::erase_if(crew_, [&](const auto& item) {
      return item.second.job.event_id == who->m_ID;
    });
  }
}

int FireControl::Toggle(bool enabled, uint32_t epoch, uint32_t owner) {
  if (!enabled) {
    stop_ = true;
    return Update(epoch, owner, false);
  }
  const int frame = Unsorted::CurrentFrame;
  auto* p = Player(owner);
  const auto& q = EventClass::OutList.get();
  if (!epoch || !p || frame <= 0 || q.Tail < 0 || q.Tail >= 128) {
    Reset();
    return 0;
  }
  if (epoch_ != epoch || owner_ != owner || frame < frame_) Reset();
  if (stop_ || !crew_.empty()) return stop_ ? 0 : int(crew_.size());
  epoch_ = epoch;
  owner_ = owner;
  Observe(frame, p->ArrayIndex);
  const auto selected = Live(ObjectClass::CurrentObjects.get());
  if (selected.empty()) return 0;
  const absl::flat_hash_set<const ObjectClass*> wanted(selected.begin(), selected.end());
  const auto plans = Live(*PlanningTokenClass::Array);
  const Arsenal guns;
  for (auto* t : Live(*TechnoClass::Array)) {
    if (!Source(t, p) || !t->IsSelected || !wanted.contains(t)) continue;
    auto* u = static_cast<FootClass*>(t);
    if (!fire::CanEngage(*u, plans, true) || !guns.Range(*u, true)) continue;
    const auto event_id = TargetClass(u).m_ID;
    if (!event_id) continue;
    auto& m = crew_[u->UniqueID];
    m.anchor = Center(*u);
    m.job.event_id = event_id;
    directed_.erase(event_id);
  }
  scan_ = -1;
  return int(crew_.size());
}

int FireControl::Update(uint32_t epoch, uint32_t owner, bool assist) {
  const int frame = Unsorted::CurrentFrame;
  auto* player = Player(owner);
  const auto& q = EventClass::OutList.get();
  if (!epoch || !player || frame <= 0 || q.Tail < 0 || q.Tail >= 128) {
    Reset();
    return 0;
  }
  if (epoch_ != epoch || owner_ != owner || frame < frame_) Reset();
  epoch_ = epoch;
  owner_ = owner;
  Observe(frame, player->ArrayIndex);
  if (!assist && !stop_) assisting_ = false;
  const bool initial = assist && !assisting_;
  frame_ = frame;
  const auto count = [&] { return stop_ ? 0 : int(crew_.size()); };
  const auto* display = DisplayClass::Instance.get();
  if (frame >= prune_) {
    std::erase_if(commands_, [frame](const auto& item) {
      return !item.second.manual && frame >= item.second.until;
    });
  }
  const bool prune = frame >= prune_ && (!commands_.empty() || !directed_.empty());
  if (!stop_ && ((!assist && crew_.empty() && !prune) || !display || display->PlanningMode ||
      display->DraggingRectangle || (scan_ >= 0 && frame - scan_ < 5))) return count();
  const bool due = std::ranges::any_of(crew_, [frame](const auto& item) {
    return frame >= item.second.job.next_scan;
  });
  if (!stop_ && !assist && !prune && !due) return count();
  std::unordered_set<int> busy;
  if (!Pending(q, player->ArrayIndex, busy) ||
      !Pending(EventClass::DoList.get(), player->ArrayIndex, busy)) return count();
  if (!stop_ && assist) assisting_ = true;
  if (assist || !crew_.empty()) scan_ = frame;
  std::unordered_map<uint32_t, FootClass*> sources;
  absl::flat_hash_map<int, FootClass*> owned;
  LiveUnits live;
  std::vector<FootClass*> automatic;
  const auto units = Live(*TechnoClass::Array);
  const bool tracking = prune || stop_ || due || (assist && !directed_.empty());
  if (tracking) live.reserve(units.size());
  for (auto* t : units) {
    if (!t) continue;
    if (tracking) live.emplace(t, t);
    if (prune && t->Owner == player && t->IsAlive && t->Health > 0 &&
        (t->AbstractFlags & AbstractFlags::Foot) != AbstractFlags::None) {
      owned.emplace(TargetClass(t).m_ID, static_cast<FootClass*>(t));
    }
    if (t->Owner != player) continue;
    const bool member = crew_.contains(t->UniqueID);
    if (!Source(t, player, member && !stop_)) continue;
    auto* u = static_cast<FootClass*>(t);
    if (member) sources[u->UniqueID] = u;
    else if (assist && !stop_ && u->Target) automatic.push_back(u);
  }
  std::erase_if(crew_, [&](const auto& item) { return !sources.contains(item.first); });
  const auto plans = Live(*PlanningTokenClass::Array);
  if (prune && !units.empty()) {
    prune_ = frame + 150;
    std::erase_if(commands_, [&](const auto& item) {
      const auto it = owned.find(item.first);
      const auto* u = it == owned.end() ? nullptr : it->second;
      const bool planned = u && (u->Destination || fire::HasOrders(*u, plans));
      const int target = u && live.contains(u->Target) ? TargetClass(u->Target).m_ID : 0;
      return !item.second.Retain(frame, busy.contains(item.first), u != nullptr, planned, target);
    });
    std::erase_if(directed_, [&](const auto& item) {
      if (busy.contains(item.first)) return false;
      const auto it = owned.find(item.first);
      if (it == owned.end()) return true;
      const auto target = live.find(it->second->Target);
      return target == live.end() ||
             !item.second.Matches(it->second->UniqueID, target->second->UniqueID);
    });
  }
  const auto accepting = [frame](const FootClass& u, const clearing::Job& job) {
    return job.target && !job.accepted && frame - job.sent < 45 &&
           u.QueuedMission == Mission::Attack;
  };
  if (stop_) {
    std::erase_if(crew_, [&](const auto& item) {
      const auto& j = item.second.job;
      if (!j.target) return true;
      auto* u = sources.at(item.first);
      if (accepting(*u, j)) return false;
      const auto it = live.find(u->Target);
      const auto action = fire::Cancel(fire::HasOrders(*u, plans), busy.contains(j.event_id),
          it != live.end() && it->second->UniqueID == j.target);
      if (action == fire::Cancellation::Release) return true;
      if (action == fire::Cancellation::Wait || !Send(u, player, nullptr)) return false;
      commands_[j.event_id].TakeOver(frame, 0);
      return true;
    });
    stop_ = !crew_.empty();
    outgoing_.Read(q.Tail, q.Timings, true, [](int) {});
    return 0;
  }
  if (automatic.empty() && (!due || crew_.empty())) return count();
  if (!tracking && !Live(*BulletClass::Array).empty()) {
    live.reserve(units.size());
    for (auto* t : units) if (t) live.emplace(t, t);
  }
  const Arsenal guns;
  Field field;
  field.Read(player, guns, live, !automatic.empty(), due);
  std::vector<uint32_t> idle;
  std::erase_if(crew_, [&](const auto& item) {
    auto* u = sources.at(item.first);
    auto& m = crew_.at(item.first);
    auto& job = m.job;
    if (frame < job.next_scan || busy.contains(job.event_id) || accepting(*u, job)) return false;
    if (u->Deactivated) {
      fire::Choice paused;
      paused.temporary = true;
      job.next_scan = m.standby.NextScan(paused, frame);
      return !job.next_scan;
    }
    if (fire::HasOrders(*u, plans)) return true;
    if (job.target) {
      const auto it = live.find(u->Target);
      if (it != live.end() && it->second->UniqueID == job.target) {
        job.accepted = true;
        m.standby = {};
        const auto d = Center(*u).Distance2(Center(*it->second));
        auto* t = field.Find(u->Target);
        if (!t || !t->building || job.Stalled(frame, it->second->Health, d)) {
          if (Send(u, player, nullptr)) job.Release(frame, true, clearing::RetryPolicy::Once);
        } else if (const auto shot = guns.Aim(*u, t->object, true)) {
          t->salvo.Assign(shot->damage, shot->ready);
        }
        return false;
      }
      if (!job.accepted && frame - job.sent < 45) return false;
      job.Release(frame, !job.accepted, clearing::RetryPolicy::Once);
    }
    if (!fire::CanEngage(*u, plans, true)) return true;
    idle.push_back(u->UniqueID);
    return false;
  });

  std::ranges::sort(idle);
  int posted = 0;
  for (const auto key : idle) {
    if (posted >= 24) break;
    auto& member = crew_.at(key);
    auto* u = sources.at(key);
    const int range = guns.Range(*u, true);
    const auto choice = range ? field.Pick(guns, *u, range, &member.job, member.anchor, frame)
                              : fire::Choice{};
    if (!choice.best) {
      member.job.next_scan = member.standby.NextScan(choice, frame);
      if (!member.job.next_scan) crew_.erase(key);
      continue;
    }
    const auto& shot = *choice.best;
    auto& goal = field.targets[shot.index];
    if (!Send(u, player, goal.object)) break;
    member.standby = {};
    member.job.Start(shot.id, frame, goal.object->Health, shot.distance2);
    goal.salvo.Assign(shot.damage, false);
    ++posted;
  }

  struct Reassign {
    FootClass* source;
    Candidate* target;
    int64_t distance;
    int event_id, range, damage;
    bool ready;
  };
  std::vector<Reassign> ready;
  for (auto* u : automatic) {
    const int id = TargetClass(u).m_ID;
    if (!id || busy.contains(id)) continue;
    auto* t = field.Find(u->Target);
    auto issued = directed_.find(id);
    if (issued != directed_.end()) {
      const auto now = live.find(u->Target);
      if (now == live.end() || !issued->second.Matches(u->UniqueID, now->second->UniqueID) ||
          fire::HasOrders(*u, plans)) {
        directed_.erase(issued);
      } else if (!t || !u->IsCloseEnoughToAttack(t->object)) {
        if (Send(u, player, nullptr)) directed_.erase(issued);
        continue;
      }
    }
    if (!t) continue;
    const int target = TargetClass(t->object).m_ID;
    if (initial && u->CurrentMission == Mission::Attack && !directed_.contains(id) &&
        !commands_.contains(id))
      commands_[id].TakeOver(frame, target);
    if (!fire::CanEngage(*u, plans, false)) continue;
    const int range = guns.Range(*u, false);
    if (!range) continue;
    const auto shot = guns.Aim(*u, t->object, false);
    if (!shot || (!shot->ready && !shot->reloading) || u->CurrentBurstIndex) continue;
    const auto command = commands_.find(id);
    if (u->IsFiring || (command != commands_.end() && command->second.Protected(frame, target))) {
      if (shot->ready) t->salvo.Assign(shot->damage, true);
      continue;
    }
    ready.push_back({u, t, Center(*u).Distance2(t->pos), id, range, shot->damage, shot->ready});
  }
  std::ranges::sort(ready, [](const auto& a, const auto& b) {
    if (a.ready != b.ready) return a.ready;
    return std::tie(a.distance, a.event_id) < std::tie(b.distance, b.event_id);
  });
  for (const auto& r : ready) {
    if (posted >= 24) break;
    if (r.target->salvo.Keep(r.damage, r.ready)) continue;
    const auto choice = field.Pick(guns, *r.source, r.range, nullptr, {}, frame, !r.ready).best;
    if (!choice) continue;
    auto& goal = field.targets[choice->index];
    if (!Send(r.source, player, goal.object)) break;
    goal.salvo.Assign(choice->damage, false);
    directed_[r.event_id] = {r.source->UniqueID, choice->id};
    commands_[r.event_id] = {0, frame + 30};
    ++posted;
  }
  outgoing_.Read(q.Tail, q.Timings, true, [](int) {});
  return count();
}

}
