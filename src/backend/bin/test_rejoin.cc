#include "backend/features/rejoin_plan.h"

#include <cstdlib>
#include <iostream>

namespace {
using namespace yrtr::backend::features::rejoin;

void Require(bool ok, const char* detail) {
  if (!ok) {
    std::cerr << "[FAIL] " << detail << '\n';
    std::exit(1);
  }
}

void CheckOrders() {
  const Receipt back{127, 33, 2, 0, 8011};
  Job job{3, 57, 100, 101, 77, back};
  Require(job.Belongs(100, -1, 77, Receipt{}) && job.Belongs(101, -1, 77, back) &&
          job.Belongs(200, -1, 77, {}), "ignore the initial withdrawal and our exact move");
  Require(!job.Belongs(99, -1, 77, {}) && !job.Belongs(101, 5, 77, {}) &&
          !job.Belongs(101, 3, 77, {}) && !job.Belongs(101, -1, 88, {}),
          "rewind, manual group assignment and unit identity change");
  for (auto command : {Receipt{}, Receipt{0, 33, 2, 0, 8011}, Receipt{127, 34, 2, 0, 8011},
                       Receipt{127, 33, 1, 0, 8011}, Receipt{127, 33, 2, 77, 8011},
                       Receipt{127, 33, 2, 0, 8010}})
    Require(!job.Belongs(101, -1, 77, command), "any new order releases the unit");
  Require(!Repaired(89, 100) && Repaired(90, 100) && Repaired(91, 101) &&
          !Repaired(90, 101) && !Repaired(0, 0), "90 percent repair threshold");
  Require(job.Progress({4,4}), "initial position");
  job.attempts = 3;
  Require(!job.Progress({4,4}) && job.Progress({5,5}), "limit orders to a stuck unit");
  std::cout << "[OK] Rejoin repair threshold, manual takeover, identity and progress.\n";
}

void CheckRoster() {
  const Roster original{20, 21, 22, 23};
  std::unordered_map<uint32_t,int> live{{20,-1}, {21,-1}, {22,4}, {23,4}};
  const auto matches = [&](const std::vector<uint32_t>& now) {
    return SameGroup(4, original, now, [&](uint32_t id) -> std::optional<int> {
      if (!live.contains(id)) return {};
      return live.at(id);
    }, [&](uint32_t id) { return id == 20 || id == 21; });
  };
  Require(matches({22,23}), "simultaneous departures");
  live.erase(23);
  Require(matches({22}) && !matches({}) && !matches({22,83}) && !matches({85}),
          "casualty, total loss and number reuse");
  live[23] = 6;
  Require(!matches({22}), "surviving original group was reorganized");
  live[23] = 4;
  live[20] = 4;
  Require(matches({20,22,23}), "earlier return is still an original mate");
  std::cout << "[OK] Rejoin simultaneous withdrawals, casualties and reassignment.\n";
}

void CheckPaths() {
  const Cell home{40,40}, team{80,40};
  const Cell mates[]{team, {81,39}, {81,41}, {82,40}, {43,40}};
  Require(Anchor(home, mates) == team && !Anchor(home, {}), "avoid isolated stragglers");
  auto clear = [](Cell) { return true; };
  Require(!Arrived(home, team) && Arrived({76,40}, team) &&
          !NextLeg({76,40}, team, clear), "rejoin only when near the actual group");
  Require(NextLeg(home, team, clear) == Cell{50,40}, "first leg limited to ten cells");
  Require(!NextLeg(home, team, [](Cell p) { return p.x != 60; }),
          "hold at repair point when a hazard blocks the full route");
  Require(!NextLeg(home, team, [](Cell p) { return p.x < 76; }),
          "do not approach a group with no safe arrival zone");
  Require(!NextLeg(home, team, [&](Cell p) { return p.x != home.x && p.y != home.y; }),
          "do not cut through two blocked corners");
  auto detour = [](Cell p) { return p.x != 59 || p.y > 43; };
  Cell pos = home;
  for (int n = 0; n < 20 && !Arrived(pos, team); ++n) {
    const auto goal = NextLeg(pos, team, detour);
    Require(goal.has_value(), "route around a blocked strip");
    const auto d = *goal - pos;
    const int steps = std::max(std::abs(d.x), std::abs(d.y));
    Require(steps > 0 && steps <= 10 && (!d.x || !d.y || std::abs(d.x) == std::abs(d.y)),
            "bounded straight route between safety checks");
    for (int i = 1; i <= steps; ++i)
      Require(detour(pos + Cell{d.x*i/steps,d.y*i/steps}), "no leg crosses a hazard");
    pos = *goal;
  }
  Require(Arrived(pos, team) && !NextLeg({-1,0}, team, clear) &&
          NextLeg({0,0}, {14,14}, clear) == Cell{10,10}, "edge, detour and valid cells");
  std::cout << "[OK] Rejoin safe partial legs, blocked roads, detour, group position and map edge.\n";
}
}

int main() {
  CheckOrders();
  CheckRoster();
  CheckPaths();
}
