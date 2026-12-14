#include "backend/features/spin_plan.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>
#include <set>
#include <vector>

namespace {
using namespace yrtr::backend::features::spin;

void Check(bool ok, const char* label) {
  if (!ok) {
    std::cerr << "[FAIL] " << label << '\n';
    std::exit(1);
  }
}

constexpr Cell kHome{20, 20};
constexpr Cell offsets[] = {{0,-1}, {1,-1}, {1,0}, {1,1},
                            {0,1}, {-1,1}, {-1,0}, {-1,-1}};
Vehicle Parked(Cell p = kHome, uint16_t angle = 0) {
  return {p, p.x * 256 + 128, p.y * 256 + 128, angle, Task::Idle, false};
}

struct Action {
  uint32_t id;
  Cell to;
  bool stop;
};

struct Fixture final : Board {
  std::map<uint32_t, Vehicle> state;
  std::map<uint32_t, Cell> active;
  std::set<int> blocked;
  std::vector<Action> log;
  bool full = false;
  std::optional<Vehicle> Read(uint32_t id, std::optional<Cell> goal) const override {
    auto it = state.find(id);
    if (it == state.end()) return {};
    auto v = it->second;
    if (v.task == Task::OwnMove && (!goal || active.at(id) != *goal)) v.task = Task::Busy;
    return v;
  }
  Cell Neighbour(Cell p, int dir) const override { return p + offsets[dir]; }
  bool Open(uint32_t id, Cell to) const override {
    if (!to.Valid() || blocked.contains(to.Key())) return false;
    for (auto& [other, v] : state) if (id != other && v.cell == to) return false;
    return true;
  }
  bool Move(uint32_t id, Cell to) override {
    Check(Open(id, to), "no occupied or invalid destination");
    const auto delta = to - state.at(id).cell;
    Check(std::max(std::abs(delta.x), std::abs(delta.y)) == 1, "one neighbor only");
    if (full) return false;
    active[id] = to;
    log.push_back({id, to, false});
    return true;
  }
  bool Stop(uint32_t id, Cell expected) override {
    Check(state.at(id).task == Task::OwnMove && active.at(id) == expected,
          "never stop unrelated mission");
    if (full) return false;
    log.push_back({id, expected, true});
    return true;
  }
};

void TestMasks() {
  int possible = 0;
  for (int mask = 0; mask < 256; ++mask) {
    for (int facing = 0; facing < 8; ++facing) {
      Fixture b;
      Squad squad;
      squad.Capture(1, 32);
      b.state[1] = Parked(kHome, static_cast<uint16_t>(facing * 8192));
      for (int i = 0; i < 8; ++i)
        if (mask & (1 << i)) b.blocked.insert((kHome + offsets[i]).Key());
      squad.Advance(1, b);
      const bool can_turn = ((mask | (1 << facing)) != 255);
      Check(b.log.size() == static_cast<size_t>(can_turn), "direction fallback");
      if (can_turn) {
        Check(b.log[0].to != kHome + offsets[facing], "never steer straight ahead");
        ++possible;
      }
    }
  }
  std::cout << "[OK] 2048 combinations of facing and neighbor occupancy, "
            << possible << " available turns.\n";
}

void TestControl() {
  Fixture b;
  Squad squad;
  squad.Capture(1, 32);
  b.state[1] = Parked(kHome, 65000);
  auto& v = b.state[1];
  squad.Advance(10, b);
  Check(b.log.size() == 1 && !b.log.back().stop, "start");
  for (int f = 10; f < 20; ++f) squad.Advance(f, b);
  Check(b.log.size() == 1, "no commands while pending");
  v.task = Task::OwnMove;
  v.facing = 128;
  squad.Advance(20, b);
  Check(b.log.size() == 1, "angle wrap");
  v.facing = 6500;
  b.full = true;
  squad.Advance(21, b);
  Check(b.log.size() == 1, "ring busy");
  b.full = false;
  squad.Advance(22, b);
  Check(b.log.size() == 2 && b.log.back().stop, "stop after turning");
  for (int f = 23; f < 40; ++f) squad.Advance(f, b);
  Check(b.log.size() == 2, "one stop only while awaiting completion");
  v.task = Task::Idle;
  squad.Advance(40, b);
  squad.Advance(42, b);
  Check(b.log.size() == 3 && !b.log.back().stop && b.log[2].to != b.log[0].to,
        "next move follows new facing, without a completed step");
  v.task = Task::OwnMove;
  v.x += 33;
  squad.Advance(43, b);
  Check(b.log.back().stop, "brake on displacement before target angle");
  squad.Advance(44, b, true);
  Check(!squad.Count() && b.log.size() == 4, "off while stopping");
  b = {};
  squad = {};
  b.state[1] = Parked();
  squad.Capture(1, 32);
  squad.Advance(1, b);
  squad.Advance(2, b, true);
  Check(squad.Count() && b.log.size() == 1, "off before movement acknowledgment");
  b.state[1].task = Task::OwnMove;
  squad.Advance(4, b, true);
  Check(!squad.Count() && b.log.size() == 2 && b.log.back().stop, "off cancels confirmed movement");
  for (int reason = 0; reason < 5; ++reason) {
    b = {};
    squad = {};
    b.state[1] = Parked();
    squad.Capture(1, 32);
    squad.Advance(10, b);
    b.state[1].task = Task::OwnMove;
    b.state[1].facing = 8192;
    if (reason == 0) squad.TakeOver(32);
    if (reason == 1) b.active[1] = {200, 200};
    if (reason == 2) b.state[1].task = Task::Busy;
    if (reason == 3) b.state.clear();
    squad.Advance(reason == 4 ? 1 : 11, b);
    Check(b.log.size() == 1, "takeover, mismatch, busy, deleted unit or rewind");
  }
  std::cout << "[OK] Move/stop, wrap, drift, ring full, delayed acceptance, release and override.\n";
}

void TestBraking() {
  for (int lag : {1, 3, 4, 8}) {
    Fixture b;
    Squad s;
    s.Capture(1, 10);
    b.state[1] = Parked();
    s.Advance(0, b);
    b.state[1].task = Task::OwnMove;
    b.state[1].facing = 2048;
    s.Advance(lag, b);
    Check(b.log.back().stop == (lag >= 4), "early braking after a delayed move");
    b.state[1].facing = 6200;
    s.Advance(lag + 1, b);
    Check(b.log.size() == 2 && b.log.back().stop, "exactly one stop");
    b.state[1] = Parked({25, 30});
    s.Advance(20, b);
    s.Advance(23, b);
    Check(!s.Count() && b.log.size() == 2, "no chase after large displacement");
  }
  std::cout << "[OK] Early stop on delayed confirmation and no remote recenter.\n";
}

void TestGroups() {
  Fixture b;
  Squad squad;
  for (uint32_t i = 1; i <= 24; ++i) {
    b.state[i] = Parked({int(i) * 3, 25});
    squad.Capture(i, i + 50);
  }
  for (int i = 1; i <= 4; ++i) squad.Advance(i, b);
  Check(b.log.size() == 24, "fair scheduling");
  std::set<int> used;
  for (const auto& a : b.log) Check(used.insert(a.to.Key()).second, "unique targets");
  squad.TakeOver(55);
  Check(!squad.Includes(5) && squad.Count() == 23, "one unit exits");
  b = {};
  squad = {};
  squad.Capture(1, 41);
  squad.Capture(2, 42);
  b.state[1] = Parked({18, 20}, 0);
  b.state[2] = Parked({20, 20}, 32768);
  for (int x = 17; x <= 21; ++x)
    for (int y = 19; y <= 21; ++y)
      if (x != 19 || y != 20) b.blocked.insert(Cell{x,y}.Key());
  squad.Advance(7, b);
  squad.Advance(10, b);
  Check(b.log.size() == 1, "single shared opening remains reserved");
  std::cout << "[OK] 24 tanks, shared opening, reservations and per-unit takeover.\n";
}

// The fake game integrates bounded yaw and queues the two event types with
// a configurable delay. It never loads or operates a running game.
void TestTurnTiming() {
  int trials = 0, stops = 0, shifts = 0;
  for (int rate : {4, 6, 8, 12, 16, 20})
    for (int delay : {1, 2, 4, 8})
      for (int step : {1, 2, 3}) {
        Squad s;
        Fixture b;
        s.Capture(1, 21);
        auto& v = b.state[1] = Parked();
        int move_at = -1, stop_at = -1, goal_angle = 0, braked = 0;
        int movement = 0;
        size_t read = 0;
        for (int f = 0; f < 300; ++f) {
          if (move_at == f) {
            move_at = -1;
            v.task = Task::OwnMove;
            const auto d = b.active.at(1) - v.cell;
            const auto p = std::ranges::find(offsets, d);
            Check(p != std::end(offsets), "neighbor bearing");
            goal_angle = int(p - offsets) * 8192;
          }
          if (stop_at == f) {
            v.task = Task::Idle;
            v.turning = false;
            stop_at = -1;
          }
          if (v.task == Task::OwnMove) {
            const int diff = ((goal_angle - v.facing + 98304) % 65536) - 32768;
            const int delta = std::clamp(diff, -rate * 256, rate * 256);
            v.facing = static_cast<uint16_t>(v.facing + delta);
            v.turning = delta != 0;
            if (!delta) {
              const auto p = b.active.at(1);
              v.x += std::clamp(p.x * 256 + 128 - v.x, -16, 16);
              v.y += std::clamp(p.y * 256 + 128 - v.y, -16, 16);
              v.cell = {v.x / 256, v.y / 256};
              ++movement;
            }
          }
          if (f % step) continue;
          s.Advance(f, b);
          while (read < b.log.size()) {
            const auto a = b.log[read++];
            if (a.stop) {
              Check(stop_at < 0, "duplicate pending stop");
              stop_at = f + delay;
              ++braked;
            } else {
              Check(move_at < 0 && stop_at < 0 && v.task == Task::Idle, "ordered new turn too early");
              const Cell off = a.to - kHome;
              Check(std::abs(off.x) <= 1 && std::abs(off.y) <= 1, "bounded goal");
              move_at = f + delay;
            }
          }
        }
        Check(braked >= 6, "repeated turn-stop under latency");
        if (rate <= 8 && delay <= 4 && step == 1)
          Check(!movement, "short lag: avoid driving during turn");
        stops += braked;
        shifts += movement > 0;
        ++trials;
      }
  std::cout << "[OK] Simulated " << trials << " timing cases, " << stops
            << " stops, " << shifts << " cases with translation.\n";
}
}  // namespace

int main() {
  TestMasks();
  TestControl();
  TestBraking();
  TestGroups();
  TestTurnTiming();
}
