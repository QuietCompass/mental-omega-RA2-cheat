#include "backend/features/square_plan.h"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <iostream>
#include <set>

namespace {
using namespace yrtr::backend::features;
using coast::Cell;

void Require(bool ok, const char* why) {
  if (!ok) {
    std::cerr << "[FAIL] " << why << '\n';
    std::exit(1);
  }
}

struct Field final : coast::Board {
  std::set<int> blocked;
  std::vector<unsigned> masks;
  coast::Tile Read(Cell) const override { return {}; }
  bool CanPark(int unit, Cell p) const override {
    Require(p.Valid(), "out of bounds lookup");
    if (!masks.empty()) {
      int j = (p.y - 19) * 3 + p.x - 19;
      return (masks.at(unit) & (1u << j)) != 0;
    }
    return !blocked.contains(p.Key());
  }
};

void Check(const square::Plan& plan, const Field& board, int n, int expected) {
  Require(std::ssize(plan.orders) == expected, "matched count");
  Require(std::ssize(plan.slots) == plan.side * plan.side, "square footprint");
  std::set<int> used, filled;
  for (const auto& order : plan.orders) {
    Require(order.unit >= 0 && order.unit < n && used.insert(order.unit).second,
            "unique unit");
    Require(filled.insert(order.to.Key()).second && board.CanPark(order.unit, order.to),
            "unique reachable destination");
    const auto found = std::ranges::find(plan.slots, order.to, &square::Slot::at);
    Require(found != plan.slots.end() && found->unit == order.unit && found->available,
            "preview and orders agree");
  }
}

void Sizes() {
  Field land;
  Require(square::Side(0) == 0, "empty selection");
  for (int n : {1, 2, 3, 5, 8, 9, 10, 13, 15, 16, 17, 24, 25, 26, 36, 49,
                50, 64, 81, 100, 127, 128, 129, 256, 513}) {
    const std::vector<Cell> units(n, {7, 2});
    const auto p = square::Arrange(land, units, {100, 100});
    const int side = p.side;
    Require(side >= 3 && side * side >= n && (side == 3 || (side-1)*(side-1) < n),
            "minimum side");
    const int first = 100 - (side - 1) / 2;
    Require(p.slots.front().at == Cell{first, first} &&
            p.slots.back().at == Cell{first + side - 1, first + side - 1},
            "odd and even anchors");
    Check(p, land, n, n);
    if (n <= 9)
      Require(p.orders.front().to == Cell{100, 100}, "center first");
  }
  std::vector<Cell> group(9, {10, 11});
  Check(square::Arrange(land, group, {0, 0}), land, 9, 4);
  Check(square::Arrange(land, group, {511, 511}), land, 9, 4);
  Require(square::Arrange(land, group, {-1, 0}).orders.empty(), "bad anchor");
  std::cout << "[OK] 3x3 through 23x23, odd and even anchors, edge clipping.\n";
}

void Priority() {
  Field field;
  std::vector<Cell> units{{80, 45}, {19, 21}, {19, 21}, {21, 20}, {20, 23}};
  for (int mask = 0; mask < 512; ++mask) {
    field.blocked.clear();
    for (int i = 0; i < 9; ++i)
      if ((mask >> i) & 1) field.blocked.insert(Cell{19+i%3, 19+i/3}.Key());
    const auto p = square::Arrange(field, units, {20, 20});
    Check(p, field, 5, std::min(5, 9 - std::popcount(unsigned(mask))));
    if (!(mask & (1 << 6))) Require(p.slots[6].unit == 1, "keep one stacked occupant");
    if (!(mask & (1 << 5))) Require(p.slots[5].unit == 3, "keep occupant");
    if (p.orders.size() < units.size())
      Require(!std::ranges::contains(p.orders, 0, &coast::Order::unit), "distant unit stays");
  }
  // Independently enumerate every possible matching on three usable cells.
  const std::vector<Cell> mixed{{21, 23}, {23, 23}, {24, 24}};
  for (int bits = 0; bits < 512; ++bits) {
    field.masks = {unsigned(bits & 7), unsigned((bits >> 3) & 7), unsigned(bits >> 6)};
    int best = 0;
    for (int attempt = 0; attempt < 64; ++attempt) {
      int used = 0, score = 0;
      for (int i = 0; i < 3; ++i) {
        const int choice = (attempt >> (2 * i)) & 3;
        if (choice == 3 || (used & (1 << choice)) || !(field.masks[i] & (1 << choice)))
          continue;
        used |= 1 << choice;
        score += 8 + (4 >> i);
      }
      best = std::max(best, score);
    }
    const auto plan = square::Arrange(field, mixed, {20,20});
    Check(plan, field, 3, best / 8);
    int actual = 0;
    for (const auto& order : plan.orders) actual += 8 + (4 >> order.unit);
    Require(actual == best, "prefer nearby units among maximum matchings");
  }
  std::cout << "[OK] 512 obstacle patterns, 512 mixed movement patterns, stacked infantry and proximity.\n";
}

void Batches() {
  Field field;
  const std::vector<Cell> units(300, {0, 1});
  auto plan = square::Arrange(field, units, {300, 300});
  square::Batch batch{plan.side, std::move(plan.orders)};
  std::set<int> seen;
  int room = 0;
  auto send = [&](const coast::Order& order) {
    if (room == 0) return square::Outcome::Full;
    --room;
    Require(seen.insert(order.unit).second, "no replay on resumed batches");
    return order.unit == 200 ? square::Outcome::Skip : square::Outcome::Accepted;
  };
  Require(!batch.Drain(send) && batch.next == 0, "initially full");
  for (int i = 1; i <= 3; ++i) {
    room = 128;
    Require(batch.Drain(send) == (i == 3), "ring capacity");
  }
  Require(batch.Drain(send) && seen.size() == 300 && batch.accepted == 299, "changed tile");
  std::cout << "[OK] 300 units, full queue, resumed dispatch, changed destination and no replay.\n";
}
}  // namespace

int main() {
  Sizes();
  Priority();
  Batches();
}
