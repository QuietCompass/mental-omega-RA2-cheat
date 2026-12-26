#include "backend/features/intent_lines.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

namespace yrtr::backend::features::intent {

void Append(std::vector<Line>& lines, Point from, const Point* attack,
            const Point* move) {
  if (attack && *attack == from) attack = nullptr;
  if (move && *move == from) move = nullptr;
  if (attack && move && *attack == *move) {
    lines.push_back({from, *attack, Kind::Both});
    return;
  }
  if (move) lines.push_back({from, *move, Kind::Move});
  if (attack) lines.push_back({from, *attack, Kind::Attack});
}

namespace {

bool Clip(double origin, double delta, int low, int high, double& first,
          double& last) noexcept {
  if (delta == 0) return origin >= low && origin <= high;
  double a = (low - origin) / delta, b = (high - origin) / delta;
  if (a > b) std::swap(a, b);
  first = std::max(first, a);
  last = std::min(last, b);
  return first <= last;
}

struct Painter {
  uint16_t* bits;
  int stride, left, top, right, bottom;
  uint16_t shadow, cyan, red;

  void Dot(int x, int y, uint16_t color) const noexcept {
    if (x >= left && x <= right && y >= top && y <= bottom)
      bits[y * stride + x] = color;
  }

  void Stroke(Point a, Point b, Kind kind, bool outline, int phase,
              bool solid = false) const noexcept {
    int x = a.x, y = a.y;
    const int dx = std::abs(b.x - x), sx = x < b.x ? 1 : -1;
    const int dy = -std::abs(b.y - y), sy = y < b.y ? 1 : -1;
    int err = dx + dy;
    for (;;) {
      const bool dash = solid || phase++ % 13 < 8;
      if (kind != Kind::Move || dash) {
        if (outline) {
          Dot(x - 1, y, shadow);
          Dot(x + 1, y, shadow);
          Dot(x, y - 1, shadow);
          Dot(x, y + 1, shadow);
        } else {
          Dot(x, y, kind == Kind::Attack || (kind == Kind::Both && dash) ? red : cyan);
        }
      }
      if (x == b.x && y == b.y) break;
      const int twice = 2 * err;
      if (twice >= dy) { err += dy; x += sx; }
      if (twice <= dx) { err += dx; y += sy; }
    }
  }

