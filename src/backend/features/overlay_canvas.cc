#include "backend/features/overlay_canvas.h"
#include "backend/features/intent_lines.h"
#include "backend/features/overlay_menu.h"
#include "backend/features/disguise_badges.h"
#include "backend/features/crate_display.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <format>
#include <string_view>
#include <utility>

#include "base/windows_shit.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include <objbase.h>
#include "Drawing.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {
namespace {

using Masks = std::array<uint16_t, 3>;
constexpr Masks kRgb565{0xF800, 0x07E0, 0x001F};
constexpr Masks kRgb555{0x7C00, 0x03E0, 0x001F};
constexpr COLORREF kInk = RGB(10, 19, 28);
constexpr COLORREF kBase = RGB(16, 29, 40);
constexpr COLORREF kLine = RGB(47, 69, 83);
constexpr COLORREF kText = RGB(238, 245, 250);
constexpr COLORREF kMuted = RGB(171, 194, 207);
constexpr COLORREF kTeal = RGB(89, 235, 204);
constexpr COLORREF kGold = RGB(255, 208, 107);

HFONT MakeFont(int size, int weight) {
  return CreateFontW(-size, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                     ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
}

struct Panel {
  HDC dc = CreateCompatibleDC(nullptr);
  HBITMAP bitmap = nullptr;
  HFONT title = MakeFont(18, FW_BOLD);
  HFONT body = MakeFont(16, FW_NORMAL);
  HFONT small_font = MakeFont(14, FW_NORMAL);
  HBRUSH brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
  bool ok = true;

  Panel() = default;
  Panel(const Panel&) = delete;
  Panel& operator=(const Panel&) = delete;
  ~Panel() {
    if (dc) DeleteDC(dc);
    if (bitmap) DeleteObject(bitmap);
    if (title) DeleteObject(title);
    if (body) DeleteObject(body);
    if (small_font) DeleteObject(small_font);
  }

  void* Begin(const Masks& masks, int width, int height) {
    if (!dc || !title || !body || !small_font || !brush) return nullptr;
    struct {
      BITMAPINFOHEADER header;
      DWORD channels[3];
    } info{};
    info.header.biSize = sizeof(BITMAPINFOHEADER);
    info.header.biWidth = width;
    info.header.biHeight = -height;
    info.header.biPlanes = 1;
    info.header.biBitCount = 16;
    info.header.biCompression = BI_BITFIELDS;
    std::copy(masks.begin(), masks.end(), info.channels);
    void* bits = nullptr;
    bitmap = CreateDIBSection(dc, reinterpret_cast<const BITMAPINFO*>(&info),
                              DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap || !SelectObject(dc, bitmap) || !SetBkMode(dc, TRANSPARENT)) {
      return nullptr;
    }
    return bits;
  }

  void Box(int x, int y, int width, int height, COLORREF color) {
    const RECT rect{x, y, x + width, y + height};
    if (SetDCBrushColor(dc, color) == CLR_INVALID ||
        !FillRect(dc, &rect, brush)) {
      ok = false;
    }
  }

  void Text(std::wstring_view text, int x, int y, int width, int height,
            HFONT font, COLORREF color, UINT align = DT_LEFT) {
    if (text.empty()) return;
    RECT rect{x, y, x + width, y + height};
    constexpr UINT flags =
        DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX;
    const int count = static_cast<int>(std::min<size_t>(text.size(), 256));
    if (!SelectObject(dc, font) || SetTextColor(dc, color) == CLR_INVALID ||
        !DrawTextW(dc, text.data(), count, &rect, flags | align)) {
      ok = false;
    }
  }

  void OreTip(const ore::Estimate& price) {
    const int w = price.Width(), h = price.Height();
    Box(0, 0, w, h, kLine);
    Box(1, 1, w-2, h-2, kBase);
    Box(0, 0, 3, h, kGold);
    const auto area = price.cells ? std::format(L"矿区 {} 格", price.cells) : L"矿区";
    const auto amount = [](int64_t n) { return L"$" + std::to_wstring(n); };
    if (!price.bonus) {
      Text(L"单格", 12, 1, 34, 26, small_font, kMuted);
      Text(amount(price.tile), 49, 1, 92, 26, body, kText);
      Text(L"精炼 0%", 142, 1, w-153, 26, small_font, kMuted, DT_RIGHT);
      Box(12, 27, w-24, 1, kLine);
      Text(area, 12, 28, 103, 27, small_font, kMuted);
      const auto value = price.cells ? L"约 " + amount(price.patch) : L"统计中…";
      Text(value, 115, 28, w-126, 27, value.size() > 9 ? small_font : title,
           kGold, DT_RIGHT);
      return;
    }

    auto percent = std::format(L"{:+.2f}", price.bonus * 100.);
    while (percent.back() == L'0') percent.pop_back();
    if (percent.back() == L'.') percent.pop_back();
    Box(3, 1, w-4, 23, kInk);
    Text(L"矿区收益", 12, 1, 82, 23, small_font, kMuted);
    Text(L"基础", 96, 1, 60, 23, small_font, kMuted, DT_RIGHT);
    Text(L"精炼 " + percent + L"%", 158, 1, 85, 23, small_font, kTeal, DT_RIGHT);
    Text(L"预计到手", 264, 1, w-275, 23, small_font, kGold, DT_RIGHT);
    const auto row = [&](int y, std::wstring_view label, int64_t base, int64_t total) {
      Text(label, 12, y, 85, 26, small_font, kMuted);
      const auto a = std::to_wstring(base);
      const auto b = std::to_wstring(std::abs(total - base));
      const auto c = amount(total);
      Text(a, 94, y, 62, 26, a.size() > 6 ? small_font : body, kText, DT_RIGHT);
      Text(total < base ? L"−" : L"+", 158, y, 20, 26, body, kTeal, DT_CENTER);
      Text(b, 179, y, 64, 26, b.size() > 6 ? small_font : body, kTeal, DT_RIGHT);
      Text(L"=", 245, y, 20, 26, body, kMuted, DT_CENTER);
      Text(c, 265, y, w-276, 26, c.size() > 7 ? small_font : title, kGold, DT_RIGHT);
    };
    row(24, L"单格", price.tile_base, price.tile);
    Box(12, 50, w-24, 1, kLine);
    if (price.cells) {
      row(51, area, price.patch_base, price.patch);
    } else {
      Text(L"矿区", 12, 51, 82, 26, small_font, kMuted);
      Text(L"统计中…", 100, 51, w-111, 26, body, kMuted, DT_RIGHT);
    }
  }

  void Toast(std::wstring_view notice, int width) {
    Box(0, 0, width, kToastHeight, kLine);
    Box(1, 1, width - 2, kToastHeight - 2, kBase);
    Box(0, 0, 4, kToastHeight, kTeal);
    Text(notice, 14, 0, width - 24, kToastHeight, body, kText);
  }

  void Button(OverlayBox b, std::wstring_view label, bool hover,
              COLORREF bg = kLine, COLORREF fg = kText, HFONT font = nullptr) {
    if (hover) {
      Box(b.x, b.y, b.width, b.height, kTeal);
      Box(b.x + 1, b.y + 1, b.width - 2, b.height - 2, RGB(32, 82, 88));
      fg = kText;
    } else {
      Box(b.x, b.y, b.width, b.height, bg);
    }
    Text(label, b.x + 4, b.y, b.width - 8, b.height, font ? font : small_font,
         fg, DT_CENTER);
  }

  void Header(const OverlayFrame& f) {
    const auto& l = f.layout;
    const auto hot = f.hover.kind;
    const int w = l.W();
    Box(0, 0, w, l.H(), RGB(78, 108, 124));
    Box(1, 1, w - 2, l.H() - 2, kInk);
    Box(1, 1, w - 2, 43, kBase);
    Box(12, 9, 44, 27, kTeal);
    Text(L"MO", 12, 9, 44, 27, title, kInk, DT_CENTER);
    Text(L"战术面板", 67, 0, 88, 45, title, kText);
    if (w >= 525) Text(L"7.40.38", 155, 1, 68, 44, small_font, kMuted);
    if (w >= 670) {
      for (int i = -1; i <= 1; ++i)
        Box(w / 2 - 48, 22 + i * 4, 38, 1,
            hot == Control::Title ? kTeal : kLine);
    }
    auto top = [&](Control c, const wchar_t* label) {
      Button(
          l.Top(c), label, hot == c,
          c == Control::Close ? RGB(72, 48, 53) : RGB(32, 51, 65),
          c == Control::Close ? RGB(255, 199, 190) : kText,
          c == Control::Smaller || c == Control::Larger ? title : small_font);
    };
    top(Control::Smaller, L"−");
    top(Control::Larger, L"＋");
    top(Control::Reset, L"复位");
    top(Control::Dock, L"折叠");
    top(Control::Close, L"关闭");
    constexpr std::array tabs{L"功能", L"科技库", L"单位详情", L"生产监控"};
    constexpr std::array wide{L"功能开关", L"科技库   Alt+K",
                              L"单位详情   Alt+I", L"生产监控   Alt+Q"};
    for (int i = 0; i < 4; ++i) {
      const auto b = l.Tab(i);
      const bool active = f.tab == i;
      Button(b, w >= 620 ? wide[i] : tabs[i], f.hover == Hit{Control::Tab, i},
             active ? RGB(20, 63, 68) : kBase, active ? kTeal : kMuted, body);
      if (active) Box(b.x, b.y + b.height - 3, b.width, 3, kTeal);
    }
    if (f.tab == 1) {
      const auto b = l.Search();
      Box(b.x, b.y, b.width, b.height, hot == Control::Search ? kTeal : kLine);
      Box(b.x + 1, b.y + 1, b.width - 2, b.height - 2, RGB(6, 15, 23));
      Text(f.search.empty() ? L"搜索名称、ID、类别或阵营" : f.search, b.x + 10,
           b.y, b.width - 48, b.height, body,
           f.search.empty() ? kMuted : kText);
      Button(l.Clear(), L"×", hot == Control::Clear, kLine, kText, title);
      Text(f.subtitle, w - 209, 86, 115, 32, body, kTeal, DT_CENTER);
      Button(l.Refresh(), L"刷新 F5", hot == Control::Refresh);
      const std::wstring* names[]{&f.scope, &f.kind_filter, &f.owner_filter};
      for (int i = 0; i < 3; ++i) {
        const auto filter = l.Filter(i);
        Button(filter, L"", f.hover == Hit{Control::Filter, i},
               f.dropdown == i ? RGB(32, 82, 88) : kLine);
        Text(*names[i], filter.x + 10, filter.y, filter.width - 34,
             filter.height, small_font, kText);
        Text(f.dropdown == i ? L"▲" : L"▼", filter.x + filter.width - 24,
             filter.y, 20, filter.height, small_font, kTeal);
      }
    } else if (f.tab == 0 && l.Columns(0) == 2 && !f.Scrolls()) {
      Text(L"常用功能与战场显示", 17, 83, w / 2 - 30, 36, body, kTeal);
      Text(L"操作、阵营与布阵", l.Row(0, l.Lines(0), false).x + 5, 83,
           w / 2 - 30, 36, body, kTeal);
    } else {
      Text(f.subtitle, 16, 82, w - 32, 38, body, kText);
    }
  }

  void Rows(const OverlayFrame& f) {
    const auto& l = f.layout;
    if (f.rows.empty()) {
      constexpr std::array empty{L"暂无可用功能", L"没有匹配的科技",
                                 L"请在地图上选择单位", L"当前生产队列空闲"};
      Text(empty[f.tab], 10, l.ListY(f.tab), l.W() - 20,
           l.ListEnd(f.tab) - l.ListY(f.tab), body, kMuted, DT_CENTER);
      return;
    }
    for (int i = 0; i < static_cast<int>(f.rows.size()); ++i) {
      const auto& row = f.rows[i];
      const bool selected = f.cursor == i;
      const bool hovered = f.hover == Hit{Control::Row, i};
      const auto [x, y, w, h] = l.Row(f.tab, i, f.Scrolls());
      const auto base = i % 2 ? kBase : RGB(23, 38, 51);
      Box(x, y, w, h,
          hovered    ? RGB(37, 76, 86)
          : selected ? RGB(59, 53, 38)
                     : base);
      if (selected || hovered) Box(x, y, 3, h, hovered ? kTeal : kGold);
      if (!f.tab) {
        const int key_width = w < 345 ? 57 : 66;
        const int bh = std::min(26, h - 4);
        const int by = y + (h - bh) / 2;
        const bool bound = !row.shortcut.empty();
        if (bound) {
          Box(x + 9, by, key_width, bh, RGB(9, 21, 31));
          Text(row.shortcut, x + 9, by, key_width, bh, small_font, kTeal, DT_CENTER);
        }
        const int label_x = bound ? key_width + 17 : 16;
        const auto mnemonic = MenuInput::HomeWord(f.first + i);
        const bool word = w >= 366 && !mnemonic.empty() && bound;
        Text(row.label, x + label_x, y, w - label_x - (word ? 146 : 67), h,
             w < 336 ? small_font : body, kText);
        if (word)
          Text(mnemonic, x + w - 143, y, 72, h, small_font, kMuted, DT_RIGHT);
        const bool action = row.value == L"执行";
        Box(x + w - 57, by, 49, bh,
            action       ? RGB(40, 64, 82)
            : row.active ? RGB(22, 90, 82)
                         : kLine);
        Text(row.value, x + w - 57, by, 49, bh, small_font,
             action       ? RGB(166, 213, 253)
             : row.active ? kTeal
                          : kMuted,
             DT_CENTER);
        continue;
      }
      const bool field = f.tab == 2 && i;
      const int split = field ? w / 3 : w - (f.tab == 3 ? 166 : 124);
      Text(row.label, x + 12, y, split - 20, h, body,
           field      ? kMuted
           : selected ? kGold
                      : kText);
      Text(row.value, x + split, y, w - split - 12, h, body,
           row.active ? kTeal
           : field    ? kText
                      : kMuted,
           DT_RIGHT);
      if (row.progress >= 0) {
        Box(x, y + h - 3, w, 3, kLine);
        Box(x, y + h - 3, w * std::clamp(row.progress, 0, 100) / 100, 3, kTeal);
      }
    }
    if (f.Scrolls()) {
      const auto t = l.Track(f.tab);
      const auto thumb = l.Thumb(f.tab, f.first, f.total);
      Box(t.x + 4, t.y, t.width - 8, t.height, kLine);
      Box(thumb.x + 2, thumb.y, thumb.width - 4, thumb.height,
          f.hover.kind == Control::Thumb ? kGold : kTeal);
    }
  }

  void Footer(const OverlayFrame& f) {
    const auto& l = f.layout;
    const auto hot = f.hover.kind;
    const int w = l.W(), h = l.H();
    if (f.tab == 1) {
      Box(12, h - 150, w - 24, 78, kBase);
      Text(f.stats, 20, h - 149, w - (f.detail_button.empty() ? 40 : 138), 25,
           small_font, kTeal);
      Text(f.owners, 20, h - 124, w - 40, 25, small_font, kText);
      Text(f.requirements, 20, h - 99, w - 40, 25, small_font, kText);
      if (!f.detail_button.empty())
        Button(l.Details(), f.detail_button, hot == Control::Details);
      Button(l.Action(), f.action.empty() ? L"未选择科技" : f.action,
             !f.action.empty() && hot == Control::Action,
             f.action.empty() ? kLine : kTeal, f.action.empty() ? kMuted : kInk,
             body);
    }
    const bool units = f.tab == 2;
    if (f.Scrolls() || units || f.tab == 1) {
      const bool can_prev = units ? f.position > 0 : f.first > 0;
      const bool can_next =
          units ? f.position + 1 < f.total
                : f.first + static_cast<int>(f.rows.size()) < f.total;
      Button(l.Prev(), units ? L"上一个" : L"上一页",
             can_prev && hot == Control::Previous, can_prev ? kLine : kBase,
             can_prev ? kText : kMuted);
      Button(l.Next(), units ? L"下一个" : L"下一页",
             can_next && hot == Control::Next, can_next ? kLine : kBase,
             can_next ? kText : kMuted);
    }
    if (units && !f.action.empty()) {
      const auto b = l.Action();
      Button(b, f.action, hot == Control::Action, kTeal, kInk, body);
      Text(f.dropdown < 0 ? L"▲" : L"▼", b.x + b.width - 26, b.y, 20,
           b.height, small_font, kInk, DT_CENTER);
    } else if (f.tab != 1) {
      auto b = l.Action();
      std::wstring center;
      if (units)
        center = std::format(L"单位  {} / {}", f.total ? f.position + 1 : 0,
                             f.total);
      else if (f.Scrolls())
        center = std::format(L"{} – {}  /  {}", f.first + 1,
                             f.first + f.rows.size(), f.total);
      else
        center = f.tab == 0
                     ? L"点击整行操作    ·    常用快捷键在面板隐藏时也可使用"
                     : f.summary;
      if (!f.Scrolls() && !units) {
        b.x = 12;
        b.width = w - 24;
      }
      Text(center, b.x, b.y, b.width, b.height, small_font, kMuted, DT_CENTER);
    }
    if (!f.notice.empty()) Box(2, h - 29, w - 30, 27, RGB(54, 46, 32));
    std::wstring_view hint = f.footer;
    if (hot == Control::Dock) hint = L"折叠为 MO 按钮，点击重新展开";
    if (hot == Control::Close) hint = L"关闭面板  Esc    ·    快捷键仍然有效";
    if (hot == Control::Reset || hot == Control::Title)
      hint = L"拖动标题栏移动，双击恢复默认位置和大小";
    if (hot == Control::Grip || hot == Control::Smaller ||
        hot == Control::Larger)
      hint = L"拖动右下角自由调整，或点击 − / ＋ 逐级缩放";
    if (hot == Control::Filter)
      hint = L"点击直接选择    ·    滚轮浏览    ·    右键收起";
    const int focused = hot == Control::Row ? f.hover.index : f.cursor;
    if (!f.tab && (hot == Control::Row || hot == Control::None) &&
        focused >= 0 && focused < std::ssize(f.rows)) {
      const auto& row = f.rows[focused];
      const auto tip = MenuInput::HomeHint(f.first + focused);
      if (!tip.empty()) hint = tip;
      else if (hot == Control::Row)
        hint = row.shortcut.empty() ? L"点击整行操作" : L"点击整行或使用快捷键";
    }
    if (!f.notice.empty()) hint = f.notice;
    Text(hint, 12, h - 30, w - 40, 28, small_font,
         f.notice.empty() ? kMuted : kGold, DT_CENTER);
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j <= i; ++j)
        Box(w - 9 - 5 * j, h - 9 - 5 * (i - j), 3, 3,
            hot == Control::Grip ? kGold : kTeal);
    if (f.dropdown < 0) return;
    int n = static_cast<int>(f.choices.size());
    auto top = f.Choice(0);
    Box(top.x - 2, top.y - 2, top.width + 4, (n + (f.drop_count > n)) * 28 + 4,
        kTeal);
    for (int i = 0; i < n; ++i) {
      int index = f.drop_first + i;
      auto b = f.Choice(i);
      Button(b, f.choices[i], f.hover == Hit{Control::Choice, index},
             f.drop_selected == index ? RGB(24, 83, 79) : kBase,
             f.drop_selected == index ? kTeal : kText);
    }
    if (f.drop_count > n) {
      auto b = f.Choice(n);
      int half = b.width / 2;
      Button({b.x, b.y, half, 28}, L"▲ 上一组",
             f.hover == Hit{Control::DropPage, -1});
      Button({b.x + half, b.y, b.width - half, 28}, L"下一组 ▼",
             f.hover == Hit{Control::DropPage, 1});
    }
  }
};

Masks GameMasks() {
  using yrpp::Drawing;
  return {static_cast<uint16_t>(Drawing::RGB_To_Int(255, 0, 0)),
          static_cast<uint16_t>(Drawing::RGB_To_Int(0, 255, 0)),
          static_cast<uint16_t>(Drawing::RGB_To_Int(0, 0, 255))};
}

disguise::Label MakeAlert(std::wstring_view text, COLORREF face, bool crate = false) {
  disguise::Label label;
  constexpr int w = disguise::Label::width, h = disguise::Label::height;
  label.accent = static_cast<uint16_t>(((GetRValue(face) >> 3) << 11) |
      ((GetGValue(face) >> 2) << 5) | (GetBValue(face) >> 3));
  Panel panel;
  if (const auto* pixels = panel.Begin(kRgb565, w, h)) {
    panel.Box(0, 0, w, h, kInk);
    const int inset = crate ? (w - disguise::Label::crate_width) / 2 : 0;
    panel.Box(2 + inset, 2, w - 4 - 2 * inset, h - 4, face);
    panel.Text(text, 2, 0, w - 4, h, panel.title, RGB(9, 15, 22), DT_CENTER);
    if (GdiFlush() && panel.ok) {
      std::memcpy(label.pixels.data(), pixels, label.pixels.size() * sizeof(uint16_t));
      return label;
    }
  }
  for (int y = 2; y < h - 2; ++y)
    for (int x = 2; x < w - 2; ++x)
      if (x < 23 || x >= 27 || y < 5 || (y >= 16 && y < 18) || y > 21)
        label.pixels[y*w+x] = label.accent;
  return label;
}

}

