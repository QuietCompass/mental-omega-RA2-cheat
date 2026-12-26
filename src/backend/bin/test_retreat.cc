#include "backend/features/auto_retreat.h"
#include "backend/features/retreat_plan.h"
#include "backend/features/rotation.h"
#include "backend/features/evasion_plan.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <unordered_map>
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
          !step(150, 100, 27, false) && !step(180, 67, 40, true) &&
          !step(200, 50, 40, true) && !step(209, 41, 40, true),
          "waypoints and ordinary yellow health do not trigger retreat");
  Require(t.home == Cell{5,10}, "automatic attacks preserve departure");
  Require(t.Ready() && step(210, 40, 41, true) && !t.Ready(), "exact 40 percent threshold");
  t.Accepted();
  Require(!step(210, 40, 41, true) && !step(211, 8, 41, true), "single accepted order");
  Require(!step(212, 67, 41, false) && !step(213, 10, 42, true), "hysteresis");
  Require(!step(214, 68, 41, false) && step(215, 30, 41, true) && !t.CheckInput(true),
          "return to green, then jump directly to red");
  Require(!step(216, 100, 20, false) && !step(306, 100, 20, false) &&
          t.home == Cell{20,10}, "new departure after rest");
  Require(!step(310, 20, 30, true, true) && !step(311, 15, 31, true),
          "pending player order takes priority and no retry");
  Require(!step(1, 20, 50, false) && !t.home, "rewind and already red");
  t = {};
  Require(!step(20, 70, 21, true) && step(25, 20, 22, true) && !t.home,
          "enabled mid-trip");
  t = {};
  Require(!step(1, 100, 5, false) && step(2, 39, 41, true) && !step(2, 39, 41, true) &&
          !step(3, 36, 41, false) && !step(100, 36, 41, false) &&
          t.home == Cell{5,10} && step(101, 35, 41, true) && !step(102, 12, 41, true),
          "failed early retreat preserves origin and retries once at red");
  t = {};
  Require(!step(1, 100, 5, false) && !step(2, 40, 41, true, true) &&
          !step(3, 35, 41, true), "manual order at the early threshold cancels retreat");
  t = {};
  Require(!step(1, 100, 5, false) && step(2, 40, 41, true) &&
          t.CheckInput(false) && !step(3, 45, 41, true, true) && !step(4, 35, 41, true),
          "player takeover cancels fallback");
  t = {};
  Require(!step(1, 100, 5, false) && step(2, 40, 41, true) &&
          !step(3, 35, 41, true, true) && !step(4, 25, 41, true),
          "pending order at red blocks retry");
  t = {};
  Require(!step(1, 40, 41, false) && !step(2, 39, 41, false) && step(3, 35, 41, true),
          "enabled below the early threshold waits until red");
  t = {};
  Require(!step(1, 50, 41, true) && step(2, 40, 41, true),
          "enabled above the early threshold still retreats at 40");
  t.Accepted();
  Require(!step(3, 41, 41, false) && !step(4, 40, 41, true) &&
          !step(5, 67, 41, false) && !step(6, 35, 41, true) &&
          !step(7, 68, 41, false) && step(8, 40, 41, true),
          "do not repeat until repaired into green");
  const auto custom = Thresholds::FromRules(0.19, 0.55);
  t = {};
  Require(!t.Observe({{8,8},1,25,100,false,false}, custom) &&
           t.Observe({{9,9},2,24,100,true,false}, custom) &&
          !t.Observe({{9,9},3,20,100,true,false}, custom) &&
           t.Observe({{9,9},4,19,100,true,false}, custom), "both custom thresholds");
  t = {};
  Require(!t.Observe({{8,8},1,41,101,false,false}, rules) &&
           t.Observe({{9,9},2,40,101,true,false}, rules), "fractional retreat boundary");
  const auto close = Thresholds::FromRules(0.35, 0.38);
  Require(!close.AtRetreatLine(39,100) && close.AtRetreatLine(38,100),
          "never trigger above the local yellow threshold");
  for (int max_hp = 1; max_hp <= 10000; ++max_hp) {
    const int edge = max_hp * 40 / 100;
    Require(rules.AtRetreatLine(edge, max_hp) && !rules.AtRetreatLine(edge + 1, max_hp),
            "exact integer HP boundary across unit types");
  }
  const auto bad = Thresholds::FromRules(std::numeric_limits<double>::quiet_NaN(), -1);
  Require(bad.red == 0.35 && bad.yellow == 0.67, "bad rules fallback");
  std::cout << "[OK] 40 percent retreat, red fallback, rearm, waypoint stops, takeover and reset.\n";
}

