#include "fo4/nif/nif.hpp"

#include "fo4/binary/cursor.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/shape/shape_mesh.hpp"
#include "fo4/nif/vertex_desc.hpp"
#include "nif_internal.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace fo4::nif {
namespace {

constexpr std::uint32_t k_has_vertex = 1U << 0;
constexpr std::uint32_t k_has_uv = 1U << 1;
constexpr std::uint32_t k_has_uv2 = 1U << 2;
constexpr std::uint32_t k_has_normal = 1U << 3;
constexpr std::uint32_t k_has_tangent = 1U << 4;
constexpr std::uint32_t k_has_colour = 1U << 5;
constexpr std::uint32_t k_has_skin = 1U << 6;
constexpr std::uint32_t k_has_tail_slot = 1U << 8;
constexpr std::uint32_t k_full_precision = 1U << 10;
constexpr std::size_t k_triangle_bytes = 6;
constexpr std::size_t k_bone_weight_count = 4;
constexpr std::size_t k_bone_index_count = 4;
constexpr std::size_t k_segment_bytes = 16;
constexpr std::size_t k_sub_segment_bytes = 16;
constexpr std::size_t k_user_data_bytes = 12;

float half_to_float(std::uint16_t bits) {
  const auto value = static_cast<std::uint32_t>(bits);
  const float sign = (value & 0x8000U) != 0 ? -1.0f : 1.0f;
  const auto exponent = static_cast<int>((value >> 10U) & 0x1FU);
  const auto fraction = static_cast<float>(value & 0x3FFU);
  if (exponent == 0) return sign * std::ldexp(fraction, -24);
  if (exponent == 0x1F) {
    return fraction == 0.0f ? sign * std::numeric_limits<float>::infinity()
                            : std::numeric_limits<float>::quiet_NaN();
  }
  return sign * std::ldexp(fraction + 1024.0f, exponent - 25);
}

float signed_unit_from_byte(std::uint8_t value) {
  return static_cast<float>(value) / 255.0f * 2.0f - 1.0f;
}

float unit_from_byte(std::uint8_t value) {
  return static_cast<float>(value) / 255.0f;
}

std::uint8_t read_signed_unit_vector(binary::Cursor& vertex, std::vector<float>& out) {
  for (std::size_t i = 0; i < 3; ++i) out.push_back(signed_unit_from_byte(vertex.read_u8()));
  return vertex.read_u8();
}

void read_vertex(binary::Cursor& vertex, std::uint32_t flags, bool has_vertex, Shape& shape) {
  const bool full = (flags & k_full_precision) != 0;
  float bitangent_x = 0.0f;
  if (has_vertex) {
    for (std::size_t i = 0; i < 3; ++i) {
      shape.verts.push_back(full ? vertex.read_f32() : half_to_float(vertex.read_u16()));
    }
    bitangent_x = full ? vertex.read_f32() : half_to_float(vertex.read_u16());
  }
  if ((flags & k_has_uv) != 0) {
    shape.uvs.push_back(half_to_float(vertex.read_u16()));
    shape.uvs.push_back(half_to_float(vertex.read_u16()));
  }
  if ((flags & k_has_uv2) != 0) {
    shape.uvs2.push_back(half_to_float(vertex.read_u16()));
    shape.uvs2.push_back(half_to_float(vertex.read_u16()));
  }
  std::uint8_t bitangent_y = 0;
  std::uint8_t bitangent_z = 0;
  if ((flags & k_has_normal) != 0) bitangent_y = read_signed_unit_vector(vertex, shape.normals);
  if ((flags & k_has_tangent) != 0) bitangent_z = read_signed_unit_vector(vertex, shape.tangents);
  if ((flags & k_has_normal) != 0 && (flags & k_has_tangent) != 0) {
    shape.bitangents.push_back(bitangent_x);
    shape.bitangents.push_back(signed_unit_from_byte(bitangent_y));
    shape.bitangents.push_back(signed_unit_from_byte(bitangent_z));
  }
  if ((flags & k_has_colour) != 0) {
    for (std::size_t i = 0; i < 4; ++i) shape.colors.push_back(unit_from_byte(vertex.read_u8()));
  }
  if ((flags & k_has_skin) != 0) {
    for (std::size_t i = 0; i < k_bone_weight_count; ++i) shape.weights.push_back(half_to_float(vertex.read_u16()));
    for (std::size_t i = 0; i < k_bone_index_count; ++i) shape.bone_indices.push_back(vertex.read_u8());
  }
  if ((flags & k_has_tail_slot) != 0) vertex.read_bytes(4);
}

}  // namespace

