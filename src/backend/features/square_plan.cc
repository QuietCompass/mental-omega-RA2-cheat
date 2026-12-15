#include "backend/features/square_plan.h"

#include <algorithm>
#include <numeric>
#include <unordered_map>
#include <cstdint>

namespace yrtr::backend::features::square {
namespace {
int Distance2(Cell p, Cell q) {
  const Cell d = p - q;
  return d.x * d.x + d.y * d.y;
}
}  // namespace

int Side(int count) {
  if (count <= 0) return 0;
  int side = 3;
  while (int64_t(side) * side < count) ++side;
  return side;
}

Plan Arrange(const Board& board, std::span<const Cell> units, Cell center,
             std::span<const Cell> pattern) {
  Plan plan;
  if (!center.Valid() || units.empty() || units.size() > 512u * 512u) return plan;
  const int n = static_cast<int>(units.size());
  const int side = plan.side = Side(n);
  const int size = pattern.empty() ? side * side : static_cast<int>(pattern.size());
  const int offset = (side - 1) / 2;
  const Cell first = center - Cell{offset, offset};
  // Twice the true center keeps even formations symmetric without rounding.
  const Cell twice = pattern.empty() ? Cell{2 * first.x + side - 1, 2 * first.y + side - 1}
                                     : Cell{2 * center.x, 2 * center.y};
  auto radius = [twice](Cell p) { return Distance2({2 * p.x, 2 * p.y}, twice); };
  plan.slots.reserve(size);
  std::unordered_map<int, int> by_cell;
  if (pattern.empty()) {
    for (int y = 0; y < side; ++y)
      for (int x = 0; x < side; ++x)
        plan.slots.push_back({first + Cell{x, y}});
  } else {
    for (Cell delta : pattern) {
      const Cell p = center + delta;
      if (p.Valid()) by_cell[p.Key()] = static_cast<int>(plan.slots.size());
      plan.slots.push_back({p});
    }
  }

  std::vector<int> nearest(n), inside(size), position(n, -1);
  std::iota(nearest.begin(), nearest.end(), 0);
  std::iota(inside.begin(), inside.end(), 0);
  std::ranges::stable_sort(nearest, {}, [&](int i) { return radius(units[i]); });
  std::ranges::stable_sort(inside, {}, [&](int j) { return radius(plan.slots[j].at); });

  // A unit already occupying a valid slot keeps it. An infantry stack can
  // claim the cell only once; the others are candidates for separate slots.
  std::vector<bool> fixed(size);
  for (int i : nearest) {
    int j;
    if (!pattern.empty()) {
      auto it = by_cell.find(units[i].Key());
      if (it == by_cell.end()) continue;
      j = it->second;
    } else {
      const Cell d = units[i] - first;
      if (d.x < 0 || d.y < 0 || d.x >= side || d.y >= side) continue;
      j = d.y * side + d.x;
    }
    if (fixed[j] || !board.CanPark(i, units[i])) continue;
    position[i] = j;
    plan.slots[j].unit = i;
    fixed[j] = true;
  }

  // Walk alternating paths only if a direct slot is unavailable. A unit
  // with fewer movement options can then use an earlier unit's slot without
  // displacing that unit from the square or losing the near-first priority.
  std::vector<int> via(size, -1), queue;
  queue.reserve(n);
  for (int root : nearest) {
    if (position[root] >= 0) continue;
    queue.clear();
    queue.push_back(root);
    std::ranges::fill(via, -1);
    int vacancy = -1;
    for (size_t head = 0; head < queue.size() && vacancy < 0; ++head) {
      const int i = queue[head];
      int best = -1;
      for (int j : inside) {
        const auto& s = plan.slots[j];
        if (fixed[j] || via[j] >= 0 || !s.at.Valid()) continue;
        if (vacancy >= 0 && radius(s.at) > radius(plan.slots[vacancy].at)) break;
        if (s.unit >= 0 || !board.CanPark(i, s.at)) continue;
        const int distance = Distance2(units[i], s.at);
        if (vacancy < 0 || distance < best) {
          vacancy = j;
          best = distance;
        }
      }
      if (vacancy >= 0) {
        via[vacancy] = i;
        break;
      }
      for (int j : inside) {
        const auto& s = plan.slots[j];
        if (fixed[j] || via[j] >= 0 || s.unit < 0 || !board.CanPark(i, s.at))
          continue;
        via[j] = i;
        queue.push_back(s.unit);
      }
    }
    // A failed search exhausted every exit from the visited slots. They
    // cannot help subsequent arrivals either.
    if (vacancy < 0) {
      for (int j : inside)
        if (via[j] >= 0) fixed[j] = true;
    }
    while (vacancy >= 0) {
      const int i = via[vacancy];
      const int old = position[i];
      position[i] = vacancy;
      plan.slots[vacancy].unit = i;
      vacancy = old;
    }
  }

  for (auto& slot : plan.slots) {
    slot.available = slot.unit >= 0 ||
        (slot.at.Valid() && std::ranges::any_of(nearest, [&](int i) {
          return board.CanPark(i, slot.at);
        }));
  }
  for (int i : nearest) {
    const int j = position[i];
    if (j >= 0) plan.orders.push_back({i, plan.slots[j].at, j / side + 1});
  }
  return plan;
}
}  // namespace yrtr::backend::features::square
