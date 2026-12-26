#pragma once

#include <algorithm>
#include <span>
#include <unordered_set>
#include <vector>

#include "protocol/inspection.h"

namespace yrpp {
class AbstractClass;
class TechnoClass;
class TechnoTypeClass;
}

namespace yrtr::backend::features {
namespace hidden { struct Pick; }

struct SelectionRef {
  yrpp::TechnoClass* unit;
  const yrpp::TechnoTypeClass* type;
  const yrpp::AbstractClass* target;
};
using SelectionRefs = std::vector<SelectionRef>;

template<class T, class Set = std::unordered_set<const T*>>
class LiveIndex {
 public:
  void Refresh(std::span<T* const> entries) {
    if (std::ranges::equal(entries, entries_)) return;
    entries_.assign(entries.begin(), entries.end());
    index_.clear();
    index_.reserve(entries.size());
    index_.insert(entries.begin(), entries.end());
  }

  bool contains(typename Set::key_type value) const {
    return value && index_.contains(value);
  }

 private:
  std::vector<T*> entries_;
  Set index_;
};

SelectionSnapshot ReadSelection(SelectionRefs& refs);
SelectionSnapshot ReadHiddenPreview(const hidden::Pick& pick, uint32_t epoch);
ProductionSnapshot ReadProduction();
MapCounts ReadMapCounts();

}
