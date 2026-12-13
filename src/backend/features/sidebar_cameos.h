#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "backend/hook/memory_api.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "SidebarClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features::sidebar {

inline bool InstallChecks(hook::MemoryAPI& memory, uint32_t base, void* predicate) {
  const auto checks = hook::AresCameoChecks(base);
  const bool first_installed = memory.HasHook(checks[0]);
  if (!memory.HookCall(checks[0], predicate)) return false;
  if (memory.HookCall(checks[1], predicate)) return true;
  if (!first_installed && !memory.RestoreHook(checks[0]))
    LOG_F(WARNING, "Could not roll back the first Ares sidebar check");
  return false;
}

// Non-owning view of the 32-bit Ares DynamicVectorClass header. Never call
// its allocator, write its count, or hold Items across a native UI call.
struct DynamicStrip {
  uintptr_t vtable;
  const yrpp::BuildType* items;
  int capacity;
  uint8_t initialized;
  uint8_t allocated;
  uint16_t padding;
  int count;
  int increment;
};
static_assert(sizeof(DynamicStrip) == 0x18);
static_assert(offsetof(DynamicStrip, items) == 4);
static_assert(offsetof(DynamicStrip, count) == 0x10);
static_assert(sizeof(yrpp::BuildType) == 0x34);
static_assert(sizeof(yrpp::StripClass) == 0xF94);

struct Key {
  yrpp::AbstractType type;
  int index;

  bool Matches(const yrpp::BuildType& row) const {
    return row.ItemIndex == index && row.ItemType == type;
  }
};

struct View {
  std::array<std::span<const yrpp::BuildType>, 4> tabs{};
  std::array<bool, 4> can_append{};

  int Find(Key key) const {
    for (int t = 0; t < std::ssize(tabs); ++t) {
      for (const auto& row : tabs[t]) {
        if (key.Matches(row)) return t;
      }
    }
    return -1;
  }

  bool CanAppend(int tab) const {
    return tab >= 0 && tab < std::ssize(tabs) && can_append[tab];
  }

  bool Observe(std::array<std::vector<uint64_t>, 4>& previous) const {
    bool changed = false;
    for (size_t t = 0; t < tabs.size(); ++t) {
      const auto rows = tabs[t];
      auto& keys = previous[t];
      if (keys.size() != rows.size()) {
        changed = true;
        keys.resize(rows.size());
      }
      for (size_t i = 0; i < rows.size(); ++i) {
        const auto value = (static_cast<uint64_t>(rows[i].ItemType) << 32) |
                           static_cast<uint32_t>(rows[i].ItemIndex);
        if (keys[i] != value) {
          changed = true;
          keys[i] = value;
        }
      }
    }
    return changed;
  }
};

// Ares increments both counters during insertion. A disagreement indicates
// a transition. Do not treat partial lists (or the old inline array) as empty.
template <typename Readable>
std::optional<View> Read(const yrpp::StripClass (&tabs)[4], int active,
                         const DynamicStrip* dynamic, Readable readable) {
  if (active < 0 || active >= std::ssize(tabs)) return std::nullopt;
  View view;
  for (int t = 0; t < std::ssize(tabs); ++t) {
    const auto& tab = tabs[t];
    const int count = tab.CameoCount;
    if (count < 0) return std::nullopt;
    if (dynamic) {
      const auto& v = dynamic[t];
      if (tab.Index != t || v.initialized != 1 || v.count != count ||
          v.capacity < count ||
          static_cast<size_t>(v.capacity) > SIZE_MAX / sizeof(yrpp::BuildType) ||
          (v.capacity && (!v.items || !readable(v.items, v.capacity * sizeof(*v.items))))) {
        return std::nullopt;
      }
      view.tabs[t] = {v.items, static_cast<size_t>(count)};
      view.can_append[t] = count < v.capacity ||
                           (v.increment > 0 && (v.allocated || !v.capacity));
    } else {
      if (count > std::ssize(tab.Cameos)) return std::nullopt;
      view.tabs[t] = {tab.Cameos, static_cast<size_t>(count)};
      view.can_append[t] = count < std::ssize(tab.Cameos);
    }
  }
  return view;
}

enum class AddResult { Present, Added, Deferred, NoSpace };

// A native insertion can grow and reorder the array. Re-read both the header
// and actual keys, including when the native return code was inconclusive.
template <typename ReadView, typename TabOf, typename Insert>
AddResult Ensure(Key key, ReadView read, TabOf tab_of, Insert insert) {
  {
    const auto before = read();
    if (!before) return AddResult::Deferred;
    if (before->Find(key) >= 0) return AddResult::Present;
    if (!before->CanAppend(tab_of(key))) return AddResult::NoSpace;
  }
  insert(key);
  const auto after = read();
  return after && after->Find(key) >= 0 ? AddResult::Added : AddResult::Deferred;
}

// During a manual revoke Ares may compact only the requested idle row.
// All other rechecks defer to its original predicate for non-retained rows.
template <typename Retained, typename Native>
bool ShouldRemove(const yrpp::BuildType& row, const std::optional<Key>& revoke,
                  Retained retained, Native native) {
  if (revoke) return revoke->Matches(row);
  return !retained(row.ItemType, row.ItemIndex) && native(&row);
}

}  // namespace yrtr::backend::features::sidebar
