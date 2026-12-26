#include "backend/features/intent_lines.h"
#include "backend/features/battle_warning.h"
#include <cmath>
#include <format>

#include <algorithm>
#include "backend/features/cell_index.h"
#include "backend/features/native_move.h"
#include <array>
#include <optional>

#include "base/windows_shit.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include <objbase.h>
#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
#include "AircraftTypeClass.h"
#include "BuildingTypeClass.h"
#include "BulletTypeClass.h"
#include "FootClass.h"
#include "Helpers/VTable.h"
#include "HouseClass.h"
#include "HouseTypeClass.h"
#include "LocomotionClass.h"
#include "MapClass.h"
#include "RulesClass.h"
#include "Surface.h"
#include "TacticalClass.h"
#include "FPSCounter.h"
#include "ScenarioClass.h"
#include "TActionClass.h"
#include "TEventClass.h"
#include "TeamClass.h"
#include "TriggerClass.h"
#include "TriggerTypeClass.h"
#include "UnitClass.h"
#include "UnitTypeClass.h"
#include "WarheadTypeClass.h"
#include "WeaponTypeClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {

namespace {
using intent::Point;
using Reference = const yrpp::AbstractClass*;

template <typename T>
std::span<T* const> Live(const yrpp::DynamicVectorClass<T*>& list) {
  if (!list.IsInitialized || !list.Items || list.Count <= 0 ||
      list.Count > list.Capacity || list.Count > 65536) return {};
  return {list.Items, static_cast<size_t>(list.Count)};
}

bool Alive(const yrpp::TechnoClass* object) {
  return object && object->IsOnMap && object->IsAlive && !object->InLimbo &&
         object->Health > 0 && !object->IsCrashing && !object->IsSinking;
}

template <class T>
absl::flat_hash_set<const T*> LiveSet() {
  const auto entries = Live(*T::Array);
  return {entries.begin(), entries.end()};
}

struct GroundRole {
  intent::RaidWeapons raid;
  bool siege = false;
  intent::AttackSlots slots;
};

class GroundRoles {
 public:
  explicit GroundRoles(const absl::flat_hash_set<const yrpp::TechnoTypeClass*>& types)
      : types_(types) {}

  GroundRole Inspect(const yrpp::TechnoClass& object, const yrpp::TechnoTypeClass& type) {
    auto role = ByType(type, object.Veterancy.IsElite());
    role.raid = intent::EquippedRaid(object, type, role.raid,
        type.LandTargeting != yrpp::LandTargetingType::Land_Not_OK,
        [&](const auto* weapon) { return ValidWeapon(weapon); });
    return role;
  }

 private:
  GroundRole ByType(const yrpp::TechnoTypeClass& type, bool elite) {
    auto& by_rank = results_[elite ? 1 : 0];
    if (auto it = by_rank.find(&type); it != by_rank.end()) return it->second;
    auto role = Scan(type, elite, false);
    const auto* form = type.DeploysInto;
    if (!role.siege && role.slots.range <= intent::kLongRange && form &&
        types_.contains(form) && form->WhatAmI() == yrpp::AbstractType::BuildingType)
      role.siege = Scan(*form, elite, true).siege;
    by_rank.emplace(&type, role);
    return role;
  }

  bool ValidWeapon(const yrpp::WeaponTypeClass* weapon) const {
    return weapon && weapons_.contains(weapon) &&
           weapon->Projectile && shots_.contains(weapon->Projectile) &&
           weapon->Warhead && effects_.contains(weapon->Warhead);
  }

  bool StructureFocus(const yrpp::WarheadTypeClass* effect) {
    if (const auto it = focus_.find(effect); it != focus_.end()) return it->second;
    if (!yrpp::RulesClass::Instance.get()) return false;
    using A = yrpp::Armor;
    auto score = [effect](A armor) -> int64_t {
      return std::max(0, yrpp::MapClass::GetTotalDamage(100, effect, armor, 0));
    };
    const auto structures = score(A::Wood) + score(A::Steel) + score(A::Concrete);
    const bool focused = structures >= 150 && intent::StructureFocused(
        structures, score(A::None) + score(A::Flak) + score(A::Plate),
        score(A::Light) + score(A::Medium) + score(A::Heavy));
    focus_.emplace(effect, focused);
    return focused;
  }

