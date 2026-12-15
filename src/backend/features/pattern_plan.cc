#include "backend/features/pattern_plan.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <functional>
#include <unordered_set>
#include "base/windows_shit.h"

namespace yrtr::backend::features::pattern {
namespace {
using coast::Cell;
struct GlyphSurface {
  HDC dc = CreateCompatibleDC(nullptr);
  HBITMAP bitmap = nullptr;
  HFONT font = nullptr;
  ~GlyphSurface() {
    if (dc) DeleteDC(dc);
    if (bitmap) DeleteObject(bitmap);
    if (font) DeleteObject(font);
  }
};
}  // namespace

std::vector<Cell> Heart(int count) {
  if (count <= 0) return {};
  if (count == 1) return {{0,0}};
  // Sample the curve by distance, before snapping to the lattice. Enforce
  // symmetry and de-duplicate after projection so the notch stays centered.
  const int pairs = (count-1)/2;
  struct Arc { double u,v,d; };
  std::vector<Arc> arc;
  for (int i=0; i<=512; ++i) {
    const double a = i * std::numbers::pi / 512;
    const double s = std::sin(a);
    const double u = 8 * s*s*s;
    const double v = .83 * (-13*std::cos(a) + 5*std::cos(2*a) +
                     2*std::cos(3*a) + std::cos(4*a) - 2);
    const double d = arc.empty() ? 0. : arc.back().d +
                     std::hypot(2*(u-arc.back().u), v-arc.back().v);
    arc.push_back({u,v,d});
  }
  for (double scale = std::max(.21, count/64.); scale <= 14.; scale *= 1.09) {
    const int bottom = int(std::lround(arc.back().v*scale));
    const int top = int(std::lround(arc.front().v*scale));
    std::vector<Cell> result{{bottom,bottom}};
    if (count%2 == 0) result.push_back({top,top});
    std::unordered_set<int> keys;
    Cell previous{top,top};
    const double spacing = scale*arc.back().d/(pairs+1);
    for (int i=0; i<pairs; ++i) {
      const double d = arc.back().d*(i+1)/(pairs+1);
      const auto it = std::ranges::lower_bound(arc,d,{},&Arc::d);
      const int cx = int(std::lround(scale*(it->v+it->u)));
      const int cy = int(std::lround(scale*(it->v-it->u)));
      Cell best{};
      double error = 3.;
      for (int x = cx-1; x <= cx+1; ++x)
        for (int y = cy-1; y <= cy+1; ++y) {
          if (x<=y || std::abs(x)>255 || std::abs(y)>255 ||
              (x-y<2 && x+y<2*top-3) || keys.contains((x+256)*512+y+256)) continue;
          const double dx = x-y-2*scale*it->u;
          const double dy = (x+y)*.5-scale*it->v;
          const Cell step = Cell{x,y} - previous;
          const double gap = std::hypot(step.x-step.y, (step.x+step.y)*.5) - spacing;
          const double score = dx*dx+dy*dy+.4*gap*gap;
          if (score < error) { best = {x,y}; error = score; }
        }
      if (best.x == best.y) break;
      keys.insert((best.x+256)*512+best.y+256);
      previous = best;
      result.push_back(best);
      result.push_back({best.y,best.x});
    }
    if (std::ssize(result) == count) return result;
  }
  return {};
}

std::vector<Cell> Text(std::wstring_view text, int count) {
  if (text.empty() || text.size() > 32 || count <= 0) return {};
  GlyphSurface glyph;
  if (!glyph.dc) return {};
  glyph.font = CreateFontW(-32, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY,
      DEFAULT_PITCH, L"Microsoft YaHei UI");
  if (!glyph.font || !SelectObject(glyph.dc, glyph.font)) return {};
  SetTextCharacterExtra(glyph.dc, 7);
  SIZE size{};
  const int n = static_cast<int>(text.size());
  if (!GetTextExtentPoint32W(glyph.dc, text.data(), n, &size) ||
      size.cx <= 0 || size.cx > 4096 || size.cy <= 0 || size.cy > 256) return {};
  const int w = size.cx+4, h = size.cy+4;
  BITMAPINFO info{};
  auto& b = info.bmiHeader;
  b.biSize = sizeof(b);
  b.biWidth = w;
  b.biHeight = -h;
  b.biPlanes = 1;
  b.biBitCount = 32;
  void* bits = nullptr;
  glyph.bitmap = CreateDIBSection(glyph.dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!bits || !glyph.bitmap || !SelectObject(glyph.dc, glyph.bitmap)) return {};
  PatBlt(glyph.dc, 0, 0, w, h, BLACKNESS);
  SetTextColor(glyph.dc, RGB(255,255,255));
  SetBkColor(glyph.dc, 0);
  if (!TextOutW(glyph.dc, 2, 2, text.data(), n)) return {};
  GdiFlush();
  // Pool the glyph into a regular screen-aligned lattice. Each additional
  // unit goes to the next most covered dot instead of a random stroke.
  const auto* pixels = static_cast<const uint32_t*>(bits);
  std::vector<Cell> result;
  for (int height = 7; height <= h; ++height) {
    const int width = std::max(1, int(std::lround(double(w)*height/h)));
    if (width + height > 505) return {};
    struct Dot { int coverage; Cell cell; };
    std::vector<Dot> ink;
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        int total = 0, on = 0;
        for (int j = y*h/height; j < (y+1)*h/height; ++j)
          for (int i = x*w/width; i < (x+1)*w/width; ++i) {
            ++total;
            if (pixels[j*w+i] & 255) ++on;
          }
        if (!on) continue;
        const int dx = x-width/2, dy = y-height/2;
        ink.push_back({on*100/total, {dy+dx,dy-dx}});
      }
    }
    if (ink.empty()) return {};
    const int strong = static_cast<int>(std::ranges::count_if(ink,
        [](auto& dot) {return dot.coverage >= 35;}));
    if (height < h && strong < count) continue;
    std::ranges::stable_sort(ink, std::greater{}, &Dot::coverage);
    if (strong > count*2) {
      // With few units sample across the whole phrase, not only one glyph.
      std::ranges::sort(ink, {}, [](const Dot& dot) {return dot.cell.x-dot.cell.y;});
      for (int k=0; k<count; ++k)
        result.push_back(ink[(2*k+1)*ink.size()/(2*count)].cell);
    } else {
      for (int i=0; i<std::min<int>(count, static_cast<int>(ink.size())); ++i)
        result.push_back(ink[i].cell);
    }
    break;
  }
  if (!result.empty()) {
    const auto [left,right] = std::ranges::minmax_element(result, {}, &Cell::x);
    const auto [top,bottom] = std::ranges::minmax_element(result, {}, &Cell::y);
    const Cell shift{(left->x + right->x)/2, (top->y + bottom->y)/2};
    for (auto& p : result) p = p - shift;
  }
  return result;
}
}  // namespace yrtr::backend::features::pattern
