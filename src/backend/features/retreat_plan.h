#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "backend/features/coast_plan.h"

namespace yrtr::backend::features::retreat {
using coast::Cell;

struct Thresholds {
  double red, yellow;
  static Thresholds FromRules(double red, double yellow);
};

struct Sample {
  Cell position;
  int frame;
  int health, strength;
  bool busy;
  bool pending_order;
};

// Only value data survives a game update. Never save Destination or Target.
struct Trip {
  std::optional<Cell> home;
  Cell last{-1, -1};
  int seen = -1, quiet_since = -1, previous_hp = 0;
  bool armed = false;
  bool Observe(Sample sample, Thresholds thresholds);
};

struct Board {
  virtual ~Board() = default;
  virtual bool CanStop(Cell p) const = 0;
  virtual bool Irradiated(Cell p) const = 0;
};

// One spatial index for all triggers in a tick. Ranges are in map cells.
class Pressure {
 public:
  void Add(Cell position, int radius);
  int At(Cell position) const;
  void UseCache();

 private:
  int Raw(Cell position) const;
  struct Entry { int key = -1, value = 0; };
  mutable std::vector<Entry> cache_;
  struct Source { Cell center; int radius; };
  static constexpr int kSide = 32;
  std::vector<std::vector<Source>> bins_{kSide * kSide};
  std::vector<Source> wide_;
};

struct Service { Cell at; int radius; };
std::optional<Cell> Choose(Cell current, std::optional<Cell> home,
                           const Board& board, const Pressure& pressure,
                           std::span<const Service> services = {}, int* selected = nullptr);

}  // namespace yrtr::backend::features::retreat