  bool Damaging(const yrpp::WeaponTypeClass* w) const {
    return ValidWeapon(w) && w->Damage > 0 && !w->NeverUse && !w->Camera &&
           !w->Warhead->BombDisarm && !w->Warhead->MakesDisguise;
  }

  bool ArmedSpawn(const yrpp::AircraftTypeClass& spawn, bool elite) const {
    const int count = std::clamp(spawn.WeaponCount, 2, int(spawn.MaxWeapons));
    for (int i = 0; i < count; ++i) {
      const auto* weapon = spawn.GetWeapon(i, elite).WeaponType;
      if (elite && !weapon) weapon = spawn.GetWeapon(i, false).WeaponType;
      if (Damaging(weapon)) return true;
    }
    return false;
  }

  GroundRole Scan(const yrpp::TechnoTypeClass& type, bool elite, bool deployed) {
    static_assert(yrpp::TechnoTypeClass::MaxWeapons <= 32);
    GroundRole role;
    const bool deploy_to_fire = type.WhatAmI() == yrpp::AbstractType::UnitType &&
        static_cast<const yrpp::UnitTypeClass&>(type).DeployToFire;
    const int count = std::clamp(type.WeaponCount, 2, int(type.MaxWeapons));
    for (int i = 0; i < count; ++i) {
      const auto* item = type.GetWeapon(i, elite).WeaponType;
      if (elite && !item) item = type.GetWeapon(i, false).WeaponType;
      if (!ValidWeapon(item)) continue;
      const auto* shot = item->Projectile;
      const auto* effect = item->Warhead;
      const auto* spawn = item->Spawner && type.Spawns && types_.contains(type.Spawns) &&
          type.Spawns->WhatAmI() == yrpp::AbstractType::AircraftType ? type.Spawns : nullptr;
      const bool missile = spawn && spawn->MissileSpawn;
      const bool payload = missile || (spawn && ArmedSpawn(*spawn, elite)) ||
          (!item->AreaFire && shot->Airburst && Damaging(shot->AirburstWeapon));
      const bool ground = shot->AG && type.LandTargeting != yrpp::LandTargetingType::Land_Not_OK;
      if (!role.slots.Add(i, {
              .range = item->Range, .damage = item->Damage,
              .disabled = item->NeverUse, .camera = item->Camera,
              .utility = effect->BombDisarm || effect->MakesDisguise,
              .aimed = ground || shot->AA, .payload = payload,
              .hostile_effect = item->DrainWeapon || item->IsMagBeam || effect->Airstrike ||
                  effect->MindControl || effect->Temporal || effect->IsLocomotor ||
                  effect->Parasite || effect->IvanBomb || effect->Psychedelic ||
                  effect->EMEffect || effect->Paralyzes > 0})) continue;

      role.raid.bomb |= ground && effect->IvanBomb;
      role.raid.parasite |= ground && effect->Parasite;
      if (type.Category == yrpp::Category::LRFS) role.siege = true;
      if (!ground || role.siege || (!deployed && role.slots.range > intent::kLongRange))
        continue;
      const intent::SiegeSlot slot{
          .range = item->Range,
          .ground_attack = true,
          .indirect = item->Lobber || shot->Arcing || shot->Vertical,
          .minimum = item->MinimumRange,
          .area = effect->CellSpread > 0,
          .walls = effect->Wall || effect->WallAbsoluteDestroyer,
          .salvo = item->Burst > 1,
          .missile_spawn = missile,
          .high_arc = item->Lobber || shot->Vertical || shot->VeryHigh ||
                      (!shot->SubjectToCliffs && !shot->SubjectToElevation),
          .destroys_walls = effect->WallAbsoluteDestroyer,
          .extra_stage = type.IsGattling && i >= 2};
      if (intent::SiegeSlotMatches(slot, deploy_to_fire, deployed, StructureFocus(effect)))
        role.siege = true;
    }
    return role;
  }

