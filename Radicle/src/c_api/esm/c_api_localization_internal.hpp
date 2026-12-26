#pragma once

#include "fo4/c_api_localization.h"
#include "fo4/localization/strings.hpp"
#include "fo4/localization/translation.hpp"

#include <array>

struct radicle_localization_tables {
  fo4::localization::LocalizationTables value;
  std::array<bool, 3> dirty{};
  std::uint32_t reserved_id{0};
};
