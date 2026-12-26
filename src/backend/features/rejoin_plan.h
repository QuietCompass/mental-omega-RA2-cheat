#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <queue>
#include <span>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

#include "backend/features/coast_plan.h"

namespace yrtr::backend::features::rejoin {
using coast::Cell;
using Roster = std::unordered_set<uint32_t>;

inline bool Repaired(int hp, int strength) {
  return strength > 0 && int64_t(hp) * 10 >= int64_t(strength) * 9;
}

struct Receipt {
  int slot = -1, stamp = 0, order = 0, target = 0, destination = 0;
  bool Matches(const Receipt& other) const {
    return slot >= 0 && slot == other.slot && stamp == other.stamp && order == other.order &&
           target == other.target && destination == other.destination;
  }
};

struct Job {
  int group, event_id, start, next;
  uint32_t type;
  Receipt ours;
  Cell previous{-1, -1};
  int attempts = 0;

  bool Belongs(int frame, int number, uint32_t current_type,
               const std::optional<Receipt>& command) const {
    return number == -1 && current_type == type && frame >= start &&
           (frame == start || !command || ours.Matches(*command));
  }

  bool Progress(Cell from) {
    if (from != previous) attempts = 0;
    previous = from;
    return attempts < 3;
  }
};

template <class Lookup, class Pending>
bool SameGroup(int number, const Roster& original, std::span<const uint32_t> current,
               Lookup lookup, Pending pending) {
  if (current.empty()) return false;
  for (auto id : current)
    if (!original.contains(id)) return false;
  for (auto id : original) {
    if (pending(id)) continue;
    const auto active = lookup(id);
    if (active && *active != number) return false;
  }
  return true;
}

inline int Distance2(Cell a, Cell b) {
  const Cell delta = a - b;
  return delta.x * delta.x + delta.y * delta.y;
}

inline std::optional<Cell> Anchor(Cell from, std::span<const Cell> mates) {
  if (!from.Valid() || mates.empty()) return {};
  int x = 0, y = 0;
  for (Cell p : mates) {
    if (!p.Valid()) return {};
    x += p.x;
    y += p.y;
  }
  const auto n = static_cast<int>(mates.size());
  const Cell center{(x + n / 2) / n, (y + n / 2) / n};
  auto score = [&](Cell p) {
    return std::tuple{std::max(16, Distance2(center, p)), Distance2(from, p), p.Key()};
  };
  return *std::ranges::min_element(mates, {}, score);
}

inline bool Arrived(Cell from, Cell anchor) {
  return from.Valid() && anchor.Valid() && Distance2(from, anchor) <= 16;
}

template <class Open>
std::optional<Cell> NextLeg(Cell start, Cell anchor, Open open) {
  if (!start.Valid() || !anchor.Valid() || Arrived(start, anchor)) return {};
  struct Node { int distance, parent; };
  using Score = std::tuple<int, int, int>;
  std::priority_queue<Score, std::vector<Score>, std::greater<>> search;
  std::unordered_map<int, Node> nodes;
  const auto cell = [](int key) { return Cell{key % 512, key / 512}; };
  const auto estimate = [&](Cell p) {
    const int x = std::abs(p.x - anchor.x), y = std::abs(p.y - anchor.y);
    return 10 * std::max(x, y) + 4 * std::min(x, y);
  };
  const auto passable = [&](Cell p) {
    if (!p.Valid()) return false;
    const auto it = nodes.find(p.Key());
    if (it != nodes.end()) return it->second.distance >= 0;
    const bool clear = open(p);
    nodes.emplace(p.Key(), Node{clear ? std::numeric_limits<int>::max() : -1, -1});
    return clear;
  };
  nodes.emplace(start.Key(), Node{0, -1});
  search.emplace(estimate(start), 0, start.Key());
  constexpr Cell directions[] = {
      {1,0}, {0,1}, {-1,0}, {0,-1}, {1,1}, {1,-1}, {-1,1}, {-1,-1}};
  for (int visited = 0; !search.empty() && visited < 1024; ) {
    const auto [score, inverse, key] = search.top();
    search.pop();
    const int distance = -inverse;
    if (distance != nodes.at(key).distance) continue;
    ++visited;
    const Cell here = cell(key);
    if (Arrived(here, anchor)) {
      Cell goal = here;
      for (int at = key; at != start.Key(); ) {
        const int parent = nodes.at(at).parent;
        if (parent != start.Key()) {
          const int prior = nodes.at(parent).parent;
          if ((cell(at) - cell(parent)) != (cell(parent) - cell(prior))) goal = cell(parent);
        }
        at = parent;
      }
      const Cell delta = goal - start;
      const int steps = std::max(std::abs(delta.x), std::abs(delta.y));
      if (steps > 10) return start + Cell{delta.x / steps * 10, delta.y / steps * 10};
      return goal;
    }
    for (Cell d : directions) {
      const Cell to = here + d;
      const bool diagonal = d.x && d.y;
      if (!passable(to) || (diagonal && (!passable({here.x, to.y}) ||
                                        !passable({to.x, here.y})))) continue;
      const int cost = distance + (diagonal ? 14 : 10);
      auto& next = nodes.at(to.Key());
      if (cost >= next.distance) continue;
      next = {cost, key};
      search.emplace(cost + estimate(to), -cost, to.Key());
    }
  }
  return {};
}

}