intent::FundsPanel intent::FundsTable(std::span<const funds::Row> players,
                                      int view_width, int view_height,
                                      overview::Context context) {
  if (players.empty() || players.size() > 64 || view_width < 224 || view_height < 150)
    return {};
  using enum overview::Action;
  constexpr int title = FundsPanel::title, header = FundsPanel::header, row = FundsPanel::row;
  const int limit = (view_height - FundsPanel::top - FundsPanel::margin - header - 1) / row;
  if (limit <= 0) return {};
  const int count = int(players.size());
  const int columns = (count + limit - 1) / limit;
  const int rows = (count + columns - 1) / columns;
  Panel panel;
  if (!panel.dc || !panel.small_font || !SelectObject(panel.dc, panel.small_font)) return {};
  int power_width = 86;
  std::vector<std::wstring> power;
  power.reserve(count);
  for (const auto& p : players) {
    const auto& text = power.emplace_back(std::format(L"{}/{}", p.output, p.drain));
    SIZE extent{};
    if (!GetTextExtentPoint32W(panel.dc, text.data(), int(text.size()), &extent)) return {};
    power_width = std::max(power_width, int(extent.cx) + 4);
  }
  const int column = std::min(328 + power_width, (view_width - 2 * FundsPanel::margin) / columns) & ~1;
  if (column < 192) return {};
  const int width = columns * column, height = header + rows * row + 1;
  const auto* bits = static_cast<const uint16_t*>(panel.Begin(kRgb565, width, height));
  if (!bits) return {};
  FundsPanel result;
  result.width = width;
  result.height = height;
  result.column = column;
  result.rows = rows;
  result.context = context;
  result.buttons.reserve(players.size());
  panel.Box(0, 0, width, height, kLine);
  panel.Box(1, 1, width - 2, title - 1, RGB(25, 45, 60));
  for (int dy : {9, 14, 19})
    for (int dx : {8, 13}) panel.Box(dx, dy, 2, 2, kMuted);
  panel.Text(L"玩家概览", 22, 0, 68, title, panel.body, kText);
  const auto proxy = result.Toggle();
  if (width >= 330)
    panel.Text(L"拖动表头移动  ·  Alt+P", 100, 0, proxy.x - 108, title, panel.small_font, kMuted, DT_RIGHT);
  panel.Box(proxy.x, proxy.y, proxy.width, proxy.height, context.proxy ? RGB(22, 90, 82) : kLine);
  panel.Box(proxy.x, proxy.y, 3, proxy.height, context.proxy ? kTeal : kMuted);
  panel.Text(context.proxy ? L"Proxy  开" : L"Proxy  关", proxy.x, proxy.y, proxy.width, proxy.height,
             panel.body, context.proxy ? kTeal : kText, DT_CENTER);
  for (int c = 0; c < columns; ++c) {
    const int x = c * column;
    panel.Box(x + 1, title, column - 2, header - title - 1, kInk);
    const int status = x + column - 42 - FundsPanel::action_width - 4;
    const int power_left = status - 6 - power_width;
    const bool totals = power_left - x >= 154;
    const int money_right = totals ? power_left - 10 : status - 6;
    const bool compact = money_right - x < 144;
    const int label_width = compact ? 30 : 70;
    constexpr int labels = header - title;
    panel.Text(compact ? L"号" : L"参战方", x + 8, title, label_width - 8, labels, panel.small_font, kMuted);
    panel.Text(compact ? L"资金" : L"可用资金", x + label_width, title,
               money_right - x - label_width, labels, panel.small_font, kGold, DT_RIGHT);
    if (totals)
      panel.Text(L"供电 / 耗电", power_left, title, power_width, labels, panel.small_font, kMuted, DT_RIGHT);
    panel.Text(totals ? L"状态" : L"电力", status, title, 38, labels, panel.small_font, kMuted, DT_CENTER);
    const auto button = result.Player(c * rows);
    panel.Text(L"操作", button.x, title, button.width, labels, panel.small_font, kMuted, DT_CENTER);
    for (int r = 0; r < rows; ++r) {
      const int y = header + row * r, index = c * rows + r;
      panel.Box(x + 1, y, column - 2, row, r % 2 ? kBase : RGB(23, 38, 51));
      if (index >= count) continue;
      const auto& p = players[index];
      const auto color = RGB(p.rgb >> 16, p.rgb >> 8, p.rgb);
      const bool original = context.original ? p.house == context.original : p.self;
      const bool current = context.current ? p.house == context.current : p.self;
      const auto action = result.buttons.emplace_back(overview::ForPlayer(context, p)).action;
      const auto box = result.Player(index);
      const bool back = action == Return || action == Restore;
      const auto* caption = action == Control ? L"接管" : action == Enable ? L"Proxy" :
                            action == Return ? L"归还" : action == Restore ? L"恢复" :
                            original ? L"己方" : L"—";
      if (current) panel.Box(x + 1, y, column - 2, row, RGB(20, 63, 68));
      panel.Box(x + 4, y + 3, 5, row - 6, color);
      panel.Text(std::to_wstring(p.slot), x + 10, y, 22, row, panel.small_font, kMuted, DT_CENTER);
      if (action != None)
        panel.Box(box.x, box.y, box.width, box.height, back ? RGB(93, 65, 30) :
                  action == Control ? RGB(25, 77, 78) : RGB(43, 65, 83));
      panel.Text(caption, box.x, box.y, box.width, box.height, panel.small_font,
                 back ? kGold : action == Control || original ? kTeal : action == None ? kMuted : kText,
                 DT_CENTER);
      const auto* tag = p.defeated ? L"败" : original ? L"我" : p.ai ? L"AI" : L"玩家";
      const bool urgent = !p.defeated && (p.blackout || p.LowPower());
      const auto accent = p.blackout ? RGB(255, 205, 112) : RGB(255, 129, 112);
      if (urgent)
        panel.Box(status, y + 2, 38, row - 4, p.blackout ? RGB(85, 58, 28) : RGB(99, 38, 39));
      const auto* state = p.defeated ? L"—" : p.blackout ? L"停电" : p.LowPower() ? L"缺电" : L"正常";
      panel.Text(state, status, y, 38, row, panel.small_font,
                 urgent ? accent : p.defeated ? kMuted : kTeal, DT_CENTER);
      if (totals)
        panel.Text(power[index], power_left, y, power_width, row, panel.small_font,
                   urgent ? accent : p.defeated ? kMuted : kText, DT_RIGHT);
      std::wstring money = std::to_wstring(p.money);
      for (int i = int(money.size()) - 3; i > (p.money < 0 ? 1 : 0); i -= 3)
        money.insert(i, 1, L',');
      const auto font = money.size() > 9 ? panel.small_font : panel.body;
      SIZE extent{};
      if (!SelectObject(panel.dc, font) ||
          !GetTextExtentPoint32W(panel.dc, money.data(), int(money.size()), &extent)) return {};
      const int space = std::min(int(extent.cx) + 2, money_right - x - 32);
      const int name_width = money_right - x - 77 - space;
      if (money_right - space >= x + 65)
        panel.Text(tag, x + 32, y, 32, row, panel.small_font, original ? kTeal : kMuted, DT_CENTER);
      if (name_width >= 16)
        panel.Text(p.name, x + 69, y, name_width, row, panel.body,
                   p.defeated ? kMuted : current ? kTeal : kText);
      panel.Text(money, money_right - space, y, space, row, font,
                 p.defeated ? kMuted : kGold, DT_RIGHT);
    }
  }
  if (!GdiFlush() || !panel.ok) return {};
  result.pixels.assign(bits, bits + width * height);
  return result;
}

