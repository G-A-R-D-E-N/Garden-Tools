#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "fo4/nif/nif.hpp"

namespace fo4::nif {

struct TurnOptions {
  float yaw_degrees{0.0f};
  bool drawn_y_up{false};
  bool drop_to_ground{false};
};

struct TurnResult {
  std::vector<std::byte> bytes;
  std::vector<std::string> warnings;
};

// Requires one root with an identity transform and no skinned shapes; throws parse_error otherwise.
TurnResult turn_model(const NifFile& nif, const TurnOptions& options);

}  // namespace fo4::nif
