#include "fo4/core/error.hpp"
#include "gltf_internal.hpp"
#include "fo4/nif/structure.hpp"
#include "fo4/nif/shader.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <type_traits>

// --- gltf_export.cpp ---
namespace fo4::nif {
namespace {

using Matrix = std::array<float, 16>;

constexpr std::uint32_t k_glb_magic = 0x46546C67U;
constexpr std::uint32_t k_glb_version = 2;
constexpr std::uint32_t k_json_chunk = 0x4E4F534AU;
constexpr std::uint32_t k_bin_chunk = 0x004E4942U;
constexpr std::uint32_t k_unsigned_byte = 5121;
constexpr std::uint32_t k_unsigned_short = 5123;
constexpr std::uint32_t k_float = gltf::k_float_component;

constexpr Matrix k_identity{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
constexpr float k_metres_per_nif_unit = 0.0142875f;
constexpr Matrix k_nif_to_metres_y_up{k_metres_per_nif_unit, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, -k_metres_per_nif_unit, 0.0f, 0.0f, k_metres_per_nif_unit, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};

struct GltfNode {
  std::string name;
  std::size_t parent{0};
  std::optional<Matrix> matrix;
  std::optional<std::size_t> mesh;
  std::optional<std::size_t> skin;
};

void put_u16(std::vector<std::byte>& out, std::uint16_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFFU));
  out.push_back(static_cast<std::byte>(value >> 8U));
}

void put_u32(std::vector<std::byte>& out, std::uint32_t value) {
  for (std::uint32_t shift = 0; shift < 32; shift += 8) out.push_back(static_cast<std::byte>(value >> shift));
}

template <typename T>
std::vector<std::byte> pack(const std::vector<T>& values) {
  std::vector<std::byte> out;
  for (const auto value : values) {
    if constexpr (std::is_same_v<T, float>) {
      put_u32(out, std::bit_cast<std::uint32_t>(value));
    } else if constexpr (sizeof(T) == 2) {
      put_u16(out, value);
    } else {
      out.push_back(static_cast<std::byte>(value));
    }
  }
  return out;
}

bool is_root(const NifFile& nif, std::uint32_t block) {
  return std::ranges::find(nif.roots(), block) != nif.roots().end();
}

Transform bind_transform(const Bone& bone) {
  Transform xf;
  std::ranges::copy(bone.translation, xf.t);
  std::ranges::copy(bone.rotation, xf.r);
  xf.s = bone.scale;
  return xf;
}

void require_finite(const Matrix& m, std::size_t offset) {
  if (!std::ranges::all_of(m, [](float value) { return std::isfinite(value); })) {
    throw parse_error(offset, "transform is not finite");
  }
}

Matrix column_major(const Transform& xf, std::size_t offset) {
  Matrix m{};
  for (std::size_t col = 0; col < 3; ++col) {
    for (std::size_t row = 0; row < 3; ++row) m[col * 4 + row] = xf.s * xf.r[row * 3 + col];
    m[12 + col] = xf.t[col];
  }
  m[15] = 1.0f;
  require_finite(m, offset);
  return m;
}

Matrix inverse_column_major(const Transform& xf, std::size_t offset) {
  if (xf.s == 0.0f) throw parse_error(offset, "bone transform has zero scale, so it has no inverse");
  Matrix m{};
  for (std::size_t row = 0; row < 3; ++row) {
    float along = 0.0f;
    for (std::size_t col = 0; col < 3; ++col) m[col * 4 + row] = xf.r[col * 3 + row] / xf.s;
    for (std::size_t j = 0; j < 3; ++j) along += xf.r[j * 3 + row] * xf.t[j];
    m[12 + row] = -along / xf.s;
  }
  m[15] = 1.0f;
  require_finite(m, offset);
  return m;
}

nlohmann::json position_bounds(const Shape& shape, std::size_t offset) {
  constexpr float inf = std::numeric_limits<float>::infinity();
  std::array<float, 3> low{inf, inf, inf};
  std::array<float, 3> high{-inf, -inf, -inf};
  for (std::size_t i = 0; i < shape.verts.size(); ++i) {
    const float value = shape.verts[i];
    if (!std::isfinite(value)) throw parse_error(offset, "vertex position is not finite");
    low[i % 3] = std::min(low[i % 3], value);
    high[i % 3] = std::max(high[i % 3], value);
  }
  return {{"min", low}, {"max", high}};
}

}  // namespace

