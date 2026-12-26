#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "backend/features/production_icon.h"
#include "backend/features/player_overview.h"
#include "backend/features/ballistic_display.h"
#include "backend/features/disguise_badges.h"

namespace yrpp {
class DSurface;
}

namespace yrtr::backend::features {

namespace warning { class Monitor; }

namespace intent {

struct Point {
  int x, y;
  bool operator==(const Point&) const = default;
};

struct DecoyMark {
  int x, y, lift = 0;
  bool operator==(const DecoyMark&) const = default;
};

struct Banner {
  static constexpr int height = 24;
  int width = 0;
  std::vector<uint16_t> pixels;
};
Banner WarningBanner(std::wstring_view text, bool danger);

struct FundsPanel : overview::Layout {
  std::vector<uint16_t> pixels;
};
FundsPanel FundsTable(std::span<const funds::Row> players, int view_width, int view_height,
                      overview::Context context = {});

struct WarningPin {
  Point at;
  int radius = 0;
  bool danger = false, route = false;
  Point from{};
  const Banner* label = nullptr;
};

enum class Gauge { Critical, Making, Paused, Done };
struct Bar {
  Point at;
  Gauge state;
  int step = 0;
  cameo::Thumbnail icon{};
};

enum class Mark { Assigned, Open, Blocked };
struct Marker {
  int x, y;
  Mark state = Mark::Assigned;
  bool anchor = false;
};

enum class Kind { Move, Attack, Both };
struct Line {
  Point from, to;
  Kind kind;
};

struct View {
  int x, y, width, height;
};

struct Traits {
  bool enemy, air, naval, siege;
  int range;
};

inline constexpr int kCell = 256;
inline constexpr int kLongRange = 10 * kCell;

constexpr bool Eligible(Traits unit) {
  return unit.enemy && (unit.air || unit.naval || unit.siege ||
                        unit.range > kLongRange);
}

struct WeaponUse {
  int range = 0, damage = 0;
  bool disabled = false, camera = false, utility = false;
  bool aimed = false, payload = false, hostile_effect = false;
};

constexpr bool Offensive(WeaponUse w) {
  if (w.range <= 0 || w.damage < 0 || w.disabled || w.camera || w.utility) return false;
  return w.payload || (w.aimed && (w.damage > 0 || w.hostile_effect));
}

struct AttackSlots {
  uint32_t mask = 0;
  int range = 0;
  bool mixed = false;

  constexpr bool Add(int index, WeaponUse w) {
    if (index < 0 || index >= 32) return false;
    if (!Offensive(w)) {
      mixed = true;
      return false;
    }
    mask |= uint32_t{1} << index;
    range = std::max(range, w.range);
    return true;
  }

