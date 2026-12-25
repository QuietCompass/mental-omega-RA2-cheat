#include "backend/features/ballistic_display.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>
#include <optional>

#include "backend/features/ballistics.h"
#include "backend/features/battlefield_pick.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "absl/container/flat_hash_set.h"
#include "BulletClass.h"
#include "HouseTypeClass.h"
#include "RulesClass.h"
#include "WWMouseClass.h"
#include "WarheadTypeClass.h"
#include "WeaponTypeClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features::arc {
namespace {
using namespace yrpp;
using movement::Live;
using movement::Lookup;

Coord Read(const CoordStruct& p) { return {p.X, p.Y, p.Z}; }

bool Known(CellClass* at, bool reveal) {
  return at && (reveal || (!at->IsShrouded() && !at->IsFogged()));
}

CellClass* At(Coord p) {
  return Valid(p) ? Lookup({p.x / cell, p.y / cell}) : nullptr;
}

template<class T>
auto Registered() {
  const auto live = Live(*T::Array);
  return absl::flat_hash_set<const T*>(live.begin(), live.end());
}

bool Ballistic(const BulletTypeClass& b) {
  return Supported(b.Arcing, b.Inviso, b.ROT, b.Vertical, b.Dropping, b.Level);
}

double Gravity(const BulletTypeClass& b, int g) {
  return b.Floater ? g * 0.5 : double(g);
}

struct Terrain {
  const MapClass* map;
  bool reveal;

  // Shared by all trajectories in this update only. Never cache a ramp
  // height or a cell pointer, even when adjacent frames use the same map.
  struct Sample { int key = -1; Ground ground{}; };
  mutable std::array<Sample, 256> flat{};

  std::optional<Ground> operator()(Coord p) const {
    const int key = (p.y / cell) * 512 + p.x / cell;
    auto& sample = flat[(uint32_t(key) * 2654435761u) >> 24];
    if (sample.key == key) return sample.ground;
    auto* at = At(p);
    if (!at) return {};
    // Read sub-cell ramp heights. A bridge can be crossed above or below.
    const Ground result{map->GetCellFloorHeight({p.x, p.y, p.z}),
                        at->ContainsBridge() ? CellClass::BridgeHeight : 0};
    if (!at->SlopeIndex) sample = {key, result};
    return result;
  }

  std::optional<Coord> Center(int x, int y) const {
    auto* at = Lookup({x, y});
    if (!Known(at, reveal)) return {};
    return Read(at->GetCoordsWithBridge());
  }

