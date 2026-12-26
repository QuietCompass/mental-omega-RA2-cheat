#include "backend/features/battle_warning.h"

#include <array>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <format>
#include <optional>
#include <unordered_map>

#include "backend/features/ballistics.h"
#include "backend/features/cell_index.h"
#include "backend/features/native_move.h"
#include "backend/features/warning_plan.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
#include "AircraftClass.h"
#include "AircraftTypeClass.h"
#include "AnimClass.h"
#include "AnimTypeClass.h"
#include "BulletClass.h"
#include "CCINIClass.h"
#include "FPSCounter.h"
#include "HouseTypeClass.h"
#include "RulesClass.h"
#include "ScenarioClass.h"
#include "SuperClass.h"
#include "WarheadTypeClass.h"
#include "WeaponTypeClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features::warning {
namespace {
using namespace yrpp;
using movement::Live;
using movement::Lookup;
using coast::Cell;

template<class T>
auto Registry() {
  const auto all = Live(*T::Array);
  return absl::flat_hash_set<const T*>(all.begin(), all.end());
}

Cell Grid(CellStruct p) { return {p.X, p.Y}; }
Cell Grid(CoordStruct p) { return Grid(CellClass::Coord2Cell(p)); }

std::string Lower(std::string s) {
  std::ranges::transform(s, s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

struct Ini {
  struct Release {
    void operator()(CCINIClass* ini) const { CCINIClass::UnloadINIFile(ini); }
  };
  using File = std::unique_ptr<CCINIClass, Release>;
  File rules{CCINIClass::LoadINIFile("rulesmo.ini")}, map;

  Ini() {
    const auto* scenario = ScenarioClass::Instance.get();
    if (scenario && scenario->FileName[0] &&
        std::memchr(scenario->FileName, 0, sizeof(scenario->FileName)))
      map.reset(CCINIClass::LoadINIFile(scenario->FileName));
  }

  CCINIClass* Source(const char* id, const char* key) const {
    if (map && map->Exists(id, key)) return map.get();
    return rules && rules->Exists(id, key) ? rules.get() : nullptr;
  }

  std::string Value(const char* id, const char* key) const {
    char text[128]{};
    if (auto* src = Source(id, key))
      src->ReadString(id, key, "", text, sizeof(text));
    return Lower(std::string(text, strnlen(text, sizeof(text))));
  }

  int Number(const char* id, const char* key, int fallback) const {
    auto* src = Source(id, key);
    return src ? src->ReadInteger(id, key, fallback) : fallback;
  }

  bool Flag(const char* id, const char* key, bool fallback) const {
    auto* src = Source(id, key);
    return src ? src->ReadBool(id, key, fallback) : fallback;
  }
};

const wchar_t* Description(Kind k) {
  switch (k) {
    case Kind::Storm: return L"风暴";
    case Kind::Domination: return L"心灵支配";
    case Kind::Missile: return L"导弹";
    case Kind::EMP: return L"脉冲支援";
    case Kind::Airborne: return L"空降";
    case Kind::Airstrike: return L"空袭";
    case Kind::Scout: return L"侦察";
    case Kind::Pods: return L"空降舱";
    case Kind::Delivery: return L"投送";
    case Kind::Warhead: return L"区域技能";
    case Kind::Shift: return L"超时空";
    case Kind::Seeker: return L"猎杀";
    default: return L"支援";
  }
}

struct Profile {
  Kind kind = Kind::Other;
  int delay = -1;
  double radius = 0;
  bool inert = false;
  std::wstring name;
  std::string marker;
  std::string warhead, first_anim;
  std::optional<int> damage, percent;
  bool explicit_area = false, captures = false, hostile = false;

  Profile(const SuperWeaponTypeClass& sw, const Ini& ini) {
    if (!sw.ID[0] || !std::memchr(sw.ID, 0, sizeof(sw.ID))) return;
    kind = warning::Category(ini.Value(sw.ID, "Type"), ini.Value(sw.ID, "SpyPlane.Mission"));
    if (kind == Kind::Other) {
      switch (sw.Type) {
        case SuperWeaponType::Nuke: kind = Kind::Missile; break;
        case SuperWeaponType::ParaDrop:
        case SuperWeaponType::AmerParaDrop: kind = Kind::Airborne; break;
        case SuperWeaponType::LightningStorm: kind = Kind::Storm; break;
        case SuperWeaponType::PsychicDominator: kind = Kind::Domination; break;
        case SuperWeaponType::SpyPlane: kind = Kind::Scout; break;
        default: kind = Kind::Support; break;
      }
    }
    delay = ini.Number(sw.ID, "SW.Deferment", -1);
    if (delay < 0 || delay > 9000) delay = -1;
    radius = sw.Range;
    if (const auto range = ini.Value(sw.ID, "SW.Range"); !range.empty()) {
      explicit_area = true;
      radius = 0;
      char* end = nullptr;
      const auto width = std::strtod(range.c_str(), &end);
      if (end && *end == ',') radius = std::hypot(width, std::strtod(end + 1, nullptr)) / 2;
      else if (end && !*end) radius = kind == Kind::Storm ? width / 2 : width;
    }
    marker = ini.Value(sw.ID, "SW.Animation");
    if (marker.empty() && kind == Kind::Missile) marker = ini.Value(sw.ID, "Nuke.PsiWarning");
    if (marker == "noanim" || marker == "<none>") marker.clear();
    const auto affects = ini.Value(sw.ID, "SW.AffectsHouse");
    if (ini.Source(sw.ID, "SW.Damage")) damage = ini.Number(sw.ID, "SW.Damage", 0);
    inert = NoEffect(kind, affects, damage.value_or(-1));
    if (kind == Kind::Domination) {
      first_anim = ini.Value(sw.ID, "Dominator.FirstAnim");
      if (ini.Source(sw.ID, "Dominator.FireAtPercentage"))
        percent = ini.Number(sw.ID, "Dominator.FireAtPercentage", 0);
      captures = ini.Flag(sw.ID, "Dominator.Captures", ini.Flag(sw.ID, "Dominator.Capture", true));
    }
    if (kind == Kind::Storm || kind == Kind::Domination) {
      warhead = ini.Value(sw.ID, "SW.Warhead");
      hostile = affects.empty() || affects == "all" || affects.contains("enemies");
      const bool hits = warhead.empty() || ini.Flag(warhead.c_str(), "AffectsEnemies", true);
      inert = !HarmfulEffect(damage.value_or(1), hits, captures);
    }
    if (sw.UIName) name = SkillTitle({sw.UIName, wcsnlen(sw.UIName, 24)});
    if (name.empty()) name = Description(kind);
  }
};

struct World {
  int frame;
  const HouseClass* player;
  const RulesClass* rules = RulesClass::Instance.get();
  absl::flat_hash_set<const HouseClass*> enemies, allies;
  absl::flat_hash_map<const AbstractClass*, const TechnoClass*> units;
  const decltype(Registry<WarheadTypeClass>()) effects = Registry<WarheadTypeClass>();
  const decltype(Registry<WeaponTypeClass>()) weapons = Registry<WeaponTypeClass>();
  const decltype(Registry<BulletTypeClass>()) rounds = Registry<BulletTypeClass>();

  World(int current, const HouseClass* local) : frame(current), player(local) {
    const auto countries = Registry<HouseTypeClass>();
    for (const auto* h : Live(*HouseClass::Array)) {
      if (!h || !h->Type || !countries.contains(h->Type) || h->IsObserver() ||
          h->IsNeutral()) continue;
      if (h == player || player->IsAlliedWith(h)) allies.insert(h);
      else enemies.insert(h);
    }
    const auto all = Live(*TechnoClass::Array);
    units.reserve(all.size());
    for (const auto* u : all)
      if (u) units.emplace(u, u);
  }

  const TechnoClass* Unit(const AbstractClass* ref) const {
    const auto it = units.find(ref);
    return it == units.end() ? nullptr : it->second;
  }

  Cell Target(const AbstractClass* ref, bool aim = false) const {
    if (!ref) return {-1, -1};
    if (const auto* u = Unit(ref)) {
      if (!u->IsAlive || !u->IsOnMap || u->InLimbo) return {-1, -1};
      if (aim && u->WhatAmI() == AbstractType::Building) {
        const auto target = Grid(u->GetTargetCoords());
        if (target.Valid() && Lookup(target)) return target;
      }
      return Grid(u->Location);
    }
    const auto& cells = MapClass::Instance->Cells;
    if (!cells.IsInitialized || !cells.Items) return {-1, -1};
    const int count = std::min(cells.Capacity, int(MapClass::MaxCells));
    auto& index = SessionCells();
    index.Prepare(cells.Items, count);
    if (auto* c = index.Find(cells.Items, count, ref)) return Grid(c->MapCoords);
    return {-1, -1};
  }

  double Radius(const WarheadTypeClass* wh) const {
    return wh && effects.contains(wh) && LocalArea(wh->CellSpread) ? wh->CellSpread : 0;
  }

  const WarheadTypeClass* Effect(const Profile& p, const WarheadTypeClass* fallback) const {
    if (p.warhead.empty()) return fallback && effects.contains(fallback) ? fallback : nullptr;
    for (const auto* wh : effects)
      if (wh && std::memchr(wh->ID, 0, sizeof(wh->ID)) &&
          !_stricmp(wh->ID, p.warhead.c_str())) return wh;
    return nullptr;
  }
};

struct Charge {
  int remaining;
  std::wstring name;
};

struct Signal {
  uint32_t owner, type;
  int fired, until;
  Cell target{-1, -1};
};

using Alerts = std::vector<Threat>;
using Profiles = std::unordered_map<uint32_t, Profile>;
using History = std::unordered_map<uint32_t, Flight>;
using Paths = std::unordered_map<int, MissilePath>;

struct StormCast {
  uint32_t owner = 0, type = 0;
  Cell center{-1,-1};
  int wait = -1;
};

void GlobalEffects(const World& w, const Profiles& profiles,
                   const std::vector<Signal>& signals, StormCast& cast, Alerts& out) {
  const auto* r = w.rules;
  const bool active = LightningStorm::Active.get();
  const int wait = LightningStorm::Deferment.get();
  const auto storm = Grid(LightningStorm::Coords.get());
  if (r && w.enemies.contains(LightningStorm::Owner.get()) &&
      (active || (wait > 0 && wait <= 9000)) && Lookup(storm)) {
    const int frames = wait > 0 && wait <= 9000 ? wait : 0;
    const auto owner = LightningStorm::Owner.get()->UniqueID;
    if (cast.center != storm || cast.owner != owner || frames > cast.wait)
      cast = {owner, 0, storm, frames};
    cast.wait = frames;
    if (!cast.type) {
      for (const auto& s : signals) {
        if (s.owner != owner || (s.target.Valid() && s.target != storm)) continue;
        const auto it = profiles.find(s.type);
        if (it == profiles.end() || it->second.kind != Kind::Storm ||
            !StormTiming(w.frame - s.fired, it->second.delay < 0 ?
                         r->LightningDeferment : it->second.delay, frames)) continue;
        if (cast.type && cast.type != s.type) {
          cast.type = 0;
          break;
        }
        cast.type = s.type;
      }
    }
    const auto it = profiles.find(cast.type);
    const auto* skill = it != profiles.end() && cast.type ? &it->second : nullptr;
    const auto* wh = skill ? w.Effect(*skill, r->LightningWarhead) : nullptr;
    const double radius = !skill ? 0. : skill->explicit_area ? skill->radius : r->LightningCellSpread;
    const int damage = skill ? skill->damage.value_or(r->LightningDamage) : 0;
    const bool escape = skill && skill->hostile && !skill->inert && LocalArea(radius) &&
                        wh && damage > 0 && frames <= 900;
    if (!skill || !skill->inert)
      out.push_back({storm.x, storm.y, LocalArea(radius) ? radius : 1, frames, escape,
                     skill ? skill->name : L"风暴", -1, -1, false, wh ? wh->UniqueID : 0, damage});
  } else {
    cast = {};
  }
  if (!r || PsyDom::Status.get() != PsychicDominatorStatus::FirstAnim ||
      !w.enemies.contains(PsyDom::Owner.get())) return;
  const auto p = Grid(PsyDom::Coords.get());
  if (!Lookup(p)) return;
  const auto* anim = PsyDom::Anim.get();
  int remaining = -1;
  const Profile* skill = nullptr;
  if (anim && std::ranges::contains(Live(*AnimClass::Array), anim) &&
      anim->Type &&
      std::ranges::contains(Live(*AnimTypeClass::Array), anim->Type) &&
      std::memchr(anim->Type->ID, 0, sizeof(anim->Type->ID))) {
    for (const auto& entry : profiles) {
      const auto& profile = entry.second;
      if (profile.kind != Kind::Domination) continue;
      if (profile.first_anim.empty() ? anim->Type != r->DominatorFirstAnim :
          _stricmp(anim->Type->ID, profile.first_anim.c_str()) != 0) continue;
      if (skill) {
        skill = nullptr;
        break;
      }
      skill = &profile;
    }
    if (skill && !anim->Paused && !anim->Reverse && !anim->TimeToDie &&
        anim->Animation.Step == 1) {
      const int last = anim->Type->End > 0 ? anim->Type->End : anim->GetEnd();
      remaining = AnimationFrames(last, skill->percent.value_or(r->DominatorFireAtPercentage),
                                  anim->Animation.Value, anim->Animation.Rate);
    }
  }
  if (skill && skill->inert) return;
  const auto* wh = skill ? w.Effect(*skill, r->DominatorWarhead) : nullptr;
  const int damage = skill ? skill->damage.value_or(r->DominatorDamage) : 0;
  const bool capture = skill && skill->captures;
  const double radius = std::max(w.Radius(wh), skill && skill->explicit_area ?
      skill->radius : capture ? double(r->DominatorCaptureRange) : 0.);
  const bool escape = skill && skill->hostile && (capture || (wh && damage > 0)) &&
                      LocalArea(radius) && remaining > 0 && remaining <= 900;
  out.push_back({p.x, p.y, LocalArea(radius) ? radius : 1, remaining,
                 escape, skill ? skill->name : L"区域技能", -1, -1, true,
                 !capture && wh ? wh->UniqueID : 0, damage});
}

void AddSignal(std::vector<Signal>& signals, const HouseClass& house,
               const SuperWeaponTypeClass& type, const Profile& profile,
               int frame, Cell pos = {-1,-1}) {
  if (profile.inert && profile.kind != Kind::Storm) return;
  if (!ValidPosition(pos.x, pos.y) || !Lookup(pos)) pos = {-1, -1};
  for (auto& s : signals) {
    if (s.owner != house.UniqueID || s.type != type.UniqueID ||
        std::abs(s.fired - frame) > 8) continue;
    if (!s.target.Valid() && pos.Valid()) s.target = pos;
    return;
  }
  if (signals.size() >= 96) return;
  const int duration = std::clamp(profile.delay + 9, 45, 900);
  signals.push_back({house.UniqueID, type.UniqueID, frame, frame + duration, pos});
}

void ConfirmMarkers(const World& w, const Profiles& profiles, std::vector<Signal>& signals) {
  if (!std::ranges::any_of(signals, [&](const auto& s) {
        return !s.target.Valid() && w.frame - s.fired <= 18;
      })) return;
  const auto types = Registry<AnimTypeClass>();
  for (const auto* a : Live(*AnimClass::Array)) {
    if (!a || !a->Type || !types.contains(a->Type) || !a->IsAlive || a->InLimbo ||
        a->TimeToDie || !a->Owner || !w.enemies.contains(a->Owner) ||
        !std::memchr(a->Type->ID, 0, sizeof(a->Type->ID))) continue;
    const auto pos = Grid(a->Location);
    if (!Lookup(pos)) continue;
    for (auto& s : signals) {
      if (s.target.Valid() || s.owner != a->Owner->UniqueID || w.frame - s.fired > 18 ||
          a->Animation.Value > std::max(0, a->Type->Start) + w.frame - s.fired + 3)
        continue;
      const auto it = profiles.find(s.type);
      if (it == profiles.end() || it->second.marker.empty() ||
          _stricmp(a->Type->ID, it->second.marker.c_str())) continue;
      s.target = pos;
    }
  }
}

void Placed(const World& w, const Profiles& profiles, std::vector<Signal>& signals) {
  const auto houses = Live(*HouseClass::Array);
  const auto types = Live(*SuperWeaponTypeClass::Array);
  const auto& queue = EventClass::DoList.get();
  const int size = static_cast<int>(std::size(queue.List));
  if (queue.Count <= 0 || queue.Count > size || queue.Head < 0 || queue.Head >= size) return;
  for (int i = 0; i < queue.Count; ++i) {
    const auto& e = queue.List[(queue.Head + i) % size];
    if (e.Type != EventType::SPECIAL_PLACE || !e.IsExecuted || e.HouseIndex < 0 ||
        e.HouseIndex >= std::ssize(houses) || e.Frame > unsigned(w.frame) ||
        unsigned(w.frame) - e.Frame > 12) continue;
    const auto* h = houses[e.HouseIndex];
    if (!h || !w.enemies.contains(h)) continue;
    const auto& event = e.Data.SpecialPlace;
    if (event.ID < 0 || event.ID >= std::ssize(types)) continue;
    const auto* type = types[event.ID];
    if (!type || type->ArrayIndex != event.ID) continue;
    const auto it = profiles.find(type->UniqueID);
    if (it != profiles.end())
      AddSignal(signals, *h, *type, it->second, static_cast<int>(e.Frame), Grid(event.Location));
  }
}

void Superweapons(const World& w, Profiles& profiles,
                  std::unordered_map<uint32_t, ChargeSample>& timers,
                  std::vector<Signal>& signals, std::vector<std::wstring>& charges,
                  Alerts& out) {
  const auto types = Live(*SuperWeaponTypeClass::Array);
  if (types.empty()) return;
  if (profiles.empty()) {
    const Ini ini;
    for (const auto* type : types)
      if (type) profiles.try_emplace(type->UniqueID, *type, ini);
  }
  std::erase_if(signals, [&](const auto& s) {
    return w.frame > s.until || !std::ranges::any_of(w.enemies, [&](const auto* h) {
      return h->UniqueID == s.owner;
    });
  });
  Placed(w, profiles, signals);
  std::vector<Charge> upcoming;
  for (const auto* sw : Live(*SuperClass::Array)) {
    if (!sw || !sw->Owner || !w.enemies.contains(sw->Owner) || !sw->Type ||
        !std::ranges::contains(types, sw->Type)) continue;
    const auto& type = *sw->Type;
    const auto it = profiles.find(type.UniqueID);
    if (it == profiles.end() || it->second.name.empty()) continue;
    const auto& p = it->second;
    if (p.inert && p.kind != Kind::Storm) continue;
    const auto& timer = sw->RechargeTimer;
    auto& state = timers[sw->UniqueID];
    if (!sw->Granted || sw->IsOnHold) {
      state = {};
      continue;
    }
    const auto left = sw->IsCharged ? 0 : Remaining(w.frame, timer.StartTime, timer.TimeLeft);
    const ChargeSample now{timer.StartTime, left, sw->IsCharged};
    const auto prior = std::exchange(state, now);
    if (prior.Restarted(now, w.frame)) {
      Cell pos{-1, -1};
      if (p.kind == Kind::Missile) pos = Grid(sw->Owner->NukeTarget);
      if (p.kind == Kind::EMP) pos = Grid(sw->Owner->EMPTarget);
      if (p.kind == Kind::Shift) pos = Grid(sw->ChronoMapCoords);
      AddSignal(signals, *sw->Owner, type, p, timer.StartTime, pos);
    }
    if (!p.inert && type.ShowTimer && (sw->IsCharged || left > 0))
      upcoming.push_back({left, std::format(L"敌{} {}", sw->Owner->ArrayIndex + 1, p.name)});
  }
  std::ranges::sort(upcoming, [](const Charge& a, const Charge& b) {
    return std::tie(a.remaining, a.name) < std::tie(b.remaining, b.name);
  });
  ConfirmMarkers(w, profiles, signals);
  for (auto it = signals.rbegin(); it != signals.rend() && charges.size() < 2; ++it) {
    const auto p = profiles.find(it->type);
    if (p == profiles.end() || p->second.inert ||
        !NotifyCast(p->second.kind, w.frame - it->fired)) continue;
    charges.push_back(L"敌方技能 · " + p->second.name);
  }
  const auto rate = FPSCounter::CurrentFrameRate.get();
  for (const auto& c : upcoming) {
    if (charges.size() == 3) break;
    if (c.remaining == 0) charges.push_back(c.name + L" 就绪");
    else if (rate > 0 && rate < 1000)
      charges.push_back(c.name + std::format(L" 约{}秒", (c.remaining + rate - 1) / rate));
    else charges.push_back(c.name + std::format(L" {}帧", c.remaining));
  }
  for (const auto& s : signals) {
    const auto it = profiles.find(s.type);
    if (it == profiles.end() || it->second.inert || !s.target.Valid() || w.frame < s.fired) continue;
    const auto& p = it->second;
    if (p.kind == Kind::Storm && (LightningStorm::Active.get() ||
        LightningStorm::Deferment.get() > 0) &&
        Grid(LightningStorm::Coords.get()) == s.target) continue;
    const auto remaining = Remaining(w.frame, s.fired, p.delay);
    out.push_back({s.target.x, s.target.y, LocalArea(p.radius) ? p.radius : 1,
                   remaining > 0 ? remaining : -1, false, p.name, -1, -1, true});
  }
}

void Aircraft(const World& w, History& history, Alerts& out) {
  const auto types = Registry<TechnoTypeClass>();
  for (const auto& pair : w.units) {
    const auto* u = pair.second;
    if (!w.enemies.contains(u->Owner) || !u->IsOnMap || !u->IsAlive || u->Health <= 0 ||
        u->Transporter || u->IsSinking || u->IsCrashing || u->InLimbo) continue;
    const auto here = Grid(u->Location);
    const auto kind = u->WhatAmI();
    if ((u->AbstractFlags & AbstractFlags::Foot) == AbstractFlags::None) continue;
    const bool ground_unit = kind == AbstractType::Infantry || kind == AbstractType::Unit;
    if (Parachuting(*u, ground_unit, [&]() -> std::optional<int> {
          const auto* cell = Lookup(here);
          if (!cell) return {};
          const auto floor = MapClass::Instance->GetCellFloorHeight(u->Location);
          return floor + (cell->ContainsBridge() ? CellClass::BridgeHeight : 0);
        })) {
      out.push_back({here.x, here.y, 1, -1, false, L"伞降中"});
      continue;
    }
    if (kind != AbstractType::Aircraft && kind != AbstractType::Unit) continue;
    const auto* type = u->GetTechnoType();
    if (!type || !types.contains(type)) continue;
    const auto* foot = static_cast<const FootClass*>(u);
    const bool seeker = type->HunterSeeker;
    if (kind != AbstractType::Aircraft && !seeker) continue;
    const auto mission = u->CurrentMission;
    const bool dropping = ParadropFlight(kind == AbstractType::Aircraft, mission);
    const bool scouting = mission == Mission::SpyplaneApproach || mission == Mission::SpyplaneOverfly;
    if (!dropping && !scouting && !seeker && mission != Mission::Attack) continue;
    double radius = 0;
    if (mission == Mission::Attack && !seeker && !dropping) {
      const int count = std::clamp(type->WeaponCount, 2, int(type->MaxWeapons));
      for (int i = 0; i < count; ++i) {
        const auto* gun = type->GetWeapon(i, u->Veterancy.IsElite()).WeaponType;
        if (!gun || !w.weapons.contains(gun) || gun->Camera || gun->NeverUse ||
            !gun->Projectile || !w.rounds.contains(gun->Projectile) ||
            !gun->Projectile->AG) continue;
        radius = std::max(radius, w.Radius(gun->Warhead));
        if (gun->Projectile->Dropping) radius = std::max(radius, 1.);
      }
      if (radius < 1) continue;
    }
    auto dest = w.Target(u->Target, !dropping && !scouting);
    if (!dest.Valid()) dest = w.Target(foot->Destination);
    if (!dest.Valid() || !Lookup(dest)) continue;
    auto& last = history[u->UniqueID];
    const Flight current{w.frame, u->Location.X, u->Location.Y, u->Location.Z};
    const int eta = last.Arrival(current, dest.x * arc::cell + 128, dest.y * arc::cell + 128);
    last = current;
    const auto label = seeker ? L"猎杀来袭" : dropping ? L"预计空降" :
                       scouting ? L"侦察航线" : L"预计空袭";
    out.push_back({dest.x, dest.y, dropping ? 2.5 : std::max(radius, 1.),
                   eta, false, label, here.x, here.y, true});
  }
}

struct Terrain {
  const MapClass* map;

  std::optional<arc::Ground> operator()(arc::Coord p) const {
    const auto* c = Lookup({p.x / arc::cell, p.y / arc::cell});
    if (!c) return {};
    return arc::Ground{map->GetCellFloorHeight({p.x, p.y, p.z}),
                       c->ContainsBridge() ? CellClass::BridgeHeight : 0};
  }
};

void Projectiles(const World& w, History& history, Paths& paths, const Profiles& profiles,
                 const std::vector<Signal>& signals, Alerts& out) {
  Terrain terrain{MapClass::Instance.get()};
  const auto* rules = w.rules;
  if (!terrain.map || !rules) return;
  std::erase_if(paths, [&](const auto& item) {
    return !item.second.Recent(w.frame) || !std::ranges::any_of(w.enemies, [&](const auto* h) {
      return h->UniqueID == item.second.owner;
    });
  });
  for (const auto* b : Live(*BulletClass::Array)) {
    if (!b || !b->IsAlive || b->InLimbo || !b->Type || !w.rounds.contains(b->Type) ||
        !b->WH || !w.effects.contains(b->WH)) continue;
    const auto& t = *b->Type;
    const auto& wh = *b->WH;
    const bool carrier = wh.NukeMaker || b->Type == rules->NukeProjectile;
    const bool nuke = b->Type == rules->NukeDown && b->WH == rules->NukeWarhead;
    const auto radius = carrier ? w.Radius(rules->NukeWarhead) : w.Radius(&wh);
    if (radius < 1.5 && !carrier && !nuke && !wh.EMEffect) continue;
    const auto* gun = b->WeaponType;
    const int damage = gun && w.weapons.contains(gun) ? gun->Damage : b->Health;
    if (damage <= 0 && !carrier && !wh.EMEffect) continue;
    const auto* owner = w.Unit(b->Owner);
    const auto* house = owner ? owner->Owner : nullptr;
    bool enemy = house && w.enemies.contains(house);
    const bool friendly_fire = house && w.allies.contains(house) && wh.AffectsAllies;
    if (!enemy && !friendly_fire && (house || (!nuke && !carrier && !t.Vertical))) continue;
    const auto& loc = b->Location;
    const arc::Coord p{loc.X, loc.Y, loc.Z};
    if (!arc::Valid(p)) continue;
    const auto& v = b->Velocity;
    if (!(std::abs(v.X) <= 8192 && std::abs(v.Y) <= 8192 && std::abs(v.Z) <= 8192))
      continue;
    const auto here = Grid(loc);
    auto dest = w.Target(b->Target, !carrier && !t.Dropping && !t.Vertical && !t.Arcing);
    if (!dest.Valid() && arc::Valid({b->TargetCoords.X, b->TargetCoords.Y, b->TargetCoords.Z}))
      dest = Grid(b->TargetCoords);
    int eta = -1;
    bool certain = false;
    const wchar_t* label = L"范围攻击";
    if (carrier) {
      if (!enemy) continue;
      if (!ValidPosition(dest.x, dest.y) || dest == here || !Lookup(dest))
        dest = Grid(house->NukeTarget);
      if (b->Type == rules->NukeProjectile && ValidPosition(dest.x, dest.y) && Lookup(dest) &&
          (dest == Grid(house->NukeTarget) || std::ranges::any_of(signals, [&](const Signal& s) {
            const auto it = profiles.find(s.type);
            return it != profiles.end() && it->second.kind == Kind::Missile &&
                   s.owner == house->UniqueID && s.target == dest;
          })))
        paths[dest.Key()] = {house->UniqueID, 0, w.frame};
      label = L"导弹发射";
    } else if (t.Vertical) {
      dest = here;
      const auto ground = terrain(p);
      if (!ground) continue;
      auto& last = history[b->UniqueID];
      const int dt = w.frame - last.frame;
      const auto down = last.frame >= 0 && dt > 0 && dt <= 12 ?
          (double(last.z) - loc.Z) / dt : -v.Z;
      last = {w.frame, loc.X, loc.Y, loc.Z};
      if (down <= 0) continue;
      eta = FallFrames(double(loc.Z) - ground->floor - ground->bridge, down, t.Acceleration);
      certain = std::hypot(v.X, v.Y) < 1 && eta > 0;
      label = nuke ? L"核爆" : wh.EMEffect ? L"电磁脉冲" : L"垂直打击";
      if (enemy && nuke)
        paths[dest.Key()] = {house->UniqueID, b->UniqueID, w.frame};
      else if (!house && nuke) {
        const auto path = paths.find(dest.Key());
        enemy = path != paths.end() && path->second.Match(w.frame, b->UniqueID);
      }
    } else if (arc::Supported(t.Arcing, t.Inviso, t.ROT, t.Vertical, t.Dropping, t.Level) ||
               (t.Dropping && !t.Inviso && t.ROT == 0 && !t.Level)) {
      const auto hit = arc::Predict(p, {v.X, v.Y, v.Z},
                                    rules->Gravity * (t.Floater ? 0.5 : 1.), terrain);
      if (!hit) continue;
      const Cell impact{hit->at.x / arc::cell, hit->at.y / arc::cell};
      certain = !t.Dropping || (dest.Valid() && std::abs(dest.x - impact.x) <= 1 &&
        std::abs(dest.y - impact.y) <= 1 && v.Z < 0);
      dest = impact;
      eta = hit->frames;
      label = t.Dropping ? L"炸弹" : L"炮击";
    } else if (!t.Inviso && dest.Valid()) {
      auto& last = history[b->UniqueID];
      const Flight current{w.frame, loc.X, loc.Y, loc.Z};
      eta = last.Arrival(current, dest.x * arc::cell + 128, dest.y * arc::cell + 128);
      last = current;
      label = wh.EMEffect ? L"脉冲来袭" : t.ROT ? L"制导弹" : L"预计弹着";
    } else continue;
    if (!ValidPosition(dest.x, dest.y) || !Lookup(dest)) continue;
    const bool scattered = t.Cluster > 1 || t.Airburst || t.Bouncy || t.Proximity ||
                           t.FlakScatter || t.Inaccurate;
    const Blast hit{enemy, friendly_fire, certain, scattered, damage, radius, eta};
    std::wstring name = friendly_fire ? L"友方" : L"";
    name += label;
    out.push_back({dest.x, dest.y, std::max(radius, 1.), eta, hit.Dangerous(),
                   std::move(name), here.x, here.y, true, wh.UniqueID, damage});
  }
}

}

struct Monitor::Session {
  uint32_t epoch = 0, player = 0;
  int frame = -1;
  Profiles profiles;
  std::unordered_map<uint32_t, ChargeSample> timers;
  std::vector<Signal> signals;
  History history;
  Paths paths;
  StormCast storm;
};

Monitor::Monitor() = default;
Monitor::~Monitor() = default;

void Monitor::Reset() {
  session_.reset();
  items_.clear();
  charges_.clear();
}

void Monitor::Update(uint32_t epoch, uint32_t original_house) {
  const int frame = yrpp::Unsorted::CurrentFrame;
  const auto* player = yrpp::HouseClass::CurrentPlayer.get();
  if (!epoch || !original_house || !player || frame <= 0 || !yrpp::Game::IsActive ||
      !yrpp::MapClass::Instance.get() ||
      !std::ranges::contains(movement::Live(*yrpp::HouseClass::Array), player) ||
      player->UniqueID != original_house || player->Defeated || player->IsObserver()) {
    Reset();
    return;
  }
  if (!session_ || session_->epoch != epoch || session_->player != original_house ||
      frame < session_->frame) {
    Reset();
    session_ = std::make_unique<Session>();
    session_->epoch = epoch;
    session_->player = original_house;
  }
  auto& session = *session_;
  if (session.frame >= 0 && frame - session.frame < 2) return;
  session.frame = frame;
  items_.clear();
  charges_.clear();
  const World w(frame, player);
  Superweapons(w, session.profiles, session.timers, session.signals, charges_, items_);
  GlobalEffects(w, session.profiles, session.signals, session.storm, items_);
  Aircraft(w, session.history, items_);
  Projectiles(w, session.history, session.paths, session.profiles, session.signals, items_);
  std::erase_if(session.history, [frame](const auto& p) {
    return frame - p.second.frame > 16;
  });
  Consolidate(items_);
}

}
