#include "backend/features/local_radar.h"

#include <cstddef>
#include <cstring>
#include "backend/features/live_index.h"
#include "backend/features/native_move.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "absl/container/flat_hash_set.h"
#include "BuildingClass.h"
#include "Drawing.h"
#include "HouseTypeClass.h"
#include "RadarClass.h"
#include "Unsorted.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {
namespace {
using namespace yrpp;
using movement::Live;
using minimap::Dot;
using minimap::View;

constexpr uintptr_t kRebuild = 0x657CE0;
constexpr uintptr_t kDirtyPoint = 0x6562D0;
constexpr uintptr_t kRequestDraw = 0x656E90;
static_assert(offsetof(RadarClass, unknown_121C) == 0x121C);
static_assert(offsetof(RadarClass, unknown_1220) == 0x1220);
static_assert(offsetof(RadarClass, unknown_1258) == 0x1258);
static_assert(offsetof(RadarClass, unknown_1274) == 0x1274);
static_assert(offsetof(RadarClass, RadarSizeFactor) == 0x1488);
static_assert(offsetof(RadarClass, minimap_rect_149C) == 0x149C);
static_assert(offsetof(HouseClass, Color) == 0x56F9);

bool Compatible() {
  constexpr uint8_t rebuild[] = {0x83,0xEC,0x24,0x85,0xC0,0x53,0x55,0x56,0x57,0x8B,0xF9};
  constexpr uint8_t dirty[] = {0x53,0x8B,0x5C,0x24,0x08,0x57,0x8B,0xF9,0x83,0x3B,0x00};
  constexpr uint8_t draw[] = {0x8A,0x91,0xDA,0x14,0,0,0xB8,1,0,0,0,0x84,0xD2};
  return !std::memcmp(reinterpret_cast<const void*>(kRebuild + 5), rebuild, sizeof(rebuild)) &&
         !std::memcmp(reinterpret_cast<const void*>(kDirtyPoint), dirty, sizeof(dirty)) &&
         !std::memcmp(reinterpret_cast<const void*>(kRequestDraw), draw, sizeof(draw));
}

View CurrentView(const RadarClass& radar, uint32_t epoch, uint32_t house) {
  const auto& r = radar.minimap_rect_149C;
  return {epoch, house, radar.unknown_121C, radar.unknown_1220, r.Width, r.Height,
          int(radar.unknown_1490), int(radar.unknown_1498), radar.RadarSizeFactor};
}

bool Fits(const View& view, uintptr_t address) {
  auto* surface = reinterpret_cast<Surface*>(address);
  return surface->GetWidth() == view.width && surface->GetHeight() == view.height;
}

void Collect(const View& view, std::vector<Dot>& marks) {
  const auto countries = Live(*HouseTypeClass::Array);
  absl::flat_hash_set<const HouseClass*> players;
  for (const auto* h : Live(*HouseClass::Array)) {
    if (h && h->Type && std::ranges::contains(countries, h->Type) &&
        !h->IsNeutral() && !h->IsObserver()) players.insert(h);
  }
  const auto& types = *TechnoTypeClass::Array;
  const auto& buildings = *BuildingTypeClass::Array;
  for (const auto* u : Live(*TechnoClass::Array)) {
    if (!u || !minimap::Present(*u) || !players.contains(u->Owner)) continue;
    const bool cloaked = u->CloakState != CloakState::Uncloaked;
    const auto* type = u->GetTechnoType();
    if (!LiveContains(types, type)) continue;
    const auto kind = u->WhatAmI();
    const bool underground = kind == AbstractType::Unit && u->InWhichLayer() == Layer::Underground;
    if (!u->IsOnMap && !underground) continue;
    const bool building = kind == AbstractType::Building;
    if (building) {
      const auto* b = static_cast<const BuildingClass*>(u);
      if (!b->Type || b->Type != type || !LiveContains(buildings, b->Type) ||
          b->Type->InvisibleInGame) continue;
    } else if (kind != AbstractType::Unit && kind != AbstractType::Infantry &&
               kind != AbstractType::Aircraft) continue;
    if (type->Insignificant && !cloaked && !underground && !type->Selectable) continue;
    bool obscured = false;
    if (!u->IsRadarTracked && !cloaked && !underground && !type->RadarInvisible) {
      auto* cell = u->GetCell();
      obscured = cell && (cell->IsShrouded() || cell->IsFogged());
    }
    if (!minimap::Supplement(cloaked, underground, type->RadarInvisible, u->IsRadarTracked,
                             obscured)) continue;
    const auto pos = building ? u->GetCenterCoords() : u->Location;
    if (auto dot = view.Project(pos.X, pos.Y, Drawing::RGB_To_Int(u->Owner->Color)))
      marks.push_back(*dot);
  }
}
}

void LocalRadar::UpdateMap(uint32_t epoch, uint32_t current_house, bool enabled) {
  using namespace yrpp;
  static const bool supported = Compatible();
  auto* radar = RadarClass::Instance.get();
  const auto view = CurrentView(*radar, epoch, current_house);
  const int frame = Unsorted::CurrentFrame;
  const bool resume = active_ != this;
  active_ = nullptr;
  if (!supported || !Game::hWnd || !view.Valid() || !radar->unknown_1258 ||
      !radar->unknown_1274 || !Fits(view, view.surface) || !Fits(view, view.terrain)) return;
  const auto refresh = [&] {
    reinterpret_cast<void(__thiscall*)(RadarClass*)>(kRebuild)(radar);
    reinterpret_cast<void(__thiscall*)(RadarClass*, bool)>(kRequestDraw)(radar, true);
  };
  if (!enabled) {
    map_.Hide(refresh);
    return;
  }
  if (!radar->IsAvailableNow) return;
  if (resume) map_.view = {};
  if (map_.view != view || map_.frame != frame) {
    map_.Update(view, frame, Collect, refresh, [&](const Dot& dot) {
      Point2D point{dot.x, dot.y};
      reinterpret_cast<void(__thiscall*)(RadarClass*, const Point2D*)>(kDirtyPoint)(radar, &point);
    });
  }
  active_ = this;
}

void LocalRadar::DrawMarkers() noexcept {
  using namespace yrpp;
  if (!active_ || !Game::IsActive) return;
  const auto& map = active_->map_;
  const auto* player = HouseClass::CurrentPlayer.get();
  const auto* radar = RadarClass::Instance.get();
  if (!player || map.dots.empty() || !radar->IsAvailableNow || Unsorted::CurrentFrame < map.frame ||
      CurrentView(*radar, map.view.epoch, player->UniqueID) != map.view ||
      !Fits(map.view, map.view.surface)) return;
  auto* surface = reinterpret_cast<Surface*>(map.view.surface);
  for (const auto& dot : map.dots) {
    Point2D point{dot.x, dot.y};
    surface->SetPixel(&point, dot.color);
  }
}

}
