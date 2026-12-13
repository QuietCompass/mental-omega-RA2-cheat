#pragma once

#include <cstddef>
#include <string>

namespace yrpp {
enum class AbstractType : unsigned int;
class HouseClass;
class TechnoTypeClass;
}

namespace yrtr::backend::features {

std::string InspectionText(const wchar_t* text, size_t max_chars);
std::string InspectionText(const char* text, size_t max_chars);
std::string InspectionName(const yrpp::TechnoTypeClass* type);
std::string InspectionOwner(const yrpp::HouseClass* house);
std::string InspectionKind(yrpp::AbstractType type);

}  // namespace yrtr::backend::features
