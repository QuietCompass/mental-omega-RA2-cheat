#include "backend/features/spin_plan.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <unordered_set>
#include <vector>

namespace yrtr::backend::features::spin {
namespace {
constexpr int kMinCycle = 10;
constexpr int kSettle = 2;
constexpr int kConfirmTimeout = 90;
constexpr int kTurnTimeout = 12;
constexpr int kMaxStarts = 6;
// Stop after about 34 degrees, before a normal 90-135 degree turn finishes.
// If the vehicle starts moving sooner, brake at 1/8 of a cell instead.
constexpr int kTurn = 0x1800;
constexpr int kEarlyTurn = 0x0800;  // ~11 degrees when acknowledgement was slow.
constexpr int kDrift = 32;

bool Nearby(Cell a, Cell b) {
  return std::abs(a.x - b.x) <= 1 && std::abs(a.y - b.y) <= 1;
}

int Arc(uint16_t a, uint16_t b) {
  const int d = std::abs(int(a) - int(b));
  return std::min(d, 65536 - d);
}
}  // namespace

void Squad::Capture(uint32_t unit, int event_id) {
  members_.try_emplace(unit, Member{.event_id = event_id});
}

void Squad::TakeOver(int event_id) {
  std::erase_if(members_, [event_id](const auto& item) {
    return item.second.event_id == event_id;
  });
}

void Squad::Advance(int frame, Board& board, bool stopping) {
  if (frame < last_frame_) members_.clear();
  if ((!stopping && frame == last_frame_) || members_.empty()) return;
  last_frame_ = frame;
  std::unordered_set<int> claimed;
  struct Ready { uint32_t id; Vehicle unit; };
  std::vector<Ready> ready;
  // Stop pending turns before starting new ones. Never overwrite an unrelated
  // order even if it arrives between the initial click and command execution.
  for (auto it = members_.begin(); it != members_.end();) {
    const auto id = it->first;
    auto& m = it->second;
    const auto v = board.Read(id, m.goal);
    if (!v || (stopping && (!m.goal || m.braking))) {
      it = members_.erase(it);
      continue;
    }
    if (m.goal) {
      const bool confirmed = v->task == Task::OwnMove;
      if (confirmed && m.observed < 0) m.observed = frame;
      const bool expired = frame - m.sent >= kConfirmTimeout;
      if (confirmed) {
        const bool drift = std::abs(int64_t(v->x) - m.x) >= kDrift ||
                           std::abs(int64_t(v->y) - m.y) >= kDrift;
        // The stop itself also needs time to arrive. Use the first visible
        // change after a slow acknowledgement rather than waiting another
        // full turn interval. This is measured in simulation frames.
        const int threshold = m.observed - m.sent >= 4 ? kEarlyTurn : kTurn;
        if (!m.braking && (stopping || drift || Arc(v->facing, m.heading) >= threshold ||
                          frame - m.observed >= kTurnTimeout)) {
          // Retry a full outgoing ring only while this exact move still owns
          // the destination. Successful native stops are never repeated.
          if (board.Stop(id, *m.goal)) {
            m.braking = true;
            m.next_frame = std::max(m.next_frame, frame + kSettle);
          }
        }
        if (stopping && m.braking) {
          it = members_.erase(it);
          continue;
        }
      } else if (m.observed >= 0 || expired || v->cell == *m.goal) {
        // The engine has either finished our stop or declined the turn.
        // Try a different direction on rejection. Do not chase a missed goal.
        if (m.observed < 0 && expired) m.alternative = (m.alternative + 1) % 3;
        m.goal.reset();
        m.next_frame = std::max(m.next_frame, frame + kSettle);
      }
      if (m.goal) claimed.insert(m.goal->Key());
      if (stopping && !m.goal) {
        it = members_.erase(it);
        continue;
      }
      ++it;
      continue;
    }
    if (v->task == Task::Idle && !v->turning && v->cell.Valid() && frame >= m.next_frame) {
      if (!m.anchor) m.anchor = v->cell;
      if (!Nearby(*m.anchor, v->cell)) {
        // A transport or displacement must never pull a tank back remotely.
        it = members_.erase(it);
        continue;
      }
      ready.push_back({id, *v});
    }
    ++it;
  }
  // The map supplies the eight compass offsets. Keep requesting a turn
  // ahead of the observed hull. No fixed path or completed lap is required.
  auto next = std::ranges::upper_bound(ready, cursor_, {}, &Ready::id);
  std::rotate(ready.begin(), next, ready.end());
  int starts = 0;
  for (const auto& [id, v] : ready) {
    auto& m = members_.at(id);
    const int heading = ((int(v.facing) + 4096) / 8192) & 7;
    constexpr std::array offsets{3, 2, 1, 4, -3, -2, -1};
    for (int i = 0; i < int(offsets.size()); ++i) {
      const int k = i < 3 ? (i + m.alternative) % 3 : i;
      const int desired = (heading + offsets[k] + 8) & 7;
      const Cell p = board.Neighbour(v.cell, desired);
      if (!p.Valid() || p == v.cell || !Nearby(p, v.cell) || !Nearby(p, *m.anchor) ||
          claimed.contains(p.Key()) || !board.Open(id, p)) continue;
      if (!board.Move(id, p)) break;
      m.goal = p;
      m.sent = frame;
      m.observed = -1;
      m.braking = false;
      m.heading = v.facing;
      m.x = v.x;
      m.y = v.y;
      m.next_frame = frame + kMinCycle;
      claimed.insert(p.Key());
      cursor_ = id;
      ++starts;
      break;
    }
    if (!m.goal) m.next_frame = frame + kSettle;
    if (starts >= kMaxStarts) break;
  }
}

}  // namespace yrtr::backend::features::spin
