#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <span>
#include <vector>

namespace yrtr::backend::features::disguise {

enum class Role { None, Spy, Other, Demolition, Parasite, Tunnel, Trap, Landing, Pillbox };

struct Traits {
  bool enemy, agent, disguised, on_map, carried, obscured, reveal;
};

constexpr Role Classify(Traits t) noexcept {
  if (!t.enemy || !t.on_map || t.carried || (t.obscured && !t.reveal))
    return Role::None;
  if (t.agent) return Role::Spy;
  return t.disguised ? Role::Other : Role::None;
}

// Created once by the overlay canvas, before the tactical surface is locked.
// These are owned RGB565 pixels. No game objects are retained by the painter.
struct Label {
  static constexpr int width = 50, height = 26;
  std::array<uint16_t, width * height> pixels{};
  uint16_t accent = 0;
  bool compact = false;
  bool countdown = false;
  bool crate = false;
  static constexpr int crate_width = 30;
  int Width() const noexcept { return crate ? crate_width : width; }
};

const Label& GetLabel(Role role);
inline constexpr int kLandingSeconds = 30;
const Label& LandingLabel(int seconds);

struct Badge {
  int x, y;
  const Label* label;
};

class Badges {
 public:
  void Update(bool enabled, uint64_t epoch, bool reveal);
  void Clear() noexcept;
  std::span<const Badge> Items() const noexcept { return items_; }

 private:
  uint64_t epoch_ = 0;
  bool reveal_ = false;
  std::chrono::steady_clock::time_point next_{};
  std::vector<Badge> items_;
};

}  // namespace yrtr::backend::features::disguise