intent::Banner intent::WarningBanner(std::wstring_view text, bool danger) {
  Banner result;
  if (text.empty()) return result;
  Panel panel;
  constexpr int height = Banner::height;
  SIZE extent{};
  text = text.substr(0, 256);
  if (!panel.dc || !panel.body || !SelectObject(panel.dc, panel.body) ||
      !GetTextExtentPoint32W(panel.dc, text.data(), int(text.size()), &extent)) return {};
  const int width = std::clamp(int(extent.cx) + 16, 60, 400);
  if (const auto* bits = panel.Begin(kRgb565, width, height)) {
    const auto accent = danger ? RGB(255, 117, 92) : kGold;
    panel.Box(0, 0, width, height, kInk);
    panel.Box(0, 1, 3, height - 2, accent);
    panel.Text(text, 8, 0, width - 12, height, panel.body, accent);
    BITMAP bitmap{};
    if (GdiFlush() && panel.ok && GetObjectW(panel.bitmap, sizeof(bitmap), &bitmap) &&
        bitmap.bmWidthBytes >= width * 2) {
      result.width = width;
      result.pixels.resize(width * height);
      const auto* row = static_cast<const uint8_t*>(bits);
      for (int y = 0; y < height; ++y, row += bitmap.bmWidthBytes)
        std::memcpy(result.pixels.data() + y * width, row, width * sizeof(uint16_t));
    }
  }
  return result;
}

