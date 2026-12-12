#pragma once

#include "fo4/nif/nif.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace fo4::nif {

std::vector<std::byte> set_node_collision(const NifFile& nif, std::string_view node_name,
                                          std::span<const std::byte> packfile, std::uint32_t body_id);
std::vector<std::byte> remove_node_collision(const NifFile& nif, std::string_view node_name);
std::vector<std::byte> copy_cloth_extra_data(const NifFile& nif, std::string_view node_name, const NifFile& donor);
std::vector<std::byte> set_havok_flag(const NifFile& nif, bool enabled);

}
