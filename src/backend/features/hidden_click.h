#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

namespace yrtr::backend::features {

namespace hidden {

struct Pick {
  uint32_t epoch = 0, unit = 0, type = 0, owner = 0, player = 0;
  bool operator==(const Pick&) const = default;
};

enum class Result { Native, Inspect, Ground, Rejected, Select };
struct Click {
  Result result = Result::Native;
  Pick pick;
  int x = 0, y = 0;
};

struct Selection {
  bool own = false, other = false;
  void Add(bool mine) { (mine ? own : other) = true; }
};

constexpr Result Route(Selection selection, bool enemy, bool surface,
                       bool proxy_selectable) {
  if (!selection.own)
    return proxy_selectable && enemy ? Result::Select : Result::Inspect;
  if (selection.other || !enemy) return Result::Native;
  return surface ? Result::Ground : Result::Rejected;
}

template <class Action>
constexpr Action SelectionAction(Action original) {
  return original == Action::ToggleSelect ? original : Action::Select;
}

template <class Unit, class Verify>
bool KeepSelection(const Unit* unit, bool proxy, uint32_t epoch, Verify verify) {
  using State = decltype(unit->CloakState);
  return proxy && epoch && unit && unit->IsSelected &&
         (unit->CloakState == State::Cloaking || unit->CloakState == State::Cloaked) &&
         !unit->Transporter && !unit->BeingWarpedOut && !unit->WarpingOut &&
         !unit->IsSinking && !unit->IsCrashing && verify(unit, epoch);
}

constexpr int HitScore(int64_t dx, int64_t dy, bool infantry) {
  const int rx = infantry ? 10 : 19, ry = infantry ? 16 : 18;
  dy += infantry ? 10 : 6;
  if (dx < -rx || dx > rx || dy < -ry || dy > ry) return -1;
  const int score = int(dx * dx * 1024 / (rx * rx) + dy * dy * 1024 / (ry * ry));
  return score <= 1024 ? score : -1;
}

struct DragBox {
  int left, top, right, bottom;
  constexpr bool Contains(int x, int y) const {
    return (left || top) &&
        x >= std::min(left, right) && x <= std::max(left, right) &&
        y >= std::min(top, bottom) && y <= std::max(top, bottom);
  }
};

template <class Entry, size_t Capacity>
class BoxCandidates {
 public:
  BoxCandidates(Entry (&items)[Capacity], int& count, DragBox box,
                int camera_x, int camera_y)
      : items_(items), count_(count), first_(count), end_(count), box_(box),
        camera_x_(camera_x), camera_y_(camera_y) {}
  BoxCandidates(const BoxCandidates&) = delete;
  BoxCandidates& operator=(const BoxCandidates&) = delete;
  ~BoxCandidates() {
    if (first_ == end_ || count_ != end_) return;
    count_ = first_;
    for (int i = first_; i < end_; ++i) items_[i] = saved_[i - first_];
  }

  bool Full() const {
    return end_ < 0 || static_cast<size_t>(end_) >= Capacity || count_ != end_;
  }

  template <class Unit>
  bool Add(Unit* unit, int x, int y) {
    if (!unit || Full() || !box_.Contains(x, y)) return false;
    const int64_t px = int64_t(camera_x_) + x, py = int64_t(camera_y_) + y;
    if (!std::in_range<int>(px) || !std::in_range<int>(py)) return false;
    for (int i = 0; i < end_; ++i)
      if (items_[i].Techno == unit) return false;
    saved_[end_ - first_] = items_[end_];
    items_[end_] = {unit, static_cast<int>(px), static_cast<int>(py)};
    count_ = ++end_;
    return true;
  }

 private:
  Entry (&items_)[Capacity];
  int& count_;
  int first_, end_;
  DragBox box_;
  int camera_x_, camera_y_;
  std::array<Entry, Capacity> saved_;
};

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
