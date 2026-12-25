// Local integration fixture. Never linked into the DLL or deployed to a game.
#include "protocol/server.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <thread>
#include "backend/features/coast_plan.h"
#include "backend/features/ballistics.h"
#include "backend/features/ore_plan.h"
#include "backend/features/crate_display.h"
#include "backend/features/fake_buildings.h"
#include "backend/features/disguise_badges.h"
#include "backend/features/square_plan.h"
#include "backend/features/pattern_plan.h"
#include "backend/features/overlay_canvas.h"
#include "backend/features/intent_lines.h"
#include "backend/features/local_movement.h"
#include "backend/features/overlay_menu.h"

namespace yrtr {
namespace {

class DemoTrainer final : public backend::hook::ITrainer {
 public:
  DemoTrainer() {
    state_.tech_epoch = 1;
    state_.game_overlay = true;
    state_.overlay_key = "Insert";
    state_.selection_shortcut = true;
    state_.aircraft_recall.available = true;
    state_.house_control = {.available = true,
                            .original_house_id = 1,
                            .current_house_id = 1,
                            .houses = {{1, 0, "玩家"}, {2, 1, "电脑"}}};
  }
  State state() const override {
    return state_;
  }
  void set_on_state_updated(std::function<void(State)> callback) override {
    on_update_ = std::move(callback);
  }
  void Update(double) override {}
  void OnCheckboxEvent(FnLabel label, bool enabled) override {
    if (!state_.ckbox_states.contains(label)) return;
    state_.ckbox_states.at(label).activate = enabled;
    if (label == FnLabel::kAutoClear) state_.clearing_count = enabled ? 3 : 0;
    if (label == FnLabel::kTankSpin) state_.spinning_count = enabled ? 4 : 0;
    if (on_update_) on_update_(state_);
  }
  void OnHouseControlEvent(uint32_t id) override {
    state_.house_control.current_house_id = id ? id : 1;
  }
  void OnRecallEnemyAircraftEvent() override {
    ++state_.aircraft_recall.request_serial;
  }

  int OnClearManualTech(uint32_t epoch) override {
    if (!epoch || epoch != state_.tech_epoch) return -1;
    auto& selected = state_.ckbox_states.at(FnLabel::kUnlockSelectedTech).activate;
    const int count = static_cast<int>(state_.catalog_unlocks.size()) +
                      (selected && !std::ranges::contains(state_.catalog_unlocks, "ABRM"));
    selected = false;
    state_.catalog_unlocks.clear();
    return count;
  }

  TechActionResult OnTechAction(const TechAction& request) override {
    CHECK(IsWithinGameLoopThread());
    auto result = TechActionResult::For(request);
    if (request.epoch != state_.tech_epoch) {
      result.reason = "stale";
      return result;
    }
    if (request.source == "selection") {
      result.id = "ABRM";  // First unit in the sample selection.
      state_.ckbox_states.at(FnLabel::kUnlockSelectedTech).activate = true;
    } else if (!HasType(request.id)) {
      result.reason = "not_found";
      return result;
    } else if (!request.enabled) {
      std::erase(state_.catalog_unlocks, request.id);
    } else if (!std::ranges::contains(state_.catalog_unlocks, request.id)) {
      state_.catalog_unlocks.push_back(request.id);
    }
    result.ok = true;
    result.retained = Status(result.id).sidebar;
    result.sidebar = result.retained;
    return result;
  }

  int inspections = 0;
  InspectionReply Inspect(const InspectionRequest& request) override {
    ++inspections;
    CHECK(IsWithinGameLoopThread());
    InspectionReply reply{.serial = request.serial,
                          .view = request.view,
                          .epoch = state_.tech_epoch,
                          .frame = 16425,
                          .map = "测试地图 · 模拟数据",
                          .owner = "玩家一"};
    if (request.view == "catalog" || request.view == "status") {
      reply.present = MapCounts{{"ABRM", 3}, {"ABRMSTORYB", 1}};
      reply.grants.insert(state_.catalog_unlocks.begin(),
                          state_.catalog_unlocks.end());
      if (state_.ckbox_states.at(FnLabel::kUnlockPlayerFactionTech).activate)
        reply.grants.insert("ABRM");
    }
    if (request.view == "selection") {
      reply.data = SelectionSnapshot{.total = 2,
                                     .damaged = 1,
                                     .total_cost = 5500,
                                     .units = {{.uid = 1000145,
                                                .id = "ABRM",
                                                .name = "艾布拉姆斯坦克",
                                                .kind = "vehicle",
                                                .owner = "玩家一",
                                                .health = 420,
                                                .max_health = 600,
                                                .rank = 1,
                                                .ammo = 1,
                                                .max_ammo = 1,
                                                .mission = 2,
                                                .x = 82,
                                                .y = 117,
                                                .cost = 4000,
                                                .destination = "(84, 139)"},
                                               {.uid = 1000146,
                                                .id = "ABRMSTORYB",
                                                .name = "艾布拉姆斯坦克",
                                                .kind = "vehicle",
                                                .owner = "玩家一",
                                                .health = 600,
                                                .max_health = 600,
                                                .rank = 2,
                                                .mission = 5,
                                                .x = 82,
                                                .y = 118,
                                                .cost = 1500,
                                                .garrison = 2,
                                                .garrison_capacity = 4}}};
    } else if (request.view == "catalog") {
      if (catalog_) {
        reply.data = catalog_;
        return reply;
      }
      TechCatalog catalog{.map_read = true, .rules_read = true};
      catalog.entries = {{.id = "ABRM",
                          .name = "艾布拉姆斯坦克",
                          .kind = "vehicle",
                          .cost = 4000,
                          .tech_level = 9,
                          .strength = 600,
                          .build_limit = -1,
                          .build_time_multiplier = 0.1,
                          .owners = "PsiCorps,Headquaters,ScorpionCell",
                          .prerequisite = "ALLWEAP,GAMERC,GATECH",
                          .map_defined = true,
                          .map_owner = true,
                          .configured = true,
                          .rules_defined = true,
                          .rules_cost = 1500,
                          .rules_strength = 600,
                          .rules_owners = "UnitedStates,Europeans,Pacific",
                          .sides = "厄普西隆"},
                         {.id = "ABRMSTORYB",
                          .name = "艾布拉姆斯坦克",
                          .kind = "vehicle",
                          .cost = 1500,
                          .strength = 600,
                          .owners = "Europeans,UnitedStates,Pacific",
                          .map_defined = true,
                          .map_listed = true}};
      for (int i = 0; i < 1200; ++i) {
        catalog.entries.push_back(
            {.id = "TEST" + std::to_string(i),
             .name = "测试用的长名称 · Production Center " + std::to_string(i),
             .kind = i % 2 ? "building" : "infantry",
             .cost = 550,
             .owners = "Europeans,UnitedStates,Pacific"});
      }
      catalog_ = std::make_shared<const TechCatalog>(std::move(catalog));
      reply.data = catalog_;
    } else if (request.view == "status") {
      reply.data = Status(request.id);
    } else if (request.view == "production") {
      reply.data = ProductionSnapshot{
          .owner = reply.owner,
          .money = 12500,
          .power_output = 320,
          .power_drain = 400,
          .factories = {{.kind = "vehicle",
                         .id = "ABRM",
                         .name = "艾布拉姆斯坦克",
                         .progress = 27,
                         .remaining_cost = 2000,
                         .queue = {{"ABRM", "艾布拉姆斯坦克", 3},
                                   {"FV", "多功能步兵车", 1}}},
                        {.kind = "building",
                         .id = "GAPOWR",
                         .name = "发电厂",
                         .progress = 54,
                         .done = true},
                        {.kind = "infantry",
                         .id = "E1",
                         .name = "步兵",
                         .progress = 8,
                         .manual = true},
                        {.kind = "aircraft",
                         .id = "JET",
                         .name = "战机",
                         .progress = 12,
                         .on_hold = true},
                        {.kind = "vehicle",
                         .id = "FV",
                         .name = "多功能步兵车",
                         .progress = 54,
                         .done = true}}};
    }
    return reply;
  }

 private:
  bool HasType(const std::string& id) const {
    return catalog_ &&
           std::ranges::contains(catalog_->entries, id, &TechEntry::id);
  }

  TechStatus Status(const std::string& id) const {
    TechStatus status{.id = id};
    const bool original = id == "ABRM";
    if (!original && !HasType(id)) return status;
    status.found = true;
    status.configured_unlock = original;
    status.selected_unlock =
        original &&
        state_.ckbox_states.at(FnLabel::kUnlockSelectedTech).activate;
    status.catalog_unlock = std::ranges::contains(state_.catalog_unlocks, id);
    status.sidebar = original || status.catalog_unlock;
    status.can_build = -1;
    return status;
  }