bool is_shape_block_type(std::string_view type) {
  return type == "BSTriShape" || type == "BSSubIndexTriShape" || type == "BSMeshLODTriShape" ||
         type == "BSDynamicTriShape";
}

Shape read_shape(const NifFile& nif, std::uint32_t block) {
  auto cursor = detail::block_cursor(nif, block);
  const auto header = detail::read_av_header(cursor, nif);
  cursor.read_i32();
  cursor.read_bytes(16);

  Shape shape;
  shape.block = block;
  shape.name = header.name;
  shape.parent_node = shape_parent_node(nif, block);
  shape.hidden = (header.flags & 1U) != 0 || detail::hidden_through_ancestors(nif, block);
  shape.skin_ref = cursor.read_i32();
  shape.shader_ref = cursor.read_i32();
  shape.alpha_ref = cursor.read_i32();
  const auto descriptor_low = cursor.read_u32();
  const auto descriptor_high = cursor.read_u32();
  const auto descriptor =
      static_cast<std::uint64_t>(descriptor_low) | (static_cast<std::uint64_t>(descriptor_high) << 32U);
  const auto triangle_count = static_cast<std::size_t>(cursor.read_u32());
  const auto vertex_count = static_cast<std::size_t>(cursor.read_u16());
  const auto data_size = static_cast<std::size_t>(cursor.read_u32());
  const auto stride = static_cast<std::size_t>(descriptor & 0xFU) * 4;
  const auto flags = static_cast<std::uint32_t>(descriptor >> 44U);
  const bool skinned = (flags & k_has_skin) != 0;

  if (shape.shader_ref >= 0 && static_cast<std::size_t>(shape.shader_ref) >= nif.blocks().size()) {
    throw parse_error(cursor.absolute_offset(), "shader reference is out of range");
  }
  if (skinned && shape.skin_ref >= 0 && static_cast<std::size_t>(shape.skin_ref) >= nif.blocks().size()) {
    throw parse_error(cursor.absolute_offset(), "skin reference is out of range");
  }
  if (shape.shader_ref >= 0) {
    try {
      const auto shader = read_shader(nif, static_cast<std::uint32_t>(shape.shader_ref));
      shape.material = shader.name;
      shape.textures = shader.textures;
    } catch (const parse_error& error) {
      shape.warning = std::string{"shader block: "} + error.parse_message();
    }
  }

  const bool is_dynamic_shape = nif.blocks().at(block).type == "BSDynamicTriShape";
  auto read_dynamic_vertices = [&cursor, &shape, is_dynamic_shape]() {
    if (!is_dynamic_shape || cursor.at_end()) return;
    const auto dynamic_data_size = static_cast<std::size_t>(cursor.read_u32());
    if (dynamic_data_size == 0) return;
    if (dynamic_data_size % 16U != 0) {
      throw parse_error(cursor.absolute_offset(), "BSDynamicTriShape dynamic data size must be a multiple of 16");
    }
    if (dynamic_data_size > cursor.remaining()) {
      throw parse_error(cursor.absolute_offset(), "BSDynamicTriShape dynamic vertex buffer runs past the end of its block");
    }
    const std::size_t dynamic_count = dynamic_data_size / 16U;
    shape.dynamic_verts.reserve(dynamic_count * 4U);
    for (std::size_t i = 0; i < dynamic_count * 4U; ++i) {
      shape.dynamic_verts.push_back(cursor.read_f32());
    }
    if (shape.verts.empty()) {
      for (const std::uint16_t index : shape.tris) {
        if (static_cast<std::size_t>(index) >= dynamic_count) {
          throw parse_error(cursor.absolute_offset(),
                            "BSDynamicTriShape dynamic vertex buffer does not cover triangle indices");
        }
      }
      shape.verts.reserve(dynamic_count * 3U);
      for (std::size_t v = 0; v < dynamic_count; ++v) {
        shape.verts.push_back(shape.dynamic_verts[v * 4U]);
        shape.verts.push_back(shape.dynamic_verts[v * 4U + 1U]);
        shape.verts.push_back(shape.dynamic_verts[v * 4U + 2U]);
      }
    }
  };

  if (data_size == 0 || vertex_count == 0 || stride == 0) {
    read_dynamic_vertices();
    return shape;
  }

  if (triangle_count > cursor.remaining() / k_triangle_bytes) {
    throw parse_error(cursor.absolute_offset(), "triangle count runs past the end of its block");
  }
  if (vertex_count * stride + triangle_count * k_triangle_bytes != data_size) {
    throw parse_error(cursor.absolute_offset(), "vertex data size does not match the vertex descriptor");
  }
  const std::size_t with_vertex_stride = vertex_bytes_for(flags | k_has_vertex);
  const std::size_t pos_bytes = (flags & k_full_precision) != 0 ? 16U : 8U;
  const std::size_t without_vertex_stride =
      with_vertex_stride >= pos_bytes ? with_vertex_stride - pos_bytes : 0U;
  bool has_vertex = (flags & k_has_vertex) != 0;
  if (has_vertex) {
    if (stride != with_vertex_stride) {
      throw parse_error(cursor.absolute_offset(), "vertex attributes do not fill the vertex stride exactly");
    }
  } else if (stride == without_vertex_stride) {
    has_vertex = false;
  } else if (stride == with_vertex_stride) {
    has_vertex = true;
  } else {
    throw parse_error(cursor.absolute_offset(), "vertex attributes do not fill the vertex stride exactly");
  }

  const auto vertex_data = cursor.read_bytes(vertex_count * stride);
  const auto triangle_data = cursor.read_bytes(triangle_count * k_triangle_bytes);
  for (std::size_t v = 0; v < vertex_count; ++v) {
    binary::Cursor vertex(vertex_data.subspan(v * stride, stride));
    read_vertex(vertex, flags, has_vertex, shape);
  }

  binary::Cursor triangles(triangle_data);
  for (std::size_t i = 0; i < triangle_count * 3; ++i) {
    const auto index = static_cast<std::size_t>(triangles.read_u16());
    if (index >= vertex_count) throw parse_error(cursor.absolute_offset(), "triangle index is out of range");
    shape.tris.push_back(static_cast<std::uint16_t>(index));
  }

  read_dynamic_vertices();

  const auto add_warning = [&shape](const std::string& note) {
    shape.warning = shape.warning.empty() ? note : shape.warning + "; " + note;
  };
  if (skinned && shape.skin_ref >= 0) {
    try {
      shape.bones = read_bones(nif, static_cast<std::uint32_t>(shape.skin_ref));
    } catch (const missing_bone_data& error) {
      add_warning(std::string{"skin bone data: "} + error.parse_message());
    }
    if (shape.bones.empty() && !shape.bone_indices.empty()) {
      shape.weights.clear();
      shape.bone_indices.clear();
      shape.skin_lost = true;
      add_warning("the skin lists no bones, so its weights were dropped");
    }
    if (!shape.bones.empty()) {
      for (const auto index : shape.bone_indices) {
        if (static_cast<std::size_t>(index) >= shape.bones.size()) {
          throw parse_error(cursor.absolute_offset(), "bone index is past the end of the skin's bone list");
        }
      }
    }
  }
  return shape;
}

