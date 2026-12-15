#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace yrtr::backend::features::support {

struct Seat {
  int space;
  bool empty;
};
struct Choice {
  int unit, seat, size, distance;
};

inline std::vector<Choice> Assign(int units, std::vector<Seat> seats,
                                  std::vector<Choice> choices, bool garrison) {
  std::vector<bool> placed(units);
  std::vector<Choice> result;
  // Large passengers have fewer alternatives. Prefer a close match on ties.
  std::ranges::stable_sort(choices, [](const Choice& a, const Choice& b) {
    return a.size != b.size ? a.size > b.size : a.distance < b.distance;
  });
  if (garrison) {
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
  for (auto c : choices) {
    auto& slot = seats[c.seat];
    if (placed[c.unit] || c.size <= 0 || c.size > slot.space) continue;
    slot.space -= c.size;
    placed[c.unit] = true;
    result.push_back(c);
  }
  return result;
}

struct Miner {
  static constexpr int kIdle = 225, kWait = 90, kRetry = 450;
  int since = -1, sent = -1, last = -1, seen = -1;
  bool manual = false;

  void TakeOver(bool harvest = false) {
    manual = !harvest;
    since = sent = -1;
  }
  enum Result { Wait, Try, Failed };
  Result Observe(int frame, int pos, bool idle, bool mining) {
    seen = frame;
    if (mining) since = sent = -1;
    if (!idle || pos != last || manual || mining) {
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
