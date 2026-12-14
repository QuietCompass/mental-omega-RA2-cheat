#pragma once

#include <cstdint>
#include <map>
#include <optional>

#include "backend/features/coast_plan.h"

namespace yrtr::backend::features::spin {
using coast::Cell;

// Read-only observations from one game frame. OwnMove means the native
// destination still matches our most recent order and no other task took over.
enum class Task { Idle, OwnMove, Busy };
struct Vehicle {
  Cell cell;
  int x, y;  // world coordinates, 256 per tile
  uint16_t facing;
  Task task;
  bool turning;
};

struct Board {
  virtual ~Board() = default;
  virtual std::optional<Vehicle> Read(uint32_t id, std::optional<Cell> goal) const = 0;
  virtual Cell Neighbour(Cell from, int direction) const = 0;
  virtual bool Open(uint32_t id, Cell to) const = 0;
  virtual bool Move(uint32_t id, Cell to) = 0;
  virtual bool Stop(uint32_t id, Cell expected) = 0;
};

class Squad {
 public:
  void Capture(uint32_t unit, int event_id);
  void TakeOver(int event_id);
  void Advance(int frame, Board& board, bool stopping = false);
  bool Includes(uint32_t id) const { return members_.contains(id); }
  uint32_t Count() const { return static_cast<uint32_t>(members_.size()); }

 private:
  struct Member {
    int event_id = 0;
    std::optional<Cell> anchor, goal;
    int sent = 0, observed = -1, next_frame = 0;
    uint16_t heading = 0;
    int x = 0, y = 0;
    bool braking = false;
    int alternative = 0;
  };
  std::map<uint32_t, Member> members_;
  int last_frame_ = -1;
  uint32_t cursor_ = 0;
};

}  // namespace yrtr::backend::features::spin
