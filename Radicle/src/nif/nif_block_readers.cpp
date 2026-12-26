#include "fo4/nif/nif.hpp"
#include "fo4/binary/cursor.hpp"
#include "fo4/core/error.hpp"
#include "nif_internal.hpp"
#include <cstdint>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>
#include <stdexcept>
#include <exception>
#include <utility>
#include "fo4/nif/vertex_desc.hpp"
#include <array>
#include <optional>
#include "fo4/nif/skin/skin.hpp"
#include <cmath>
#include <unordered_set>

namespace fo4::nif {

std::uint32_t read_bsx_flags(const NifFile& nif, std::uint32_t block) {
  const auto& info = nif.blocks().at(block);
  if (info.type != "BSXFlags") {
    throw parse_error(info.offset, "block is not a BSXFlags");
  }
  auto cursor = detail::block_cursor(nif, block);
  cursor.read_i32();
  return cursor.read_u32();
}

std::vector<StringExtraData> read_string_extra_data(const NifFile& nif) {
  const auto block_count = nif.blocks().size();
  std::vector<std::int32_t> owners(block_count, -1);
  for (std::uint32_t block = 0; block < block_count; ++block) {
    const auto& type = nif.blocks()[block].type;
    if (!is_node_type(type) && !is_shape_block_type(type)) continue;
    auto cursor = detail::block_cursor(nif, block);
    cursor.read_i32();
    for (const auto ref : detail::read_extra_refs(cursor)) {
      if (ref < 0 || static_cast<std::size_t>(ref) >= block_count) continue;
      auto& owner = owners[static_cast<std::size_t>(ref)];
      if (owner < 0) owner = static_cast<std::int32_t>(block);
    }
  }
  std::vector<StringExtraData> out;
  std::size_t text_total = 0;
  for (std::uint32_t block = 0; block < block_count; ++block) {
    if (nif.blocks()[block].type != "NiStringExtraData") continue;
    auto cursor = detail::block_cursor(nif, block);
    StringExtraData entry;
    entry.block = block;
    entry.owner_block = owners[block];
    entry.name = detail::read_string_ref(cursor, nif);
    entry.value = detail::read_string_ref(cursor, nif);
    text_total += entry.name.size() + entry.value.size();
    if (text_total > k_max_string_extra_data_text) {
      throw parse_error(cursor.absolute_offset(), "NiStringExtraData text exceeds 16 MiB in total");
    }
    if (!cursor.at_end()) throw parse_error(cursor.absolute_offset(), "NiStringExtraData does not match its reference layout");
    out.push_back(std::move(entry));
  }
  return out;
}

bool is_editor_marker(std::uint32_t bsx_flags) noexcept {
  return (bsx_flags & k_bsx_editor_marker_bit) != 0;
}

}

namespace fo4::nif {
namespace {

constexpr std::size_t k_connect_point_bytes = 40;
constexpr std::size_t k_sized_string_bytes = 4;

std::vector<std::uint32_t> blocks_of_type(const NifFile& nif, std::string_view type) {
  std::vector<std::uint32_t> blocks;
  for (std::size_t i = 0; i < nif.blocks().size(); ++i) {
    if (nif.blocks()[i].type == type) blocks.push_back(static_cast<std::uint32_t>(i));
  }
  return blocks;
}

ScannedConnectPoint read_connect_point(binary::Cursor& cursor) {
  ScannedConnectPoint point;
  point.parent = detail::read_sized_string(cursor);
  point.name = detail::read_sized_string(cursor);
  for (float& value : point.rotation_wxyz) value = cursor.read_f32();
  for (float& value : point.translation) value = cursor.read_f32();
  point.scale = cursor.read_f32();
  return point;
}

void append_connect_parents(const NifFile& nif, std::uint32_t block, std::vector<ScannedConnectPoint>& points) {
  auto cursor = detail::block_cursor(nif, block);
  detail::read_string_ref(cursor, nif);
  const auto count = cursor.read_u32();
  if (static_cast<std::size_t>(count) > cursor.remaining() / k_connect_point_bytes) {
    throw parse_error(cursor.absolute_offset(), "connect point list runs past the end of its block");
  }
  for (std::uint32_t i = 0; i < count; ++i) points.push_back(read_connect_point(cursor));
  if (!cursor.at_end()) {
    throw parse_error(cursor.absolute_offset(), "BSConnectPoint::Parents has bytes past its layout");
  }
}

ScannedConnectChildren read_connect_children_block(const NifFile& nif, std::uint32_t block) {
  auto cursor = detail::block_cursor(nif, block);
  detail::read_string_ref(cursor, nif);
  ScannedConnectChildren children;
  children.skinned = cursor.read_u8() != 0;
  const auto count = cursor.read_u32();
  if (static_cast<std::size_t>(count) > cursor.remaining() / k_sized_string_bytes) {
    throw parse_error(cursor.absolute_offset(), "connect child list runs past the end of its block");
  }
  children.names.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) children.names.push_back(detail::read_sized_string(cursor));
  if (!cursor.at_end()) {
    throw parse_error(cursor.absolute_offset(), "BSConnectPoint::Children has bytes past its layout");
  }
  return children;
}

}

