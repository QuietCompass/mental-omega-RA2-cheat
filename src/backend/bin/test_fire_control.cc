#include "backend/features/fire_plan.h"
#include "backend/features/clearing_plan.h"
#include "backend/features/rotation.h"

#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace {
using namespace yrtr::backend::features::fire;

void Check(bool value, const char* description) {
  if (value) return;
  std::cerr << "[FAIL] " << description << '\n';
  std::exit(1);
}

void Allocation() {
  std::array<Budget, 3> goals{{{150}, {280}, {450}}};
  std::array<int, 3> hits{};
  for (int n = 0; n < 11; ++n) {
    Choice choice;
    for (int i = 2; i >= 0; --i)
      choice.Consider({size_t(i), uint32_t(i + 1), 100, 0, true, i * i}, goals[i]);
    Check(choice.best.has_value() == (n < 10), "no order when all targets are covered");
    if (!choice.best) continue;
    const auto& shot = *choice.best;
    ++hits[shot.index];
    goals[shot.index].Book(shot.damage);
  }
  Check(hits == std::array{2, 3, 5}, "distribute ten shots across three buildings");
  Budget current{190};
  current.Book(70);
  current.Book(110);
  Check(!current.Covered(), "retain a shooter while ten damage is missing");
  current.Book(20);
  Check(current.Covered(), "in-flight and reserved damage suffice");
  Salvo building(100);
  Check(building.Keep(200, false) && !building.reserved.Covered(),
        "reloading shooters never count as immediate fire");
  building.Assign(120, false);
  Check(building.reserved.Covered() && building.Keep(60),
        "an approaching or reloading crew cannot displace immediate shots");
  building.Assign(40, true);
  Check(!building.Keep(80) && !building.Keep(80, false),
        "only surplus shooters may switch targets even during reload");
  Choice choice;
  choice.Consider({0, 3, 0, 300, true, 1}, {10});
  choice.Consider({1, 4, 5, 200, true, 1}, current);
  choice.Consider({2, 5, 5, 300, false, 5}, {10});
  choice.Consider({3, 7, 5, 0, true, 10}, {10});
  choice.Consider({4, 9, 5, 100, true, 13}, {10});
  choice.Consider({5, 8, 5, 100, true, 13}, {10});
  Check(choice.best && choice.best->index == 5,
        "eligible, in range, threat, distance and stable identity");
  std::cout << "[OK] Fire assignment, incoming damage and covered targets.\n";
}

void Weapons() {
  Check(Damage(100, 1.4, 2, 3, 2) == 140, "power, armor, burst and ammo");
  Check(Damage(100, 1, 1, 3, -1) == 300, "unlimited ammo");
  Check(Damage(100, 1, 1, 3, 0) == 0 && Damage(100, 1, 1, 5, -1) == 0 &&
        Damage(-100, 1, 1, 1, -1) == 0 && Damage(100, 1, 0, 1, -1) == 0 &&
        Damage(100, std::numeric_limits<double>::quiet_NaN(), 1, 1, -1) == 0,
        "unsupported or invalid weapon values");
  const auto d = [](int n) { return int64_t(n) * n * cell * cell; };
  Check(Local(d(12), d(10), 6 * cell) && !Local(d(13), d(10), 6 * cell) &&
        !Local(d(8), d(11), 6 * cell) && Local(d(20), d(20), 20 * cell) &&
        !Local(d(25), d(20), 30 * cell) && !Local(d(1), d(1), 0),
        "fixed demolition anchor, approach limit and long-range cap");
  std::cout << "[OK] Fire damage and local demolition boundaries.\n";
}

