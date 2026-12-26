#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "backend/features/coast_plan.h"

namespace yrtr::backend::features::retreat {
using coast::Cell;

struct Thresholds {
  double red, yellow, trigger;
  static Thresholds FromRules(double red, double yellow, int rank = 0);
  bool AtRetreatLine(int health, int strength) const {
    return strength > 0 && static_cast<double>(health) / strength <= trigger;
  }
};

struct Sample {
  Cell position;
  int frame;
  int health, strength;
  bool busy;
  bool pending_order;
};

struct Trip {
  std::optional<Cell> home;
  Cell last{-1, -1};
  int seen = -1, quiet_since = -1, previous_hp = 0;
  bool Ready() const { return next_ == Trigger::Early; }
  bool CheckInput(bool low) const {
    return next_ == Trigger::Red || (low && (Ready() || seen < 0));
  }
  void Accepted() { next_ = Trigger::None; }
  bool Observe(Sample sample, Thresholds thresholds);

 private:
  enum class Trigger { None, Early, Red };
  Trigger next_ = Trigger::None;
};

struct Board {
  virtual ~Board() = default;
  virtual bool CanStop(Cell p) const = 0;
  virtual bool Irradiated(Cell p) const = 0;
  virtual bool Passable(Cell p) const { return CanStop(p); }
};

template <class Index>
class Contacts {
 public:
  using Object = typename Index::mapped_type;
  using Target = typename Index::key_type;

  template <class Hostile>
  Contacts(std::span<const Object> units, Hostile hostile) {
    index_.reserve(units.size());
    for (auto* unit : units) {
      if (!unit) continue;
      const auto [it, added] = index_.try_emplace(unit, nullptr);
      if (added && hostile(*unit)) {
        it->second = unit;
        enemies_.push_back(unit);
      }
    }
  }

  bool Known(Target target) const { return index_.contains(target); }
  Object Enemy(Target target) const {
    const auto it = index_.find(target);
    return it == index_.end() ? nullptr : it->second;
  }
  std::span<const Object> Enemies() const { return enemies_; }

 private:
  Index index_;
  std::vector<Object> enemies_;
};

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

struct Gun { Cell position; int range, minimum; };
std::optional<Cell> ChooseRotation(Cell here, std::span<const Cell> attackers,
                                   std::span<const Cell> covering,
                                   std::optional<Gun> engagement,
                                   const Board& board, const Pressure& pressure);

}
