#pragma once

#include <array>
#include <chrono>
#include <optional>
#include <string_view>

#include "backend/features/overlay_model.h"
#include "protocol/inspection.h"
#include "protocol/model.h"

namespace yrtr::backend::hook {
class ITrainer;
}

namespace yrtr::backend::features {

struct MenuInput {
  enum Kind {
    Tab,
    Move,
    Page,
    Click,
    Confirm,
    Scope,
    Type,
    Erase,
    Clear,
    Refresh,
    Shortcut,
    ActionButton,
    Category,
    Owner,
    Details,
    Filter,
    PickFilter,
    Dismiss,
    Slide,
    Wheel,
    Jump,
    Navigate,
    Cycle
  } kind;
  int value = 0;
  bool OpensPanel() const;
  static std::wstring_view HomeWord(int index);
  static std::wstring_view HomeHint(int index);
  static std::optional<MenuInput> AltKey(int key, bool selection_shortcut);
  static std::optional<MenuInput> Mouse(Hit hit, const OverlayFrame& frame);
};

class OverlayMenu {
 public:
  using Clock = std::chrono::steady_clock;
  void Reset(uint32_t epoch);
  bool Update(hook::ITrainer& trainer, const State& state,
              std::optional<MenuInput> input, Clock::time_point now,
              bool visible = true);
  const OverlayFrame& frame() const {
    return frame_;
  }
  void Layout(OverlayLayout layout) {
    if (layout == frame_.layout) return;
    frame_.layout = layout;
    layout_changed_ = true;
  }
  void Hover(Hit hit) {
    frame_.hover = hit;
  }
  int tab() const {
    return tab_;
  }
  std::optional<Formation> TakeFormationRequest() {
    auto requested = formation_;
    formation_.reset();
    return requested;
  }
  void Resample() {
    next_sample_ = {};
  }
  void PreviewHidden(SelectionSnapshot snapshot);
  void ClearPreview();
  const FieldOptions& Fields() const { return fields_; }
  template<class Store>
  void LoadFields(const Store& store) {
    for (auto [key, field] : kFieldSettings)
      fields_.*field = store.Toggle(key, FieldOptions{}.*field);
  }
  template<class Store>
  bool SaveFields(Store& store, const FieldOptions& previous) const {
    bool saved = true;
    for (auto [key, field] : kFieldSettings)
      if (previous.*field != fields_.*field)
        saved &= store.SetToggle(key, fields_.*field);
    return saved;
  }
  bool Typing() const { return typing_; }
  const std::wstring& Motto() const { return motto_; }
  bool TakeInstantBuildRequest() {
    const bool pending = instant_requested_;
    instant_requested_ = false;
    return pending;
  }
  void SetInstantBuild(bool enabled, const State& state) {
    if (instant_build_ == enabled) return;
    instant_build_ = enabled;
    if (tab_ == 0) Compose(state);
  }
  bool TakeSaleRequest() {
    const bool requested = sale_requested_;
    sale_requested_ = false;
    return requested;
  }
  std::optional<Boarding> TakeBoarding() {
    auto result = boarding_;
    boarding_.reset();
    return result;
  }
  void Notice(std::wstring message, Clock::time_point now) {
    frame_.notice = std::move(message);
    notice_until_ = now + std::chrono::seconds(4);
  }
  void CancelClick() {
    typing_ = sale_requested_ = instant_requested_ = false;
    boarding_.reset();
    clicked_id_.clear();
    candidate_ = 0;
    frame_.dropdown = -1;
  }

 private:
  void Sample(hook::ITrainer& trainer, bool refresh);
  void Compose(const State& state);
  void ComposeCatalog(const State& state);
  void IndexCatalog();
  int ViewStart();
  const UnitInfo* WeaponUnit() const;
  void ComposeDropdown();
  void Choose(int index);
  bool RunOption(hook::ITrainer& trainer, const State& state, int index,
                 Clock::time_point now);
  bool Activate(hook::ITrainer& trainer, const State& state, bool selection);
  uint32_t epoch_ = 0;
  uint32_t serial_ = 0;
  uint32_t candidate_ = 0;
  Clock::time_point candidate_until_{};
  int tab_ = 0, scope_ = 0, position_ = 0, count_ = 0;
  int first_ = 0;
  bool layout_changed_ = false;
  std::wstring search_;
  struct SearchRecord {
    std::wstring text;
    std::vector<std::wstring> owners;
  };
  std::vector<SearchRecord> index_;
  std::vector<std::wstring> owners_;
  size_t category_ = 0, owner_ = 0, detail_page_ = 0;
  std::string current_id_;
  std::string clicked_id_;
  std::vector<std::string> last_grants_;
  std::vector<std::string> ids_;
  std::shared_ptr<const TechCatalog> catalog_;
  MapCounts present_;
  std::set<std::string> grants_;
  SelectionSnapshot selection_;
  bool preview_ = false;
  std::optional<Formation> formation_;
  std::optional<Boarding> boarding_;
  bool sale_requested_ = false;
  bool instant_requested_ = false, instant_build_ = false;
  struct FieldSetting {
    std::string_view key;
    bool FieldOptions::*field;
  };
  static constexpr FieldSetting kFieldSettings[] = {
      {"Production", &FieldOptions::production}, {"Harvest", &FieldOptions::harvest},
      {"OreValue", &FieldOptions::ore_value}, {"AutoRepair", &FieldOptions::auto_repair}};
  FieldOptions fields_;
  bool typing_ = false, overwrite_ = false;
  std::wstring motto_ = L"MO";
  ProductionSnapshot production_;
  OverlayFrame frame_;
  Clock::time_point next_sample_{}, notice_until_{}, clicked_at_{};
};

}
