#include "backend/features/clearing_plan.h"

#include <array>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {
using namespace yrtr::backend::features::clearing;

void Require(bool ok, const char* name) {
  if (!ok) {
    std::cerr << "[FAIL] " << name << '\n';
    std::exit(1);
  }
}

void Filter() {
  for (auto name : {"Urban Tree", "Big Palm", "Cherry Tree", "Traffic Light",
                    "Street Sign", "Lightpost", "Utility Pole", "Bush", "Custom"})
    Require(Scenery({name}), "live scenery independent of selectable or ID");
  for (auto name : {"Veinhole Tree", "Tiberium Tree", "Tunnel Wall Fill",
                    "Barrels Rack", "Fuel Tank", "Mission Marker"})
    Require(!Scenery({name}), "protected terrain");
  Require(!Scenery({"Tree", false, true, false}) &&
          !Scenery({"Tree", false, false, true}) &&
          !Scenery({"Tree", true, false, false}), "resource and water");
  Structure b{"House American A", true, true, false, -1};
  for (auto name : {"Home London", "Farm House", "Euro Cottage B", "Beach House A",
                    "Two Stars Apartments", "Mobile Home B"}) {
    b.name = name;
    Require(Building(b), "non-garrisonable residence");
    b.garrisonable = true;
    Require(!Building(b), "empty residence with garrison capacity");
    b.garrisonable = false;
  }
  for (auto name : {"White House", "House of Parliament", "Military Hut", "Tech Bunker",
                    "Lighthouse Pier A", "Warehouse A", "Building Tech Bunker",
                    "Oil Derrick", "Bridge Repair Hut", "Capitol", "Cathedral Paris Red",
                    "Office Texas A", "Army Tent", "Power Plant", "Opera House"}) {
    b.name = name;
    Require(!Building(b), "facility, landmark or other structure");
  }
  for (int mask = 0; mask < 128; ++mask) {
    b = {"House A", !(mask & 1), !(mask & 2),
         bool(mask & 4), (mask & 8) ? 11 : -1, bool(mask & 16), bool(mask & 32),
         bool(mask & 64)};
    Require(Building(b) == !mask, "capture/bridge/tech flags");
  }
  for (auto name : {"Building NY D", "Office Chicago", "Hut Large", "Water Tower",
                    "Container", "Alcatraz Lighthouse", "Lighthouse Large", ""}) {
    b = {name, true, true, true, -1};
    Require(!Building(b), "garrisonable structure stays protected");
    b.selectable = false;
    Require(!Building(b), "unselectable scenery cannot bypass garrison guard");
  }
  for (auto name : {"Alcatraz Lighthouse", "Lighthouse Large", "Harbour Light House",
                    "Lighthouse", "CUSTOM_Lighthouse-A"}) {
    b = {name, true, true, false, -1};
    Require(Building(b), "passive lighthouse");
    b.garrisonable = true;
    Require(!Building(b), "live map enables lighthouse garrison");
    b.garrisonable = false;
    b.capturable = true;
    Require(!Building(b), "capturable lighthouse");
    b.capturable = false;
    b.explosive = true;
    Require(!Building(b), "explosive lighthouse");
  }
  for (int mask = 0; mask < 32; ++mask) {
    Status s{!(mask & 1), bool(mask & 2), bool(mask & 4), !(mask & 8),
             (mask & 16) ? 1 : 0};
    Require(s.Open() == !mask, "owner, health, immunity, tag and occupants");
  }
  for (auto name : {"Container Allied Right", "Nanocontainer B", "Concrete Block",
                    "Hedgehog A", "Water Silo", "Water Tower", "Water Barrels A",
                    "Storage Large", "Steel Barrels", "Park Bench", "Wooden Boards"}) {
    b = {name, true, true, false, -1};
    Require(Building(b), "selectable passive props");
    b.explosive = true;
    Require(!Building(b), "explosive override beats name");
  }
  for (auto name : {"Barrels Rack", "Fuel Tank", "Tech Concrete Fortress", "Oil Derrick",
                    "Mine Bridge", "Tunnel Hub", "Cryo Tank", "Ore Silo",
                    "Ceasefire Spawn (Do Not Use)", "Signal Jammer (Do Not Use)",
                    "Control Panel B", "Staircase North", "Reinforced Wall Tower",
                    "Barrel Red", "Barrels Orange"}) {
    b = {name, true, true, false, -1};
    b.selectable = false;
    Require(!Building(b), "hazards and structural objects");
  }
  for (int mask = 0; mask < 256; ++mask) {
    b = {"", false, !(mask & 1), bool(mask & 2), (mask & 4) ? 4 : -1,
         bool(mask & 8), bool(mask & 16), bool(mask & 32), bool(mask & 64),
         false, bool(mask & 128)};
    Require(Building(b) == !mask, "unnamed nonselectable map props");
  }
  b = {"House A", true, true, false, -1};
  b.explosive = true;
  Require(!Building(b), "map override on housing");
  for (auto name : {"Ambulance", "Automobile", "Taxi", "Truck (Loaded)", "Custom"}) {
    Require(CivilianVehicle({name, 11, 0, true, true}), "civilian traffic");
    Require(CivilianVehicle({name, -1, 0, true, true}), "map-only civilian traffic");
  }
  for (auto name : {"Oil Truck", "Mission Marker (Spawner)", "Transport Plane"})
    Require(!CivilianVehicle({name, 11, 0, true, true}), "carrier, marker or plane");
  for (int mask = 0; mask < 128; ++mask) {
    Vehicle v{"Ambulance", (mask & 1) ? 7 : 11, (mask & 2) ? 250 : 0,
              !(mask & 4), !(mask & 8), bool(mask & 16), bool(mask & 32),
              bool(mask & 64)};
    Require(CivilianVehicle(v) == !mask, "noncivilian, armed or explosive vehicle");
  }
  std::cout << "[OK] Garrison protection, lighthouses, terrain, props and civilian traffic, 544 flag combinations.\n";
}