namespace gltf {

std::vector<std::byte> assemble_glb(nlohmann::json& document, const std::vector<std::byte>& bin) {
  std::string json = document.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
  while (json.size() % 4 != 0) json.push_back(' ');
  const bool has_bin = !bin.empty();
  const std::size_t total = 12 + 8 + json.size() + (has_bin ? 8 + bin.size() : 0);

  std::vector<std::byte> out;
  out.reserve(total);
  put_u32(out, k_glb_magic);
  put_u32(out, k_glb_version);
  put_u32(out, static_cast<std::uint32_t>(total));
  put_u32(out, static_cast<std::uint32_t>(json.size()));
  put_u32(out, k_json_chunk);
  for (const char ch : json) out.push_back(static_cast<std::byte>(ch));
  if (has_bin) {
    put_u32(out, static_cast<std::uint32_t>(bin.size()));
    put_u32(out, k_bin_chunk);
    out.insert(out.end(), bin.begin(), bin.end());
  }
  return out;
}

std::vector<float> tangent_frames(const Shape& shape) {
  const std::size_t count = shape.verts.size() / 3;
  std::vector<float> out;
  out.reserve(count * 4);
  for (std::size_t v = 0; v < count; ++v) {
    const std::size_t at = v * 3;
    const float* n = &shape.normals[at];
    const float* t = &shape.tangents[at];
    const float* b = &shape.bitangents[at];
    const float along_tangent = (n[1] * b[2] - n[2] * b[1]) * t[0] + (n[2] * b[0] - n[0] * b[2]) * t[1] +
                                (n[0] * b[1] - n[1] * b[0]) * t[2];
    out.insert(out.end(), {b[0], b[1], b[2], along_tangent < 0.0f ? -1.0f : 1.0f});
  }
  return out;
}

}  // namespace gltf

