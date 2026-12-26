#include "backend/features/weapon_modes.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <unordered_map>
#include <unordered_set>

#include "backend/features/inspection_text.h"
#include "backend/features/live_inspection.h"
#include "backend/features/native_move.h"
#include "backend/features/tech_catalog.h"
#include "backend/features/weapon_plan.h"
#include "backend/features/weapon_selector.h"
#include "backend/preferences.h"
#include "protocol/inspection.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "BuildingTypeClass.h"
#include "BulletTypeClass.h"
#include "InfantryTypeClass.h"
#include "SessionClass.h"
#include "UnitTypeClass.h"
#include "Unsorted.h"
#include "WarheadTypeClass.h"
#include "WeaponTypeClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features::weapon {
namespace {
using namespace yrpp;
using movement::Live;

bool Computer(const HouseClass* house) {
  return house && std::ranges::contains(Live(*HouseClass::Array), house) &&
         house->UniqueID && !house->IsHumanPlayer && !house->IsInPlayerControl &&
         !house->IsObserver() && !house->Defeated && !house->IsGameOver &&
         !house->IsResigner && !house->LostConnection && house->Type &&
         std::ranges::contains(Live(*HouseTypeClass::Array), house->Type) && !house->IsNeutral();
}

HouseClass* Player(uint32_t original, Control control) {
  if (!original || !Game::IsActive || !SessionClass::IsSingleplayer()) return nullptr;
  auto* p = HouseClass::CurrentPlayer.get();
  if (control.takeover)
    return control.session && Computer(p) && p->UniqueID == control.takeover ? p : nullptr;
  return p && std::ranges::contains(Live(*HouseClass::Array), p) && p->UniqueID == original &&
         p->IsControlledByCurrentPlayer() && !p->IsObserver() && !p->Defeated ? p : nullptr;
}

Scope Permission(Control control, uint32_t original, const HouseClass* player,
                 const HouseClass* owner) {
  if (!player || !owner) return Scope::ReadOnly;
  const bool ai = owner != player || control.takeover;
  if (ai && !Computer(owner)) return Scope::ReadOnly;
  return control.Access(original, player->UniqueID, owner->UniqueID, ai);
}

bool Available(const TechnoClass& u) {
  return u.IsAlive && u.Health > 0 && u.IsOnMap && !u.InLimbo && !u.Transporter &&
         !u.IsSinking && !u.IsCrashing && !u.BeingWarpedOut && !u.WarpingOut;
}

struct Catalog {
  LiveIndex<TechnoTypeClass> types;
  LiveIndex<WeaponTypeClass> weapons;
  LiveIndex<WarheadTypeClass> effects;
  LiveIndex<BulletTypeClass> shots;

  void RefreshWeapons() {
    weapons.Refresh(Live(*WeaponTypeClass::Array));
    effects.Refresh(Live(*WarheadTypeClass::Array));
    shots.Refresh(Live(*BulletTypeClass::Array));
  }

  const WeaponTypeClass* At(const TechnoClass& u, int slot) const {
    const auto* mount = u.GetWeapon(slot);
    const auto* w = mount ? mount->WeaponType : nullptr;
    return w && weapons.contains(w) ? w : nullptr;
  }

  Gun Read(const WeaponTypeClass* w) const {
    if (!w || !w->Projectile || !shots.contains(w->Projectile) || !w->Warhead ||
        !effects.contains(w->Warhead) || w->NeverUse || w->Spawner || w->LimboLaunch ||
        w->FireOnce || w->Camera || w->Suicide || w->AreaFire || w->DrainWeapon ||
        w->Charges || w->DisguiseFireOnly || w->SabotageCursor || w->IsMagBeam ||
        w->MigAttackCursor || w->InfiniteMindControl) return {};
    const auto* wh = w->Warhead;
    if (wh->Temporal || wh->MindControl || wh->IvanBomb || wh->IsLocomotor ||
        wh->Parasite || wh->MakesDisguise || wh->BombDisarm || wh->Airstrike ||
        wh->Psychedelic || wh->CausesDelayKill || wh->NukeMaker) return {};
    return {w->Damage, w->ROF, w->Burst, w->Range, w->MinimumRange,
            reinterpret_cast<uintptr_t>(wh), w->Projectile->AG, w->Projectile->AA};
  }
};

std::string Name(const WeaponTypeClass* w) {
  return w ? InspectionText(w->ID, std::size(w->ID)) : std::string{};
}

std::string Pair(const WeaponTypeClass* a, const WeaponTypeClass* b) {
  if (!a || a == b) return Name(b);
  return b ? Name(a) + " / " + Name(b) : Name(a);
}

struct Profile {
  Kind kind{};
  Stages stages{};
  std::array<const WeaponTypeClass*, 2> guns{};
  bool elite = false;
  int options = 0;

