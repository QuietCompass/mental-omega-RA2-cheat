#include "backend/features/coast_plan.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace yrtr::backend::features::coast {
namespace {

constexpr Cell offset[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1},
                           {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};

int Distance(Cell a, Cell b) {
  const Cell d = a - b;
  return d.x * d.x + d.y * d.y;
}

bool Connected(Tile a, Tile b) {
  const int diff = std::abs(a.height - b.height);
  return diff == 0 || (diff == 1 && (a.ramp || b.ramp));
}

class Coast {
 public:
  explicit Coast(const Board& board) : board_(board) {}

  Tile At(Cell p) {
    if (!p.Valid()) return {};
    auto [it, fresh] = tiles_.try_emplace(p.Key());
    if (fresh) it->second = board_.Read(p);
    return it->second;
  }

  // A custom map may have a strip of several Beach cells, or isolated
  // decorative sand. Only accept a strip connected to navigable water.
  bool LeadsToWater(Cell first) {
    const Tile t = At(first);
    if (!t.passable) return false;
    if (t.surface == Surface::Water) return true;
    if (t.surface != Surface::Beach) return false;
    if (auto it = beach_.find(first.Key()); it != beach_.end()) return it->second;
    std::vector<Cell> queue{first};
    beach_[first.Key()] = false;
    bool water = false;
    for (size_t i = 0; i < queue.size(); ++i) {
      const Cell p = queue[i];
      for (int j = 0; j < 4; ++j) {
        const Cell n = p + offset[j];
        const Tile adjacent = At(n);
        if (!adjacent.passable || !Connected(At(p), adjacent)) continue;
        if (adjacent.surface == Surface::Water) water = true;
        if (adjacent.surface == Surface::Beach &&
            beach_.try_emplace(n.Key(), false).second) queue.push_back(n);
      }
    }
    for (Cell p : queue) beach_[p.Key()] = water;
    return water;
  }

  // Keep occupied positions in the contour so that a vehicle or building
  // doesn't split a continuous shoreline. Test occupation when matching.
  int Front(Cell p) {
    const Tile here = At(p);
    if (here.surface != Surface::Land) return 0;
    auto [it, fresh] = fronts_.try_emplace(p.Key(), 0);
    if (fresh) {
      for (int j = 0; j < 4; ++j) {
        const Cell n = p + offset[j];
        if (Connected(here, At(n)) && LeadsToWater(n)) it->second |= 1 << j;
      }
      // A landing can cross a grid corner between two shoreline cells.
      // Include the dry cell on the inland side so their diamonds share
      // edges via this cell. Never extend a straight beach past its end.
      if (!it->second) {
        for (int j = 4; j < 8; ++j) {
          const Cell d = offset[j];
          const Tile sideX = At({p.x + d.x, p.y});
          const Tile sideY = At({p.x, p.y + d.y});
          if (sideX.surface != Surface::Land || sideY.surface != Surface::Land ||
              !Connected(here, sideX) || !Connected(here, sideY)) continue;
          const Cell wet = p + d;
          if (Connected(here, At(wet)) && LeadsToWater(wet)) it->second |= 1 << j;
        }
      }
    }
    return it->second;
  }

  std::optional<Cell> Snap(Cell p) {
    if (!p.Valid()) return {};
    // Limit only the mouse snap distance, never the length of a beach.
    constexpr int radius = 8;
    std::optional<Cell> found;
    int best = radius * radius + 1;
    for (int dy = -radius; dy <= radius; ++dy) {
      for (int dx = -radius; dx <= radius; ++dx) {
        const Cell q{p.x + dx, p.y + dy};
        const int d = Distance(q, p);
        if (d < best && Front(q) && At(q).passable) {
          found = q;
          best = d;
        }
      }
    }
    return found;
  }

  std::vector<Cell> Trace(Cell first, std::optional<Cell> last) {
    // Walk water-facing edges, not a shortest path through the land cells.
    // A one-cell spit can have three such edges; visiting just its inland
    // neighbor leaves a free landing. Deduplicate cells only after walking.
    struct Edge {
      Cell land;
      int side;
      int parent;
      std::optional<Cell> corner;
    };
    std::vector<Edge> edges;
    std::unordered_set<int> seen;
    const auto add = [&](Cell p, int side, int parent,
                         std::optional<Cell> corner = {}) {
      if ((Front(p) & (1 << side)) && seen.insert(4 * p.Key() + side).second)
        edges.push_back({p, side, parent, corner});
    };
    const auto sideOf = [](Cell d) {
      return d.x ? (d.x > 0 ? 0 : 1) : (d.y > 0 ? 2 : 3);
    };
    const int start = Front(first);
    for (int j = 0; j < 4; ++j)
      if (start & (1 << j)) add(first, j, -1);
    // A click in a diagonal gap lies between two orthogonal shore edges.
    for (int j = 4; j < 8; ++j) {
      if (!(start & (1 << j))) continue;
      Cell dx{offset[j].x, 0}, dy{0, offset[j].y};
      add(first + dx, sideOf(dy), -1);
      add(first + dy, sideOf(dx), -1);
    }

    int end = -1;
    std::vector<Cell> closingCorners;
    for (int i = 0; i < std::ssize(edges); ++i) {
      const auto edge = edges[i];
      const Cell p = edge.land;
      if (p == last) {
        end = i;
        break;
      }
      const Cell d = offset[edge.side];
      for (Cell t : {Cell{-d.y, d.x}, Cell{d.y, -d.x}}) {
        const Cell a = p + t, b = a + d;
        if (Front(p) & (1 << sideOf(t))) {
          // Outside turn: the next edge belongs to the same land cell.
          add(p, sideOf(t), i);
        } else if (At(a).surface == Surface::Land && Connected(At(p), At(a))) {
          if (Front(a) & (1 << edge.side)) {
            add(a, edge.side, i);
          } else if (Front(a) && Connected(At(a), At(b))) {
            // Inside turn: include the diagonal gap on the landward side
            // as well as both direct contacts with the same water cell.
            const int nextSide = sideOf({-t.x, -t.y});
            if (!(Front(b) & (1 << nextSide))) continue;
            if (a == last) {
              end = i;
              break;
            }
            // Two searches can meet at an already visited edge around
            // a closed lake. The corner between them is still a landing.
            if (!last && seen.contains(4 * b.Key() + nextSide))
              closingCorners.push_back(a);
            add(b, nextSide, i, a);
          }
        }
      }
      if (end >= 0) break;
    }

    if (last && end < 0) return {};
    std::vector<int> route;
    if (last) {
      for (int i = end; i >= 0; i = edges[i].parent) route.push_back(i);
      std::ranges::reverse(route);
    } else {
      for (int i = 0; i < std::ssize(edges); ++i) route.push_back(i);
    }
    std::vector<Cell> line{first};
    std::unordered_set<int> included{first.Key()};
    const auto append = [&](Cell p) {
      if (included.insert(p.Key()).second) line.push_back(p);
    };
    for (const int i : route) {
      const auto& edge = edges[i];
      if (edge.corner) append(*edge.corner);
      append(edge.land);
    }
    if (last) append(*last);
    for (Cell p : closingCorners) append(p);
    return line;
  }

