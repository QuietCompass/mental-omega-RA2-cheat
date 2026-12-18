#include "backend/features/intent_lines.h"

#include <algorithm>
#include "backend/features/cell_index.h"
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
  bool siege = false;
  int range = 0;
};

// One cache per Sample. These are merged game types, including temporary
// campaign entries. No table, pointer or result survives the sampling pass.
class GroundRoles {
 public:
  explicit GroundRoles(const absl::flat_hash_set<const yrpp::TechnoTypeClass*>& types)
      : types_(types) {}

  GroundRole Inspect(const yrpp::TechnoTypeClass& type, bool elite) {
    auto& by_rank = results_[elite ? 1 : 0];
    if (auto it = by_rank.find(&type); it != by_rank.end()) return it->second;
    auto role = Scan(type, elite, false);
    // A mobile unit can carry only a placeholder before deploying. Resolve
    // exactly one validated building form, without following reverse links.
    const auto* form = type.DeploysInto;
    if (!role.siege && role.range <= intent::kLongRange && form &&
        types_.contains(form) && form->WhatAmI() == yrpp::AbstractType::BuildingType)
      role.siege = Scan(*form, elite, true).siege;
    by_rank.emplace(&type, role);
    return role;
  }

 private:
  bool StructureFocus(const yrpp::WarheadTypeClass* effect) {
    if (const auto it = focus_.find(effect); it != focus_.end()) return it->second;
    if (!yrpp::RulesClass::Instance.get()) return false;
    // The native fastcall is a pure arithmetic query (ret 8). It uses
    // Ares's active armor coefficients, unlike the legacy Verses array.
    // No map target is passed and no damage event is generated.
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

  GroundRole Scan(const yrpp::TechnoTypeClass& type, bool elite, bool deployed) {
    if (type.Category == yrpp::Category::LRFS) return {.siege = true};
    GroundRole role;
    const bool deploy_to_fire = type.WhatAmI() == yrpp::AbstractType::UnitType &&
        static_cast<const yrpp::UnitTypeClass&>(type).DeployToFire;
    const int count = std::clamp(type.WeaponCount, 2, int(type.MaxWeapons));
    for (int i = 0; i < count; ++i) {
      const auto* item = type.GetWeapon(i, elite).WeaponType;
      if (elite && !item) item = type.GetWeapon(i, false).WeaponType;
      if (!item || !weapons_.contains(item)) continue;
      // Preserve the independent >10-cell filter, even for air-only slots.
      if (!deployed) {
        role.range = std::max(role.range, item->Range);
        if (role.range > intent::kLongRange) break;
      }
      if (type.LandTargeting == yrpp::LandTargetingType::Land_Not_OK ||
          item->NeverUse || item->Camera || item->Range <= 0) continue;
      const auto* shot = item->Projectile;
      const auto* effect = item->Warhead;
      if (!shot || !shots_.contains(shot) || !shot->AG ||
          !effect || !effects_.contains(effect)) continue;
      const bool missile = item->Spawner && type.Spawns && types_.contains(type.Spawns) &&
          type.Spawns->WhatAmI() == yrpp::AbstractType::AircraftType &&
          type.Spawns->MissileSpawn;
      const intent::SiegeSlot slot{
          .range = item->Range,
          .ground_attack = item->Damage > 0 || missile,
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
      if (intent::SiegeSlotMatches(slot, deploy_to_fire, deployed,
                                   slot.ground_attack && StructureFocus(effect))) {
        role.siege = true;
        break;
      }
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

bool Matches(const yrpp::TechnoClass& object, const yrpp::TechnoTypeClass& type,
             bool mobile, GroundRoles& roles) {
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
  const auto role = air || naval ? GroundRole{}
                                 : roles.Inspect(type, object.Veterancy.IsElite());
  return intent::Eligible({true, air, naval, role.siege, role.range});
}

Point Project(const yrpp::TacticalClass& view, const yrpp::CoordStruct& coord) {
  static_assert(offsetof(yrpp::TacticalClass, TacticalPos) == 0xB0);
  yrpp::Point2D point{};
  // The supported build writes both coordinates before its viewport test.
  // Retain off-screen endpoints, including segments crossing the entire view.
  view.CoordsToClient(coord, &point);
  return {point.X + view.TacticalPos.X, point.Y + view.TacticalPos.Y};
}

struct Pending {
  Point start;
  Reference target, destination;
};

void Sample(std::vector<intent::Line>& lines) {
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
  if (units.empty() || types.empty()) return;
  const absl::flat_hash_set<const yrpp::TechnoTypeClass*> valid(types.begin(), types.end());
  GroundRoles roles(valid);
  std::vector<Pending> requests;
  absl::flat_hash_map<Reference, std::optional<Point>> endpoints;
  for (const auto* unit : units) {
    if (!Alive(unit) || !enemies.contains(unit->Owner)) continue;
    const bool mobile = (unit->AbstractFlags & yrpp::AbstractFlags::Foot) !=
                        yrpp::AbstractFlags::None;
    const auto* dest = mobile ? static_cast<const yrpp::FootClass*>(unit)->Destination : nullptr;
    const auto* target = unit->Target;
    if (!target && !dest) continue;
    const auto* type = unit->GetTechnoType();
    if (!type || !valid.contains(type) || !Matches(*unit, *type, mobile, roles)) continue;
    requests.push_back({Project(*view, unit->GetRenderCoords()), target, dest});
    if (target) endpoints.try_emplace(target);
    if (dest) endpoints.try_emplace(dest);
  }
  if (requests.empty()) return;

  // Compare indirect references against this tick's object and cell arrays.
  // Never dispatch a virtual call through an unverified target pointer.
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
    // New cells in a reused table are rare. Fall back once per sample.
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
  for (const auto& item : requests)
    intent::Append(lines, item.start, point(item.target), point(item.destination));
}
}  // namespace

void IntentLines::Clear() noexcept {
  lines_.clear();
  epoch_ = 0;
  next_ = {};
}

void IntentLines::Update(bool enabled, uint64_t epoch) {
  if (!enabled || !epoch) {
    Clear();
    return;
  }
  const auto now = std::chrono::steady_clock::now();
  if (epoch_ == epoch && now < next_) return;
  lines_.clear();
  epoch_ = epoch;
  next_ = now + std::chrono::milliseconds(45);
  Sample(lines_);
}

void IntentLines::Draw(yrpp::DSurface* surface,
                       std::span<const intent::Marker> markers,
                       std::span<const intent::Point> badges,
                       std::span<const intent::Bar> bars,
                       std::span<const disguise::Badge> alerts) const noexcept {
  if ((lines_.empty() && markers.empty() && badges.empty() && bars.empty() &&
       alerts.empty()) ||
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
                  rgb565, lines_, markers, badges, bars, alerts);
  }
  surface->Unlock();
}

}  // namespace yrtr::backend::features
