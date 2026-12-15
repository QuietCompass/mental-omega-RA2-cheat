#pragma once

#include <bit>
#include <cstdint>
#include <span>
#include <vector>

namespace yrtr::backend::features {

// The map owns its cells for a scenario. Store only array offsets in the
// probing table. Every lookup compares against today's array, never dereferences
// the candidate pointer, and retries via a bounded scan on an in-place change.
class CellIndex {
 public:
  void Clear() { slots_.clear(); storage_ = 0; count_ = 0; }

  template <class T>
  void Prepare(T* const* items, int count) {
    if (!items || count <= 0 || count > 512 * 512) return Clear();
    const auto storage = reinterpret_cast<uintptr_t>(items);
    if (storage_ == storage && count_ == count) return;
    slots_.assign(std::bit_ceil(2u * static_cast<unsigned>(count)), -1);
    for (int i = 0; i < count; ++i) {
      if (!items[i]) continue;
      auto pos = Bucket(items[i]);
      while (slots_[pos] >= 0) pos = (pos + 1) & (slots_.size() - 1);
      slots_[pos] = i;
    }
    count_ = count;
    storage_ = storage;
  }

  template <class T, class Ref>
  T* Find(T* const* items, int count, const Ref* ref) const {
    if (!ref || slots_.empty() || storage_ != reinterpret_cast<uintptr_t>(items) ||
        count != count_) return nullptr;
    for (auto p = Bucket(ref); slots_[p] >= 0; p = (p + 1) & (slots_.size() - 1)) {
      auto* cell = items[slots_[p]];
      if (cell == ref) return cell;
    }
    return nullptr;
  }

 private:
  size_t Bucket(const void* p) const {
    auto x = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p));
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    return x & (slots_.size() - 1);
  }
  std::vector<int> slots_;
  uintptr_t storage_ = 0;
  int count_ = 0;
};

// All clients run on the game thread, including the optional inspection bridge.
inline CellIndex& SessionCells() {
  static CellIndex index;
  return index;
}

}  // namespace yrtr::backend::features
