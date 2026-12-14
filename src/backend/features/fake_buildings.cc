#include "backend/features/fake_buildings.h"

#include <algorithm>
#include <cctype>
#include <unordered_set>

#include "base/windows_shit.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include <objbase.h>
#include "BuildingClass.h"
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

}  // namespace

std::vector<size_t> decoy::FindTypes(std::span<const Definition> buildings) {
  std::unordered_set<std::string> ids;
  for (const auto& def : buildings)
    if (!def.id.empty()) ids.insert(Key(def.id));

  std::vector<size_t> slots;
  for (size_t i = 0; i < buildings.size(); ++i) {
    const auto& def = buildings[i];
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
}

void FakeBuildings::Update(bool enabled, uint64_t epoch, bool reveal) {
  if (epoch_ != epoch) Clear();
  if (!enabled || !epoch) {
    badges_.clear();
    next_ = {};
    return;
  }

  const auto now = std::chrono::steady_clock::now();
  if (now < next_) return;
  next_ = now + std::chrono::milliseconds(60);
  badges_.clear();
  const auto* view = yrpp::TacticalClass::Instance.get();
  const auto types = Live(*yrpp::BuildingTypeClass::Array);
  if (!view || types.empty()) return;
  if (epoch_ != epoch || type_count_ != types.size()) {
    slots_ = decoy::ReadTypes();
    epoch_ = epoch;
    type_count_ = types.size();
  }
  if (slots_.empty()) return;

  // Resolve indices against this tick's live array before reading the type.
  // The draw pass only sees world pixels, never a building or type pointer.
  for (const auto* b : Live(*yrpp::BuildingClass::Array)) {
    if (!b || !b->Type || !b->IsOnMap || !b->IsAlive || b->InLimbo ||
        b->Health <= 0 || b->IsSinking || b->IsCrashing) continue;
    if (!std::ranges::any_of(slots_, [&](size_t index) {
          return index < types.size() && types[index] == b->Type;
        }) || b->Type->InvisibleInGame) continue;
    if (!reveal) {
      auto* cell = b->GetCell();
      if (!cell || cell->IsShrouded() || cell->IsFogged()) continue;
    }
    auto center = b->GetCenterCoords();
    // Project the footprint center at ground level. Height is in art levels,
    // approximately 15 screen pixels each on the MO tactical surface.
    center.Z = b->Location.Z;
    yrpp::Point2D p{};
    view->CoordsToClient(center, &p);
    const int lift = 12 + 15 * std::clamp(b->Type->Height, 1, 20);
    const intent::Point roof{p.X + view->TacticalPos.X,
                             p.Y + view->TacticalPos.Y - lift};
    if (!std::ranges::contains(badges_, roof)) badges_.push_back(roof);
  }
}

}  // namespace yrtr::backend::features
