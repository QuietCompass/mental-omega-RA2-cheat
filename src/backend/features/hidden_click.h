#pragma once

#include <cstdint>

namespace yrtr::backend::features {

namespace hidden {

struct Pick {
  uint32_t epoch = 0, unit = 0, type = 0, owner = 0, player = 0;
  bool operator==(const Pick&) const = default;
};

enum class Result { Native, Inspect, Ground, Rejected };
struct Click {
  Result result = Result::Native;
  Pick pick;
  int x = 0, y = 0;
};

struct Selection {
  bool own = false, other = false;
  void Add(bool mine) { (mine ? own : other) = true; }
};

constexpr Result Route(Selection selection, bool enemy, bool surface) {
  if (!selection.own) return Result::Inspect;
  if (selection.other || !enemy) return Result::Native;
  return surface ? Result::Ground : Result::Rejected;
}

constexpr int HitScore(int64_t dx, int64_t dy, bool infantry) {
  const int rx = infantry ? 10 : 19, ry = infantry ? 16 : 18;
  dy += infantry ? 10 : 6;
  if (dx < -rx || dx > rx || dy < -ry || dy > ry) return -1;
  const int score = int(dx * dx * 1024 / (rx * rx) + dy * dy * 1024 / (ry * ry));
  return score <= 1024 ? score : -1;
}

struct Cell {
  int x, y;
  bool operator==(const Cell&) const = default;
};

struct ForceCell {
  static inline thread_local ForceCell* current = nullptr;
  Cell cell;
  bool dispatched = false;
  explicit ForceCell(Cell pos) : cell(pos), prior_(current) { current = this; }
  ~ForceCell() { current = prior_; }
  ForceCell(const ForceCell&) = delete;
  ForceCell& operator=(const ForceCell&) = delete;

 private:
  ForceCell* prior_;
};

constexpr bool AllowDispatch(Cell requested, Cell actual, bool own,
                             bool selected, bool attack) {
  return own && selected && attack && requested == actual;
}

}

}