void Effects() {
  struct Effect { double Damage; const Effect* Next; };
  Effect smoke{}, flash{0, &smoke}, blast{10, nullptr}, stale{};
  Effect* live[]{&smoke, &flash, &blast};
  const std::span<Effect* const> effects(live);
  Require(!UnsafeEffect(&flash, effects), "visual chain");
  Require(UnsafeEffect(&blast, effects), "direct damage");
  smoke.Next = &blast;
  Require(UnsafeEffect(&flash, effects), "chained damage");
  smoke.Next = &stale;
  Require(UnsafeEffect(&flash, effects), "stale chain");
  smoke.Next = &flash;
  Require(UnsafeEffect(&flash, effects), "cyclic chain");
  Require(UnsafeEffect<Effect>(nullptr, effects), "null effect");
  std::cout << "[OK] Cosmetic, damaging, stale, cyclic and missing effects.\n";
}

void Orders() {
  Outgoing out;
  std::array<int,128> ticks{};
  std::vector<int> seen;
  auto record = [&](int i) { seen.push_back(i); };
  out.Read(126, ticks, true, record);
  ticks[126] = ticks[127] = 9;
  out.Read(0, ticks, true, record);
  out.Read(0, ticks, false, record);
  Require(seen.empty(), "own orders and unchanged selection");
  ticks[0] = 10;
  out.Read(1, ticks, false, record);
  Require(seen == std::vector<int>{0}, "manual order after the game drained it");
  seen.clear();
  out.Read(127, ticks, true, record);
  out.Read(1, ticks, false, record);
  Require(seen == std::vector<int>{0,127}, "producer wrap at same timestamp");
  seen.clear();
  ticks.fill(42);
  out.Read(1, ticks, false, record);
  Require(seen.size() == 128, "full revolution");
  std::cout << "[OK] Own orders, drained player commands, equal timestamps and ring wrap.\n";
}

void Progress() {
  Group g{12, 44};
  g.units[8].event_id = 109;
  g.units[9].event_id = 110;
  Require(g.Matches(12,44) && !g.Matches(13,44) && !g.Matches(12,45), "epoch and owner");
  g.TakeOver(500);
  Require(g.units.size() == 2, "unrelated order");
  g.TakeOver(109);
  Require(g.units.size() == 1 && g.units.contains(9), "per-unit takeover");
  auto& job = g.units.at(9);
  job.Start(99, 10, 400, 85000);
  Require(!job.Stalled(301, 400, 84000), "moving toward far target");
  Require(!job.Stalled(599, 350, 84000), "progress after arriving");
  Require(job.Stalled(899, 350, 84000), "impassable or ineffective");
  job.Release(900, true);
  Require(!job.target && job.retry.contains(99), "skip stalled object");
  g.TakeOver(110);
  Require(g.units.empty(), "last manual takeover");
  std::cout << "[OK] Captured group, independent interruption, progress and stalling.\n";
}