  State state_ = MakeDefaultState();
  std::function<void(State)> on_update_;
  std::shared_ptr<const TechCatalog> catalog_;
};

void TestIntentWeapons() {
  using namespace backend::features::intent;
  const WeaponUse field{.range = 384 * kCell, .aimed = true};
  const WeaponUse gun{.range = 9 * kCell, .damage = 45, .aimed = true};
  const WeaponUse aa{.range = 12 * kCell, .damage = 24, .aimed = true};
  AttackSlots support;
  CHECK(!support.Add(0, {.range = 18 * kCell, .damage = 10, .disabled = true, .aimed = true}));
  CHECK(!support.Add(1, field));
  CHECK(!support.mask && !support.range);
  CHECK(!support.Add(2, {.range = field.range, .damage = -20, .aimed = true}));
  CHECK(!support.Add(3, {.range = field.range, .damage = 1, .camera = true, .aimed = true}));
  CHECK(!support.Add(4, {.range = field.range, .damage = 1, .utility = true, .aimed = true}));
  CHECK(!support.Add(5, {.range = field.range, .damage = 1}));
  CHECK(!support.Add(6, {.damage = 1, .aimed = true}));
  CHECK(!support.mask && !support.range);
  CHECK(Eligible({true, true, false, false, support.range}));
  CHECK(Eligible({true, false, true, false, support.range}));

  for (int live : {0, 1, 17}) {
    const int other = live == 0 ? 1 : 0;
    AttackSlots mixed;
    CHECK(!mixed.Add(other, field));
    CHECK(mixed.Add(live, gun));
    CHECK(mixed.mixed && mixed.Attacks(live) && !mixed.Attacks(other));
    CHECK_EQ(mixed.range, gun.range);
    CHECK(!Eligible({true, false, false, false, mixed.range}));
    CHECK(!mixed.Attacks(-1) && !mixed.Attacks(32));
    AttackSlots upgraded;
    CHECK(upgraded.Add(live, aa));
    CHECK(!upgraded.Add(other, field));
    CHECK(upgraded.mixed && upgraded.Attacks(live) && !upgraded.Attacks(other));
    CHECK_EQ(upgraded.range, aa.range);
    CHECK(Eligible({true, false, false, false, upgraded.range}));
  }
  CHECK(Offensive({.range = 20 * kCell, .payload = true}));
  CHECK(Offensive({.range = 14 * kCell, .aimed = true, .hostile_effect = true}));
  CHECK(!Offensive({.range = 20 * kCell, .disabled = true, .payload = true}));
  CHECK(!Offensive({.range = 20 * kCell, .damage = -1, .aimed = true, .hostile_effect = true}));
  CHECK(!Offensive({.range = 20 * kCell, .camera = true, .payload = true}));
  CHECK(!Offensive({.range = 20 * kCell, .utility = true, .payload = true}));
  std::cout << "[OK] Intent weapons: passive fields, placeholders, repairs, mixed slots, "
               "AA, payloads, hostile effects and unarmed movement.\n";
}

void TestDynamicSiege() {
  using namespace backend::features::intent;
  // A new campaign type has no known name or ID. Its short-range slot
  // changes roles when a scenario overrides the projectile and area effect.
  SiegeSlot custom{.range = 7 * kCell + kCell / 2, .ground_attack = true};
  auto matches = [](SiegeSlot slot) {
    return SiegeSlotMatches(slot, false, false, false);
  };
  CHECK(!matches(custom));
  custom.indirect = true;
  CHECK(!matches(custom));
  custom.high_arc = true;
  custom.area = true;
  custom.walls = true;
  CHECK(matches(custom));
  auto aa = custom;
  aa.ground_attack = false;
  CHECK(!SiegeSlotMatches(aa, true, true, true));
  auto direct = custom;
  direct.indirect = false;
  CHECK(!matches(direct));
  direct.minimum = 3 * kCell;
  direct.salvo = true;
  CHECK(matches(direct));
  direct.minimum = kCell;
  CHECK(!matches(direct));
  auto stage = custom;
  stage.extra_stage = true;
  CHECK(!matches(stage));
  stage.minimum = 3 * kCell;
  CHECK(matches(stage));
  auto grenade = custom;
  grenade.high_arc = false;
  grenade.minimum = kCell;
  CHECK(!matches(grenade));
  grenade.destroys_walls = true;
  CHECK(matches(grenade));
  auto lob = SiegeSlot{.range = 10 * kCell, .ground_attack = true,
                       .indirect = true, .minimum = 3 * kCell, .area = true};
  CHECK(matches(lob));
  auto launcher = SiegeSlot{.range = 8 * kCell, .ground_attack = true,
                            .missile_spawn = true};
  CHECK(matches(launcher));
  const SiegeSlot plain{.range = 9 * kCell, .ground_attack = true};
  CHECK(!matches(plain));
  CHECK(SiegeSlotMatches(plain, true, false, false));
  CHECK(SiegeSlotMatches(plain, false, false, StructureFocused(315, 175, 105)));
  CHECK(!StructureFocused(300, 300, 300));
  CHECK(!StructureFocused(149, 0, 0));
  CHECK(!StructureFocused(250, 80, 200));
  CHECK(StructureFocused(251, 80, 200));
  CHECK(!SiegeSlotMatches({.range = 2 * kCell, .ground_attack = true},
                          false, false, true));
  CHECK(SiegeSlotMatches({.range = kLongRange + 1, .ground_attack = true},
                         false, true, false));
  CHECK(!SiegeSlotMatches({.range = kLongRange + 1}, false, true, false));
  CHECK(!matches({}));
  // Same values after a map change, with the special traits removed.
  custom.area = custom.walls = false;
  CHECK(!matches(custom));
  std::cout << "[OK] ID-free siege roles, map overrides, ground/air, "
               "deployment, contact exclusion and structure preference.\n";
}

void TestIntentLines(bool save) {
  using namespace backend::features::intent;
  for (unsigned mask = 0; mask < 16; ++mask) {
    for (int range : {0, 2559, 2560, 2561, 3840}) {
      const Traits t{bool(mask & 1), bool(mask & 2), bool(mask & 4),
                     bool(mask & 8), range};
      CHECK_EQ(Eligible(t), bool(mask & 1) && ((mask & 14) != 0 || range > 2560));
    }
  }
  TestIntentWeapons();
  TestDynamicSiege();
  std::vector<Line> lines;
  constexpr Point origin{12, 20}, target{70, 20}, dest{12, 51};
  Append(lines, origin, nullptr, &origin);
  Append(lines, origin, nullptr, nullptr);
  CHECK(lines.empty());
  Append(lines, origin, &target, &dest);
  CHECK_EQ(lines.size(), 2u);
  CHECK(lines[0].kind == Kind::Move && lines[1].kind == Kind::Attack);
  Append(lines, target, &dest, &dest);
  CHECK_EQ(lines.size(), 3u);
  CHECK(lines.back().kind == Kind::Both);
  lines.push_back({{-500, 35}, {600, 35}, Kind::Attack});
  lines.push_back({{-10, -30}, {1000, -30}, Kind::Move});
  for (bool rgb565 : {false, true}) {
    constexpr int stride = 113, height = 74;
    constexpr View view{9, 7, 84, 58};
    constexpr uint16_t empty = 0x7FFF;
    std::vector<uint16_t> pixels(stride * height, empty);
    Paint(pixels, stride, view, {0, 0}, rgb565, lines);
    const auto at = [&](int x, int y) {
      return pixels[(view.y + y) * stride + x + view.x];
    };
    CHECK_NE(at(0, 35), empty);
    CHECK_EQ(at(0, 35), at(83, 35));
    CHECK_NE(at(15, 20), at(12, 22));
    CHECK_EQ(at(12, 30), empty);
    const Marker markers[] = {{30, 33}, {3, 10}, {2000, 1000}};
    Paint(pixels, stride, view, {5, 2}, rgb565, {}, markers);
    CHECK_NE(at(25, 19), empty);
    CHECK_NE(at(49, 31), empty);
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < stride; ++x)
        if (x < view.x || x >= view.x + view.width || y < view.y ||
            y >= view.y + view.height)
          CHECK_EQ(pixels[y * stride + x], empty);
    const auto before = pixels;
    Paint(pixels, stride, {-1, 0, 40, 60}, {}, rgb565, lines);
    Paint(std::span(pixels).first(20), stride, view, {}, rgb565, lines);
    CHECK(pixels == before);
    std::ranges::fill(pixels, empty);
    Paint(pixels, stride, view, {0, 5}, rgb565, lines);
    CHECK_NE(at(44, 30), empty);
    CHECK_EQ(at(44, 35), empty);
  }
  if (save) {
    constexpr int w = 740, h = 524;
    std::vector<uint16_t> pixels(w * h, 0x10E4);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x)
        if ((x + y * 2) % 64 == 0 || (x - y * 2) % 64 == 0)
          pixels[y * w + x] = 0x1946;
    const Line sample[] = {
        {{90, 85}, {511, 191}, Kind::Attack},
        {{90, 85}, {317, 246}, Kind::Move},
        {{651, 401}, {341, 341}, Kind::Move},
        {{611, 72}, {511, 191}, Kind::Attack},
        {{90, 409}, {220, 280}, Kind::Both},
    };
    Paint(pixels, w, {0, 0, w, h}, {}, true, sample);
    std::ofstream out("intent.rgb565", std::ios::binary);
    out.write(reinterpret_cast<const char*>(pixels.data()), pixels.size() * 2);
    CHECK(out.good());
  }
  std::cout << "[OK] Intent filters, targets, overlap, clipping, camera and RGB565/555.\n";
}

void TestCoastBend(bool save) {
  namespace coast = backend::features::coast;
  namespace paint = backend::features::intent;
  struct Bend final : coast::Board {
    int Edge(int y) const {
      constexpr int edge[]{10, 11, 12, 12, 12, 11, 10, 11, 12, 13, 14, 15, 15, 16};
      return edge[std::clamp(y - 5, 0, 13)];
    }
    coast::Tile Read(coast::Cell p) const override {
      using enum coast::Surface;
      const int inland = p.x - Edge(p.y);
      return {inland < -1 ? Water : inland == -1 ? Beach : Land, 0, false, true};
    }
    coast::Rank FrontRank(int i) const override {
      return i % 3 == 0 ? coast::Rank::Vehicle : coast::Rank::Infantry;
    }
    bool CanPark(int, coast::Cell p) const override { return p.x >= Edge(p.y); }
  } map;
  const std::vector<coast::Cell> units(32, {20, 12});
  const auto plan = coast::Arrange(map, units, {10, 5}, coast::Cell{16, 18});
  const auto front = std::ranges::count(plan.orders, 1, &coast::Order::row);
  const auto firstRow = std::span(plan.orders).first(static_cast<size_t>(front));
  CHECK(std::ranges::contains(firstRow, coast::Cell{10, 11}, &coast::Order::to));
  CHECK(std::ranges::contains(firstRow, coast::Cell{11, 11}, &coast::Order::to));
  for (int y = 5; y <= 18; ++y) {
    CHECK(std::ranges::contains(firstRow, coast::Cell{map.Edge(y), y}, &coast::Order::to));
  }
  for (int i = 1; i < front; ++i) {
    // A projecting cell can be a leaf off the connected front. The
    // previous cell in the deduplicated list need not be its neighbor.
    CHECK(std::ranges::any_of(firstRow.first(i), [&](const auto& order) {
      const auto d = firstRow[i].to - order.to;
      return std::abs(d.x) + std::abs(d.y) == 1;
    }));
  }
  std::cout << "[OK] Bend: seaward tip (10,11) and inside gap (11,11), "
            << front << " front positions.\n";
  if (!save) return;
  constexpr int w = 740, h = 524;
  std::vector<uint16_t> pixels(w * h);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const int u = 60 * 13 + x - 370 + 2 * (y - 260) + 30;
      const int v = 60 * 11 - x + 370 + 2 * (y - 260) + 30;
      const int depth = u / 60 - map.Edge(v / 60);
      const uint16_t color = depth < -2 ? 0x118B : depth == -2 ? 0x1A6D :
                             depth == -1 ? 0xABED : 0x834B;
      pixels[y * w + x] = u % 60 < 2 || v % 60 < 2 ? color + 0x0841 : color;
    }
  }
  std::vector<paint::Marker> markers;
  for (const auto& order : plan.orders) {
    if (order.row != 1) continue;
    const auto p = order.to - coast::Cell{13, 11};
    markers.push_back({370 + 30 * (p.x - p.y), 260 + 15 * (p.x + p.y)});
  }
  paint::Paint(pixels, w, {0, 0, w, h}, {}, true, {}, markers);
  std::ofstream out("coast-bend.rgb565", std::ios::binary);
  out.write(reinterpret_cast<const char*>(pixels.data()), pixels.size() * 2);
  CHECK(out.good());
}

void TestCoastPreview(bool save) {
  TestCoastBend(save);
  namespace coast = backend::features::coast;
  namespace paint = backend::features::intent;
  struct DemoBeach final : coast::Board {
    coast::Tile Read(coast::Cell p) const override {
      using enum coast::Surface;
      if (p.x < 5 || p.x > 16) return {};
      return {p.y < 8 ? Water : p.y == 8 ? Beach : Land, 0, false, true};
    }
    bool CanPark(int, coast::Cell p) const override {
      return p.x != 11 || p.y != 9;  // Occupied before issuing the order.
    }
  } terrain;
  const std::vector<coast::Cell> units(16, {10, 14});
  const auto plan = coast::Arrange(terrain, units, {5, 8}, coast::Cell{16, 8});
  CHECK_EQ(std::ranges::count(plan.orders, 1, &coast::Order::row), 11);
  CHECK_EQ(std::ranges::count(plan.orders, 2, &coast::Order::row), 5);
  if (!save) return;
  constexpr int w = 740, h = 524;
  std::vector<uint16_t> pixels(w * h);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const int inland = 2 * (y - 250) - (x - 370);
      const bool line = (inland + 2430) % 60 < 2 ||
                        (inland + 2 * (x - 370) + 2430) % 60 < 2;
      const uint16_t base = inland < -90 ? 0x126D : inland < -30 ? 0xA46D : 0x3308;
      pixels[y * w + x] = line ? base + 0x0841 : base;
    }
  }
  std::vector<paint::Marker> markers;
  for (const auto& order : plan.orders) {
    const auto p = order.to - coast::Cell{10, 9};
    markers.push_back({370 + 30 * (p.x - p.y), 250 + 15 * (p.x + p.y)});
  }
  paint::Paint(pixels, w, {0, 0, w, h}, {}, true, {}, markers);
  std::ofstream out("coast.rgb565", std::ios::binary);
  out.write(reinterpret_cast<const char*>(pixels.data()), pixels.size() * 2);
  CHECK(out.good());
}

