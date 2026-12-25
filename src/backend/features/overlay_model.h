#pragma once

#include <algorithm>
#include <optional>
#include <string>
#include "backend/features/ore_plan.h"
#include <vector>

namespace yrtr::backend::features {

inline constexpr int kPanelWidth = 1000, kPanelHeight = 750;
inline constexpr int kMinWidth = 464, kMinHeight = 420;
inline constexpr int kMaxWidth = 1600, kMaxHeight = 1200;
inline constexpr int kToastHeight = 38;
inline constexpr int kHomeOptions = 34;

enum class Formation { Coast, Square, Heart, Text };
enum class Boarding { Transport, Garrison };

struct FieldOptions {
  bool production = true;
  bool red = true;
  bool harvest = true;
  bool ballistics = true;
  bool ore_value = true;
  bool auto_repair = true;
};

struct OverlayBox {
  int x, y, width, height;
  constexpr bool Contains(int px, int py) const {
    return px >= x && px < x + width && py >= y && py < y + height;
  }
};

enum class Control {
  None,
  Title,
  Dock,
  Smaller,
  Larger,
  Reset,
  Close,
  Grip,
  Tab,
  Row,
  Previous,
  Next,
  Action,
  Search,
  Clear,
  Refresh,
  Filter,
  Choice,
  DropPage,
  Details,
  Track,
  Thumb
};

struct Hit {
  Control kind = Control::None;
  int index = 0;
  bool operator==(const Hit&) const = default;
};

// Dimensions are physical game pixels. Both the GDI mapping and the pointer
// transform use the same logical rectangle. A 16-bit DIB needs an even width.
struct OverlayLayout {
  int width = kPanelWidth, height = kPanelHeight;
  bool operator==(const OverlayLayout&) const = default;
  bool Valid() const {
    return width >= kMinWidth && width <= kMaxWidth && !(width & 1) &&
           height >= kMinHeight && height <= kMaxHeight;
  }
  int Zoom() const {
    return std::clamp(std::min(width / 8, height * 100 / 560), 100, 150);
  }
  int W() const {
    return width * 100 / Zoom();
  }
  int H() const {
    return height * 100 / Zoom();
  }
  int X(int x) const {
    return x < 0 ? -1 : x * W() / width;
  }
  int Y(int y) const {
    return y < 0 ? -1 : y * H() / height;
  }
  int Columns(int tab) const {
    return tab == 0 && W() >= 666 ? 2 : 1;
  }
  int ListY(int tab) const {
    return tab == 1 ? 158 : 122;
  }
  int ListEnd(int tab) const {
    return H() - (tab == 1 ? 151 : 72);
  }
  int Lines(int tab) const {
    int space = ListEnd(tab) - ListY(tab);
    if (tab == 2) return 9;
    if (tab == 0) {
      const int cols = Columns(tab);
      // Keep all 34 options on the default two-column panel.
      return std::min((kHomeOptions + cols - 1) / cols, space / (cols == 2 ? 23 : 25));
    }
    return std::max(1, space / 28);
  }
  int Capacity(int tab) const {
    return Lines(tab) * Columns(tab);
  }
  int RowHeight(int tab) const {
    return std::min(56, (ListEnd(tab) - ListY(tab)) / Lines(tab));
  }
  OverlayBox Row(int tab, int i, bool scroll) const {
    const int line = i % Lines(tab), col = i / Lines(tab);
    const int stride = (W() - 18 - (scroll ? 15 : 0)) / Columns(tab);
    return {12 + col * stride, ListY(tab) + line * RowHeight(tab), stride - 6,
            RowHeight(tab) - (tab == 0 ? (RowHeight(tab) < 25 ? 2 : 4) : 1)};
  }
  OverlayBox Tab(int index) const {
    int w = (W() - 24) / 4;
    return {12 + w * index, 46, w, 34};
  }
  OverlayBox Top(Control control) const {
    switch (control) {
      case Control::Close:
        return {W() - 74, 8, 62, 29};
      case Control::Dock:
        return {W() - 132, 8, 52, 29};
      case Control::Reset:
        return {W() - 190, 8, 52, 29};
      case Control::Larger:
        return {W() - 230, 8, 34, 29};
      default:
        return {W() - 270, 8, 34, 29};
    }
  }
  OverlayBox Filter(int i) const {
    int w = (W() - 24) / 3;
    return {12 + i * w, 124, w - 4, 28};
  }
  OverlayBox Search() const {
    return {12, 87, W() - 222, 31};
  }
  OverlayBox Clear() const {
    return {W() - 242, 87, 32, 31};
  }
  OverlayBox Refresh() const {
    return {W() - 92, 87, 80, 31};
  }
  OverlayBox Details() const {
    return {W() - 112, H() - 148, 100, 24};
  }
  OverlayBox Prev() const {
    return {12, H() - 67, 92, 34};
  }
  OverlayBox Next() const {
    return {W() - 104, H() - 67, 92, 34};
  }
  OverlayBox Action() const {
    return {112, H() - 67, W() - 224, 34};
  }
  OverlayBox Grip() const {
    return {W() - 26, H() - 28, 26, 28};
  }
  OverlayBox Track(int tab) const {
    return {W() - 24, ListY(tab), 14, ListEnd(tab) - ListY(tab)};
  }
  OverlayBox Thumb(int tab, int first, int total) const {
    auto track = Track(tab);
    int capacity = Capacity(tab);
    int h = std::clamp(track.height * capacity / std::max(total, 1), 22,
                       track.height);
    int y =
        track.y + (track.height - h) * first / std::max(1, total - capacity);
    return {track.x, y, track.width, h};
  }
  int DropRows() const {
    return std::max(1, (H() - 199) / 28);
  }
  OverlayBox Choice(int filter, int i) const {
    const int w = std::max(205, Filter(filter).width);
    return {std::min(W() - 12 - w, Filter(filter).x), 155 + i * 28, w, 28};
  }
};

struct PanelPlacement {
  int x = 20, y = 48;
  int screen_w = 0, screen_h = 0;
  OverlayLayout size;
  void Move(int left, int top) {
    x = std::clamp(left, 0, std::max(screen_w - size.width, 0));
    y = std::clamp(top, 0, std::max(screen_h - size.height, 0));
  }
  void Resize(int w, int h) {
    size.width =
        std::clamp(w, kMinWidth, std::clamp(screen_w, kMinWidth, kMaxWidth)) &
        ~1;
    size.height =
        std::clamp(h, kMinHeight, std::clamp(screen_h, kMinHeight, kMaxHeight));
    Move(x, y);
  }
  void Reset() {
    x = 20;
    y = 48;
    Resize(std::min(screen_w - 32, std::clamp(screen_w / 2, 740, kPanelWidth)),
           std::min(screen_h - 60,
                    std::clamp(screen_h * 3 / 5, 524, kPanelHeight)));
  }
  void Fit(int w, int h) {
    if (w == screen_w && h == screen_h) return;
    screen_w = w;
    screen_h = h;
    Reset();
  }
};

struct OverlayRow {
  std::wstring label, value;
  bool active = false;
  std::wstring shortcut;
  int progress = -1;
  bool operator==(const OverlayRow&) const = default;
};

struct OverlayFrame {
  OverlayLayout layout;
  int tab = 0, cursor = 0, first = 0, total = 0, position = 0;
  Hit hover;
  std::wstring subtitle, footer, notice, summary;
  std::vector<OverlayRow> rows;
  std::wstring action, search, scope, kind_filter, owner_filter, detail_button;
  std::wstring stats, owners, requirements;
  int dropdown = -1, drop_first = 0, drop_selected = 0, drop_count = 0;
  std::vector<std::wstring> choices;
  bool toast = false, docked = false;
  std::optional<ore::Estimate> ore_tip;
  bool operator==(const OverlayFrame&) const = default;
  bool Scrolls() const {
    return tab != 2 && total > layout.Capacity(tab);
  }
  int PixelWidth() const {
    if (ore_tip) return ore_tip->Width();
    return docked ? 72 : toast ? std::min(layout.width, 560) : layout.width;
  }
  int PixelHeight() const {
    if (ore_tip) return ore_tip->Height();
    return (docked || toast) ? kToastHeight : layout.height;
  }
  Hit Pick(int x, int y) const {
    const auto& l = layout;
    if (x < 0 || y < 0 || x >= l.W() || y >= l.H()) return {};
    if (l.Grip().Contains(x, y)) return {Control::Grip};
    if (y < 45) {
      for (auto c : {Control::Close, Control::Dock, Control::Reset,
                     Control::Larger, Control::Smaller})
        if (l.Top(c).Contains(x, y)) return {c};
      return {Control::Title};
    }
    for (int i = 0; i < 4; ++i)
      if (l.Tab(i).Contains(x, y)) return {Control::Tab, i};
    if (tab == 1) {
      for (int i = 0; i < 3; ++i)
        if (l.Filter(i).Contains(x, y)) return {Control::Filter, i};
      if (l.Clear().Contains(x, y)) return {Control::Clear};
      if (l.Search().Contains(x, y)) return {Control::Search};
      if (l.Refresh().Contains(x, y)) return {Control::Refresh};
      if (dropdown >= 0) {
        const int n = static_cast<int>(choices.size());
        for (int i = 0; i < n; ++i)
          if (l.Choice(dropdown, i).Contains(x, y))
            return {Control::Choice, drop_first + i};
        const auto bar = l.Choice(dropdown, n);
        if (drop_count > n && bar.Contains(x, y))
          return {Control::DropPage, x < bar.x + bar.width / 2 ? -1 : 1};
        return {};
      }
      if (!detail_button.empty() && l.Details().Contains(x, y))
        return {Control::Details};
      if (!action.empty() && l.Action().Contains(x, y))
        return {Control::Action};
    }
    if (Scrolls() || tab == 2) {
      if (l.Prev().Contains(x, y) && (tab == 2 ? position > 0 : first > 0))
        return {Control::Previous};
      if (l.Next().Contains(x, y) &&
          (tab == 2 ? position + 1 < total
                    : first + static_cast<int>(rows.size()) < total))
        return {Control::Next};
    }
    if (Scrolls() && l.Track(tab).Contains(x, y)) {
      const auto thumb = l.Thumb(tab, first, total);
      if (thumb.Contains(x, y)) return {Control::Thumb};
      return {Control::Track, y < thumb.y ? -1 : 1};
    }
    if (tab != 2)
      for (int i = 0; i < static_cast<int>(rows.size()); ++i)
        if (l.Row(tab, i, Scrolls()).Contains(x, y)) return {Control::Row, i};
    return {};
  }
};

}  // namespace yrtr::backend::features
