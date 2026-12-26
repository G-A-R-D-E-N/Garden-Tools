#include "fo4/nif/nif_write.hpp"
#include "fo4/core/error.hpp"
#include <charconv>
#include <cmath>
#include <cstdint>
#include <exception>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>
#include <nlohmann/json.hpp>
#include "../havok/decode/hknp_decode_internal.hpp"
#include "fo4/binary/cursor.hpp"
#include <map>

namespace fo4::nif {
namespace {

nlohmann::json parse_array(std::string_view text) {
  nlohmann::json parsed;
  try {
    parsed = nlohmann::json::parse(text.begin(), text.end());
  } catch (const std::exception& error) {
    throw parse_error(0, std::string{"NIF edits are not valid JSON: "} + error.what());
  }
  if (!parsed.is_array()) throw parse_error(0, "NIF edits must be a JSON array");
  return parsed;
}

bool all_numbers(const nlohmann::json& values) {
  for (const auto& value : values) {
    if (!value.is_number()) return false;
  }
  return true;
}

bool all_strings(const nlohmann::json& values) {
  for (const auto& value : values) {
    if (!value.is_string()) return false;
  }
  return true;
}

// Invariant: a flag toggle is the editor's {key,label,on} object, so only a boolean "on" and a text "key" are accepted.
bool all_flag_toggles(const nlohmann::json& values) {
  for (const auto& value : values) {
    if (!value.is_object() || !value.contains("key") || !value.contains("on")) return false;
    if (!value.at("key").is_string() || !value.at("on").is_boolean()) return false;
  }
  return true;
}

std::vector<std::string> flag_names(const nlohmann::json& values) {
  std::vector<std::string> names;
  for (const auto& value : values) {
    if (value.at("on").get<bool>()) names.push_back(value.at("key").get<std::string>());
  }
  return names;
}

// Invariant: only the five on/off keys take a JSON boolean, so a float key cannot be set with true.
bool is_boolean_key(std::string_view key) noexcept {
  return key == "alphaBlend" || key == "alphaTest" || key == "editorMarker" || key == "envMapSSR" ||
         key == "envMapWetnessSSR";
}

// Invariant: a number is accepted only when the float it is stored as reads back as the number the caller sent.
bool stores_exactly(double value, float stored) {
  if (static_cast<double>(stored) == value) return true;
  char text[32];
  const auto written = std::to_chars(text, text + sizeof(text), stored);
  if (written.ec != std::errc{}) return false;
  double parsed = 0.0;
  const auto read = std::from_chars(text, written.ptr, parsed);
  return read.ec == std::errc{} && parsed == value;
}

float exact_float(const nlohmann::json& raw, const std::string& key) {
  const auto value = raw.get<double>();
  // Invariant: the range check runs before the narrowing cast, which is undefined for a double past FLT_MAX.
  if (!(std::fabs(value) <= static_cast<double>(std::numeric_limits<float>::max()))) {
    throw parse_error(0, "key '" + key + "' value " + raw.dump() +
        " is outside the range of a 32-bit float; NIF edit values are 32-bit floats");
  }
  const auto stored = static_cast<float>(value);
  if (!stores_exactly(value, stored)) {
    throw parse_error(0, "key '" + key + "' value " + raw.dump() +
        " cannot be stored exactly; NIF edit values are 32-bit floats");
  }
  return stored;
}

std::vector<float> exact_floats(const nlohmann::json& raw, const std::string& key) {
  std::vector<float> values;
  values.reserve(raw.size());
  for (const auto& value : raw) values.push_back(exact_float(value, key));
  return values;
}

const nlohmann::json& segment_field(const nlohmann::json& object, const char* name) {
  if (!object.is_object() || !object.contains(name)) {
    throw parse_error(0, std::string("segment table needs the field '") + name + "'");
  }
  return object.at(name);
}

const nlohmann::json& segment_list(const nlohmann::json& object, const char* name) {
  const auto& value = segment_field(object, name);
  if (!value.is_array()) throw parse_error(0, std::string("segment field '") + name + "' must be a list");
  return value;
}

std::uint32_t segment_unsigned(const nlohmann::json& value, const std::string& name) {
  if (!value.is_number_integer() || value.get<std::int64_t>() < 0 ||
      value.get<std::int64_t>() > static_cast<std::int64_t>(std::numeric_limits<std::uint32_t>::max())) {
    throw parse_error(0, "segment field '" + name + "' must be an unsigned 32-bit integer");
  }
  return static_cast<std::uint32_t>(value.get<std::int64_t>());
}

SegmentTable read_segment_table(const nlohmann::json& raw) {
  SegmentTable table;
  table.primitives = segment_unsigned(segment_field(raw, "primitives"), "primitives");
  table.total_segments = segment_unsigned(segment_field(raw, "totalSegments"), "totalSegments");
  for (const auto& segment : segment_list(raw, "segments")) {
    Segment out;
    out.start_index = segment_unsigned(segment_field(segment, "startIndex"), "startIndex");
    out.primitives = segment_unsigned(segment_field(segment, "primitives"), "primitives");
    out.parent_array_index = segment_unsigned(segment_field(segment, "parentArrayIndex"), "parentArrayIndex");
    for (const auto& sub : segment_list(segment, "subSegments")) {
      SubSegment item;
      item.start_index = segment_unsigned(segment_field(sub, "startIndex"), "startIndex");
      item.primitives = segment_unsigned(segment_field(sub, "primitives"), "primitives");
      item.parent_array_index = segment_unsigned(segment_field(sub, "parentArrayIndex"), "parentArrayIndex");
      item.unused = segment_unsigned(segment_field(sub, "unused"), "unused");
      out.sub_segments.push_back(item);
    }
    table.segments.push_back(std::move(out));
  }
  for (const auto& start : segment_list(raw, "segmentStarts")) {
    table.segment_starts.push_back(segment_unsigned(start, "segmentStarts"));
  }
  for (const auto& user : segment_list(raw, "userData")) {
    SegmentUserData item;
    item.user_index = segment_unsigned(segment_field(user, "userIndex"), "userIndex");
    item.bone_id = segment_unsigned(segment_field(user, "boneId"), "boneId");
    for (const auto& offset : segment_list(user, "cutOffsets")) {
      if (!offset.is_number()) throw parse_error(0, "segment cut offsets must be finite numbers");
      item.cut_offsets.push_back(exact_float(offset, "cutOffsets"));
    }
    table.user_data.push_back(std::move(item));
  }
  const auto& ssf = segment_field(raw, "ssfFile");
  if (!ssf.is_string()) throw parse_error(0, "segment field 'ssfFile' must be text");
  table.ssf_file = ssf.get<std::string>();
  return table;
}

Edit read_edit(const nlohmann::json& raw) {
  if (!raw.is_object() || !raw.contains("id") || !raw.contains("key") || !raw.contains("value")) {
    throw parse_error(0, "NIF edit needs id, key and value");
  }
  const auto& raw_id = raw.at("id");
  const auto& raw_key = raw.at("key");
  const auto& raw_value = raw.at("value");
  if (!raw_id.is_number_integer() || !raw_key.is_string()) {
    throw parse_error(0, "NIF edit needs an unsigned block id and a text key");
  }
  const auto id = raw_id.get<std::int64_t>();
  if (id < 0 || id > static_cast<std::int64_t>(std::numeric_limits<std::uint32_t>::max())) {
    throw parse_error(0, "NIF edit block id " + std::to_string(id) + " is out of range");
  }
  Edit edit{static_cast<std::uint32_t>(id), raw_key.get<std::string>(), std::string{}};
  if (raw_value.is_string()) {
    edit.value = raw_value.get<std::string>();
  } else if (raw_value.is_number()) {
    if (is_boolean_key(edit.key)) throw parse_error(0, "key '" + edit.key + "' takes true or false, not a number");
    if (raw_value.is_number_unsigned() &&
        raw_value.get<std::uint64_t>() <= static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max())) {
      edit.value = static_cast<std::uint32_t>(raw_value.get<std::uint64_t>());
    } else {
      edit.value = exact_float(raw_value, edit.key);
    }
  } else if (raw_value.is_boolean()) {
    if (!is_boolean_key(edit.key)) {
      throw parse_error(0, "key '" + edit.key +
          "' does not take a boolean; only alphaBlend, alphaTest, editorMarker, envMapSSR and envMapWetnessSSR do");
    }
    edit.value = raw_value.get<bool>() ? 1.0f : 0.0f;
  } else if (raw_value.is_object() && edit.key == "segments") {
    edit.value = read_segment_table(raw_value);
  } else if (raw_value.is_array() && raw_value.empty()) {
    // Invariant: an empty list is an empty name list, because the only list-valued key is the shader flag list.
    edit.value = std::vector<std::string>{};
  } else if (raw_value.is_array() && all_strings(raw_value)) {
    edit.value = raw_value.get<std::vector<std::string>>();
  } else if (raw_value.is_array() && all_numbers(raw_value)) {
    edit.value = exact_floats(raw_value, edit.key);
  } else if (raw_value.is_array() && all_flag_toggles(raw_value)) {
    edit.value = flag_names(raw_value);
  } else {
    throw parse_error(0, "key '" + edit.key +
        "' has a value the NIF writer cannot set (text, numbers, booleans, number lists, flag-name lists or flag toggles only)");
  }
  return edit;
}

}  // namespace