void TestSquarePreview(bool save) {
  using namespace backend::features;
  struct Field final : coast::Board {
    coast::Tile Read(coast::Cell) const override { return {}; }
    bool CanPark(int, coast::Cell p) const override { return p != coast::Cell{51, 49}; }
  } board;
  constexpr int w = 740, h = 524;
  std::vector<intent::Marker> markers;
  int col = 0;
  for (const int count : {6, 13, 24}) {
    const coast::Cell center{50, 50};
    const auto plan = square::Arrange(board, std::vector<coast::Cell>(count, {35, 32}), center);
    CHECK_EQ(plan.side, col + 3);
    CHECK_EQ(std::ssize(plan.orders), count);
    for (const auto& s : plan.slots) {
      const auto p = s.at - center;
      constexpr int centers[] = {92, 309, 587};
      markers.push_back({centers[col] + 30 * (p.x - p.y),
          (col == 1 ? 245 : 260) + 15 * (p.x + p.y),
          s.unit >= 0 ? intent::Mark::Assigned :
          s.available ? intent::Mark::Open : intent::Mark::Blocked, s.at == center});
    }
    ++col;
  }
  for (bool rgb565 : {true, false}) {
    std::vector<uint16_t> pixels(w * h, 0x1105);
    intent::Paint(pixels, w, {0, 0, w, h}, {}, rgb565, {}, markers);
    for (const auto& m : markers) {
      const auto edge = pixels[m.y * w + m.x + 24];
      if (m.state == intent::Mark::Assigned) CHECK_EQ(edge, rgb565 ? 0x5FEF : 0x2FEF);
      if (m.state == intent::Mark::Blocked) CHECK_EQ(edge, rgb565 ? 0xFAC9 : 0x7D69);
      if (m.state == intent::Mark::Open) CHECK_EQ(edge, rgb565 ? 0x3F7C : 0x1FBC);
      if (m.anchor) CHECK_NE(pixels[m.y * w + m.x], 0x1105);
    }
    if (save && rgb565) {
      std::ofstream out("square.rgb565", std::ios::binary);
      out.write(reinterpret_cast<const char*>(pixels.data()), pixels.size() * 2);
      CHECK(out.good());
    }
  }
}

void TestCrates(bool save) {
  using namespace backend::features;
  using crate::Kind;
  using crate::Decode;
  using crate::GetLabel;
  constexpr Kind fixed[] = {
    Kind::Money, Kind::Unit, Kind::Heal, Kind::Cloak, Kind::Danger,
    Kind::Danger, Kind::Money, Kind::Darkness, Kind::Reveal, Kind::Armor,
    Kind::Speed, Kind::Firepower, Kind::Other, Kind::Shield, Kind::Veteran,
    Kind::Danger, Kind::Danger, Kind::Other, Kind::Other};
  for (unsigned i = 0; i < 256; ++i) {
    const auto k = i < std::size(fixed) ? fixed[i] : Kind::Random;
    CHECK(Decode(i) == k);
    CHECK(GetLabel(k).crate && !GetLabel(k).countdown && !GetLabel(k).compact);
    CHECK(&GetLabel(k) == &GetLabel(Decode(i)));
  }

  struct Slot { struct { int X, Y; } Location; };
  std::array<Slot, 256> slots{};
  slots[0] = {{-1, 2}};
  slots[1] = {{512, 5}};
  slots[2] = {{4, 5}};
  slots[3] = {{4, 5}};
  slots.back() = {{511, 511}};
  std::vector<int> overlays(512*512, -1);
  overlays[5*512+4] = 11;
  overlays[7000] = 14;
  overlays.back() = 255;
  crate::Locations cells;
  int reads = 0;
  auto sample = [&] {
    reads = 0;
    return cells.Sample(slots, static_cast<int>(overlays.size()), [&](int key) {
      CHECK(key >= 0 && key < std::ssize(overlays));
      ++reads;
      return overlays[key] >= 0;
    });
  };
  auto first = sample();
  CHECK_EQ(first.size(), 2u);
  CHECK_EQ(first.front(), 5*512+4);
  CHECK_EQ(first.back(), 512*512-1);
  CHECK_LT(reads, 4110);
  auto second = sample();
  CHECK_EQ(second.size(), 3u);
  CHECK_EQ(second[1], 7000);
  overlays[5*512+4] = -1;  // picked up while the old slot is still present
  CHECK_EQ(sample().size(), 2u);
  overlays[7000] = -1;
  overlays.back() = -1;
  CHECK(sample().empty());
  for (int i = 0; i < 64; ++i) sample();
  CHECK_LT(reads, 10);
  slots[4] = {{3, 3}};
  overlays[1539] = 0;
  CHECK_EQ(sample().size(), 1u);
  slots = {};
  cells.Clear();
  overlays[1539] = -1;
  overlays[5] = 10;
  const auto fresh = sample();
  CHECK_EQ(fresh.size(), 1u);
  CHECK_EQ(fresh.front(), 5);

  constexpr int w = 512, h = 170;
  std::vector<disguise::Badge> labels;
  for (int i = 0; i < int(Kind::Count); ++i)
    labels.push_back({40 + (i%7)*72, 62 + (i/7)*78, &GetLabel(static_cast<Kind>(i))});
  for (bool rgb565 : {true, false}) {
    std::vector<uint16_t> pixels(w*h, 0x1105);
    const auto paint = [&](intent::Point camera) {
      intent::Paint(pixels, w, {0,0,w,h}, camera, rgb565, {}, {}, {}, {}, labels);
    };
    paint({});
    for (auto& item : labels) {
      const auto accent = item.label->accent;
      const auto ink = rgb565 ? accent : uint16_t(((accent & 0xFFC0) >> 1) | (accent & 31));
      CHECK_EQ(pixels[(item.y-40)*w+item.x-12], ink);
      CHECK_EQ(pixels[item.y*w+item.x], 0x1105);
    }
    if (save && rgb565) {
      std::ofstream out("crate-labels.rgb565",std::ios::binary);
      out.write(reinterpret_cast<const char*>(pixels.data()),pixels.size()*2);
      CHECK(out.good());
    }
    std::ranges::fill(pixels, 0x1105);
    paint({1000,1000});
    CHECK(std::ranges::all_of(pixels, [](auto p){return p == 0x1105;}));
  }
  std::cout << "[OK] Crates: 256 values, fixed and random, preplaced, duplicate, pickup, map change, RGB565/555.\n";
}

void TestOre(bool save) {
  using namespace backend::features;
  using namespace ore;
  const auto normal = Price(750, {1, 750}, 1., 0, .25);
  CHECK(normal && normal->tile == 750 && normal->patch == 750 && !normal->bonus);
  const auto custom = Price(75, {4, 900}, 1.2, 2, .25);
  CHECK(custom && custom->tile == 135 && custom->patch == 1620 && custom->bonus == .5);
  CHECK(custom->tile_base == 90 && custom->patch_base == 1080);
  CHECK(!Price(0, {}, 1., 0, .25));
  CHECK(!Price(1, {}, 1., -1, .25));
  CHECK(!Price(1, {}, 1e100, 1, .25));
  CHECK(!Price(1, {}, 1., 1, NAN));
  const auto rounded = Price(75, {2, 150}, 1., 1, .25);
  CHECK(rounded && rounded->patch == 188 && rounded->patch - rounded->patch_base == 38);
  const auto fractional = Price(75, {1, 75}, 1.1, 1, .25);
  CHECK(fractional && fractional->tile_base == 83 && fractional->tile == 103);

  Survey survey;
  const Cell start{10, 10};
  auto read = [&](Cell p) {
    if (p == start) return 50;
    if (p == Cell{11, 11}) return 75;
    if (p == Cell{11, 12}) return 525;
    if (p == Cell{13, 12}) return 750;
    return 0;
  };
  survey.Start(start, read(start));
  survey.Step(read, 1);
  CHECK(!survey.Ready() && !survey.Total().cells);
  survey.Step(read);
  CHECK(survey.Ready() && survey.Contains({11, 12}) && !survey.Contains({13, 12}));
  CHECK_EQ(survey.Total().cells, 3);
  CHECK_EQ(survey.Total().value, 650);
  survey.Start(start, read(start));
  survey.Step([&](Cell p) { return p == Cell{11, 11} ? 0 : read(p); });
  CHECK_EQ(survey.Total().value, 50);  // Mined out or shrouded link.
  survey.Start({511, 1}, 50);
  survey.Step([](Cell p) { return p == Cell{0, 2} ? 75 : 0; });
  CHECK_EQ(survey.Total().cells, 1);
  survey.Start({0, 0}, 50);
  const auto dense = [](Cell p) { return p.x < 64 && p.y < 64 ? 50 : 0; };
  for (int pass = 0; pass < 4; ++pass) {
    CHECK(!survey.Ready());
    survey.Step(dense);
  }
  CHECK_EQ(survey.Total().value, 4096 * 50);
  survey.Refresh({1, 1}, 50);
  survey.Step(dense);
  CHECK(!survey.Ready() && survey.Total().cells == 4096);
  survey.Step([](Cell) { return 0; }, 4096);
  CHECK(survey.Ready() && survey.Total().cells < 4096);
  survey.Refresh({127, 127}, 50);
  CHECK(!survey.Total().cells);
  survey.Clear();
  CHECK(!survey.Ready() && !survey.Contains({0, 0}));
  CHECK_EQ(Place(20, 20, 640, kWidth), 40);
  CHECK_LT(Place(659, 20, 640, kWidth) + kWidth, 659);
  CHECK_EQ(Place(5, 0, kHeight, kHeight), 0);
  const auto price = Price(600, {24, 13600}, 1., 1, .25);
  CHECK(price && price->tile == 750 && price->patch == 17000);
  CHECK(price->tile_base == 600 && price->tile - price->tile_base == 150);
  CHECK(price->patch_base == 13600 && price->patch - price->patch_base == 3400);
  const OverlayFrame compact{.ore_tip = Price(600, {24, 13600}, 1., 0, .25)};
  const auto plain = OverlayCanvas::Rasterize(compact);
  CHECK_EQ(plain.size(), kCompactWidth * kCompactHeight);
  CHECK(plain != OverlayCanvas::Rasterize(compact, 0x7C00, 0x03E0, 31));
  const OverlayFrame frame{.ore_tip = price};
  const auto pixels = OverlayCanvas::Rasterize(frame);
  CHECK_EQ(pixels.size(), kWidth * kHeight);
  CHECK(pixels != OverlayCanvas::Rasterize(frame, 0x7C00, 0x03E0, 31));
  if (save) {
    std::ofstream no_bonus("ore-plain.rgb565", std::ios::binary);
    no_bonus.write(reinterpret_cast<const char*>(plain.data()), plain.size() * 2);
    CHECK(no_bonus.good());
    std::ofstream file("ore-tip.rgb565", std::ios::binary);
    file.write(reinterpret_cast<const char*>(pixels.data()), pixels.size() * 2);
    CHECK(file.good());
  }
  std::cout << "[OK] Hover ore, mixed veins, gaps, survey budget, live bonuses and 565/555 tip.\n";
}

