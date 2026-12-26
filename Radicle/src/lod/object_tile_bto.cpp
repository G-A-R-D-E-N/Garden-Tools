#include "fo4/lod/object_tile.hpp"

#include "../nif/write/write_model.hpp"

#include "fo4/core/constants.hpp"
#include "fo4/lod/object_atlas.hpp"
#include "object_tile_group.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::lod {
namespace {

using namespace tile_group;
using namespace nif::write_detail;

constexpr std::uint32_t k_node_flags = 14;
constexpr std::uint64_t k_flag_vertex_uv_normal = 0x0b;
constexpr std::uint64_t k_flag_tangents = 0x10;
constexpr std::uint64_t k_flag_colors = 0x20;
// Invariant: the dword offsets sit in nibbles above the stride: uv at 8, normal at 16, tangent at 20, colour at 24.
constexpr std::uint64_t k_offset_uv = 2ULL << 8U;
constexpr std::uint64_t k_offset_normal = 3ULL << 16U;
constexpr std::uint64_t k_offset_tangent = 4ULL << 20U;

// Invariant: stride and descriptor come from one place, so the offsets, the flags and the stride move together.
struct VertexLayout {
  bool tangents{true};
  bool colors{false};
  std::uint64_t stride() const { return 16U + (tangents ? 4U : 0U) + (colors ? 4U : 0U); }
  std::uint64_t descriptor() const {
    std::uint64_t flags = k_flag_vertex_uv_normal | (tangents ? k_flag_tangents : 0U) | (colors ? k_flag_colors : 0U);
    std::uint64_t offsets = k_offset_uv | k_offset_normal | (tangents ? k_offset_tangent : 0ULL);
    if (colors) offsets |= static_cast<std::uint64_t>(tangents ? 5U : 4U) << 24U;
    return (flags << 44U) | offsets | (stride() / 4U);
  }
};

bool carries_color(const ObjectTileShape& shape, const ObjectLodOptions& options) {
  if (options.no_vertex_colors) return false;
  for (const auto& vertex : shape.vertices) {
    if (vertex.color != std::array<std::uint8_t, 4>{255, 255, 255, 255}) return true;
  }
  return false;
}

constexpr std::uint32_t k_shader_flags1 = 0x80400001U;
constexpr std::uint32_t k_shader_flags2 = 0x5U;
constexpr std::size_t k_texture_slots = 10;
constexpr std::array<float, 13> k_identity{0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f,
                                           0.0f, 0.0f, 1.0f, 1.0f};
constexpr std::int32_t k_block_root = 0;
constexpr std::int32_t k_obj_name = 0;
constexpr std::string_view k_toggle_name = "ToggleRefID";

void put_float(Bytes& out, float value) { append_int(out, std::bit_cast<std::uint32_t>(value)); }

void append_av(Bytes& out, std::int32_t name, float scale, std::int32_t extra = -1,
               const std::array<float, 3>& translation = {0.0f, 0.0f, 0.0f}) {
  append_int(out, name);
  append_int(out, std::uint32_t{extra >= 0 ? 1U : 0U});
  if (extra >= 0) append_int(out, extra);
  append_int(out, std::int32_t{-1});
  append_int(out, k_node_flags);
  for (std::size_t i = 0; i < k_identity.size(); ++i) {
    put_float(out, i < 3 ? translation[i] : (i + 1 == k_identity.size() ? scale : k_identity[i]));
  }
  append_int(out, std::int32_t{-1});
}

std::uint8_t unit_byte(float value) {
  return static_cast<std::uint8_t>(std::floor(std::clamp((value + 1.0f) * 127.5f, 0.0f, 255.0f)));
}

std::array<float, 3> bitangent_of(const ObjectTileVertex& vertex) {
  if (vertex.frame) return {vertex.bx, vertex.by, vertex.bz};
  float bx = vertex.ny * vertex.tz - vertex.nz * vertex.ty;
  float by = vertex.nz * vertex.tx - vertex.nx * vertex.tz;
  float bz = vertex.nx * vertex.ty - vertex.ny * vertex.tx;
  const float length = std::sqrt(bx * bx + by * by + bz * bz);
  if (length > 0.0f) {
    bx /= length;
    by /= length;
    bz /= length;
  }
  return {bx, by, bz};
}

void append_vertex(Bytes& out, const ObjectTileVertex& vertex, const VertexLayout& layout) {
  const auto bitangent = layout.tangents ? bitangent_of(vertex) : std::array<float, 3>{0.0f, 0.0f, 0.0f};
  append_int(out, half_bits_even(vertex.x));
  append_int(out, half_bits_even(vertex.y));
  append_int(out, half_bits_even(vertex.z));
  append_int(out, half_bits_even(bitangent[0]));
  append_int(out, half_bits_even(vertex.u));
  append_int(out, half_bits_even(vertex.v));
  append_int(out, unit_byte(vertex.nx));
  append_int(out, unit_byte(vertex.ny));
  append_int(out, unit_byte(vertex.nz));
  append_int(out, unit_byte(bitangent[1]));
  if (layout.tangents) {
    append_int(out, unit_byte(vertex.tx));
    append_int(out, unit_byte(vertex.ty));
    append_int(out, unit_byte(vertex.tz));
    append_int(out, unit_byte(bitangent[2]));
  }
  if (layout.colors) {
    for (const auto channel : vertex.color) append_int(out, channel);
  }
}

Bytes segment_tail(const ObjectTile& tile, const ObjectTileShape& shape) {
  const auto triangles = static_cast<std::uint32_t>(shape.triangles.size() / 3);
  std::vector<std::pair<std::uint32_t, std::uint32_t>> ranges;
  if (tile.level == 4) {
    for (const auto& segment : shape.segments) ranges.emplace_back(segment.start_index, segment.primitives);
  }
  if (ranges.empty()) ranges.emplace_back(0, triangles);
  Bytes out;
  append_int(out, triangles);
  append_int(out, static_cast<std::uint32_t>(ranges.size()));
  append_int(out, static_cast<std::uint32_t>(ranges.size()));
  for (const auto& [start, primitives] : ranges) {
    append_int(out, start);
    append_int(out, primitives);
    append_int(out, std::uint32_t{0xFFFFFFFFU});
    append_int(out, std::uint32_t{0});
  }
  return out;
}

Bytes alpha_property_block(std::int32_t name_index, std::uint8_t threshold) {
  Bytes out;
  append_int(out, name_index);
  append_int(out, std::uint32_t{0});
  append_int(out, std::uint32_t{0xFFFFFFFFU});
  append_int(out, static_cast<std::uint16_t>(0x12EC));
  append_int(out, threshold);
  return out;
}

struct ShapeBlockSpec {
  std::int32_t name{0};
  std::int32_t shader{0};
  std::int32_t alpha{-1};
  std::int32_t extra{-1};
  float scale{1.0f};
  VertexLayout layout;
};

Bytes shape_block(const ObjectTile& tile, const ObjectTileShape& shape, const ShapeBlockSpec& spec) {
  Bytes out;
  append_av(out, spec.name, spec.scale, spec.extra,
            {static_cast<float>(tile.origin_cell_x) * k_cell_world_units_f32,
             static_cast<float>(tile.origin_cell_y) * k_cell_world_units_f32, 0.0f});
  put_float(out, shape.bound[0]);
  put_float(out, shape.bound[1]);
  put_float(out, shape.bound[2]);
  put_float(out, shape.bound[3]);
  append_int(out, std::int32_t{-1});
  append_int(out, spec.shader);
  append_int(out, spec.alpha);
  append_int(out, spec.layout.descriptor());
  append_int(out, static_cast<std::uint32_t>(shape.triangles.size() / 3));
  append_int(out, static_cast<std::uint16_t>(shape.vertices.size()));
  append_int(out, static_cast<std::uint32_t>(shape.vertices.size() * spec.layout.stride() + shape.triangles.size() * 2));
  for (const auto& vertex : shape.vertices) append_vertex(out, vertex, spec.layout);
  for (const auto index : shape.triangles) append_int(out, index);
  const auto tail = segment_tail(tile, shape);
  out.insert(out.end(), tail.begin(), tail.end());
  return out;
}

Bytes toggle_extra_block(std::int32_t name_index, std::uint32_t reference) {
  Bytes out;
  append_int(out, name_index);
  append_int(out, reference);
  return out;
}

Bytes shader_block(std::int32_t texture_set, float backlight_power) {
  Bytes out;
  append_int(out, k_obj_name);
  append_int(out, std::uint32_t{1});
  append_int(out, k_block_root);
  append_int(out, std::int32_t{-1});
  append_int(out, k_shader_flags1);
  append_int(out, k_shader_flags2);
  append_int(out, std::uint32_t{0});
  append_int(out, std::uint32_t{0});
  append_int(out, std::uint32_t{0x3F800000U});
  append_int(out, std::uint32_t{0x3F800000U});
  append_int(out, texture_set);
  append_int(out, std::uint32_t{0});
  append_int(out, std::uint32_t{0});
  append_int(out, std::uint32_t{0});
  append_int(out, std::uint32_t{0x3F800000U});
  append_int(out, std::uint32_t{1});
  append_int(out, std::uint32_t{0});
  append_int(out, std::uint32_t{0x3F800000U});
  append_int(out, std::uint32_t{0});
  append_int(out, std::uint32_t{0x3F800000U});
  append_int(out, std::uint32_t{0x3F800000U});
  append_int(out, std::uint32_t{0x3F800000U});
  append_int(out, std::uint32_t{0x3F800000U});
  append_int(out, std::uint32_t{0x3F800000U});
  append_int(out, std::uint32_t{0});
  append_int(out, std::uint32_t{0x7F7FFFFFU});
  put_float(out, backlight_power);
  append_int(out, std::uint32_t{0x3F800000U});
  append_int(out, std::uint32_t{0x40A00000U});
  for (int i = 0; i < 6; ++i) append_int(out, std::uint32_t{0xBF800000U});
  return out;
}

std::string tile_texture_path(std::string_view worldspace, ObjectAtlasMap map) {
  std::string path = object_atlas_texture_path(worldspace, map);
  if (path.rfind("Data\\", 0) == 0) path.replace(0, 4, "data");
  return path;
}

std::string export_path(const ObjectTile& tile, std::string_view worldspace) {
  std::string path{worldspace};
  path += "\\Objects\\";
  path += worldspace;
  path += '.' + std::to_string(tile.level) + '.' + std::to_string(tile.origin_cell_x) + '.' +
          std::to_string(tile.origin_cell_y) + ".hkt";
  path.erase(0, 1);
  if (path.size() > 254) path.erase(0, path.size() - 254);
  path.push_back('\0');
  return path;
}

Bytes texture_set_block(std::string_view worldspace) {
  Bytes out;
  append_int(out, static_cast<std::uint32_t>(k_texture_slots));
  for (std::size_t slot = 0; slot < k_texture_slots; ++slot) {
    if (slot == 0) {
      append_sized(out, tile_texture_path(worldspace, ObjectAtlasMap::diffuse));
    } else if (slot == 1) {
      append_sized(out, tile_texture_path(worldspace, ObjectAtlasMap::normal));
    } else if (slot == k_specular_slot) {
      append_sized(out, tile_texture_path(worldspace, ObjectAtlasMap::specular));
    } else {
      append_sized(out, std::string_view{});
    }
  }
  return out;
}

Bytes node_block(std::int32_t name, const std::vector<std::int32_t>& children, std::int32_t bound) {
  Bytes out;
  append_av(out, name, 1.0f);
  append_int(out, std::uint32_t(children.size()));
  for (const auto child : children) append_int(out, child);
  if (bound >= 0) {
    append_int(out, bound);
    append_int(out, std::uint32_t{1});
  }
  return out;
}

Bytes bound_block(std::int32_t data) {
  Bytes out;
  append_int(out, data);
  return out;
}

Bytes aabb_block(const std::array<float, 6>& aabb) {
  Bytes out;
  for (const float value : aabb) put_float(out, value);
  return out;
}

}  // namespace