  const absl::flat_hash_set<const yrpp::TechnoTypeClass*>& types_;
  const absl::flat_hash_set<const yrpp::WeaponTypeClass*> weapons_ =
      LiveSet<yrpp::WeaponTypeClass>();
  const absl::flat_hash_set<const yrpp::BulletTypeClass*> shots_ =
      LiveSet<yrpp::BulletTypeClass>();
  const absl::flat_hash_set<const yrpp::WarheadTypeClass*> effects_ =
      LiveSet<yrpp::WarheadTypeClass>();
  std::array<absl::flat_hash_map<const yrpp::TechnoTypeClass*, GroundRole>, 2> results_;
  absl::flat_hash_map<const yrpp::WarheadTypeClass*, bool> focus_;
};

bool LandingCraft(const yrpp::TechnoTypeClass& t);

bool Matches(const yrpp::TechnoClass& object, const yrpp::TechnoTypeClass& type,
             bool mobile, bool underground, GroundRoles& roles,
             intent::AttackSlots& slots, disguise::Role& alert) {
  using Loco = yrpp::LocomotionClass::CLSIDs;
  const bool air = mobile && (object.WhatAmI() == yrpp::AbstractType::Aircraft ||
      type.ConsideredAircraft || type.JumpJet || type.BalloonHover ||
      type.MovementZone == yrpp::MovementZone::Fly ||
      type.SpeedType == yrpp::SpeedType::Winged ||
      type.Category == yrpp::Category::AirPower || type.Category == yrpp::Category::AirLift ||
      InlineIsEqualGUID(type.Locomotor, Loco::Fly.get()) ||
      InlineIsEqualGUID(type.Locomotor, Loco::Jumpjet.get()));
  const bool naval = mobile && (type.Naval ||
      type.MovementZone == yrpp::MovementZone::Water ||
      type.MovementZone == yrpp::MovementZone::WaterBeach ||
      type.SpeedType == yrpp::SpeedType::Float || type.SpeedType == yrpp::SpeedType::FloatBeach ||
      InlineIsEqualGUID(type.Locomotor, Loco::Ship.get()));
  const bool tunnel = mobile && (underground || type.IsSubterranean ||
      type.MovementZone == yrpp::MovementZone::Subterrannean ||
      InlineIsEqualGUID(type.Locomotor, Loco::Tunnel.get()));
  const bool cargo = naval && LandingCraft(type) && object.Passengers.NumPassengers > 0;
  if (cargo) alert = disguise::Role::Landing;
  if ((air || naval) && !object.Target) return true;
  const auto role = roles.Inspect(object, type);
  slots = role.slots;
  alert = intent::Raid(mobile, air, naval, cargo, role.raid.bomb, role.raid.parasite);
  return tunnel || alert != disguise::Role::None ||
         intent::Eligible({true, air, naval, role.siege, slots.range});
}

Point Project(const yrpp::TacticalClass& view, const yrpp::CoordStruct& coord) {
  static_assert(offsetof(yrpp::TacticalClass, TacticalPos) == 0xB0);
  yrpp::Point2D point{};
  view.CoordsToClient(coord, &point);
  return {point.X + view.TacticalPos.X, point.Y + view.TacticalPos.Y};
}

using EnemySet = absl::flat_hash_set<const yrpp::HouseClass*>;

bool LandingCraft(const yrpp::TechnoTypeClass& t) {
  return t.Naval && t.Category == yrpp::Category::Transport && t.Passengers > 0 &&
         t.WhatAmI() == yrpp::AbstractType::UnitType;
}

void ForecastLandings(const yrpp::TacticalClass& view, int fps,
                      const EnemySet& enemies,
                      const absl::flat_hash_set<const yrpp::TechnoTypeClass*>& types,
                      std::vector<disguise::Badge>& out) {
  using namespace yrpp;
  const auto* scene = ScenarioClass::Instance.get();
  const auto triggers = Live(*TriggerClass::Array);
  if (!scene || triggers.empty() || fps <= 0) return;
  const int frame = Unsorted::CurrentFrame;
  const auto trigger_types = LiveSet<TriggerTypeClass>();
  const auto events = LiveSet<TEventClass>();
  const auto actions = Live(*TActionClass::Array);
  const auto teams = Live(*TeamTypeClass::Array);
  const auto scripts = Live(*ScriptTypeClass::Array);
  const auto forces = Live(*TaskForceClass::Array);
  if (actions.empty() || teams.empty() || scripts.empty() || forces.empty()) return;

  std::optional<absl::flat_hash_set<const TeamTypeClass*>> launched;
  const auto at_sea = [&](const TeamTypeClass* team) {
    if (!launched) {
      launched.emplace();
      const auto live = LiveSet<TeamClass>();
      for (const auto* ship : Live(*UnitClass::Array)) {
        if (!Alive(ship) || !ship->Team || !live.contains(ship->Team) ||
            !enemies.contains(ship->Owner) || !ship->Type ||
            !types.contains(ship->Type) || !LandingCraft(*ship->Type)) continue;
        launched->insert(ship->Team->Type);
      }
    }
    return launched->contains(team);
  };

  absl::flat_hash_map<int, int> countdowns;
  for (const auto* t : triggers) {
    if (!t || !t->Enabled || t->Destroyed || t->OccuredEvents ||
        !t->Type || !trigger_types.contains(t->Type)) continue;
    const auto* event = t->Type->FirstEvent;
    if (!event || !events.contains(event) || event->NextEvent) continue;
    const auto* timer = event->EventKind == TriggerEvent::ElapsedTime ? &t->Timer :
        event->EventKind == TriggerEvent::MissionTimerExpired ? &scene->MissionTimer : nullptr;
    if (!timer) continue;
    const int seconds = intent::LandingSeconds(frame, timer->StartTime, timer->TimeLeft, fps);
    if (!seconds) continue;

    auto* a = t->Type->FirstAction;
    for (size_t i = 0; a && i < std::min<size_t>(actions.size(), 64); ++i, a = a->NextAction) {
      if (!std::ranges::contains(actions, a)) break;
      if (a->ActionKind != TriggerAction::Reinforcement &&
          a->ActionKind != TriggerAction::ReinforcementAt) continue;
      const auto* team = a->TeamType;
      if (!team || !std::ranges::contains(teams, team)) continue;
      const auto* owner = HouseClass::IsPlayerAtType(team->idxHouse) ?
          HouseClass::FindByPlayerAt(team->idxHouse) : team->Owner;
      if (!enemies.contains(owner)) continue;
      const auto* force = team->TaskForce;
      const auto* script = team->ScriptType;
      if (!force || !std::ranges::contains(forces, force) || !script ||
          !std::ranges::contains(scripts, script) || force->CountEntries < 1 ||
          force->CountEntries > std::ssize(force->Entries) || script->ActionsCount < 2 ||
          script->ActionsCount > std::ssize(script->ScriptActions)) continue;
      const int wp = intent::LandingWaypoint(std::span(script->ScriptActions).first(
          static_cast<size_t>(script->ActionsCount)));
      if (wp < 0 || wp >= std::ssize(scene->Waypoints)) continue;
      bool boat = false;
      for (int k = 0; k < force->CountEntries; ++k) {
        const auto& entry = force->Entries[k];
        if (entry.Amount > 0 && entry.Type && types.contains(entry.Type) &&
            LandingCraft(*entry.Type)) boat = true;
      }
      if (!boat || at_sea(team)) continue;
      const auto tile = scene->Waypoints[wp];
      const coast::Cell pos{tile.X, tile.Y};
      if (!pos.Valid() || !pos.Key()) continue;
      auto [it, inserted] = countdowns.try_emplace(pos.Key(), seconds);
      if (!inserted) it->second = std::min(it->second, seconds);
    }
  }
  for (const auto& [key, seconds] : countdowns) {
    const auto* cell = movement::Lookup({key % 512, key / 512});
    if (!cell) continue;
    const auto p = Project(view, cell->GetCoordsWithBridge());
    out.push_back({p.x, p.y, &disguise::LandingLabel(seconds)});
  }
}

struct Pending {
  Point start;
  yrpp::AbstractClass* target;
  Reference destination;
  const yrpp::TechnoClass* source;
  intent::AttackSlots slots;
  disguise::Role alert;
};

void Sample(std::vector<intent::Line>& lines, std::vector<disguise::Badge>& alerts,
            std::vector<disguise::Badge>* forecast, int fps) {
  const auto* view = yrpp::TacticalClass::Instance.get();
  const auto* player = yrpp::HouseClass::CurrentPlayer.get();
  const auto houses = Live(*yrpp::HouseClass::Array);
  const auto countries = Live(*yrpp::HouseTypeClass::Array);
  if (!view || !player || !std::ranges::contains(houses, player) ||
      !player->Type || !std::ranges::contains(countries, player->Type)) return;

  absl::flat_hash_set<const yrpp::HouseClass*> enemies;
  for (const auto* house : houses) {
    if (!house || house == player || !house->Type ||
        !std::ranges::contains(countries, house->Type) || house->IsNeutral() ||
        house->IsObserver() || player->IsAlliedWith(house)) continue;
    enemies.insert(house);
  }
  if (enemies.empty()) return;
  const auto units = Live(*yrpp::TechnoClass::Array);
  const auto types = Live(*yrpp::TechnoTypeClass::Array);
  if (types.empty()) return;
  const absl::flat_hash_set<const yrpp::TechnoTypeClass*> valid(types.begin(), types.end());
  if (forecast) ForecastLandings(*view, fps, enemies, valid, *forecast);
  if (units.empty()) return;
  GroundRoles roles(valid);
  std::vector<Pending> requests;
  absl::flat_hash_map<Reference, std::optional<Point>> endpoints;
  for (const auto* unit : units) {
    if (!unit || !enemies.contains(unit->Owner) || unit->Transporter) continue;
    const bool underground = !unit->IsOnMap;
    if (underground) {
      if (!unit->IsAlive || unit->InLimbo || unit->Health <= 0 || unit->IsSinking ||
          unit->IsCrashing || unit->WhatAmI() != yrpp::AbstractType::Unit ||
          !valid.contains(static_cast<const yrpp::UnitClass*>(unit)->Type) ||
          unit->InWhichLayer() != yrpp::Layer::Underground) continue;
    } else if (!Alive(unit)) continue;
    const bool mobile = (unit->AbstractFlags & yrpp::AbstractFlags::Foot) !=
                        yrpp::AbstractFlags::None;
    const auto* dest = mobile ? static_cast<const yrpp::FootClass*>(unit)->Destination : nullptr;
    auto* target = unit->Target;
    if (!target && !dest) continue;
    const auto* type = unit->GetTechnoType();
    intent::AttackSlots slots;
    auto alert = disguise::Role::None;
    if (!type || !valid.contains(type) ||
        !Matches(*unit, *type, mobile, underground, roles, slots, alert)) continue;
    if (!slots.mask) target = nullptr;
    if (!target && !dest) continue;
    requests.push_back({Project(*view, unit->GetRenderCoords()), target, dest, unit, slots, alert});
    if (target) endpoints.try_emplace(target);
    if (dest) endpoints.try_emplace(dest);
  }
  if (requests.empty()) return;

  size_t remaining = endpoints.size();
  for (const auto* unit : units) {
    const auto it = endpoints.find(unit);
    if (it == endpoints.end() || it->second || !Alive(unit)) continue;
    if (!valid.contains(unit->GetTechnoType())) continue;
    it->second = Project(*view, unit->GetRenderCoords());
    --remaining;
  }
  const auto& cells = yrpp::MapClass::Instance->Cells;
  if (remaining && cells.Items && cells.IsInitialized) {
    const int total = std::min(cells.Capacity, int(yrpp::MapClass::MaxCells));
    auto& index = SessionCells();
    index.Prepare(cells.Items, total);
    for (auto& [ref, point] : endpoints) {
      if (point) continue;
      if (const auto* cell = index.Find(cells.Items, total, ref)) {
        point = Project(*view, cell->GetCoordsWithBridge());
        --remaining;
      }
    }
    for (int i = 0; i < total && remaining; ++i) {
      const auto* cell = cells.Items[i];
      if (!cell) continue;
      const auto it = endpoints.find(cell);
      if (it == endpoints.end() || it->second) continue;
      index.Clear();
      it->second = Project(*view, cell->GetCoordsWithBridge());
      --remaining;
    }
  }
  auto point = [&](Reference ref) -> const Point* {
    const auto it = endpoints.find(ref);
    return it == endpoints.end() || !it->second ? nullptr : &*it->second;
  };
  for (const auto& item : requests) {
    const auto* attack = point(item.target);
    if (attack && item.slots.mixed &&
        !item.slots.Attacks(item.source->SelectWeapon(item.target))) attack = nullptr;
    const auto* move = point(item.destination);
    if (item.alert != disguise::Role::None && (move || attack))
      alerts.push_back({item.start.x, item.start.y, &disguise::GetLabel(item.alert)});
    intent::Append(lines, item.start, attack, move);
  }
}
}

