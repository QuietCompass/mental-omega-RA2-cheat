#include "backend/features/disguise_badges.h"

#include <algorithm>
#include "base/windows_shit.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include <objbase.h>
#include "absl/container/flat_hash_set.h"
#include "HouseClass.h"
#include "HouseTypeClass.h"
#include "InfantryClass.h"
#include "CellClass.h"
#include "TacticalClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features::disguise {
namespace {

template <class T>
std::span<T* const> Live(const yrpp::DynamicVectorClass<T*>& list) {
  if (!list.IsInitialized || !list.Items || list.Count <= 0 ||
      list.Count > list.Capacity || list.Count > 65536) return {};
  return {list.Items, static_cast<size_t>(list.Count)};
}

}  // namespace

void Badges::Clear() noexcept {
  items_.clear();
  epoch_ = 0;
  next_ = {};
}

void Badges::Update(bool enabled, uint64_t epoch, bool reveal) {
  if (!enabled || !epoch) return Clear();
  const auto now = std::chrono::steady_clock::now();
  if (epoch == epoch_ && reveal == reveal_ && now < next_) return;
  items_.clear();
  epoch_ = epoch;
  reveal_ = reveal;
  next_ = now + std::chrono::milliseconds(40);

  const auto* view = yrpp::TacticalClass::Instance.get();
  const auto* player = yrpp::HouseClass::CurrentPlayer.get();
  const auto houses = Live(*yrpp::HouseClass::Array);
  const auto countries = Live(*yrpp::HouseTypeClass::Array);
  const auto valid = [&](const yrpp::HouseClass* h) {
    return h && h->Type && std::ranges::contains(countries, h->Type);
  };
  if (!view || !std::ranges::contains(houses, player) || !valid(player) ||
      player->IsObserver()) return;

  const auto units = Live(*yrpp::InfantryClass::Array);
  const auto types = Live(*yrpp::InfantryTypeClass::Array);
  if (units.empty() || types.empty()) return;

  // The real Owner and Type determine hostilities and Agent, even while
  // the renderer shows the local player's uniform and house colours.
  absl::flat_hash_set<const yrpp::HouseClass*> enemies;
  for (const auto* h : houses) {
    if (h == player || !valid(h) || h->IsNeutral() || h->IsObserver() ||
        player->IsAlliedWith(h)) continue;
    enemies.insert(h);
  }
  if (enemies.empty()) return;
  absl::flat_hash_set<const yrpp::InfantryTypeClass*> agents;
  for (const auto* t : types)
    if (t && t->Agent) agents.insert(t);

  for (const auto* u : units) {
    if (!u || !u->Type || !u->IsAlive || u->Health <= 0 || u->IsSinking ||
        u->IsCrashing || u->BeingWarpedOut || u->WarpingOut) continue;
    const bool agent = agents.contains(u->Type);
    if (!agent && (!u->Disguised || !std::ranges::contains(types, u->Type))) continue;
    Traits traits{enemies.contains(u->Owner), agent, u->Disguised,
                  u->IsOnMap && !u->InLimbo, u->Transporter != nullptr, false, reveal};
    if (Classify(traits) == Role::None) continue;
    if (!reveal) {
      auto* cell = u->GetCell();
      traits.obscured = !cell || cell->IsShrouded() || cell->IsFogged();
    }
    const Role role = Classify(traits);
    if (role == Role::None) continue;
    yrpp::Point2D p{};
    view->CoordsToClient(u->GetRenderCoords(), &p);
    items_.push_back({p.X + view->TacticalPos.X, p.Y + view->TacticalPos.Y,
                      &GetLabel(role)});
  }
  // Overlapping copies of the same alert should have one label at that point.
  if (items_.size() > 1) {
    std::ranges::sort(items_, [](const Badge& a, const Badge& b) {
      if (a.y != b.y) return a.y < b.y;
      if (a.x != b.x) return a.x < b.x;
      return a.label->accent > b.label->accent;
    });
    items_.erase(std::unique(items_.begin(), items_.end(),
        [](const Badge& a, const Badge& b) {
          return a.x == b.x && a.y == b.y && a.label == b.label;
        }), items_.end());
  }
}
}  // namespace yrtr::backend::features::disguise
