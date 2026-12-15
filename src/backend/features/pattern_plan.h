#pragma once

#include <string_view>
#include "backend/features/coast_plan.h"

namespace yrtr::backend::features::pattern {
std::vector<coast::Cell> Heart(int count);
std::vector<coast::Cell> Text(std::wstring_view text, int count);
}  // namespace yrtr::backend::features::pattern
