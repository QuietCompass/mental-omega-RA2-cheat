#include "backend/features/crate_display.h"

#include "base/windows_shit.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include <objbase.h>
#include "MapClass.h"
#include "OverlayTypeClass.h"
#include "RulesClass.h"
#include "SessionClass.h"
#include "TacticalClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {

// On the supported English 1.001 build, CollectCrate compares the unsigned
// overlay byte against the 19 powerups before sampling cumulative weights.
// Squad is normalized to Money before the reward dispatch. Do not run that
// logic here: even looking ahead with the game RNG would affect the session.
crate::Kind crate::Decode(unsigned data) noexcept {
  using P = yrpp::Powerup;
  if (data > static_cast<unsigned>(P::Pod)) return Kind::Random;
  switch (static_cast<P>(data)) {
    case P::Money: case P::Squad: return Kind::Money;
    case P::Unit: return Kind::Unit;
    case P::HealBase: return Kind::Heal;
    case P::Cloak: return Kind::Cloak;
    case P::Explosion: case P::Napalm: case P::IonStorm: case P::Gas:
      return Kind::Danger;
    case P::Darkness: return Kind::Darkness;
    case P::Reveal: return Kind::Reveal;
    case P::Armor: return Kind::Armor;
    case P::Speed: return Kind::Speed;
    case P::Firepower: return Kind::Firepower;
    case P::Invulnerability: return Kind::Shield;
    case P::Veteran: return Kind::Veteran;
    default: return Kind::Other;
  }
}

void CrateDisplay::Clear() noexcept {
  epoch_ = 0;
  frame_ = -1;
  locations_.Clear();
  items_.clear();
}

void CrateDisplay::Update(bool enabled, uint64_t epoch, bool reveal) {
  using namespace yrpp;
  static_assert(offsetof(MapClass, Crates) == 0x158 && sizeof(Crate) == 16);
  static_assert(offsetof(Crate, Location) == 12 && offsetof(CellClass, OverlayData) == 0x11E);
  static_assert(offsetof(OverlayTypeClass, Crate) == 0x2AA);
  static_assert(offsetof(RulesClass, WoodCrateImg) == 0xF8 &&
                offsetof(RulesClass, CrateImg) == 0xFC &&
                offsetof(RulesClass, WaterCrateImg) == 0x100);
  static_assert(offsetof(RulesClass, SilverCrate) == 0x1464 &&
                offsetof(RulesClass, WoodCrate) == 0x1468 &&
                offsetof(RulesClass, WaterCrate) == 0x146C);
  const int frame = Unsorted::CurrentFrame;
  if (epoch != epoch_ || frame < frame_) Clear();
  if (!enabled || !epoch || frame < 0) {
    items_.clear();
    frame_ = -1;
    return;
  }
  if (frame == frame_ && reveal == reveal_) return;
  items_.clear();
  const auto* map = MapClass::Instance.get();
  const auto* view = TacticalClass::Instance.get();
  const auto& types = *OverlayTypeClass::Array;
  if (!map || !view || !types.IsInitialized || !types.Items || types.Count <= 0 ||
      types.Count > types.Capacity || types.Count > 65536 ||
      !map->Cells.IsInitialized || !map->Cells.Items || map->Cells.Capacity <= 0)
    return Clear();
  epoch_ = epoch;
  frame_ = frame;
  reveal_ = reveal;
  const int count = std::min(map->Cells.Capacity, int(MapClass::MaxCells));
  const auto is_crate = [&](int key) {
    const auto* cell = map->Cells.Items[key];
    if (!cell || cell->OverlayTypeIndex < 0 || cell->OverlayTypeIndex >= types.Count)
      return false;
    const auto* type = types.Items[cell->OverlayTypeIndex];
    return type && type->Crate && cell->MapCoords.X == key % 512 &&
           cell->MapCoords.Y == key / 512;
  };
  const auto* rules = RulesClass::Instance.get();
  const bool campaign = SessionClass::IsCampaign();
  for (const int key : locations_.Sample(map->Crates, count, is_crate)) {
    auto* cell = map->Cells.Items[key];
    if (!map->IsWithinUsableArea(cell->MapCoords, false) ||
        (!reveal && (cell->IsShrouded() || cell->IsFogged()))) continue;
    unsigned data = cell->OverlayData;
    // The campaign zero tag resolves through the image rules in this order.
    // In MO the silver and wooden images can refer to the same overlay.
    if (campaign && !data && rules) {
      const auto* type = types.Items[cell->OverlayTypeIndex];
      if (type == rules->CrateImg) data = static_cast<unsigned>(rules->SilverCrate);
      if (type == rules->WoodCrateImg) data = static_cast<unsigned>(rules->WoodCrate);
      if (type == rules->WaterCrateImg) data = static_cast<unsigned>(rules->WaterCrate);
    }
    Point2D p{};
    view->CoordsToClient(cell->GetCoordsWithBridge(), &p);
    items_.push_back({p.X + view->TacticalPos.X, p.Y + view->TacticalPos.Y,
                      &crate::GetLabel(crate::Decode(data))});
  }
}
}  // namespace yrtr::backend::features