 private:
  const Board& board_;
  std::unordered_map<int, Tile> tiles_;
  std::unordered_map<int, int> fronts_;
  std::unordered_map<int, bool> beach_;
};

// Look through possible swaps before accepting a lower-priority unit on
// the front. A rear assignment must never demote a front-row vehicle.
class Matching {
 public:
  Matching(const Board& board, std::span<const Cell> units)
      : board_(board), units_(units), taken_(units.size(), -1) {
    for (int i = 0; i < std::ssize(units); ++i)
      ranks_.push_back(board.FrontRank(i));
  }

  void Add(Cell p, int row) {
    if (Full()) return;
    const int root = static_cast<int>(orders_.size());
    orders_.push_back({-1, p, row});
    std::vector<int> queue{root}, via(units_.size(), -1);
    Rank preferred = Rank::Infantry;
    if (row == 1) {
      for (int u = 0; u < std::ssize(units_); ++u)
        if (taken_[u] < 0) preferred = std::min(preferred, ranks_[u]);
    }
    int best = -1;
    for (size_t index = 0; index < queue.size(); ++index) {
      const int slot = queue[index];
      const Cell target = orders_[slot].to;
      for (int u = 0; u < std::ssize(units_); ++u) {
        if (via[u] != -1) continue;
        if (row == 2 && orders_[slot].row == 1 &&
            ranks_[u] > ranks_[orders_[slot].unit]) continue;
        if (!board_.CanPark(u, target)) continue;
        via[u] = slot;
        if (taken_[u] >= 0) {
          queue.push_back(taken_[u]);
        } else if (best < 0 || (row == 1 && ranks_[u] < ranks_[best]) ||
                   (via[best] == slot && (row == 2 || ranks_[u] == ranks_[best]) &&
                    Distance(units_[u], target) < Distance(units_[best], target))) {
          best = u;
        }
      }
      if (best >= 0 && (row == 2 || ranks_[best] == preferred)) break;
    }
    if (best < 0) {
      orders_.pop_back();
      return;
    }
    while (best >= 0) {
      const int dest = via[best];
      const int old = orders_[dest].unit;
      orders_[dest].unit = best;
      taken_[best] = dest;
      best = old;
    }
  }

  bool Full() const { return orders_.size() == units_.size(); }
  Plan Finish() {
    return {orders_.empty() ? Result::NoSpace : Result::Ready, std::move(orders_)};
  }

 private:
  const Board& board_;
  std::span<const Cell> units_;
  std::vector<int> taken_;
  std::vector<Rank> ranks_;
  std::vector<Order> orders_;
};

}  // namespace

Plan Arrange(const Board& board, std::span<const Cell> units, Cell start,
             std::optional<Cell> finish) {
  Coast coast(board);
  const auto first = coast.Snap(start);
  if (!first) return {};
  std::optional<Cell> end;
  if (finish) {
    end = coast.Snap(*finish);
    if (!end) return {};
    if (end == first) end.reset();  // Both pixels snapped to the same shore cell.
  }
  const auto line = coast.Trace(*first, end);
  if (line.empty()) return {Result::Disconnected, {}};
  Matching match(board, units);
  for (Cell p : line) {
    if (coast.At(p).passable) match.Add(p, 1);
    if (match.Full()) return match.Finish();
  }
  std::unordered_set<int> behind;
  for (Cell p : line) {
    const int sides = coast.Front(p);
    const auto addBack = [&](Cell back) {
      const Tile t = coast.At(back);
      if (t.surface == Surface::Land && Connected(coast.At(p), t) &&
          !coast.Front(back) && behind.insert(back.Key()).second)
        match.Add(back, 2);
    };
    for (int j = 0; j < 8; ++j) {
      if (!(sides & (1 << j))) continue;
      const Cell d = offset[j];
      if (d.x && d.y) {
        addBack({p.x - d.x, p.y});
        addBack({p.x, p.y - d.y});
      }
      addBack(p - d);
      if (match.Full()) return match.Finish();
    }
  }
  return match.Finish();
}

}  // namespace yrtr::backend::features::coast
