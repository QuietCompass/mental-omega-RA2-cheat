#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace yrtr::backend::features::funds {

struct Row {
  int slot;
  std::wstring name;
  int money;
  bool ai, self;
  uint32_t rgb = 0;
  bool defeated = false;
  int output = 0, drain = 0;
  bool blackout = false;
  uint32_t house = 0;
  constexpr bool LowPower() const { return drain != 0 && output < drain; }
  bool operator==(const Row&) const = default;
};

std::vector<Row> Sample();

namespace detail {

constexpr std::wstring_view Caption(std::wstring_view text) {
  text = text.substr(0, text.find(L'\0'));
  const auto first = text.find_first_not_of(L" \t\r\n");
  if (first == text.npos) return {};
  text.remove_prefix(first);
  text = text.substr(0, text.find_first_of(L"\t\r\n"));
  if (text.starts_with(L"MISSING:")) return {};
  return text.substr(0, text.find_last_not_of(L' ') + 1);
}

template <class Nodes>
auto Player(const Nodes& nodes, int index) {
  typename Nodes::value_type result = nullptr;
  for (auto* node : nodes) {
    if (!node || node->HouseIndex != index) continue;
    if (result) return decltype(result){};
    result = node;
  }
  return result;
}

template <class House>
bool Participating(const House& h) {
  return h.OwnedBuildings > 0 || h.OwnedUnits > 0 || h.OwnedInfantry > 0 ||
         h.OwnedNavy > 0 || h.OwnedAircraft > 0 || h.CreditsSpent > 0 ||
         h.HarvestedCredits > 0 || h.Production || h.AutoBaseBuilding || h.AITriggersActive;
}

template <class Houses, class Types, class Nodes, class House, class Fallback>
std::vector<Row> Collect(const Houses& houses, const Types& types, const Nodes& nodes,
                         const House* local, bool campaign, Fallback fallback) {
  if (!local || !std::ranges::contains(houses, local) || !local->Type ||
      !std::ranges::contains(types, local->Type) || local->ArrayIndex < 0 ||
      local->ArrayIndex >= std::ssize(houses) || houses[local->ArrayIndex] != local)
    return {};
  std::vector<Row> result;
  result.reserve(houses.size());
  for (int i = 0; i < std::ssize(houses); ++i) {
    const auto* h = houses[i];
    if (!h || h->ArrayIndex != i || !h->Type || !std::ranges::contains(types, h->Type) ||
        h->IsObserver() || h->IsNeutral()) continue;
    const bool ai = !h->IsControlledByHuman();
    if (campaign && ai && h != local && !Participating(*h)) continue;
    const auto* node = !campaign && !ai ? Player(nodes, i) : nullptr;
    if (node && node->SpectatorFlag == 0xFFFFFFFFu) continue;
    std::wstring name;
    if (node) name = Caption({node->Name, std::size(node->Name)});
    if (name.empty()) name = Caption({h->UIName, std::size(h->UIName)});
    if (name.empty()) name = fallback(*h);
    if (name.empty()) name = L"阵营";
    const auto& c = h->Color;
    const uint32_t rgb = (uint32_t(c.R) << 16) | (uint32_t(c.G) << 8) | c.B;
    result.push_back({i + 1, std::move(name), int(h->Available_Money()), ai, h == local,
                      rgb, h->Defeated || h->IsResigner || h->IsLoser,
                      h->PowerOutput, h->PowerDrain, h->PowerBlackoutTimer.InProgress(), h->UniqueID});
  }
  return result;
}

}
}