void IntentLines::Clear() noexcept {
  lines_.clear();
  forecast_.clear();
  alerts_.clear();
  epoch_ = 0;
  next_ = {};
  next_forecast_ = {};
  measured_ = {};
  last_frame_ = -1;
  fps_ = 0;
}

void IntentLines::Update(bool enabled, uint64_t epoch) {
  if (!enabled || !epoch) {
    Clear();
    return;
  }
  const auto now = std::chrono::steady_clock::now();
  const int frame = yrpp::Unsorted::CurrentFrame;
  if (epoch_ != epoch || frame < last_frame_) Clear();
  if (now < next_) return;
  lines_.clear();
  epoch_ = epoch;
  next_ = now + std::chrono::milliseconds(45);
  alerts_.clear();
  const bool due = now >= next_forecast_;
  if (due) {
    forecast_.clear();
    next_forecast_ = now + std::chrono::milliseconds(180);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - measured_).count();
    if (last_frame_ < 0 || ms >= 1000) {
      const int rate = last_frame_ < 0 || ms > 2000 ?
          static_cast<int>(yrpp::FPSCounter::CurrentFrameRate.get()) :
          static_cast<int>(((int64_t(frame) - last_frame_) * 1000 + ms / 2) / ms);
      if (rate > 0 && rate <= 1000) fps_ = rate;
      measured_ = now;
      last_frame_ = frame;
    }
  }
  Sample(lines_, alerts_, due ? &forecast_ : nullptr, fps_);
}

