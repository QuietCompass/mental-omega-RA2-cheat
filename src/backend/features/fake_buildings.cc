#include "backend/features/fake_buildings.h"
#include "backend/features/hidden_unit_display.h"

#include <algorithm>
#include <cctype>
#include <unordered_set>

#include "base/windows_shit.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include <objbase.h>
#include "absl/container/flat_hash_set.h"
#include "AircraftClass.h"
#include "BuildingClass.h"
#include "HouseClass.h"
#include "HouseTypeClass.h"
#include "InfantryClass.h"
#include "UnitClass.h"
#include "WeaponTypeClass.h"
#include "CellClass.h"
#include "TacticalClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {
namespace {

std::string Key(std::string_view id) {
  constexpr std::string_view space = " \t\r\n";
  const auto first = id.find_first_not_of(space);
  if (first == id.npos) return {};
  std::string key(id.substr(first, id.find_last_not_of(space) + 1 - first));
  for (auto& ch : key)
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return key;
}

template <class T>
std::span<T* const> Live(const yrpp::DynamicVectorClass<T*>& list) {
  if (!list.IsInitialized || !list.Items || list.Count <= 0 ||
      list.Count > list.Capacity || list.Count > 65536) return {};
  return {list.Items, static_cast<size_t>(list.Count)};
}

}

std::vector<size_t> decoy::FindTypes(std::span<const Definition> types) {
  std::unordered_set<std::string> ids;
  for (const auto& def : types)
    if (!def.id.empty()) ids.insert(Key(def.id));

  std::vector<size_t> slots;
  for (size_t i = 0; i < types.size(); ++i) {
    const auto& def = types[i];
    const auto& value = def.map ? def.map : def.rule;
    if (!value || def.id.empty()) continue;
    const auto target = Key(*value);
    if (target.empty() || target == "none" || target == "<none>" ||
        target == "no" || target == Key(def.id) || !ids.contains(target)) continue;
    slots.push_back(i);
  }
  return slots;
}

void FakeBuildings::Clear() noexcept {
  epoch_ = 0;
  type_count_ = 0;
  slots_.clear();
  next_ = {};
  badges_.clear();
  alerts_.clear();
}

