#include "backend/features/house_control.h"

#include <algorithm>
#include <string_view>

#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "HouseClass.h"
#include "MapClass.h"
#include "ScenarioClass.h"
#include "SidebarClass.h"
#include "Unsorted.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "base/logging.h"

namespace yrtr::backend::features {
namespace {

bool HousesReady() {
  const auto* houses = yrpp::HouseClass::Array.get();
  return houses && houses->IsInitialized && houses->Items &&
         houses->Count > 0 && houses->Count <= houses->Capacity;
}

template<class Char, size_t N>
std::basic_string_view<Char> NameView(const Char (&text)[N]) {
  return {text, std::find(text, text + N, Char{})};
}

std::string WideToUtf8(const wchar_t* value) {
  if (value == nullptr || *value == L'\0') {
    return {};
  }
  const int size = WideCharToMultiByte(
      CP_UTF8, 0, value, -1, nullptr, 0, nullptr, nullptr);
  if (size <= 1) {
    return {};
  }
  std::string result(static_cast<size_t>(size), '\0');
  WideCharToMultiByte(
      CP_UTF8, 0, value, -1, result.data(), size, nullptr, nullptr);
  result.pop_back();
  return result;
}

std::string AnsiToUtf8(const char* value) {
  if (value == nullptr || *value == '\0') {
    return {};
  }
  const int wide_size =
      MultiByteToWideChar(CP_ACP, 0, value, -1, nullptr, 0);
  if (wide_size <= 1) {
    return value;
  }
  std::wstring wide(static_cast<size_t>(wide_size), L'\0');
  MultiByteToWideChar(
      CP_ACP, 0, value, -1, wide.data(), wide_size);
  wide.pop_back();
  return WideToUtf8(wide.c_str());
}

void RefreshLocalInterface() {
  if (yrpp::SidebarClass::Instance != nullptr) {
    yrpp::SidebarClass::Instance->SidebarNeedsRepaint();
  }
}

}

HouseControl::~HouseControl() {
  if (yrpp::Game::IsActive && override_house_id_ != 0) {
    Restore(false);
  }
}

yrpp::HouseClass* HouseControl::FindHouse(uint32_t unique_id) {
  if (unique_id == 0 || !HousesReady()) {
    return nullptr;
  }
  for (int index = 0; index < yrpp::HouseClass::Array->Count; ++index) {
    yrpp::HouseClass* house =
        yrpp::HouseClass::Array->GetItem(index);
    if (house != nullptr && house->UniqueID == unique_id) {
      return house;
    }
  }
  return nullptr;
}

bool HouseControl::IsHouseInCurrentArray(
    const yrpp::HouseClass* house) {
  if (house == nullptr || !HousesReady()) {
    return false;
  }
  for (int index = 0; index < yrpp::HouseClass::Array->Count; ++index) {
    if (yrpp::HouseClass::Array->GetItem(index) == house) {
      return true;
    }
  }
  return false;
}

const std::string& HouseControl::DisplayName(
    const yrpp::HouseClass* house) {
  const auto raw_plain = NameView(house->PlainName);
  const auto raw_ui = NameView(house->UIName);
  const auto country = raw_plain.empty() && raw_ui.empty() && house->Type
      ? NameView(house->Type->ID) : std::string_view{};
  auto& name = names_[house->UniqueID];
  if (!name.display.empty() && name.index == house->ArrayIndex &&
      name.plain == raw_plain && name.ui == raw_ui && name.country == country)
    return name.display;
  name.index = house->ArrayIndex;
  name.plain = raw_plain;
  name.ui = raw_ui;
  name.country = country;
  const auto plain = AnsiToUtf8(name.plain.c_str());
  const auto ui_name = WideToUtf8(name.ui.c_str());
  if (!plain.empty() && !ui_name.empty() && plain != ui_name) {
    name.display = plain + " · " + ui_name;
  } else if (!plain.empty()) {
    name.display = plain;
  } else if (!ui_name.empty()) {
    name.display = ui_name;
  } else if (!name.country.empty()) {
    name.display = AnsiToUtf8(name.country.c_str());
  } else {
    name.display = "House #" + std::to_string(house->ArrayIndex);
  }
  return name.display;
}

void HouseControl::ResetSession() {
  names_.clear();
  scenario_identity_ = 0;
  scenario_file_.clear();
  original_house_id_ = 0;
  original_house_identity_ = 0;
  last_frame_ = 0;
  override_house_id_ = 0;
}

void HouseControl::CaptureSession(
    yrpp::ScenarioClass* scenario, yrpp::HouseClass* original) {
  ++session_;
  scenario_identity_ = reinterpret_cast<uintptr_t>(scenario);
  scenario_file_ = scenario != nullptr ? scenario->FileName : "";
  original_house_id_ = original->UniqueID;
  original_house_identity_ = reinterpret_cast<uintptr_t>(original);
  override_house_id_ = 0;
  LOG_F(INFO, "Captured original local house id={} index={} name={}",
        original_house_id_, original->ArrayIndex, DisplayName(original));
}

void HouseControl::SwitchTo(
    yrpp::HouseClass* house, bool refresh_ui) {
  yrpp::MapClass::UnselectAll();
  yrpp::HouseClass::CurrentPlayer = house;
  if (refresh_ui) {
    RefreshLocalInterface();
  }
}

bool HouseControl::Restore(bool refresh_ui) {
  yrpp::HouseClass* original = FindHouse(original_house_id_);
  if (original == nullptr || reinterpret_cast<uintptr_t>(original) != original_house_identity_) {
    return false;
  }
  SwitchTo(original, refresh_ui);
  override_house_id_ = 0;
  LOG_F(INFO, "Restored original local house id={} index={}",
        original->UniqueID, original->ArrayIndex);
  return true;
}

HouseControlState HouseControl::MakeState(bool game_active) {
  HouseControlState next;
  if (!game_active || original_house_id_ == 0 ||
      yrpp::HouseClass::Array == nullptr) {
    return next;
  }

  yrpp::HouseClass* original = FindHouse(original_house_id_);
  yrpp::HouseClass* current = yrpp::HouseClass::CurrentPlayer;
  if (original == nullptr || reinterpret_cast<uintptr_t>(original) != original_house_identity_ ||
      !IsHouseInCurrentArray(current)) {
    return next;
  }

  next.available = true;
  next.original_house_id = original_house_id_;
  next.current_house_id = current->UniqueID;
  next.houses.reserve(
      static_cast<size_t>(yrpp::HouseClass::Array->Count));
  for (int index = 0; index < yrpp::HouseClass::Array->Count; ++index) {
    yrpp::HouseClass* house =
        yrpp::HouseClass::Array->GetItem(index);
    if (house == nullptr || house->Type == nullptr) {
      continue;
    }
    next.houses.push_back(HouseDescription{
        .unique_id = house->UniqueID,
        .array_index = house->ArrayIndex,
        .display_name = DisplayName(house),
        .is_human = house->IsHumanPlayer,
        .is_passive = house->IsNeutral(),
        .is_defeated = house->Defeated,
        .is_observer = house->IsObserver(),
    });
  }
  if (names_.size() > next.houses.size()) {
    std::erase_if(names_, [&](const auto& entry) {
      return !std::ranges::contains(next.houses, entry.first, &HouseDescription::unique_id);
    });
  }
  return next;
}

bool HouseControl::Update(bool game_active) {
  yrpp::ScenarioClass* scenario = yrpp::ScenarioClass::Instance;
  yrpp::HouseClass* current = yrpp::HouseClass::CurrentPlayer;
  const bool ready =
      game_active && scenario != nullptr &&
      IsHouseInCurrentArray(current);

  if (!ready) {
    ResetSession();
    const HouseControlState unavailable;
    const bool changed = state_ != unavailable;
    state_ = unavailable;
    return changed;
  }

  const std::string file = scenario->FileName;
  yrpp::HouseClass* saved_original = FindHouse(original_house_id_);
  const int frame = yrpp::Unsorted::CurrentFrame;
  const bool session_changed = frame < last_frame_ ||
      scenario_identity_ != reinterpret_cast<uintptr_t>(scenario) ||
      scenario_file_ != file || saved_original == nullptr ||
      reinterpret_cast<uintptr_t>(saved_original) != original_house_identity_;
  if (original_house_id_ == 0 || session_changed) {
    ResetSession();
    CaptureSession(scenario, current);
  } else if (override_house_id_ != 0) {
    yrpp::HouseClass* target = FindHouse(override_house_id_);
    if (target == nullptr) {
      LOG_F(WARNING, "Controlled house disappeared; restoring original");
      Restore(true);
    } else if (current != target) {
      LOG_F(WARNING,
            "Native code replaced controlled house; clearing override");
      override_house_id_ = 0;
    }
  }

  last_frame_ = frame;
  HouseControlState next = MakeState(game_active);
  const bool changed = state_ != next;
  state_ = std::move(next);
  return changed;
}

bool HouseControl::SetControlledHouse(
    uint32_t unique_id, bool game_active) {
  Update(game_active);
  if (!state_.available) {
    LOG_F(WARNING, "Rejected house control without an active scenario");
    return false;
  }
  if (unique_id == 0 || unique_id == original_house_id_) {
    const bool restored = Restore(true);
    Update(game_active);
    return restored;
  }

  yrpp::HouseClass* original = FindHouse(original_house_id_);
  yrpp::HouseClass* target = FindHouse(unique_id);
  if (original == nullptr || reinterpret_cast<uintptr_t>(original) != original_house_identity_ ||
      target == nullptr) {
    LOG_F(WARNING, "Rejected invalid house control id={}", unique_id);
    Update(game_active);
    return false;
  }

  SwitchTo(target, true);
  override_house_id_ = unique_id;
  LOG_F(WARNING,
        "Experimental local house switch id={} index={} name={}",
        unique_id, target->ArrayIndex, DisplayName(target));
  Update(game_active);
  return state_.current_house_id == unique_id;
}

}