std::vector<Edit> read_edits_json(std::string_view text) {
  std::vector<Edit> edits;
  for (const auto& raw : parse_array(text)) edits.push_back(read_edit(raw));
  return edits;
}

std::vector<std::byte> apply_edits_json(const NifFile& nif, std::string_view text) {
  return apply_edits(nif, read_edits_json(text));
}

}  // namespace fo4::nif

// --- hknp_decode_fields.cpp ---
namespace fo4::nif::hknp_detail {
namespace {

fo4::binary::Cursor cursor_at(const HknpPackObject& object, std::size_t offset) {
  fo4::binary::Cursor cursor(object.bytes);
  cursor.seek(offset);
  return cursor;
}

}

std::uint8_t u8_at(const HknpPackObject& object, std::size_t offset) {
  return cursor_at(object, offset).read_u8();
}

std::uint16_t u16_at(const HknpPackObject& object, std::size_t offset) {
  return cursor_at(object, offset).read_u16();
}

std::uint32_t u32_at(const HknpPackObject& object, std::size_t offset) {
  return cursor_at(object, offset).read_u32();
}

float f32_at(const HknpPackObject& object, std::size_t offset) {
  return cursor_at(object, offset).read_f32();
}

HknpVec3 vec3_at(const HknpPackObject& object, std::size_t offset) {
  auto cursor = cursor_at(object, offset);
  const float x = cursor.read_f32();
  const float y = cursor.read_f32();
  const float z = cursor.read_f32();
  return {x, y, z};
}

HknpVec4 vec4_at(const HknpPackObject& object, std::size_t offset) {
  auto cursor = cursor_at(object, offset);
  const float x = cursor.read_f32();
  const float y = cursor.read_f32();
  const float z = cursor.read_f32();
  const float w = cursor.read_f32();
  return {x, y, z, w};
}

HknpVec3 packed_vec3_at(const HknpPackObject& object, std::size_t offset) {
  const int exponent = static_cast<int>(u16_at(object, offset + 6) >> 7) - 96;
  const float scale = std::ldexp(1.0f, exponent) / 32768.0f;
  HknpVec3 out{};
  for (std::size_t k = 0; k < 3; ++k) {
    const auto mantissa = static_cast<std::int16_t>(u16_at(object, offset + 2 * k));
    out[k] = static_cast<float>(mantissa) * scale;
  }
  return out;
}

std::optional<std::size_t> local_target(const HknpPackObject& object, std::size_t source) {
  for (const auto& fixup : object.local) {
    if (fixup.source != source) {
      continue;
    }
    if (fixup.target > object.bytes.size()) {
      throw fo4::parse_error(source, "local fixup target lies outside its object");
    }
    return fixup.target;
  }
  return std::nullopt;
}

std::optional<std::size_t> global_target(const HknpPackfile& pack, const HknpPackObject& object, std::size_t source) {
  for (const auto& fixup : object.global) {
    if (fixup.source != source) {
      continue;
    }
    if (fixup.object >= pack.objects.size()) {
      throw fo4::parse_error(source, "global fixup names no object in the packfile");
    }
    return fixup.object;
  }
  return std::nullopt;
}

std::optional<ArrayRef> array_at(const HknpPackObject& object, std::size_t field) {
  const auto target = local_target(object, field);
  const std::uint32_t count = u32_at(object, field + 8);
  if (!target) {
    if (count != 0) {
      throw fo4::parse_error(field, "hkArray has a count but no payload");
    }
    return std::nullopt;
  }
  return ArrayRef{*target, count};
}

ArrayRef rel_array_at(const HknpPackObject& object, std::size_t field) {
  const std::uint16_t count = u16_at(object, field);
  const std::size_t offset = field + u16_at(object, field + 2);
  return ArrayRef{offset, count};
}

}

