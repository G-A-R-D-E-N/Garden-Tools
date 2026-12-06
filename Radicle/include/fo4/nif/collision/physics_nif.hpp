#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace fo4::nif {

struct PhysicsMeshInput {
  std::vector<float> positions;
  std::vector<std::uint16_t> indices;
};

std::vector<std::byte> build_physics_nif(std::string_view node_name, std::span<const PhysicsMeshInput> meshes);

}