void Demolition() {
  using namespace yrtr::backend::features::clearing;
  Standby reserve;
  Choice covered;
  Salvo hp(88);
  hp.Assign(100, false);
  const Option shot{0, 7, 100, 5, true, 16};
  covered.Consider(shot, hp.reserved);
  Check(!covered.best && reserve.NextScan(covered, 100) == 115 &&
        reserve.NextScan(covered, 400) == 415 && !reserve.NextScan(covered, 460),
        "covered building retains a bounded reserve through the stall check");
  Choice vacant;
  vacant.Consider(shot, Budget{88});
  Check(vacant.best && vacant.best->id == 7 && !reserve.NextScan({}, 415),
        "loss of covering shooter releases the target, missing buildings end the job");
  reserve = {};
  Choice temporary;
  temporary.temporary = true;
  Check(reserve.NextScan(temporary, 10) == 25 && !reserve.NextScan(temporary, 100),
        "temporary unavailability has a finite grace period");
  reserve = {};
  Check(reserve.NextScan(covered, 100) == 115 && reserve.NextScan(temporary, 205) == 220 &&
        reserve.NextScan(temporary, 280) == 295 && !reserve.NextScan(temporary, 295),
        "covered time does not consume the grace period for a newly disabled shooter");
  reserve = {};
  Check(reserve.NextScan(covered, 100) == 115 && reserve.NextScan(temporary, 205) == 220 &&
        reserve.NextScan(covered, 220) == 235 && reserve.NextScan(temporary, 430) == 445 &&
        reserve.NextScan(temporary, 445) == 460 && !reserve.NextScan(temporary, 460),
        "recovery resets temporary unavailability without extending total standby");

  Job job;
  job.Start(7, 100, 150, 16);
  Check(job.Stalled(400, 150, 16), "approach with no damage or movement stalls");
  job.Release(400, true, RetryPolicy::Once);
  reserve = {};
  for (int frame = 405; frame < 850; frame += 15) {
    Choice waiting;
    Check(waiting.CoolingDown(job.retry.at(7), frame) &&
          reserve.NextScan(waiting, frame) == std::min(frame + 15, 850),
          "single shooter survives the entire cooldown");
    waiting.Consider({1, 9, 90, 10, true, 4}, Budget{20});
    Check(waiting.best && waiting.best->id == 9, "other buildings remain eligible");
  }
  Check(!Choice{}.CoolingDown(job.retry.at(7), 850), "retry at exact cooldown boundary");
  auto waiting_for_ammo = reserve;
  Check(reserve.NextScan(covered, 850) == 865 && !reserve.NextScan(covered, 1210) &&
        waiting_for_ammo.NextScan(temporary, 850) == 865 &&
        !waiting_for_ammo.NextScan(temporary, 940),
        "cooldown does not consume the reserve or ammo grace period");
  job.Start(7, 850, 150, 16);
  job.Release(1150, true, RetryPolicy::Once);
  Choice exhausted;
  Check(exhausted.CoolingDown(job.retry.at(7), 2000) && !reserve.NextScan(exhausted, 2000),
        "second failure never loops");
  Job scenery;
  for (int frame : {100, 1000}) {
    scenery.Start(7, frame, 150, 16);
    scenery.Release(frame + 300, true);
    Check(scenery.retry.at(7) == frame + 750, "independent scenery cleanup keeps its policy");
  }
  std::cout << "[OK] Demolition reserves, recovery, finite retry and independent cleanup.\n";
}

void SearchArea() {
  using yrtr::backend::features::clearing::Position;
  Buildings buildings;
  std::vector<Position> points;
  const auto add = [&](int x, int y) {
    buildings.Add(x, y, points.size());
    points.push_back({x, y});
  };
  for (int y = 0; y < 512; y += 8)
    for (int x = 0; x < 512; x += 8) add(x * cell, y * cell);
  constexpr int end = 512 * cell - 1;
  add(end, end);
  add(12 * cell - 1, 12 * cell);
  add(12 * cell, 12 * cell - 1);
  size_t largest = 0;
  for (auto anchor : points) {
    for (int r : {1, 8, 12, 23, 24, 42}) {
      const int range = r * cell;
      const Position here{anchor.x + cell, anchor.y - cell};
      Choice full, indexed;
      size_t matches = 0, found = 0, visited = 0;
      const auto consider = [&](size_t i, Choice& choice, size_t& count) {
        const auto d2 = here.Distance2(points[i]);
        if (!Local(anchor.Distance2(points[i]), d2, range)) return;
        ++count;
        choice.Consider({i, uint32_t(i + 1), 100, int(i % 3), d2 <= int64_t(range) * range, d2},
                        Budget{100});
      };
      for (size_t i = 0; i < points.size(); ++i) consider(i, full, matches);
      buildings.Near(anchor.x, anchor.y, range, [&](size_t i) {
        ++visited;
        consider(i, indexed, found);
      });
      largest = std::max(largest, visited);
      Check(matches == found && bool(full.best) == bool(indexed.best) &&
            (!full.best || full.best->id == indexed.best->id),
            "indexed demolition agrees with exhaustive selection including boundaries");
    }
  }
  Check(largest < 100, "distant map bins are skipped");
  std::cout << "[OK] Indexed demolition matches exhaustive search, maximum "
            << largest << " of " << points.size() << " candidates on the test grid.\n";
}

void Orders() {
  using namespace yrtr::backend::features;
  Receipts receipts;
  receipts.Record(127, 55, 101, 202);
  receipts.Record(0, 56, 101, 0);
  Check(receipts.Issued(127, 55, 101, 202) && receipts.Issued(0, 56, 101, 0) &&
        !receipts.Issued(0, 55, 101, 202) && !receipts.Issued(-1, 55, 101, 202) &&
        !receipts.Issued(128, 56, 101, 0), "wraparound and invalid receipt slots");
  const auto rules = retreat::Thresholds::FromRules(0.35, 0.67);
  for (int stamp : {55, 56}) {
    retreat::RotationWatch watch;
    retreat::Trip trip;
    watch.Observe(1, 0, 100, 100);
    trip.Observe({{12, 15}, 1, 100, 100, false, false}, rules);
    if (!receipts.Issued(127, stamp, 101, 202)) watch.Command(100, 202);
    Check(watch.CanYield(101, 202) == (stamp == 55), "evacuation and manual priority");
    watch.Observe(202, 4500, 39, 100);
    const bool manual = trip.CheckInput(rules.AtRetreatLine(39, 100)) &&
                        watch.PlayerControl(4500, 202);
    Check(trip.Observe({{12, 15}, 202, 39, 100, true, manual}, rules) == (stamp == 55),
          "retreat during automatic attack, preserve a later player attack on the same target");
  }
  receipts.Record(127, 57, 301, 401);
  Check(!receipts.Issued(127, 55, 101, 202), "overwritten receipt");
  receipts = {};
  Check(!receipts.Issued(127, 57, 301, 401), "new scenario");
  std::cout << "[OK] Automatic attack receipts, evacuation, retreat and player focus.\n";
}