void TestBallistics(bool save) {
  using namespace backend::features;
  using namespace arc;
  CHECK(Supported(true, false, 0, false, false, false));
  CHECK(!Supported(false, false, 0, false, false, false));
  CHECK(!Supported(true, true, 0, false, false, false));
  CHECK(!Supported(true, false, 2, false, false, false));
  CHECK(!Supported(true, false, 0, false, true, false));
  constexpr int start = 10*cell + 128;
  const Gun gun{{start,start,0},{start,start,300},5*cell,14*cell,6,true};
  CHECK(!Launch(gun,{start+4*cell,start,0}));
  CHECK(!Launch(gun,{start+15*cell,start,0}));
  CHECK(Launch(gun,{start+14*cell,start,0}));
  CHECK(Launch(gun,{start+5*cell,start,0}));
  auto turret = gun;
  turret.barrel = 170;
  const Coord east{start+10*cell,start,0}, north{start,start-10*cell,0};
  CHECK((Origin(turret,east) == Coord{start+170,start,300}));
  CHECK((Origin(turret,north) == Coord{start,start-170,300}));
  auto aligned = gun;
  aligned.muzzle.x += 170;
  CHECK_EQ(Launch(turret,east)->x, Launch(aligned,east)->x);
  CHECK(!Supported(true, false, 0, true, false, false));
  CHECK(!Supported(true, false, 0, false, false, true));
  auto flat = [](Coord) { return std::optional{Ground{0}}; };
  auto deck = [](Coord) { return std::optional{Ground{0,416}}; };
  auto missing = [](Coord) -> std::optional<Ground> { return {}; };
  CHECK(!Predict(gun.muzzle, {0,0,0}, 6, missing));
  CHECK(!Predict(gun.muzzle, {0,0,0}, 0, flat));
  CHECK(!Predict(gun.muzzle, {std::numeric_limits<double>::quiet_NaN(),0,0}, 6, flat));
  CHECK(!Predict({5,5,12}, {-40,0,1}, 6, flat));
  auto bridge = Predict({500,500,420}, {1,0,-8}, 6, deck);
  CHECK(bridge && bridge->at.z == 416 && bridge->frames == 1);
  auto under = Predict({500,500,200}, {1,0,-8}, 6, deck);
  CHECK(under && under->at.z == 0);
  const auto descent = Predict({500,500,20}, {10,0,0}, 6, flat);
  CHECK(descent && descent->at.x == 530 && descent->frames == 3);
  const auto low = Launch(Gun{gun.center,gun.muzzle,0,gun.range,6,false},
                          {start+10*cell,start,0});
  const auto high = Launch(gun,{start+10*cell,start,0});
  CHECK(low && high && high->z > low->z);

  // Two plateaus at the same horizontal distance require opposite corrections.
  std::vector<Mark> marks;
  for (int h : {416,832}) {
    auto terrain = [h](Coord p) {
      return std::optional{Ground{p.x < 15*cell ? 0 : h}};
    };
    auto pick = [&](int x, int y) -> std::optional<Coord> {
      Coord p{x*cell+128,y*cell+128,0};
      p.z = terrain(p)->floor;
      return p;
    };
    const Coord goal = *pick(20,10);
    const auto launch = Launch(gun, goal);
    CHECK(launch);
    const int y = h == 416 ? 185 : 395;
    auto project = [=](Coord p, Symbol symbol, int r = 0, bool spread = false) {
      return Mark{50 + int((p.x-start)*42./cell), y - int((p.z-h)*0.14), symbol, r, spread};
    };
    auto hit = Predict(gun.muzzle, *launch, gun.gravity, terrain,
                       [&](Coord p) { marks.push_back(project(p, Symbol::Path)); });
    CHECK(hit && hit->at.z == h);
    const double miss = Error(hit->at,goal);
    CHECK(miss > 128*128);
    const Gun guns[] = {gun,gun};
    const auto aim = Recommend(guns,goal,2*miss,terrain,pick);
    CHECK_EQ(aim.x, goal.x + (h == 416 ? -cell : cell));
    CHECK_EQ(aim.y, goal.y);
    const auto corrected = Launch(gun,aim);
    CHECK(corrected);
    const auto result = Predict(gun.muzzle,*corrected,gun.gravity,terrain);
    CHECK(result && Error(result->at,goal) < miss && Error(result->at,goal) < 128*128);
    CHECK(Recommend(guns,goal,0,terrain,pick) == goal);
    CHECK(Recommend(guns,goal,2*miss,terrain,pick,[](Coord) { return false; }) == goal);
    std::vector<Gun> battery(64, gun);
    CHECK(Recommend(battery,goal,battery.size()*miss,terrain,pick) == aim);
    const Gun restricted[] = {gun, Gun{gun.center,gun.muzzle,10*cell,10*cell,6,true}};
    CHECK(Recommend(restricted,goal,2*miss,terrain,pick) == goal);
    // Resume from a measured in-flight state, without the original target.
    auto p = gun.muzzle;
    auto v = *launch;
    for (int n=0; n<6; ++n) {
      v.z -= gun.gravity;
      p = {int(p.x+v.x), int(p.y+v.y), int(p.z+v.z)};
    }
    auto tracked = Predict(p,v,gun.gravity,terrain);
    CHECK(tracked && tracked->at == hit->at && tracked->frames+6 == hit->frames);
    marks.push_back(project(goal,Symbol::Target));
    marks.push_back(project(hit->at,Symbol::Estimate,30,true));
    marks.push_back(project(aim,Symbol::Aim));
    std::cout << "[OK] plateau=" << h << " original error=" << std::sqrt(miss)/cell
              << " corrected=" << std::sqrt(Error(result->at,goal))/cell << " cells\n";
  }
  marks.push_back({115,480,Symbol::Friendly,36});
  marks.push_back({290,480,Symbol::Enemy,36});
  marks.push_back({465,480,Symbol::Other,36,true});
  constexpr int w=600,h=540;
  for (bool rgb565 : {true,false}) {
    constexpr uint16_t empty=0x1105;
    std::vector<uint16_t> pixels(w*h,empty);
    intent::Paint(pixels,w,{0,0,w,h},{},rgb565,{}, {}, {}, {}, {},marks);
    CHECK_NE(pixels[480*w+290],pixels[480*w+115]);
    CHECK_EQ(pixels[480*w+290],rgb565 ? 0xFAC9 : 0x7D69);
    CHECK_NE(pixels[185*w+470+6],empty);
    CHECK_NE(pixels[185*w+428+29],empty);
    if (save && rgb565) {
      std::ofstream file("ballistics.rgb565",std::ios::binary);
      file.write(reinterpret_cast<const char*>(pixels.data()),pixels.size()*2);
      CHECK(file.good());
    }
    std::fill(pixels.begin(),pixels.end(),empty);
    intent::Paint(pixels,w,{5,4,110,90},{285,480},rgb565,{}, {}, {}, {}, {},marks);
    CHECK_NE(pixels[4*w+10],empty);
    for (int y=0;y<h;++y)
      for (int x=0;x<w;++x)
        if (x<5 || x>=115 || y<4 || y>=94) CHECK_EQ(pixels[y*w+x],empty);
  }
  std::cout << "[OK] Arcing, group aim, continued flight, bridge, bounds and RGB565/555.\n";
}

void TestThreatAlerts(bool save) {
  using namespace backend::features;
  using namespace intent;
  using disguise::Role;
  CHECK(Raid(true, false, false, false, true, false) == Role::Demolition);
  CHECK(Raid(true, false, false, false, false, true) == Role::Parasite);
  CHECK(Raid(true, false, true, false, false, true) == Role::None);
  CHECK(Raid(true, false, true, true, false, false) == Role::Landing);
  CHECK(Raid(false, false, false, false, true, false) == Role::None);
  const decoy::Definition fakes[] = {
    {"PCV"}, {"XPCV", "PCV"}, {"LIBRA"}, {"LIBRC", "LIBRA"},
    {"CUSTOM"}, {"D_TEST", {}, "custom"}, {"disabled", "LIBRA", ""}};
  const std::vector<size_t> selected{1, 3, 5};
  CHECK(decoy::FindTypes(fakes) == selected);
  for (int bits = 0; bits < 64; ++bits) {
    const decoy::Defense d{bool(bits & 1), bool(bits & 2), bool(bits & 4),
                           bool(bits & 8), bool(bits & 16), bool(bits & 32)};
    CHECK(decoy::Pillbox(d) == (bits == (1 | 2 | 4 | 32)));
  }
  const auto& pillbox = disguise::GetLabel(Role::Pillbox);
  CHECK(!pillbox.compact && pillbox.pixels != disguise::GetLabel(Role::Trap).pixels);
  decoy::Hazard trap{true,true,false,false,true,false,true,false,1,896};
  CHECK(decoy::Trap(trap));
  trap.defense = false;
  CHECK(!decoy::Trap(trap));
  trap.sensor = true;
  CHECK(decoy::Trap(trap));
  trap.selectable = true;
  CHECK(!decoy::Trap(trap));
  trap.selectable = false;
  trap.damage = 0;
  CHECK(!decoy::Trap(trap));
  trap.damage = 1;
  trap.area = false;
  CHECK(!decoy::Trap(trap));

  struct Step { int Action, Argument; };
  const auto wp = [](std::initializer_list<Step> steps) {
    return LandingWaypoint(std::span<const Step>(steps.begin(), steps.size()));
  };
  const auto verify = [&](std::initializer_list<Step> route, int expected) {
    CHECK_EQ(wp(route), expected);
  };
  verify({{3,219},{8,0},{16,224}}, 219);
  verify({{3,149},{3,150},{3,151},{8,2}}, 151);
  verify({{8,0}}, -1);
  verify({{3,54},{31,0}}, -1);
  verify({{3,10},{6,1},{8,0}}, -1);
  verify({{3,702},{8,0}}, -1);
  for (int rate : {15,30,45,60,120}) {
    CHECK_EQ(LandingSeconds(100,100,rate*30+1,rate),0);
    CHECK_EQ(LandingSeconds(101,100,rate*30+1,rate),30);
    CHECK_EQ(LandingSeconds(100+rate*30,100,rate*30+1,rate),1);
    CHECK_EQ(LandingSeconds(101+rate*30,100,rate*30+1,rate),0);
    CHECK_EQ(LandingSeconds(102+rate*30,100,rate*30+1,rate),0);
    CHECK_EQ(LandingSeconds(100,-1,10,rate),0);
    CHECK_EQ(LandingSeconds(99,100,10,rate),0);
  }
  CHECK_EQ(LandingSeconds(100,100,10,0),0);
  CHECK(&disguise::LandingLabel(30) == &disguise::LandingLabel(30));
  CHECK(disguise::LandingLabel(30).pixels != disguise::LandingLabel(3).pixels);
  const disguise::Badge sample[] = {
    {80,101,&disguise::GetLabel(Role::Demolition)},
    {210,101,&disguise::GetLabel(Role::Parasite)},
    {340,101,&disguise::GetLabel(Role::Tunnel)},
    {470,101,&disguise::GetLabel(Role::Landing)},
    {548,101,&pillbox},
    {80,221,&disguise::LandingLabel(30)},
    {210,221,&disguise::LandingLabel(9)},
    {470,201,&disguise::GetLabel(Role::Trap)},
    {500,216,&disguise::GetLabel(Role::Trap)},
    {470,231,&disguise::GetLabel(Role::Trap)},
    {950,143,&disguise::LandingLabel(16)}};
  const Point decoys[] = {{340,192}};
  const Line lines[] = {{{80,101},{136,140},Kind::Attack},
                        {{340,101},{395,144},Kind::Move}};
  constexpr int w = 600, h = 266;
  for (bool rgb565 : {true, false}) {
    std::vector<uint16_t> pixels(w*h, 0x1105);
    Paint(pixels,w,{0,0,w,h},{},rgb565,lines,{},decoys,{},sample);
    CHECK_NE(pixels[99*w+557],0x1105);
    CHECK_NE(pixels[201*w+467],0x1105);
    CHECK_NE(pixels[143*w+593],0x1105);
    CHECK_NE(pixels[159*w+61],0x1105);
    if (save && rgb565) {
      std::ofstream out("raid-alerts.rgb565",std::ios::binary);
      out.write(reinterpret_cast<const char*>(pixels.data()),pixels.size()*2);
      CHECK(out.good());
    }
  }
  std::cout << "[OK] Mobile decoys, traps, raids, unload routes, timer window and edge warnings.\n";
}