void Walls() {
  for (auto name : {"Generic Concrete Wall", "Generic Sandbags", "Generic Barbed Wire",
                    "Epsilon Citadel Wall", "Soviet Fortress Wall", "Custom", ""}) {
    Require(WallType(name, true), "runtime Wall=yes");
    Structure wall{name, false, false, false, 2};
    wall.wall = true;
    Require(Building(wall), "buildable wall, no tech-level filter");
    wall.garrisonable = true;
    Require(!Building(wall), "garrison overrides wall");
  }
  for (auto name : {"Japanese Wall", "Reinforced Wall", "Reinforced Wall NS",
                    "Custom_Wall-Corner", "Kremlin Wall North", "Generic Brick Fence"}) {
    Structure section{name, true, true, false, 11};
    Require(Building(section), "passive wall building");
    section.level = 0;
    Require(Building(section), "directional wall without explicit tech level");
    section.base = true;
    Require(!Building(section), "functional building");
    section.base = false;
    section.explosive = true;
    Require(!Building(section), "explosive wall");
    section.explosive = false;
    section.garrisonable = true;
    Require(!Building(section), "occupiable wall section");
  }
  for (auto name : {"Generic Oil Pipe", "Destructible Rocks Base", "Bridge Wall",
                    "Wall Tower", "Tunnel Wall Fill", "Gate", "Explosive Fence",
                    "Wall Street Office A", "Kremlin Wall Clock Tower"})
    Require(!WallType(name, true) && !WallType(name, false), "protected wall-like object");
  Require(!WallType("Firewall", false) && !WallType("Great Wall Museum", false) &&
          !WallType("Fence12 DEMO HACK", false), "wall substring alone");
  struct House {
    int ArrayIndex;
    unsigned allies = 0;
    bool observer = false;
    bool IsObserver() const { return observer; }
    bool IsAlliedWith(const House* h) const { return (allies & (1u << h->ArrayIndex)) != 0; }
  } me{0}, ally{1}, enemy{2}, neutral{3}, spectator{4, 0, true};
  House* table[]{&me, &ally, &enemy, &neutral, &spectator, nullptr};
  auto can = [&](int index) { return WallOwner(index, &me, std::span<House* const>(table)); };
  me.allies = 1u << 1;
  Require(can(-1) && can(2) && can(3), "unowned, hostile and neutral wall");
  Require(!can(-2) && !can(0) && !can(1) && !can(4) && !can(5) && !can(6),
          "invalid, own, allied, observer and stale wall");
  enemy.allies = 1;
  Require(!can(2), "new alliance cancels wall target");
  table[2] = &neutral;
  Require(!can(2), "stale owner slot");
  for (int bits = 0; bits < 16; ++bits)
    Require(BreaksWall(bits & 1, bits & 2, bits & 4, bits & 8) ==
            ((bits & 3) != 0 || (bits & 12) == 12), "wall/absolute/wood warhead");
  Job job;
  constexpr int key = 512 * 511 + 511;
  const auto id = WallKey(key, 0);
  Require(IsCellWall(WallKey(0, 0)) && !IsCellWall(0xFFFFFFFFu) &&
          WallOverlay(id) == 0 && WallCell(id) == key &&
          WallOverlay(WallKey(key, 65535)) == 65535, "separate wall and object IDs");
  job.Start(id, 0, WallHealth(0x0F), 100);
  Require(!job.Stalled(299, WallHealth(0x10), 100) &&
          job.Stalled(599, WallHealth(0x1F), 100), "wall damage vs connection bits");
  job.Release(600, true);
  Require(job.retry.contains(id) && !job.retry.contains(key) &&
          !job.retry.contains(WallKey(key, 1)), "different overlay at same cell");
  Group group;
  group.units[1].event_id = 5;
  group.units[1].Start(id, 0, 1, 0);
  group.TakeOver(5);
  Require(group.units.empty(), "manual takeover during wall attack");

  WallIndex index;
  int reads = 0, wanted = 0;
  auto read = [&](int n) { ++reads; return n == wanted || n == key; };
  index.Refresh(key + 1, read);
  Require(reads == key + 1, "initial map scan");
  wanted = 128376;
  for (int n = 0; n < WallIndex::kStripes; ++n) {
    reads = 0;
    index.Refresh(key + 1, read);
    Require(reads == 8192, "bounded incremental update");
  }
  std::vector<int> hits;
  index.Each([&](int n) { hits.push_back(n); });
  Require(hits == std::vector<int>{wanted, key}, "new and removed wall, no duplicate");
  index.Refresh(0, read);
  index.Each([](int) { Require(false, "map change clears index"); });
  std::cout << "[OK] Walls: passive and native, owner and alliance, weapons, "
               "replacement, damage, takeover, 8192 cells per refresh.\n";
}

void Route() {
  Job job;
  std::array<Candidate, 4> group{{
    {88, {200, 300}}, {46, {280, 220}}, {51, {9600, 8900}}, {57, {60400, 80}}}};
  auto take = [&](Position p, int frame = 1) {
    return Choose(job, frame, p, 512, group, [](size_t) { return true; });
  };
  Require(take({199,300}) == 0 && take({284,221}) == 1, "independent centers");
  group[0].assigned = true;
  Require(take({199,300}) == 1, "prefer separate nearby objects");
  group[1].assigned = true;
  Require(take({199,300}) == 0, "in-range before remote");
  auto far = Choose(job, 1, {199,300}, 512, group, [](size_t i) { return i >= 2; });
  Require(far == 2, "reject nearby protected objects and approach out of range");
  job.retry[88] = job.retry[46] = job.retry[51] = 450;
  Require(take({199,300}, 449) == 3, "no fixed search cap");
  Require(take({199,300}, 450) == 0, "recover after timeout");
  Require(!Choose(job, 990, {9,9}, 9, group, [](size_t) { return false; }),
          "nothing eligible");
  for (int n = 1; n <= 512; ++n) {
    std::array<Candidate, 2> c{{{34, {n * 255, 12}}, {35, {n * 255 + 3, 12}}}};
    Require(Choose(job, 1000, {0,12}, 8, c, [](size_t) { return true; }) == 0,
            "squared distance overflow");
  }
  std::cout << "[OK] 512 distances, nearest-first, sharing, remote progression and retry.\n";
}
}

int main() {
  Filter();
  Effects();
  Orders();
  Progress();
  Walls();
  Route();
}
