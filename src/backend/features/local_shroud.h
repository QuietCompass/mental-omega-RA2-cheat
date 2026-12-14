#pragma once

#include <cstdint>
#include <string>

namespace yrpp {
class TechnoTypeClass;
}

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features {

namespace support {

// Reject out-of-range coordinates before converting to short or looking up
// a cell. Ares can also supply the game's shared invalid-cell placeholder.
constexpr int CellIndex(int x, int y, int capacity) noexcept {
  constexpr int side = 512;
  if (x < 0 || y < 0 || x >= side * 256 || y >= side * 256) return -1;
  const int i = (y / 256) * side + x / 256;
  return i < capacity ? i : -1;
}

constexpr bool Shrouded(bool original, bool local, bool selected,
                       bool legal, bool live_cell) noexcept {
  return original && !(local && selected && legal && live_cell);
}

}  // namespace support

// Combines presentation, local clicks, ground fire, special movement and
// support targeting with the shroud display toggle. Never writes unit, power or map data.
class LocalShroud {
 public:
  explicit LocalShroud(hook::MemoryAPI* memory);

  bool SetEnabled(bool enabled, bool game_active);
  void Update(bool game_active);
  bool UpdateTarget();

  bool enabled() const { return enabled_; }
  const std::string& target_id() const { return target_id_; }
  yrpp::TechnoTypeClass* target_type() const;

 private:
  hook::MemoryAPI* memory_;
  bool enabled_ = false;
  uint32_t support_base_ = 0;
  bool left_button_down_ = false;
  // Keep no object pointers across updates. The scenario token is compared
  // only; a type must still match its current array slot and ID.
  uintptr_t scenario_identity_ = 0;
  std::string scenario_file_;
  int last_frame_ = 0;
  int target_index_ = -1;
  std::string target_id_;
};

}  // namespace yrtr::backend::features