void TestDisguiseAlerts(bool save) {
  using namespace backend::features;
  using namespace intent;
  using disguise::Badge;
  using disguise::Role;
  for (int bits = 0; bits < 128; ++bits) {
    const disguise::Traits t{bool(bits & 1), bool(bits & 2), bool(bits & 4),
      bool(bits & 8), bool(bits & 16), bool(bits & 32), bool(bits & 64)};
    const bool visible = (bits & 25) == 9 && (bits & 96) != 32;
    const auto expected = !visible ? Role::None : (bits & 2) ? Role::Spy :
                          (bits & 4) ? Role::Other : Role::None;
    CHECK(disguise::Classify(t) == expected);
  }
  const auto& spy = disguise::GetLabel(Role::Spy);
  const auto& other = disguise::GetLabel(Role::Other);
  CHECK(&spy == &disguise::GetLabel(Role::Spy));
  CHECK_NE(spy.accent, other.accent);
  for (const auto* label : {&spy, &other}) {
    CHECK_GT(std::ranges::count(label->pixels, label->accent), 300);
    const auto dark = std::ranges::count_if(label->pixels,
        [](auto c){return (c >> 11) < 7;});
    CHECK_GT(dark, 400);
  }
  constexpr View v{8,6,228,164};
  constexpr Point camera{1000,500};
  constexpr int stride=252, height=180;
  const Badge alerts[] = {{1080,600,&spy}, {1160,600,&other}};
  for (bool rgb565 : {true,false}) {
    std::vector<uint16_t> pixels(stride*height);
    const auto at = [&](int x,int y){return pixels[(y+v.y)*stride+x+v.x];};
    const auto color = [rgb565](uint16_t value) {
      return rgb565 ? value : uint16_t(((value & 0xFFC0) >> 1) | (value & 31));
    };
    auto render = [&](std::span<const Badge> list, Point origin) {
      Paint(pixels,stride,v,origin,rgb565,{},{},{},{},list);
    };
    render(alerts,camera);
    CHECK_EQ(at(61,36),color(spy.accent));
    CHECK_EQ(at(141,36),color(other.accent));
    CHECK_EQ(at(80,69),color(spy.accent));
    CHECK_EQ(at(70,98),color(spy.accent));
    CHECK_EQ(at(90,98),color(spy.accent));
    CHECK_EQ(at(80,90),0);  // native uniform untouched
    const auto original=pixels;
    render(alerts,camera);
    CHECK(original==pixels);
    std::ranges::fill(pixels,0);
    render(alerts,{1008,505});
    CHECK_EQ(at(53,31),color(spy.accent));
    CHECK_EQ(at(80,69),0);

    std::ranges::fill(pixels,0);
    const Badge pair[]={{1080,600,&spy},{1090,602,&other}};
    render(pair,camera);
    CHECK_EQ(at(61,36),color(spy.accent));
    CHECK_EQ(at(124,38),color(other.accent));  // moved right of first badge
    std::ranges::fill(pixels,0);
    const Badge outside[]={{999,560,&spy},{1228,560,&spy},{1040,499,&spy},
                           {1040,664,&other},{1100,580,nullptr}};
    render(outside,camera);
    Paint(std::span(pixels).first(16),stride,v,camera,rgb565,{},{},{},{},alerts);
    CHECK(std::ranges::all_of(pixels,[](auto p){return p==0;}));
    const Badge edges[]={{1000,500,&spy},{1227,663,&other}};
    render(edges,camera);
    CHECK_EQ(at(5,18),color(spy.accent));
    CHECK_EQ(at(185,99),color(other.accent));
    for (int y=0; y<height; ++y)
      for (int x=0; x<stride; ++x)
        if (x<v.x || x>=v.x+v.width || y<v.y || y>=v.y+v.height)
          CHECK_EQ(pixels[y*stride+x],0);
  }
  if (save) {
    // Original stand-ins on contrasting terrain. No game assets are needed.
    constexpr int w=464,h=420;
    std::vector<uint16_t> pixels(w*h);
    auto rgb=[](int r,int g,int b) {
      return uint16_t(((r>>3)<<11)|((g>>2)<<5)|(b>>3));
    };
    const int terrain[][3]={{76,111,54},{197,156,97},{58,69,84}};
    for (int y=0;y<h;++y)
      for (int x=0;x<w;++x) {
        const auto& c=terrain[y/140];
        int n=(x*13+y*31+((y*x*73)^(x+27*y)))%13-6;
        if ((x+2*y)%60==0 || (x-2*y)%60==0) n-=10;
        pixels[y*w+x]=rgb(c[0]+n,c[1]+n,c[2]+n);
      }
    auto soldier=[&](int x,int y) {
      for (int j=-23;j<=2;++j)
        for (int i=-9;i<=9;++i) {
          auto& p=pixels[(y+j)*w+x+i];
          if (i*i + j*j*8 < 77) p=0x2124;
          if (j>=-9 && j<=0 && std::abs(i)>=1 && std::abs(i)<=3)
            p=0x18E4;
          if (j>=-17 && j<-7 && std::abs(i)<6)
            p=std::abs(i)>=4?0x1986:i>0?0x23B2:0x4519;
          if (i*i+(j+19)*(j+19)<=16)
            p=j>=-18?0xEF18:i<=1?0x5374:0x1105;
        }
    };
    std::vector<Badge> sample;
    for (int y : {99,239}) {
      for (int x : {50,107,158,198,271,337,391,427}) soldier(x,y);
      sample.push_back({107,y,&spy});
      sample.push_back({337,y,&other});
    }
    for (int x : {58,103,168,218,247,294,340,386}) soldier(x,378);
    sample.push_back({218,378,&spy});
    sample.push_back({247,378,&other});
    const Bar critical[] = {{{107,216},Gauge::Critical}};
    Paint(pixels,w,{0,0,w,h},{},true,{},{},{},critical,sample);
    std::ofstream out("disguise-alerts.rgb565",std::ios::binary);
    out.write(reinterpret_cast<const char*>(pixels.data()),pixels.size()*2);
    CHECK(out.good());
  }
  std::cout << "[OK] Disguised infantry: 128 cases, cached labels, crowd, camera, edges, RGB565/555.\n";
}

void TestFakeBuildings(bool save) {
  using namespace backend::features;
  using namespace intent;
  const decoy::Definition buildings[] = {
      {"YACNST"}, {"YATECH"}, {"YAPPET"},
      {"YACXST", "YACNST"}, {"YATXCH", "YATECH"}, {"YAPPXT", "YAPPET"},
      {}, {"CUSTOM", {}, "  yAcNsT\t"}, {"CLEARED", "YATECH", ""},
      {"OVERRIDE", "missing", "yappet"}, {"NOT_BUILDING", "XPCV"},
      {"REMOVED", "YACNST", "<none>"}, {"SELF", "self"}, {"FAKE_DUMMY"},
      {"INVALID", "YACNST", "missing"}, {"RESET", "YAPPET", "none"}};
  const std::vector<size_t> expected{3, 4, 5, 7, 9};
  CHECK(decoy::FindTypes(buildings) == expected);
  CHECK(decoy::FindTypes(std::span(buildings).first(3)).empty());
  CHECK(decoy::FindTypes(std::span(buildings).subspan(3)).empty());

  constexpr View v{8, 4, 96, 64};
  constexpr int stride = 116, height = 76;
  constexpr Point camera{120, 45};
  constexpr Point roof[] = {{160, 94}};
  for (bool rgb565 : {false, true}) {
    std::vector<uint16_t> pixels(stride * height);
    const auto at = [&](int x, int y) { return pixels[(v.y + y) * stride + v.x + x]; };
    Paint(pixels, stride, v, camera, rgb565, {});
    CHECK(std::ranges::all_of(pixels, [](auto p) { return !p; }));
    Paint(pixels, stride, v, camera, rgb565, {}, {}, roof);
    CHECK_EQ(at(34, 21), rgb565 ? 0xFFFD : 0x7FFD);  // first stroke
    CHECK_EQ(at(40, 19), rgb565 ? 0xB8A5 : 0x5C45);  // red face
    CHECK_EQ(at(40, 46), rgb565 ? 0xFE8C : 0x7F4C);  // gold pointer
    CHECK_EQ(at(40, 49), 0);
    const auto first = pixels;
    Paint(pixels, stride, v, camera, rgb565, {}, {}, roof);
    CHECK(pixels == first);
    std::ranges::fill(pixels, 0);
    Paint(pixels, stride, v, {128, 50}, rgb565, {}, {}, roof);
    CHECK_EQ(at(26, 16), rgb565 ? 0xFFFD : 0x7FFD);
    CHECK_EQ(at(40, 46), 0);

    std::ranges::fill(pixels, 0);
    const Point outside[] = {{119, 54}, {216, 90}, {165, 44}, {150, 109}};
    Paint(pixels, stride, v, camera, rgb565, {}, {}, outside);
    Paint(std::span(pixels).first(10), stride, v, camera, rgb565, {}, {}, roof);
    CHECK(std::ranges::all_of(pixels, [](auto p) { return !p; }));
    const Point edges[] = {{120, 45}, {215, 108}};
    Paint(pixels, stride, v, camera, rgb565, {}, {}, edges);
    CHECK_NE(at(0, 0), 0);
    CHECK_NE(at(95, 62), 0);
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < stride; ++x)
        if (x < v.x || x >= v.x + v.width || y < v.y || y >= v.y + v.height)
          CHECK_EQ(pixels[y * stride + x], 0);
  }
  if (save) {
    // Matched pairs of plain isometric stand-ins. Only the right side is fake.
    constexpr int w = 464, h = 420;
    std::vector<uint16_t> pixels(w * h, 0x1926);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x)
        if ((x + 2 * y) % 60 == 0 || (x - 2 * y) % 60 == 0)
          pixels[y * w + x] = 0x2188;
    const Point roofs[] = {{342, 62}, {342, 245}};
    for (auto p : roofs) {
      for (int x : {122, p.x}) {
        for (int dx = -80; dx <= 80; ++dx) {
          const int dy = std::abs(dx) / 2;
          for (int y = dy; y <= 126 - dy; ++y)
            pixels[(p.y + 6 + y) * w + x + dx] =
                y == dy || y == 80 - dy ? 0xA63A :
                y < 80 - dy ? 0x6352 : dx < 0 ? 0x424E : 0x31AB;
        }
      }
    }
    Paint(pixels, w, {0, 0, w, h}, {}, true, {}, {}, roofs);
    std::ofstream out("fake-buildings.rgb565", std::ios::binary);
    out.write(reinterpret_cast<const char*>(pixels.data()), pixels.size() * 2);
    CHECK(out.good());
  }
  std::cout << "[OK] FakeOf, map overrides, independent badges, clipping, camera and RGB565/555.\n";
}

// Offline fixtures only. The DLL always reads the current product's artwork.
void TestCameos() {
  using namespace backend::features;
  using namespace intent;
  CHECK(cameo::SafeName("giicon.pcx") && cameo::SafeName("XV-24.PCX"));
  CHECK(!cameo::SafeName("../test.pcx") && !cameo::SafeName("test.shp"));
  std::vector<uint8_t> file(128);
  file[0]=10; file[2]=1; file[3]=8;
  file[8]=59; file[10]=47; file[65]=1; file[66]=62;
  for (int y=0; y<48; ++y) {
    file.insert(file.end(), {222,1,222,2,194,0});  // two 30-pixel runs and padding
  }
  const auto palette = file.size();
  file.resize(palette+769);
  file[palette]=12;
  file[palette+4]=255;
  file[palette+8]=255;
  const auto icon = cameo::Decode(file);
  CHECK(icon && icon->pixels.front()==0xF800 && icon->pixels.back()==0x07E0);
  auto corrupt=file;
  corrupt[128]=255;  // run crosses the end of the row
  CHECK(!cameo::Decode(corrupt));
  corrupt[128]=192;
  CHECK(!cameo::Decode(corrupt));
  corrupt=file; corrupt[66]=10;
  CHECK(!cameo::Decode(corrupt));
  CHECK(!cameo::Decode(std::span(file).first(70)));
  CHECK(!cameo::Decode(std::span(file).first(file.size()-1)));
  file.resize(128);
  file[2]=0; file[8]=1; file[10]=0; file[65]=3; file[66]=2;
  file.insert(file.end(),{0,0,0,0,255,255});
  CHECK(cameo::Decode(file) && cameo::Decode(file)->pixels[0]==31);
  file.pop_back();
  CHECK(!cameo::Decode(file));

  const Bar bars[] = {{{115,60},Gauge::Making,27,icon},{{115,88},Gauge::Paused,11,icon},
                      {{115,116},Gauge::Done,54},{{21,19},Gauge::Making,8,icon}};
  for (bool rgb565 : {false,true}) {
    constexpr View view{8,6,160,124};
    std::vector<uint16_t> pixels(180*145);
    Paint(pixels,180,view,{20,18},rgb565,{},{},{},bars);
    const auto at = [&](int x,int y){return pixels[(y-12)*180+x-12];};
    CHECK_EQ(at(70,60), rgb565 ? 0xF800 : 0x7C00);
    CHECK_EQ(at(99,60), rgb565 ? 0x07E0 : 0x03E0);
    CHECK_NE(at(131,60),at(132,60));
    CHECK_EQ(at(70,88),at(70,60));
    CHECK_EQ(at(70,116),0);  // no art, plain bar
    CHECK_NE(at(115,116),0);
    for (int y=0; y<145; ++y)
      for (int x=0; x<180; ++x)
        if (x<8 || x>=168 || y<6 || y>=130) CHECK_EQ(pixels[y*180+x],0);
  }
  std::cout << "[OK] Indexed/planar PCX, bad runs, padding, stacked bars, fallback and clipping.\n";
}

