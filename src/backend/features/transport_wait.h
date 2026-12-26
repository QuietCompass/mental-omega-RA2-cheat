#pragma once

#include <algorithm>
#include <cstdint>
#include <unordered_map>

#include "backend/features/support_plan.h"

namespace yrtr::backend::features::support {

struct TransportWait {
  static constexpr int interval = 8;
  static constexpr int after_stop = 150;
  static constexpr int receipt_delay = 30;
  static constexpr int max_wait = 3600;

  struct Carrier {
    int event, x, y, z, moved;

    bool Observe(int frame, int px, int py, int pz) {
      if (frame < moved) return false;
      if (x != px || y != py || z != pz) {
        x = px;
        y = py;
        z = pz;
        moved = frame;
      }
      return frame - moved <= after_stop;
    }
  };

  struct Rider {
    int event;
    uint32_t vehicle = 0;
    int issued = -1;
    bool reservation_only = false;

    bool EnRoute(int frame, bool entering, bool pending) const {
      return vehicle && (entering || pending || (issued >= 0 && frame - issued < receipt_delay));
    }

    void Sent(uint32_t target, int frame) {
      vehicle = target;
      issued = frame;
    }
  };

  using Tickets = std::unordered_map<uint32_t, Rider>;

  uint32_t owner = 0;
  int frame = -1, started = -1;
  std::unordered_map<uint32_t, Carrier> carriers;
  Tickets riders;

  bool Active() const { return !carriers.empty() && !riders.empty(); }

  bool Valid(uint32_t player, int now) const {
    return owner && owner == player && frame >= 0 && now >= frame &&
           now - (started < 0 ? frame : started) <= max_wait && Active();
  }

  template<class Orders>
  void TakeOver(const Orders& orders) {
    if (orders.empty()) return;
    std::erase_if(carriers, [&](const auto& c) { return orders.contains(c.second.event); });
    std::erase_if(riders, [&](const auto& r) {
      return orders.contains(r.second.event) ||
             (r.second.vehicle && !carriers.contains(r.second.vehicle));
    });
  }

  template<class Orders>
  static void Forget(Tickets& tickets, int now, const Orders& orders) {
    std::erase_if(tickets, [&](const auto& entry) {
      const auto& order = entry.second;
      return order.issued < 0 || now < order.issued || now - order.issued > max_wait ||
             orders.contains(order.event);
    });
  }

  static constexpr bool Passenger(bool confirmed_carrier, bool possible_carrier, bool can_board) {
    return !confirmed_carrier && (!possible_carrier || can_board);
  }

  static bool Reserve(Seat& seat, int size, uint32_t kind) {
    if (size <= 0 || size > seat.space) return false;
    seat.space -= size;
    seat.used += size;
    seat.empty = false;
    seat.aboard.push_back(kind);
    return true;
  }
};

template<class Mission>
constexpr bool TransportMoving(Mission current, Mission queued, bool moving, bool airborne) {
  const auto travel = [](Mission m) {
    return m == Mission::Move || m == Mission::QMove || m == Mission::AttackMove ||
           m == Mission::Patrol;
  };
  return moving || airborne || travel(current) || travel(queued);
}

template<class Event>
int TransportOrder(const Event& e) {
  using Type = decltype(e.Type);
  switch (e.Type) {
    case Type::MEGAMISSION: return e.Data.MegaMission.Whom.m_ID;
    case Type::MEGAMISSION_F: return e.Data.MegaMission_F.Whom.m_ID;
    case Type::IDLE:
    case Type::SCATTER:
    case Type::DEPLOY:
    case Type::DETONATE: return e.Data.Target.Whom.m_ID;
    default: return 0;
  }
}

}