void IntentLines::UpdateFunds(bool enabled, overview::Context context, overview::Position position) {
  const yrpp::RectangleStruct& view = yrpp::DSurface::ViewBounds;
  if (!enabled || !context.epoch || view.Width <= 0 || view.Height <= 0) {
    funds_drawn_ = false;
    accounts_.clear();
    funds_ = {};
    return;
  }
  const auto now = std::chrono::steady_clock::now();
  funds_.position = position;
  const bool reset = funds_.context != context || funds_width_ != view.Width ||
                     funds_height_ != view.Height;
  if (!reset && now < next_funds_) return;
  next_funds_ = now + std::chrono::milliseconds(300);
  auto accounts = funds::Sample();
  if (!reset && accounts_ == accounts && !funds_.pixels.empty()) return;
  auto panel = intent::FundsTable(accounts, view.Width, view.Height, context);
  panel.position = position;
  if (reset || panel.buttons != funds_.buttons || panel.width != funds_.width ||
      panel.height != funds_.height) funds_drawn_ = false;
  funds_ = std::move(panel);
  accounts_ = std::move(accounts);
  funds_width_ = view.Width;
  funds_height_ = view.Height;
}

void IntentLines::UpdateWarnings(bool enabled, const warning::Monitor& source) {
  warnings_.clear();
  if (!enabled || banners_.size() > 128) banners_.clear();
  if (!enabled) return;
  const auto* view = yrpp::TacticalClass::Instance.get();
  if (!view) return;
  const int fps = static_cast<int>(yrpp::FPSCounter::CurrentFrameRate.get());
  auto label = [&](const std::wstring& text, bool danger) {
    auto [it, fresh] = banners_.try_emplace((danger ? L"!" : L" ") + text);
    if (fresh) it->second = intent::WarningBanner(text, danger);
    return &it->second;
  };
  for (const auto& t : source.Items()) {
    if (warnings_.size() >= 32) break;
    auto* cell = movement::Lookup({t.x, t.y});
    if (!cell || !std::isfinite(t.radius) || t.radius <= 0 || t.radius > 32) continue;
    auto text = t.label;
    if (t.frames > 0) {
      if (fps > 0 && fps <= 1000)
        text += std::format(L" {}{}秒", t.approximate ? L"约" : L"", (t.frames + fps - 1) / fps);
      else text += std::format(L" {}帧", t.frames);
    } else if (!t.frames) text += L" 生效中";
    intent::WarningPin pin{Project(*view, cell->GetCoordsWithBridge()),
                           int(std::round(t.radius * 42.4264)), t.evacuate};
    if (auto* origin = movement::Lookup({t.from_x, t.from_y})) {
      pin.from = Project(*view, origin->GetCoordsWithBridge());
      pin.route = true;
    }
    pin.label = label(text, t.evacuate);
    warnings_.push_back(pin);
  }
  int line = 0;
  for (const auto& charge : source.Charges()) {
    if (line >= 3) break;
    warnings_.push_back({{0, line++}, 0, false, false, {}, label(charge, false)});
  }
}

