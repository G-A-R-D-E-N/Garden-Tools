#pragma once

#include "fo4/material/material_file.hpp"

#include <string>
#include <string_view>

namespace fo4::material {

std::string to_json(const MaterialFile& file);
MaterialFile material_from_json(std::string_view text);

}  // namespace fo4::material
