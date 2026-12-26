#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace yrtr::backend::features::minimap {

struct Dot {
  int x, y;
  uint32_t color;
  bool operator==(const Dot&) const = default;
};

struct View {
  uint32_t epoch = 0, house = 0;
  uintptr_t surface = 0, terrain = 0;
  int width = 0, height = 0, dx = 0, dy = 0;
  float scale = 0;
  bool operator==(const View&) const = default;

  bool Valid() const {
    return epoch && house && surface && terrain && surface != terrain &&
           width > 0 && width <= 1024 && height > 0 && height <= 1024 &&
           dx >= -1024 && dx <= 1024 && dy >= -1024 && dy <= 1024 &&
           scale > 0 && scale <= 256;
  }

  std::optional<Dot> Project(int world_x, int world_y, uint32_t color) const {
    constexpr int limit = 512 * 256;
    if (!Valid() || world_x < 0 || world_x >= limit || world_y < 0 || world_y >= limit)
      return {};
    const double x = (world_x - world_y + dx * 256) * (double(scale) / 256);
    const double y = (world_x + world_y - dy * 256) * (double(scale) / 256);
    if (x < 0 || x >= width || y < 0 || y >= height) return {};
    return Dot{int(x), int(y), color};
  }
};

template<class Unit>
bool Present(const Unit& unit) {
  return unit.IsAlive && unit.Health > 0 && !unit.InLimbo && !unit.IsSinking &&
         !unit.IsCrashing && !unit.Transporter && !unit.BeingWarpedOut && !unit.WarpingOut;
}

constexpr bool Supplement(bool cloaked, bool underground, bool radar_invisible,
                          bool tracked, bool obscured) {
  return cloaked || underground || radar_invisible || (!tracked && obscured);
}

struct Layer {
  View view;
  std::vector<Dot> dots;
  int frame = -1;

  template<class Collect, class Refresh, class Invalidate>
  void Update(const View& next, int now, Collect collect, Refresh refresh, Invalidate invalidate) {
    if (!next.Valid()) return Hide(refresh);
    const bool rebuild = view != next || now < frame;
    pending_.clear();
    collect(next, pending_);
    if (!rebuild && pending_ == dots) {
      frame = now;
      return;
    }
    slots_.resize(next.width * next.height);
    const auto slot = [&](const Dot& dot) -> uint32_t& {
      return slots_[dot.y * next.width + dot.x];
    };
    uint32_t count = 0;
    for (const auto dot : pending_) {
      if (dot.x < 0 || dot.y < 0 || dot.x >= next.width || dot.y >= next.height) continue;
      auto& index = slot(dot);
      if (!index) index = ++count;
      pending_[index - 1] = dot;
    }
    pending_.resize(count);
    if (!rebuild) {
      for (const auto& old : dots) {
        auto& index = slot(old);
        if (!index) invalidate(old);
        else if (pending_[index - 1].color == old.color) index = 0;
      }
    }
    view = next;
    frame = now;
    dots.swap(pending_);
    if (rebuild) refresh();
    for (const auto& dot : dots) {
      auto& index = slot(dot);
      if (index) invalidate(dot);
      index = 0;
    }
  }

  template<class Refresh>
  void Hide(Refresh refresh) {
    if (!view.epoch) return;
    view = {};
    frame = -1;
    dots.clear();
    pending_.clear();
    refresh();
  }

 private:
  std::vector<Dot> pending_;
  std::vector<uint32_t> slots_;
};

}