void CheckVeterans() {
  const auto normal = Thresholds::FromRules(.35, .67);
  const auto veteran = Thresholds::FromRules(.35, .67, 1);
  const auto elite = Thresholds::FromRules(.35, .67, 2);
  Require(!normal.AtRetreatLine(41,100) && normal.AtRetreatLine(40,100) &&
          !veteran.AtRetreatLine(43,100) && veteran.AtRetreatLine(42,100) &&
          !elite.AtRetreatLine(46,100) && elite.AtRetreatLine(45,100),
          "40 / 42 / 45 by rank");
  for (int rank = 0; rank <= 2; ++rank) {
    const auto limits = Thresholds::FromRules(.35,.67,rank);
    const auto narrow = Thresholds::FromRules(.28,.31,rank);
    for (int max_hp = 1; max_hp <= 10000; ++max_hp) {
      const int edge = max_hp * (rank == 0 ? 40 : rank == 1 ? 42 : 45) / 100;
      Require(limits.AtRetreatLine(edge, max_hp) && !limits.AtRetreatLine(edge + 1, max_hp),
              "rank boundary for fractional strength");
    }
    Require(narrow.AtRetreatLine(31,100) && !narrow.AtRetreatLine(32,100),
            "local yellow limit");
  }
  Trip trip;
  Require(!trip.Observe({{10,10},1,44,100,true,false}, normal) &&
          !trip.Observe({{10,10},2,44,100,true,false}, elite) &&
           trip.Observe({{10,10},3,43,100,true,false}, elite),
          "promotion alone never causes a new movement");
  std::cout << "[OK] Three rank thresholds, local cap, promotion and 30,000 HP boundaries.\n";
}

void CheckEvasion() {
  using yrtr::backend::features::warning::Threat;
  const Cell center{40,40};
  Map map;
  Pressure quiet;
  Threat a{40,40,4,90,true,L"Test"};
  Require(!Escape(center, 10, 2, {}, map, quiet, {}) &&
          !Escape({45,40}, 10, 2, {&a,1}, map, quiet, {}), "no threat");
  for (const auto& harmless : {Threat{40,40,4,90,false,L"Scout"},
                              Threat{40,40,4,-1,true,L"Uncertain"},
                              Threat{40,40,0,50,true,L"Invalid"}})
    Require(!Escape(center, 10, 2, {&harmless,1}, map, quiet, {}), "only confirmed areas");
  Threat zones[] = {a,{44,40,5,20,true,L"Overlap"}};
  std::vector<Cell> busy;
  for (uint32_t id = 1; id <= 9; ++id) {
    auto p = Escape(center, 32, id, zones, map, quiet, busy);
    Require(p && !InDanger(*p, zones) && !std::ranges::contains(busy,*p), "spread safely");
    map.blocked.insert(p->Key());
    busy.push_back(*p);
  }
  map = {};
  for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x)
    if (x || y) map.hot.insert((center + Cell{x,y}).Key());
  Require(!Escape(center, 40, 2, zones, map, quiet, {}), "never escape through radiation");
  map = {};
  a.frames = 0;
  Pressure flank;
  flank.Add({47,40}, 4);
  auto escape = Escape({41,40}, 20, 1, {&a,1}, map, flank, {});
  Require(escape && !InDanger(*escape,{&a,1}) && flank.At(*escape) <= flank.At({41,40}),
          "active effect and another enemy's range");
  a.frames = 2;
  map.bank = 1;
  a.x = 0;
  auto edge = Escape({0,40}, 5, 55, {&a,1}, map, quiet, {});
  Require(edge && edge->x == 0 && edge->y != 40, "limited escape by map edge");
  RotationWatch w;
  w.Observe(1, 5, 100, 100);
  w.Sent(200, {2,3,4}, true);
  Require(w.Escaping(201) && !w.PlayerControl(201, 17), "evacuation cooldown");
  w.Command(202, 17);
  Require(!w.Escaping(203) && w.PlayerControl(203, 0) &&
          w.PlayerControl(4200,17) && !w.PlayerControl(4200,19),
          "player takeover wins and ordered target stays protected");
  std::cout << "[OK] Hazard confidence, overlaps, distinct exits, radiation, escape cooldown and takeover.\n";
}

