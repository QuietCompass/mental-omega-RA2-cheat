#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include "backend/features/coast_plan.h"

namespace yrtr::backend::features::support {

// Civilian occupation is reported as Capture by the infantry cursor.
// Some occupiable structures also accept Enter. This check is only for an
// Occupier paired with a validated CanBeOccupied building with free seats.
template<class Action>
constexpr bool GarrisonCursor(Action a) {
  return a == Action::Capture || a == Action::Enter;
}

// Locate the eight-neighbour perimeter of the actual foundation. A building
// centre is usually blocked and cannot establish a path to the building.
// A click samples each footprint once, regardless of the number of soldiers.
template<class Occupies>
std::vector<coast::Cell> GarrisonEdges(coast::Cell center, int w, int h, Occupies occupies) {
  std::vector<coast::Cell> edge;
  if (!center.Valid() || w <= 0 || h <= 0 || w > 512 || h > 512) return edge;
  const int left = std::max(0, center.x - w), top = std::max(0, center.y - h);
  const int right = std::min(511, center.x + w), bottom = std::min(511, center.y + h);
  const int stride = right - left + 1;
  std::vector<unsigned char> mask(stride * (bottom - top + 1));
  for (int y = top; y <= bottom; ++y) {
    for (int x = left; x <= right; ++x) {
      if (!occupies(coast::Cell{x,y})) continue;
      mask[(y-top)*stride + x-left] = 2;
      for (int j = std::max(top,y-1); j <= std::min(bottom,y+1); ++j)
        for (int i = std::max(left,x-1); i <= std::min(right,x+1); ++i) {
          auto& value = mask[(j-top)*stride + i-left];
          if (!value) value = 1;
        }
    }
  }
  for (int i = 0; i < std::ssize(mask); ++i)
    if (mask[i] == 1) edge.push_back({left+i%stride, top+i/stride});
  return edge;
}

struct Seat {
  int space;
  bool empty;
  int used = 0;  // Occupied volume, independent of passenger count.
  std::vector<uint32_t> aboard{};
};
struct Choice {
  int unit, seat, size, distance;
  uint32_t kind = 0;
};

std::vector<Choice> PlanTransport(int units, std::vector<Seat> seats,
                                  std::vector<Choice> choices, int limit);

inline std::vector<Choice> Assign(int units, std::vector<Seat> seats,
                                  std::vector<Choice> choices, bool garrison,
                                  int order_limit = std::numeric_limits<int>::max()) {
  if (!garrison)
    return PlanTransport(units, std::move(seats), std::move(choices), order_limit);
  std::vector<bool> placed(units);
  std::vector<Choice> result;
  // Garrisoning keeps its own nearest-first, empty-building-first matching.
  std::ranges::stable_sort(choices, [](const Choice& a, const Choice& b) {
    return a.size != b.size ? a.size > b.size : a.distance < b.distance;
  });
  // Two passes share the same augmenting paths. Restrict capacity to
  // one per empty house first, then release all other seats. A swap never
  // empties an already covered house.
  std::vector<std::vector<int>> links(units), residents(seats.size());
  std::vector<int> match(units, -1), via(seats.size(), -1), queue;
  for (int e = 0; e < std::ssize(choices); ++e)
    if (choices[e].size == 1) links[choices[e].unit].push_back(e);
  for (bool cover : {true, false}) {
    for (int edge = 0; edge < std::ssize(choices); ++edge) {
      const int root = choices[edge].unit;
      if (links[root].empty() || match[root] >= 0 || edge != links[root].front()) continue;
      queue.assign(1, root);
      std::ranges::fill(via, -1);
      int vacancy = -1;
      for (size_t head = 0; head < queue.size() && vacancy < 0; ++head) {
        for (int e : links[queue[head]]) {
          const int seat = choices[e].seat;
          if (via[seat] >= 0 || (cover && !seats[seat].empty)) continue;
          via[seat] = e;
          const int limit = cover ? std::min(1, seats[seat].space) : seats[seat].space;
          if (std::ssize(residents[seat]) < limit) { vacancy = seat; break; }
          for (int member : residents[seat]) queue.push_back(member);
        }
      }
      while (vacancy >= 0) {
        const int e = via[vacancy], u = choices[e].unit;
        residents[vacancy].push_back(u);
        vacancy = match[u] < 0 ? -1 : choices[match[u]].seat;
        if (vacancy >= 0) std::erase(residents[vacancy], u);
        match[u] = e;
      }
    }
  }
  for (bool first_only : {true,false}) {
    for (int e = 0; e < std::ssize(choices); ++e) {
      const auto& c = choices[e];
      if (match[c.unit] != e || placed[c.unit] || (first_only && !seats[c.seat].empty))
        continue;
      result.push_back(c);
      placed[c.unit] = true;
      seats[c.seat].empty = false;
    }
  }
  return result;
}

// Mineral locations are shared by stalled miners. Only grid indices live
// across frames. Rebuild after the last request, on reset or on a new map.
struct OreSurvey {
  static constexpr int kSide = 512, kCells = kSide * kSide;
  static constexpr int kPage = 4096;
  std::vector<int> keys;
  int next = -1, last_frame = -1;
  bool Ready() const { return next == kCells; }
  void Start() { if (next < 0) next = 0; }
  void Reset() { keys.clear(); next = last_frame = -1; }