void IntentLines::Draw(yrpp::DSurface* surface,
                       std::span<const intent::Marker> markers,
                       std::span<const intent::DecoyMark> badges,
                       std::span<const intent::Bar> bars,
                       std::span<const disguise::Badge> alerts,
                       std::span<const arc::Mark> shells) const noexcept {
  funds_drawn_ = false;
  if ((lines_.empty() && markers.empty() && badges.empty() && bars.empty() &&
       alerts.empty() && shells.empty() && warnings_.empty() && funds_.pixels.empty()) ||
      !surface || !surface->IsDSurface() ||
      !surface->VideoSurfacePtr || !surface->VideoSurfaceDescription) return;
  const auto* camera = yrpp::TacticalClass::Instance.get();
  if (!camera) return;
  const yrpp::RectangleStruct& v = yrpp::DSurface::ViewBounds;
  const int w = surface->GetWidth(), h = surface->GetHeight();
  if (w <= 0 || w > 16384 || h <= 0 || h > 16384 || v.X < 0 || v.Y < 0 ||
      v.Width <= 0 || v.Height <= 0 || v.Width > w - v.X || v.Height > h - v.Y) return;
  auto* pixels = static_cast<uint16_t*>(surface->Lock(0, 0));
  if (!pixels) return;
  const auto& desc = *surface->VideoSurfaceDescription;
  const auto& fmt = desc.ddpfPixelFormat;
  const int pitch = surface->GetPitch();
  const bool rgb565 = fmt.dwRBitMask == 0xF800 && fmt.dwGBitMask == 0x07E0;
  const bool rgb555 = fmt.dwRBitMask == 0x7C00 && fmt.dwGBitMask == 0x03E0;
  if (surface->GetBytesPerPixel() == 2 && fmt.dwRGBBitCount == 16 &&
      fmt.dwBBitMask == 0x1F && (rgb565 || rgb555) &&
      pitch >= w * 2 && pitch <= 65536 && pitch % 2 == 0 &&
      desc.dwWidth >= static_cast<DWORD>(w) && desc.dwHeight >= static_cast<DWORD>(h)) {
    const int stride = pitch / 2;
    intent::Paint({pixels, static_cast<size_t>(stride) * h}, stride,
                  {v.X, v.Y, v.Width, v.Height},
                  {camera->TacticalPos.X, camera->TacticalPos.Y},
                  rgb565, lines_, markers, badges, bars, alerts, shells, warnings_, &funds_);
    funds_drawn_ = !funds_.pixels.empty() && funds_.width <= v.Width && funds_.height <= v.Height;
  }
  surface->Unlock();
}

}