// --- hknp_decode_shapes.cpp ---
namespace fo4::nif::hknp_detail {
namespace {

constexpr std::size_t k_instance_stride = 0x80;
constexpr std::size_t k_instance_child = 0x50;
constexpr float k_uniform_point_tolerance = 1.0e-5f;
constexpr int k_max_shape_depth = 32;

HknpShape base_shape(const HknpPackObject& object, std::size_t index, const std::string& class_name,
                     HknpShapeKind kind) {
  HknpShape shape;
  shape.kind = kind;
  shape.class_name = class_name;
  shape.object = index;
  shape.shape_flags = u32_at(object, 0x10);
  shape.convex_radius = f32_at(object, 0x14);
  shape.material_crc = u32_at(object, 0x18);
  return shape;
}

std::vector<HknpVec3> read_points(const HknpPackObject& object, const ArrayRef& array) {
  std::vector<HknpVec3> points;
  points.reserve(array.count);
  for (std::uint32_t i = 0; i < array.count; ++i) {
    points.push_back(vec3_at(object, array.offset + std::size_t{16} * i));
  }
  return points;
}

bool is_single_point(const std::vector<HknpVec3>& points) {
  if (points.empty()) {
    return false;
  }
  for (const auto& point : points) {
    for (std::size_t k = 0; k < 3; ++k) {
      if (std::fabs(point[k] - points.front()[k]) > k_uniform_point_tolerance) {
        return false;
      }
    }
  }
  return true;
}

void read_polytope(const HknpPackObject& object, HknpShape& shape) {
  const ArrayRef planes = rel_array_at(object, 0x40);
  for (std::uint32_t i = 0; i < planes.count; ++i) {
    shape.planes.push_back(vec4_at(object, planes.offset + std::size_t{16} * i));
  }
  const ArrayRef faces = rel_array_at(object, 0x44);
  const ArrayRef indices = rel_array_at(object, 0x48);
  for (std::uint32_t f = 0; f < faces.count; ++f) {
    const std::size_t entry = faces.offset + std::size_t{4} * f;
    const std::size_t first = u16_at(object, entry);
    const std::size_t num = u8_at(object, entry + 2);
    std::vector<std::uint8_t> loop;
    for (std::size_t k = 0; k < num; ++k) {
      const std::size_t slot = first + k;
      if (slot >= indices.count) {
        break;
      }
      loop.push_back(u8_at(object, indices.offset + slot));
    }
    if (loop.size() >= 3) {
      shape.faces.push_back(std::move(loop));
      shape.face_min_half_angles.push_back(u8_at(object, entry + 3));
    }
  }
}

void attach_mass_properties(const HknpPackfile& pack, const HknpPackObject& object, HknpShape& shape) {
  const auto reference = global_target(pack, object, 0x20);
  if (!reference) {
    return;
  }
  const auto props = global_target(pack, pack.objects[*reference], 0x10);
  if (!props || pack.objects[*props].class_name != "hknpShapeMassProperties") {
    return;
  }
  const HknpPackObject& mass = pack.objects[*props];
  shape.has_mass_properties = true;
  shape.mass_properties.center = packed_vec3_at(mass, 0x10);
  shape.mass_properties.inertia_raw = packed_vec3_at(mass, 0x18);
  shape.mass_properties.packed_orientation =
      std::uint64_t{u32_at(mass, 0x20)} | (std::uint64_t{u32_at(mass, 0x24)} << 32);
  shape.mass_properties.mass = f32_at(mass, 0x28);
  shape.mass_properties.volume = f32_at(mass, 0x2c);
}

HknpShape decode_convex_like(const HknpPackfile& pack, std::size_t index) {
  const HknpPackObject& object = pack.objects[index];
  const std::string& class_name = object.class_name;
  HknpShape shape = base_shape(object, index, class_name, HknpShapeKind::convex);
  if (class_name == "hknpCapsuleShape") {
    shape.kind = HknpShapeKind::capsule;
    shape.point_a = vec3_at(object, 0x50);
    shape.point_b = vec3_at(object, 0x60);
    shape.radius = shape.convex_radius / k_capsule_core_factor;
  } else {
    shape.vertices = read_points(object, rel_array_at(object, 0x30));
    if (class_name == "hknpSphereShape" && is_single_point(shape.vertices)) {
      shape.kind = HknpShapeKind::sphere;
      shape.point_a = shape.vertices.front();
      shape.radius = shape.convex_radius;
      shape.vertices.clear();
    } else if (class_name != "hknpConvexShape") {
      read_polytope(object, shape);
    }
  }
  attach_mass_properties(pack, object, shape);
  return shape;
}

int add_shape(DecodeContext& ctx, HknpShape shape) {
  ctx.sys.shapes.push_back(std::move(shape));
  return static_cast<int>(ctx.sys.shapes.size()) - 1;
}

HknpShape decode_compound(DecodeContext& ctx, std::size_t index) {
  const HknpPackObject& source = ctx.pack.objects[index];
  HknpShape shape = base_shape(source, index, source.class_name, HknpShapeKind::compound);
  const auto instances = array_at(source, 0x60);
  if (!instances) {
    return shape;
  }
  for (std::uint32_t i = 0; i < instances->count; ++i) {
    const std::size_t at = instances->offset + k_instance_stride * i;
    HknpInstance instance;
    for (std::size_t row = 0; row < 3; ++row) {
      instance.rotation_rows[row] = vec3_at(source, at + 16 * row);
    }
    instance.translation = vec3_at(source, at + 0x30);
    instance.scale = vec3_at(source, at + 0x40);
    if (const auto child = global_target(ctx.pack, source, at + k_instance_child)) {
      instance.child_object = *child;
      instance.shape = decode_shape(ctx, *child);
    }
    shape.instances.push_back(instance);
  }
  return shape;
}

}

int decode_shape(DecodeContext& ctx, std::size_t object) {
  int& memo = ctx.shape_of_object.at(object);
  if (memo == k_shape_in_progress) {
    throw fo4::parse_error(0, "shape object references itself");
  }
  if (memo != k_shape_unvisited) {
    return memo;
  }
  if (ctx.depth >= k_max_shape_depth) {
    throw fo4::parse_error(0, "shape nesting is deeper than the decoder allows");
  }
  ++ctx.depth;
  memo = k_shape_in_progress;
  const HknpPackObject& source = ctx.pack.objects[object];
  const std::string& cls = source.class_name;
  int result = k_shape_unsupported;
  if (cls == "hknpConvexPolytopeShape" || cls == "hknpConvexShape" || cls == "hknpSphereShape" ||
      cls == "hknpCapsuleShape") {
    result = add_shape(ctx, decode_convex_like(ctx.pack, object));
  } else if (cls == "hknpScaledConvexShape") {
    HknpShape shape = base_shape(source, object, cls, HknpShapeKind::scaled_convex);
    shape.scale = vec3_at(source, 0x40);
    if (const auto inner = global_target(ctx.pack, source, 0x30)) {
      shape.child = decode_shape(ctx, *inner);
    }
    result = add_shape(ctx, std::move(shape));
  } else if (cls == "hknpDynamicCompoundShape" || cls == "hknpStaticCompoundShape") {
    result = add_shape(ctx, decode_compound(ctx, object));
  } else if (cls == "hknpCompressedMeshShape") {
    result = decode_compressed_mesh(ctx, object);
  } else {
    ctx.sys.unsupported.push_back(HknpUnsupportedShape{cls, object});
  }
  memo = result;
  ctx.depth -= 1;
  return result;
}

}

