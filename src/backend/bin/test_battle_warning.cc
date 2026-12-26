#include "backend/features/warning_plan.h"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <optional>

namespace {
using namespace yrtr::backend::features::warning;

void Require(bool ok, const char* message) {
  if (ok) return;
  std::cerr << "[FAIL] " << message << '\n';
  std::exit(1);
}

void Profiles() {
  Require(SkillTitle(L"敌方增援") == L"敌方增援" &&
          SkillTitle(L"  工厂停产维护 \r\n资金增加$3000") == L"工厂停产维护" &&
          SkillTitle(L"\t \n").empty() && SkillTitle(L" MISSING:NAME:ABC").empty() &&
          SkillTitle(L"abcdefghijklmnop").size() == 14, "single line skill names");
  Require(Category("multimissile", "") == Kind::Missile &&
          Category("lightningstorm", "") == Kind::Storm &&
          Category("psychicdominator", "") == Kind::Domination &&
          Category("empulse", "") == Kind::EMP, "super weapon categories");
  Require(Category("amerparadrop", "") == Kind::Airborne &&
          Category("paradrop", "") == Kind::Airborne &&
          Category("droppod", "") == Kind::Pods &&
          Category("unitdelivery", "") == Kind::Delivery &&
          Category("hunterseeker", "") == Kind::Seeker, "reinforcements");
  Require(Category("spyplane", "attack") == Kind::Airstrike &&
          Category("spyplane", "") == Kind::Scout, "scouting is not an attack");
  Require(NoEffect(Category("genericwarhead", ""), "none", 0) &&
          !NoEffect(Kind::Warhead, "enemies", 0) &&
          !NoEffect(Kind::Domination, "enemies", 0), "fake detonation filter");
  Require(NotifyCast(Kind::Airborne, 0) && NotifyCast(Kind::Delivery, 42) &&
          !NotifyCast(Kind::Airborne, 43) && !NotifyCast(Kind::Airborne, -1) &&
          !NotifyCast(Kind::Support, 6), "short cast notice independent of visible target");
  Require(!HarmfulEffect(1, false, false) && !HarmfulEffect(0, true, false) &&
          HarmfulEffect(0, false, true) && HarmfulEffect(25, true, false),
          "harmless flashes, capture with no direct damage and area damage");
  std::cout << "[OK] Superweapon, airborne, support and fake alert categories.\n";
}

void AirDrops() {
  struct Unit {
    bool HasParachute, IsFallingDown, IsABomb, grounded;
    int FallRate;
    struct { int Z; } Location;
    bool IsOnFloor() const { return grounded; }
  };
  for (unsigned flags = 0; flags < 32; ++flags) {
    for (int rate : {-10, 0, 8}) {
      for (int z : {100, 300, 301}) {
        Unit u{bool(flags & 1), bool(flags & 2), bool(flags & 4), bool(flags & 8), rate, {z}};
        const bool ground = flags & 16;
        const bool expected = flags == 19 && rate < 0 && z > 300;
        Require(Parachuting(u, ground, [] { return std::optional{300}; }) == expected,
                "parachute flag alone, buildings, ascent, hovering, bombs, floor and bridge");
      }
    }
  }
  const Unit falling{true, true, false, false, -10, {480}};
  Require(!Parachuting(falling, true, [] { return std::optional<int>{}; }),
          "no landing alert outside the map");
  enum class Task { ParadropApproach, ParadropOverfly, Attack, SpyplaneApproach, Move, Unload };
  Require(ParadropFlight(true, Task::ParadropApproach) &&
          ParadropFlight(true, Task::ParadropOverfly) &&
          !ParadropFlight(false, Task::ParadropApproach) &&
          !ParadropFlight(true, Task::Attack) && !ParadropFlight(true, Task::SpyplaneApproach) &&
          !ParadropFlight(true, Task::Move) && !ParadropFlight(true, Task::Unload),
          "only aircraft on actual paradrop missions predict an airdrop");
  std::cout << "[OK] Parachute descent, ground reinforcements, bridge landings and aircraft missions.\n";
}

void Time() {
  Require(Remaining(1000, 980, 210) == 190 && Remaining(1200, 980, 210) == 0 &&
          Remaining(1000, -1, 210) == -1 && Remaining(1000, 1008, 210) == -1 &&
          Remaining(1000, 980, 0) == -1, "charge and cast delays, unknown clocks");
  const ChargeSample next{100, 400, false};
  Require(ChargeSample{5,0,true}.Restarted(next, 101) &&
          ChargeSample{5,2,false}.Restarted(next, 101) &&
          !ChargeSample{5,200,false}.Restarted(next, 101) &&
          !ChargeSample{}.Restarted(next, 101) &&
          !ChargeSample{5,1,false}.Restarted(next, 120) &&
          !next.Restarted(next, 101), "launch edges, first sample and paused power");
  Require(FallFrames(100, 10, 0) == 10 && FallFrames(110, 0, 2) == 10 &&
          FallFrames(111, 0, 2) == 11 && FallFrames(-1, 10, 0) == -1 &&
          FallFrames(10, -20, 2) == -1 && FallFrames(100, 0, 0) == -1,
          "vertical impact time, rising missiles and stationary projectiles");
  const Flight a{1,100,0}, b{3,120,0};
  Require(a.Arrival(b,220,0) == 10 && a.Arrival(b,0,0) == -1 &&
          a.Arrival(a,220,0) == -1 && Flight{}.Arrival(a,220,0) == -1 &&
          a.Arrival({900,120,0},220,0) == -1, "closing flight and stale snapshots");
  Require(!LocalArea(0) && !LocalArea(256) && !LocalArea(std::numeric_limits<double>::infinity()) &&
          !LocalArea(std::numeric_limits<double>::quiet_NaN()), "non-local and malformed areas");
  Require(StormTiming(3, 250, 248) && StormTiming(1, 0, 0) &&
          !StormTiming(3, 250, 0) && !StormTiming(60, 0, 0) &&
          !StormTiming(-1, 250, 250), "delayed and immediate storm correlation");
  Require(AnimationFrames(100, 95, 25, 2) == 140 && AnimationFrames(100, 20, 25, 2) == -1 &&
          AnimationFrames(101, 20, 20, 1) == 1 && AnimationFrames(10, 0, 0, 2) == -1 &&
          AnimationFrames(100, 95, 10, 0) == -1, "per-skill animation impact threshold");
  MissilePath path{7, 0, 50};
  Require(path.Match(160, 32) && !path.Match(161, 33) && path.Match(280, 32) &&
          !path.Match(521, 32) && !path.Match(279, 32) && !MissilePath{}.Match(10, 32),
          "carrier evidence lasts past initial notice, binds one payload and expires");
  std::cout << "[OK] Countdown, ballistic descent, aircraft approach and invalid samples.\n";
}

void Response() {
  for (unsigned mask = 0; mask < 128; ++mask) {
    const Blast p{bool(mask & 1), bool(mask & 2), bool(mask & 4), bool(mask & 8),
                  mask & 16 ? 80 : 0, mask & 32 ? 3.5 : 1., mask & 64 ? 30 : -1};
    Require(p.Dangerous() == ((mask & 3) && (mask & 124) == 116),
            "only reliable damaging area impacts can trigger evacuation");
  }
  std::vector<Threat> items{
    {30, 40, 2, 10, false, L"空降"}, {30, 40, 2, 18, false, L"空降"},
    {5, 6, 2, -1, true, L"未确认"}, {13, 2, 3, 12, true, L"炮击"},
    {13, 2, 3, 9, true, L"炮击"}, {1, 3, 10, 0, true, L"风暴"},
    {0, 0, 1, 0, true, L"无目标"}, {-1, 24, 2, 1, true, L"界外"},
    {0, 25, 33, 0, true, L"全图"}
  };
  Consolidate(items);
  Require(items.size() == 4 && items[0].frames == 0 && items[1].frames == 9 &&
          items[2].frames == 10 && !items[3].evacuate, "deduplication and fallback mode");
  for (int i = 0; i < 200; ++i) items.push_back({i, 123, 2, 2, false, L"航线"});
  Consolidate(items);
  Require(items.size() == 128 && items[0].evacuate && items[1].evacuate,
          "bounded warnings preserve urgent impacts");
  std::cout << "[OK] 128 evacuation contexts, friendly fire, overlap, urgency and bounds.\n";
}
}

int main() {
  Profiles();
  AirDrops();
  Time();
  Response();
}
