#include "backend/features/air_plan.h"

#include <array>
#include <optional>

#include "backend/features/battlefield_pick.h"

namespace yrtr::backend::features::air_ground {
namespace {
using namespace yrpp;

template <size_t N>
bool Uncommitted(const EventList<N>& ring, int house) {
  if (ring.Count < 0 || ring.Count > int(N) || ring.Head < 0 ||
      ring.Head >= int(N) || ring.Tail != (ring.Head + ring.Count) % int(N)) return true;
  bool open = false;
  for (int i = 0; i < ring.Count; ++i) {
    const auto& e = ring.List[(ring.Head + i) % N];
    if (e.HouseIndex != house || e.IsExecuted) continue;
    if (e.Type == EventType::PLANCOMMIT) open = false;
    if (e.Type == EventType::PLANCONNECT ||
        (e.Type == EventType::MEGAMISSION && e.Data.MegaMission.IsPlanningEvent))
      open = true;
  }
  return open;
}
}

PlanResult SubmitPlan(HouseClass* player, TechnoClass* target,
                      std::span<TechnoClass* const> shooters) {
  if (!player || player != HouseClass::CurrentPlayer.get() || player->ArrayIndex < 0 ||
      player->ArrayIndex > 127 || !target || shooters.empty()) return PlanResult::Invalid;
  const auto& out = EventClass::OutList.get();
  const int house = player->ArrayIndex;
  if (!RoomForPlan(out.Count, out.Head, out.Tail, int(shooters.size())))
    return PlanResult::Full;
  if (!battlefield::PlainMap() || PlanningNodeClass::PlanningModeActive ||
      Uncommitted(out, house) || Uncommitted(EventClass::DoList.get(), house))
    return PlanResult::Busy;
  for (auto* u : movement::Live(*TechnoClass::Array)) {
    if (u && u->Owner == player && u->PlanningToken) return PlanResult::Busy;
  }

  static_assert(offsetof(TechnoClass, PlanningToken) == 0x514);
  static_assert(offsetof(EventClass, Data) +
                offsetof(EventData, MegaMission.IsPlanningEvent) == 0x1D);
  std::array<std::optional<EventClass>, 127> orders;
  const TargetClass dest(target);
  if (!dest.m_ID || dest.m_RTTI != static_cast<int>(AbstractType::Abstract))
    return PlanResult::Invalid;
  size_t count = 0;
  for (auto* u : shooters) {
    if (!u || u->Owner != player || !u->IsSelected || !u->IsAlive || !u->IsOnMap ||
        u->InLimbo || u->Health <= 0 || u->Transporter || u->PlanningToken)
      return PlanResult::Invalid;
    const TargetClass from(u);
    auto& e = orders[count++].emplace(house, from, Mission::Attack, dest,
                                      TargetClass{}, TargetClass{});
    auto& m = e.Data.MegaMission;
    e.IsExecuted = false;
    m._gap_ = 0;
    m.IsPlanningEvent = true;
    if (!from.m_ID || from.m_RTTI != dest.m_RTTI ||
        e.Type != EventType::MEGAMISSION || e.HouseIndex != house ||
        m.Whom.m_ID != from.m_ID || m.Target.m_ID != dest.m_ID ||
        m.Target.m_RTTI != dest.m_RTTI || m.Mission != static_cast<int>(Mission::Attack))
      return PlanResult::Invalid;
  }
  const volatile int empty_rtti = 0;
  EventClass commit(house, EventType::PLANCOMMIT, 0, empty_rtti);
  commit.IsExecuted = false;
  if (commit.Type != EventType::PLANCOMMIT || commit.HouseIndex != house)
    return PlanResult::Invalid;

  if (!RoomForPlan(out.Count, out.Head, out.Tail, int(count))) return PlanResult::Full;
  for (size_t i = 0; i < count; ++i)
    if (!EventClass::AddEvent(*orders[i])) return PlanResult::Full;
  return EventClass::AddEvent(commit) ? PlanResult::Submitted : PlanResult::Full;
}
}
