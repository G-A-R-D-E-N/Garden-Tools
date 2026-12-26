#pragma once

#include "../nif/write/write_model.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

namespace fo4::vehicle::detail {

inline constexpr std::string_view k_plain_shape = "BSTriShape";

inline std::uint16_t type_index(nif::write_detail::Model& model, const std::string& type) {
  const auto found = std::find(model.block_types.begin(), model.block_types.end(), type);
  if (found != model.block_types.end()) return static_cast<std::uint16_t>(found - model.block_types.begin());
  model.block_types.push_back(type);
  return static_cast<std::uint16_t>(model.block_types.size() - 1);
}

}
