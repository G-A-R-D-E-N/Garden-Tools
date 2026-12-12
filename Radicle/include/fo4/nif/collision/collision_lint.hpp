#pragma once

#include "fo4/nif/nif.hpp"

#include <cstdint>
#include <vector>

namespace fo4::nif {

enum class CollisionIssue : std::uint8_t {
  dangling_object,
  system_without_object,
  body_out_of_range,
  layer_zero,
  bsx_mismatch,
  one_child_compound,
  unsupported_shape,
  unread_atom,
  undecodable_system,
};

struct CollisionFinding {
  CollisionIssue issue{CollisionIssue::dangling_object};
  std::uint32_t block{0};
};

std::vector<CollisionFinding> lint_collision(const NifFile& nif);

}
