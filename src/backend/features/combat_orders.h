#pragma once

#include "backend/features/clearing_plan.h"
#include "backend/features/fire_plan.h"
#include "backend/features/native_move.h"

namespace yrtr::backend::features::orders {

inline thread_local fire::Receipts issued;

inline const yrpp::TargetClass* OrderSource(const yrpp::EventClass& e) {
  using yrpp::EventType;
  switch (e.Type) {
    case EventType::MEGAMISSION: return &e.Data.MegaMission.Whom;
    case EventType::MEGAMISSION_F: return &e.Data.MegaMission_F.Whom;
    case EventType::IDLE:
    case EventType::SCATTER:
    case EventType::DEPLOY:
    case EventType::DETONATE: return &e.Data.Target.Whom;
    default: return nullptr;
  }
}

inline int OrderedTarget(const yrpp::EventClass& e) {
  using yrpp::EventType;
  if (e.Type == EventType::MEGAMISSION &&
      e.Data.MegaMission.Mission == static_cast<int>(yrpp::Mission::Attack))
    return e.Data.MegaMission.Target.m_ID;
  if (e.Type == EventType::MEGAMISSION_F &&
      e.Data.MegaMission_F.Mission == static_cast<int>(yrpp::Mission::Attack))
    return e.Data.MegaMission_F.Target.m_ID;
  return 0;
}

inline bool Unchanged(const clearing::Outgoing& previous, int event_id) {
  const auto& q = yrpp::EventClass::OutList.get();
  if (!event_id || previous.tail < 0 || q.Tail < 0 || q.Tail >= 128) return false;
  auto checkpoint = previous;
  bool unchanged = true;
  checkpoint.Read(q.Tail, q.Timings, false, [&](int slot) {
    const auto* source = OrderSource(q.List[slot]);
    if (source && source->m_ID == event_id) unchanged = false;
  });
  return unchanged;
}

inline bool Room() {
  const auto& q = yrpp::EventClass::OutList.get();
  return q.Count >= 0 && q.Count < 128 && q.Tail >= 0 && q.Tail < 128;
}

inline bool Post(int house, const yrpp::TargetClass& source,
                 const yrpp::TargetClass* target) {
  using namespace yrpp;
  if (!source.m_ID || !Room()) return false;
  const auto& q = EventClass::OutList.get();
  const int slot = q.Tail;
  if (target) {
    EventClass event(house, source, Mission::Attack, *target, TargetClass{}, TargetClass{});
    event.IsExecuted = false;
    event.Data.MegaMission._gap_ = 0;
    if (!target->m_ID || event.Type != EventType::MEGAMISSION ||
        event.Data.MegaMission.Whom.m_ID != source.m_ID ||
        event.Data.MegaMission.Target.m_ID != target->m_ID ||
        event.Data.MegaMission.Target.m_RTTI != target->m_RTTI ||
        !EventClass::AddEvent(event)) return false;
  } else {
    const volatile int rtti = source.m_RTTI;
    const EventClass stop(house, EventType::IDLE, source.m_ID, rtti);
    if (!EventClass::AddEvent(stop)) return false;
  }
  issued.Record(slot, q.Timings[slot], source.m_ID, target ? target->m_ID : 0);
  return true;
}

}
