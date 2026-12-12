#pragma once

#include "fo4/nif/havok/hknp_decode.hpp"

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace fo4::nif {

using HknpTriangle = std::array<std::uint32_t, 3>;

class hull_limit_error : public std::invalid_argument {
public:
  explicit hull_limit_error(const std::string& reason) : std::invalid_argument(reason) {}
};

HknpShape make_hknp_hull(const std::vector<HknpVec3>& points, const std::vector<HknpTriangle>& triangles,
                         std::uint32_t material_crc, HknpVec4* inertia_orientation = nullptr);

}
