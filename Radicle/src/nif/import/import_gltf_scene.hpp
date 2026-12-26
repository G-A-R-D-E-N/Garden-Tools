#pragma once

#include "fo4/nif/nif.hpp"
#include "fo4/nif/nif_write.hpp"
#include "../gltf/gltf_read.hpp"
#include "import_gltf_mesh.hpp"
#include "import_mesh.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fo4::nif::import_detail {

struct GltfNode {
  std::string name;
  std::int32_t parent{-1};
  Transform local;
  std::vector<GltfPrimitive> primitives;
};

struct GltfScene {
  std::vector<GltfNode> nodes;
  std::array<Vec3, 2> bounds{};
  std::vector<Vec3> collision_positions;
  std::vector<std::uint32_t> collision_tris;
  bool skinned{false};
};

GltfScene read_scene(const gltf_detail::Document& doc, const ImportOptions& options, const BoneNames* bones,
                     const NifFile* skeleton = nullptr);

std::vector<std::byte> build_gltf_nif(const GltfScene& scene, const NifFile* skeleton, const ImportOptions& options);

}
