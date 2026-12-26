#pragma once

#include "fo4/nif/nif.hpp"
#include "fo4/nif/nif_write.hpp"
#include "../gltf/gltf_frame.hpp"
#include "../gltf/gltf_read.hpp"
#include "import_mesh.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fo4::nif::import_detail {

using BoneNames = std::unordered_map<std::string, std::size_t>;

struct GltfMaterial {
  std::string diffuse;
  std::string normal;
  std::string bgsm;
};

struct GltfPrimitive {
  Mesh mesh;
  GltfMaterial material;
  std::vector<std::string> bone_names;
  std::vector<Transform> bone_binds;
  std::vector<Vec3> collision_positions;
  std::vector<std::uint32_t> collision_tris;
  std::vector<Influence> collision_bones;
  std::vector<Vec4> collision_weights;
};

// Throws for a path that climbs out of Data or is absolute outside a folder of this name.
std::string data_path(std::string text, std::string_view folder, const std::string& label);
// Keeps a relative path as written; anything else goes through data_path.
std::string recorded_path(const std::string& text, std::string_view folder, const std::string& label);

GltfPrimitive decode_primitive(const gltf_detail::Document& doc, const nlohmann::json& primitive,
                               const std::string& shape_name, std::optional<std::size_t> skin,
                               const gltf_detail::Frame& frame, const BoneNames* bones, const ImportOptions& options);

}