std::vector<ScannedConnectPoint> read_connect_parents(const NifFile& nif) {
  std::vector<ScannedConnectPoint> points;
  for (const auto block : blocks_of_type(nif, "BSConnectPoint::Parents")) append_connect_parents(nif, block, points);
  return points;
}

std::vector<ScannedConnectChildren> read_connect_children(const NifFile& nif) {
  std::vector<ScannedConnectChildren> children;
  for (const auto block : blocks_of_type(nif, "BSConnectPoint::Children")) {
    children.push_back(read_connect_children_block(nif, block));
  }
  return children;
}

}

namespace fo4::nif {
namespace {

constexpr std::uint32_t k_v3_1 = 0x03010000U;
constexpr std::uint32_t k_v5_0_0_1 = 0x05000001U;
constexpr std::uint32_t k_v10_0_1_8 = 0x0A000108U;
constexpr std::uint32_t k_v10_1_0_106 = 0x0A01006AU;
constexpr std::uint32_t k_v10_2_0_0 = 0x0A020000U;
constexpr std::uint32_t k_v20_0_0_3 = 0x14000003U;
constexpr std::uint32_t k_v20_0_0_4 = 0x14000004U;
constexpr std::uint32_t k_v20_0_0_5 = 0x14000005U;
constexpr std::uint32_t k_v20_2_0_7 = 0x14020007U;
constexpr std::uint32_t k_v30_0_0_2 = 0x1E000002U;
constexpr std::uint32_t k_unknown_version = 0xFFFFFFFFU;
constexpr std::size_t k_line_limit = 127;
constexpr std::uint32_t k_max_type_name = 1024;
constexpr std::uint32_t k_max_embed = 1U << 20;

bool is_bethesda(std::uint32_t file, std::uint32_t user) noexcept {
  const bool oblivion = ((file == k_v10_1_0_106 || file == k_v10_2_0_0) && user >= 3 && user < 11) ||
                        (file == k_v20_0_0_4 && (user == 10 || user == 11)) || (file == k_v20_0_0_5 && user == 11);
  return (file == k_v20_2_0_7 && user >= 11) || oblivion;
}

bool digit(char c) noexcept { return c >= '0' && c <= '9'; }


std::uint32_t parse_banner_version(std::string_view text) noexcept {
  std::uint32_t parts[4]{};
  std::size_t at = 0;
  for (std::size_t part = 0; part < 4; ++part) {
    while (at < text.size() && !digit(text[at])) ++at;
    if (at >= text.size()) break;
    const auto rest = text.substr(at);
    std::size_t length = 1;
    if (rest.size() >= 3 && rest[0] == '2' && rest[1] == '5' && rest[2] >= '0' && rest[2] <= '5') {
      length = 3;
    } else if (rest.size() >= 3 && rest[0] == '2' && rest[1] >= '0' && rest[1] <= '4' && digit(rest[2])) {
      length = 3;
    } else if (rest.size() >= 3 && rest[0] == '1' && digit(rest[1]) && digit(rest[2])) {
      length = 3;
    } else if (rest.size() >= 2 && rest[0] >= '1' && rest[0] <= '9' && digit(rest[1])) {
      length = 2;
    }
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < length; ++i) value = value * 10U + static_cast<std::uint32_t>(rest[i] - '0');
    parts[part] = value;
    at += length;
  }
  return (parts[0] << 24U) | (parts[1] << 16U) | (parts[2] << 8U) | parts[3];
}

std::string sized_string(binary::Cursor& cursor, int prefix_bytes, std::uint32_t max_length) {
  const std::uint32_t length = prefix_bytes == 1 ? cursor.read_u8() : cursor.read_u32();
  if (length > max_length) throw std::runtime_error("NIF header string is too long");
  const auto bytes = cursor.read_bytes(length);
  return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

void cut_at_nul(std::string& text) {
  if (const auto nul = text.find('\0'); nul != std::string::npos) text.resize(nul);
}

void read_into(std::span<const std::byte> bytes, NifHeaderInfo& info) {
  binary::Cursor cursor(bytes);
  std::string line;
  for (;;) {
    const auto b = cursor.read_u8();
    if (b == '\n') break;
    line.push_back(static_cast<char>(b));
    if (line.size() > k_line_limit) return;
  }
  cut_at_nul(line);
  const bool net_immerse = line.find("NetImmerse File Format") != std::string::npos;
  const bool gamebryo = line.find("Gamebryo File Format") != std::string::npos;
  if (line.find("NDSNIF....@....@....") != std::string::npos || (!net_immerse && !gamebryo)) return;

  auto parsed = k_unknown_version;
  if (const auto at = line.find(", Version "); at != std::string::npos) {
    parsed = parse_banner_version(std::string_view(line).substr(at + 10));
  }
  if (parsed <= k_v3_1) return;

  const auto file = cursor.read_u32();
  info.file_version = file;
  if (file >= k_v20_0_0_3 && cursor.read_u8() != 1) return;
  const auto user = file >= k_v10_0_1_8 ? cursor.read_u32() : 0U;
  info.user_version = user;
  const auto block_count = cursor.read_u32();
  info.block_count = block_count;

  if (is_bethesda(file, user)) {
    const auto stream_version = cursor.read_u32();
    sized_string(cursor, 1, 255);
    if (stream_version > 130) cursor.read_u32();
    sized_string(cursor, 1, 255);
    sized_string(cursor, 1, 255);
    if (stream_version == 130) sized_string(cursor, 1, 255);
  } else if (file >= k_v30_0_0_2) {
    const auto embed = cursor.read_u32();
    if (embed > k_max_embed) return;
    cursor.read_bytes(embed);
  }
  if (file < k_v5_0_0_1) return;

  const auto type_count = cursor.read_u16();
  if (type_count == 0 && block_count > 0) return;
  for (std::uint16_t i = 0; i < type_count; ++i) {
    auto name = sized_string(cursor, 4, k_max_type_name);
    cut_at_nul(name);
    info.block_types.push_back(std::move(name));
  }
  info.readable = true;
}

}

NifHeaderInfo read_nif_header(std::span<const std::byte> bytes) noexcept {
  NifHeaderInfo info;
  try {
    read_into(bytes, info);
  } catch (const std::exception&) {
    info.readable = false;
  } catch (...) {
    info.readable = false;
  }
  return info;
}

NifSkinScan scan_nif_skin(std::span<const std::byte> bytes) noexcept {
  const auto info = read_nif_header(bytes);
  for (const auto& name : info.block_types) {
    if (name == "BSSkin::Instance" || name == "NiSkinInstance" || name == "BSDismemberSkinInstance") {
      return NifSkinScan::skin;
    }
  }
  return info.readable ? NifSkinScan::no_skin : NifSkinScan::unknown;
}

}

