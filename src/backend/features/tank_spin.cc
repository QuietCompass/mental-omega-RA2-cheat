#include "backend/features/tank_spin.h"

#include <algorithm>
#include <cstdlib>
#include <unordered_map>
#include <unordered_set>

#include "backend/features/native_move.h"
#include "backend/features/unit_activity.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "CellSpread.h"
#include "DisplayClass.h"
#include "UnitClass.h"
#include "UnitTypeClass.h"
#include "Unsorted.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {
namespace {
using movement::Live;
using movement::Lookup;
using spin::Cell;
using yrpp::HouseClass;
using yrpp::UnitClass;

HouseClass* LocalHouse(uint32_t owner) {
  auto* p = HouseClass::CurrentPlayer.get();
  const auto houses = Live(*HouseClass::Array);
  if (!owner || !yrpp::Game::IsActive || !p || !std::ranges::contains(houses, p) ||
      p->UniqueID != owner || p->IsObserver() || p->Defeated ||
      p->ArrayIndex < 0 || p->ArrayIndex >= std::ssize(houses) ||
      houses[p->ArrayIndex] != p) return nullptr;
  return p;
}

bool GroundVehicle(const UnitClass& u) {
  const auto* t = u.Type;
  if (!t || !std::ranges::contains(Live(*yrpp::UnitTypeClass::Array), t))
    return false;
  using yrpp::SpeedType;
  using yrpp::MovementZone;
  return !t->Naval && !t->IsTrain && t->Speed > 0 && !t->ConsideredAircraft &&
      !t->JumpJet && !t->BalloonHover &&
      t->MovementZone >= MovementZone::Normal && t->MovementZone <= MovementZone::CrusherAll &&
      t->MovementZone != MovementZone::Fly &&
      (t->SpeedType == SpeedType::Track || t->SpeedType == SpeedType::Wheel ||
       t->SpeedType == SpeedType::Amphibious || t->SpeedType == SpeedType::Hover ||
       t->SpeedType == SpeedType::Foot);
}

bool Mobile(const UnitClass& u) {
  return u.IsOnMap && !u.InLimbo && !u.Transporter && !u.InAir &&
      !u.Deployed && !u.Deploying && !u.Undeploying && !u.Unloading &&
      !u.IsHarvesting && !u.IsImmobilized && !u.Deactivated &&
      !u.IsSinking && !u.IsCrashing && !u.IsFallingDown &&
      !u.BeingWarpedOut && !u.WarpingOut;
}

Cell Position(const UnitClass& u) {
  auto p = yrpp::CellClass::Coord2Cell(u.Location);
  return {p.X, p.Y};
}

// Built on the game thread for this observation only. Only unit IDs and
// cell coordinates persist between samples.
struct LiveBoard final : spin::Board {
  explicit LiveBoard(HouseClass* p, const spin::Squad& group) : player(p) {
    for (auto* unit : Live(*UnitClass::Array)) {
      if (unit && unit->Owner == p && unit->IsAlive && unit->Health > 0 &&
          group.Includes(unit->UniqueID) && GroundVehicle(*unit))
        units.emplace(unit->UniqueID, unit);
    }
  }
  HouseClass* player;
  std::unordered_map<uint32_t, UnitClass*> units;

  bool Ours(const UnitClass& u, Cell expected) const {
    const auto* goal = Lookup(expected);
    return goal && u.Destination == goal && !u.Target && !u.NavQueue.Count &&
           (u.CurrentMission == yrpp::Mission::Move ||
            u.CurrentMission == yrpp::Mission::QMove) &&
           (u.QueuedMission == yrpp::Mission::None ||
            u.QueuedMission == yrpp::Mission::Move);
  }

  std::optional<spin::Vehicle> Read(uint32_t id, std::optional<Cell> goal) const override {
    const auto it = units.find(id);
    if (it == units.end()) return {};
    const auto& u = *it->second;
    const auto* display = yrpp::DisplayClass::Instance.get();
    auto task = spin::Task::Busy;
    if (Mobile(u) && display && !display->PlanningMode) {
      if (goal && Ours(u, *goal)) task = spin::Task::OwnMove;
      else if (activity::Idle(u)) task = spin::Task::Idle;
    }
    // Current() interpolates the live turn timer. This module never sets
    // the hull direction, locomotor state or simulated position.
    const auto& heading = u.PrimaryFacing;
    return spin::Vehicle{Position(u), u.Location.X, u.Location.Y,
                         heading.Current().Raw, task, heading.IsRotating()};
  }

  Cell Neighbour(Cell from, int direction) const override {
    const auto& offset = yrpp::CellSpread::GetNeighbourOffset(direction);
    return from + Cell{offset.X, offset.Y};
  }

  bool Open(uint32_t id, Cell to) const override {
    const auto it = units.find(id);
    if (it == units.end()) return false;
    auto* u = it->second;
    auto* tile = Lookup(to);
    auto* here = Lookup(Position(*u));
    if (!tile || !here || here->ContainsBridge() || here->ContainsBridgeEx() ||
        tile->ContainsBridge() || tile->ContainsBridgeEx() || tile->Height != here->Height ||
        tile->GetBuilding() || tile->GetTerrain(false) || tile->GetUnit(false) ||
        tile->GetInfantry(false) || tile->Tile_Is_Cliff() ||
        tile->Tile_Is_DestroyableCliff()) return false;
    const auto& type = *u->Type;
    return tile->IsClearToMove(type.SpeedType, false, false, -1,
                               type.MovementZone, -1, false) &&
           u->IsInSameZoneAsCoords(tile->GetCoords());
  }

