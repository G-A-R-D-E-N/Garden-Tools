#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::nif {

struct HavokLayerRow {
  std::uint32_t index{0};
  std::string name;
};

std::uint32_t havok_material_crc(std::string_view name);

std::vector<std::string> build_havok_layer_names(std::span<const HavokLayerRow> rows);

}
