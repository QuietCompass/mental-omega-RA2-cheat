#pragma once

#include "backend/features/transport_wait.h"

namespace yrtr::backend::features::support {

struct GarrisonWait {
  struct Identity {
    int event;
    uint32_t type;
    GarrisonRole role;
    bool operator==(const Identity&) const = default;
  };

  struct Request {
    Identity source;
    int started, last_motion;

    bool Observe(int now, bool moving) {
      if (now < last_motion || now < started || now - started > TransportWait::max_wait)
        return false;
      if (moving) last_motion = now;
      return now - last_motion <= TransportWait::after_stop;
    }
  };

  struct Receipt {
    Identity source;
    uint32_t target;
    int target_event, issued;

    bool Holds(int now, bool entering, bool queued) const {
      return now >= issued && now - issued <= TransportWait::max_wait &&
             (entering || queued || now - issued < TransportWait::receipt_delay);
    }
  };

  uint32_t owner = 0;
  int frame = -1;
  std::unordered_map<uint32_t, Request> pending;
  std::unordered_map<uint32_t, Receipt> receipts;

  bool Empty() const { return pending.empty() && receipts.empty(); }

  void Cancel(uint32_t id) {
    pending.erase(id);
    receipts.erase(id);
  }

  void Sent(uint32_t id, Identity source, uint32_t target, int event, int now) {
    pending.erase(id);
    receipts.insert_or_assign(id, Receipt{source, target, event, now});
  }

  template<class Orders>
  void Prune(int now, const Orders& orders) {
    std::erase_if(pending, [&](const auto& row) {
      const auto& p = row.second;
      return now < p.started || now - p.started > TransportWait::max_wait ||
             orders.contains(p.source.event);
    });
    std::erase_if(receipts, [&](const auto& row) {
      const auto& r = row.second;
      return !r.Holds(now, true, false) || orders.contains(r.source.event);
    });
  }

  static void Reserve(Seat& seat, int count) {
    if (count <= 0) return;
    seat.space = std::max(0, seat.space - count);
    seat.empty = false;
  }
};

}
