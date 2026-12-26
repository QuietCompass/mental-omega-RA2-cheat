#include "base/windows_shit.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <iostream>

#include "backend/features/air_ground.h"
#include "backend/features/air_plan.h"
#include "backend/features/instant_build.h"
#include "backend/features/auto_repair.h"
#include "backend/features/build_anywhere.h"
#include "backend/features/display_assist.h"
#include "backend/features/garrisoned_building_repair.h"
#include "backend/features/hidden_click.h"
#include "backend/features/hidden_unit_display.h"
#include "backend/features/local_movement.h"
#include "backend/features/local_shroud.h"
#include "backend/features/proxy_cursor.h"
#include "backend/features/proxy_input.h"
#include "backend/features/unit_proxy_control.h"
#include "backend/features/sidebar_cameos.h"
#include "backend/features/unit_activity.h"
#include "backend/features/weapon_selector.h"
#include "backend/hook/memory_api.h"

namespace yrtr::backend::hook {
uint8_t* TestImageBytes(uint32_t address, size_t size) {
  static std::array<uint8_t, 4 * 1024 * 1024> image{};
  CHECK_GE(address, kImageBase);
  const size_t offset = address - kImageBase;
  CHECK_LE(offset, image.size());
  CHECK_LE(size, image.size() - offset);
  return image.data() + offset;
}
}

namespace yrtr::backend::features::weapon::test {
bool solo = true;
int native = 0, calls = 0;
Kind seen{};
const yrpp::TechnoClass* unit = nullptr;
yrpp::AbstractClass* aim = nullptr;

bool Solo() noexcept { return solo; }

int Original(Kind kind, const yrpp::TechnoClass* source, yrpp::AbstractClass* target) noexcept {
  ++calls;
  seen = kind;
  unit = source;
  aim = target;
  return native;
}
}

namespace {
using namespace yrtr::backend;
using namespace yrtr::backend::hook;

constexpr std::array kHiddenSites{
    kHpHiddenUnitDisplay, kHpHiddenUnitConcreteDraw,
    kHpInfantryShapeVisual, kHpUndergroundUnitRenderPass,
    kHpDisguisedUnitAresContinuation, kHpDisguisedUnitTypeSelection,
    kHpHiddenForceKey, kHpHiddenCellAction, kHpHiddenCloakDeselect,
    kHpHiddenUndetectedDeselect, kHpHiddenShroudDeselect, kHpHiddenRelease};

class Fixture {
 public:
  void Seed(uint32_t address, std::span<const uint8_t> bytes) {
    std::memcpy(TestImageBytes(address, bytes.size()), bytes.data(), bytes.size());
  }

  template <size_t N, typename Toggle>
  void Verify(const std::array<HookPoint, N>& points, Toggle toggle,
              bool every_site = false) {
    for (const auto& point : points) Seed(point.address, point.ExpectedBytes());
    auto check = [&](bool installed) {
      for (const auto& point : points) {
        CHECK_EQ(memory.HasHook(point), installed);
        if (!installed) CHECK_EQ(std::memcmp(TestImageBytes(point.address, point.size),
            point.expected, point.size), 0);
      }
    };
    CHECK(toggle(true));
    check(true);
    CHECK(toggle(true));
    CHECK(!toggle(false));
    check(false);
    for (size_t i = every_site ? 0 : N - 1; i < N; ++i) {
      auto* byte = TestImageBytes(points[i].address, 1);
      *byte ^= 1;
      CHECK(!toggle(true));
      CHECK_EQ(*byte, (points[i].expected[0] ^ 1));
      *byte ^= 1;
      check(false);
    }
  }

