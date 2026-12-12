#pragma once

#include "fo4/environment/environment.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fo4::lod {

inline constexpr std::size_t k_distant_samples_per_cell = 4;

struct DistantLandTile {
  std::int32_t level{0};
  std::int32_t origin_x{0};
  std::int32_t origin_y{0};
  std::size_t side{0};
  std::vector<float> heights;
  std::vector<std::uint8_t> colors;
  std::size_t land_cells{0};
  std::size_t malformed_cells{0};
  std::string texture;
};

bool is_distant_land_level(std::int32_t level);

std::optional<DistantLandTile> describe_distant_land_tile(const env::Environment& env, const FormKey& world,
                                                          std::int32_t level, std::int32_t origin_x,
                                                          std::int32_t origin_y);

}  // namespace fo4::lod