namespace fo4::nif {
namespace {

constexpr std::size_t k_sphere_bytes = 16;
constexpr std::size_t k_reference_bytes = 12;
constexpr std::uint32_t k_small_position_bytes = 8;
constexpr std::uint32_t k_full_position_bytes = 16;
constexpr std::uint32_t k_component_bytes = 4;
constexpr std::uint32_t k_skin_bytes = 12;


constexpr std::array<std::string_view, k_vertex_attribute_count> k_attribute_names{
    "Position", "UV0", "UV1", "Normal", "Binormal", "Color", "Skinning", "LandData", "EyeData",
};


std::uint32_t attribute_width(VertexAttribute attribute, bool full_precision) noexcept {
  switch (attribute) {
    case VertexAttribute::Position:
      return full_precision ? k_full_position_bytes : k_small_position_bytes;
    case VertexAttribute::Skinning:
      return k_skin_bytes;
    case VertexAttribute::LandData:
      return 0;
    default:
      return k_component_bytes;
  }
}

}

std::uint32_t VertexDesc::attribute_bytes(VertexAttribute attribute) const noexcept {
  return attribute_width(attribute, full_precision());
}

std::size_t vertex_bytes_for(std::uint32_t flags) noexcept {
  const bool full_precision = (flags & k_vertex_full_precision) != 0;

  std::size_t bytes = attribute_width(VertexAttribute::Position, full_precision);
  for (std::size_t id = 1; id < k_vertex_attribute_count; ++id) {
    if (((flags >> id) & 1U) == 0) continue;
    bytes += attribute_width(static_cast<VertexAttribute>(id), full_precision);
  }
  return bytes;
}

const char* vertex_attribute_name(VertexAttribute attribute) noexcept {
  const auto index = static_cast<std::size_t>(attribute);
  return index < k_attribute_names.size() ? k_attribute_names[index].data() : nullptr;
}

VertexDesc read_vertex_desc(const NifFile& nif, std::uint32_t block) {
  auto cursor = detail::block_cursor(nif, block);
  detail::read_av_header(cursor, nif);
  cursor.read_i32();
  cursor.read_bytes(k_sphere_bytes);
  cursor.read_bytes(k_reference_bytes);
  const auto low = cursor.read_u32();
  const auto high = cursor.read_u32();
  return VertexDesc{static_cast<std::uint64_t>(low) | (static_cast<std::uint64_t>(high) << 32U)};
}

std::string vertex_layout_fault(const VertexDesc& desc) {
  std::uint32_t expected = desc.attribute_bytes(VertexAttribute::Position);
  for (std::size_t index = 1; index < k_vertex_attribute_count; ++index) {
    const auto attribute = static_cast<VertexAttribute>(index);
    if (!desc.has(attribute)) continue;
    const auto width = desc.attribute_bytes(attribute);
    if (width == 0) continue;
    const auto offset = desc.attribute_offset(attribute);
    if (offset != expected) {
      return std::string("stores ") + vertex_attribute_name(attribute) + " at " + std::to_string(offset) +
             " but its attributes put it at " + std::to_string(expected);
    }
    expected += width;
  }
  const auto filled = vertex_bytes_for(desc.flags());
  if (desc.size_bytes() != 0 && filled != desc.size_bytes()) {
    return "declares a " + std::to_string(desc.size_bytes()) + "-byte vertex but its flags fill " +
           std::to_string(filled) + " bytes";
  }
  return {};
}

}

