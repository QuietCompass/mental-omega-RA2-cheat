#include "backend/features/auto_repair.h"

#include <algorithm>
#include <unordered_set>

#include "backend/features/garrisoned_building_repair.h"
#include "backend/features/native_move.h"
#include "base/logging.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "BuildingClass.h"
#include "BuildingTypeClass.h"
#include "DisplayClass.h"
#include "HouseTypeClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features::repair {
namespace {
using namespace yrpp;
using movement::Live;

// OutList covers a click on this machine. DoList also covers accepted
// commands waiting for their scheduled network frame. REPAIR is a toggle.
template<size_t N>
bool Pending(const EventList<N>& events, int sender, std::unordered_set<uint32_t>& ids) {
  if (events.Count < 0 || events.Count > int(N) || events.Head < 0 ||
      events.Head >= int(N)) return false;
  for (int i = 0; i < events.Count; ++i) {
    const auto& event = events.List[(events.Head + i) % N];
    if (event.IsExecuted || event.HouseIndex != sender ||
        (event.Type != EventType::REPAIR && event.Type != EventType::SELL)) continue;
    ids.insert(static_cast<uint32_t>(event.Data.Target.Whom.m_ID));
  }
  return true;
}

bool Placed(const BuildingClass& b) {
  return b.IsOnMap && b.IsAlive && b.Health > 0 && !b.InLimbo && !b.IsSinking &&
         !b.IsCrashing && !b.BeingWarpedOut && !b.WarpingOut &&
         b.CurrentMission != Mission::Selling && b.CurrentMission != Mission::Construction &&
         b.QueuedMission != Mission::Selling;
}

// The native wrench passes TargetClass(building), type 0x15 and the
// CURRENT PLAYER'S index to the four-argument thiscall (ret 10h). This
// remains true for an occupied civilian building. Never impersonate its
// owner or run the repair locally. All validation and charging stay native.
bool Post(HouseClass* player, BuildingClass* b) {
  const auto& out = EventClass::OutList.get();
  if (player != HouseClass::CurrentPlayer.get() || b->IsBeingRepaired ||
      !Placed(*b) || player->Available_Money() <= kReserve ||
      out.Count < 0 || out.Count >= 128 || out.Tail < 0 || out.Tail >= 128) return false;
  const TargetClass target(b);
  if (!target.m_ID || static_cast<uint32_t>(target.m_ID) != b->UniqueID ||
      target.m_RTTI != static_cast<int>(AbstractType::Abstract)) return false;
  const volatile int rtti = target.m_RTTI;
  EventClass event(player->ArrayIndex, EventType::REPAIR, target.m_ID, rtti);
  event.IsExecuted = false;
  return event.Type == EventType::REPAIR && event.HouseIndex == player->ArrayIndex &&
         event.Data.Target.Whom.m_ID == target.m_ID &&
         event.Data.Target.Whom.m_RTTI == target.m_RTTI && EventClass::AddEvent(event);
}
}  // namespace

void AutoRepair::Update(uint32_t epoch, uint32_t original, bool enabled, bool garrison) {
  static_assert(offsetof(BuildingClass, IsBeingRepaired) == 0x6E8);
  if (epoch_ != epoch || player_ != original) {
    Clear();
    epoch_ = epoch;
    player_ = original;
  }
  if (!epoch || !original || !Game::IsActive) return;
  const int frame = Unsorted::CurrentFrame;
  if (last_ >= 0 && frame >= last_ && frame - last_ < 5) return;
  if (frame < last_) episodes_.clear();
  last_ = frame;
  auto* player = HouseClass::CurrentPlayer.get();
  const auto houses = Live(*HouseClass::Array);
  if (!player || !std::ranges::contains(houses, player) || player->UniqueID != original ||
      player->IsObserver() || player->Defeated || player->ArrayIndex < 0 ||
      player->ArrayIndex >= std::ssize(houses) || houses[player->ArrayIndex] != player)
    return;

  const auto* d = DisplayClass::Instance.get();
  const bool send = enabled && d && !d->RepairMode && !d->SellMode && !d->PlanningMode;
  const long cash = player->Available_Money();
  std::unordered_set<uint32_t> pending;
  if (!Pending(EventClass::OutList.get(), player->ArrayIndex, pending) ||
      !Pending(EventClass::DoList.get(), player->ArrayIndex, pending)) return;
  const auto types = Live(*BuildingTypeClass::Array);
  const auto sides = Live(*HouseTypeClass::Array);
  int orders = 0;
  for (auto* b : Live(*BuildingClass::Array)) {
    if (!b || !Placed(*b) || !b->Owner || !std::ranges::contains(houses, b->Owner)) continue;
    const bool own = b->Owner == player;
    if (!own && (!b->Owner->Type || !std::ranges::contains(sides, b->Owner->Type) ||
                 !b->Owner->IsNeutral() || b->Occupants.Count <= 0)) continue;
    const auto* type = b->Type;
    if (!type || !std::ranges::contains(types, type) || b->Health >= type->Strength) continue;
    auto& item = episodes_[b->UniqueID];
    item.Observe(b->Owner->UniqueID, type->UniqueID, frame, true,
                 b->IsBeingRepaired, pending.contains(b->UniqueID));
    if (!send || orders >= 4 || item.covered || cash <= kReserve) continue;
    const bool wrench = own && b->CanBeRepaired();
    const bool occupied = !wrench && garrison && type->CanBeOccupied &&
                          garrison::OccupiedWrench(b, player);
    if (!item.Ready(send, Eligible(own, wrench, garrison, occupied), cash)) continue;
    const bool posted = Post(player, b);
    item.Submitted(posted);
    if (posted) {
      ++orders;
      LOG_F(INFO, "Auto repair submitted: building={} garrison={} frame={} funds={}",
            b->UniqueID, occupied, frame, cash);
    }
  }
  // Full health, deletion and loss of ownership end the damage episode.
  // Keep observing while disabled so re-enabling cannot undo a manual stop.
  std::erase_if(episodes_, [frame](const auto& item) { return item.second.seen != frame; });
}
}  // namespace yrtr::backend::features::repair
