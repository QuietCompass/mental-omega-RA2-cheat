#pragma once

#include <optional>
#include <span>
#include <vector>

namespace yrtr::backend::features::coast {

struct Cell {
  int x, y;
  bool operator==(const Cell&) const = default;
  Cell operator+(Cell d) const { return {x + d.x, y + d.y}; }
  Cell operator-(Cell d) const { return {x - d.x, y - d.y}; }
  bool Valid() const { return x >= 0 && x < 512 && y >= 0 && y < 512; }
  int Key() const { return y * 512 + x; }
};

enum class Surface { Blocked, Land, Beach, Water };
struct Tile {
  Surface surface = Surface::Blocked;
  int height = 0;
  bool ramp = false;
  bool passable = false;  // Amphibious approach, independent of parked units.
};

// Lower values get first choice of front-row positions.
enum class Rank { Vehicle, UncrushableInfantry, Infantry };

struct Board {
  virtual Rank FrontRank(int) const { return Rank::Vehicle; }
  virtual Tile Read(Cell pos) const = 0;
  virtual bool CanPark(int unit, Cell pos) const = 0;
  virtual ~Board() = default;
};

struct Order {
  int unit;
  Cell to;
  int row;
};

struct Counts {
  int front = 0, back = 0;
  bool busy = false;
};

// Send the completed plan in priority order. Never retry a partial batch
// on a later frame, when the player's intent may already have changed.
template <class Accept>
Counts Dispatch(std::span<const Order> orders, Accept accept) {
  Counts result;
  for (const auto& order : orders) {
    if (!accept(order)) {
      result.busy = true;
      break;
    }
    ++(order.row == 1 ? result.front : result.back);
  }
  return result;
}

enum class Result { Ready, NoShore, Disconnected, NoSpace };
struct Plan {
  Result result = Result::NoShore;
  std::vector<Order> orders;
};

// Indices refer only to the units passed in this call. No engine pointers
// or map data are retained by the planner.
Plan Arrange(const Board& board, std::span<const Cell> units, Cell start,
             std::optional<Cell> finish = std::nullopt);

}  // namespace yrtr::backend::features::coast