GltfExport export_glb(const NifFile& nif, const GltfOptions& options) {
  const auto shapes = read_shapes(nif);
  GltfExport result;

  std::vector<GltfNode> nodes(1);
  nodes[0].name = "nif_units_to_metres_z_up_to_y_up";
  nodes[0].matrix = k_nif_to_metres_y_up;

  for (const auto& node : nif.nodes()) {
    GltfNode out;
    out.name = node.name;
    out.parent = node.parent < 0 ? 0 : static_cast<std::size_t>(node.parent) + 1;
    out.matrix = is_root(nif, node.block) ? k_identity : column_major(node.local, nif.blocks().at(node.block).offset);
    nodes.push_back(std::move(out));
  }

  const std::size_t shape_base = nodes.size();
  for (const auto& shape : shapes) {
    GltfNode out;
    out.name = shape.name;
    out.parent = shape.parent_node < 0 ? 0 : static_cast<std::size_t>(shape.parent_node) + 1;
    out.matrix = is_root(nif, shape.block) ? k_identity
                                           : column_major(block_transform(nif, shape.block), nif.blocks().at(shape.block).offset);
    nodes.push_back(std::move(out));
  }

  gltf::BinaryChunk bin;
  gltf::TextureTable textures(options, bin, result);
  nlohmann::json meshes = nlohmann::json::array();
  nlohmann::json skins = nlohmann::json::array();
  nlohmann::json materials = nlohmann::json::array();

  for (std::size_t k = 0; k < shapes.size(); ++k) {
    const auto& shape = shapes[k];
    const std::size_t vertex_count = shape.verts.size() / 3;
    if (vertex_count == 0 || shape.tris.empty()) continue;
    const std::size_t offset = nif.blocks().at(shape.block).offset;
    if (shape.skin_lost) {
      throw parse_error(offset, "shape \"" + shape.name + "\" (block " + std::to_string(shape.block) +
                                    ") lost its skin data: " + shape.warning);
    }
    const bool skinned = !shape.bones.empty() && shape.bone_indices.size() == vertex_count * 4 &&
                         shape.weights.size() == vertex_count * 4;

    nlohmann::json attributes = nlohmann::json::object();
    attributes["POSITION"] = bin.add_accessor(pack(shape.verts), k_float, vertex_count, "VEC3",
                                              position_bounds(shape, offset));
    if (shape.normals.size() == shape.verts.size()) {
      attributes["NORMAL"] = bin.add_accessor(pack(shape.normals), k_float, vertex_count, "VEC3");
      if (options.tangents && shape.tangents.size() == shape.verts.size() &&
          shape.bitangents.size() == shape.verts.size()) {
        attributes["TANGENT"] = bin.add_accessor(pack(gltf::tangent_frames(shape)), k_float, vertex_count, "VEC4");
      }
    }
    if (shape.uvs.size() == vertex_count * 2) {
      attributes["TEXCOORD_0"] = bin.add_accessor(pack(shape.uvs), k_float, vertex_count, "VEC2");
    }
    if (options.vertex_colours && shape.colors.size() == vertex_count * 4) {
      attributes["COLOR_0"] = bin.add_accessor(pack(shape.colors), k_float, vertex_count, "VEC4");
    }

    const std::size_t mesh_index = shape_base + k;
    if (skinned) {
      attributes["JOINTS_0"] = bin.add_accessor(pack(shape.bone_indices), k_unsigned_byte, vertex_count, "VEC4");
      attributes["WEIGHTS_0"] = bin.add_accessor(pack(shape.weights), k_float, vertex_count, "VEC4");

      nlohmann::json joints = nlohmann::json::array();
      std::vector<float> inverse_binds;
      for (const auto& bone : shape.bones) {
        const auto bind = bind_transform(bone);
        const auto node = bone.block < 0 ? -1 : nif.node_for_block(static_cast<std::uint32_t>(bone.block));
        if (node >= 0) {
          joints.push_back(static_cast<std::size_t>(node) + 1);
        } else {
          GltfNode joint;
          joint.name = bone.name;
          joint.matrix = inverse_column_major(bind, offset);
          joints.push_back(nodes.size());
          nodes.push_back(std::move(joint));
        }
        const auto matrix = column_major(bind, offset);
        inverse_binds.insert(inverse_binds.end(), matrix.begin(), matrix.end());
      }
      const auto ibm = bin.add_accessor(pack(inverse_binds), k_float, shape.bones.size(), "MAT4");
      skins.push_back({{"joints", joints}, {"inverseBindMatrices", ibm}});
      nodes[mesh_index].skin = skins.size() - 1;
      nodes[mesh_index].matrix.reset();
    }

    const auto indices = bin.add_accessor(pack(shape.tris), k_unsigned_short, shape.tris.size(), "SCALAR");
    nlohmann::json primitive;
    primitive["attributes"] = attributes;
    primitive["indices"] = indices;
    if (options.materials) {
      materials.push_back(gltf::shape_material(nif, shape, options, textures, result));
      primitive["material"] = materials.size() - 1;
    }
    nlohmann::json primitives = nlohmann::json::array();
    primitives.push_back(primitive);
    meshes.push_back({{"name", shape.name}, {"primitives", primitives}});
    nodes[mesh_index].mesh = meshes.size() - 1;
  }

  std::vector<std::vector<std::size_t>> children(nodes.size());
  for (std::size_t i = 1; i < nodes.size(); ++i) children[nodes[i].parent].push_back(i);

  nlohmann::json json_nodes = nlohmann::json::array();
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    const auto& node = nodes[i];
    nlohmann::json out{{"name", node.name}};
    if (node.matrix) out["matrix"] = *node.matrix;
    if (node.mesh) out["mesh"] = *node.mesh;
    if (node.skin) out["skin"] = *node.skin;
    if (!children[i].empty()) out["children"] = children[i];
    json_nodes.push_back(std::move(out));
  }

  nlohmann::json scenes = nlohmann::json::array();
  scenes.push_back({{"nodes", nlohmann::json::array({0})}});
  nlohmann::json document{
      {"asset", {{"version", "2.0"}, {"generator", "Radicle nif glTF export"}}},
      {"scene", 0},
      {"scenes", scenes},
      {"nodes", json_nodes},
  };
  if (!meshes.empty()) document["meshes"] = meshes;
  if (!skins.empty()) document["skins"] = skins;
  if (!materials.empty()) document["materials"] = materials;
  textures.write(document);
  bin.finish(document);
  result.glb = gltf::assemble_glb(document, bin.bytes());
  return result;
}

}