  bool Visible(Coord p) const { return Known(At(p), reveal); }
};

Mark Project(const TacticalClass& view, Coord pos, Symbol kind, int radius = 0,
             bool scattered = false) {
  Point2D pixel{};
  view.CoordsToClient({pos.x, pos.y, pos.z}, &pixel);
  return {pixel.X + view.TacticalPos.X, pixel.Y + view.TacticalPos.Y,
          kind, radius, scattered};
}

int Radius(const WarheadTypeClass* h) {
  // A horizontal circle of one map cell projects to a 42 x 21 px radius.
  const double spread = h ? h->CellSpread : 0;
  return std::isfinite(spread) ? int(std::clamp(42.43 * spread, 0., 192.)) : 0;
}

void Track(const TacticalClass& view, const Terrain& terrain, int gravity,
           std::vector<Mark>& marks) {
  const auto bullets = Live(*BulletClass::Array);
  if (bullets.empty()) return;
  const auto types = Live(*BulletTypeClass::Array);
  const auto units = Live(*TechnoClass::Array);
  const auto houses = Live(*HouseClass::Array);
  const auto countries = Live(*HouseTypeClass::Array);
  const auto warheads = Live(*WarheadTypeClass::Array);
  const auto* player = HouseClass::CurrentPlayer.get();
  if (!player || !std::ranges::contains(houses, player)) return;
  // Avoid rescanning the entire unit array per shell during barrages.
  std::optional<absl::flat_hash_set<const TechnoClass*>> sources;
  size_t queried = 0;
  const auto live_source = [&](const TechnoClass* source) {
    if (++queried == 24) sources.emplace(units.begin(), units.end());
    return sources ? sources->contains(source) : std::ranges::contains(units, source);
  };
  // Resolve only live sources. A round may outlive the unit that fired it.
  for (const auto* b : bullets) {
    if (!b || !b->IsAlive || b->InLimbo || !b->Type ||
        !std::ranges::contains(types, b->Type) || !Ballistic(*b->Type)) continue;
    const auto p = Read(b->Location);
    if (!terrain.Visible(p)) continue;
    const auto& v = b->Velocity;
    const auto hit = Predict(p, {v.X, v.Y, v.Z}, Gravity(*b->Type, gravity), terrain);
    if (!hit || !terrain.Visible(hit->at)) continue;
    Symbol symbol = Symbol::Other;
    if (b->Owner && live_source(b->Owner)) {
      const auto* owner = b->Owner->Owner;
      if (owner && std::ranges::contains(houses, owner) && owner->Type &&
          std::ranges::contains(countries, owner->Type)) {
        if (owner == player || player->IsAlliedWith(owner)) symbol = Symbol::Friendly;
        else if (!owner->IsNeutral() && !owner->IsObserver() && !player->IsObserver())
          symbol = Symbol::Enemy;
      }
    }
    const auto* effect = b->WH && std::ranges::contains(warheads, b->WH) ? b->WH : nullptr;
    const auto mark = Project(view, hit->at, symbol, Radius(effect),
                              b->Type->Cluster > 1 || b->Type->Airburst);
    marks.push_back(mark);
  }
  // Merge identical reticles and draw hostile rounds last at shared impacts.
  const auto key = [](const Mark& m) {
    return std::tuple{m.kind == Symbol::Enemy, m.kind, m.x, m.y, m.radius, m.scattered};
  };
  std::ranges::sort(marks, {}, key);
  marks.erase(std::ranges::unique(marks, {}, key).begin(), marks.end());
}

void Preview(const TacticalClass& view, const Terrain& terrain, int gravity,
             coast::Cell cursor, std::vector<Mark>& marks) {
  auto* dest = Lookup(cursor);
  if (!Known(dest, terrain.reveal)) return;
  const auto selected = Live(ObjectClass::CurrentObjects.get());
  if (selected.empty()) return;
  const auto target = Read(dest->GetCoordsWithBridge());
  const auto active = Live(*TechnoClass::Array);
  const auto types = Registered<TechnoTypeClass>();
  const auto weapons = Registered<WeaponTypeClass>();
  const auto shots = Registered<BulletTypeClass>();
  const auto effects = Registered<WarheadTypeClass>();
  const auto houses = Live(*HouseClass::Array);
  const auto* player = HouseClass::CurrentPlayer.get();
  if (!player || !std::ranges::contains(houses, player)) return;
  const absl::flat_hash_set<const ObjectClass*> wanted(selected.begin(), selected.end());
  std::vector<Gun> guns;
  double score = 0;
  for (const auto* u : active) {
    if (!u || !wanted.contains(u) || !u->IsAlive || !u->IsOnMap || u->InLimbo ||
        u->Transporter || u->Health <= 0 || u->IsCrashing || u->IsSinking ||
        u->BeingWarpedOut || u->WarpingOut || !u->Owner ||
        !std::ranges::contains(houses, u->Owner)) continue;
    const auto* type = u->GetTechnoType();
    if (!type || !types.contains(type)) continue;
    // Resolve the current force-ground slot, including elite and alternate
    // weapons. Never fall back to an unrelated secondary or beacon weapon.
    const int slot = u->SelectWeapon(dest);
    if (slot < 0 || slot >= TechnoTypeClass::MaxWeapons) continue;
    const auto* mount = u->GetWeapon(slot);
    const auto* w = mount ? mount->WeaponType : nullptr;
    if (!w || !weapons.contains(w) || w->Camera || w->NeverUse || !w->Projectile ||
        !shots.contains(w->Projectile) || !w->Projectile->AG ||
        !Ballistic(*w->Projectile) || !w->Warhead || !effects.contains(w->Warhead)) continue;
    const auto center = Read(u->GetCenterCoords());
    if (!terrain.Visible(center)) continue;
    CoordStruct muzzle{};
    u->GetFLH(&muzzle, slot, CoordStruct::Empty);
    Gun gun{center, Read(muzzle), w->MinimumRange, u->GetWeaponRange(slot),
            Gravity(*w->Projectile, gravity), w->Lobber};
    if (!Valid(gun.muzzle)) continue;
    // Native FLH includes the current turret angle. Isolate its fixed pivot
    // for axial barrels. Side mounts and omni-fire keep the measured FLH.
    const int forward = mount->FLH.X;
    if (forward > 0 && forward <= 32*cell && !mount->FLH.Y && !w->OmniFire &&
        u->HasTurret()) {
      const double angle = u->TurretFacing().GetRadian<32>();
      gun.barrel = forward;
      gun.muzzle.x -= int(std::round(forward * std::cos(angle)));
      gun.muzzle.y += int(std::round(forward * std::sin(angle)));
    }
    const auto v = Launch(gun, target);
    if (!v) continue;
    const size_t start = marks.size();
    const auto hit = Predict(Origin(gun, target), *v, gun.gravity, terrain, [&](Coord p) {
      if (terrain.reveal || terrain.Visible(p)) marks.push_back(Project(view, p, Symbol::Path));
    });
    if (!hit || !terrain.Visible(hit->at)) {
      marks.resize(start);
      continue;
    }
    guns.push_back(gun);
    score += Error(hit->at, target);
    const auto* b = w->Projectile;
    marks.push_back(Project(view, hit->at, Symbol::Estimate, Radius(w->Warhead),
                            b->Inaccurate || b->Cluster > 1 || b->Airburst));
  }
  if (guns.empty()) return;
  const auto aim = Recommend(guns, target, score, terrain,
      [&](int x, int y) { return terrain.Center(x, y); },
      [&](Coord p) { return terrain.reveal || terrain.Visible(p); });
  marks.push_back(Project(view, target, Symbol::Target));
  marks.push_back(Project(view, aim, Symbol::Aim));
}

}  // namespace

