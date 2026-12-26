#include "backend/features/player_funds.h"

#include <cstring>
#include <cwchar>
#include <span>

#include "backend/features/native_move.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "HouseTypeClass.h"
#include "ScenarioClass.h"
#include "SessionClass.h"
#include "Unsorted.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features::funds {
namespace {

template <size_t N>
std::wstring FromAnsi(const char (&data)[N]) {
  const int length = static_cast<int>(strnlen(data, N));
  if (!length) return {};
  wchar_t buffer[N];
  const int count = MultiByteToWideChar(CP_ACP, 0, data, length, buffer, int(N));
  return std::wstring(detail::Caption({buffer, static_cast<size_t>(count)}));
}

std::wstring Fallback(const yrpp::HouseClass& house) {
  if (const auto* name = house.Type->UIName) {
    const auto label = detail::Caption({name, wcsnlen(name, 64)});
    if (!label.empty()) return std::wstring(label);
  }
  auto result = FromAnsi(house.PlainName);
  return result.empty() ? FromAnsi(house.Type->ID) : result;
}

}

std::vector<Row> Sample() {
  using namespace yrpp;
  using movement::Live;
  if (!Game::IsActive || Unsorted::CurrentFrame <= 0 || !ScenarioClass::Instance.get() ||
      (!SessionClass::IsSingleplayer() && !SessionClass::IsMultiplayer())) return {};
  const bool campaign = SessionClass::IsCampaign();
  const auto nodes = campaign ? std::span<NodeNameType* const>{} : Live(*NodeNameType::Array);
  return funds::detail::Collect(Live(*HouseClass::Array), Live(*HouseTypeClass::Array), nodes,
                                HouseClass::CurrentPlayer.get(), campaign, Fallback);
}

}