namespace {

void read_segment_data(binary::Cursor& cursor, SegmentTable& table) {
  table.primitives = cursor.read_u32();
  const auto segment_count = cursor.read_u32();
  table.total_segments = cursor.read_u32();
  if (static_cast<std::size_t>(segment_count) > cursor.remaining() / k_segment_bytes) {
    throw parse_error(cursor.absolute_offset(), "segment list runs past the end of its block");
  }
  table.segments.reserve(segment_count);
  for (std::uint32_t i = 0; i < segment_count; ++i) {
    Segment segment;
    segment.start_index = cursor.read_u32();
    segment.primitives = cursor.read_u32();
    segment.parent_array_index = cursor.read_u32();
    const auto sub_count = cursor.read_u32();
    if (static_cast<std::size_t>(sub_count) > cursor.remaining() / k_sub_segment_bytes) {
      throw parse_error(cursor.absolute_offset(), "sub-segment list runs past the end of its block");
    }
    segment.sub_segments.reserve(sub_count);
    for (std::uint32_t j = 0; j < sub_count; ++j) {
      SubSegment sub;
      sub.start_index = cursor.read_u32();
      sub.primitives = cursor.read_u32();
      sub.parent_array_index = cursor.read_u32();
      sub.unused = cursor.read_u32();
      segment.sub_segments.push_back(sub);
    }
    table.segments.push_back(std::move(segment));
  }
  if (segment_count >= table.total_segments) return;

  const auto shared_count = cursor.read_u32();
  const auto shared_total = cursor.read_u32();
  if (static_cast<std::size_t>(shared_count) > cursor.remaining() / 4) {
    throw parse_error(cursor.absolute_offset(), "segment start list runs past the end of its block");
  }
  table.segment_starts.reserve(shared_count);
  for (std::uint32_t i = 0; i < shared_count; ++i) table.segment_starts.push_back(cursor.read_u32());
  if (static_cast<std::size_t>(shared_total) > cursor.remaining() / k_user_data_bytes) {
    throw parse_error(cursor.absolute_offset(), "segment user data runs past the end of its block");
  }
  table.user_data.reserve(shared_total);
  for (std::uint32_t i = 0; i < shared_total; ++i) {
    SegmentUserData user;
    user.user_index = cursor.read_u32();
    user.bone_id = cursor.read_u32();
    const auto cut_count = cursor.read_u32();
    if (static_cast<std::size_t>(cut_count) > cursor.remaining() / 4) {
      throw parse_error(cursor.absolute_offset(), "cut offset list runs past the end of its block");
    }
    user.cut_offsets.reserve(cut_count);
    for (std::uint32_t j = 0; j < cut_count; ++j) user.cut_offsets.push_back(cursor.read_f32());
    table.user_data.push_back(std::move(user));
  }
  const auto ssf_length = cursor.read_u16();
  const auto ssf = cursor.read_bytes(ssf_length);
  table.ssf_file.assign(reinterpret_cast<const char*>(ssf.data()), ssf.size());
}

binary::Cursor seek_segment_table(const NifFile& nif, std::uint32_t block, bool& has_table) {
  auto cursor = detail::block_cursor(nif, block);
  detail::read_av_header(cursor, nif);
  cursor.read_i32();
  cursor.read_bytes(16);
  cursor.read_i32();
  cursor.read_i32();
  cursor.read_i32();
  const auto descriptor_low = cursor.read_u32();
  cursor.read_u32();
  const auto triangle_count = static_cast<std::size_t>(cursor.read_u32());
  const auto vertex_count = static_cast<std::size_t>(cursor.read_u16());
  const auto data_size = cursor.read_u32();
  const auto stride = static_cast<std::size_t>(descriptor_low & 0xFU) * 4;
  has_table = data_size != 0;
  if (has_table) cursor.read_bytes(vertex_count * stride + triangle_count * k_triangle_bytes);
  return cursor;
}

}  // namespace

