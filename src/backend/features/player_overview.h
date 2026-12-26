#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

#include "backend/features/overlay_model.h"
#include "backend/features/player_funds.h"

namespace yrtr::backend::features::overview {

struct Context {
  uint32_t epoch = 0, original = 0, current = 0;
  bool proxy = false;
  bool operator==(const Context&) const = default;
};

enum class Action { None, Drag, Toggle, Enable, Control, Return, Restore };

struct Button {
  Action action = Action::None;
  uint32_t house = 0;
  int slot = 0;
  bool operator==(const Button&) const = default;
};

inline Button ForPlayer(Context state, const funds::Row& row) {
  Action action = Action::None;
  if (state.original && state.current && row.house) {
    if (row.house == state.original) {
      if (state.current != state.original) action = Action::Restore;
    } else if (row.house == state.current) {
      action = Action::Return;
    } else if (!row.defeated) {
      action = state.proxy ? Action::Control : Action::Enable;
    }
  }
  return {action, row.house, row.slot};
}

struct Request {
  Context state;
  Button button;

  template<class Houses>
  bool Valid(Context now, const Houses& houses) const {
    if (!now.epoch || now != state) return false;
    const auto action = button.action;
    if (action == Action::Toggle) return true;
    if (!now.current || !now.original || !button.house || button.slot <= 0) return false;
    const auto it = std::ranges::find_if(houses, [&](const auto& h) {
      return h.unique_id == button.house && h.array_index == button.slot - 1;
    });
    if (it == houses.end()) return false;
    if (action == Action::Restore || action == Action::Return)
      return now.current != now.original &&
             button.house == (action == Action::Restore ? now.original : now.current);
    return action == (now.proxy ? Action::Control : Action::Enable) &&
           button.house != now.original && button.house != now.current &&
           !it->is_passive && !it->is_observer && !it->is_defeated;
  }
};

struct Position {
  int x = -1, y = -1;
  bool operator==(const Position&) const = default;
};

struct Layout {
  static constexpr int top = 90, margin = 8, title = 28, header = title + 22;
  static constexpr int row = 24, action_width = 54;
  int width = 0, height = 0, column = 0, rows = 0;
  Context context;
  Position position;
  std::vector<Button> buttons;

  OverlayBox Bounds(OverlayBox view) const {
    if (width <= 0 || height <= 0 || width > view.width || height > view.height) return {};
    const int max_x = view.width - width, max_y = view.height - height;
    const int x = position.x < 0 ? max_x - margin : position.x;
    const int y = position.y < 0 ? top : position.y;
    return {view.x + std::clamp(x, 0, max_x), view.y + std::clamp(y, 0, max_y), width, height};
  }

  OverlayBox Toggle() const { return {width - 108, 3, 104, title - 6}; }

  OverlayBox Player(int i) const {
    return {(i / rows + 1) * column - action_width - 2,
            header + i % rows * row + 2, action_width - 2, row - 4};
  }

  Button Hit(int x, int y) const {
    if (!OverlayBox{0,0,width,height}.Contains(x,y)) return {};
    if (Toggle().Contains(x,y)) return {Action::Toggle};
    if (y < title) return {Action::Drag};
    if (y < header || rows <= 0 || column <= 0) return {};
    const int index = x / column * rows + (y - header) / row;
    if (index < std::ssize(buttons) && Player(index).Contains(x,y)) return buttons[index];
    return {};
  }
};

struct Pointer {
  Position position;
  int anchor_x = 0, anchor_y = 0;
  std::optional<Request> held;

  bool Press(const Layout& layout, OverlayBox view, int x, int y) {
    const auto rect = layout.Bounds(view);
    if (!rect.Contains(x,y)) return false;
    anchor_x = x - rect.x;
    anchor_y = y - rect.y;
    held = Request{layout.context, layout.Hit(anchor_x, anchor_y)};
    return true;
  }

  void Move(const Layout& layout, OverlayBox view, int x, int y) {
    if (!held) return;
    if (held->state != layout.context) {
      held.reset();
      return;
    }
    if (held->button.action == Action::Drag) {
      position.x = std::clamp(x - view.x - anchor_x, 0, std::max(0, view.width - layout.width));
      position.y = std::clamp(y - view.y - anchor_y, 0, std::max(0, view.height - layout.height));
    } else {
      const auto rect = layout.Bounds(view);
      if (layout.Hit(x - rect.x, y - rect.y) != held->button) held->button = {};
    }
  }

  std::optional<Request> Release(const Layout& layout, OverlayBox view, int x, int y) {
    Move(layout, view, x, y);
    auto request = held;
    held.reset();
    if (!request || request->button.action == Action::Drag ||
        request->button.action == Action::None) return {};
    return request;
  }
};

}