void Control() {
  const Receipt sent{17, 101, 202};
  Check(sent.Matches(17,101,202) && !sent.Matches(18,101,202) &&
        !sent.Matches(17,102,202) && !sent.Matches(17,101,203) &&
        !Receipt{}.Matches(0,0,0), "native attack receipt identity");
  const Receipt stop{19, 101, 0};
  Check(stop.Matches(19,101,0) && !stop.Matches(18,101,0) && !stop.Matches(19,102,0) &&
        !stop.Matches(19,101,202), "identify an automatic stop by time and shooter");
  Check(Cancel(false, true, false) == Cancellation::Wait &&
        Cancel(false, true, true) == Cancellation::Wait &&
        Cancel(false, false, false) == Cancellation::Release &&
        Cancel(false, false, true) == Cancellation::Stop &&
        Cancel(true, false, true) == Cancellation::Release &&
        Cancel(true, true, true) == Cancellation::Release,
        "only stop demolition after execution with the original target and no takeover");
  Input order;
  order.TakeOver(20, 400);
  Check(order.Protected(109, 123) && !order.Protected(110, 123) &&
        order.Protected(3000, 400), "new orders and explicit focus");
  Check(order.Retain(3000, false, true, false, 400) &&
        order.Retain(3000, true, false, false, 0) &&
        order.Retain(3000, false, true, true, 0) &&
        !order.Retain(3000, false, false, false, 400) &&
        !order.Retain(3000, false, true, false, 401) &&
        order.Retain(109, false, true, false, 0),
        "discard stale orders while preserving active focus, pending input and queued plans");
  const Assignment attack{71, 81};
  Check(attack.Matches(71, 81) && !attack.Matches(72, 81) && !attack.Matches(71, 82) &&
        !Assignment{}.Matches(0, 0), "reject reused shooter and target identities");
  order.TakeOver(3100, 0);
  Check(order.Protected(3101, 400) && !order.Protected(3190, 400),
        "stop replaces the previous focus");
  Check(!order.Retain(3190, false, true, true, 400), "expired stop releases its protection");
  std::cout << "[OK] Expired orders, live focus, queued tasks and identity changes.\n";
  enum class Task { None, Guard, Sticky, Attack, Stop, Sleep, Move, Escort, AttackMove, Deploy };
  struct Queue { int Count = 0; };
  struct Unit;
  struct Token { Unit* OwnerUnit; Queue PlanningNodes; };
  struct Unit {
    Task CurrentMission = Task::Guard, QueuedMission = Task::None;
    bool Destination = false, Team = false, IsDeploying = false;
    bool IsFallingDown = false, IsImmobilized = false;
    Queue NavQueue;
    Token* PlanningToken = nullptr;
  } u;
  Token token{&u, {}}, unknown{&u, {}};
  Token* plans[]{&token};
  for (const bool demo : {false, true}) {
    for (auto task : {Task::Move, Task::AttackMove, Task::Escort, Task::Deploy}) {
      u.CurrentMission = task;
      Check(!CanEngage(u, plans, demo), "do not override movement, escort or deployment");
    }
    u.CurrentMission = Task::Stop;
    Check(CanEngage(u, plans, demo) == demo, "only deliberate demolition starts from stop");
    u.CurrentMission = Task::Guard;
    Check(CanEngage(u, plans, demo), "free fire");
    u.Destination = true;
    Check(!CanEngage(u, plans, demo) && !HasOrders(u, plans),
          "an approach destination alone does not supersede demolition");
    u.Destination = false;
    u.NavQueue.Count = 1;
    Check(!CanEngage(u, plans, demo) && HasOrders(u, plans), "queued route");
    u.NavQueue.Count = 0;
    u.QueuedMission = Task::Attack;
    Check(!CanEngage(u, plans, demo), "queued attack");
    u.QueuedMission = Task::None;
    u.PlanningToken = &unknown;
    Check(!CanEngage(u, plans, demo), "invalid token");
    u.PlanningToken = &token;
    token.PlanningNodes.Count = 1;
    Check(!CanEngage(u, plans, demo) && HasOrders(u, plans), "active plan");
    token.PlanningNodes.Count = 0;
    Check(CanEngage(u, plans, demo), "completed plan");
    u.PlanningToken = nullptr;
  }
  std::cout << "[OK] Player takeover, manual focus, routes and demolition activation.\n";
}
}

int main() {
  Allocation();
  Weapons();
  Demolition();
  SearchArea();
  Orders();
  Control();
}