void FakeBuildings::Update(bool enabled, uint64_t epoch, bool reveal) {
  if (epoch_ != epoch) Clear();
  if (!enabled || !epoch) {
    badges_.clear();
    alerts_.clear();
    next_ = {};
    return;
  }

  const auto now = std::chrono::steady_clock::now();
  if (reveal == reveal_ && now < next_) return;
  reveal_ = reveal;
  alerts_.clear();
  next_ = now + std::chrono::milliseconds(60);
  badges_.clear();
  const auto* view = yrpp::TacticalClass::Instance.get();
  const auto types = Live(*yrpp::TechnoTypeClass::Array);
  if (!view || types.empty()) return;
  if (epoch_ != epoch || type_count_ != types.size()) {
    slots_ = decoy::ReadTypes();
    epoch_ = epoch;
    type_count_ = types.size();
  }
  absl::flat_hash_set<const yrpp::TechnoTypeClass*> fakes;
  for (size_t i : slots_)
    if (i < types.size() && types[i]) fakes.insert(types[i]);

  const auto houses = Live(*yrpp::HouseClass::Array);
  const auto countries = Live(*yrpp::HouseTypeClass::Array);
  const auto* player = yrpp::HouseClass::CurrentPlayer.get();
  absl::flat_hash_set<const yrpp::HouseClass*> enemies, hazards;
  if (player && std::ranges::contains(houses, player) && player->Type &&
      std::ranges::contains(countries, player->Type) && !player->IsObserver()) {
    for (auto* h : houses) {
      if (!h || h == player || !h->Type || !std::ranges::contains(countries, h->Type) ||
          h->IsObserver() || player->IsAlliedWith(h)) continue;
      hazards.insert(h);
      if (!h->IsNeutral()) enemies.insert(h);
    }
  }
  const auto visible = [reveal](const yrpp::TechnoClass* obj) {
    if (reveal) return true;
    auto* cell = obj->GetCell();
    return cell && !cell->IsShrouded() && !cell->IsFogged();
  };
  const auto project = [view](const yrpp::CoordStruct& coord) {
    yrpp::Point2D p{};
    view->CoordsToClient(coord, &p);
    return intent::Point{p.X + view->TacticalPos.X, p.Y + view->TacticalPos.Y};
  };
  const auto mark = [&](intent::Point p, int lift) {
    const intent::DecoyMark marker{p.x, p.y, lift};
    if (!std::ranges::contains(badges_, marker)) badges_.push_back(marker);
  };
  const auto warn = [&](intent::Point p, disguise::Role role) {
    alerts_.push_back({p.x, p.y, &disguise::GetLabel(role)});
  };

  const auto weapons = Live(*yrpp::WeaponTypeClass::Array);
  absl::flat_hash_set<const yrpp::BuildingTypeClass*> traps, pillboxes;
  for (const auto* t : Live(*yrpp::BuildingTypeClass::Array)) {
    if (!t || !t->Cloakable) continue;
    if (decoy::Pillbox({t->Cloakable, t->RadarInvisible, t->Selectable,
                        t->Insignificant, t->BaseNormal, t->IsBaseDefense})) {
      pillboxes.insert(t);
      continue;
    }
    if (!t->Insignificant || t->Selectable || t->BaseNormal) continue;
    for (int i = 0; i < std::clamp(t->WeaponCount, 2, int(t->MaxWeapons)); ++i) {
      const auto* w = t->GetWeapon(i, false).WeaponType;
      if (!w || !std::ranges::contains(weapons, w)) continue;
      if (decoy::Trap({t->Cloakable, t->Insignificant, t->Selectable, t->BaseNormal,
                       t->IsBaseDefense, t->SensorArray, w->AreaFire,
                       w->NeverUse || w->Camera, w->Damage, w->Range})) {
        traps.insert(t);
        break;
      }
    }
  }
  for (const auto* b : Live(*yrpp::BuildingClass::Array)) {
    if (!b || !b->Type || !b->IsOnMap || !b->IsAlive || b->InLimbo ||
        b->Health <= 0 || b->IsSinking || b->IsCrashing) continue;
    const bool fake = fakes.contains(b->Type);
    const bool trap = traps.contains(b->Type) && hazards.contains(b->Owner);
    const bool pillbox = pillboxes.contains(b->Type) && enemies.contains(b->Owner);
    const bool deployed = enemies.contains(b->Owner) && hidden::IsHiddenDeployment(b);
    if ((!fake && !trap && !pillbox && !deployed) ||
        b->Type->InvisibleInGame || !visible(b)) continue;
    auto center = b->GetCenterCoords();
    center.Z = b->Location.Z;
    const auto p = project(center);
    if (fake) mark(p, 12 + 15 * std::clamp(b->Type->Height, 1, 20));
    if (trap) warn(p, disguise::Role::Trap);
    if (pillbox && !fake) warn(p, disguise::Role::Pillbox);
    if (deployed && !fake && !trap && !pillbox) {
      static constexpr disguise::Label marker{.accent = 0x07FF, .compact = true};
      alerts_.push_back({p.x, p.y, &marker});
    }
  }

  const auto unit_types = Live(*yrpp::UnitTypeClass::Array);
  const auto mobile = [&](const auto* u, bool vehicle) {
    if (!u || !u->Type || !u->IsAlive || u->Health <= 0 || u->InLimbo ||
        u->Transporter || u->IsSinking || u->IsCrashing || u->BeingWarpedOut ||
        u->WarpingOut) return;
    const bool fake = fakes.contains(u->Type);
    const bool tunnel = vehicle && !u->IsOnMap && enemies.contains(u->Owner) &&
        std::ranges::contains(unit_types, static_cast<const yrpp::TechnoTypeClass*>(u->Type)) &&
        u->InWhichLayer() == yrpp::Layer::Underground;
    if ((!fake && !tunnel) || (!u->IsOnMap && !tunnel) || !visible(u)) return;
    const auto p = project(u->GetRenderCoords());
    if (fake) mark(p, 26);
    else if (tunnel) warn(p, disguise::Role::Tunnel);
  };
  for (const auto* u : Live(*yrpp::UnitClass::Array)) mobile(u, true);
  if (!fakes.empty()) {
    for (const auto* u : Live(*yrpp::InfantryClass::Array)) mobile(u, false);
    for (const auto* u : Live(*yrpp::AircraftClass::Array)) mobile(u, false);
  }
}

}