  bool Move(uint32_t id, Cell to) override {
    const auto it = units.find(id);
    if (it == units.end()) return false;
    auto* u = it->second;
    const auto distance = to - Position(*u);
    if (std::max(std::abs(distance.x), std::abs(distance.y)) != 1 ||
        u->UniqueID != id || u->Owner != player || !u->IsAlive || u->Health <= 0 ||
        !Mobile(*u) || !activity::Idle(*u) || !Open(id, to)) return false;
    // Use the same original-player Move path as coast deployment. The
    // game handles turning, motion, transmission and execution.
    return movement::PostMove(u, player, to);
  }

  bool Stop(uint32_t id, Cell expected) override {
    const auto it = units.find(id);
    const auto& out = yrpp::EventClass::OutList.get();
    if (it == units.end() || out.Count < 0 || out.Count >= 128 ||
        out.Tail < 0 || out.Tail >= 128 || HouseClass::CurrentPlayer.get() != player)
      return false;
    auto* u = it->second;
    if (u->UniqueID != id || u->Owner != player || !u->IsAlive ||
        !Mobile(*u) || !Ours(*u, expected)) return false;
    // Same native Target event as the normal S command. Volatile selects
    // the ID/RTTI constructor, rather than the unrelated reference overload.
    const yrpp::TargetClass whom(u);
    const volatile int rtti = whom.m_RTTI;
    const yrpp::EventClass stop(player->ArrayIndex, yrpp::EventType::IDLE,
                                 whom.m_ID, rtti);
    return yrpp::EventClass::AddEvent(stop);
  }
};
}  // namespace

void TankSpin::Reset() {
  epoch_ = owner_ = 0;
  group_ = {};
  outgoing_ = {};
  stopping_ = false;
  last_frame_ = -1;
}

bool TankSpin::ObserveOrders(bool baseline) {
  const auto& q = yrpp::EventClass::OutList.get();
  if (q.Tail < 0 || q.Tail >= 128 || q.Count < 0 || q.Count > 128) return false;
  // A player command, retreat or deployment releases that unit. Advance the
  // cursor again after our own batch to avoid mistaking it for player input.
  outgoing_.Read(q.Tail, q.Timings, baseline, [&](int index) {
    using yrpp::EventType;
    const auto& e = q.List[index];
    switch (e.Type) {
      case EventType::MEGAMISSION:
        group_.TakeOver(e.Data.MegaMission.Whom.m_ID);
        break;
      case EventType::MEGAMISSION_F:
        group_.TakeOver(e.Data.MegaMission_F.Whom.m_ID);
        break;
      case EventType::IDLE: case EventType::DEPLOY:
      case EventType::SCATTER: case EventType::DETONATE:
        group_.TakeOver(e.Data.Target.Whom.m_ID);
        break;
      default: break;
    }
  });
  return true;
}

uint32_t TankSpin::Toggle(bool enabled, uint32_t epoch, uint32_t owner) {
  if (!enabled) {
    stopping_ = true;
    return Update(epoch, owner);
  }
  if (!stopping_ && epoch && epoch == epoch_ && owner == owner_ && group_.Count())
    return group_.Count();
  Reset();
  if (!epoch) return 0;
  auto* player = LocalHouse(owner);
  if (!player) return 0;
  const auto selection = Live(yrpp::ObjectClass::CurrentObjects.get());
  if (selection.empty()) return 0;
  const std::unordered_set<const yrpp::ObjectClass*> wanted(selection.begin(), selection.end());
  for (auto* unit : Live(*UnitClass::Array)) {
    if (!unit || !wanted.contains(unit) || !unit->IsSelected ||
        unit->Owner != player || !unit->IsAlive || unit->Health <= 0 ||
        !Mobile(*unit) || !GroundVehicle(*unit)) continue;
    group_.Capture(unit->UniqueID, yrpp::TargetClass(unit).m_ID);
  }
  epoch_ = epoch;
  owner_ = owner;
  if (!ObserveOrders(true) || !group_.Count()) Reset();
  return group_.Count();
}

uint32_t TankSpin::Update(uint32_t epoch, uint32_t owner) {
  auto* player = LocalHouse(owner);
  if (!epoch || epoch != epoch_ || owner != owner_ || !player ||
      !ObserveOrders(false) || !group_.Count()) {
    Reset();
    return 0;
  }
  const int frame = yrpp::Unsorted::CurrentFrame;
  if (frame == last_frame_ && !stopping_) return group_.Count();
  last_frame_ = frame;
  LiveBoard board(player, group_);
  group_.Advance(frame, board, stopping_);
  if (!ObserveOrders(true) || !group_.Count()) Reset();
  return stopping_ ? 0 : group_.Count();
}

}  // namespace yrtr::backend::features