std::vector<Shape> read_shapes(const NifFile& nif) {
  std::vector<Shape> shapes;
  for (std::size_t i = 0; i < nif.blocks().size(); ++i) {
    if (is_shape_block_type(nif.blocks()[i].type)) shapes.push_back(read_shape(nif, static_cast<std::uint32_t>(i)));
  }
  return shapes;
}

std::optional<std::size_t> detail::segment_table_offset(const NifFile& nif, std::uint32_t block) {
  if (nif.blocks().at(block).type != "BSSubIndexTriShape") return std::nullopt;
  bool has_table = false;
  const auto cursor = seek_segment_table(nif, block, has_table);
  if (!has_table) return std::nullopt;
  return cursor.position();
}

SegmentTable read_segments(const NifFile& nif, std::uint32_t block) {
  SegmentTable table;
  if (nif.blocks().at(block).type != "BSSubIndexTriShape") return table;
  bool has_table = false;
  auto cursor = seek_segment_table(nif, block, has_table);
  if (has_table) read_segment_data(cursor, table);
  if (!cursor.at_end()) {
    throw parse_error(cursor.absolute_offset(), "BSSubIndexTriShape has bytes past its segment table");
  }
  return table;
}

std::optional<ShapeMeshData> read_shape_mesh(const NifFile& nif, std::uint32_t block) {
  if (block >= nif.blocks().size() || !is_shape_block_type(nif.blocks()[block].type))
    return std::nullopt;
  auto cursor = detail::block_cursor(nif, block);
  (void)detail::read_av_header(cursor, nif);
  cursor.read_i32();
  cursor.read_bytes(16);
  cursor.read_i32();
  cursor.read_i32();
  cursor.read_i32();
  const auto descriptor_low = cursor.read_u32();
  const auto descriptor_high = cursor.read_u32();
  const auto descriptor =
      static_cast<std::uint64_t>(descriptor_low) | (static_cast<std::uint64_t>(descriptor_high) << 32U);
  const auto triangle_count = static_cast<std::size_t>(cursor.read_u32());
  const auto vertex_count = static_cast<std::size_t>(cursor.read_u16());
  const auto data_size = static_cast<std::size_t>(cursor.read_u32());
  const auto stride = static_cast<std::size_t>(descriptor & 0xFU) * 4U;
  const auto flags = static_cast<std::uint32_t>(descriptor >> 44U);
  if (data_size == 0 || vertex_count == 0 || stride == 0)
    return std::nullopt;
  if (vertex_count * stride + triangle_count * k_triangle_bytes != data_size)
    return std::nullopt;
  if (stride != vertex_bytes_for(flags))
    return std::nullopt;
  if (data_size > cursor.remaining())
    return std::nullopt;

  ShapeMeshData out;
  out.vertex_desc = descriptor;
  const auto vertex_bytes = cursor.read_bytes(vertex_count * stride);
  out.vertices.assign(vertex_bytes.begin(), vertex_bytes.end());
  const auto index_bytes = cursor.read_bytes(triangle_count * k_triangle_bytes);
  binary::Cursor indices(index_bytes);
  out.indices.reserve(triangle_count * 3U);
  for (std::size_t i = 0; i < triangle_count * 3U; ++i) {
    const auto index = indices.read_u16();
    if (static_cast<std::size_t>(index) >= vertex_count)
      return std::nullopt;
    out.indices.push_back(index);
  }
  return out;
}

std::optional<ShapeMeshData> read_first_shape_mesh(const NifFile& nif) {
  for (std::size_t block = 0; block < nif.blocks().size(); ++block) {
    if (!is_shape_block_type(nif.blocks()[block].type))
      continue;
    if (auto mesh = read_shape_mesh(nif, static_cast<std::uint32_t>(block)))
      return mesh;
  }
  return std::nullopt;
}

}  // namespace fo4::nif