namespace fo4::nif {
namespace {

constexpr std::size_t k_bone_data_header = 4;

std::string node_name(const NifFile& nif, std::int32_t block) {
  if (block < 0 || static_cast<std::size_t>(block) >= nif.blocks().size()) return {};
  const auto& info = nif.blocks().at(static_cast<std::uint32_t>(block));
  if (info.size < 4) return {};
  auto cursor = detail::block_cursor(nif, static_cast<std::uint32_t>(block));
  const auto index = cursor.read_i32();
  if (index < 0 || static_cast<std::size_t>(index) >= nif.strings().size()) return {};
  return nif.strings()[static_cast<std::size_t>(index)];
}

void read_bone_transform(binary::Cursor& cursor, Bone& bone) {
  for (float& value : bone.center) value = cursor.read_f32();
  bone.radius = cursor.read_f32();
  for (float& value : bone.rotation) value = cursor.read_f32();
  for (float& value : bone.translation) value = cursor.read_f32();
  bone.scale = cursor.read_f32();
}

}

std::vector<Bone> read_bones(const NifFile& nif, std::uint32_t instance_block) {
  const auto& info = nif.blocks().at(instance_block);
  if (info.type != "BSSkin::Instance") {
    throw missing_bone_data(info.offset, "skin reference is a " + info.type + " block, not BSSkin::Instance");
  }

  auto cursor = detail::block_cursor(nif, instance_block);
  cursor.read_i32();
  const auto data = cursor.read_i32();
  const auto bone_count = cursor.read_u32();
  if (static_cast<std::size_t>(bone_count) > cursor.remaining() / 4) {
    throw parse_error(cursor.absolute_offset(), "bone reference list runs past the end of its block");
  }

  std::vector<Bone> bones(bone_count);
  for (auto& bone : bones) {
    bone.block = cursor.read_i32();
    bone.name = node_name(nif, bone.block);
  }

  if (data < 0 || static_cast<std::size_t>(data) >= nif.blocks().size()) {
    throw missing_bone_data(info.offset, "skin has no bone data block, or its reference is out of range");
  }
  const auto& data_info = nif.blocks().at(static_cast<std::uint32_t>(data));
  if (data_info.type != "BSSkin::BoneData") {
    throw missing_bone_data(data_info.offset, "skin bone data is a " + data_info.type + " block, not BSSkin::BoneData");
  }
  if (data_info.size < k_bone_data_header) {
    throw parse_error(data_info.offset, "bone data is shorter than its bone count");
  }

  auto transforms = detail::block_cursor(nif, static_cast<std::uint32_t>(data));
  const auto count = transforms.read_u32();
  if (count != bone_count) {
    throw parse_error(transforms.absolute_offset(),
                      "bone data holds " + std::to_string(count) + " transforms for a skin with " +
                          std::to_string(bone_count) + " bones");
  }
  if (static_cast<std::size_t>(count) > transforms.remaining() / detail::k_bone_transform_bytes) {
    throw parse_error(transforms.absolute_offset(), "bone transform list runs past the end of its block");
  }
  for (auto& bone : bones) read_bone_transform(transforms, bone);
  return bones;
}

}

