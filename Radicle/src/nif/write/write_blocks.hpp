#pragma once

#include "fo4/nif/nif.hpp"
#include "write_model.hpp"

#include <cstdint>
#include <vector>

namespace fo4::nif::write_detail {

Bytes ni_node(const Transform& xf, std::int32_t name, const std::vector<std::int32_t>& extras,
              const std::vector<std::int32_t>& children, std::int32_t collision = -1);
Bytes bsx_block(std::int32_t name, std::uint32_t flags);
Bytes collision_object_block(std::int32_t physics_block);
Bytes physics_system_block(const Bytes& packfile);

}  // namespace fo4::nif::write_detail
