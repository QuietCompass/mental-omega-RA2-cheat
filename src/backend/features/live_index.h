#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace yrtr::backend::features {

template<class List, class T>
bool LiveContains(const List& list, const T* entry) {
  if (!entry || !list.IsInitialized || !list.Items || list.Count <= 0 ||
      list.Count > list.Capacity || list.Count > 65536) return false;
  static thread_local std::array<std::array<uint16_t, 2>, 1024> hints{};
  const auto address = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(entry));
  auto& slots = hints[(address * 0x9e3779b9u) >> 22];
  for (const auto i : slots)
    if (i < list.Count && list.Items[i] == entry) return true;
  const auto end = list.Items + list.Count;
  const auto found = std::find(list.Items, end, entry);
  if (found == end) return false;
  slots[1] = slots[0];
  slots[0] = static_cast<uint16_t>(found - list.Items);
  return true;
}

}