  void Draw(const Line& line, Point camera) const noexcept {
    const double x = double(line.from.x) - camera.x + left;
    const double y = double(line.from.y) - camera.y + top;
    const double dx = double(line.to.x) - line.from.x;
    const double dy = double(line.to.y) - line.from.y;
    double start = 0., end = 1.;
    if (!Clip(x, dx, left, right, start, end) ||
        !Clip(y, dy, top, bottom, start, end)) return;
    auto at = [&](double t) {
      return Point{static_cast<int>(std::lround(x + dx * t)),
                   static_cast<int>(std::lround(y + dy * t))};
    };
    const Point a = at(start), b = at(end);
    if (a == b) return;
    const double length = std::hypot(dx, dy);
    if (length < 1) return;
    const double ux = dx / length, uy = dy / length;
    const int phase = static_cast<int>(std::fmod(
        start * std::max(std::abs(dx), std::abs(dy)), 13.));
    const auto head = [&](int side) {
      return Point{b.x - int(std::lround(ux * 8 + side * uy * 4)),
                   b.y - int(std::lround(uy * 8 - side * ux * 4))};
    };
    for (bool outline : {true, false}) {
      Stroke(a, b, line.kind, outline, phase);
      if (length * (end - start) < 12.) continue;
      const auto tip = line.kind == Kind::Move ? Kind::Move : Kind::Attack;
      Stroke(b, head(1), tip, outline, 0, true);
      Stroke(b, head(-1), tip, outline, 0, true);
    }
  }
};

uint16_t AlertColor(uint16_t pixel, bool rgb565) noexcept {
  return rgb565 ? pixel : static_cast<uint16_t>(((pixel & 0xFFC0) >> 1) | (pixel & 31));
}

void PaintAlerts(const Painter& painter, Point camera, bool rgb565,
                 std::span<const disguise::Badge> alerts) noexcept {
  if (alerts.empty()) return;
  using Label = disguise::Label;
  constexpr int h = Label::height;
  struct Plate { int x, y; const Label* label; };
  std::array<Plate, 64> plates;
  int used = 0;
  const auto flush = [&] {
    for (int i = 0; i < used; ++i) {
      const auto& plate = plates[i];
      const int w = plate.label->Width();
      const int inset = (Label::width - w) / 2;
      for (int row = 0; row < h; ++row) {
        const int cut = std::max(0, 3 - std::min(row, h - row - 1));
        for (int col = cut; col < w - cut; ++col)
          painter.Dot(plate.x + col, plate.y + row,
                      AlertColor(plate.label->pixels[row*Label::width + inset + col], rgb565));
      }
    }
    used = 0;
  };
  for (const auto& alert : alerts) {
    const int64_t sx = int64_t(alert.x) - camera.x + painter.left;
    const int64_t sy = int64_t(alert.y) - camera.y + painter.top;
    if (!alert.label) continue;
    const bool outside = sx < painter.left || sx > painter.right ||
                         sy < painter.top || sy > painter.bottom;
    if (outside && !alert.label->countdown) continue;
    const int x = static_cast<int>(std::clamp<int64_t>(sx, painter.left, painter.right));
    const int y = static_cast<int>(std::clamp<int64_t>(sy, painter.top, painter.bottom));
    const uint16_t color = AlertColor(alert.label->accent, rgb565);
    if (alert.label->compact) {
      for (int row = 0; row <= 17; ++row) {
        const int half = row * 3 / 5;
        for (int dx = -half; dx <= half; ++dx) {
          const bool mark = std::abs(dx) <= 1 &&
              ((row >= 5 && row <= 10) || row == 12 || row == 13);
          painter.Dot(x + dx, y + row - 10, mark || row == 17 ||
                      std::abs(dx) == half ? painter.shadow : color);
        }
      }
      continue;
    }
    const int w = alert.label->Width();
    const bool crate = alert.label->crate;
    if (!crate) {
      for (int side : {-1, 1}) {
        for (int dy = -5; dy <= 5; ++dy) {
          for (int i = -1; i <= 3; ++i) {
            const bool edge = i == -1 || i == 3 || std::abs(dy) == 5;
            painter.Dot(x + side * (9 + std::abs(dy)*2/3 + i), y - 2 + dy,
                        edge ? painter.shadow : color);
          }
        }
      }
    }

    const auto left = [&](int dx) {
      return std::clamp(x - w/2 + dx, painter.left,
                        std::max(painter.left, painter.right - w + 1));
    };
    const int lift = crate ? 48 : 66;
    const bool below = y - lift < painter.top;
    const int top = outside ? std::clamp(y - h/2, painter.top + 11,
        std::max(painter.top + 11, painter.bottom - h - 10)) :
        (below ? y + 16 : y - lift);
    int px = left(0), py = std::clamp(top, painter.top,
        std::max(painter.top, painter.bottom - h + 1));
    bool placed = false;
    for (int level = 0; level < 3 && !placed; ++level) {
      const int ty = top + (below ? 1 : -1) * level * (h + 3);
      if (ty < painter.top || ty + h - 1 > painter.bottom) break;
      for (int dx : {0, w + 3, -w - 3}) {
        const int tx = left(dx + (outside && sx != x ? (sx < x ? 38 : -38) : 0));
        if (std::any_of(plates.begin(), plates.begin() + used, [&](const Plate& p) {
              return tx < p.x + p.label->Width() + 2 && p.x < tx + w + 2 &&
                     std::abs(ty-p.y) < h + 2;
            })) continue;
        px = tx;
        py = ty;
        placed = true;
        break;
      }
    }
    if (!placed && used) continue;

    if (outside) {
      const int dx = (sx > x) - (sx < x), dy = (sy > y) - (sy < y);
      for (int d = 0; d <= 9; ++d)
        for (int i = -d/2; i <= d/2; ++i)
          painter.Dot(x - dx*d + dy*i, y - dy*d - dx*i,
                      std::abs(i) == d/2 ? painter.shadow : color);
      plates[used++] = {px, py, alert.label};
      if (used == std::ssize(plates)) flush();
      continue;
    }
    const int dir = below ? -1 : 1;
    const int join = below ? py : py + h - 1;
    const int tip = below ? y + 7 : y - (crate ? 13 : 31);
    const int start = std::clamp(x, px + 8, px + w - 9);
    const int steps = std::max(1, std::max(std::abs(start - x), std::abs(join - tip)));
    for (int pass = 0; pass < 2; ++pass) {
      const int r = pass ? 0 : 1;
      const auto ink = pass ? color : painter.shadow;
      if (start != x || std::abs(tip - join) > 10) {
        for (int step = 0; step <= steps; ++step) {
          const int cx = start + (x-start)*step/steps;
          const int cy = join + (tip-join)*step/steps;
          for (int i = -r; i <= r; ++i)
            for (int j = -r; j <= r; ++j) painter.Dot(cx+i,cy+j,ink);
        }
      }
      for (int row = 0; row < 9; ++row) {
        const int half = row*3/4 + r;
        for (int dx = -half; dx <= half; ++dx)
          painter.Dot(x + dx, tip - dir*row, ink);
      }
    }
    plates[used++] = {px,py,alert.label};
    if (used == std::ssize(plates)) flush();
  }
  flush();
}

void PaintFunds(const Painter& screen, bool rgb565, const FundsPanel& table,
                OverlayBox bounds) noexcept {
  for (int j = 0; j < bounds.height; ++j) {
    const auto* row = table.pixels.data() + j * bounds.width;
    auto* dest = screen.bits + (bounds.y + j) * screen.stride + bounds.x;
    if (rgb565) std::copy_n(row, bounds.width, dest);
    else for (int i = 0; i < bounds.width; ++i) dest[i] = AlertColor(row[i], false);
  }
}

void PaintWarnings(const Painter& screen, Point camera, bool rgb565,
                   std::span<const WarningPin> warnings, OverlayBox funds) noexcept {
  if (warnings.empty()) return;
  struct Plate { int x, y; const Banner* label; };
  std::array<Plate, 36> occupied{};
  int used = 0;
  constexpr int h = Banner::height;
  for (const auto& pin : warnings) {
    const bool status = pin.radius == 0;
    const uint16_t color = AlertColor(pin.danger ? 0xFB28 : 0xFE49, rgb565);
    int x = screen.right, y = screen.top;
    if (!status) {
      if (pin.radius < 0 || pin.radius > 1360) continue;
      const auto cx = int64_t(pin.at.x) - camera.x + screen.left;
      const auto cy = int64_t(pin.at.y) - camera.y + screen.top;
      if (std::abs(cx) > 65536 || std::abs(cy) > 65536) continue;
      const bool outside = cx < screen.left || cx > screen.right ||
                           cy < screen.top || cy > screen.bottom;
      if (outside && !pin.route && pin.radius < 120 &&
          (cx + pin.radius < screen.left || cx - pin.radius > screen.right ||
           cy + pin.radius/2 < screen.top || cy - pin.radius/2 > screen.bottom)) continue;
      const int sx = int(cx), sy = int(cy);
      x = std::clamp(sx, screen.left, screen.right);
      y = std::clamp(sy, screen.top, screen.bottom);
      if (pin.route) screen.Draw({pin.from, pin.at, Kind::Move}, camera);
      for (int i = -pin.radius; i <= pin.radius; ++i) {
        const int dy = int(std::round(0.5 * std::sqrt(double(pin.radius*pin.radius - i*i))));
        for (int side : {-1, 1}) {
          if (!pin.danger && ((i + pin.radius) / 7) % 2) continue;
          const int py = sy + side * dy;
          screen.Dot(sx+i, py+1, screen.shadow);
          screen.Dot(sx+i, py, color);
        }
      }
      for (int i = -7; i <= 7; ++i) {
        screen.Dot(x+i, y, color);
        screen.Dot(x, y+i, color);
      }
    }
    if (!pin.label || used == int(occupied.size())) continue;
    const auto& label = *pin.label;
    const int w = label.width;
    if (w <= 0 || w > screen.right - screen.left + 1 ||
        label.pixels.size() != size_t(w)*h) continue;
    int left = std::clamp(status ? screen.right - w - 6 : x - w/2,
                          screen.left, screen.right - w + 1);
    const int base = status ? screen.top + 6 + pin.at.y*(h+2) :
        y - h - 10 < screen.top ? y + 10 : y - h - 10;
    const auto overlaps = [&](int top) {
      return funds.width && left + w > funds.x && left < funds.x + funds.width &&
             top + h > funds.y && top < funds.y + funds.height;
    };
    int start = base;
    if (overlaps(base)) {
      const int above = funds.y - h - 4, below = funds.y + funds.height + 4;
      if (funds.x - w - 4 >= screen.left) left = funds.x - w - 4;
      else if (funds.x + funds.width + 4 + w <= screen.right + 1) left = funds.x + funds.width + 4;
      else if (above >= screen.top && (below + h > screen.bottom + 1 || base - above < below - base))
        start = above;
      else start = below;
    }
    for (int offset : {0, 1, -1, 2, -2, 3, -3}) {
      const int top = start + offset*(h+2);
      if (top < screen.top || top + h > screen.bottom + 1 || overlaps(top)) continue;
      if (std::any_of(occupied.begin(), occupied.begin() + used, [&](const Plate& b) {
            return b.x < left + w && b.x + b.label->width > left && std::abs(b.y - top) < h;
          })) continue;
      occupied[used++] = {left, top, &label};
      break;
    }
  }
  for (int n = 0; n < used; ++n) {
    const auto& plate = occupied[n];
    const int w = plate.label->width;
    for (int j = 0; j < h; ++j)
      for (int i = 0; i < w; ++i)
        screen.Dot(plate.x+i, plate.y+j, AlertColor(plate.label->pixels[j*w+i], rgb565));
  }
}

}

void Paint(std::span<uint16_t> surface, int stride, View v, Point camera,
           bool rgb565, std::span<const Line> lines,
           std::span<const Marker> markers,
           std::span<const DecoyMark> badges,
           std::span<const Bar> bars,
           std::span<const disguise::Badge> alerts,
           std::span<const arc::Mark> shells,
           std::span<const WarningPin> warnings, const FundsPanel* table) noexcept {
  if (v.x < 0 || v.y < 0 || v.width <= 0 || v.height <= 0 ||
      stride <= 0 || stride > 32768 || v.width > stride - v.x ||
      v.height > 16384 - v.y ||
      static_cast<size_t>(v.y + v.height) > surface.size() / stride) return;
  auto rgb = [rgb565](int r, int g, int b) {
    return static_cast<uint16_t>(((r >> 3) << (rgb565 ? 11 : 10)) |
        ((g >> (rgb565 ? 2 : 3)) << 5) | (b >> 3));
  };
  const Painter painter{surface.data(), stride, v.x, v.y, v.x + v.width - 1,
                        v.y + v.height - 1, rgb(18, 30, 39),
                        rgb(56, 237, 229), rgb(255, 88, 74)};
  for (const auto& line : lines) painter.Draw(line, camera);
  const auto green = rgb(92, 255, 126);
  const auto amber = rgb(255, 166, 43), yellow = rgb(255, 228, 96);
  for (bool paths : {true, false}) {
    for (const auto& m : shells) {
      using enum arc::Symbol;
      if ((m.kind == Path) != paths) continue;
      const int64_t sx = int64_t(m.x) - camera.x + v.x;
      const int64_t sy = int64_t(m.y) - camera.y + v.y;
      const int r = std::clamp(m.radius, 0, 192);
      const int pad = std::max(r, 32) + 3;
      if (sx < v.x - pad || sx > painter.right + pad ||
          sy < v.y - pad || sy > painter.bottom + pad) continue;
      const int x = int(sx), y = int(sy);
      const auto color = m.kind == Enemy ? painter.red :
          m.kind == Friendly ? painter.cyan : m.kind == Estimate ? amber :
          m.kind == Path ? yellow : m.kind == Aim ? green : rgb(250, 252, 250);
      const auto dot = [&](int dx, int dy, bool shadow) {
        if (shadow) {
          painter.Dot(x+dx-1, y+dy, painter.shadow);
          painter.Dot(x+dx+1, y+dy, painter.shadow);
          painter.Dot(x+dx, y+dy-1, painter.shadow);
          painter.Dot(x+dx, y+dy+1, painter.shadow);
        } else painter.Dot(x+dx, y+dy, color);
      };
      for (bool shadow : {true, false}) {
        if (m.kind == Path) {
          dot(0, 0, shadow);
          dot(1, 0, shadow);
          dot(0, 1, shadow);
          dot(1, 1, shadow);
          continue;
        }
        if (m.kind == Aim) {
          for (int d = -29; d <= 29; ++d) {
            const int h = (30 - std::abs(d)) / 2;
            for (int side : {-1, 1}) {
              dot(d, side*h, shadow);
              dot(d, side*(h+1), shadow);
            }
          }
          continue;
        }
        if (m.kind == Target) {
          for (int d = -11; d <= 11; ++d) {
            if (std::abs(d) < 4) continue;
            dot(d, 0, shadow);
            dot(0, d, shadow);
          }
          continue;
        }
        if (m.kind == Estimate) {
          for (int d = -6; d <= 6; ++d) {
            dot(d, d, shadow);
            dot(-d, d, shadow);
            dot(d+1, d, shadow);
            dot(1-d, d, shadow);
          }
        } else {
          for (int d = -4; d <= 4; ++d) {
            const int h = 4 - std::abs(d);
            dot(d, h, shadow);
            dot(d, -h, shadow);
          }
          dot(0, 0, shadow);
        }
        const int radius = std::max(r, 14);
        for (int d = 0; d <= radius; ++d) {
          const int h = int(std::lround(0.5 * std::sqrt(double(radius*radius - d*d))));
          if (m.scattered && (d/4) % 2) continue;
          for (int a : {-1, 1}) {
            for (int b : {-1, 1}) {
              dot(a*d, b*h, shadow);
              dot(a*d, b*(h+1), shadow);
            }
          }
        }
      }
    }
  }
  for (const auto& bar : bars) {
    const int64_t sx = int64_t(bar.at.x) - camera.x + v.x;
    const int64_t sy = int64_t(bar.at.y) - camera.y + v.y;
    if (sx < v.x || sx > painter.right || sy < v.y || sy > painter.bottom) continue;
    const int x = int(sx), y = int(sy);
    if (bar.state == Gauge::Critical) {
      for (int dx = -6; dx <= 6; ++dx) {
        const int py = y - std::abs(dx)/2;
        for (int d = -2; d <= 2; ++d)
          painter.Dot(x + dx, py + d, std::abs(d) == 2 ? painter.shadow :
                      d < 0 ? rgb(255,211,154) : rgb(255,44,45));
      }
      continue;
    }
    int bar_x = x;
    if (bar.icon) {
      constexpr int w = cameo::Icon::width, h = cameo::Icon::height;
      const int left = x - 45, top = y - h/2;
      bar_x += 17;
      for (int j = -1; j <= h; ++j) {
        for (int i = -1; i <= w; ++i) {
          uint16_t pixel = painter.shadow;
          if (i >= 0 && j >= 0 && i < w && j < h) {
            const auto raw = bar.icon->pixels[j*w+i];
            pixel = rgb565 ? raw : static_cast<uint16_t>(((raw & 0xFFC0) >> 1) | (raw & 31));
          }
          painter.Dot(left+i, top+j, pixel);
        }
      }
    }
    const int filled = std::clamp(bar.step, 0, 54);
    const auto color = bar.state == Gauge::Done ? green :
                       bar.state == Gauge::Paused ? rgb(255,192,43) : painter.cyan;
    for (int dx = -29; dx <= 28; ++dx) {
      for (int dy = -3; dy <= 3; ++dy) {
        auto pixel = painter.shadow;
        if (dx >= -27 && dx < 27 && std::abs(dy) <= 1)
          pixel = dx + 27 < filled ? color : rgb(60,76,89);
        painter.Dot(bar_x + dx, y + dy, pixel);
      }
    }
  }
  for (const auto& marker : markers) {
    const int64_t cx = int64_t(marker.x) - camera.x + v.x;
    const int64_t cy = int64_t(marker.y) - camera.y + v.y;
    if (cx < v.x - 26 || cx >= v.x + v.width + 26 ||
        cy < v.y - 14 || cy >= v.y + v.height + 14) continue;
    const int x = static_cast<int>(cx), y = static_cast<int>(cy);
    const auto color = marker.state == Mark::Blocked ? painter.red :
                       marker.state == Mark::Open ? painter.cyan : green;
    for (int dx = -24; dx <= 24; ++dx) {
      const int dy = (24 - std::abs(dx)) / 2;
      for (int side : {-1, 1}) {
        painter.Dot(x + dx, y + side * (dy + 1), painter.shadow);
        painter.Dot(x + dx, y + side * dy, color);
        if (dy > 0) painter.Dot(x + dx, y + side * (dy - 1), color);
      }
    }
    if (marker.state == Mark::Blocked) {
      for (int i = -4; i <= 4; ++i) {
        painter.Dot(x + i, y + i, color);
        painter.Dot(x + i, y - i, color);
      }
    }
    if (marker.anchor) {
      for (int i = -5; i <= 5; ++i) {
        painter.Dot(x + i, y, rgb(255, 247, 200));
        painter.Dot(x, y + i, rgb(255, 247, 200));
      }
    }
  }

  static constexpr const char* glyph[] = {
      "...##..............",
      "...##.######.######",
      "..##..######.######",
      "..##..##..##.....##",
      ".###..##..##.....##",
      ".###..######.######",
      "####..######.######",
      "####..##...........",
      "#.##..##.....######",
      "..##..#####..######",
      "..##..#####..##..##",
      "..##..##.....##..##",
      "..##..##......####.",
      "..##..######..####.",
      "..##..######...##..",
      "..##..##......####.",
      "..##..##.....######",
      "..##..##....###..##",
  };
  const auto rim = rgb(255, 210, 96), ink = rgb(255, 255, 235);
  const auto face = rgb(190, 21, 47), base = rgb(146, 12, 42);
  for (const auto& roof : badges) {
    const int64_t cx = int64_t(roof.x) - camera.x + v.x;
    const int64_t cy = int64_t(roof.y) - camera.y + v.y;
    const auto anchor = cy - roof.lift;
    if (cx < v.x || cx > painter.right || cy < v.y || anchor > painter.bottom ||
        v.width < 29 || v.height < 32) continue;
    const int x = std::clamp(int(cx), v.x + 14, painter.right - 14);
    const int top = int(std::max<int64_t>(v.y, anchor - 32));
    for (int row = 0; row < 26; ++row) {
      const int edge = std::min(row, 25 - row);
      const int half = 14 - std::max(0, 3 - edge);
      for (int dx = -half; dx <= half; ++dx) {
        const int depth = std::min(edge, half - std::abs(dx));
        painter.Dot(x + dx, top + row, depth == 0 ? painter.shadow :
                    depth == 1 ? rim : row >= 22 ? base : face);
      }
    }
    for (int row = 0; row < 18; ++row)
      for (int col = 0; col < 19; ++col)
        if (glyph[row][col] == '#')
          painter.Dot(x - 9 + col, top + 4 + row, ink);
    for (int i = 0; i <= 6; ++i)
      for (int dx = i - 6; dx <= 6 - i; ++dx)
        painter.Dot(x + (int(cx) - x) * i / 6 + dx, top + 25 + i,
                    std::abs(dx) == 6 - i ? painter.shadow : rim);
  }
  PaintAlerts(painter, camera, rgb565, alerts);
  OverlayBox funds{};
  if (table && table->width > 0 && table->height > 0 &&
      table->pixels.size() == size_t(table->width) * table->height)
    funds = table->Bounds({v.x, v.y, v.width, v.height});
  PaintWarnings(painter, camera, rgb565, warnings, funds);
  if (funds.width) PaintFunds(painter, rgb565, *table, funds);
}

}