const disguise::Label& disguise::GetLabel(Role role) {
  static const Label spy = MakeAlert(L"间谍", RGB(255, 231, 45));
  static const Label other = MakeAlert(L"伪装", RGB(255, 171, 53));
  static const Label bomb = MakeAlert(L"爆破", RGB(255, 125, 78));
  static const Label parasite = MakeAlert(L"寄生", RGB(255, 135, 152));
  static const Label tunnel = MakeAlert(L"钻地", RGB(255, 195, 95));
  static const Label pillbox = MakeAlert(L"地堡", RGB(255, 170, 68));
  static const Label landing = MakeAlert(L"登陆", RGB(83, 223, 255));
  static const Label trap{.accent = 0xFDC0, .compact = true};
  switch (role) {
    case Role::Spy: return spy;
    case Role::Demolition: return bomb;
    case Role::Parasite: return parasite;
    case Role::Tunnel: return tunnel;
    case Role::Trap: return trap;
    case Role::Pillbox: return pillbox;
    case Role::Landing: return landing;
    default: return other;
  }
}

const disguise::Label& crate::GetLabel(Kind kind) {
  struct Style { const wchar_t* glyph; COLORREF fill; };
  static constexpr Style styles[] = {
      {L"金", RGB(255, 204, 74)},   {L"攻", RGB(255, 121, 100)},
      {L"防", RGB(106, 187, 255)},  {L"速", RGB(102, 239, 179)},
      {L"星", RGB(255, 234, 100)},  {L"医", RGB(143, 244, 115)},
      {L"兵", RGB(201, 166, 255)},  {L"视", RGB(93, 226, 249)},
      {L"隐", RGB(156, 205, 249)},  {L"盾", RGB(255, 166, 220)},
      {L"暗", RGB(194, 169, 205)},  {L"危", RGB(255, 91, 78)},
      {L"随", RGB(211, 226, 235)},  {L"？", RGB(199, 200, 216)}};
  static_assert(std::size(styles) == static_cast<size_t>(Kind::Count));
  static std::array<disguise::Label, std::size(styles)> labels{};
  const size_t i = kind < Kind::Count ? static_cast<size_t>(kind) :
                                      static_cast<size_t>(Kind::Other);
  auto& label = labels[i];
  if (!label.crate) {
    label = MakeAlert(styles[i].glyph, styles[i].fill, true);
    label.crate = true;
  }
  return label;
}