void TestFieldPreview(bool save) {
  TestCameos();
  using namespace backend::features;
  struct Field final : coast::Board {
    coast::Tile Read(coast::Cell) const override { return {}; }
    bool CanPark(int, coast::Cell p) const override { return p.Valid(); }
  } board;
  for (int count : {1, 2, 3, 5, 8, 21, 29, 39, 75, 120, 160, 256, 512}) {
    auto cells = pattern::Heart(count);
    CHECK_EQ(std::ssize(cells), count);
    std::vector<int> keys;
    for (auto p : cells) keys.push_back((p.x+256)*512+p.y+256);
    std::ranges::sort(keys);
    CHECK(std::ranges::adjacent_find(keys) == keys.end());
  }
  CHECK(pattern::Text(L" ", 50).empty());
  CHECK(!pattern::Text(L"心灵", 60).empty());
  for (auto shape : {pattern::Heart(48), pattern::Text(L"MO", 85)}) {
    CHECK(shape.size()==48 || shape.size()==85);
    auto plan = square::Arrange(board, std::vector<coast::Cell>(shape.size(), {9,9}),
                                {80,80}, shape);
    CHECK_EQ(plan.orders.size(), shape.size());
    std::vector<int> keys;
    for (auto order : plan.orders) keys.push_back(order.to.Key());
    std::ranges::sort(keys);
    CHECK(std::ranges::adjacent_find(keys) == keys.end());
  }
  using namespace intent;
  const Bar bars[] = {{{71,47},Gauge::Critical},{{96,80},Gauge::Making,27},
      {{96,115},Gauge::Paused,40},{{96,145},Gauge::Done,54},{{12,10},Gauge::Paused,-1}};
  for (bool rgb565 : {true,false}) {
    std::vector<uint16_t> pixels(181*166);
    Paint(pixels,181,{6,5,165,148},{12,10},rgb565,{},{},{},bars);
    auto read=[&](int x,int y){return pixels[(y-5)*181+x-6];};
    CHECK(read(71,47)!=0 && read(71,50)==0);
    CHECK(read(95,80)!=read(96,80));
    CHECK(read(95,80)!=read(95,115) && read(95,115)!=read(95,145));
    for (int y=0; y<166; ++y)
      for(int x=0; x<181; ++x)
        if (y<5 || y>=153 || x<6 || x>=171) CHECK_EQ(pixels[y*181+x],0);
  }
  if (save) {
    constexpr int w=1000,h=750;
    std::vector<uint16_t> pixels(w*h,0x1105);
    for (int y=0;y<h;++y)
      for (int x=0;x<w;++x)
        if ((x + 2*y)%60==0 || (x - 2*y)%60==0) pixels[y*w+x]=0x1946;
    std::vector<Marker> marks;
    const auto plot=[&](const auto& cells, int cy) {
      for(auto c : cells) marks.push_back({500+30*(c.x-c.y),cy+15*(c.x+c.y)});
    };
    plot(pattern::Heart(26),192);
    plot(pattern::Text(L"MO",39),540);
    const Bar demo[]={{{320,705},Gauge::Making,22},{{440,705},Gauge::Paused,37},
                      {{560,705},Gauge::Done,54},{{680,705},Gauge::Critical}};
    Paint(pixels,w,{0,0,w,h},{},true,{},marks,{},demo);
    std::ofstream out("field-preview.rgb565",std::ios::binary);
    out.write(reinterpret_cast<const char*>(pixels.data()),pixels.size()*2);
    CHECK(out.good());
  }
  std::cout << "[OK] Heart, CJK/Latin text, unique slots, production and low health in RGB565/555.\n";
}