  bool Allows(int mode) const { return mode >= 0 && mode < options; }
};

std::optional<Kind> ClassOf(const TechnoClass& u, const TechnoTypeClass& t) {
  if (t.Gunner || t.DeployFire || t.IsChargeTurret || t.Spawned || u.Spawned ||
      t.ResourceGatherer || t.IsTrain) return {};
  const auto kind = u.WhatAmI(), type = t.WhatAmI();
  if (kind == AbstractType::Unit && type == AbstractType::UnitType &&
      !static_cast<const UnitTypeClass&>(t).DeployToFire) return Kind::Vehicle;
  if (kind == AbstractType::Infantry && type == AbstractType::InfantryType) {
    const auto& soldier = static_cast<const InfantryTypeClass&>(t);
    if (!soldier.C4 && !soldier.Engineer) return Kind::Infantry;
  }
  if (kind == AbstractType::Aircraft && type == AbstractType::AircraftType)
    return Kind::Aircraft;
  if (kind == AbstractType::Building && type == AbstractType::BuildingType &&
      !static_cast<const BuildingTypeClass&>(t).Overpowerable) return Kind::Building;
  return {};
}

Profile Inspect(const Catalog& catalog, const TechnoClass& u, const TechnoTypeClass& t,
                UnitInfo* info = nullptr) {
  Profile profile;
  profile.elite = u.Veterancy.IsElite();
  const auto kind = ClassOf(u, t);
  if (kind) profile.kind = *kind;
  if (t.Gunner) {
    if (info) {
      const int slot = u.CurrentWeaponNumber == -1 ? 0 : u.CurrentWeaponNumber;
      const auto* w = slot >= 0 && slot < t.WeaponCount ? catalog.At(u, slot) : nullptr;
      info->weapon = w ? "乘员决定武器 · " + Name(w) : "乘员决定武器";
    }
    return profile;
  }
  if (t.IsGattling) {
    const int n = t.WeaponStages;
    if (n < 2 || n > 6 || t.WeaponCount < 2*n) {
      if (info) info->weapon = "自动分档";
      return profile;
    }
    auto& stages = profile.stages;
    stages.count = n;
    std::array<Gun, 12> slots{};
    std::array<const WeaponTypeClass*, 12> weapons{};
    for (int i = 0; i < n; ++i) {
      stages.limit[i] = profile.elite ? t.EliteStage[i] : t.WeaponStage[i];
      for (const int index : {2*i, 2*i+1}) {
        weapons[index] = catalog.At(u, index);
        slots[index] = catalog.Read(weapons[index]);
      }
    }
    const bool can_set = kind && stages.Continuous(slots, t.RateUp, t.RateDown);
    if (can_set) profile.options = n + 1;
    if (info) {
      const int current = std::clamp(u.CurrentGattlingStage, 0, n-1);
      info->weapon = std::format("{} · {}", StageName(current+1),
          Pair(weapons[current*2], weapons[current*2+1]));
      if (!can_set) info->weapon = "自动分档 · " + info->weapon;
      else {
        info->weapon_options.emplace_back("自动");
        for (int i = 0; i < n; ++i) {
          info->weapon_options.push_back(Option(i+1, n, slots[2*i].rof, slots[2*i+1].rof));
        }
      }
    }
    return profile;
  }
  const auto* a = catalog.At(u, 0);
  const auto* b = catalog.At(u, 1);
  profile.guns = {a,b};
  const bool choose = kind && a != b && Overlap(catalog.Read(a), catalog.Read(b));
  if (choose) profile.options = 4;
  if (info) {
    info->weapon = Pair(a, b);
    if (info->weapon.empty()) info->weapon = "无可用武器";
    else if (!choose) info->weapon = "自动 · " + info->weapon;
    else info->weapon_options = {"自动", "主武器优先 · " + Name(a),
                                 "副武器优先 · " + Name(b), "智能选择"};
  }
  return profile;
}

std::string_view TypeKey(const TechnoTypeClass& type) {
  const auto* end = static_cast<const char*>(std::memchr(type.ID, 0, sizeof(type.ID)));
  return end ? std::string_view(type.ID, end - type.ID) : std::string_view{};
}

struct Identity {
  const TechnoClass* unit;
  const TechnoTypeClass* type;
  uint32_t type_id;
  const HouseClass* owner;
  uint32_t owner_id;
  bool operator==(const Identity&) const = default;
};

struct Choice {
  Identity identity;
  Profile profile;
  int mode;
  int requested;
  bool seen = false;
};

Attack Score(const TechnoClass& source, TechnoClass& target, const Choice& choice, int slot) {
  const auto* w = choice.profile.guns[slot];
  const auto* equipped = source.GetWeapon(slot);
  if (!w || !equipped || equipped->WeaponType != w ||
      !(target.InAir ? w->Projectile->AA : w->Projectile->AG) ||
      !source.IsCloseEnough(&target, slot)) return {};
  const auto error = source.GetFireError(&target, slot, false);
  if (error != FireError::OK && error != FireError::REARM &&
      error != FireError::ROTATING && error != FireError::FACING) return {};
  const auto* victim = target.GetTechnoType();
  if (!victim) return {};
  const int damage = MapClass::GetTotalDamage(w->Damage, w->Warhead, victim->Armor, 0);
  const int burst = choice.identity.type->Ammo > 0 ? std::min(w->Burst, source.Ammo) : w->Burst;
  return {damage, burst, w->ROF};
}

}