std::vector<std::byte> write_object_bto(const ObjectTile& tile, std::string_view worldspace,
                                        const ObjectLodOptions& options) {
  if (tile.level <= 0) throw LodError("object tile level must be positive");
  const auto shapes = render_shapes(tile);
  for (const auto& shape : shapes) {
    if (shape.vertices.empty() || shape.triangles.empty()) throw LodError("object tile shape is empty");
    if (shape.vertices.size() > k_max_vertices) throw LodError("object tile shape exceeds 65535 vertices");
    if (shape.triangles.size() % 3 != 0) throw LodError("object tile shape has a partial triangle");
    for (const auto index : shape.triangles) {
      if (index >= shape.vertices.size()) throw LodError("object tile shape has an out-of-range index");
    }
  }
  auto model = nif::write_detail::Model{};
  model.banner = "Gamebryo File Format, Version 20.2.0.7";
  model.version = k_nif_version;
  model.user_version = k_nif_user_version;
  model.bs_version = k_nif_bs_version;
  model.export_strings.assign(3, std::string(1, '\0'));
  model.export_strings.push_back(export_path(tile, worldspace));
  const auto type_index = [&](std::string_view type) {
    const std::string key{type};
    auto found = std::find(model.block_types.begin(), model.block_types.end(), key);
    if (found == model.block_types.end()) found = model.block_types.insert(found, key);
    return static_cast<std::uint16_t>(found - model.block_types.begin());
  };
  const auto string_index = [&](std::string_view text) {
    const std::string key{text};
    auto found = std::find(model.strings.begin(), model.strings.end(), key);
    if (found == model.strings.end()) found = model.strings.insert(found, key);
    return static_cast<std::int32_t>(found - model.strings.begin());
  };
  const auto add_block = [&](std::vector<Bytes>& blocks, Bytes block, std::string_view type) {
    blocks.push_back(std::move(block));
    model.block_type_index.push_back(type_index(type));
  };
  struct GroupLayout {
    std::int32_t node{0};
    std::int32_t shape{0};
    std::int32_t extra{-1};
    std::int32_t shader{0};
    std::int32_t alpha{-1};
    std::int32_t bound{0};
    std::int32_t aabb{0};
  };
  const auto clamped_default = static_cast<std::uint8_t>(std::clamp(options.default_alpha_threshold, 0, 255));
  std::vector<GroupLayout> layout(shapes.size());
  std::int32_t texture_set_index = -1;
  std::int32_t cursor = k_block_root + 1;
  for (std::size_t index = 0; index < shapes.size(); ++index) {
    auto& group = layout[index];
    group.node = cursor++;
    group.shape = cursor++;
    if (shapes[index].toggle_ref != 0) group.extra = cursor++;
    group.shader = cursor++;
    if (index == 0) texture_set_index = cursor++;
    if (shapes[index].name == "obj-at") group.alpha = cursor++;
    group.bound = cursor++;
    group.aabb = cursor++;
  }
  std::vector<std::int32_t> node_indices;
  for (const auto& group : layout) node_indices.push_back(group.node);
  const float level_scale = static_cast<float>(tile.level);
  std::vector<Bytes> blocks;
  add_block(blocks, node_block(string_index("obj"), node_indices, -1), "NiNode");
  for (std::size_t index = 0; index < shapes.size(); ++index) {
    const auto& shape = shapes[index];
    const auto& group = layout[index];
    const bool alpha = shape.name == "obj-at";
    VertexLayout vertex_layout;
    vertex_layout.tangents = !options.no_tangents;
    vertex_layout.colors = carries_color(shape, options);
    add_block(blocks, node_block(string_index(""), {group.shape}, group.bound), "BSMultiBoundNode");
    const ShapeBlockSpec spec{string_index(alpha ? "obj-at" : "obj"), group.shader, group.alpha, group.extra,
                              level_scale, vertex_layout};
    add_block(blocks, shape_block(tile, shape, spec), "BSSubIndexTriShape");
    if (group.extra >= 0) {
      add_block(blocks, toggle_extra_block(string_index(k_toggle_name), shape.toggle_ref), "NiIntegerExtraData");
    }
    add_block(blocks, shader_block(texture_set_index, shape.backlight_power), "BSLightingShaderProperty");
    if (index == 0) add_block(blocks, texture_set_block(worldspace), "BSShaderTextureSet");
    if (alpha) {
      const auto threshold =
          shape.alpha_threshold >= 0 ? static_cast<std::uint8_t>(shape.alpha_threshold) : clamped_default;
      add_block(blocks, alpha_property_block(string_index(""), threshold), "NiAlphaProperty");
    }
    add_block(blocks, bound_block(group.aabb), "BSMultiBound");
    const std::array<float, 6> aabb{
        static_cast<float>(tile.origin_cell_x) * k_cell_world_units_f32 + shape.bound[0] * level_scale,
        static_cast<float>(tile.origin_cell_y) * k_cell_world_units_f32 + shape.bound[1] * level_scale,
        shape.bound[2] * level_scale, shape.extents[0] * level_scale, shape.extents[1] * level_scale,
        shape.extents[2] * level_scale};
    add_block(blocks, aabb_block(aabb), "BSMultiBoundAABB");
  }
  model.blocks = std::move(blocks);
  model.roots = {k_block_root};
  for (const auto& text : model.strings) {
    model.max_string_length = std::max(model.max_string_length, static_cast<std::uint32_t>(text.size()));
  }
  return nif::write_detail::serialize(model);
}

}  // namespace fo4::lod