void TestMenu(DemoTrainer& demo, bool save) {
  TestFieldPreview(save);
  TestFakeBuildings(save);
  TestDisguiseAlerts(save);
  TestThreatAlerts(save);
  TestOre(save);
  TestBallistics(save);
  TestCrates(save);
  TestSquarePreview(save);
  TestCoastPreview(save);
  TestIntentLines(save);
  using namespace backend::features;
  constexpr GUID ground{1}, tunnel{2}, teleport{3};
  for (const auto& locomotor : {ground, tunnel, teleport}) {
    for (int bits = 0; bits < 8; ++bits) {
      const bool expected = bits != 0 || locomotor.Data1 != ground.Data1;
      CHECK_EQ(AllowsShroudedMove((bits & 1) != 0, (bits & 2) != 0,
                                  (bits & 4) != 0, locomotor, tunnel, teleport),
               expected);
    }
  }
  OverlayMenu menu;
  menu.Reset(1);
  auto now = OverlayMenu::Clock::now();
  auto update = [&](MenuInput input) {
    return menu.Update(demo, demo.state(), input, now);
  };
  auto preview = [&](const char* name) {
    const auto pixels = OverlayCanvas::Rasterize(menu.frame());
    CHECK_EQ(pixels.size(), static_cast<size_t>(menu.frame().PixelWidth() *
                                                menu.frame().PixelHeight()));
    CHECK(std::ranges::any_of(pixels, [&](auto p) { return p != pixels[0]; }));
    CHECK_EQ(OverlayCanvas::Rasterize(menu.frame(), 0x7c00, 0x3e0, 31).size(),
             pixels.size());
    CHECK(OverlayCanvas::Rasterize(menu.frame(), 0, 0, 0).empty());
    if (!save) return;
    std::ofstream file(name, std::ios::binary);
    file.write(reinterpret_cast<const char*>(pixels.data()),
               static_cast<std::streamsize>(pixels.size() * sizeof(uint16_t)));
    CHECK(file.good());
  };
  const auto& f = menu.frame();
  const auto& layout = f.layout;
  const auto hit = [&](OverlayBox box) {
    return f.Pick(box.x + box.width / 2, box.y + box.height / 2);
  };
  auto click = [&](OverlayBox box) {
    const auto input = MenuInput::Mouse(hit(box), f);
    CHECK(input.has_value());
    return update(*input);
  };
  PanelPlacement placement;
  for (auto [w, h] : {std::pair{640, 480},
                      {800, 600},
                      {1024, 768},
                      {1920, 1080},
                      {2560, 1600}}) {
    placement.Fit(w, h);
    CHECK(placement.size.Valid());
    CHECK(placement.x + placement.size.width <= w &&
          placement.y + placement.size.height <= h);
    placement.Move(20000, -100);
    CHECK_EQ(placement.x + placement.size.width, w);
    CHECK_EQ(placement.y, 0);
    placement.Resize(32767, 32767);
    CHECK(placement.size.Valid());
    CHECK(placement.x + placement.size.width <= w &&
          placement.y + placement.size.height <= h);
    placement.Resize(465, 420);
    CHECK_EQ(placement.size.width, 464);
    placement.Reset();
  }
  CHECK_EQ(placement.size.width, kPanelWidth);
  CHECK_EQ(placement.size.height, kPanelHeight);
  for (int w : {464, 620, 666, 740, 802, 1000, 1200, 1600}) {
    for (int h : {420, 480, 524, 591, 750, 1000, 1200}) {
      OverlayLayout l{w, h};
      for (int tab = 0; tab < 4; ++tab) {
        const auto last = l.Row(tab, l.Capacity(tab) - 1, true);
        CHECK_LE(last.y + last.height, l.ListEnd(tab));
        CHECK_LE(last.x + last.width, l.Track(tab).x);
        CHECK_GT(l.RowHeight(tab), 20);
      }
      const auto end = l.Choice(2, l.DropRows());
      CHECK_LE(end.y + end.height, l.H());
    }
  }
  update({MenuInput::Tab, 0});
  update({MenuInput::Cycle, -1});
  CHECK_EQ(f.tab, 3);
  update({MenuInput::Cycle, 1});
  CHECK_EQ(f.tab, 0);
  CHECK_EQ(f.rows.size(), 34u);
  CHECK_EQ(layout.Lines(0), 17);
  constexpr std::string_view common = "PUFCSRBLGHT";
  constexpr int rows[] = {0, 1, 2, 3, 4, 5, 7, 21, 22, 26, 27};
  for (int key = 'A'; key <= 'Z'; ++key) {
    const auto event = MenuInput::AltKey(key, true);
    if (key == 'I' || key == 'K' || key == 'Q') {
      CHECK(event && event->kind == MenuInput::Tab && event->OpensPanel());
      continue;
    }
    const auto slot = common.find(static_cast<char>(key));
    if (slot == common.npos) {
      CHECK(!event);
      CHECK(!MenuInput::AltKey(key, false));
      continue;
    }
    const int row = rows[slot];
    CHECK(event && event->kind == MenuInput::Shortcut && event->value == row);
    CHECK_EQ(event->OpensPanel(), key == 'T');
    CHECK(f.rows[row].shortcut == std::wstring(L"Alt+") + wchar_t(key));
    const auto word = MenuInput::HomeWord(row);
    CHECK(!word.empty() && word.front() == key);
  }
  CHECK(!MenuInput::AltKey(0, true));
  CHECK(!f.Scrolls());
  for (int i=0; i<std::ssize(f.rows); ++i)
    if (!std::ranges::contains(rows, i)) CHECK(f.rows[i].shortcut.empty());
  CHECK(f.rows[23].active && f.rows[24].active && f.rows[25].active);
  CHECK(menu.Fields().production && menu.Fields().red && menu.Fields().harvest);
  CHECK(f.rows[10].label == L"心灵意图线" && f.rows[10].active);
  CHECK(f.rows[12].label == L"隐身显示与交互" && f.rows[12].active);
  for (int i = 0; i < std::ssize(f.rows); ++i) {
    auto b = layout.Row(0, i, false);
    CHECK((hit(b) == Hit{Control::Row, i}));
    int x = (b.x + b.width / 2) * layout.width / layout.W();
    int y = (b.y + b.height / 2) * layout.height / layout.H();
    CHECK((f.Pick(layout.X(x), layout.Y(y)) == Hit{Control::Row, i}));
  }
  for (auto c : {Control::Dock, Control::Reset, Control::Smaller,
                 Control::Larger, Control::Close})
    CHECK(hit(layout.Top(c)).kind == c);
  CHECK(hit(layout.Grip()).kind == Control::Grip);
  preview("menu-home.rgb565");
  auto home = [&](int row) { return click(layout.Row(0, row, false)); };
  CHECK(f.rows[16].label == L"驻军中立建筑可维修" && f.rows[16].active);
  home(16);
  CHECK(!f.rows[16].active);
  home(16);
  CHECK(f.rows[16].active);
  CHECK(f.rows[32].label == L"瞬间建造（单机）" && !f.rows[32].active);
  CHECK(f.rows[33].label == L"自动维修建筑" && f.rows[33].active && menu.Fields().auto_repair);
  home(32);
  CHECK(menu.TakeInstantBuildRequest() && !menu.TakeInstantBuildRequest());
  CHECK(!f.rows[32].active);  // Only the backend can acknowledge a successful toggle.
  menu.SetInstantBuild(true, demo.state());
  CHECK(f.rows[32].active);
  home(32);
  CHECK(menu.TakeInstantBuildRequest());
  menu.SetInstantBuild(false, demo.state());
  home(33);
  CHECK(!menu.Fields().auto_repair && !f.rows[33].active && !f.rows[32].active);
  home(33);
  CHECK(menu.Fields().auto_repair && f.rows[33].active);
  CHECK(f.rows[31].label == L"矿区收益" && f.rows[31].active && menu.Fields().ore_value);
  home(31);
  CHECK(!f.rows[31].active && !menu.Fields().ore_value);
  home(31);
  CHECK(f.rows[31].active && menu.Fields().ore_value);
  CHECK(f.rows[30].label == L"弹道辅助" && f.rows[30].active && menu.Fields().ballistics);
  home(30);
  CHECK(!f.rows[30].active && !menu.Fields().ballistics && f.rows[10].active);
  home(30);
  CHECK(f.rows[30].active && menu.Fields().ballistics);
  CHECK(f.rows[29].label == L"奖励箱显示" && f.rows[29].active);
  home(29);
  CHECK(!f.rows[29].active && !demo.state().ckbox_states.at(FnLabel::kCrateDisplay).activate);
  CHECK(f.rows[10].active && f.rows[12].active);
  home(29);
  CHECK(f.rows[29].active && demo.state().ckbox_states.at(FnLabel::kCrateDisplay).activate);
  home(10);
  CHECK(!demo.state().ckbox_states.at(FnLabel::kEnemyIntentLines).activate);
  update({MenuInput::Confirm});
  CHECK(!demo.state().ckbox_states.at(FnLabel::kEnemyIntentLines).activate);
  home(10);
  CHECK(demo.state().ckbox_states.at(FnLabel::kEnemyIntentLines).activate);
  home(12);
  CHECK(!demo.state().ckbox_states.at(FnLabel::kHiddenUnitDisplay).activate);
  CHECK(!f.rows[12].active);
  home(12);
  CHECK(demo.state().ckbox_states.at(FnLabel::kHiddenUnitDisplay).activate);
  CHECK(f.rows[12].active);
  update({MenuInput::Navigate, 1});
  CHECK_EQ(f.cursor, 12 + layout.Lines(0));
  update({MenuInput::Navigate, -1});
  CHECK_EQ(f.cursor, 12);
  CHECK(f.rows[7].label == L"沿岸布阵");
  CHECK(f.rows[28].label == L"出售 AI 建筑" && !menu.TakeSaleRequest());
  home(28);
  CHECK(menu.TakeSaleRequest() && !menu.TakeSaleRequest());
  home(28);
  menu.CancelClick();
  CHECK(!menu.TakeSaleRequest());
  home(21);
  CHECK(menu.TakeBoarding() == Boarding::Transport);
  CHECK(!menu.TakeBoarding());
  home(22);
  CHECK(menu.TakeBoarding() == Boarding::Garrison);
  for (int row : {23,24,25}) {
    const bool before = f.rows[row].active;
    home(row);
    CHECK_EQ(f.rows[row].active, !before);
  }
  CHECK(!menu.Fields().production && !menu.Fields().red && !menu.Fields().harvest);
  for (int row : {23,24,25}) home(row);
  home(26);
  CHECK(menu.TakeFormationRequest()==Formation::Heart);
  home(27);
  CHECK(menu.Typing());
  update({MenuInput::Type, L'心'});
  update({MenuInput::Type, L'灵'});
  CHECK(menu.Motto()==L"心灵");
  preview("pattern-input.rgb565");
  update({MenuInput::Confirm});
  CHECK(menu.TakeFormationRequest()==Formation::Text && !menu.Typing());
  home(27);
  update({MenuInput::Clear});
  update({MenuInput::Confirm});
  CHECK(!menu.TakeFormationRequest());
  update({MenuInput::Type, 'M'});
  update({MenuInput::Type, 'O'});
  home(27);
  CHECK(menu.TakeFormationRequest()==Formation::Text && menu.Motto()==L"MO");
  CHECK(menu.Fields().production && menu.Fields().red && menu.Fields().harvest);
  home(7);
  CHECK(menu.TakeFormationRequest() == Formation::Coast);
  CHECK(!menu.TakeFormationRequest());
  update({MenuInput::Confirm});
  CHECK(menu.TakeFormationRequest() == Formation::Coast);
  CHECK(home(1));
  CHECK(home(1));
  CHECK(demo.state().ckbox_states.at(FnLabel::kUnlockSelectedTech).activate);
  home(6);
  CHECK(!demo.state().ckbox_states.at(FnLabel::kUnlockSelectedTech).activate);
  CHECK(f.rows[8].active && demo.state().ckbox_states.at(FnLabel::kAutoRetreat).activate);
  home(8);
  CHECK(!f.rows[8].active && !demo.state().ckbox_states.at(FnLabel::kAutoRetreat).activate);
  home(8);
  CHECK(f.rows[8].active && demo.state().ckbox_states.at(FnLabel::kAutoRetreat).activate);
  CHECK(menu.Fields().red);
  home(5);
  CHECK(f.rows[5].label == L"坦克旋转 · 4 辆");
  CHECK_EQ(demo.state().spinning_count, 4u);
  update({MenuInput::Confirm});
  CHECK(!demo.state().ckbox_states.at(FnLabel::kTankSpin).activate);
  home(3);
  CHECK(demo.state().ckbox_states.at(FnLabel::kAutoClear).activate);
  CHECK_EQ(demo.state().clearing_count, 3u);
  CHECK(f.rows[3].label == L"自动清场 · 3 个单位");
  update({MenuInput::Confirm});
  CHECK(!f.rows[3].active);
  CHECK(f.rows[4].label == L"快速方阵");
  home(4);
  CHECK(menu.TakeFormationRequest() == Formation::Square);
  CHECK(!menu.TakeFormationRequest());
  update({MenuInput::Confirm});
  CHECK(menu.TakeFormationRequest() == Formation::Square);
  home(0);
  CHECK(demo.state().ckbox_states.at(FnLabel::kProxyUnitControl).activate);
  home(0);
  CHECK(!demo.state().ckbox_states.at(FnLabel::kProxyUnitControl).activate);
  std::cout << "[OK] Eleven mnemonic actions, three tab keys, 23 click-only rows, instant build off, auto repair on, factory/miners/crates/red markers/ballistics/repair/ore on.\n";
  menu.Layout({464, 420});
  update({MenuInput::Tab, 0});
  CHECK(f.Scrolls());
  click(layout.Next());
  CHECK_GT(f.first, 0);
  click(layout.Prev());
  CHECK_EQ(f.first, 0);
  preview("compact.rgb565");
  update({MenuInput::Jump, 1});
  CHECK_EQ(f.first + f.cursor, 33);
  CHECK(f.rows[f.cursor].label == L"自动维修建筑" && f.rows[f.cursor].active);
  update({MenuInput::Move, -1});
  CHECK(f.rows[f.cursor].label == L"瞬间建造（单机）" && !f.rows[f.cursor].active);
  update({MenuInput::Move, -1});
  CHECK_EQ(f.first + f.cursor, 31);
  CHECK(f.rows[f.cursor].label == L"矿区收益" && f.rows[f.cursor].active);
  update({MenuInput::Move, -1});
  CHECK_EQ(f.first + f.cursor, 30);
  CHECK(f.rows[f.cursor].label == L"弹道辅助" && f.rows[f.cursor].active);
  update({MenuInput::Move, -1});
  CHECK_EQ(f.first + f.cursor, 29);
  CHECK(f.rows[f.cursor].label == L"奖励箱显示" && f.rows[f.cursor].active);
  update({MenuInput::Move, -1});
  CHECK_EQ(f.first + f.cursor, 28);
  CHECK(f.rows[f.cursor].label == L"出售 AI 建筑");
  preview("compact-sale.rgb565");
  update({MenuInput::Confirm});
  CHECK(!menu.TakeSaleRequest());
  click(layout.Row(0, f.cursor, true));
  CHECK(menu.TakeSaleRequest() && !menu.TakeSaleRequest());
  update({MenuInput::Jump, -1});
  // Text needs an editor even when invoked while another tab or drop-down is active.
  update({MenuInput::Tab, 1});
  update({MenuInput::Filter, 0});
  const auto edit = MenuInput::AltKey('T', true);
  CHECK(edit && edit->OpensPanel());
  update(*edit);
  CHECK_EQ(f.tab, 0);
  CHECK_EQ(f.first + f.cursor, 27);
  CHECK(f.dropdown < 0 && menu.Typing() && f.rows[f.cursor].shortcut == L"Alt+T");
  update({MenuInput::Type, 'M'});
  update({MenuInput::Type, 'O'});
  preview("compact-text.rgb565");
  update({MenuInput::Confirm});
  CHECK_EQ(menu.Motto().size(), 2u);
  CHECK(menu.TakeFormationRequest() == Formation::Text && !menu.Typing());
  update(*edit);
  menu.CancelClick();
  CHECK(!menu.Typing() && !menu.TakeFormationRequest());
  menu.Layout({kPanelWidth, kPanelHeight});
  update({MenuInput::Tab, 0});
  CHECK(!MenuInput::AltKey('U', false));
  CHECK(!MenuInput::AltKey('0', true));
  CHECK(MenuInput::AltKey('K', true)->value == 1);
  CHECK(MenuInput::AltKey('I', true)->value == 2);
  CHECK(MenuInput::AltKey('Q', true)->value == 3);
  auto shortcut = [&](int key) {
    auto event = MenuInput::AltKey(key, true);
    CHECK(event.has_value());
    return menu.Update(demo, demo.state(), event, now, false);
  };
  shortcut('B');
  CHECK(menu.TakeFormationRequest() == Formation::Coast && !menu.TakeFormationRequest());
  shortcut('L');
  CHECK(menu.TakeBoarding() == Boarding::Transport && !menu.TakeBoarding());
  shortcut('G');
  CHECK(menu.TakeBoarding() == Boarding::Garrison && !menu.TakeBoarding());
  shortcut('H');
  CHECK(menu.TakeFormationRequest() == Formation::Heart && !menu.TakeFormationRequest());
  CHECK(menu.Fields().production && menu.Fields().harvest && menu.Fields().red);
  shortcut('C');
  CHECK(demo.state().ckbox_states.at(FnLabel::kAutoClear).activate);
  CHECK(menu.frame().notice.find(L"Alt+C") != std::wstring::npos);
  shortcut('C');
  CHECK(!demo.state().ckbox_states.at(FnLabel::kAutoClear).activate);
  CHECK(demo.state().ckbox_states.at(FnLabel::kForceEnableInput).activate);
  shortcut('R');
  CHECK(demo.state().ckbox_states.at(FnLabel::kTankSpin).activate);
  CHECK(menu.frame().notice.find(L"Alt+R") != std::wstring::npos);
  CHECK(demo.state().ckbox_states.at(FnLabel::kRepairGarrisonedBuildings).activate);
  shortcut('R');
  CHECK(!demo.state().ckbox_states.at(FnLabel::kTankSpin).activate);
  shortcut('S');
  CHECK(menu.TakeFormationRequest() == Formation::Square);
  CHECK(!menu.TakeFormationRequest());
  CHECK(demo.state().ckbox_states.at(FnLabel::kSelectAllUnits).activate);
  shortcut('F');
  CHECK(demo.state().ckbox_states.at(FnLabel::kUnlockPlayerFactionTech).activate);
  shortcut('F');
  CHECK(!demo.state().ckbox_states.at(FnLabel::kUnlockPlayerFactionTech).activate);
  const auto toast =
      OverlayCanvas::Rasterize({.notice = menu.frame().notice, .toast = true});
  CHECK_EQ(toast.size(), static_cast<size_t>(560 * kToastHeight));
  const auto chip = OverlayCanvas::Rasterize({.docked = true});
  CHECK_EQ(chip.size(), static_cast<size_t>(72 * kToastHeight));
  CHECK(OverlayCanvas::Rasterize({.layout = {465, 420}}).empty());
  shortcut('P');
  CHECK(demo.state().ckbox_states.at(FnLabel::kProxyUnitControl).activate);
  shortcut('P');
  CHECK_EQ(demo.state().aircraft_recall.request_serial, 0u);
  CHECK_EQ(demo.state().house_control.current_house_id, 1u);
  CHECK(!demo.state().ckbox_states.at(FnLabel::kProxyUnitControl).activate);
  home(18);
  now += std::chrono::seconds(6);
  home(19);
  CHECK_EQ(demo.state().house_control.current_house_id, 1u);
  home(18);
  home(19);
  CHECK_EQ(demo.state().house_control.current_house_id, 2u);
  home(20);
  CHECK_EQ(demo.state().house_control.current_house_id, 1u);
  home(9);
  CHECK_EQ(demo.state().aircraft_recall.request_serial, 1u);
  home(2);
  CHECK(
      demo.state().ckbox_states.at(FnLabel::kUnlockPlayerFactionTech).activate);
  click(layout.Tab(1));
  CHECK_EQ(f.tab, 1);
  CHECK_EQ(f.rows.size(), static_cast<size_t>(layout.Capacity(1)));
  CHECK(f.Scrolls());
  const int reads = demo.inspections;
  menu.Update(demo, demo.state(), std::nullopt,
              now + std::chrono::milliseconds(299));
  CHECK_EQ(demo.inspections, reads);
  now += std::chrono::milliseconds(301);
  menu.Update(demo, demo.state(), std::nullopt, now);
  CHECK_EQ(demo.inspections, reads + 1);
  CHECK(menu.frame().stats.contains(L"价格 4000"));
  CHECK(menu.frame().stats.contains(L"生命 600"));
  CHECK(menu.frame().stats.contains(L"科技 9"));
  CHECK(menu.frame().stats.contains(L"场上 3"));
  CHECK(menu.frame().owners.contains(L"厄普西隆"));
  CHECK(menu.frame().requirements.contains(L"ALLWEAP"));
  CHECK(hit(layout.Thumb(1, f.first, f.total)).kind == Control::Thumb);
  update({MenuInput::Slide, 500});
  CHECK_EQ(f.first, 500);
  update({MenuInput::Jump, -1});
  CHECK_EQ(f.first, 0);
  click(layout.Filter(1));
  CHECK_EQ(f.dropdown, 1);
  click(layout.Choice(1, 1));
  CHECK_EQ(f.dropdown, -1);
  CHECK(f.rows.front().value == L"步兵");
  click(layout.Filter(1));
  click(layout.Choice(1, 0));
  click(layout.Filter(2));
  preview("filters.rgb565");
  click(layout.Choice(2, 1));
  CHECK_EQ(f.rows.size(), 1u);
  click(layout.Filter(2));
  click(layout.Choice(2, 0));
  CHECK(!demo.state().catalog_unlocks.size());
  update({MenuInput::Wheel, 3});
  CHECK_EQ(f.first, 3);
  update({MenuInput::Wheel, -3});
  CHECK_EQ(f.first, 0);
  for (const wchar_t ch : std::wstring_view(L"坦克"))
    update({MenuInput::Type, ch});
  CHECK_EQ(menu.frame().rows.size(), 2u);
  update({MenuInput::Clear});
  for (const wchar_t ch : std::wstring_view(L"eUrOpEaNs"))
    update({MenuInput::Type, ch});
  CHECK(menu.frame().rows.front().label.starts_with(L"ABRMSTORYB"));
  click(layout.Clear());
  CHECK(f.search.empty());
  click(layout.Filter(0));
  click(layout.Choice(0, 1));
  CHECK_EQ(menu.frame().rows.size(), 2u);
  CHECK(!update({MenuInput::Click, 1}));
  CHECK(demo.state().catalog_unlocks.empty());
  CHECK(menu.frame().action.starts_with(L"解锁建造"));
  CHECK(click(layout.Action()));
  CHECK(menu.frame().action.starts_with(L"撤销列表解锁"));
  CHECK(!update({MenuInput::Click, 0}));
  CHECK(click(layout.Action()));
  CHECK_EQ(demo.state().catalog_unlocks.size(), 2u);
  CHECK(shortcut('U'));
  CHECK(shortcut('U'));
  CHECK(demo.state().ckbox_states.at(FnLabel::kUnlockSelectedTech).activate);
  click(layout.Tab(0));
  CHECK(home(6));
  CHECK(menu.frame().notice.find(L"共 2 项") != std::wstring::npos);
  click(layout.Tab(1));
  CHECK(demo.state().ckbox_states.at(FnLabel::kUnlockPlayerFactionTech).activate);
  CHECK(!demo.state().ckbox_states.at(FnLabel::kUnlockSelectedTech).activate);
  CHECK(demo.state().catalog_unlocks.empty());
  CHECK(!update({MenuInput::Click, 1}));
  CHECK(click(layout.Action()));
  CHECK_EQ(demo.state().catalog_unlocks.at(0), "ABRMSTORYB");
  CHECK_EQ(demo.OnClearManualTech(demo.state().tech_epoch + 1), -1);
  click(layout.Tab(0));
  CHECK(home(6));  // Catalog only, selection toggle already off.
  CHECK(demo.state().catalog_unlocks.empty());
  CHECK(!home(6));
  click(layout.Tab(1));
  CHECK(!update({MenuInput::Click, 1}));
  CHECK(click(layout.Action()));
  update({MenuInput::Scope});
  CHECK_EQ(menu.frame().rows.size(), 1u);
  CHECK(!update({MenuInput::Click, 0}));
  now += std::chrono::seconds(10);
  CHECK(!update({MenuInput::Click, 0}));
  CHECK_EQ(demo.state().catalog_unlocks.size(), 1u);
  CHECK(update({MenuInput::Click, 0}));
  CHECK(demo.state().catalog_unlocks.empty());
  CHECK(!update({MenuInput::Confirm}));
  update({MenuInput::Scope});
  CHECK_EQ(menu.frame().rows.size(), 1u);
  CHECK(menu.frame().rows.front().label.starts_with(L"ABRM "));
  update({MenuInput::Scope});
  update({MenuInput::Page, 1});
  CHECK_EQ(f.first, layout.Capacity(1));
  CHECK(f.rows.front().label.starts_with(L"TEST8"));
  update({MenuInput::Type, 'A'});
  update({MenuInput::Type, 'B'});
  CHECK_EQ(menu.frame().rows.size(), 2u);
  CHECK(update({MenuInput::Confirm}));
  click(layout.Refresh());
  now += std::chrono::seconds(2);
  menu.Update(demo, demo.state(), std::nullopt, now);
  preview("menu-tech.rgb565");
  click(layout.Clear());
  preview("catalog.rgb565");
  menu.Layout({464, 420});
  update({MenuInput::Jump, -1});
  CHECK(!f.detail_button.empty());
  click(layout.Details());
  CHECK(f.owners.contains(L"ScorpionCell"));
  click(layout.Filter(2));
  CHECK_GT(f.drop_count, layout.DropRows());
  update({MenuInput::Page, 1});
  CHECK_GT(f.drop_first, 0);
  update({MenuInput::Dismiss});
  preview("compact-tech.rgb565");
  menu.Layout({kPanelWidth, kPanelHeight});
  update({MenuInput::Tab, 2});
  CHECK_EQ(menu.frame().rows.size(), 9u);
  CHECK(menu.frame().rows[5].value == L"移动");
  preview("menu-selection.rgb565");
  const int original_reads = demo.inspections;
  SelectionSnapshot hidden_view;
  hidden_view.total = 1;
  hidden_view.units.push_back({.uid = 721, .id = "CLOAK_TEST", .name = "隐身步兵",
                                .owner = "敌军", .health = 83, .max_health = 125,
                                .rank = 1, .mission = 2, .x = 77, .y = 42});
  menu.PreviewHidden(hidden_view);
  update({MenuInput::Tab, 2});
  CHECK_EQ(f.rows.size(), 9u);
  CHECK(f.subtitle.contains(L"本机查看") && f.rows[0].label.contains(L"CLOAK_TEST"));
  CHECK(f.rows[2].value.contains(L"83 / 125"));
  preview("hidden-preview.rgb565");
  hidden_view.units[0].health = 37;
  now += std::chrono::milliseconds(101);
  menu.PreviewHidden(std::move(hidden_view));
  menu.Update(demo, demo.state(), std::nullopt, now);
  CHECK(f.rows[2].value.contains(L"37 / 125"));
  CHECK_EQ(demo.inspections, original_reads);
  menu.ClearPreview();
  menu.Update(demo, demo.state(), std::nullopt, now);
  CHECK(!f.subtitle.contains(L"本机查看"));
  CHECK(f.rows[5].value == L"移动");
  std::cout << "[OK] Local hidden preview refresh and return to native selection.\n";
  const int unit_reads = demo.inspections;
  now += std::chrono::milliseconds(101);
  menu.Update(demo, demo.state(), std::nullopt, now);
  CHECK_EQ(demo.inspections, unit_reads + 1);
  click(layout.Next());
  CHECK(menu.frame().rows[5].value == L"警戒");
  CHECK(menu.frame().rows[4].value.contains(L"驻军 2 / 4"));
  click(layout.Prev());
  CHECK_EQ(f.position, 0);
  click(layout.Tab(3));
  CHECK_EQ(menu.frame().rows.size(), 7u);
  CHECK(f.summary.contains(L"排队共 4"));
  CHECK_EQ(f.rows[0].progress, 50);
  CHECK(menu.frame().rows[0].value == L"生产中 50%");
  CHECK(menu.frame().rows[1].value.contains(L"排队共 4"));
  CHECK(menu.frame().rows[2].label.contains(L"4. "));
  CHECK(menu.frame().rows[3].value == L"等待放置 100%");
  CHECK(menu.frame().rows[4].value.starts_with(L"手动暂停"));
  CHECK(menu.frame().rows[5].value.starts_with(L"资金不足"));
  CHECK(menu.frame().rows[6].value.starts_with(L"生产完成"));
  preview("menu-production.rgb565");
  CHECK(shortcut('U'));
  CHECK(demo.state().ckbox_states.at(FnLabel::kUnlockSelectedTech).activate);
  auto another_match = demo.state();
  another_match.tech_epoch++;
  update({MenuInput::Tab, 0});
  home(23);
  home(24);
  home(25);
  CHECK(!menu.Fields().production && !menu.Fields().harvest);
  CHECK(!menu.Update(demo, another_match, MenuInput{MenuInput::Confirm}, now));
  CHECK(!menu.Fields().production && !menu.Fields().harvest && !menu.Fields().red);
  CHECK_EQ(menu.tab(), 0);
}
}  // namespace
}  // namespace yrtr

int main(int argc, char** argv) {
  if (argc == 3 && std::string_view(argv[1]) == "--check-cameo") {
    std::ifstream in(argv[2], std::ios::binary | std::ios::ate);
    const auto length = in.tellg();
    if (!in || length < 128 || length > 512*1024) return 2;
    std::vector<uint8_t> bytes(static_cast<size_t>(length));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(bytes.data()), length);
    return in && yrtr::backend::features::cameo::Decode(bytes) ? 0 : 3;
  }
  const std::string_view mode = argc == 2 ? argv[1] : "";
  yrtr::logging::InitLogging();
  yrtr::SetupGameLoopThreadOnce();
  yrtr::DemoTrainer demo;
  if (mode == "--test-menu" || mode == "--render-menu") {
    yrtr::TestMenu(demo, mode == "--render-menu");
    return 0;
  }
  if (mode != "--preview") return 1;
  yrtr::Server server(&demo, 36279);
  const auto end = std::chrono::steady_clock::now() + std::chrono::minutes(5);
  while (std::chrono::steady_clock::now() < end) {
    server.Update();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  server.Stop();
}
