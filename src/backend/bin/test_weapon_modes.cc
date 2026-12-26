#include "backend/features/weapon_plan.h"

#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <span>

namespace {
using namespace yrtr::backend::features::weapon;

void Require(bool ok, const char* message) {
  if (ok) return;
  std::cerr << "[FAIL] " << message << '\n';
  std::exit(1);
}

constexpr int kCell = 256;
constexpr int kMax = std::numeric_limits<int>::max();
constexpr Stages normal{3, {150, 300, 450}};
constexpr Stages elite{3, {100, 200, 300}};
constexpr std::array<Gun, 6> tank{{
    {32, 15, 2, 6*kCell, 0, 1, true, false}, {25, 15, 2, 8*kCell, 0, 2, false, true},
    {32, 12, 2, 6*kCell, 0, 1, true, false}, {25, 12, 2, 8*kCell, 0, 2, false, true},
    {32,  8, 2, 6*kCell, 0, 1, true, false}, {25,  8, 2, 8*kCell, 0, 2, false, true},
}};

struct Unit {
  int CurrentGattlingStage = 0, GattlingValue = 0, switches = 0;
  void SetCurrentWeaponStage(int index) {
    CurrentGattlingStage = index;
    ++switches;
  }
};

void ControlScope() {
  const Control view{7}, proxy{7, 0, true}, takeover{7, 22}, both{7, 22, true};
  for (auto access : {view, proxy}) {
    Require(access.Access(11, 11, 11, false) == Scope::Model, "own model preferences");
    Require(access.Access(11, 22, 11, false) == Scope::ReadOnly, "unexpected player switch");
    Require(access.Access(11, 11, 22, false) == Scope::ReadOnly, "non-computer owner");
  }
  Require(view.Access(11, 11, 22, true) == Scope::ReadOnly &&
          proxy.Access(11, 11, 22, true) == Scope::Unit, "only explicit proxy may configure AI");
  Require(takeover.Access(11, 22, 22, true) == Scope::Unit &&
          takeover.Access(11, 22, 33, true) == Scope::ReadOnly &&
          takeover.Access(11, 11, 22, true) == Scope::ReadOnly, "verified active takeover");
  Require(both.Access(11, 22, 33, true) == Scope::Unit &&
          both.Access(11, 22, 11, false) == Scope::ReadOnly, "proxy never writes own profile during takeover");
  Require(Control{0, 0, true}.Access(11, 11, 22, true) == Scope::ReadOnly &&
          proxy.Access(11, 11, 0, true) == Scope::ReadOnly &&
          proxy.Access(0, 11, 22, true) == Scope::ReadOnly, "no unbound unit preferences");
}

void StageSelection() {
  Require(normal.Continuous(tank, 1, 2) && elite.Continuous(tank, 1, 2),
          "ordinary and elite Gatling tank");
  auto cannon = tank;
  cannon[1].rof = 14;
  for (int i : {1, 3, 5}) cannon[i].range = 12*kCell;
  Require(normal.Continuous(cannon, 1, 2), "independent cannon air lane");
  for (const auto& stages : {normal, elite}) {
    const int step = stages.limit[0];
    for (int mode = 1; mode <= stages.count; ++mode) {
      const auto value = stages.Value(mode);
      Require(value && *value == (mode-1)*step + step/2, "rank-specific timer midpoint");
      Require(*value > (mode-1)*step && *value < stages.limit[mode-1],
              "timer stays strictly within the selected stage");
      for (int initial = 0; initial < stages.count; ++initial) {
        Unit unit{initial, stages.limit[initial]};
        stages.Apply(unit, mode);
        const int calls = initial == mode-1 ? 0 : 1;
        Require(unit.CurrentGattlingStage == mode-1 && unit.switches == calls &&
                unit.GattlingValue == *value, "map one-based mode to zero-based stage");
        unit.GattlingValue = 0;
        stages.Apply(unit, mode);
        Require(unit.switches == calls && unit.GattlingValue == *value,
                "restore spin without restarting the selected weapon");
      }
    }
  }
  Unit a, b;
  normal.Apply(a, 3);
  elite.Apply(b, 2);
  normal.Apply(a, 1);
  Require(a.CurrentGattlingStage == 0 && a.GattlingValue == 75 && a.switches == 2 &&
          b.CurrentGattlingStage == 1 && b.GattlingValue == 150 && b.switches == 1,
          "two units and rank-specific settings stay independent");
  b.GattlingValue = 117;
  for (int mode : {0, -1, 4, kMax}) {
    Require(!elite.Value(mode), "automatic and invalid modes have no forced timer");
    elite.Apply(b, mode);
    Require(b.CurrentGattlingStage == 1 && b.GattlingValue == 117 && b.switches == 1,
            "automatic and invalid modes leave native state intact");
  }
}

void StageValidation() {
  const Gun early{60, 45, 1, 6*kCell, 0, 3, true, false};
  const Gun late{60, 30, 1, 6*kCell+128, 0, 3, true, false};
  const std::array pair{early, early, late, late};
  Require(Stages{2, {100, 200}}.Continuous(pair, 1, 100), "two-stage range and ROF upgrade");
  const Stages small{2, {2, 5}}, large{2, {kMax-5, kMax-1}};
  Require(small.Continuous(pair, 1, 1) && small.Value(1) == 1 && small.Value(2) == 3,
          "shortest safe timer intervals and odd widths");
  Require(large.Continuous(pair, 1, 1) && large.Value(2) == kMax-3,
          "timer midpoint near signed integer limit");
  for (const auto& stages : {Stages{0}, Stages{1, {10}}, Stages{7},
                             Stages{2, {-1, 10}}, Stages{2, {0, 10}}, Stages{2, {1, 10}},
                             Stages{2, {8, 8}}, Stages{2, {8, 7}}, Stages{2, {8, 9}},
                             Stages{2, {8, kMax}}})
    Require(!stages.Continuous(pair, 1, 1), "bad stage count, timer ordering or overflow");
  Require(!Stages{2, {8, 9}}.Value(2) && !Stages{2, {-1, 10}}.Value(2) &&
          !Stages{7}.Value(7), "malformed timer cannot produce a stage value");
  Require(!normal.Continuous(std::span{tank}.first(5), 1, 2) &&
          !normal.Continuous({}, 1, 2), "both lanes required at every stage");
  for (int rate : {0, -1}) {
    Require(!normal.Continuous(tank, rate, 2) && !normal.Continuous(tank, 1, rate),
            "unsupported spin rates");
  }
  std::array<Gun, 12> six;
  for (int i = 0; i < 12; ++i) {
    six[i] = tank[i%2];
    six[i].rof = 20 - i/2;
  }
  Require(Stages{6, {10, 20, 30, 40, 50, 60}}.Continuous(six, 1, 2),
          "all twelve slots checked");
  Require(!Stages{6, {1, 2, 3, 4, 5, 6}}.Continuous(six, 1, 1),
          "one-frame cycling stages");
  const Gun charge{0, 5, 1, 12*kCell, 0, 4, true, false};
  const Gun blast{150, 10, 1, 12*kCell, 0, 5, true, false};
  const std::array cycle{charge, charge, blast, blast, charge, charge};
  Require(!Stages{3, {90, 100, 120}}.Continuous(cycle, 1, 200),
          "charge, blast and reset are not a continuous upgrade");
  for (int i = 0; i < 6; ++i) {
    auto broken = tank;
    broken[i].effect = 0;
    Require(!normal.Continuous(broken, 1, 2), "missing effect in either lane");
  }
  const auto rejects = [](auto mutate) {
    auto broken = tank;
    mutate(broken[5]);
    return !normal.Continuous(broken, 1, 2);
  };
  Require(rejects([](Gun& g) { --g.damage; }) && rejects([](Gun& g) { --g.range; }) &&
          rejects([](Gun& g) { ++g.minimum; }) && rejects([](Gun& g) { g.rof = 12; }) &&
          rejects([](Gun& g) { ++g.burst; }) && rejects([](Gun& g) { ++g.effect; }) &&
          rejects([](Gun& g) { g.ground = true; }), "degraded or incompatible last stage");
}

void TargetOverlap() {
  const auto& ground = tank[0];
  const auto& air = tank[1];
  Gun dual{90, 40, 1, 12*kCell, 5*kCell, 3, true, true};
  Require(!Overlap(air, ground) && Overlap(ground, dual) && Overlap(dual, air),
          "shared ground or air capability required");
  dual.minimum = ground.range;
  Require(!Overlap(ground, dual) && !Overlap(dual, ground) && Overlap(dual, air),
          "one touching distance does not provide a usable overlap");
  --dual.minimum;
  Require(Overlap(dual, ground) && Overlap(ground, dual), "positive range intersection");
  for (int i = 0; i < 8; ++i) {
    Gun broken = ground;
    if (i == 0) broken.damage = 0;
    if (i == 1) broken.rof = 0;
    if (i == 2) broken.burst = 0;
    if (i == 3) broken.burst = 257;
    if (i == 4) broken.range = 0;
    if (i == 5) broken.minimum = -1;
    if (i == 6) broken.minimum = broken.range;
    if (i == 7) broken.ground = false;
    Require(!broken.Usable() && !Overlap(broken, dual), "invalid weapon cannot be offered");
  }
}

void Preferences() {
  const Attack primary{90, 1, 30}, secondary{32, 2, 8}, tied{30, 2, 20};
  Require(primary.Score() == 3 && secondary.Score() == 8, "effective burst damage per delay");
  Require(Prefer(1, 1, primary, secondary) == 0 && Prefer(0, 2, secondary, primary) == 1,
          "manual preference overrides the stronger weapon");
  Require(Prefer(1, 1, {}, secondary) == 1 && Prefer(0, 2, primary, {}) == 0,
          "unavailable preference falls back to native");
  for (int native : {0, 1}) {
    for (int mode : {-1, 0, 4}) {
      Require(Prefer(native, mode, primary, secondary) == native,
              "automatic and unknown modes preserve native choice");
    }
    Require(Prefer(native, 3, primary, tied) == native && Prefer(native, 3, {}, {}) == native,
            "equal scores and no usable weapons retain native choice");
    Require(Prefer(native, 3, primary, secondary) == 1 &&
            Prefer(native, 3, secondary, primary) == 0, "smart mode selects the higher score");
  }
  for (int native : {-1, 2, 5})
    Require(Prefer(native, 3, primary, secondary) == native &&
            Prefer(native, 1, primary, secondary) == native, "unsupported native slots untouched");
  for (const auto& bad : {Attack{-1, 1, 1}, Attack{10, 0, 1}, Attack{10, 1, 0}})
    Require(bad.Score() == 0 && Prefer(0, 3, bad, secondary) == 1 &&
            Prefer(1, 3, primary, bad) == 0, "smart fallback to the only effective weapon");
  Require(Prefer(0, 3, {1,1,3}, {1,1,2}) == 1 &&
          Prefer(1, 3, {kMax,256,1}, secondary) == 0, "fractional scores and large bursts");
}
}

int main() {
  ControlScope();
  StageSelection();
  StageValidation();
  TargetOverlap();
  Preferences();
  std::cout << "[OK] Weapon modes, AI unit scope, rank timers, stage safety, independent units, target overlap and preferences.\n";
}
