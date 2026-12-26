#include "backend/features/player_funds.h"

#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <span>

namespace {
using namespace yrtr::backend::features::funds;

void Require(bool ok, const char* message) {
  if (ok) return;
  std::cerr << "[FAIL] " << message << '\n';
  std::exit(1);
}

struct Country { bool passive = false; };
struct Node {
  int HouseIndex;
  wchar_t Name[20];
  uint32_t SpectatorFlag = 0;
};

struct House {
  uint32_t UniqueID = 0;
  int ArrayIndex = -1;
  Country* Type = nullptr;
  bool human = false, observer = false;
  bool Defeated = false, IsResigner = false, IsLoser = false;
  int OwnedBuildings = 0, OwnedUnits = 0, OwnedInfantry = 0, OwnedNavy = 0, OwnedAircraft = 0;
  int CreditsSpent = 0, HarvestedCredits = 0;
  bool Production = false, AutoBaseBuilding = false, AITriggersActive = false;
  wchar_t UIName[21] = L"阵营名称";
  struct { uint8_t R = 0xFC, G = 0x40, B = 0x09; } Color;
  int cash = 0, ore = 0;
  int PowerOutput = 0, PowerDrain = 0;
  struct {
    bool active = false;
    bool InProgress() const { return active; }
  } PowerBlackoutTimer;
  mutable int reads = 0;
  bool IsObserver() const { return observer; }
  bool IsNeutral() const { return Type->passive; }
  bool IsControlledByHuman() const { return human; }
  int Available_Money() const { ++reads; return cash + ore; }
};

void Players() {
  Country player, passive{true}, unregistered;
  Country* types[]{&player, &passive};
  std::array<House, 14> all;
  std::array<House*, 14> houses;
  for (int i = 0; i < int(all.size()); ++i) {
    houses[i] = &all[i];
    all[i].ArrayIndex = i;
    all[i].Type = &player;
    all[i].cash = (i + 1) * 100;
  }
  all[0].human = all[1].human = all[10].human = true;
  all[0].ore = 345;
  all[2].UniqueID = 7302;
  all[2].cash = 0;
  all[3].cash = 123456789;
  all[4].cash = std::numeric_limits<int>::max();
  all[2].PowerOutput = all[2].PowerDrain = 150;
  all[3].PowerDrain = 25;
  all[4].PowerOutput = -10;
  all[5].PowerOutput = 40;
  all[5].PowerDrain = 75;
  all[5].Defeated = all[6].IsResigner = all[7].IsLoser = true;
  all[8].Type = &passive;
  all[9].observer = true;
  all[11].Type = &unregistered;
  all[12].ArrayIndex = 3;
  houses[13] = nullptr;
  Node host{0, L"  玩家一 \r\n说明"}, partner{1, L"Player 2"}, spectator{10, L"旁观", 0xFFFFFFFFu};
  Node* nodes[]{&partner, nullptr, &spectator, &host};
  auto collect = [&](const House* current, bool campaign = false) {
    return detail::Collect(std::span<House* const>(houses), std::span<Country* const>(types),
        std::span<Node* const>(nodes), current, campaign, [](const House&) { return L"后备"; });
  };
  auto rows = collect(houses[0]);
  Require(rows.size() == 8, "two humans, six AIs and no empty, invalid, neutral or spectator rows");
  Require(rows[0] == Row{1,L"玩家一",445,false,true,0xFC4009} &&
          rows[1] == Row{2,L"Player 2",200,false,false,0xFC4009}, "node mapping and spendable ore");
  Require(rows[2].house == all[2].UniqueID, "preserve house identity independently of slot");
  Require(rows[2].money == 0 && rows[3].money == 123456789 &&
          rows[4].money == std::numeric_limits<int>::max(), "zero and large funds");
  for (int i = 0; i < int(all.size()); ++i) {
    Require(all[i].reads == int(i < 8), "one money read per participant only");
    if (i < 8) Require(rows[i].slot == i + 1 && rows[i].ai == (i >= 2) &&
                       rows[i].defeated == (i >= 5), "stable slot, human, AI and defeat markers");
  }
  Require(!rows[0].LowPower() && !rows[4].LowPower(), "zero power demand");
  Require(rows[2].ai && rows[2].output == 150 && rows[2].drain == 150 &&
          !rows[2].LowPower() && rows[3].LowPower(), "balanced power and absent generation");
  Require(rows[5].defeated && rows[5].output == 40 && rows[5].drain == 75 &&
          rows[5].LowPower(), "defeated AI retains actual power totals");
  all[2].PowerDrain = 151;
  const auto shortage = collect(houses[0]);
  Require(shortage != rows && shortage[2].money == rows[2].money && shortage[2].LowPower(),
          "power shortage refreshes without a money change");
  all[2].PowerOutput = 170;
  const auto surplus = collect(houses[0]);
  Require(surplus != shortage && !surplus[2].LowPower(), "power restored by generation");
  all[2].PowerBlackoutTimer.active = true;
  const auto blackout = collect(houses[0]);
  Require(blackout != surplus && blackout[2].blackout && !blackout[2].LowPower() &&
          !blackout[3].blackout, "temporary blackout independent of balance and other players");
  all[2].PowerBlackoutTimer.active = false;
  Require(collect(houses[0]) == surplus, "blackout expires with no other state changes");
  all[0].cash = 3;
  all[0].ore = 0;
  const auto switched = collect(houses[3]);
  Require(switched[0].money == 3 && !switched[0].self && switched[3].self &&
          switched[3].ai && rows[0].money == 445, "fresh data and per-house ownership");
  Require(collect(nullptr).empty() && collect(houses[11]).empty() &&
          collect(houses[12]).empty(), "no stale local participant");
  all[2].OwnedInfantry = 1;
  all[3].HarvestedCredits = 50;
  all[4].AITriggersActive = true;
  all[5].CreditsSpent = 200;
  all[6].OwnedBuildings = 2;
  all[10].observer = true;
  const auto mission = collect(houses[0], true);
  Require(mission.size() == 7 && mission[0].name == L"阵营名称" &&
          mission.back().slot == 7, "campaign participants and no stale lobby names");
  all[2].UIName[0] = 0;
  Require(collect(houses[0])[2].name == L"后备", "fallback when no title");
  host.HouseIndex = 1;
  Require(collect(houses[0])[1].name == L"阵营名称", "ambiguous player index");
  Require(detail::Caption(L" \r\n").empty() && detail::Caption(L" MISSING:MSG").empty() &&
          detail::Caption(L" 名称\t说明") == L"名称", "bounded single-line captions");
  std::cout << "[OK] Funds, power, blackouts, campaign, skirmish, AI, allies, observers, names and colors.\n";
}
}

int main() {
  Players();
}