  constexpr bool Attacks(int index) const {
    return index >= 0 && index < 32 && (mask & (uint32_t{1} << index)) != 0;
  }
};

struct SiegeSlot {
  int range = 0;
  bool ground_attack = false;
  bool indirect = false;
  int minimum = 0;
  bool area = false;
  bool walls = false;
  bool salvo = false;
  bool missile_spawn = false;
  bool high_arc = false;
  bool destroys_walls = false;
  bool extra_stage = false;
};

constexpr bool StructureFocused(int64_t buildings, int64_t infantry,
                                int64_t vehicles) noexcept {
  return buildings >= 150 && 4 * buildings > 5 * std::max(infantry, vehicles);
}

constexpr bool SiegeSlotMatches(SiegeSlot slot, bool deploy_to_fire,
                               bool deployed, bool structure_focused) noexcept {
  if (!slot.ground_attack || slot.range <= 0) return false;
  if (slot.missile_spawn || deploy_to_fire || (deployed && slot.range > kLongRange))
    return true;
  if (slot.range <= 2 * kCell) return false;
  if (structure_focused) return true;
  const bool stand_off = slot.minimum >= 2 * kCell;
  if (stand_off && slot.area && slot.walls && slot.salvo) return true;
  if (!slot.indirect) return false;
  if (slot.minimum > 0 && (slot.high_arc || slot.destroys_walls || stand_off))
    return slot.area || slot.walls;
  return slot.high_arc && slot.area && slot.walls && !slot.extra_stage;
}

template <class Action>
constexpr int LandingWaypoint(std::span<const Action> route) noexcept {
  int last = -1;
  for (const auto& step : route) {
    if (step.Action == 8) return last;
    if (step.Action != 3 || step.Argument < 0 || step.Argument >= 702) return -1;
    last = step.Argument;
  }
  return -1;
}

constexpr int LandingSeconds(int frame, int start, int duration, int fps) noexcept {
  if (start < 0 || frame < start || duration <= 0 || fps <= 0 || fps > 1000) return 0;
  const int left = duration - (frame - start);
  if (left <= 0 || left > disguise::kLandingSeconds * fps) return 0;
  return 1 + (left - 1) / fps;
}

struct RaidWeapons {
  bool bomb = false, parasite = false;
};

template <class Unit, class Type, class Valid>
RaidWeapons EquippedRaid(const Unit& unit, const Type& type, RaidWeapons configured,
                         bool can_target_land, Valid valid) {
  if (!type.Gunner || type.IsGattling) return configured;
  const int mode = unit.CurrentWeaponNumber == -1 ? 0 : unit.CurrentWeaponNumber;
  if (!can_target_land || mode < 0 || mode >= type.WeaponCount) return {};
  const auto* slot = unit.GetWeapon(mode);
  const auto* weapon = slot ? slot->WeaponType : nullptr;
  if (!weapon || !valid(weapon) || !weapon->Projectile->AG) return {};
  const auto* effect = weapon->Warhead;
  if (!Offensive({.range = weapon->Range, .damage = weapon->Damage,
                  .disabled = weapon->NeverUse, .camera = weapon->Camera,
                  .utility = effect->BombDisarm || effect->MakesDisguise,
                  .aimed = true, .hostile_effect = effect->IvanBomb || effect->Parasite}))
    return {};
  return {effect->IvanBomb, effect->Parasite};
}

constexpr disguise::Role Raid(bool mobile, bool air, bool naval, bool cargo,
                              bool bomb, bool parasite) noexcept {
  if (mobile && naval && cargo) return disguise::Role::Landing;
  if (mobile && !air && !naval) {
    if (bomb) return disguise::Role::Demolition;
    if (parasite) return disguise::Role::Parasite;
  }
  return disguise::Role::None;
}

void Append(std::vector<Line>& lines, Point from, const Point* attack,
            const Point* move);
void Paint(std::span<uint16_t> surface, int stride, View bounds, Point camera,
           bool rgb565, std::span<const Line> lines,
           std::span<const Marker> markers = {},
           std::span<const DecoyMark> badges = {},
           std::span<const Bar> bars = {},
           std::span<const disguise::Badge> alerts = {},
           std::span<const arc::Mark> shells = {},
           std::span<const WarningPin> warnings = {},
           const FundsPanel* table = nullptr) noexcept;

}

class IntentLines {
 public:
  void Update(bool enabled, uint64_t epoch);
  void UpdateFunds(bool enabled, overview::Context context, overview::Position position = {});
  const overview::Layout* Overview() const noexcept {
    return funds_drawn_ && !funds_.pixels.empty() ? &funds_ : nullptr;
  }
  void UpdateWarnings(bool enabled, const warning::Monitor& source);
  void Clear() noexcept;
  std::span<const disguise::Badge> Alerts() const noexcept { return alerts_; }
  std::span<const disguise::Badge> Forecast() const noexcept { return forecast_; }
  void Draw(yrpp::DSurface* surface,
            std::span<const intent::Marker> markers = {},
            std::span<const intent::DecoyMark> badges = {},
            std::span<const intent::Bar> bars = {},
            std::span<const disguise::Badge> alerts = {},
            std::span<const arc::Mark> shells = {}) const noexcept;

 private:
  uint64_t epoch_ = 0;
  std::chrono::steady_clock::time_point next_{};
  std::vector<intent::Line> lines_;
  std::vector<intent::WarningPin> warnings_;
  intent::FundsPanel funds_;
  std::vector<funds::Row> accounts_;
  mutable bool funds_drawn_ = false;
  int funds_width_ = 0, funds_height_ = 0;
  std::chrono::steady_clock::time_point next_funds_{};
  std::unordered_map<std::wstring, intent::Banner> banners_;
  std::vector<disguise::Badge> alerts_, forecast_;
  std::chrono::steady_clock::time_point next_forecast_{}, measured_{};
  int last_frame_ = -1, fps_ = 0;
};

}
