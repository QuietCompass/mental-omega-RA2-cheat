#pragma once

#include <cstddef>

#include "backend/features/coast_plan.h"

namespace yrtr::backend::features::square {
using coast::Board;
using coast::Cell;

struct Slot {
  Cell at;
  int unit = -1;
  bool available = false;
};

struct Plan {
  int side = 0;
  std::vector<Slot> slots;
  std::vector<coast::Order> orders;
};

enum class Outcome { Accepted, Skip, Full };

struct Batch {
  int side = 0;
  std::vector<coast::Order> orders;
  size_t next = 0;
  int accepted = 0;

  template <class Send>
  bool Drain(Send send) {
    while (next < orders.size()) {
      const auto result = send(orders[next]);
      if (result == Outcome::Full) return false;
      if (result == Outcome::Accepted) ++accepted;
      ++next;
    }
    return true;
  }
};

int Side(int count);
Plan Arrange(const Board& board, std::span<const Cell> units, Cell center,
             std::span<const Cell> pattern = {});

}
