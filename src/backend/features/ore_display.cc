#include "backend/features/ore_display.h"

#include "backend/features/battlefield_pick.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "HouseTypeClass.h"
#include "OverlayTypeClass.h"
#include "RulesClass.h"
#include "TiberiumClass.h"
#include "WWMouseClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features::ore {

void Hover::Clear() noexcept {
  visible_ = false;
  epoch_ = 0;
  frame_ = key_ = -1;
  next_ = {};
  survey_.Clear();
}

void Hover::Update(bool enabled, uint32_t epoch, bool reveal, OverlayBox blocked) {
  using namespace yrpp;
  using movement::Live;
  if (!enabled || !epoch) return Clear();
  const int frame = Unsorted::CurrentFrame;
  if (epoch != epoch_ || reveal != reveal_ || frame < frame_) Clear();
  const RectangleStruct& bounds = DSurface::ViewBounds;
  auto* mouse = WWMouseClass::Instance.get();
  if (!mouse) return Clear();
  const int mx = mouse->GetX(), my = mouse->GetY();
  if (blocked.Contains(mx, my)) return Clear();
  const auto pick = battlefield::Pick(mx, my);
  if (!pick) return Clear();

  const auto overlays = Live(*OverlayTypeClass::Array);
  const auto minerals = Live(*TiberiumClass::Array);
  const auto read = [&](Cell pos) -> int {
    auto* c = movement::Lookup(pos);
    if (!c || c->OverlayTypeIndex < 0 || c->OverlayTypeIndex >= std::ssize(overlays))
      return 0;
    const auto* overlay = overlays[c->OverlayTypeIndex];
    if (!overlay || !overlay->Tiberium ||
        (!reveal && (c->IsShrouded() || c->IsFogged()))) return 0;
    const int type = c->GetContainedTiberiumIndex();
    if (type < 0 || type >= std::ssize(minerals) || !minerals[type] ||
        minerals[type]->Value <= 0) return 0;
    // Native value includes OverlayData + 1 mineral units. Do not apply
    // the quantity a second time or assume a particular overlay index.
    return c->GetContainedTiberiumValue();
  };
  const int value = read(*pick);
  if (value <= 0) return Clear();
  const auto* player = HouseClass::CurrentPlayer.get();
  const auto* rules = RulesClass::Instance.get();
  if (!player || !rules || !std::ranges::contains(Live(*HouseClass::Array), player) ||
      !player->Type || !std::ranges::contains(Live(*HouseTypeClass::Array), player->Type))
    return Clear();

  const auto now = std::chrono::steady_clock::now();
  if (!survey_.Contains(*pick) || (pick->Key() == key_ && value != value_)) {
    survey_.Start(*pick, value);
  } else if (survey_.Ready() && now >= next_) {
    survey_.Refresh(*pick, value);
  }
  if (!survey_.Ready()) {
    survey_.Step(read);
    if (survey_.Ready()) next_ = now + std::chrono::milliseconds(250);
  }
  // Use the house's live count, rather than counting buildings by ID.
  const auto price = Price(value, survey_.Total(), player->Type->IncomeMult,
                           player->NumOrePurifiers, rules->PurifierBonus);
  if (!price || bounds.Width < price->Width() || bounds.Height < price->Height())
    return Clear();
  epoch_ = epoch;
  frame_ = frame;
  reveal_ = reveal;
  key_ = pick->Key();
  value_ = value;
  x_ = Place(mx, bounds.X, bounds.Width, price->Width());
  y_ = Place(my, bounds.Y, bounds.Height, price->Height());
  canvas_.Prepare(OverlayFrame{.ore_tip = price});
  visible_ = true;
}

}  // namespace yrtr::backend::features::ore