// --- hknp_decode_mesh.cpp ---
namespace fo4::nif::hknp_detail {
namespace {

constexpr std::size_t k_data_pointer = 0x60;
constexpr std::size_t k_material_ref = 0x20;
constexpr std::size_t k_material_props = 0x10;
constexpr std::size_t k_material_stride = 0x18;
constexpr std::size_t k_section_stride = 0x60;
constexpr std::size_t k_prim_bytes = 4;
constexpr std::size_t k_run_bytes = 4;
constexpr std::size_t k_packed_bytes = 4;
constexpr std::size_t k_shared_bytes = 8;
constexpr std::size_t k_shared_index_bytes = 2;
constexpr std::uint64_t k_shared_key = std::uint64_t{1} << 32;
constexpr float k_shared_x_max = 2097151.0f;
constexpr float k_shared_y_max = 2097151.0f;
constexpr float k_shared_z_max = 4194303.0f;

struct MeshArrays {
  ArrayRef sections;
  ArrayRef primitives;
  ArrayRef shared_index;
  ArrayRef packed;
  ArrayRef shared;
  ArrayRef runs;
};

struct Section {
  HknpVec3 codec_min{};
  HknpVec3 codec_step{};
  std::uint32_t first_packed{0};
  std::uint32_t packed_count{0};
  std::uint32_t first_shared{0};
  std::uint32_t first_prim{0};
  std::uint32_t prim_count{0};
  std::uint32_t first_run{0};
  std::uint32_t run_count{0};
};

struct UnresolvedSharedVertex {};

struct MeshContext {
  const HknpPackObject& data;
  MeshArrays arrays;
  HknpShape& shape;
  std::map<std::uint64_t, std::uint32_t> vertex_of_key;
};

HknpVec3 dequantize(const HknpVec3& codec_min, const HknpVec3& step, std::uint32_t x, std::uint32_t y,
                    std::uint32_t z) {
  return {codec_min[0] + static_cast<float>(x) * step[0], codec_min[1] + static_cast<float>(y) * step[1],
          codec_min[2] + static_cast<float>(z) * step[2]};
}

ArrayRef mesh_array(const HknpPackObject& data, std::size_t field) {
  return array_at(data, field).value_or(ArrayRef{});
}

std::uint64_t u64_at(const HknpPackObject& object, std::size_t offset) {
  return std::uint64_t{u32_at(object, offset)} | (std::uint64_t{u32_at(object, offset + 4)} << 32);
}

Section read_section(const HknpPackObject& data, std::size_t at) {
  Section section;
  section.codec_min = vec3_at(data, at + 0x30);
  section.codec_step = vec3_at(data, at + 0x3c);
  section.first_packed = u32_at(data, at + 0x48);
  section.first_shared = u32_at(data, at + 0x4c) >> 8;
  const std::uint32_t prims = u32_at(data, at + 0x50);
  section.first_prim = prims >> 8;
  section.prim_count = prims & 0xFFU;
  const std::uint32_t runs = u32_at(data, at + 0x54);
  section.first_run = runs >> 8;
  section.run_count = runs & 0xFFU;
  section.packed_count = u8_at(data, at + 0x58);
  return section;
}

std::vector<std::uint32_t> material_table(const HknpPackfile& pack, const HknpPackObject& shape) {
  std::vector<std::uint32_t> table;
  const auto reference = global_target(pack, shape, k_material_ref);
  if (!reference) {
    return table;
  }
  const auto props = global_target(pack, pack.objects[*reference], k_material_props);
  if (!props || pack.objects[*props].class_name != "hknpBSMaterialProperties") {
    return table;
  }
  const HknpPackObject& materials = pack.objects[*props];
  const auto payload = local_target(materials, k_material_props);
  if (!payload) {
    return table;
  }
  const std::uint32_t count = u32_at(materials, k_material_props + 8);
  for (std::uint32_t i = 0; i < count; ++i) {
    table.push_back(u32_at(materials, *payload + k_material_stride * i + 0x14));
  }
  return table;
}

std::vector<std::uint32_t> primitive_materials(const HknpPackObject& data, const MeshArrays& arrays,
                                               const Section& section, const std::vector<std::uint32_t>& table,
                                               std::uint32_t fallback) {
  std::vector<std::uint32_t> materials(section.prim_count, fallback);
  if (section.run_count == 0) {
    return materials;
  }
  std::uint32_t next = 0;
  for (std::uint32_t k = 0; k < section.run_count; ++k) {
    const std::uint32_t run = section.first_run + k;
    if (run >= arrays.runs.count) {
      throw fo4::parse_error(arrays.runs.offset, "compressed mesh run index runs past the table");
    }
    const std::size_t at = arrays.runs.offset + k_run_bytes * run;
    const std::uint32_t material = u8_at(data, at);
    const std::uint32_t start = u8_at(data, at + 2);
    const std::uint32_t count = u8_at(data, at + 3);
    if (material >= table.size() || start != next || start + count > section.prim_count) {
      throw fo4::parse_error(at, "material run does not tile its section");
    }
    for (std::uint32_t p = start; p < start + count; ++p) {
      materials[p] = table[material];
    }
    next += count;
  }
  if (next != section.prim_count) {
    throw fo4::parse_error(arrays.runs.offset, "material runs do not cover their section");
  }
  return materials;
}

std::uint32_t intern_vertex(MeshContext& mesh, std::uint64_t key, const HknpVec3& position) {
  const auto found = mesh.vertex_of_key.find(key);
  if (found != mesh.vertex_of_key.end()) {
    return found->second;
  }
  const auto index = static_cast<std::uint32_t>(mesh.shape.mesh_vertices.size());
  mesh.vertex_of_key.emplace(key, index);
  mesh.shape.mesh_vertices.push_back(position);
  return index;
}

std::uint32_t section_vertex(MeshContext& mesh, const Section& section, std::uint32_t local) {
  if (local < section.packed_count) {
    const std::uint32_t index = section.first_packed + local;
    if (index >= mesh.arrays.packed.count) {
      throw fo4::parse_error(mesh.arrays.packed.offset, "packed vertex index runs past the array");
    }
    const std::uint32_t word = u32_at(mesh.data, mesh.arrays.packed.offset + k_packed_bytes * index);
    const HknpVec3 position = dequantize(section.codec_min, section.codec_step, word & 0x7FFU,
                                         (word >> 11U) & 0x7FFU, (word >> 22U) & 0x3FFU);
    return intern_vertex(mesh, index, position);
  }
  const std::uint32_t slot = section.first_shared + (local - section.packed_count);
  if (slot >= mesh.arrays.shared_index.count) {
    throw UnresolvedSharedVertex{};
  }
  const std::uint32_t shared = u16_at(mesh.data, mesh.arrays.shared_index.offset + k_shared_index_bytes * slot);
  if (shared >= mesh.arrays.shared.count) {
    throw UnresolvedSharedVertex{};
  }
  const std::uint64_t word = u64_at(mesh.data, mesh.arrays.shared.offset + k_shared_bytes * shared);
  const HknpVec3& domain_min = mesh.shape.aabb_min;
  const HknpVec3& domain_max = mesh.shape.aabb_max;
  const HknpVec3 position{
      domain_min[0] + static_cast<float>(word & 0x1FFFFFU) / k_shared_x_max * (domain_max[0] - domain_min[0]),
      domain_min[1] + static_cast<float>((word >> 21U) & 0x1FFFFFU) / k_shared_y_max * (domain_max[1] - domain_min[1]),
      domain_min[2] + static_cast<float>((word >> 42U) & 0x3FFFFFU) / k_shared_z_max * (domain_max[2] - domain_min[2])};
  return intern_vertex(mesh, k_shared_key | shared, position);
}

void decode_primitives(MeshContext& mesh, const Section& section, const std::vector<std::uint32_t>& materials) {
  for (std::uint32_t t = 0; t < section.prim_count; ++t) {
    const std::size_t at = mesh.arrays.primitives.offset + k_prim_bytes * (section.first_prim + t);
    const std::uint32_t a = u8_at(mesh.data, at);
    const std::uint32_t b = u8_at(mesh.data, at + 1);
    const std::uint32_t c = u8_at(mesh.data, at + 2);
    const std::uint32_t d = u8_at(mesh.data, at + 3);
    HknpMeshTriangle triangle;
    triangle.indices = {section_vertex(mesh, section, a), section_vertex(mesh, section, b),
                        section_vertex(mesh, section, c), 0U};
    triangle.quad = d != c;
    if (triangle.quad) {
      triangle.indices[3] = section_vertex(mesh, section, d);
    }
    triangle.material_crc = materials[t];
    mesh.shape.mesh_triangles.push_back(triangle);
  }
}

}

int decode_compressed_mesh(DecodeContext& ctx, std::size_t object) {
  const HknpPackObject& source = ctx.pack.objects[object];
  const auto data_object = global_target(ctx.pack, source, k_data_pointer);
  if (!data_object) {
    ctx.sys.unsupported.push_back(HknpUnsupportedShape{source.class_name, object});
    return k_shape_unsupported;
  }
  const HknpPackObject& data = ctx.pack.objects[*data_object];
  if (data.class_name != "hknpCompressedMeshShapeData") {
    throw fo4::parse_error(k_data_pointer, "compressed mesh data pointer names another class");
  }
  HknpShape shape;
  shape.kind = HknpShapeKind::compressed_mesh;
  shape.class_name = source.class_name;
  shape.object = object;
  shape.shape_flags = u32_at(source, 0x10);
  shape.convex_radius = f32_at(source, 0x14);
  shape.material_crc = u32_at(source, 0x18);
  shape.aabb_min = vec3_at(data, 0x20);
  shape.aabb_max = vec3_at(data, 0x30);
  shape.mesh_material_table = material_table(ctx.pack, source);
  const MeshArrays arrays{mesh_array(data, 0x50), mesh_array(data, 0x60), mesh_array(data, 0x70),
                          mesh_array(data, 0x80), mesh_array(data, 0x90), mesh_array(data, 0xa0)};
  MeshContext mesh{data, arrays, shape, {}};
  try {
    for (std::uint32_t s = 0; s < arrays.sections.count; ++s) {
      const Section section = read_section(data, arrays.sections.offset + k_section_stride * s);
      if (std::uint64_t{section.first_packed} + section.packed_count > arrays.packed.count ||
          std::uint64_t{section.first_prim} + section.prim_count > arrays.primitives.count) {
        throw fo4::parse_error(arrays.sections.offset + k_section_stride * s,
                               "compressed mesh section runs past its arrays");
      }
      const auto materials = primitive_materials(data, arrays, section, shape.mesh_material_table, shape.material_crc);
      shape.mesh_section_counts.push_back(section.prim_count);
      decode_primitives(mesh, section, materials);
    }
  } catch (const UnresolvedSharedVertex&) {
    ctx.sys.unsupported.push_back(HknpUnsupportedShape{source.class_name, object});
    return k_shape_unsupported;
  }
  ctx.sys.shapes.push_back(std::move(shape));
  return static_cast<int>(ctx.sys.shapes.size()) - 1;
}

}
