#include "backend/features/inspection.h"

#include <algorithm>
#include "backend/features/cell_index.h"
#include <iterator>

#include "backend/features/inspection_text.h"
#include "backend/features/live_inspection.h"
#include "backend/features/tech_catalog.h"
#include "backend/features/technology_unlock.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "HouseClass.h"
#include "ScenarioClass.h"
#include "TechnoTypeClass.h"
#include "Unsorted.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {

void Inspection::Observe(bool available) {
  Identity next;
  const int frame = yrpp::Unsorted::CurrentFrame;
  const yrpp::ScenarioClass* scenario = yrpp::ScenarioClass::Instance;
  const yrpp::HouseClass* player = yrpp::HouseClass::CurrentPlayer;
  const auto* types = yrpp::TechnoTypeClass::Array.get();
  if (available && frame > 0 && scenario && player && player->Type &&
      types->IsInitialized && types->Items && types->Count > 0 &&
      types->Count <= types->Capacity && types->Count <= 65536) {
    next.scenario = reinterpret_cast<uintptr_t>(scenario);
    next.player = reinterpret_cast<uintptr_t>(player);
    next.house_id = player->UniqueID;
    next.side = player->Type->SideIndex;
    next.file = InspectionText(scenario->FileName, std::size(scenario->FileName));
  }
  // Scenario::UniqueID also advances when objects spawn. A frame rewind
  // covers a same-map restart even when the allocator reuses addresses.
  if (identity_ != next || frame < last_frame_) {
    identity_ = std::move(next);
    catalog_.reset();
    SessionCells().Clear();
    ++epoch_;
  }
  // A vector reallocation in a live scenario invalidates the catalog, not
  // permissions. Its storage address is only a comparison token.
  const auto storage = identity_.scenario ? reinterpret_cast<uintptr_t>(types->Items) : 0;
  const int count = identity_.scenario ? types->Count : 0;
  if (storage != types_identity_ || count != type_count_) {
    types_identity_ = storage;
    type_count_ = count;
    catalog_.reset();
  }
  last_frame_ = frame;
}

bool Inspection::HasCatalogId(const std::string& id) const {
  return catalog_ && !id.empty() &&
         std::ranges::count(catalog_->entries, id, &TechEntry::id) == 1;
}

InspectionReply Inspection::Read(const InspectionRequest& request,
                                 const TechnologyUnlock& unlock) {
  InspectionReply result;
  result.serial = request.serial;
  result.view = request.view;
  if (!identity_.scenario) return result;
  result.epoch = epoch_;
  result.frame = last_frame_;
  const yrpp::ScenarioClass* scenario = yrpp::ScenarioClass::Instance;
  result.map = InspectionText(scenario->UINameLoaded,
                              std::size(scenario->UINameLoaded));
  if (result.map.empty() || result.map.starts_with("MISSING:")) {
    result.map = InspectionText(scenario->Name, std::size(scenario->Name));
  }
  if (result.map.empty()) result.map = identity_.file;
  result.owner = InspectionOwner(yrpp::HouseClass::CurrentPlayer);
  if (request.view == "selection") {
    result.data = ReadSelection();
  } else if (request.view == "production") {
    result.data = ReadProduction();
  } else if (request.view == "catalog") {
    if (!catalog_ || request.refresh) {
      catalog_ = std::make_shared<const TechCatalog>(ReadTechCatalog(*config_));
    }
    result.data = catalog_;
    result.present = ReadMapCounts();
  } else if (request.view == "status") {
    result.present = ReadMapCounts();
    result.data = request.id.empty() ? TechStatus{} :
        ReadTechStatus(unlock, request.id);
  }
  if (result.present && catalog_ && request.id.empty()) {
    for (const auto& entry : catalog_->entries) {
      if (unlock.Granted(entry.id)) result.grants.insert(entry.id);
    }
  }
  return result;
}

}  // namespace yrtr::backend::features