// --- mesh_plain.cpp ---
namespace fo4::nif {
namespace {

using Vec = std::array<double, 3>;
using Basis = std::array<double, 9>;

struct Affine {
  Basis a{1, 0, 0, 0, 1, 0, 0, 0, 1};
  Vec t{};
};

constexpr Basis k_engine_axes{1, 0, 0, 0, 0, 1, 0, -1, 0};
constexpr Basis k_engine_axes_inverse{1, 0, 0, 0, 0, -1, 0, 1, 0};
constexpr std::size_t k_influences = 4;

Affine from_transform(const Transform& xf) {
  Affine out;
  for (std::size_t i = 0; i < 9; ++i) out.a[i] = static_cast<double>(xf.s) * static_cast<double>(xf.r[i]);
  for (std::size_t i = 0; i < 3; ++i) out.t[i] = xf.t[i];
  return out;
}

Vec rotate(const Basis& m, const Vec& v) {
  Vec out{};
  for (std::size_t row = 0; row < 3; ++row) out[row] = m[row * 3] * v[0] + m[row * 3 + 1] * v[1] + m[row * 3 + 2] * v[2];
  return out;
}

Vec transform_point(const Affine& m, const Vec& p) {
  auto out = rotate(m.a, p);
  for (std::size_t i = 0; i < 3; ++i) out[i] += m.t[i];
  return out;
}

Basis multiply(const Basis& x, const Basis& y) {
  Basis out{};
  for (std::size_t row = 0; row < 3; ++row) {
    for (std::size_t col = 0; col < 3; ++col) {
      for (std::size_t k = 0; k < 3; ++k) out[row * 3 + col] += x[row * 3 + k] * y[k * 3 + col];
    }
  }
  return out;
}

Affine compose(const Affine& outer, const Affine& inner) {
  Affine out;
  out.a = multiply(outer.a, inner.a);
  out.t = transform_point(outer, inner.t);
  return out;
}

double determinant(const Basis& m) {
  return m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
}

bool invert(const Affine& m, Affine& out) {
  const double det = determinant(m.a);
  if (!std::isfinite(det) || std::fabs(det) < 1e-30) return false;
  const auto& a = m.a;
  out.a = {(a[4] * a[8] - a[5] * a[7]) / det, (a[2] * a[7] - a[1] * a[8]) / det, (a[1] * a[5] - a[2] * a[4]) / det,
           (a[5] * a[6] - a[3] * a[8]) / det, (a[0] * a[8] - a[2] * a[6]) / det, (a[2] * a[3] - a[0] * a[5]) / det,
           (a[3] * a[7] - a[4] * a[6]) / det, (a[1] * a[6] - a[0] * a[7]) / det, (a[0] * a[4] - a[1] * a[3]) / det};
  const auto moved = rotate(out.a, m.t);
  for (std::size_t i = 0; i < 3; ++i) out.t[i] = -moved[i];
  return true;
}

float finite(double value, std::size_t offset) {
  if (!std::isfinite(value)) throw parse_error(offset, "mesh value is not finite");
  return static_cast<float>(value);
}

Affine point_map(const Affine& model, double metres_per_unit) {
  Affine out;
  out.a = multiply(k_engine_axes, model.a);
  out.t = rotate(k_engine_axes, model.t);
  for (std::size_t i = 0; i < 9; ++i) out.a[i] *= metres_per_unit;
  for (std::size_t i = 0; i < 3; ++i) out.t[i] *= metres_per_unit;
  return out;
}

PlainTransform engine_transform(const Affine& m, double metres_per_unit, std::size_t offset) {
  const auto basis = multiply(multiply(k_engine_axes, m.a), k_engine_axes_inverse);
  const auto origin = rotate(k_engine_axes, m.t);
  PlainTransform out;
  for (std::size_t col = 0; col < 3; ++col) {
    for (std::size_t row = 0; row < 3; ++row) out.basis[col * 3 + row] = finite(basis[row * 3 + col], offset);
    out.origin[col] = finite(origin[col] * metres_per_unit, offset);
  }
  return out;
}

std::vector<float> points(const Affine& map, const std::vector<float>& verts, std::size_t offset) {
  std::vector<float> out(verts.size());
  for (std::size_t at = 0; at + 2 < verts.size(); at += 3) {
    const auto p = transform_point(map, Vec{verts[at], verts[at + 1], verts[at + 2]});
    for (std::size_t i = 0; i < 3; ++i) out[at + i] = finite(p[i], offset);
  }
  return out;
}

std::vector<float> directions(const Basis& map, const std::vector<float>& values, std::size_t width, bool mirrored) {
  std::vector<float> out(values.size());
  for (std::size_t at = 0; at + width <= values.size(); at += width) {
    auto v = rotate(map, Vec{values[at], values[at + 1], values[at + 2]});
    const double length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (length > 0.0 && std::isfinite(length)) {
      for (auto& component : v) component /= length;
    }
    for (std::size_t i = 0; i < 3; ++i) out[at + i] = static_cast<float>(v[i]);
    if (width == 4) out[at + 3] = mirrored ? -values[at + 3] : values[at + 3];
  }
  return out;
}

std::vector<std::uint32_t> indices(const std::vector<std::uint16_t>& tris, bool flip) {
  std::vector<std::uint32_t> out(tris.begin(), tris.end());
  if (!flip) return out;
  for (std::size_t at = 0; at + 2 < out.size(); at += 3) std::swap(out[at + 1], out[at + 2]);
  return out;
}

void bounds(PlainPart& part) {
  constexpr float inf = std::numeric_limits<float>::infinity();
  float low[3]{inf, inf, inf};
  float high[3]{-inf, -inf, -inf};
  for (std::size_t at = 0; at + 2 < part.positions.size(); at += 3) {
    for (std::size_t i = 0; i < 3; ++i) {
      low[i] = std::min(low[i], part.positions[at + i]);
      high[i] = std::max(high[i], part.positions[at + i]);
    }
  }
  for (std::size_t i = 0; i < 3; ++i) {
    part.bounds_min[i] = low[i];
    part.bounds_max[i] = high[i];
    part.bounds_center[i] = (low[i] + high[i]) * 0.5f;
  }
  float farthest = 0.0f;
  for (std::size_t at = 0; at + 2 < part.positions.size(); at += 3) {
    float squared = 0.0f;
    for (std::size_t i = 0; i < 3; ++i) {
      const float d = part.positions[at + i] - part.bounds_center[i];
      squared += d * d;
    }
    farthest = std::max(farthest, squared);
  }
  part.bounds_radius = std::sqrt(farthest);
}

std::vector<float> unit_weights(const std::vector<float>& weights) {
  std::vector<float> out(weights.size());
  for (std::size_t at = 0; at + k_influences <= weights.size(); at += k_influences) {
    float sum = 0.0f;
    for (std::size_t k = 0; k < k_influences; ++k) {
      const float w = weights[at + k];
      out[at + k] = std::isfinite(w) && w > 0.0f ? w : 0.0f;
      sum += out[at + k];
    }
    if (sum <= 0.0f) continue;
    for (std::size_t k = 0; k < k_influences; ++k) out[at + k] /= sum;
  }
  return out;
}

Affine skin_to_bone(const Bone& bone) {
  Transform xf;
  for (std::size_t i = 0; i < 3; ++i) xf.t[i] = bone.translation[i];
  for (std::size_t i = 0; i < 9; ++i) xf.r[i] = bone.rotation[i];
  xf.s = bone.scale;
  return from_transform(xf);
}

struct SkinSpace {
  Affine skin_to_model;
  Affine model_to_skin;
};

SkinSpace skin_space(const NifFile& nif, const Shape& shape, std::size_t offset) {
  SkinSpace out;
  for (const auto& bone : shape.bones) {
    if (bone.block < 0 || nif.node_for_block(static_cast<std::uint32_t>(bone.block)) < 0) continue;
    const auto to_global = from_transform(shape_to_world(nif, static_cast<std::uint32_t>(bone.block)));
    out.skin_to_model = compose(to_global, skin_to_bone(bone));
    if (!invert(out.skin_to_model, out.model_to_skin)) throw parse_error(offset, "skin transform has no inverse");
    break;
  }
  return out;
}

PlainSkin build_skin(const Shape& shape, const SkinSpace& space, double metres_per_unit, std::size_t offset) {
  PlainSkin skin;
  for (const auto& bone : shape.bones) {
    skin.bone_names.push_back(bone.name);
    skin.inverse_binds.push_back(engine_transform(compose(skin_to_bone(bone), space.model_to_skin), metres_per_unit, offset));
  }
  skin.bone_indices.assign(shape.bone_indices.begin(), shape.bone_indices.end());
  skin.bone_weights = unit_weights(shape.weights);
  for (std::size_t i = 0; i < skin.bone_indices.size(); ++i) {
    if (skin.bone_weights[i] == 0.0f) skin.bone_indices[i] = 0;
  }
  return skin;
}

bool block_is(const NifFile& nif, std::int32_t block, std::string_view type) {
  return block >= 0 && static_cast<std::size_t>(block) < nif.blocks().size() &&
         nif.blocks()[static_cast<std::size_t>(block)].type == type;
}

std::string slot(const std::vector<std::string>& textures, std::size_t index) {
  return index < textures.size() ? textures[index] : std::string{};
}

void apply_flags(PlainMaterial& material, const ShaderFlags& flags) {
  const auto names = shader_flag_names(flags);
  const auto on = [&names](std::string_view name) { return std::find(names.begin(), names.end(), name) != names.end(); };
  auto& out = material.flags;
  out.two_sided = on("Double_Sided");
  out.vertex_colors = on("Vertex_Colors");
  out.vertex_alpha = on("Vertex_Alpha");
  out.z_write = on("ZBuffer_Write");
  out.cast_shadows = on("Cast_Shadows");
  out.model_space_normals = on("Model_Space_Normals");
  out.decal = on("Decal");
  out.specular = on("Specular");
  out.environment_mapping = on("Environment_Mapping");
  out.own_emit = on("Own_Emit");
  out.glow_map = on("Glow_Map");
  out.palette_color = on("GreyscaleToPalette_Color");
  out.hair = on("Hair");
}

void read_lighting(const NifFile& nif, std::uint32_t block, PlainMaterial& material) {
  const auto shader = read_lighting_shader(nif, block);
  material.kind = PlainMaterialKind::lighting;
  material.key = shader.name;
  material.shader_kind = std::string(lighting_type_name(shader.shader_type));
  material.diffuse = slot(shader.textures, 0);
  material.normal = slot(shader.textures, 1);
  material.glow = slot(shader.textures, 2);
  material.greyscale = slot(shader.textures, 3);
  material.cubemap = slot(shader.textures, 4);
  material.env_mask = slot(shader.textures, 5);
  material.smooth_spec = slot(shader.textures, 7);
  std::copy_n(shader.uv_offset, 2, material.uv_offset);
  std::copy_n(shader.uv_scale, 2, material.uv_scale);
  material.has_skin_tint = shader.has_skin_tint;
  std::copy_n(shader.skin_tint, 3, material.skin_tint);
  material.skin_tint_alpha = shader.has_skin_tint ? shader.skin_tint[3] : 0.0f;
  apply_flags(material, shader.flags);
  material.shader_type = shader.shader_type;
  material.shader_flags1 = shader.flags.word1;
  material.shader_flags2 = shader.flags.word2;
  material.texture_clamp = shader.texture_clamp;
  std::copy_n(shader.emissive_color, 3, material.emissive_color);
  material.emissive_multiple = shader.emissive_multiple;
  material.env_map_scale = shader.env_map_scale;
  material.has_env_map = shader.has_env_map;
  material.root_material = shader.root_material;
  auto& values = material.lighting;
  values.glossiness = shader.smoothness;
  std::copy_n(shader.specular_color, 3, values.specular_color);
  values.specular_strength = shader.specular_strength;
  values.alpha = shader.alpha;
  values.fresnel_power = shader.fresnel_power;
  values.subsurface_rolloff = shader.subsurface_rolloff;
  values.rimlight_power = shader.rimlight_power;
  values.backlight_power = shader.backlight_power;
  values.has_backlight = shader.has_backlight;
  values.grayscale_to_palette_scale = shader.grayscale_to_palette_scale;
  values.has_grayscale_to_palette_scale = shader.has_grayscale_to_palette_scale;
}

void read_effect(const NifFile& nif, std::uint32_t block, PlainMaterial& material) {
  const auto effect = read_effect_shader(nif, block);
  material.kind = PlainMaterialKind::effect;
  material.key = effect.name;
  material.shader_kind = "Effect";
  material.diffuse = effect.source_texture;
  material.greyscale = slot(effect.textures, 1);
  material.cubemap = slot(effect.textures, 2);
  material.normal = slot(effect.textures, 3);
  material.env_mask = slot(effect.textures, 4);
  std::copy_n(effect.uv_offset, 2, material.uv_offset);
  std::copy_n(effect.uv_scale, 2, material.uv_scale);
  apply_flags(material, effect.flags);
  material.shader_flags1 = effect.flags.word1;
  material.shader_flags2 = effect.flags.word2;
  material.texture_clamp = effect.texture_clamp;
  std::copy_n(effect.base_color, 3, material.emissive_color);
  material.emissive_multiple = effect.base_color_scale;
  material.env_map_scale = effect.env_map_scale;
  material.has_env_map = effect.offsets.env_map_scale != 0;
  auto& values = material.effect;
  std::copy_n(effect.base_color, 4, values.base_color);
  values.base_color_scale = effect.base_color_scale;
  values.falloff_start_angle = effect.falloff_start_angle;
  values.falloff_stop_angle = effect.falloff_stop_angle;
  values.falloff_start_opacity = effect.falloff_start_opacity;
  values.falloff_stop_opacity = effect.falloff_stop_opacity;
  values.soft_falloff_depth = effect.soft_falloff_depth;
}

PlainMaterial read_material(const NifFile& nif, const Shape& shape) {
  PlainMaterial material;
  const auto block = static_cast<std::uint32_t>(shape.shader_ref);
  const auto& type = nif.blocks().at(block).type;
  if (type == "BSLightingShaderProperty") {
    read_lighting(nif, block, material);
  } else if (type == "BSEffectShaderProperty") {
    read_effect(nif, block, material);
  } else {
    material.kind = PlainMaterialKind::other;
    material.shader_kind = type;
  }
  if (block_is(nif, shape.alpha_ref, "NiAlphaProperty")) {
    const auto alpha = read_alpha(nif, static_cast<std::uint32_t>(shape.alpha_ref));
    material.alpha_property = {true, static_cast<std::uint8_t>(alpha.source_blend),
                               static_cast<std::uint8_t>(alpha.destination_blend), alpha.threshold};
    if (alpha.blend_enabled) {
      material.alpha_mode = PlainAlphaMode::blend;
    } else if (alpha.test_enabled) {
      material.alpha_mode = PlainAlphaMode::mask;
      material.alpha_cutoff = static_cast<float>(alpha.threshold) / 255.0f;
    }
  }
  return material;
}

class MaterialTable {
public:
  std::int32_t index_of(const NifFile& nif, const Shape& shape) {
    const auto key = std::make_pair(shape.shader_ref, shape.alpha_ref);
    if (const auto found = index_.find(key); found != index_.end()) return found->second;
    materials_.push_back(read_material(nif, shape));
    const auto at = static_cast<std::int32_t>(materials_.size() - 1);
    index_.emplace(key, at);
    return at;
  }