struct Modes::Impl {
  Impl(hook::MemoryAPI& memory, Preferences& saved) : preferences(saved), selector(memory) {}

  struct Policy {
    uint32_t type_id;
    int mode;
  };

  Preferences& preferences;
  std::unordered_map<const TechnoTypeClass*, Policy> policies;
  Catalog catalog;
  int frame = -1;
  uint32_t epoch = 0, original = 0;
  Control control;
  const HouseClass* active = nullptr;
  std::optional<std::unordered_set<uint32_t>> cycling;
  std::unordered_map<uint32_t, Identity> offered;
  std::unordered_map<uint32_t, Choice> choices;
  Selector selector;

  void ReleaseUnused() {
    for (const Kind k : {Kind::Vehicle, Kind::Infantry, Kind::Aircraft, Kind::Building}) {
      if (std::ranges::none_of(choices, [&](const auto& entry) {
            const auto& p = entry.second.profile;
            return entry.second.mode && !p.stages.count && p.kind == k;
          })) selector.Disable(k);
    }
  }

  int Desired(const TechnoTypeClass& type, bool dual) {
    const auto found = policies.find(&type);
    if (found != policies.end() && found->second.type_id == type.UniqueID)
      return found->second.mode;
    const auto key = TypeKey(type);
    int mode = 0;
    if (!key.empty() && (type.IsGattling || dual)) {
      const int fallback = type.IsGattling ? type.WeaponStages : 0;
      mode = preferences.Weapon(key, type.IsGattling, fallback);
      if (mode > 0 && type.IsGattling) {
        if (!cycling) cycling = ReadCyclingWeapons();
        if (cycling->contains(type.UniqueID)) mode = 0;
      }
    }
    policies.insert_or_assign(&type, Policy{type.UniqueID, mode});
    return mode;
  }

  static int Select(void* context, const TechnoClass* unit, AbstractClass* target,
                    int native) noexcept {
    const auto& self = *static_cast<const Impl*>(context);
    const auto it = self.choices.find(unit->UniqueID);
    if (it == self.choices.end() || !target || native < 0 || native > 1 ||
        (target->AbstractFlags & AbstractFlags::Techno) == AbstractFlags::None) return native;
    const auto& c = it->second;
    if (!c.mode || c.profile.stages.count || unit != c.identity.unit || !Available(*unit) ||
        unit->Owner != c.identity.owner || unit->Owner->UniqueID != c.identity.owner_id ||
        !self.active || HouseClass::CurrentPlayer.get() != self.active ||
        (c.identity.owner_id == self.original ? unit->Owner != self.active : !Computer(unit->Owner)) ||
        unit->GetTechnoType() != c.identity.type ||
        c.identity.type->UniqueID != c.identity.type_id ||
        unit->Veterancy.IsElite() != c.profile.elite || unit->Deactivated) return native;
    auto* enemy = static_cast<TechnoClass*>(target);
    if (!Available(*enemy) || !enemy->Owner || enemy->Owner == unit->Owner ||
        unit->Owner->IsAlliedWith(enemy->Owner) || enemy->Owner->IsNeutral()) return native;
    if (native+1 == c.mode) return native;
    const auto a = c.mode == 2 ? Attack{} : Score(*unit, *enemy, c, 0);
    const auto b = c.mode == 1 ? Attack{} : Score(*unit, *enemy, c, 1);
    return Prefer(native, c.mode, a, b);
  }
};

