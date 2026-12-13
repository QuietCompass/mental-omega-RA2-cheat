#include "backend/features/coast_plan.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>
#include <set>
#include <vector>

namespace {
using namespace yrtr::backend::features::coast;
void Check(bool ok, const char* message) {
  if (!ok) {
    std::cerr << "Failed: " << message << '\n';
    std::exit(1);
  }
}

struct Map final : Board {
  std::array<Tile, 32 * 32> data{};
  std::set<int> occupied;
  std::set<std::pair<int, int>> forbidden;
  std::vector<Rank> ranks;

  Rank FrontRank(int i) const override {
    return i < std::ssize(ranks) ? ranks[i] : Rank::Vehicle;
  }

  Tile Read(Cell p) const override {
    Check(p.Valid(), "out of grid");
    if (p.x >= 32 || p.y >= 32) return {};
    return data[p.x + p.y * 32];
  }
  void Put(int x, int y, Surface kind, int level = 0) {
    data.at(x + y * 32) = {kind, level, false, kind != Surface::Blocked};
  }
  bool CanPark(int unit, Cell p) const override {
    return Read(p).surface == Surface::Land && !occupied.contains(p.Key()) &&
           !forbidden.contains({unit, p.Key()});
  }
  void Shore(int x1, int x2, int front = 10) {
    for (int x = x1; x <= x2; ++x) {
      Put(x, front - 3, Surface::Water);
      Put(x, front - 2, Surface::Beach);
      Put(x, front - 1, Surface::Beach);
      Put(x, front, Surface::Land);
      Put(x, front + 1, Surface::Land);
      Put(x, front + 2, Surface::Land);
    }
  }
};

void Verify(const Plan& p, int front, int back) {
  Check(p.orders.size() == static_cast<size_t>(front + back), "total slots");
  std::set<int> units, positions;
  int i = 0;
  for (const auto& order : p.orders) {
    Check(order.row == (i++ < front ? 1 : 2), "front rank not filled first");
    Check(units.insert(order.unit).second, "unit repeated");
    Check(positions.insert(order.to.Key()).second, "destination repeated");
  }
}

int RankScore(Rank rank) {
  return rank == Rank::Vehicle ? 4 : rank == Rank::UncrushableInfantry ? 1 : 0;
}

void TestMixedRanks() {
  constexpr auto tank = Rank::Vehicle;
  constexpr auto tough = Rank::UncrushableInfantry;
  constexpr auto foot = Rank::Infantry;
  Map map;
  map.Shore(3, 4);
  const std::vector<Cell> units{{3, 11}, {4, 11}, {20, 20}, {26, 26}};
  map.ranks = {foot, foot, tough, tank};
  const auto mixed = Arrange(map, units, {3, 9});
  Verify(mixed, 2, 2);
  Check(mixed.orders[0].unit == 3 && mixed.orders[1].unit == 2,
        "vehicle then crush-resistant infantry before nearby infantry");
  map.ranks = {foot, foot, tough, tough};
  const auto infantry = Arrange(map, units, {3, 9});
  Verify(infantry, 2, 2);
  Check(infantry.orders[0].unit >= 2 && infantry.orders[1].unit >= 2,
        "infantry-only selection");
  map.ranks = {foot, foot, tank, tank};
  map.forbidden.insert({3, Cell{4, 10}.Key()});
  const auto swap = Arrange(map, units, {3, 10});
  Verify(swap, 2, 2);
  Check(swap.orders[0].unit == 3 && swap.orders[1].unit == 2,
        "a swap beats filling a reachable vehicle slot with infantry");

  Map narrow;
  narrow.Shore(3, 3);
  narrow.ranks = {foot, tank};
  narrow.forbidden.insert({0, Cell{3, 11}.Key()});
  const auto keep = Arrange(narrow, std::span(units).first(2), {3, 10});
  Verify(keep, 1, 0);
  Check(keep.orders[0].unit == 1, "rear must not demote the front vehicle");

  // Compare with every possible front-row assignment for three units.
  // The first priority is coverage, then vehicles, then durable infantry.
  for (int groups = 0; groups < 27; ++groups) {
    map.ranks = {static_cast<Rank>(groups % 3), static_cast<Rank>(groups / 3 % 3),
                 static_cast<Rank>(groups / 9)};
    for (int mask = 0; mask < 64; ++mask) {
      map.forbidden.clear();
      for (int i = 0; i < 6; ++i)
        if (mask & (1 << i)) map.forbidden.insert({i % 3, Cell{3 + i / 3, 10}.Key()});
      const auto plan = Arrange(map, std::span(units).first(3), {3, 10});
      auto value = [&](int i) { return i < 0 ? 0 : 16 + RankScore(map.ranks[i]); };
      int expected = 0, actual = 0;
      for (int a = -1; a < 3; ++a)
        for (int b = -1; b < 3; ++b)
          if ((a < 0 || map.CanPark(a, {3, 10})) &&
              (b < 0 || (a != b && map.CanPark(b, {4, 10}))))
            expected = std::max(expected, value(a) + value(b));
      for (const auto& order : plan.orders) {
        Check(map.CanPark(order.unit, order.to), "assigned unreachable cell");
        if (order.row == 1) actual += value(order.unit);
      }
      Check(actual == expected, "front coverage and rank priority");
    }
  }
}

void TestDiagonalGaps() {
  // The two screen-space cases are diamonds touching top-to-bottom and
  // left-to-right. Reflect the beach to test both possible inland sides.
  for (int flip = 0; flip < 4; ++flip) {
    auto point = [flip](int x, int y) -> Cell {
      return {flip & 1 ? 16 - x : x, flip & 2 ? 16 - y : y};
    };
    Map map;
    for (int x = 0; x <= 16; ++x) {
      for (int y = 0; y <= 16; ++y) {
        const Cell p = point(x, y);
        map.Put(p.x, p.y, x + y < 15 ? Surface::Water :
                          x + y == 15 ? Surface::Beach : Surface::Land);
      }
    }
    const std::vector<Cell> units(20, point(14, 14));
    for (int direction : {-1, 1}) {
      const int start = direction == 1 ? 4 : 12;
      const auto plan = Arrange(map, units, point(start, 16 - start),
                                point(16 - start, start));
      Verify(plan, 17, 3);
      for (int i = 0; i < 17; ++i) {
        const int x = start + direction * (i / 2);
        const Cell expected = point(x + (i % 2 && direction > 0),
                                    16 - x + (i % 2 && direction < 0));
        Check(plan.orders[i].to == expected, "seal all eight corner gaps in order");
      }
    }
    const auto click = Arrange(map, std::span(units).first(5), point(8, 8));
    Verify(click, 5, 0);
    for (Cell gap : {point(9, 8), point(8, 9)})
      Check(std::ranges::contains(click.orders, gap, &Order::to), "click seals nearby gap");
    const Cell blocked = point(9, 8);
    map.occupied.insert(blocked.Key());
    const auto filled = Arrange(map, units, point(4, 12), point(12, 4));
    Verify(filled, 16, 4);
    Check(!std::ranges::contains(filled.orders, blocked, &Order::to),
          "occupied gap skipped without splitting the beach");
  }
}

void TestClosedShore() {
  Map map;
  for (int y = 5; y <= 11; ++y)
    for (int x = 5; x <= 11; ++x) map.Put(x, y, Surface::Land);
  map.Put(8, 8, Surface::Water);
  const std::vector<Cell> units(8, {10, 10});
  const auto ring = Arrange(map, units, {8, 7});
  Verify(ring, 8, 0);
  for (Cell goal : {Cell{9, 9}, Cell{7, 9}}) {
    const auto drag = Arrange(map, units, {8, 7}, goal);
    Check(drag.result == Result::Ready, "finish on last diagonal of a closed beach");
    Check(std::ranges::any_of(drag.orders, [&](const Order& o) {
      return o.row == 1 && o.to == goal;
    }), "include final gap before second row");
  }
}

void TestLandingPockets() {
  // Same stepped shoreline as the in-game preview fixture. The one-cell
  // point at (10,11) touches the water on three sides. A shortest route
  // between dry cells skips it even if more than enough units are available.
  constexpr int edge[]{10, 11, 12, 12, 12, 11, 10, 11, 12, 13, 14, 15, 15, 16};
  for (int orientation = 0; orientation < 8; ++orientation) {
    auto point = [orientation](int x, int y) -> Cell {
      if (orientation & 1) x = 31 - x;
      if (orientation & 2) y = 31 - y;
      return orientation & 4 ? Cell{y, x} : Cell{x, y};
    };
    Map map;
    auto firstDry = [&](int y) { return edge[std::clamp(y - 5, 0, 13)]; };
    for (int y = 1; y < 31; ++y) {
      for (int x = 1; x < 31; ++x) {
        const auto p = point(x, y);
        const int d = x - firstDry(y);
        map.Put(p.x, p.y, d < -1 ? Surface::Water :
                          d == -1 ? Surface::Beach : Surface::Land);
      }
    }
    std::set<int> expected;
    for (int y = 5; y <= 18; ++y) {
      const int lastDry = std::max({firstDry(y - 1), firstDry(y), firstDry(y + 1)});
      for (int x = firstDry(y); x <= lastDry; ++x) expected.insert(point(x, y).Key());
    }
    const Cell tip = point(10, 11), corner = point(11, 11);
    auto first = point(10, 5), last = point(16, 18);
    const std::vector<Cell> units(expected.size() + 3, point(20, 12));
    for (int reverse = 0; reverse < 2; ++reverse) {
      const auto plan = Arrange(map, units, first, last);
      std::set<int> front;
      for (const auto& order : plan.orders)
        if (order.row == 1) front.insert(order.to.Key());
      Check(front.contains(tip.Key()), "empty landing at tip of the bend");
      Check(front.contains(corner.Key()), "inner gap at the tip");
      Check(front == expected, "exact landing coverage including the full bend");
      Verify(plan, static_cast<int>(expected.size()), 3);
      std::swap(first, last);
    }
    const auto click = Arrange(map, std::span(units).first(8), corner);
    Check(std::ranges::contains(click.orders, tip, &Order::to),
          "missing seaward point near click");
    map.occupied.insert(tip.Key());
    auto occupied = Arrange(map, units, first, last);
    Check(!std::ranges::contains(occupied.orders, tip, &Order::to),
          "already occupied landing should stay clear");
    Verify(occupied, static_cast<int>(expected.size()) - 1, 4);
  }
}
}  // namespace

