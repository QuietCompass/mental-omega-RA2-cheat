#include "backend/features/production_icon.h"

#include <algorithm>
#include <vector>

namespace yrtr::backend::features::cameo {

bool SafeName(std::string_view name) {
  if (name.size() < 5 || name.size() > 63 || name.front() == '.' ||
      name.find("..") != name.npos) return false;
  for (unsigned char c : name)
    if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') &&
        !(c >= '0' && c <= '9') && c != '_' && c != '-' && c != '.') return false;
  const auto ext = name.substr(name.size()-4);
  return ext[0] == '.' && (ext[1] | 32) == 'p' && (ext[2] | 32) == 'c' &&
         (ext[3] | 32) == 'x';
}

// MO 3.3.6 uses CameoPCX. Accept indexed and planar RGB PCX with padded
// scanlines. Decode only bounded, complete rows before publishing any pixel.
Thumbnail Decode(std::span<const uint8_t> file) {
  if (file.size() < 128 || file[0] != 10 || file[2] > 1 || file[3] != 8) return {};
  const auto word = [&](int pos) { return file[pos] + 256 * file[pos+1]; };
  const int w = word(8) - word(4) + 1, h = word(10) - word(6) + 1;
  const int planes = file[65], pitch = word(66);
  if ((planes != 1 && planes != 3) || w < 1 || w > 256 || h < 1 || h > 256 ||
      pitch < w || pitch > 512) return {};
  size_t end = file.size();
  if (planes == 1) {
    if (end < 128 + 769 || file[end-769] != 12) return {};
    end -= 769;
  }
  const int row = pitch * planes;
  std::vector<uint8_t> buffer(row*h);
  size_t pos = 128;
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < row;) {
      if (pos >= end) return {};
      uint8_t value = file[pos++];
      int run = 1;
      if (file[2] == 1 && value >= 192) {
        run = value & 63;
        if (!run || run > row-x || pos >= end) return {};
        value = file[pos++];
      }
      std::fill_n(buffer.data()+y*row+x, run, value);
      x += run;
    }
  }
  auto icon = std::make_shared<Icon>();
  for (int y = 0; y < Icon::height; ++y) {
    const int y0 = y*h/Icon::height, y1 = std::max(y0+1, (y+1)*h/Icon::height);
    for (int x = 0; x < Icon::width; ++x) {
      const int x0 = x*w/Icon::width, x1 = std::max(x0+1, (x+1)*w/Icon::width);
      int r=0, g=0, b=0;
      for (int j = y0; j < y1; ++j) {
        for (int i = x0; i < x1; ++i) {
          const auto* p = buffer.data() + j*row + i;
          if (planes == 1) {
            const auto* rgb = file.data() + end + 1 + 3 * *p;
            r += rgb[0]; g += rgb[1]; b += rgb[2];
          } else {
            r += p[0]; g += p[pitch]; b += p[2*pitch];
          }
        }
      }
      const int n = (x1-x0)*(y1-y0);
      icon->pixels[y*Icon::width+x] = static_cast<uint16_t>(
          ((r/n >> 3) << 11) | ((g/n >> 2) << 5) | (b/n >> 3));
    }
  }
  return icon;
}

}  // namespace yrtr::backend::features::cameo