  template <class ContainsOre>
  void Step(int frame, ContainsOre contains_ore) {
    if (next < 0 || Ready() || frame == last_frame) return;
    last_frame = frame;
    const int end = std::min(kCells, next + kPage);
    for (; next < end; ++next)
      if (contains_ore(next)) keys.push_back(next);
  }
};

struct OreSearch {
  static constexpr int kPending = -2, kNone = -1, kProbes = 128;
  bool waiting = false;
  size_t cursor = 0;
  int best = kNone;
  // A miner may cross different terrain from the previous one. Only ask
  // the game about closer candidates, and budget unreachable fields too.
  template <class Accept>
  int Nearest(const OreSurvey& survey, int origin, Accept accept) {
    if (!survey.Ready()) return kPending;
    const auto distance = [origin](int key) {
      const int dx = key % OreSurvey::kSide - origin % OreSurvey::kSide;
      const int dy = key / OreSurvey::kSide - origin / OreSurvey::kSide;
      return dx*dx + dy*dy;
    };
    int probes = 0;
    const auto limit = std::min(survey.keys.size(), cursor + OreSurvey::kPage);
    while (cursor < limit && probes < kProbes) {
      const int key = survey.keys[cursor++];
      if (key == origin || (best != kNone && distance(key) >= distance(best))) continue;
      ++probes;
      if (accept(key)) best = key;
    }
    if (cursor < survey.keys.size()) return kPending;
    // A previously accepted tile can disappear while processing other pages.
    if (best != kNone && !accept(best)) {
      cursor = 0;
      best = kNone;
      return kPending;
    }
    return best;
  }
};

struct Miner {
  static constexpr int kIdle = 225, kWait = 90, kRetry = 450;
  int since = -1, sent = -1, last = -1, seen = -1;
  bool manual = false;
  OreSearch search;

  void TakeOver(bool harvest = false) {
    search = {};
    manual = !harvest;
    since = sent = -1;
  }
  enum Result { Wait, Try, Failed };
  Result Observe(int frame, int pos, bool idle, bool mining) {
    seen = frame;
    if (!idle || pos != last || manual || mining) {
      search = {};
      last = pos;
      since = sent = -1;
      return Wait;
    }
    if (sent >= 0) {
      if (frame - sent < kWait) return Wait;
      sent = -1;
      since = frame + kRetry - kIdle;
      return Failed;
    }
    if (since < 0) since = frame;
    return frame - since >= kIdle ? Try : Wait;
  }
  void Attempt(int frame, bool ok) {
    search = {};
    sent = ok ? frame : -1;
    since = ok ? -1 : frame + kRetry - kIdle;
  }
};

constexpr bool LowHealth(int hp, int strength, double red) {
  return hp > 0 && strength > 0 && double(hp) / strength <= red;
}

// Prefer the exact producer. Shared queues may lack a building reference.
struct Producer {
  int selected = -1, score = 0;
  bool tie = false;
  void Consider(int index, bool direct, bool primary, bool compatible) {
    const int rank = direct ? (primary ? 5 : 4) : compatible ? (primary ? 3 : 1) : 0;
    if (rank > score) {
      score = rank;
      selected = index;
      tie = false;
    } else if (rank == score) tie = true;
  }
  int Pick() const { return score == 1 && tie ? -1 : selected; }
};

}  // namespace yrtr::backend::features::support
