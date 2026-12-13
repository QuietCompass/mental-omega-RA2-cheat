#include "backend/features/inspection_text.h"

#include <cstring>
#include <cwchar>
#include <iterator>

#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "HouseClass.h"
#include "TechnoTypeClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {

std::string InspectionText(const wchar_t* text, size_t max_chars) {
  if (!text) return {};
  const int len = static_cast<int>(wcsnlen(text, max_chars));
  if (!len) return {};
  const int bytes = WideCharToMultiByte(CP_UTF8, 0, text, len, nullptr, 0,
                                        nullptr, nullptr);
  if (bytes <= 0) return {};
  std::string result(bytes, '\0');
  WideCharToMultiByte(CP_UTF8, 0, text, len, result.data(), bytes, nullptr,
                      nullptr);
  return result;
}

std::string InspectionText(const char* text, size_t max_chars) {
  if (!text) return {};
  const int len = static_cast<int>(strnlen(text, max_chars));
  if (!len) return {};
  const int size = MultiByteToWideChar(CP_ACP, 0, text, len, nullptr, 0);
  if (size <= 0) return {};
  std::wstring wide(size, L'\0');
  MultiByteToWideChar(CP_ACP, 0, text, len, wide.data(), size);
  return InspectionText(wide.data(), wide.size());
}

std::string InspectionName(const yrpp::TechnoTypeClass* type) {
  if (!type) return {};
  auto name = InspectionText(type->UIName, 128);
  if (name.empty() || name.starts_with("MISSING:")) {
    name = InspectionText(type->Name, std::size(type->Name));
  }
  return name.empty() ? InspectionText(type->ID, std::size(type->ID)) : name;
}

std::string InspectionOwner(const yrpp::HouseClass* house) {
  if (!house) return {};
  auto name = InspectionText(house->PlainName, std::size(house->PlainName));
  auto ui = InspectionText(house->UIName, std::size(house->UIName));
  if (!ui.empty() && ui != name) {
    if (!name.empty()) name += " · ";
    name += ui;
  }
  return name.empty() ? "阵营 #" + std::to_string(house->ArrayIndex) : name;
}

std::string InspectionKind(yrpp::AbstractType type) {
  using enum yrpp::AbstractType;
  switch (type) {
    case Infantry:
    case InfantryType: return "infantry";
    case Unit:
    case UnitType: return "vehicle";
    case Aircraft:
    case AircraftType: return "aircraft";
    case Building:
    case BuildingType: return "building";
    default: return {};
  }
}

}  // namespace yrtr::backend::features