void CheckRange() {
  Approach approach;
  const Cell here{30,30}, enemy{37,30};
  Require(!approach.Closing(7, here, {38,30}, 1) &&
           approach.Closing(7, here, enemy, 5) &&
          !approach.Closing(7, here, enemy, 9) &&
          !approach.Closing(7, here, {38,30}, 13) &&
          !approach.Closing(8, here, enemy, 17) &&
          !approach.Closing(8, here, {36,30}, 50), "approach needs a continuing same threat");
  Map map;
  Pressure danger;
  danger.Add(enemy, 6);
  const Gun gun{enemy,10,2};
  const auto move = KeepRange(here, gun, 6, true, true, 10, 9, map, danger);
  Require(move && Nearby(*move,enemy,10) && !Nearby(*move,enemy,7) &&
          danger.At(*move) < danger.At(here), "short move increases distance within range");
  Require(!KeepRange(here, gun, 6, false, true, 10, 9, map, danger) &&
          !KeepRange(here, gun, 6, true, false, 10, 9, map, danger) &&
          !KeepRange(here, gun, 9, true, true, 10, 9, map, danger) &&
          !KeepRange(here, gun, 3, true, true, 10, 9, map, danger),
          "do not interrupt a shot, a stationary target or safe distance");
  map.bank = 0;
  Require(!KeepRange(here, gun, 6, true, true, 10, 9, map, danger), "no safe lane");
  std::cout << "[OK] Range control, target change, closing speed, reload and safe shot.\n";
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
void CheckRotationWatch() {
  RotationWatch w;
  Require(!w.Observe(1, 0, 180, 200) && !w.Observe(2, 100, 151, 200) &&
          !w.Observe(2, 100, 100, 200) && w.Observe(12, 1100, 150, 200) == 30,
          "15 percent of max in exactly one second, one sample per frame");
  Require(!w.Observe(13, 1101, 149, 200) && !w.Observe(14, 1200, 155, 200) &&
          !w.Observe(15, 1300, 126, 200) && w.Observe(16, 1400, 125, 200) == 30,
          "expired drops and repairs do not inflate loss");
  Require(!w.Observe(17, 1401, 125, 200) && !w.Observe(30, 2500, 80, 200),
          "no repeated trigger on stable health or stale samples");
  Require(!w.Observe(31, 2600, 60, 101) && !w.Observe(32, 2700, 45, 101) &&
          w.Observe(33, 2800, 44, 101) == 16, "type change and fractional threshold");
  w.event_id = 11;
  w.Sent(2800, {5, 66, 88});
  Require(!w.Observe(1, 2900, 20, 101) && !w.event_id &&
          !w.move.Matches(5, 66, 88) && w.CanYield(2900, 1), "new match");
  for (int i = 0; i < 8; ++i)
    Require(!w.Observe(i + 2, 3000 + 510 * i, 100 - 7 * i, 100), "slow attrition");
  std::cout << "[OK] Rotation damage window, healing, frame gaps and reset.\n";
}

void CheckRotationOrders() {
  RotationWatch w;
  w.Observe(1, 0, 100, 100);
  w.Observe(2, 100, 91, 100);
  w.Command(100, 55);
  Require(!w.Observe(3, 200, 82, 100) && !w.CanYield(3099, 44) &&
          w.CanYield(3100, 44) && !w.CanYield(9000, 55),
          "manual order resets damage and protects the assigned target");
  w.Command(9000, 0);
  Require(!w.CanYield(11999, 55) && w.CanYield(12000, 55), "stop supersedes attack");
  Require(!w.move.Matches(-1, 0, 0), "unissued move");
  w.Sent(13000, {127, 60, 77});
  Require(!w.CanYield(15999, 0) && w.CanYield(16000, 0), "three second cooldown");
  Require(w.move.Matches(127, 60, 77) && !w.move.Matches(0, 60, 77) &&
          !w.move.Matches(127, 61, 77) && !w.move.Matches(127, 60, 78),
          "recognize only our own queued move");

  const auto rules = Thresholds::FromRules(0.35, 0.67);
  Trip trip;
  trip.Observe({{30,30}, 1, 85, 100, true, false}, rules);
  Trip manual = trip;
  Require(!w.CanYield(13100, 0) &&
          trip.Observe({{30,30}, 2, 40, 100, true, !w.move.Matches(127, 60, 77)}, rules) &&
          !manual.Observe({{30,30}, 2, 40, 100, true, !w.move.Matches(127, 61, 77)}, rules),
          "early retreat bypasses short move cooldown but respects a new order");

  LocalRotations groups;
  groups.recent.push_back({{30,30}, {27,30}, 100});
  groups.Expire(1099);
  Require(groups.Busy({36,30}) && groups.Busy({21,30}) && !groups.Busy({50,30}),
          "block near departure and arrival only");
  groups.recent.push_back({{50,30}, {47,30}, 700});
  groups.Expire(1100);
  Require(!groups.Busy({30,30}) && groups.Busy({50,30}), "independent group timers");
  std::cout << "[OK] Rotation commands, cooldown, retreat priority and local groups.\n";
}

void CheckRotationMissions() {
  enum class Fire { OK, REARM, FACING, ROTATING, RANGE, ILLEGAL, AMMO, CANT, MOVING, BUSY };
  for (auto state : {Fire::OK, Fire::REARM})
    Require(CanEngage(state, false) && CanEngage(state, true), "active or reloading gun");
  for (auto state : {Fire::FACING, Fire::ROTATING, Fire::RANGE})
    Require(!CanEngage(state, false) && CanEngage(state, true),
            "turning or out of range is not covering fire");
  for (auto state : {Fire::ILLEGAL, Fire::AMMO, Fire::CANT, Fire::MOVING, Fire::BUSY})
    Require(!CanEngage(state, false) && !CanEngage(state, true), "unavailable gun");

  enum class Task { None, Guard, Sticky, Attack, Move, Stop, Deploy, AttackMove, Escort };
  struct Queue { int Count = 0; };
  struct Unit;
  struct Token { Unit* OwnerUnit = nullptr; Queue PlanningNodes; };
  struct Unit {
    Task CurrentMission = Task::Guard, QueuedMission = Task::None;
    bool Destination = false;
    Queue NavQueue;
    Token* PlanningToken = nullptr;
  } u;
  Token plan, other;
  plan.OwnerUnit = &u;
  Token* plans[]{&plan};
  auto allowed = [&] { return CanShortMove(u, plans); };
  for (Task task : {Task::None, Task::Move, Task::Stop, Task::Deploy, Task::AttackMove, Task::Escort}) {
    u.CurrentMission = task;
    Require(!allowed(), "do not interrupt a mission");
  }
  for (Task task : {Task::Guard, Task::Sticky, Task::Attack}) {
    u.CurrentMission = task;
    Require(allowed(), "stationary combat");
  }
  u.QueuedMission = Task::Move;
  Require(!allowed(), "queued mission");
  u.QueuedMission = Task::None;
  u.Destination = true;
  Require(!allowed(), "movement destination");
  u.Destination = false;
  u.NavQueue.Count = 1;
  Require(!allowed(), "pending navigation");
  u.NavQueue.Count = 0;
  u.PlanningToken = &other;
  other.OwnerUnit = &u;
  Require(!allowed(), "stale plan pointer");
  u.PlanningToken = &plan;
  Require(allowed(), "completed plan");
  plan.PlanningNodes.Count = 1;
  Require(!allowed(), "pending waypoints");
  plan.PlanningNodes.Count = 0;
  plan.OwnerUnit = nullptr;
  Require(!allowed(), "foreign plan");
  std::cout << "[OK] Rotation respects active missions, waypoints and planned orders.\n";
}

void CheckRotationGeometry() {
  const Cell here{40,40}, incoming[]{{44,40}, {45,40}}, rear[]{{34,40}};
  Map open;
  Pressure field;
  for (const auto p : incoming) field.Add(p, 10);
  const auto pick = [&](const Map& map, std::optional<Gun> gun = {}) {
    return ChooseRotation(here, incoming, rear, gun, map, field);
  };
  const Cell stop{38,40}, via{39,40};
  Require(pick(open) == Cell{36,40}, "short fallback toward distant rear");
  Require(pick(open, Gun{incoming[0], 6, 0}) == stop,
          "retain firing range rather than overshooting");
  Require(pick(open, Gun{{32,40}, 8, 6}) == stop,
          "avoid entering the minimum range dead zone");
  Require(!pick(open, Gun{incoming[0], 4, 5}) &&
          !pick(open, Gun{{512,40}, 6, 0}), "invalid engagement");
  const Cell wrong_side[]{{41,40}, {40,43}, {33,40}, here};
  const Cell crossfire[]{{44,40}, {35,40}}, invalid[]{{44,40}, {-1,40}};
  Require(!ChooseRotation(here, {incoming, 1}, rear, {}, open, field) &&
          !ChooseRotation(here, crossfire, rear, {}, open, field) &&
          !ChooseRotation(here, incoming, {}, {}, open, field) &&
          !ChooseRotation(here, incoming, wrong_side, {}, open, field),
          "no rotation for one shooter, encirclement or missing rear");
  Require(!ChooseRotation({-1,40}, incoming, rear, {}, open, field) &&
          !ChooseRotation(here, invalid, rear, {}, open, field) &&
          !ChooseRotation(here, incoming, invalid, {}, open, field) &&
          !ChooseRotation(here, incoming, rear, {}, open, Pressure{}),
          "invalid positions or no pressure");

  Map lane;
  for (int x = 36; x <= 44; ++x)
    for (int y = 36; y <= 44; ++y)
      if (y != 40 || x < stop.x) lane.blocked.insert(Cell{x,y}.Key());
  Require(pick(lane) == stop && field.At(stop) > 0, "safer but still exposed");
  for (Cell p : {via, stop}) {
    lane.blocked.insert(p.Key());
    Require(!pick(lane), "blocked step or destination");
    lane.blocked.erase(p.Key());
    lane.hot.insert(p.Key());
    Require(!pick(lane), "irradiated step or destination");
    lane.hot.clear();
    Pressure exposed = field;
    exposed.Add(p, 0);
    Require(!ChooseRotation(here, incoming, rear, {}, lane, exposed),
            "extra pressure on step or destination");
  }

  for (int x = -1; x <= 1; ++x) {
    for (int y = -1; y <= 1; ++y) {
      if (!x && !y) continue;
      const Cell foes[]{here + Cell{x*3,y*3}, here + Cell{x*4,y*4}};
      const Cell allies[]{here - Cell{x*3,y*3}};
      Pressure pressure;
      for (const auto p : foes) pressure.Add(p, 8);
      const auto to = ChooseRotation(here, foes, allies, {}, open, pressure);
      Require(to && *to != allies[0] && pressure.At(*to) < pressure.At(here),
              "clear space near covering fire");
      const Cell d = *to - here;
      const int d2 = d.x*d.x + d.y*d.y;
      Require(d2 >= 4 && d2 <= 16 && d.x*x + d.y*y < 0, "rearward 2-4 cells");
    }
  }
  const Cell edge_foes[]{{0,45}, {1,45}}, edge_rear[]{{0,35}};
  Pressure edge;
  for (const auto p : edge_foes) edge.Add(p, 8);
  const auto to = ChooseRotation({0,40}, edge_foes, edge_rear, {}, open, edge);
  Require(to && to->Valid() && to->y < 40, "stay inside map at edge");
  std::cout << "[OK] Rotation: focus, back line, firing range, eight headings, "
               "map edge and unsafe paths.\n";
}

void CheckAttackOwnership() {
  const auto limits = Thresholds::FromRules(0.35, 0.67);
  for (bool techno : {false, true}) {
    for (bool automatic : {false, true}) {
      for (bool takeover : {false, true}) {
        RotationWatch watch;
        Trip trip;
        watch.Observe(1, 10, 100, 100);
        trip.Observe({{5,5}, 1, 100, 100, true, false}, limits);
        int checks = 0, reads = 0;
        auto observe = [&](bool first) {
          return ObserveTarget(watch, 10, first, techno,
              [&] { ++checks; return automatic && (first || !takeover); },
              [&] { ++reads; return 72; });
        };
        const auto start = observe(true);
        Require(start.has_value() == (techno || automatic) &&
                reads == int(techno || automatic), "only identify verified targets");
        Require(bool(start && !watch.PlayerControl(11, *start)) == automatic,
                "existing automatic attacks permit evacuation on enable");
        if (takeover) watch.Command(20, 72);
        const auto current = observe(false);
        Require(checks == (techno ? 1 : 2), "only revalidate non-techno orders");
        const bool manual = !current || watch.PlayerControl(4000, *current);
        Require(trip.Observe({{5,5}, 2, 38, 100, true, manual}, limits) ==
                    (automatic && !takeover),
                "protect player focus, including later commands to the same target");
      }
    }
  }
  std::cout << "[OK] Existing attacks on enable, clearing targets and player takeover.\n";
}

void CheckContacts() {
  struct Object {};
  struct Unit : Object { bool hostile = false; };
  using Index = std::unordered_map<const Object*, Unit*>;
  Unit own, ground, building, plane, missing;
  ground.hostile = building.hostile = plane.hostile = true;
  Unit* units[]{&ground, nullptr, &own, &building, &ground, &plane};
  int checks = 0;
  const auto sample = [&](const Unit& u) { ++checks; return u.hostile; };
  Contacts<Index> first(units, sample);
  Require(first.Known(&own) && !first.Enemy(&own) && !first.Known(&missing) &&
          !first.Known(nullptr) && !first.Enemy(&missing), "known versus hostile targets");
  Unit* expected[]{&ground, &building, &plane};
  Require(std::ranges::equal(first.Enemies(), expected), "unique enemies in engine order");
  for (int i = 0; i < 200; ++i)
    for (auto* enemy : expected)
      Require(first.Known(enemy) && first.Enemy(enemy) == enemy, "shared target lookup");
  Require(checks == 4, "one eligibility check per unit");
  building.hostile = false;
  Unit* changed[]{&building, &plane};
  Contacts<Index> next(changed, sample);
  Require(!next.Known(&ground) && next.Known(&building) && !next.Enemy(&building) &&
          next.Enemies().size() == 1 && next.Enemy(&plane) == &plane && checks == 6,
          "next frame refreshes removals and ownership");
  std::cout << "[OK] Shared combat targets: membership, enemy order and frame changes.\n";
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
}

int main() {
  CheckTrip();
  CheckVeterans();
  CheckEvasion();
  CheckRange();
  CheckRoutes();
  CheckRotationWatch();
  CheckRotationOrders();
  CheckRotationMissions();
  CheckRotationGeometry();
  CheckAttackOwnership();
  CheckContacts();
  CheckCache();
  CheckGroup();
}