namespace fo4::nif {

Transform block_transform(const NifFile& nif, std::uint32_t block) {
  auto cursor = detail::block_cursor(nif, block);
  return detail::read_av_header(cursor, nif).transform;
}

std::array<float, 4> shape_bounding_sphere(const NifFile& nif, std::uint32_t block) {
  auto cursor = detail::block_cursor(nif, block);
  detail::read_av_header(cursor, nif);
  cursor.read_i32();
  std::array<float, 4> sphere{};
  for (float& value : sphere) value = cursor.read_f32();
  return sphere;
}

}

namespace fo4::nif {
namespace {

constexpr std::size_t k_weights_per_vertex = 4;

constexpr float k_weight_sum_tolerance = 0.001f;
constexpr std::string_view k_bone_data_type = "BSSkin::BoneData";

std::string where(const Shape& shape) {
  return "shape '" + shape.name + "' (block " + std::to_string(shape.block) + ")";
}

VerifyFaults bind_faults(const NifFile& nif, const std::vector<Shape>& shapes) {
  VerifyFaults found;
  for (const auto& shape : shapes) {
    if (shape.bones.empty() && !shape.skin_lost) continue;
    if (nif.blocks().at(static_cast<std::uint32_t>(shape.skin_ref)).type != "BSSkin::Instance") {
      found.add(where(shape) + " has no bind transforms: its skin reference is not a BSSkin::Instance block");
      continue;
    }
    auto cursor = detail::block_cursor(nif, static_cast<std::uint32_t>(shape.skin_ref));
    cursor.read_i32();
    const auto data = cursor.read_i32();
    const bool present = data >= 0 && static_cast<std::size_t>(data) < nif.blocks().size() &&
                         nif.blocks()[static_cast<std::size_t>(data)].type == k_bone_data_type;
    if (!present) found.add(where(shape) + " has no bind transforms: its skin holds no BSSkin::BoneData block");
  }
  return found;
}

VerifyFaults name_faults(const NifFile& nif, const std::vector<Shape>& shapes) {
  VerifyFaults found;
  std::unordered_set<std::string> nodes;
  for (const auto& node : nif.nodes()) nodes.insert(node.name);
  for (const auto& shape : shapes) {
    for (const auto& bone : shape.bones) {
      if (bone.name.empty() || !nodes.contains(bone.name)) {
        found.add(where(shape) + " bone '" + bone.name + "' does not name a node in this file");
      }
    }
  }
  return found;
}

std::string vertex_weight_fault(const Shape& shape, std::size_t at) {
  const auto vertex = std::to_string(at / k_weights_per_vertex);
  float total = 0.0f;
  for (std::size_t slot = 0; slot < k_weights_per_vertex; ++slot) {
    const float weight = shape.weights[at + slot];
    if (!std::isfinite(weight)) {
      return where(shape) + " vertex " + vertex + " has a weight that is not a finite number";
    }
    if (weight < 0.0f) return where(shape) + " vertex " + vertex + " has a negative weight";
    total += weight;
  }

  if (total != 0.0f && std::fabs(total - 1.0f) > k_weight_sum_tolerance) {
    return where(shape) + " vertex " + vertex + " weights sum to " + std::to_string(total) + ", not 1";
  }
  return {};
}

VerifyFaults weight_faults(const std::vector<Shape>& shapes) {
  VerifyFaults found;
  for (const auto& shape : shapes) {
    if (shape.bones.empty()) continue;
    for (std::size_t at = 0; at < shape.weights.size(); at += k_weights_per_vertex) {
      if (auto fault = vertex_weight_fault(shape, at); !fault.empty()) found.add(std::move(fault));
    }
  }
  return found;
}

}

std::vector<VerifyCheck> skin_checks(const NifFile& nif, const std::vector<Shape>& shapes) {
  return {
      verify_check("skin bind transforms are present", bind_faults(nif, shapes)),
      verify_check("skin bone names resolve to nodes in the file", name_faults(nif, shapes)),
      verify_check("skin weights are finite, non-negative and sum to one", weight_faults(shapes)),
  };
}

}