const disguise::Label& disguise::LandingLabel(int seconds) {
  static std::array<Label, kLandingSeconds> labels{};
  const int n = std::clamp(seconds, 1, kLandingSeconds);
  auto& label = labels[n - 1];
  if (!label.countdown) {
    label = MakeAlert(std::format(L"艇{}", n), RGB(255, 184, 72));
    label.countdown = true;
  }
  return label;
}

std::vector<uint16_t> OverlayCanvas::Rasterize(const OverlayFrame& frame,
                                               uint16_t red_mask,
                                               uint16_t green_mask,
                                               uint16_t blue_mask) {
  const Masks masks{red_mask, green_mask, blue_mask};
  if (masks != kRgb565 && masks != kRgb555) return {};
  if (!frame.layout.Valid() || frame.tab < 0 || frame.tab > 3) return {};
  const int width = frame.PixelWidth(), height = frame.PixelHeight();
  Panel panel;
  const void* bits = panel.Begin(masks, width, height);
  if (!bits) return {};
  if (frame.ore_tip) {
    panel.OreTip(*frame.ore_tip);
  } else if (frame.docked) {
    panel.Button({0, 0, width, height}, L"MO  ›", false, kTeal, kInk,
                 panel.title);
  } else if (frame.toast) {
    panel.Toast(frame.notice, width);
  } else {
    if (!SetMapMode(panel.dc, MM_ANISOTROPIC) ||
        !SetWindowExtEx(panel.dc, frame.layout.W(), frame.layout.H(),
                        nullptr) ||
        !SetViewportExtEx(panel.dc, width, height, nullptr))
      return {};
    panel.Header(frame);
    panel.Rows(frame);
    panel.Footer(frame);
  }
  if (!GdiFlush() || !panel.ok) return {};
  std::vector<uint16_t> pixels(static_cast<size_t>(width) * height);
  std::memcpy(pixels.data(), bits, pixels.size() * sizeof(uint16_t));
  return pixels;
}