int main() {
  TestLandingPockets();
  TestClosedShore();
  std::cout << "[OK] All water-facing cells and inner corners in eight orientations, "
               "both drag directions, clicks and occupied points.\n";
  TestMixedRanks();
  TestDiagonalGaps();
  std::cout << "[OK] Coast: 1728 mixed priority cases, infantry, four diagonal "
               "orientations, reverse drags, clicks and occupied gaps.\n";
  Map map;
  map.Shore(4, 10);
  std::vector<Cell> vehicles(17, {7, 18});
  auto all = Arrange(map, vehicles, {7, 9});
  Verify(all, 7, 7);
  for (int limit = 0; limit <= 14; ++limit) {
    int attempts = 0;
    const auto sent = Dispatch(all.orders, [&](const Order& item) {
      Check(item.row == (attempts < 7 ? 1 : 2), "send order");
      return attempts++ < limit;
    });
    Check(sent.front == std::min(limit, 7) && sent.back == std::max(0, limit - 7) &&
          sent.busy == (limit < 14) && attempts == std::min(14, limit + 1),
          "stop on first rejected event");
  }
  Verify(Arrange(map, vehicles, {7, 9}, Cell{7, 10}), 7, 7);
  for (const auto& o : all.orders)
    Check(o.to.y == 9 + o.row, "park on first dry row then next");
  auto few = Arrange(map, std::span(vehicles).first(3), {7, 10});
  Verify(few, 3, 0);
  std::set<int> xs;
  for (auto o : few.orders) xs.insert(o.to.x);
  Check(xs == std::set<int>{6, 7, 8}, "spread left and right");
  auto drag = Arrange(map, vehicles, {8, 8}, Cell{6, 10});
  Verify(drag, 3, 3);
  Check(drag.orders[0].to == Cell{8, 10}, "reverse drag anchor");
  for (auto o : drag.orders) Check(o.to.x >= 6 && o.to.x <= 8, "drag extent");
  map.occupied.insert(Cell{7, 10}.Key());
  Verify(Arrange(map, vehicles, {7, 9}), 6, 7);
  map.Shore(14, 19);
  Check(Arrange(map, vehicles, {7, 9}, Cell{16, 9}).result ==
            Result::Disconnected, "separate shores");
  Check(Arrange(map, vehicles, {28, 30}).result == Result::NoShore,
        "distant shoreline");
  Verify(Arrange(map, vehicles, {-1, 10}), 0, 0);
  Verify(Arrange(map, {}, {5, 10}), 0, 0);

  Map mixed;
  mixed.Shore(3, 4);
  mixed.forbidden.insert({1, Cell{4, 10}.Key()});
  auto match = Arrange(mixed, std::span(vehicles).first(2), {3, 10});
  Verify(match, 2, 0);
  Check(match.orders[1].unit == 0, "swap vehicles to cover restricted front");
  mixed.forbidden.insert({0, Cell{4, 10}.Key()});
  Verify(Arrange(mixed, std::span(vehicles).first(2), {3, 10}), 1, 1);

  Map diagonal;
  for (int i = 0; i < 6; ++i) {
    diagonal.Put(i, 9 - i, Surface::Water);
    diagonal.Put(i, 10 - i, Surface::Land);
    diagonal.Put(i, 11 - i, Surface::Land);
  }
  Verify(Arrange(diagonal, vehicles, {0, 10}, Cell{5, 5}), 11, 1);
  Map cliff;
  cliff.Shore(7, 12);
  for (int i = 7; i <= 12; ++i) cliff.Put(i, 10, Surface::Land, 3);
  Check(Arrange(cliff, vehicles, {8, 10}).result == Result::NoShore,
        "cliff over open water");
  for (int i = 7; i <= 12; ++i) {
    cliff.Put(i, 10, Surface::Land);
    cliff.Put(i, 7, Surface::Blocked);
  }
  Check(Arrange(cliff, vehicles, {8, 10}).result == Result::NoShore,
        "detached decorative beach");
  Map bend;
  for (int i = 0; i < 5; ++i) {
    bend.Put(i, 4, Surface::Water);
    bend.Put(i, 5, Surface::Land);
    bend.Put(5, 5 + i, Surface::Water);
    bend.Put(4, 5 + i, Surface::Land);
  }
  Verify(Arrange(bend, vehicles, {0, 5}, Cell{4, 9}), 9, 0);

  // Exhaustive two-row priority on a small beach, including full occupation.
  for (int mask = 0; mask < 256; ++mask) {
    Map small;
    small.Shore(0, 3);
    int free[2]{};
    for (int j = 0; j < 8; ++j) {
      if (mask & (1 << j)) small.occupied.insert(Cell{j % 4, 10 + j / 4}.Key());
      else ++free[j / 4];
    }
    for (int count = 1; count <= 9; ++count) {
      const int front = std::min(free[0], count);
      Verify(Arrange(small, std::span(vehicles).first(count), {1, 9}),
             front, std::min(free[1], count - front));
    }
  }
  std::cout << "[OK] Coast: click, drag, bends, cliffs, reachability, unique slots "
               "and 2304 occupancy/selection cases.\n";
}