Modes::Modes(hook::MemoryAPI& memory, Preferences& preferences)
    : impl_(std::make_unique<Impl>(memory, preferences)) {}
Modes::~Modes() = default;

void Modes::Reset() {
  impl_->offered.clear();
  impl_->cycling.reset();
  impl_->policies.clear();
  impl_->catalog = {};
  impl_->frame = -1;
  impl_->choices.clear();
  impl_->epoch = impl_->original = 0;
  impl_->active = nullptr;
  impl_->ReleaseUnused();
}

void Modes::ObserveControl(uint32_t session, uint32_t takeover, bool proxy) {
  auto& s = *impl_;
  const Control next{session, takeover, proxy};
  if (next == s.control) return;
  if (s.control.session != session) Reset();
  if (s.control.takeover != takeover) s.active = nullptr;
  s.frame = -1;
  s.offered.clear();
  s.control = next;
}

void Modes::Describe(SelectionSnapshot& snapshot, uint32_t epoch, uint32_t original,
                     std::span<const SelectionRef> refs) {
  auto& s = *impl_;
  s.offered.clear();
  for (auto& info : snapshot.units) {
    info.weapon.clear();
    info.weapon_options.clear();
    info.weapon_mode = 0;
    info.weapon_temporary = false;
  }
  if (!epoch || refs.empty() || refs.size() != snapshot.units.size() || !Game::IsActive) return;
  Sync(epoch, original, refs);
  const auto* player = s.active;
  const auto& catalog = s.catalog;
  for (size_t i = 0; i < refs.size(); ++i) {
    auto& info = snapshot.units[i];
    const auto [u, type, target] = refs[i];
    if (!u || !u->IsSelected || u->UniqueID != info.uid || !Available(*u) ||
        !catalog.types.contains(type) || u->GetTechnoType() != type) continue;
    const auto profile = Inspect(catalog, *u, *type, &info);
    if (!profile.options) continue;
    const auto scope = Permission(s.control, original, player, u->Owner);
    if (scope == Scope::ReadOnly || !info.uid || TypeKey(*type).empty()) {
      info.weapon_options.clear();
      info.weapon = (player && !s.control.proxy && Computer(u->Owner)
                         ? "只读 · 开启 Proxy 或接管后可选 · " : "只读 · ") + info.weapon;
      continue;
    }
    const Identity id{u, type, type->UniqueID, u->Owner, u->Owner->UniqueID};
    if (profile.stages.count) {
      if (!s.cycling) s.cycling = ReadCyclingWeapons();
      if (s.cycling->contains(type->UniqueID)) {
        info.weapon_options.clear();
        info.weapon = "自动循环 · " + info.weapon;
        continue;
      }
    } else if (target && u->Target == target) {
      const int slot = u->SelectWeapon(u->Target);
      if (slot == 0 || slot == 1)
        info.weapon = (slot ? "副武器 · " : "主武器 · ") + Name(profile.guns[slot]);
    }
    info.weapon_temporary = scope == Scope::Unit;
    s.offered.emplace(info.uid, id);
    const auto active = s.choices.find(info.uid);
    if (active != s.choices.end() && active->second.identity == id &&
        profile.Allows(active->second.mode)) info.weapon_mode = active->second.mode;
  }
}