void Display::Clear() noexcept {
  epoch_ = 0;
  cursor_ = frame_ = -1;
  next_ = {};
  flight_.clear();
  preview_.clear();
  marks_.clear();
}

void Display::Update(bool enabled, uint64_t epoch, bool reveal, bool preview) {
  if (!enabled || !epoch) return Clear();
  const int frame = yrpp::Unsorted::CurrentFrame;
  if (epoch_ != epoch || reveal_ != reveal || frame < frame_) Clear();
  epoch_ = epoch;
  reveal_ = reveal;
  const auto* view = yrpp::TacticalClass::Instance.get();
  const auto* rules = yrpp::RulesClass::Instance.get();
  const auto* map = yrpp::MapClass::Instance.get();
  if (!view || !map || !rules || rules->Gravity <= 0) return Clear();
  std::optional<coast::Cell> pick;
  if (preview && battlefield::PlainMap() && !Live(yrpp::ObjectClass::CurrentObjects.get()).empty()) {
    if (auto* mouse = yrpp::WWMouseClass::Instance.get())
      pick = battlefield::Pick(mouse->GetX(), mouse->GetY());
  }
  const int key = pick ? pick->Key() : -1;
  const auto now = std::chrono::steady_clock::now();
  const bool refresh = key != cursor_ || (pick && now >= next_);
  if (!refresh && frame == frame_) return;
  const Terrain terrain{map, reveal};
  if (refresh) {
    cursor_ = key;
    preview_.clear();
    next_ = now + std::chrono::milliseconds(80);
    if (pick) Preview(*view, terrain, rules->Gravity, *pick, preview_);
  }
  if (frame != frame_) {
    frame_ = frame;
    flight_.clear();
    Track(*view, terrain, rules->Gravity, flight_);
  }
  marks_ = preview_;
  marks_.insert(marks_.end(), flight_.begin(), flight_.end());
}

}  // namespace yrtr::backend::features::arc