void OverlayCanvas::Prepare(const OverlayFrame& frame) {
  const auto masks = GameMasks();
  if (masks_ == masks && frame_ && *frame_ == frame) return;
  pixels_.clear();
  frame_.reset();
  auto pixels = Rasterize(frame, masks[0], masks[1], masks[2]);
  if (pixels.empty()) return;
  frame_ = frame;
  masks_ = masks;
  pixels_ = std::move(pixels);
}

bool OverlayCanvas::Draw(yrpp::DSurface* surface, int x, int y) const noexcept {
  static_assert(sizeof(yrpp::DSurface) == 0x24);
  if (!frame_ || x < 0 || y < 0 || !surface || !surface->IsDSurface() ||
      !surface->VideoSurfacePtr || !surface->VideoSurfaceDescription) {
    return false;
  }
  const int rows = frame_->PixelHeight(), columns = frame_->PixelWidth();
  if (pixels_.size() != static_cast<size_t>(rows) * columns) return false;
  const int width = surface->GetWidth();
  const int height = surface->GetHeight();
  if (width < x + columns || height < y + rows || width > 16384 ||
      height > 16384) {
    return false;
  }
  auto* bits = static_cast<uint8_t*>(surface->Lock(0, 0));
  if (!bits) return false;
  bool painted = false;
  const int pitch = surface->GetPitch();
  const auto& desc = *surface->VideoSurfaceDescription;
  const auto& format = desc.ddpfPixelFormat;
  if (surface->GetBytesPerPixel() == 2 && format.dwRGBBitCount == 16 &&
      format.dwRBitMask == masks_[0] && format.dwGBitMask == masks_[1] &&
      format.dwBBitMask == masks_[2] && pitch >= width * 2 && pitch <= 65536 &&
      pitch % 2 == 0 && desc.dwWidth >= static_cast<DWORD>(x + columns) &&
      desc.dwHeight >= static_cast<DWORD>(y + rows)) {
    for (int row = 0; row < rows; ++row) {
      const int offset = (row + y) * pitch + x * 2;
      std::memcpy(bits + offset, pixels_.data() + row * columns,
                  columns * sizeof(uint16_t));
    }
    painted = true;
  }
  surface->Unlock();
  return painted;
}

}