bool Modes::Configure(uint32_t epoch, uint32_t original, uint32_t uid, int mode) {
  auto& s = *impl_;
  if (!epoch || epoch != s.epoch || s.original != original || !uid || mode < 0 || mode > 6)
    return false;
  const auto offered = s.offered.find(uid);
  if (offered == s.offered.end()) return false;
  const auto& id = offered->second;
  const auto* player = Player(original, s.control);
  if (!player || player != s.active) return false;
  const auto live = Live(*TechnoClass::Array);
  const auto it = std::ranges::find(live, id.unit);
  if (it == live.end()) return false;
  auto* u = *it;
  if (!u || u->UniqueID != uid || !Available(*u) || !u->IsSelected ||
      u->Owner != id.owner || !std::ranges::contains(Live(ObjectClass::CurrentObjects.get()), u))
    return false;
  const auto scope = Permission(s.control, original, player, u->Owner);
  if (scope == Scope::ReadOnly || u->Owner->UniqueID != id.owner_id) return false;
  const auto* type = u->GetTechnoType();
  auto& catalog = s.catalog;
  catalog.types.Refresh(Live(*TechnoTypeClass::Array));
  if (!type || type != id.type || !catalog.types.contains(type) || type->UniqueID != id.type_id)
    return false;
  catalog.RefreshWeapons();
  const auto profile = Inspect(catalog, *u, *type);
  const auto key = TypeKey(*type);
  if (key.empty() || !profile.Allows(mode)) return false;
  if (profile.stages.count) {
    if (!s.cycling || s.cycling->contains(type->UniqueID)) return false;
  } else if (mode && !s.selector.Enable(profile.kind, &s, Impl::Select)) return false;
  if (scope == Scope::Unit) {
    if (mode) s.choices.insert_or_assign(uid, Choice{id, profile, mode, mode});
    else s.choices.erase(uid);
    s.ReleaseUnused();
  } else {
    s.preferences.SetWeapon(key, type->IsGattling, mode);
    s.policies.clear();
  }
  Update(epoch, original);
  return true;
}

void Modes::Update(uint32_t epoch, uint32_t original) {
  Sync(epoch, original, {});
}

void Modes::Sync(uint32_t epoch, uint32_t original, std::span<const SelectionRef> refs) {
  auto& s = *impl_;
  auto* player = epoch ? Player(original, s.control) : nullptr;
  if (!player || original != s.original || (!s.control.session && epoch != s.epoch)) {
    if (s.epoch || !s.choices.empty()) Reset();
    if (!player && refs.empty()) return;
  }
  auto& catalog = s.catalog;
  catalog.types.Refresh(Live(*TechnoTypeClass::Array));
  bool prepared = !refs.empty();
  if (prepared) catalog.RefreshWeapons();
  if (!player) return;
  const int frame = Unsorted::CurrentFrame;
  const bool same = epoch == s.epoch && player == s.active;
  const bool selected_only = !refs.empty() && same && frame == s.frame && frame > 0;
  if (!same) s.offered.clear();
  s.active = player;
  s.epoch = epoch;
  s.original = original;
  s.frame = frame;
  const bool dual = s.preferences.HasDualWeapons();
  bool changed = false;
  const auto update = [&](TechnoClass* u) {
    if (!u || !u->UniqueID || !u->IsAlive || u->Health <= 0) return false;
    const bool own = u->Owner == player && player->UniqueID == original;
    auto it = s.choices.find(u->UniqueID);
    if (!own && (it == s.choices.end() || it->second.identity.owner_id == original ||
                 it->second.identity.unit != u || it->second.identity.owner != u->Owner ||
                 !Computer(u->Owner))) return false;
    const auto* t = u->GetTechnoType();
    if (!catalog.types.contains(t)) return false;
    const Identity id{u, t, t->UniqueID, u->Owner, u->Owner->UniqueID};
    if (!own && it->second.identity != id) return false;
    const int requested = own ? s.Desired(*t, dual) : it->second.requested;
    if (requested <= 0) return false;
    if (it == s.choices.end() || it->second.identity != id ||
        it->second.requested != requested || it->second.profile.elite != u->Veterancy.IsElite()) {
      if (!Available(*u)) {
        if (!own) it->second.seen = true;
        return !own;
      }
      if (!prepared) {
        catalog.RefreshWeapons();
        prepared = true;
      }
      const auto profile = Inspect(catalog, *u, *t);
      const bool apply = profile.Allows(requested) &&
          (profile.stages.count || s.selector.Enable(profile.kind, &s, Impl::Select));
      it = s.choices.insert_or_assign(u->UniqueID,
          Choice{id, profile, apply ? requested : 0, requested}).first;
      changed = true;
    }
    auto& c = it->second;
    c.seen = true;
    if (c.mode && c.profile.stages.count && Available(*u) && !u->Deactivated)
      c.profile.stages.Apply(*u, c.mode);
    return true;
  };
  if (selected_only) {
    for (const auto& ref : refs) {
      if (!update(ref.unit) && ref.unit && s.choices.erase(ref.unit->UniqueID))
        changed = true;
    }
  } else {
    for (auto& entry : s.choices) entry.second.seen = false;
    for (auto* u : Live(*TechnoClass::Array)) update(u);
    if (std::erase_if(s.choices, [](const auto& item) { return !item.second.seen; }))
      changed = true;
  }
  if (changed) s.ReleaseUnused();
}

}
