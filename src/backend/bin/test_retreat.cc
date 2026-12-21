#include "backend/features/retreat_plan.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <unordered_set>

namespace {
using namespace yrtr::backend::features::retreat;

void Require(bool value, const char* message) {
  if (!value) {
    std::cerr << "[FAIL] " << message << '\n';
    std::exit(1);
  }
}

struct Map final : Board {
  std::unordered_set<int> blocked, hot;
  int bank = 512;
  bool CanStop(Cell p) const override {
    return p.Valid() && p.x < bank && !blocked.contains(p.Key());
  }
  bool Irradiated(Cell p) const override { return hot.contains(p.Key()); }
};

void CheckTrip() {
  Trip t;
  const auto rules = Thresholds::FromRules(0.35, 0.67);
  auto step = [&](int frame, int hp, int x, bool busy, bool manual = false) {
    return t.Observe({{x, 10}, frame, hp, 100, busy, manual}, rules);
  };
  Require(!step(1, 100, 5, false), "spawn");
  Require(!step(2, 100, 5, true) && !step(100, 100, 27, true) &&
          !step(150, 100, 27, false) && !step(209, 36, 40, true), "waypoints");
  Require(t.home == Cell{5,10}, "automatic attacks preserve departure");
  Require(step(210, 35, 41, true), "exact red threshold");
  Require(!step(210, 35, 41, true) && !step(211, 8, 41, true), "single order");
  Require(!step(212, 67, 41, false) && !step(213, 10, 42, true), "hysteresis");
  Require(!step(214, 68, 41, false) && step(215, 30, 41, true), "rearmed");
  Require(!step(216, 100, 20, false) && !step(306, 100, 20, false) &&
          t.home == Cell{20,10}, "new departure after rest");
  Require(!step(310, 20, 30, true, true) && !step(311, 15, 31, true),
          "pending player order takes priority and no retry");
  Require(!step(1, 20, 50, false) && !t.home, "rewind and already red");
  t = {};
  Require(!step(20, 70, 21, true) && step(25, 20, 22, true) && !t.home,
          "enabled mid-trip");
  const auto custom = Thresholds::FromRules(0.19, 0.55);
  t = {};
  Require(!t.Observe({{8,8},1,20,100,false,false}, custom) &&
           t.Observe({{9,9},2,19,100,true,false}, custom), "custom rules");
  const auto bad = Thresholds::FromRules(std::numeric_limits<double>::quiet_NaN(), -1);
  Require(bad.red == 0.35 && bad.yellow == 0.67, "bad rules fallback");
  std::cout << "[OK] Red crossing, rearm, waypoint stops, takeover and reset.\n";
}

void CheckRoutes() {
  Map m;
  Pressure calm;
  Cell here{60,60}, origin{26,60};
  Require(Choose(here, origin, m, calm) == origin, "prefer safe origin");
  Require(!Choose(here, {}, m, calm), "no evidence, no arbitrary destination");
  Pressure enemies;
  enemies.Add({63,60}, 7);
  Require(Choose(here, origin, m, enemies) == origin, "escape toward home");
  m.blocked.insert(origin.Key());
  auto offset = Choose(here, origin, m, enemies);
  Require(offset && offset != origin && std::abs(offset->x - origin.x) <= 2 &&
          std::abs(offset->y - origin.y) <= 2, "occupied origin");
  m.blocked.insert(offset->Key());
  Require(Choose(here, origin, m, enemies) != offset, "reservation");
  m = {};
  enemies.Add(origin, 10);
  auto alternate = Choose(here, origin, m, enemies);
  Require(alternate && alternate != origin && enemies.At(*alternate) == 0,
          "overrun origin");
  m.bank = 61;
  const auto bank = Choose(here, Cell{70,50}, m, enemies);
  Require(bank && bank->x < m.bank, "opposite bank");
  auto unknown = Choose(here, {}, m, enemies);
  Require(unknown && enemies.At(*unknown) < enemies.At(here), "missing origin");
  m.hot.insert(unknown->Key());
  Require(Choose(here, {}, m, enemies) != unknown, "radiation");
  m.bank = 0;
  Require(!Choose(here, origin, m, enemies), "no reachable tile");
  m = {};
  Pressure crossfire;
  crossfire.Add({44,60}, 8);
  Require(!Choose(here, origin, m, crossfire), "unsafe corridor");
  Pressure danger;
  danger.Add(here, 60);
  Require(!Choose(here, {}, m, danger), "all alternatives exposed");
  Pressure edge;
  edge.Add({1,1}, 6);
  auto to = Choose({0,0}, {}, m, edge);
  Require(to && to->Valid() && !edge.At(*to), "map edge");
  Require(!Choose({-1, 2}, origin, m, edge), "bad positions");
  m.hot.insert(here.Key());
  Require(Choose(here, {}, m, calm).has_value(), "leave radiation");
  std::cout << "[OK] Safe return, occupied and lost origins, missing start, zone, "
               "radiation, spacing, dangerous corridor and no escape.\n";
}
void CheckCache() {
  Pressure direct, shared;
  for (auto* p : {&direct, &shared}) {
    p->Add({29, 12}, 9);
    p->Add({64, 21}, 55);
  }
  shared.UseCache();
  for (int round = 0; round < 2; ++round)
    for (int y = 0; y < 100; ++y)
      for (int x = -1; x < 100; ++x)
        Require(shared.At({x,y}) == direct.At({x,y}), "risk cache collision");
  const Cell here{50, 50};
  const int score = shared.At(here);
  shared.Add(here, 1);
  shared.UseCache();
  Require(shared.At(here) > score, "risk invalidated after add");
  std::cout << "[OK] Same-update risk cache collisions, boundaries and invalidation.\n";
}
void CheckGroup() {
  int total = 0;
  for (int x = -1; x <= 1; ++x) {
    for (int y = -1; y <= 1; ++y) {
      if (!x && !y) continue;
      for (int radius : {3, 7, 12}) {
        const Cell center{127, 127};
        Pressure enemies;
        enemies.Add({center.x + x * 2, center.y + y * 2}, radius);
        Map m;
        for (int i = 0; i < 12; ++i) {
          if (i == 1) enemies.UseCache();
          auto p = Choose(center, {}, m, enemies);
          Require(p && p->Valid() && m.CanStop(*p) &&
                  enemies.At(*p) < enemies.At(center), "group fallback and spacing");
          m.blocked.insert(p->Key());
          ++total;
        }
      }
    }
  }
  std::cout << "[OK] " << total << " reserved retreats at eight headings and three ranges.\n";
}
}  // namespace

int main() {
  CheckTrip();
  CheckRoutes();
  CheckCache();
  CheckGroup();
}