  MemoryAPI memory;
};

void VerifyWeaponSelector(Fixture& fixture) {
  using namespace features::weapon;
  using Query = int(__thiscall*)(const yrpp::TechnoClass*, yrpp::AbstractClass*);
  struct Choice {
    const yrpp::TechnoClass* selected;
    int preferred = 1, calls = 0;
    Query nested = nullptr;
  };
  int a = 0, b = 0, c = 0;
  const auto* source = reinterpret_cast<const yrpp::TechnoClass*>(&a);
  const auto* other = reinterpret_cast<const yrpp::TechnoClass*>(&b);
  auto* target = reinterpret_cast<yrpp::AbstractClass*>(&c);
  Choice choice{source};
  const Callback prefer = [](void* context, const yrpp::TechnoClass* unit,
                             yrpp::AbstractClass* aim, int native) noexcept {
    auto& state = *static_cast<Choice*>(context);
    ++state.calls;
    CHECK(test::unit == unit && test::aim == aim && test::native == native);
    if (state.nested) {
      auto nested = state.nested;
      state.nested = nullptr;
      CHECK_EQ(nested(unit, aim), native);
    }
    return unit == state.selected ? state.preferred : native;
  };
  const auto query = [](const HookPoint& site) {
    Query fn;
    std::memcpy(&fn, TestImageBytes(site.address, sizeof(fn)), sizeof(fn));
    return fn;
  };
  constexpr std::array kinds{Kind::Vehicle, Kind::Infantry, Kind::Aircraft, Kind::Building};
  for (const auto& slot : kWeaponSelectors) fixture.Seed(slot.address, slot.ExpectedBytes());
  {
    Selector selector(fixture.memory);
    CHECK(!selector.Enable(static_cast<Kind>(-1), &choice, prefer));
    CHECK(!selector.Enable(Kind::Vehicle, nullptr, prefer));
    CHECK(!selector.Enable(Kind::Vehicle, &choice, nullptr));
    test::solo = false;
    CHECK(!selector.Enable(Kind::Vehicle, &choice, prefer));
    test::solo = true;
    for (size_t i = 0; i < kinds.size(); ++i) {
      const auto site = kWeaponSelectors[i];
      CHECK(!fixture.memory.HasHook(site));
      fixture.Verify(std::array{site}, [&](bool on) {
        if (on) return selector.Enable(kinds[i], &choice, prefer);
        selector.Disable(kinds[i]);
        return fixture.memory.HasHook(site);
      });
      auto* bytes = TestImageBytes(site.address, site.size);
      for (size_t j = 1; j < site.size; ++j) {
        bytes[j] ^= 1;
        CHECK(!selector.Enable(kinds[i], &choice, prefer));
        CHECK_EQ(bytes[j], site.expected[j] ^ 1);
        bytes[j] ^= 1;
      }
      CHECK(selector.Enable(kinds[i], &choice, prefer));
      CHECK(!selector.Enable(kinds[i], &b, prefer));
      {
        Selector second(fixture.memory);
        CHECK(!second.Enable(kinds[i], &choice, prefer));
        second.Disable(kinds[i]);
      }
      CHECK(fixture.memory.HasHook(site));
      const auto select_weapon = query(site);
      choice.calls = test::calls = test::native = 0;
      choice.preferred = 1;
      CHECK_EQ(select_weapon(source, target), 1);
      CHECK(test::seen == kinds[i] && test::unit == source && test::aim == target);
      CHECK_EQ(select_weapon(other, target), 0);
      choice.nested = query(kWeaponSelectors[0]);
      CHECK_EQ(select_weapon(source, target), 1);
      CHECK_EQ(choice.calls, 3);
      CHECK_EQ(test::calls, 4);
      test::native = 1;
      choice.preferred = 0;
      CHECK_EQ(select_weapon(source, target), 0);
      choice.preferred = 3;
      CHECK_EQ(select_weapon(source, target), 1);
      choice.preferred = 0;
      CHECK_EQ(select_weapon(source, nullptr), 1);
      test::solo = false;
      CHECK_EQ(select_weapon(source, target), 1);
      test::solo = true;
      test::native = 3;
      CHECK_EQ(select_weapon(source, target), 3);
      test::native = -1;
      CHECK_EQ(select_weapon(source, target), -1);
      CHECK_EQ(choice.calls, 5);
      CHECK_EQ(test::calls, 10);
      for (size_t j = 0; j < kinds.size(); ++j)
        CHECK_EQ(fixture.memory.HasHook(kWeaponSelectors[j]), j <= i);
    }
    selector.Disable(Kind::Infantry);
    selector.Disable(Kind::Infantry);
    CHECK(!fixture.memory.HasHook(kWeaponSelectors[1]));
    CHECK(fixture.memory.HasHook(kWeaponSelectors[0]));
    CHECK(fixture.memory.HasHook(kWeaponSelectors[2]));
    CHECK(fixture.memory.HasHook(kWeaponSelectors[3]));
  }
  for (const auto& site : kWeaponSelectors) {
    CHECK(!fixture.memory.HasHook(site));
    CHECK_EQ(std::memcmp(TestImageBytes(site.address, site.size), site.expected, site.size), 0);
  }
  std::cout << "[OK] Weapon selector: solo, lazy per-class activation, native fallback, "
               "instance selection, reentry, x86 dispatch, mismatches and restoration.\n";
}

void VerifyAutoRepair() {
  using namespace features::repair;
  for (int bits = 0; bits < 16; ++bits)
    CHECK_EQ(Eligible(bits&1, bits&2, bits&4, bits&8),
             (bits&3) == 3 || (bits&12) == 12);
  Episode item;
  item.Observe(17, 52, 100, true, false, false);
  CHECK(!item.Ready(false, true, 4000));
  CHECK(!item.Ready(true, false, 4000));
  CHECK(!item.Ready(true, true, 2999));
  CHECK(!item.Ready(true, true, 3000));
  CHECK(item.Ready(true, true, 3001));
  item.Submitted(false);
  CHECK(item.Ready(true, true, 3001));
  item.Submitted(true);
  item.Observe(17, 52, 105, true, false, false);
  CHECK(!item.Ready(true, true, 4000));
  item.Observe(17, 52, 110, true, true, false);
  item.Observe(17, 52, 115, true, false, false);
  CHECK(!item.Ready(true, true, 5000));
  item.Observe(17, 52, 120, false, false, false);
  item.Observe(17, 52, 125, true, false, false);
  CHECK(item.Ready(true, true, 5000));
  item.Observe(17, 52, 130, true, false, true);
  CHECK(!item.Ready(true, true, 5000));
  item.Observe(18, 52, 135, true, false, false);
  CHECK(item.Ready(true, true, 5000));
  item.Observe(18, 52, 140, true, true, false);
  item.Observe(18, 52, 145, true, false, false);
  CHECK(!item.Ready(true, true, 5000));
  std::cout << "[OK] Auto repair: funds > 3000, own and occupied, delayed orders, cancellation and rearm.\n";
}

void VerifyInstantBuild(Fixture& fixture) {
  using namespace features::instant;
  CHECK(VerifyFactoryAdapter());
  for (int mask = 0; mask < 64; ++mask) {
    const Context context{bool(mask & 1), bool(mask & 2), bool(mask & 4),
                          bool(mask & 8), bool(mask & 16), bool(mask & 32)};
    CHECK_EQ(Allowed(context), mask == 15);
  }
  for (int progress = -1; progress <= kFinished + 1; ++progress) {
    const int delta = Remaining(progress, 7, 1, 701, 701, false, true, false);
    CHECK_EQ(delta, progress < 0 || progress >= kFinished ? 0 : kFinished - progress);
    CHECK_EQ(Remaining(progress, 7, 1, 701, 700, false, true, false), 0);
    CHECK_EQ(Remaining(progress, 7, 1, 701, 701, true, true, false), 0);
    CHECK_EQ(Remaining(progress, 7, 1, 701, 701, false, false, false), 0);
    CHECK_EQ(Remaining(progress, 7, 1, 701, 701, false, true, true), 0);
  }
  CHECK_EQ(Remaining(0, 1, 1, 0, 0, false, true, false), kFinished);
  CHECK_EQ(Remaining(7, 0, 1, 20, 200, false, true, false), 0);
  CHECK_EQ(Remaining(7, 1, 0, 20, 200, false, true, false), 0);
  CHECK_EQ(Remaining(7, 1, 1, -1, 200, false, true, false), 0);
  {
    InstantBuild build(fixture.memory);
    CHECK(!build.enabled());
    CHECK(build.Toggle(0, 3) == Result::NotOriginal);
    CHECK(build.Toggle(1, 0) == Result::NotOriginal);
    fixture.Verify(std::array{kHpInstantBuild}, [&](bool on) {
      if (build.enabled() != on) build.Toggle(11, 3);
      return build.enabled();
    }, true);
    CHECK(build.Toggle(11, 3) == Result::On);
    CHECK(build.Sync(11, 3));
    CHECK(!build.Sync(11, 4));
    CHECK(!fixture.memory.HasHook(kHpInstantBuild));
    CHECK(build.Toggle(12, 3) == Result::On);
    CHECK(!build.Sync(13, 3));
    CHECK(build.Toggle(13, 3) == Result::On);
  }
  CHECK(!fixture.memory.HasHook(kHpInstantBuild));
  CHECK_EQ(std::memcmp(TestImageBytes(kHpInstantBuild.address, kHpInstantBuild.size),
                       kHpInstantBuild.expected, kHpInstantBuild.size), 0);
  std::cout << "[OK] Instant build: solo, owner, remaining cost, suspension, x86 step, reset and restore.\n";
}

void VerifyGroundFire(Fixture& fixture) {
  using namespace features::air_ground;
  CHECK(VerifyInputAdapters());
  for (int mask = 0; mask < 64; ++mask) {
    Input i{bool(mask&1), bool(mask&2), bool(mask&4),
            bool(mask&8), bool(mask&16), bool(mask&32)};
    CHECK_EQ(Eligible(i), mask == (1|4|16|32));
  }
  const Slot dummy{false, true, true}, cannon{true, false, true};
  const Slot missile{true, true, false}, dual{true, true, true};
  Arsenal kit;
  kit.Add(dummy);
  kit.Add(cannon);
  CHECK(!kit.Trial(true, dummy));
  kit.Add(missile);
  CHECK(kit.Trial(true, dummy));
  CHECK(kit.Trial(false, missile));
  CHECK(!kit.Trial(false, cannon));
  CHECK(!kit.Trial(false, dual));
  kit = {};
  kit.Add(dual);
  CHECK(kit.Trial(true, dual));
  CHECK(kit.Trial(false, dummy));
  CHECK(Resolve(true, true, false) == Route::Attack);
  CHECK(Resolve(true, false, true) == Route::Attack);
  CHECK(Resolve(false, true, true) == Route::Ignore);
  CHECK(Resolve(false, false, true) == Route::Native);
  CHECK(Resolve(false, true, false) == Route::Native);
  Report report;
  CHECK(report.Text().empty());
  report.Begin(17, 18, 0, true, true, -1);
  report.Finish(true, false);
  report.Begin(17, 18, 1, false, false, 5);
  report.Finish(true, true);
  CHECK_EQ(report.tried, 2);
  CHECK_EQ(report.converted, 1);
  CHECK_EQ(report.accepted, 2);
  CHECK_EQ(report.queued, 1);
  CHECK_EQ(report.restricted, 1);
  CHECK_EQ(report.placeholder, 1);
  CHECK(report.Text().contains(L"入队 1/2"));
  CHECK(Candidate(true, true, false, false, true, false, false));
  CHECK(Candidate(true, false, true, true, false, true, false));
  CHECK(Candidate(true, false, true, true, true, false, false));
  CHECK(!Candidate(false, true, true, true, true, false, false));
  CHECK(!Candidate(true, false, false, true, true, false, false));
  CHECK(!Candidate(true, false, true, false, true, false, false));
  CHECK(!Candidate(true, true, true, false, true, false, true));
  CHECK(!Candidate(true, true, true, true, false, false, false));
  CHECK(!RoomForPlan(1, 1, 4, 1));
  CHECK(!RoomForPlan(0, -1, 127, 1));
  CHECK(!RoomForPlan(0, 128, 0, 1));
  for (int used = 0; used <= 128; ++used)
    for (int n = 0; n <= 128; ++n)
      CHECK_EQ(RoomForPlan(used, 123, (123 + used) & 127, n), n > 0 && used+n < 128);
  const WatchKey enemy{22, 55, 12, 34}, cell{22, 0, 12, 34};
  CHECK(enemy.Matches(22, 55, 14, 36));
  CHECK(!enemy.Matches(22, 54, 12, 34));
  CHECK(!enemy.Matches(23, 55, 12, 34));
  CHECK(!enemy.Matches(22, 0, 12, 34));
  CHECK(cell.Matches(22, 0, 12, 34));
  CHECK(!cell.Matches(22, 0, 13, 34));
  CHECK(!cell.Matches(22, 55, 12, 34));
  const std::array points{kHpAirWeapon, kHpAirProjectile, kHpAirGroundReceipt,
                          kHpAirObjectClick, kHpAirObjectCursor,
                          kHpAirGroundMember, kHpAirGroundCursor};
  constexpr std::array neighbors{kHpProxyCellCursor, kHpProxyObjectCursor,
                                 kHpHiddenCellAction, kHpHiddenRelease};
  for (const auto& p : neighbors) fixture.Seed(p.address, p.ExpectedBytes());
  {
    GroundFire input(fixture.memory);
    fixture.Verify(points, [&](bool on) { return input.SetEnabled(on); }, true);
    CHECK(input.SetEnabled(true));
    input.Sync(11, 9, true);
    input.Sync(12, 8, false);
    CHECK(input.TakeNotice().empty());
    CHECK_EQ(*TestImageBytes(kHpAirGroundCursor.address, 1), 0xE9);
    for (const auto& p : neighbors)
      CHECK_EQ(std::memcmp(TestImageBytes(p.address, p.size), p.expected, p.size), 0);
  }
  for (const auto& p : points) CHECK(!fixture.memory.HasHook(p));
  std::cout << "[OK] Archived Ctrl AA ground trial (test only): x86 cursor/member/object/fire ABI, exact tunnel cell, Z capacity, "
               "mixed slots, native handling vs queue, neighboring hooks and rollback.\n";
}

void VerifyGarrisonRepair(Fixture& fixture) {
  using features::garrison::OfferWrench;
  for (unsigned mask = 0; mask < 16; ++mask) {
    for (int hp : {-1, 0, 1, 150, 299, 300, 301}) {
      const bool offer = OfferWrench({bool(mask & 1), bool(mask & 2), bool(mask & 4),
                                      bool(mask & 8), hp, 300});
      CHECK_EQ(offer, mask == 5 && hp > 0 && hp < 300);
    }
  }
  const std::array sites{kHpGarrisonRepairOwner, kHpGarrisonRepairCursor};
  features::GarrisonedBuildingRepair feature(&fixture.memory);
  fixture.Verify(sites, [&](bool on) { return feature.SetEnabled(on); }, true);
  const auto proxy = kHpProxyCursorCandidateHouse;
  fixture.Seed(proxy.address, proxy.ExpectedBytes());
  CHECK(fixture.memory.HookCall(proxy, VerifyGarrisonRepair));
  CHECK(feature.SetEnabled(true));
  CHECK(fixture.memory.HasHook(proxy));
  CHECK_EQ(*TestImageBytes(sites[0].address, 1), 0xE9);
  CHECK_EQ(*TestImageBytes(sites[1].address, 1), 0xE8);
  CHECK_EQ(*TestImageBytes(sites[1].address + 5, 1), 0x90);
  CHECK(!feature.SetEnabled(false));
  CHECK(fixture.memory.HasHook(proxy));
  CHECK(fixture.memory.RestoreHook(proxy));
  std::cout << "[OK] Garrison repair: eligibility, independent cursor, rollback.\n";
}

void VerifyProxyCursor(Fixture& fixture) {
  using namespace features::proxy;
  for (unsigned key = 0; key < 256; ++key) {
    KeyRoutes keys;
    const unsigned scan = key + 1;
    int callbacks = 0;
    auto unused = [&] { ++callbacks; return false; };
    auto claimed = [&] { ++callbacks; return true; };
    CHECK(!keys.Down(key, scan, false, true, unused));
    CHECK(!keys.ConsumeChar(key, scan, true, false));
    CHECK(!keys.ConsumeChar(key, 0, true, false));
    CHECK(!keys.ConsumeChar(1, scan, true, false));
    CHECK(keys.ConsumeChar(key, scan, true, true));
    CHECK(!keys.Down(key, scan, true, true, claimed));
    CHECK_EQ(callbacks, 1);
    CHECK(!keys.Up(key));
    CHECK(keys.ConsumeChar(key, scan, true, false));
    CHECK(keys.Down(key, scan, false, true, claimed));
    CHECK(keys.ConsumeChar(key, scan, false, false));
    CHECK(keys.Down(key, scan, true, true, unused));
    CHECK(keys.Up(key));
    CHECK(!keys.Down(key, scan, false, false, unused));
    CHECK(keys.ConsumeChar(key, scan, true, false));
    CHECK(!keys.ConsumeChar(key, scan, false, false));
    keys = {};
    CHECK(!keys.Up(key));
  }
  KeyRoutes held;
  CHECK(!held.Down('Z', 44, false, true, [] { return false; }));
  CHECK(!held.Down('1', 2, false, true, [] { return false; }));
  CHECK(held.Down('S', 31, false, true, [] { return true; }, true));
  int typed = 0;
  auto type = [&] { ++typed; return true; };
  CHECK(held.Down('S', 31, true, true, type));
  CHECK_EQ(typed, 0);
  CHECK(held.Down('A', 30, false, true, type));
  CHECK(held.Down('A', 30, true, true, type));
  CHECK(held.Up('A') && typed == 2);
  CHECK(held.Up('S') && !held.Up('1'));
  CHECK(!held.ConsumeChar('Z', 44, true, false));
  held = {};
  CHECK(held.ConsumeChar('Z', 44, true, false));
  for (unsigned n = 0; n <= 72; ++n) {
    const auto a = static_cast<Action>(n);
    CHECK(!PreserveCommand(false, true, a));
    CHECK(!PreserveCommand(true, false, a));
    constexpr unsigned unresolved[] = {0, 2, 7, 8, 14, 15, 30, 31, 32, 34, 36, 54, 70};
    CHECK_EQ(PreserveCommand(true, true, a), !std::ranges::contains(unresolved, n));
  }
  std::cout << "[OK] Proxy input: 256 virtual keys, simultaneous input, editing, "
               "repeats, release, reset and 73 mouse actions.\n";
  struct House {
    bool native;
    bool IsControlledByCurrentPlayer() const { return native; }
  } local{true}, ai{false}, other{false};
  struct Soldier { const House* Owner; bool selected; };
  Soldier soldier{&ai, true};
  auto allowed = [&](const House* house, const Soldier* unit) {
    return InfantryCellControl(house, unit,
        [](const Soldier* u) { return u->selected; },
        [&](const House* owner) { return owner == &ai; });
  };
  CHECK(allowed(&ai, &soldier));
  CHECK(!allowed(&ai, nullptr) && !allowed(nullptr, &soldier));
  CHECK(!allowed(&other, &soldier));
  soldier.selected = false;
  CHECK(!allowed(&ai, &soldier));
  soldier = {&other, true};
  CHECK(!allowed(&other, &soldier) && !allowed(&ai, &soldier));
  soldier = {&local, false};
  CHECK(allowed(&local, &soldier));

  for (unsigned mask = 0; mask < 8; ++mask)
    CHECK_EQ(NativeGroundGroup(mask & 1, mask & 2, mask & 4), mask == 7);

  VehicleTrace trace;
  VehicleState sample{.action = Action::NoMove, .controlled = true};
  CHECK(trace.Record(sample));
  CHECK(!trace.Record(sample));
  sample.disabled = true;
  CHECK(trace.Record(sample));
  for (int i = 2; i < VehicleTrace::kLimit; ++i) {
    sample.deployed = !sample.deployed;
    CHECK(trace.Record(sample));
  }
  sample.immobilized = true;
  CHECK(!trace.Record(sample));
  trace = {};
  CHECK(trace.Record(sample));

  struct Member { bool valid = true; Action action = Action::None; };
  Member a, b, c, outside;
  std::array<Member*, 3> picked{&a, &b, &c};
  int queries = 0;
  auto resolve = [&](Action action, bool object = false, const Member* leader = nullptr,
                     size_t count = 3, bool move_only = false) {
    queries = 0;
    return Resolve(action, object, leader ? leader : &a,
                   std::span<Member* const>(picked.data(), count),
                   [](const Member* m) { return m->valid; },
                   [&](const Member* m) { ++queries; return m->action; }, move_only);
  };
  for (unsigned n = 0; n <= 72; ++n) {
    const auto action = static_cast<Action>(n);
    CHECK(resolve(action, false, &a, 1, true).action == action && queries == 0);
  }
  b.action = Action::Attack;
  c.action = Action::Enter;
  CHECK(resolve(Action::NoMove, false, &a, 3, true).action == Action::NoMove);
  c.action = Action::Move;
  CHECK(resolve(Action::None, false, &a, 3, true).action == Action::Move && queries == 2);
  b.valid = false;
  CHECK(resolve(Action::None, false, &a, 3, true).action == Action::None && queries == 0);
  b.valid = true;
  std::cout << "[OK] Native ground groups: authority, move only, single vehicle "
               "passthrough, bounded trace and reset.\n";
  for (const auto blocked : {Action::None, Action::NoMove}) {
    b.action = Action::NoMove;
    c.action = Action::Move;
    auto result = resolve(blocked);
    CHECK(result.complete && result.action == Action::Move && queries == 2);
    CHECK(resolve(blocked, false, &a, 1).action == blocked && queries == 0);
    CHECK(!resolve(blocked, false, &outside).complete && queries == 0);
    CHECK(resolve(blocked, true).action == blocked && queries == 2);
    c.action = Action::None;
    CHECK(resolve(blocked).action == blocked && queries == 2);
    b.action = Action::Attack;
    CHECK(resolve(blocked, true).action == Action::Attack && queries == 1);
    c.valid = false;
    CHECK(!resolve(blocked, true).complete && queries == 0);
    c.valid = true;
    picked[2] = nullptr;
    CHECK(!resolve(blocked).complete && queries == 0);
    picked[2] = &c;
    a.action = Action::Move;
    CHECK(resolve(blocked, false, &b).action == Action::Move && queries == 1);
  }
  for (unsigned n = 3; n <= 72; ++n) {
    auto action = static_cast<Action>(n);
    CHECK(resolve(action, true).action == action && queries == 0);
  }
  CHECK(resolve(Action::Move).action == Action::Move && queries == 0);
  for (unsigned mask = 0; mask < 8; ++mask) {
    for (unsigned i = 0; i < picked.size(); ++i) picked[i]->valid = (mask >> i) & 1;
    b.action = Action::Move;
    const auto result = resolve(Action::None);
    CHECK((result.action == Action::Move) == (mask == 7));
    CHECK_EQ(queries, mask == 7 ? 1 : 0);
  }
  constexpr std::array points{
      kHpProxySelectedGroupHouse, kHpProxyClickCandidateHouse,
      kHpProxyEligibilityCandidateHouse, kHpProxyCursorCandidateHouse,
      kHpProxyModeCandidateHouse, kHpProxyRectangleCandidateHouse,
      kHpProxySameTypeSelectedHouse, kHpProxyActionHouse01,
      kHpProxyActionHouse02, kHpProxyActionHouse03,
      kHpProxyActionHouse04, kHpProxyActionHouse05,
      kHpProxyActionHouse06, kHpProxyActionHouse07,
      kHpProxyActionHouse08, kHpProxyActionHouse09,
      kHpProxyActionHouse10, kHpProxyActionHouse11,
      kHpProxyActionHouse12, kHpProxyUnitObjectActionHouse01,
      kHpProxyUnitObjectActionHouse02, kHpProxyUnitObjectActionHouse03,
      kHpProxyUnitObjectActionHouse04, kHpProxyUnitObjectActionHouse05,
      kHpProxyUnitObjectActionHouse06, kHpProxyUnitObjectActionHouse07,
      kHpProxyUnitCellActionHouse01, kHpProxyUnitCellActionHouse02,
      kHpProxyUnitCellActionHouse03, kHpProxyInfantryCellEntry,
      kHpProxyInfantryCellWeapon, kHpProxyInfantryCellDeployed,
      kHpProxySelectionGroup,
      kHpProxySameTypeFilter, kHpProxyActionHousePointer,
      kHpProxyPlanningHousePointer, kHpProxyMegaMissionCall,
      kHpProxyMegaMissionHouse, kHpProxyDirectMegaMissionHouse,
      kHpProxyTargetEventHouse, kHpProxyObjectCursor,
      kHpProxyCellCursor,
  };
  static_assert(points.size() == 42);
  features::UnitProxyControl proxy(&fixture.memory);
  fixture.Verify(points, [&](bool enabled) { return proxy.SetEnabled(enabled); }, true);
  std::cout << "[OK] Proxy cursor: single, mixed, blocked, secondary action, "
               "infantry cell control, leader order, unchanged modes, 42-site rollback.\n";
}

void VerifyPlanningState() {
  using yrpp::Mission;
  struct Queue { int Count = 0; };
  struct Unit;
  struct Token {
    Unit* OwnerUnit;
    Queue PlanningNodes;
  };
  struct Unit {
    bool Destination = false, Target = false;
    Queue NavQueue{};
    Mission CurrentMission = Mission::Guard, QueuedMission = Mission::None;
    Token* PlanningToken = nullptr;
  } unit, other;
  Token empty{&unit, {0}}, unknown{&unit, {0}};
  const std::array tokens{&empty};
  auto idle = [&] { return features::activity::Idle(unit, tokens); };
  CHECK(idle());
  unit.PlanningToken = &empty;
  CHECK(idle());
  empty.PlanningNodes.Count = 1;
  CHECK(!idle());
  empty.PlanningNodes.Count = 0;
  empty.OwnerUnit = &other;
  CHECK(!idle());
  empty.OwnerUnit = &unit;
  unit.PlanningToken = &unknown;
  CHECK(!idle());
  unit.PlanningToken = &empty;
  unit.NavQueue.Count = 1;
  CHECK(!idle());
  unit.NavQueue.Count = 0;
  unit.Target = true;
  CHECK(!idle());
  unit.Target = false;
  unit.Destination = true;
  CHECK(!idle());
  unit.Destination = false;
  for (auto mission : {Mission::Move, Mission::QMove, Mission::Attack, Mission::AttackMove}) {
    unit.QueuedMission = mission;
    CHECK(!idle());
    unit.QueuedMission = Mission::None;
    unit.CurrentMission = mission;
    CHECK(!idle());
    unit.CurrentMission = Mission::Guard;
  }
  CHECK(idle());
  auto miner = [&] { return features::activity::MinerAvailable(unit, tokens); };
  CHECK(miner());
  unit.CurrentMission = Mission::Harvest;
  unit.Destination = true;
  CHECK(!idle() && miner());
  unit.Target = true;
  CHECK(!miner());
  unit.Target = false;
  unit.QueuedMission = Mission::Move;
  CHECK(!miner());
  unit.QueuedMission = Mission::None;
  unit.NavQueue.Count = 1;
  CHECK(!miner());
  unit.NavQueue.Count = 0;
  empty.PlanningNodes.Count = 1;
  CHECK(!miner());
  empty.PlanningNodes.Count = 0;
  unit.PlanningToken = &unknown;
  CHECK(!miner());
  unit.PlanningToken = nullptr;
  unit.Destination = false;
  for (auto task : {Mission::Stop, Mission::Unload, Mission::Move, Mission::Enter,
                    Mission::Attack, Mission::AttackMove}) {
    unit.CurrentMission = task;
    CHECK(!miner());
  }
  std::cout << "[OK] Idle miners: stale harvest, manual and queued orders, plans, unloading.\n";
  std::cout << "[OK] Empty guard token, active nodes, ownership, stale tokens and orders.\n";
}

void VerifyHiddenBox() {
  using namespace features::hidden;
  struct Entry {
    int* Techno;
    int X, Y;
    bool operator==(const Entry&) const = default;
  };
  int native{}, first{}, second{}, outside{};
  for (const auto box : {DragBox{10, 20, 80, 90}, DragBox{80, 90, 10, 20},
                         DragBox{10, 90, 80, 20}, DragBox{80, 20, 10, 90}}) {
    Entry entries[3]{{&native, 350, 412}, {nullptr, 42, 33}, {nullptr, 77, 66}};
    const auto original = std::to_array(entries);
    int count = 1;
    {
      BoxCandidates candidates(entries, count, box, 320, 384);
      CHECK(!candidates.Add(&outside, 9, 20));
      CHECK(!candidates.Add(&outside, 81, 20));
      CHECK(!candidates.Add(&outside, 10, 19));
      CHECK(!candidates.Add(&outside, 10, 91));
      CHECK(!candidates.Add(&native, 30, 28));
      CHECK(candidates.Add(&first, 10, 20));
      CHECK(!candidates.Add(&first, 50, 50));
      CHECK(candidates.Add(&second, 80, 90));
      CHECK(candidates.Full());
      CHECK(!candidates.Add(&outside, 50, 50));
      CHECK_EQ(count, 3);
      CHECK(entries[0] == original[0]);
      CHECK(entries[1].Techno == &first && entries[1].X == 330 && entries[1].Y == 404);
      CHECK(entries[2].Techno == &second && entries[2].X == 400 && entries[2].Y == 474);
    }
    CHECK_EQ(count, 1);
    CHECK(std::ranges::equal(entries, original));
  }
  Entry empty[2]{};
  int count = 0;
  {
    BoxCandidates candidates(empty, count, {90, 60, 5, 5}, -10, 100);
    CHECK(candidates.Add(&first, 5, 5));
    CHECK_EQ(count, 1);
    CHECK_EQ(empty[0].X, -5);
  }
  CHECK_EQ(count, 0);
  CHECK(!empty[0].Techno);
  for (int bad : {-1, 2, 3}) {
    BoxCandidates candidates(empty, bad, {1, 1, 100, 100}, 0, 0);
    CHECK(candidates.Full());
    CHECK(!candidates.Add(&first, 10, 10));
  }
  const DragBox inactive{0, 0, 100, 100};
  CHECK(!inactive.Contains(50, 50));
  {
    BoxCandidates candidates(empty, count, {1, 1, 100, 100}, INT_MAX, 0);
    CHECK(!candidates.Add(&first, 10, 10));
  }
  CHECK_EQ(count, 0);
  std::cout << "[OK] Hidden rectangle: directions, inclusive edges, camera, "
               "duplicates, capacity and restoration.\n";
}

void VerifyHiddenSelection() {
  using namespace features::hidden;
  enum class State { Uncloaked, Cloaking, Cloaked, Uncloaking };
  struct Unit {
    State CloakState;
    bool IsSelected, Transporter, BeingWarpedOut, WarpingOut, IsSinking, IsCrashing;
  };
  for (const auto state : {State::Uncloaked, State::Cloaking,
                           State::Cloaked, State::Uncloaking}) {
    for (unsigned flags = 0; flags < 1024; ++flags) {
      const Unit unit{state, bool(flags & 1), bool(flags & 2), bool(flags & 4),
                      bool(flags & 8), bool(flags & 16), bool(flags & 32)};
      const bool proxy = flags & 64;
      const unsigned epoch = flags & 128 ? 17 : 0;
      const auto current = [&](const Unit* u, uint32_t id) {
        return u == &unit && id == (flags & 256 ? 17u : 18u) && (flags & 512);
      };
      const bool eligible = state == State::Cloaking || state == State::Cloaked;
      CHECK_EQ(KeepSelection(&unit, proxy, epoch, current), eligible && flags == 961);
    }
  }
  Unit a{State::Cloaking, true}, b{State::Cloaked, true};
  auto member = [&](const Unit* unit, uint32_t epoch) {
    return epoch == 17 && (unit == &a || unit == &b);
  };
  CHECK(KeepSelection(&a, true, 17, member));
  a.CloakState = State::Cloaked;
  for (int tick = 0; tick < 100; ++tick) {
    if (tick == 40) a.IsSelected = false;
    CHECK_EQ(KeepSelection(&a, true, 17, member), tick < 40);
    CHECK(KeepSelection(&b, true, 17, member));
  }
  CHECK(!KeepSelection(&b, false, 17, member));
  CHECK(!KeepSelection(&b, true, 18, member));
  std::cout << "[OK] Hidden proxy selection: cloak transition, detection loss, shroud, "
               "manual deselection, transport and session changes.\n";
}

void VerifyHiddenFeature(Fixture& fixture) {
  VerifyHiddenBox();
  VerifyHiddenSelection();
  using namespace features::hidden;
  struct Building;
  struct Vehicle { Building* DeploysInto; };
  struct Building { Vehicle* UndeploysInto; bool InvisibleInGame; };
  Building deployed{}, other{};
  Vehicle vehicle{&deployed};
  for (unsigned bits = 0; bits < 32; ++bits) {
    deployed.UndeploysInto = bits & 1 ? &vehicle : nullptr;
    vehicle.DeploysInto = bits & 2 ? &deployed : &other;
    deployed.InvisibleInGame = bits & 4;
    const auto current = [&](const void* t) {
      return (t == &deployed && (bits & 8)) || (t == &vehicle && (bits & 16));
    };
    CHECK_EQ(LinkedDeployment(&deployed, current), bits == 27);
    CHECK(!LinkedDeployment(static_cast<Building*>(nullptr), current));
  }
  std::cout << "[OK] Hidden deployments: reciprocal types, lifetime and visibility.\n";
  for (int flags = 0; flags < 16; ++flags) {
    int reads = 0;
    const auto draw = SupplementUnitShape(flags & 1, flags & 2, flags & 4, [&] {
      ++reads;
      return (flags & 8) != 0;
    });
    CHECK_EQ(draw, flags == 8);
    CHECK_EQ(reads, (flags & 7) == 0 ? 1 : 0);
  }
  std::cout << "[OK] Hidden SHP units: 16 art, carrier, warp and visibility combinations.\n";
  fixture.Seed(kUnitVoxelDrawEpilogue, kBytesUnitVoxelDrawEpilogue);
  const auto& points = kHiddenSites;
  features::HiddenUnitDisplay clicks(&fixture.memory);
  fixture.Verify(points, [&](bool enabled) { return clicks.SetEnabled(enabled); }, true);
  CHECK(!clicks.enabled());
  clicks.SetEpoch(17);
  CHECK_EQ(clicks.epoch(), 0u);
  CHECK(clicks.SetEnabled(true));
  for (size_t i = 0; i < points.size(); ++i) {
    const auto opcode = *TestImageBytes(points[i].address, 1);
    CHECK_EQ(opcode, i < 6 ? 0xE9 : 0xE8);
  }
  clicks.SetEpoch(17);
  clicks.Publish({Result::Inspect, {17, 42, 33, 6, 7}});
  CHECK(clicks.Pending());
  CHECK_EQ(clicks.Take()->pick.unit, 42u);
  CHECK(!clicks.Pending());
  clicks.Publish({});
  CHECK(!clicks.Pending());
  clicks.Previewing(true);
  clicks.Publish({});
  CHECK(clicks.Pending());
  CHECK(clicks.Take()->result == Result::Native);
  clicks.Previewing(false);
  for (unsigned bits = 0; bits < 32; ++bits) {
    clicks.SetProxyControl((bits & 1) != 0);
    clicks.SetEpoch(bits & 2 ? 17 : 0);
    int releases = 0;
    const bool passed = clicks.ForwardNativeMove(
        bits & 4, bits & 8, bits & 16, [&](bool) { ++releases; });
    CHECK_EQ(passed, bits == 31);
    CHECK_EQ(releases, passed ? 1 : 0);
  }
  clicks.SetProxyControl(true);
  clicks.SetEpoch(17);
  clicks.Publish({Result::Inspect, {17, 42, 33, 6, 7}});
  int samples = 0, releases = 0;
  auto native = [&](bool sample) { ++releases; samples += sample; };
  for (int n = 0; n < 9; ++n)
    CHECK(clicks.ForwardNativeMove(true, true, true, native));
  CHECK_EQ(releases, 9);
  CHECK_EQ(samples, 4);
  CHECK(clicks.Take()->result == Result::Native);
  CHECK(!clicks.Pending());
  clicks.SetEpoch(18);
  CHECK(clicks.ForwardNativeMove(true, true, true, native));
  CHECK_EQ(samples, 5);
  clicks.SetEpoch(17);
  CHECK(!ForceCell::current);
  {
    ForceCell one({17, 24});
    CHECK(ForceCell::current == &one);
    CHECK(!clicks.ForwardNativeMove(true, true, true, native));
    CHECK_EQ(releases, 10);
    {
      ForceCell nested({32, 13});
      CHECK(ForceCell::current == &nested);
    }
    CHECK(ForceCell::current == &one);
  }
  CHECK(!ForceCell::current);
  clicks.Publish({Result::Inspect, {17, 42, 33, 6, 7}});
  clicks.SetEpoch(18);
  CHECK(!clicks.Pending());
  clicks.SetProxyControl(false);
  CHECK(!clicks.ForwardNativeMove(true, true, true, native));
  CHECK_EQ(releases, 10);
  std::cout << "[OK] Native ground moves: 32 contexts, one release per click, "
               "preview cleanup, bounded sampling and session reset.\n";
  clicks.Publish({Result::Ground, {18, 32, 11, 9, 7}, 10, 120});
  CHECK(!clicks.SetEnabled(false));
  CHECK(!clicks.Pending());
  CHECK_EQ(clicks.epoch(), 0u);
  CHECK(clicks.SetEnabled(true));
  clicks.SetEpoch(18);
  CHECK(!clicks.Pending());
  CHECK(!clicks.SetEnabled(false));
  for (const auto& point : points) CHECK(!fixture.memory.HasHook(point));
  std::cout << "[OK] Single hidden-unit transaction: all " << points.size()
            << " sites, rollback at each, "
               "disable and clean re-enable.\n";
  for (unsigned bits = 0; bits < 32; ++bits) {
    const bool own = bits & 1, other = bits & 2, enemy = bits & 4, ground = bits & 8;
    const bool proxy = bits & 16;
    const auto route = Route({own, other}, enemy, ground, proxy);
    CHECK_EQ(route == Result::Select, !own && proxy && enemy);
    CHECK_EQ(route == Result::Inspect, !own && !(proxy && enemy));
    CHECK_EQ(route == Result::Native, own && (other || !enemy));
    CHECK_EQ(route == Result::Ground, own && !other && enemy && ground);
    CHECK_EQ(route == Result::Rejected, own && !other && enemy && !ground);
    const bool allow = AllowDispatch({42, 39}, {42, ground ? 39 : 40},
                                     own, other, enemy);
    CHECK_EQ(allow, (bits & 15) == 15);
  }
  CHECK(SelectionAction(yrpp::Action::None) == yrpp::Action::Select);
  CHECK(SelectionAction(yrpp::Action::Select) == yrpp::Action::Select);
  CHECK(SelectionAction(yrpp::Action::ToggleSelect) == yrpp::Action::ToggleSelect);
  CHECK(HitScore(0, 0, true) >= 0);
  CHECK(HitScore(0, -10, true) == 0);
  CHECK(HitScore(11, -10, true) < 0);
  CHECK(HitScore(0, -30, true) < 0);
  CHECK(HitScore(0, -6, false) == 0);
  CHECK(HitScore(18, -6, false) >= 0);
  CHECK(HitScore(26, -6, false) < 0);
  CHECK(HitScore(INT64_C(4294967295), 0, false) < 0);
  std::cout << "[OK] Cloaked clicks: viewport hits, inspection, cell-only dispatch, "
               "mixed groups, session cleanup and hook rollback.\n";
}

void VerifyPlacementAndMove(Fixture& fixture) {
  namespace support = features::support;
  const std::array building{kHpBuildAnywhereAdjacency, kHpBuildPreviewShroud,
                            kHpBuildFootprintShroud};
  constexpr auto ui = AresSupportChecks(kImageBase);
  constexpr auto context = AresSupportContext(kImageBase);
  for (const auto& site : context) fixture.Seed(site.address, site.ExpectedBytes());
  const std::array shroud_sites{kHpLocalClearShroud, kHpLocalShroudInteraction,
                                kHpShroudForceAttackAction, kHpShroudSpecialMove,
                                kHpShroudMoveClick, kHpRadarShroudQuery,
                                kHpRadarFogQuery, kHpRadarEvents, ui[1], ui[0]};
  features::BuildAnywhere placement(&fixture.memory);
  features::LocalShroud shroud(&fixture.memory);
  {
    features::HiddenUnitDisplay hidden(&fixture.memory);
    fixture.Seed(kUnitVoxelDrawEpilogue, kBytesUnitVoxelDrawEpilogue);
    std::array<HookPoint, shroud_sites.size() + kHiddenSites.size()> combined{};
    auto rest = std::copy(shroud_sites.begin(), shroud_sites.end(), combined.begin());
    std::copy(kHiddenSites.begin(), kHiddenSites.end(), rest);
    fixture.Verify(combined, [&](bool enabled) {
      const bool actual = features::SetDisplayAssist(shroud, hidden, enabled, false);
      CHECK_EQ(shroud.enabled(), actual);
      CHECK_EQ(hidden.enabled(), actual);
      return actual;
    }, true);
    std::cout << "[OK] Display assist: shroud, radar and hidden units toggle and roll back at all "
              << combined.size() << " sites.\n";
  }
  fixture.Verify(building, [&](bool enabled) { return placement.SetEnabled(enabled); });
  fixture.Verify(shroud_sites, [&](bool enabled) {
    return shroud.SetEnabled(enabled, false);
  }, true);
  for (const auto& site : context) {
    auto* first = TestImageBytes(site.address, 1);
    *first ^= 1;
    CHECK(!shroud.SetEnabled(true, false));
    for (const auto& point : shroud_sites) CHECK(!fixture.memory.HasHook(point));
    *first ^= 1;
  }
  CHECK(shroud.SetEnabled(true, false));
  for (const auto& site : {ui[0], kHpRadarShroudQuery, kHpRadarFogQuery, kHpRadarEvents}) {
    const auto* bytes = TestImageBytes(site.address, site.size);
    CHECK_EQ(*bytes, 0xE8);
    CHECK_NE(std::memcmp(bytes, site.expected, site.size), 0);
  }
  CHECK_EQ(std::memcmp(TestImageBytes(ui[1].address, ui[1].size),
                       kAresSupportCursorVisible.data(), ui[1].size), 0);
  for (const auto& site : context)
    CHECK_EQ(std::memcmp(TestImageBytes(site.address, site.size), site.expected,
                         site.size), 0);
  CHECK(!shroud.SetEnabled(false, false));
  for (unsigned bits = 0; bits < 32; ++bits) {
    const bool real = bits & 1, local = bits & 2, selected = bits & 4;
    const bool legal = bits & 8, live = bits & 16;
    const bool blocked = support::Shrouded(real, local, selected, legal, live);
    CHECK_EQ(blocked, real && bits != 31);
  }
  constexpr int edge = 512 * 256, count = 512 * 512;
  CHECK_EQ(support::CellIndex(0, 0, count), 0);
  CHECK_EQ(support::CellIndex(3 * 256 + 128, 2 * 256 + 128, count), 1027);
  CHECK_EQ(support::CellIndex(edge - 1, edge - 1, count), count - 1);
  CHECK_EQ(support::CellIndex(256, 256, 513), -1);
  CHECK_EQ(support::CellIndex(0, 0, 0), -1);
  for (int invalid : {-1, edge, INT_MIN, INT_MAX}) {
    CHECK_EQ(support::CellIndex(invalid, 256, count), -1);
    CHECK_EQ(support::CellIndex(256, invalid, count), -1);
  }
  std::cout << "[OK] Support targeting: 32 shroud cases, bounds, cursor, "
               "four context guards and " << shroud_sites.size() << "-site rollback.\n";
  for (bool reveal : {false, true}) {
    CHECK_EQ(shroud.SetEnabled(reveal, false), reveal);
    CHECK(placement.SetEnabled(true));
    for (auto point : {kHpBuildPreviewShroud, kHpBuildFootprintShroud}) {
      const auto* bytes = TestImageBytes(point.address, point.size);
      CHECK_EQ(point.size, 9u);
      for (size_t i = 0; i < point.size; ++i)
        CHECK_EQ(bytes[i], i == 5 ? 0x30 : point.expected[i]);
      CHECK_EQ(bytes[6], 0xC0);
      CHECK_EQ(bytes[7], point.address == kHpBuildPreviewShroud.address ? 0x74 : 0x75);
    }
    CHECK_EQ(shroud.SetEnabled(!reveal, false), !reveal);
    for (const auto& point : building) CHECK(fixture.memory.HasHook(point));
    CHECK(!placement.SetEnabled(false));
    for (const auto& point : shroud_sites)
      CHECK_EQ(fixture.memory.HasHook(point), !reveal);
  }
  auto* preview = TestImageBytes(kHpBuildPreviewShroud.address, 1);
  *preview ^= 1;
  CHECK(!placement.SetEnabled(true));
  for (const auto& point : building) CHECK(!fixture.memory.HasHook(point));
  *preview ^= 1;
  constexpr GUID ground{1}, tunnel{2}, teleport{3};
  for (const auto& locomotor : {ground, tunnel, teleport}) {
    for (unsigned bits = 0; bits < 64; ++bits) {
      const bool native = bits & 1, underground = bits & 2, teleporter = bits & 4;
      const bool local = bits & 8, move = bits & 16, valid = bits & 32;
      const bool cursor = features::AllowsShroudedMove(
          native, underground, teleporter, locomotor, tunnel, teleport);
      const bool special = underground || teleporter || locomotor.Data1 != 1;
      CHECK_EQ(features::AllowsShroudedClick(native, cursor,
                   local ? kCellMoveClickReturn : 0u, move, valid),
               native || (special && local && move && valid));
    }
  }
  std::cout << "[OK] Independent building/shroud toggles, preview and footprint, "
               "192 local move decisions and rollback.\n";
}

void VerifySidebar(Fixture& fixture) {
  namespace sb = features::sidebar;
  using enum yrpp::AbstractType;
  using enum sb::AddResult;
  constexpr auto checks = AresCameoChecks(kImageBase);
  fixture.Verify(checks, [&](bool enabled) {
    if (enabled) return sb::InstallChecks(fixture.memory, kImageBase, VerifySidebar);
    for (const auto& check : checks) CHECK(fixture.memory.RestoreHook(check));
    return false;
  });

  yrpp::StripClass tabs[4]{};
  sb::DynamicStrip strips[4]{};
  for (int t = 0; t < 4; ++t) {
    tabs[t].Index = t;
    strips[t].initialized = 1;
  }
  constexpr sb::Key key{UnitType, 87};
  std::vector<yrpp::BuildType> rows;
  for (int i = 0; i < 100; ++i) rows.emplace_back(i, UnitType);
  auto sync = [&] {
    tabs[3].CameoCount = static_cast<int>(rows.size());
    strips[3] = {0, rows.data(), static_cast<int>(rows.capacity()), 1, 1, 0,
                 static_cast<int>(rows.size()), 100};
  };
  sync();
  tabs[3].Cameos[0] = {key.index, key.type};
  auto readable = [](const void*, size_t) { return true; };
  auto read = [&] { return sb::Read(tabs, 0, strips, readable); };
  std::array<std::vector<uint64_t>, 4> previous;
  CHECK(read() && read()->Find(key) == 3 && read()->CanAppend(3));
  CHECK(read()->Observe(previous));
  CHECK(!read()->Observe(previous));
  CHECK(!sb::Read(tabs, 0, nullptr, readable));
  CHECK(!sb::Read(tabs, -1, strips, readable));
  CHECK(!sb::Read(tabs, 0, strips, [](const void*, size_t) { return false; }));
  ++strips[3].count;
  CHECK(!read());
  sync();
  strips[3].items = nullptr;
  CHECK(!read());
  sync();
  strips[3].capacity = 99;
  CHECK(!read());
  sync();
  rows[87].ItemType = InfantryType;
  CHECK(read()->Observe(previous));
  CHECK_EQ(read()->Find(key), -1);
  int inserts = 0;
  auto ensure = [&] {
    return sb::Ensure(key, read, [](sb::Key) { return 3; }, [&](sb::Key item) {
      if (++inserts == 1) return;
      rows.reserve(rows.capacity() + 100);
      rows.emplace_back(item.index, item.type);
      sync();
    });
  };
  CHECK(ensure() == Deferred);
  CHECK(!read()->Observe(previous));
  CHECK(ensure() == Added);
  CHECK(ensure() == Present);
  CHECK_EQ(inserts, 2);
  CHECK(read()->Observe(previous));
  for (int pass = 0; pass < 3; ++pass) {
    rows.pop_back();
    sync();
    CHECK(read()->Observe(previous));
    CHECK(ensure() == Added);
    CHECK(ensure() == Present);
    CHECK(read()->Observe(previous));
  }
  CHECK_EQ(inserts, 5);
  CHECK_EQ(rows.size(), 101u);

  int native_checks = 0;
  bool catalog = true, selected = true, retiring = false;
  auto retained = [&](auto type, int index) {
    return type == key.type && index == key.index && (catalog || selected || retiring);
  };
  auto native = [&](const auto*) { ++native_checks; return true; };
  const auto& live = rows.back();
  CHECK(!sb::ShouldRemove(live, {}, retained, native));
  catalog = false;
  CHECK(!sb::ShouldRemove(live, {}, retained, native));
  selected = false;
  retiring = true;
  CHECK(!sb::ShouldRemove(live, {}, retained, native));
  CHECK_EQ(native_checks, 0);
  retiring = false;
  CHECK(sb::ShouldRemove(live, {}, retained, native));
  CHECK(sb::ShouldRemove(live, key, retained, native));
  CHECK(!sb::ShouldRemove(rows[87], key, retained, native));
  CHECK_EQ(native_checks, 1);
  rows.clear();
  sync();
  CHECK(read()->Observe(previous));
  CHECK_EQ(read()->Find(key), -1);
  tabs[3].CameoCount = 75;
  const auto vanilla = sb::Read(tabs, 0, nullptr, readable);
  CHECK(vanilla && vanilla->Find(key) == 3 && !vanilla->CanAppend(3));
  std::cout << "[OK] Ares sidebar: repeated completion, same-count changes, 100+ rows, "
               "retry, overlapping grants, retirement, invalid views and rollback.\n";
}
}

int main() {
  yrtr::logging::InitLogging();
  Fixture fixture;
  VerifySidebar(fixture);
  VerifyPlacementAndMove(fixture);
  VerifyPlanningState();
  VerifyHiddenFeature(fixture);
  VerifyInstantBuild(fixture);
  VerifyWeaponSelector(fixture);
  VerifyAutoRepair();
  VerifyGroundFire(fixture);
  VerifyGarrisonRepair(fixture);
  VerifyProxyCursor(fixture);
  std::cout << "[OK] Install, repeated enable, restore and injected mismatch rollback.\n";
}
