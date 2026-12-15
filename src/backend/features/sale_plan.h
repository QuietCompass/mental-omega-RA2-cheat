#pragma once
#include <cstdint>

namespace yrtr::backend::features::sale {

struct Identity {
  uint32_t epoch = 0, player = 0, owner = 0, building = 0, type = 0;
  bool operator==(const Identity&) const = default;
  constexpr explicit operator bool() const {
    return epoch && player && owner && player != owner && building && type;
  }
};

// An observer or a computer does not count as a competing human house.
constexpr bool CooperativePeer(bool human, bool observer, bool valid,
                               bool allied, bool reverse_allied) {
  return !human || observer || (valid && allied && reverse_allied);
}

constexpr bool HasSpace(int count, int tail) {
  return count >= 0 && count < 128 && tail >= 0 && tail < 128;
}

struct Target {
  Identity id;
  bool human = false, neutral = false, observer = false, allied = false;
  bool inactive = false, busy = false, protected_site = false;
  bool unsellable = false;
};

enum class Reason { Empty, NotEnemy, Protected, Forbidden, Busy, Allowed };

constexpr Reason Check(const Target& t) {
  if (!t.id.building) return Reason::Empty;
  if (!t.id || t.human || t.neutral || t.observer || t.allied || t.inactive)
    return Reason::NotEnemy;
  if (t.protected_site) return Reason::Protected;
  if (t.unsellable) return Reason::Forbidden;
  if (t.busy) return Reason::Busy;
  return Reason::Allowed;
}

// A click is bound to a previously shown identity, not to a screen pixel.
// Never retry a refused order or substitute a new object under the cursor.
class Click {
 public:
  void Show(const Target& current) {
    if (!pressed_ && !pending_) shown_ = Check(current) == Reason::Allowed ? current.id : Identity{};
  }
  void Press(const Target& current) {
    if (pressed_ || pending_) return;
    pressed_ = true;
    if (current.id != shown_ || Check(current) != Reason::Allowed) shown_ = {};
  }
  bool Pressed() const { return pressed_; }
  bool Pending() const { return pending_; }
  void Release() {
    if (!pressed_) return;
    pressed_ = false;
    pending_ = true;
  }
  bool Confirm(const Target& current) {
    bool allow = pending_ && shown_ == current.id && Check(current) == Reason::Allowed;
    *this = {};
    return allow;
  }
 private:
  Identity shown_;
  bool pressed_ = false, pending_ = false;
};

enum class Result { Waiting, Started, Lost, TimedOut };
constexpr Result Observe(Identity expected, Identity current, bool selling, int elapsed) {
  if (!expected || expected != current || elapsed < 0) return Result::Lost;
  if (selling) return Result::Started;
  return elapsed >= 150 ? Result::TimedOut : Result::Waiting;
}
}  // namespace yrtr::backend::features::sale