  std::vector<PlainMaterial> take() { return std::move(materials_); }

private:
  std::map<std::pair<std::int32_t, std::int32_t>, std::int32_t> index_;
  std::vector<PlainMaterial> materials_;
};

double metres_per_unit(const PlainMeshOptions& options) {
  const float units = options.units_per_metre == 0.0f ? k_hknp_game_units_per_metre : options.units_per_metre;
  if (!std::isfinite(units) || units <= 0.0f) throw std::invalid_argument("units_per_metre must be finite and positive");
  return 1.0 / static_cast<double>(units);
}

bool is_skinned(const Shape& shape, std::size_t vertices) {
  return !shape.bones.empty() && shape.bone_indices.size() == vertices * k_influences &&
         shape.weights.size() == vertices * k_influences;
}

PlainPart build_part(const NifFile& nif, const Shape& shape, double scale, bool flip, MaterialTable& materials) {
  const std::size_t offset = nif.blocks().at(shape.block).offset;
  const std::size_t count = shape.verts.size() / 3;
  const bool skinned = is_skinned(shape, count);

  SkinSpace space;
  Affine model;
  if (skinned) {
    space = skin_space(nif, shape, offset);
    model = space.skin_to_model;
  } else {
    model = from_transform(shape_to_global(nif, shape.block));
  }
  const Basis direction_map = multiply(k_engine_axes, model.a);
  const bool mirrored = determinant(model.a) < 0.0;

  PlainPart part;
  part.block = shape.block;
  part.name = shape.name;
  part.warning = shape.warning;
  part.positions = points(point_map(model, scale), shape.verts, offset);
  const bool has_normals = shape.normals.size() == shape.verts.size();
  if (has_normals) part.normals = directions(direction_map, shape.normals, 3, false);
  if (has_normals && shape.tangents.size() == shape.verts.size() && shape.bitangents.size() == shape.verts.size()) {
    part.tangents = directions(direction_map, gltf::tangent_frames(shape), 4, mirrored);
  }
  if (shape.uvs.size() == count * 2) part.uv0 = shape.uvs;
  if (shape.uvs2.size() == count * 2) part.uv1 = shape.uvs2;
  if (shape.colors.size() == count * 4) part.colors = shape.colors;
  part.indices = indices(shape.tris, flip != mirrored);
  bounds(part);
  if (skinned) part.skin = build_skin(shape, space, scale, offset);

  if (shape.shader_ref >= 0 && static_cast<std::size_t>(shape.shader_ref) < nif.blocks().size()) {
    try {
      part.material = materials.index_of(nif, shape);
    } catch (const parse_error& error) {
      const std::string note = std::string{"material: "} + error.parse_message();
      part.warning = part.warning.empty() ? note : part.warning + "; " + note;
    }
  }
  return part;
}

}

PlainMesh read_plain_mesh(const NifFile& nif, const std::vector<Shape>& shapes, const PlainMeshOptions& options) {
  const double scale = metres_per_unit(options);
  PlainMesh mesh;
  MaterialTable materials;
  for (const auto& shape : shapes) {
    if (shape.verts.empty() || shape.tris.empty()) continue;
    mesh.parts.push_back(build_part(nif, shape, scale, options.flip_winding, materials));
  }
  mesh.materials = materials.take();
  return mesh;
}

PlainMesh read_plain_mesh(const NifFile& nif, const PlainMeshOptions& options) {
  return read_plain_mesh(nif, read_shapes(nif), options);
}

}
