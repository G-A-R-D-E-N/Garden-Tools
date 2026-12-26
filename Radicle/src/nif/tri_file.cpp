#include "fo4/nif/structure.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include "fo4/nif/nif.hpp"
#include "nif_internal.hpp"
#include "write/write_model.hpp"
#include <bit>
#include <exception>
#include <initializer_list>
#include <map>
#include <nlohmann/json.hpp>

namespace fo4::nif {
namespace {

constexpr char k_magic[] = "FRTRI003";
constexpr std::size_t k_magic_size = 8;
constexpr std::size_t k_header_size = 64;
constexpr std::int32_t k_flag_texture_triangles = 1;
constexpr std::int32_t k_max_name = 256;

class Cursor {
public:
  explicit Cursor(std::span<const std::byte> bytes) : bytes_(bytes) {}

  std::size_t offset() const { return offset_; }

  void skip(std::uint64_t count) {
    need(count);
    offset_ += static_cast<std::size_t>(count);
  }

  template <typename T>
  T take() {
    need(sizeof(T));
    T value;
    std::memcpy(&value, bytes_.data() + offset_, sizeof(T));
    offset_ += sizeof(T);
    return value;
  }

  const std::byte* here(std::uint64_t count) {
    need(count);
    return bytes_.data() + offset_;
  }

  bool done() const { return offset_ == bytes_.size(); }

private:
  void need(std::uint64_t count) const {
    if (count > bytes_.size() - offset_) throw parse_error(offset_, "tri file ends inside a block");
  }

  std::span<const std::byte> bytes_;
  std::size_t offset_{0};
};

}

const TriMorph* TriFile::find(std::string_view name) const {
  for (const auto& morph : morphs) {
    if (morph.name == name) return &morph;
  }
  return nullptr;
}

TriFile parse_tri(std::span<const std::byte> bytes) {
  if (bytes.size() < k_header_size || std::memcmp(bytes.data(), k_magic, k_magic_size) != 0) {
    throw parse_error(0, "not an FRTRI003 tri file");
  }
  Cursor in(bytes);
  in.skip(k_magic_size);
  const auto vertex_count = in.take<std::int32_t>();
  const auto triangle_count = in.take<std::int32_t>();
  const auto quad_count = in.take<std::int32_t>();
  const auto unknown_a = in.take<std::int32_t>();
  const auto unknown_b = in.take<std::int32_t>();
  const auto uv_count = in.take<std::int32_t>();
  const auto flags = in.take<std::int32_t>();
  const auto morph_count = in.take<std::int32_t>();
  const auto modifier_count = in.take<std::int32_t>();
  const auto modifier_vertex_count = in.take<std::int32_t>();
  std::int32_t tail = 0;
  for (int i = 0; i < 4; ++i) tail |= in.take<std::int32_t>();
  if (vertex_count <= 0 || triangle_count < 0 || morph_count < 0) throw parse_error(8, "tri file has a negative count");
  if (quad_count != 0 || unknown_a != 0 || unknown_b != 0 || tail != 0 || modifier_count != 0 ||
      modifier_vertex_count != 0 || flags != k_flag_texture_triangles || uv_count != vertex_count) {
    throw parse_error(8, "tri file layout is not the shipped FRTRI003 shape (quads, modifiers or a different UV or flag set)");
  }

  TriFile file;
  file.vertex_count = static_cast<std::uint32_t>(vertex_count);
  file.triangle_count = static_cast<std::uint32_t>(triangle_count);
  const std::uint64_t vertices = file.vertex_count;
  const auto* position_bytes = in.here(vertices * 12);
  file.positions.resize(vertices * 3);
  std::memcpy(file.positions.data(), position_bytes, vertices * 12);
  in.skip(vertices * 12);
  in.skip(static_cast<std::uint64_t>(triangle_count) * 12);
  in.skip(vertices * 8);
  in.skip(static_cast<std::uint64_t>(triangle_count) * 12);

  for (std::int32_t i = 0; i < morph_count; ++i) {
    const auto name_size = in.take<std::int32_t>();
    if (name_size <= 0 || name_size > k_max_name) throw parse_error(in.offset(), "tri morph name length is out of range");
    TriMorph morph;
    const auto* name_bytes = reinterpret_cast<const char*>(in.here(static_cast<std::uint64_t>(name_size)));
    std::size_t name_length = 0;
    while (name_length < static_cast<std::size_t>(name_size) && name_bytes[name_length] != '\0') ++name_length;
    if (name_length == 0) throw parse_error(in.offset(), "tri morph name is empty");
    morph.name.assign(name_bytes, name_length);
    in.skip(static_cast<std::uint64_t>(name_size));
    morph.scale = in.take<float>();
    if (!std::isfinite(morph.scale)) throw parse_error(in.offset(), "tri morph scale is not finite");
    const auto* delta_bytes = in.here(vertices * 6);
    morph.deltas.resize(vertices * 3);
    std::memcpy(morph.deltas.data(), delta_bytes, vertices * 6);
    in.skip(vertices * 6);
    file.morphs.push_back(std::move(morph));
  }
  if (!in.done()) throw parse_error(in.offset(), "tri file has bytes after its last morph");
  return file;
}

std::vector<float> tri_morph_deltas(const TriMorph& morph) {
  std::vector<float> out(morph.deltas.size());
  for (std::size_t i = 0; i < out.size(); ++i) out[i] = static_cast<float>(morph.deltas[i]) * morph.scale;
  return out;
}

std::vector<float> tri_to_engine_frame(std::span<const float> xyz, float units_per_metre) {
  const float units = units_per_metre == 0.0f ? k_hknp_game_units_per_metre : units_per_metre;
  if (!std::isfinite(units) || units <= 0.0f) throw std::invalid_argument("units_per_metre must be finite and positive");
  if (xyz.size() % 3 != 0) throw std::invalid_argument("a tri vector array holds 3 floats per vertex");
  std::vector<float> out(xyz.size());
  for (std::size_t i = 0; i + 2 < xyz.size(); i += 3) {
    out[i] = xyz[i] / units;
    out[i + 1] = xyz[i + 2] / units;
    out[i + 2] = -xyz[i + 1] / units;
  }
  return out;
}

std::vector<float> evaluate_tri_morphs(const TriFile& file,
                                       std::span<const TriMorphWeight> weights,
                                       float units_per_metre) {
  std::vector<float> morphed = file.positions;
  for (const auto& entry : weights) {
    if (!std::isfinite(entry.weight)) {
      throw std::invalid_argument("tri morph weight must be finite");
    }
    if (entry.name.empty()) {
      throw std::invalid_argument("tri morph name is required");
    }
    const auto* morph = file.find(entry.name);
    if (morph == nullptr) {
      throw std::invalid_argument("unknown tri morph: " + std::string(entry.name));
    }
    if (morph->deltas.size() != morphed.size()) {
      throw std::invalid_argument("tri morph delta count does not match vertex count: " + std::string(entry.name));
    }
    if (entry.weight == 0.0f) continue;
    const float factor = morph->scale * entry.weight;
    for (std::size_t i = 0; i < morphed.size(); ++i) {
      morphed[i] += static_cast<float>(morph->deltas[i]) * factor;
    }
  }
  return tri_to_engine_frame(morphed, units_per_metre);
}

}

// --- connect_points_internal.hpp ---
namespace fo4::nif::connect_detail {

std::span<const std::byte> block_bytes(const NifFile& nif, std::uint32_t block);
// Requires the block to be in the file and to have the given type; throws parse_error otherwise.
void require_block(const NifFile& nif, std::uint32_t block, std::string_view type);
ConnectParents parse_parents(binary::Cursor& cursor, const NifFile& nif);
ConnectChildren parse_children(binary::Cursor& cursor, const NifFile& nif);
// Invariant: the NiExtraData name index and any bytes after the list are copied from the original block.
std::vector<std::byte> encode_parents(const NifFile& nif, std::uint32_t block, const ConnectParents& value);
std::vector<std::byte> encode_children(const NifFile& nif, std::uint32_t block, const ConnectChildren& value);
std::size_t named_node_count(const NifFile& nif, std::string_view name);
// Invariant: a name naming two or more nodes is always refused; a name naming none is refused unless allow_missing is set.
void require_parent_node(const NifFile& nif, std::uint32_t block, std::string_view parent, bool allow_missing);

}  // namespace fo4::nif::connect_detail

// --- connect_points.cpp ---
namespace fo4::nif {
namespace connect_detail {
namespace {

constexpr std::size_t k_point_min_bytes = 40;
constexpr std::size_t k_child_min_bytes = 4;
constexpr std::size_t k_name_bytes = 4;

void read_floats(binary::Cursor& cursor, float* values, std::size_t count) {
  for (std::size_t i = 0; i < count; ++i) values[i] = cursor.read_f32();
}

void append_float(write_detail::Bytes& out, float value) {
  write_detail::append_int(out, std::bit_cast<std::uint32_t>(value));
}

void append_floats(write_detail::Bytes& out, const float* values, std::size_t count) {
  for (std::size_t i = 0; i < count; ++i) append_float(out, values[i]);
}

void check_count(const binary::Cursor& cursor, std::uint32_t count, std::size_t minimum) {
  if (count > cursor.remaining() / minimum) {
    throw parse_error(cursor.absolute_offset(), "connect point count is larger than the block");
  }
}

}

std::span<const std::byte> block_bytes(const NifFile& nif, std::uint32_t block) {
  const auto& info = nif.blocks().at(block);
  return std::span<const std::byte>(nif.bytes()).subspan(info.offset, info.size);
}

void require_block(const NifFile& nif, std::uint32_t block, std::string_view type) {
  if (block >= nif.blocks().size()) {
    throw parse_error(0, "block " + std::to_string(block) + " is not in the file");
  }
  const auto& info = nif.blocks()[block];
  if (info.type != type) {
    throw parse_error(info.offset, "block " + std::to_string(block) + " is " + info.type + ", not " + std::string(type));
  }
}

ConnectParents parse_parents(binary::Cursor& cursor, const NifFile& nif) {
  ConnectParents value;
  value.name = detail::read_string_ref(cursor, nif);
  const auto count = cursor.read_u32();
  check_count(cursor, count, k_point_min_bytes);
  value.points.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    ConnectPoint point;
    point.parent = detail::read_sized_string(cursor);
    point.name = detail::read_sized_string(cursor);
    read_floats(cursor, point.rotation, 4);
    read_floats(cursor, point.translation, 3);
    point.scale = cursor.read_f32();
    value.points.push_back(std::move(point));
  }
  return value;
}

ConnectChildren parse_children(binary::Cursor& cursor, const NifFile& nif) {
  ConnectChildren value;
  value.name = detail::read_string_ref(cursor, nif);
  value.skinned = cursor.read_u8() != 0;
  const auto count = cursor.read_u32();
  check_count(cursor, count, k_child_min_bytes);
  value.names.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) value.names.push_back(detail::read_sized_string(cursor));
  return value;
}

std::vector<std::byte> encode_parents(const NifFile& nif, std::uint32_t block, const ConnectParents& value) {
  const auto original = block_bytes(nif, block);
  binary::Cursor cursor(original);
  parse_parents(cursor, nif);
  write_detail::Bytes out(original.begin(), original.begin() + k_name_bytes);
  write_detail::append_int(out, static_cast<std::uint32_t>(value.points.size()));
  for (const auto& point : value.points) {
    write_detail::append_sized(out, point.parent);
    write_detail::append_sized(out, point.name);
    append_floats(out, point.rotation, 4);
    append_floats(out, point.translation, 3);
    append_float(out, point.scale);
  }
  out.insert(out.end(), original.begin() + static_cast<std::ptrdiff_t>(cursor.position()), original.end());
  return out;
}

std::vector<std::byte> encode_children(const NifFile& nif, std::uint32_t block, const ConnectChildren& value) {
  const auto original = block_bytes(nif, block);
  binary::Cursor cursor(original);
  parse_children(cursor, nif);
  write_detail::Bytes out(original.begin(), original.begin() + k_name_bytes);
  out.push_back(value.skinned ? std::byte{1} : std::byte{0});
  write_detail::append_int(out, static_cast<std::uint32_t>(value.names.size()));
  for (const auto& name : value.names) write_detail::append_sized(out, name);
  out.insert(out.end(), original.begin() + static_cast<std::ptrdiff_t>(cursor.position()), original.end());
  return out;
}

std::size_t named_node_count(const NifFile& nif, std::string_view name) {
  const auto& nodes = nif.nodes();
  return static_cast<std::size_t>(
      std::count_if(nodes.begin(), nodes.end(), [&](const Node& node) { return node.name == name; }));
}

void require_parent_node(const NifFile& nif, std::uint32_t block, std::string_view parent, bool allow_missing) {
  if (parent.empty() || parent == k_workshop_connect_parent) return;
  const auto matches = named_node_count(nif, parent);
  if (matches > 1) {
    throw parse_error(nif.blocks().at(block).offset, "connect point parent '" + std::string(parent) + "' names " +
                                                         std::to_string(matches) +
                                                         " nodes in this NIF; the parent is ambiguous");
  }
  if (matches == 0 && !allow_missing) {
    throw parse_error(nif.blocks().at(block).offset,
                      "connect point parent '" + std::string(parent) + "' is not a node in this NIF");
  }
}

}

std::vector<std::uint32_t> connect_point_blocks(const NifFile& nif) {
  std::vector<std::uint32_t> blocks;
  for (std::uint32_t block = 0; block < nif.blocks().size(); ++block) {
    const auto& type = nif.blocks()[block].type;
    if (type == k_connect_parents_type || type == k_connect_children_type) blocks.push_back(block);
  }
  return blocks;
}

ConnectParents read_connect_parents(const NifFile& nif, std::uint32_t block) {
  connect_detail::require_block(nif, block, k_connect_parents_type);
  auto cursor = detail::block_cursor(nif, block);
  return connect_detail::parse_parents(cursor, nif);
}

ConnectChildren read_connect_children(const NifFile& nif, std::uint32_t block) {
  connect_detail::require_block(nif, block, k_connect_children_type);
  auto cursor = detail::block_cursor(nif, block);
  return connect_detail::parse_children(cursor, nif);
}

ConnectParentResolution connect_parent_resolution(const NifFile& nif, const ConnectPoint& point) {
  if (point.parent.empty() || point.parent == k_workshop_connect_parent) return ConnectParentResolution::local;
  const auto matches = connect_detail::named_node_count(nif, point.parent);
  if (matches == 0) return ConnectParentResolution::unresolved;
  if (matches > 1) return ConnectParentResolution::ambiguous;
  return ConnectParentResolution::resolved;
}

std::array<float, 3> connect_point_world_position(const NifFile& nif, const ConnectPoint& point) {
  const auto resolution = connect_parent_resolution(nif, point);
  if (resolution == ConnectParentResolution::unresolved || resolution == ConnectParentResolution::ambiguous) {
    throw parse_error(0, "connect point parent '" + point.parent + "' does not name exactly one node");
  }
  Transform parent;
  if (resolution == ConnectParentResolution::resolved) {
    const auto& nodes = nif.nodes();
    const auto found = std::find_if(nodes.begin(), nodes.end(),
                                    [&](const Node& node) { return node.name == point.parent; });
    parent = shape_to_global(nif, found->block);
  }
  std::array<float, 3> world{};
  for (std::size_t i = 0; i < 3; ++i) {
    float offset = 0.0f;
    for (std::size_t k = 0; k < 3; ++k) offset += parent.r[i * 3 + k] * point.translation[k];
    world[i] = parent.s * offset + parent.t[i];
  }
  return world;
}

}

// --- connect_points_edit.cpp ---
namespace fo4::nif {
namespace {

nlohmann::json parse_ops(std::string_view text) {
  nlohmann::json parsed;
  try {
    parsed = nlohmann::json::parse(text.begin(), text.end());
  } catch (const std::exception& error) {
    throw parse_error(0, std::string{"connect point ops are not valid JSON: "} + error.what());
  }
  if (!parsed.is_array()) throw parse_error(0, "connect point ops must be a JSON array");
  return parsed;
}

std::uint32_t block_of(const nlohmann::json& op) {
  if (!op.is_object() || !op.contains("block") || !op.at("block").is_number_integer()) {
    throw parse_error(0, "connect point op needs an integer block");
  }
  const auto block = op.at("block").get<std::int64_t>();
  if (block < 0 || block > static_cast<std::int64_t>(std::numeric_limits<std::uint32_t>::max())) {
    throw parse_error(0, "connect point op block " + std::to_string(block) + " is out of range");
  }
  return static_cast<std::uint32_t>(block);
}

std::string text_of(const nlohmann::json& op, std::string_view key) {
  if (!op.contains(key) || !op.at(key).is_string()) {
    throw parse_error(0, "connect point op needs a text '" + std::string(key) + "'");
  }
  return op.at(key).get<std::string>();
}

const nlohmann::json& value_of(const nlohmann::json& op) {
  if (!op.contains("value")) throw parse_error(0, "connect point op needs a value");
  return op.at("value");
}

std::string text_value(const nlohmann::json& raw, std::string_view field) {
  if (!raw.is_string()) throw parse_error(0, "connect point field '" + std::string(field) + "' needs text");
  return raw.get<std::string>();
}

float finite_float(const nlohmann::json& raw, std::string_view field) {
  if (!raw.is_number()) throw parse_error(0, "connect point field '" + std::string(field) + "' needs a number");
  const auto value = raw.get<double>();
  if (!std::isfinite(value) || std::fabs(value) > static_cast<double>(std::numeric_limits<float>::max())) {
    throw parse_error(0, "connect point field '" + std::string(field) + "' must be a finite 32-bit float");
  }
  return static_cast<float>(value);
}

void float_array(const nlohmann::json& raw, std::string_view field, float* out, std::size_t count) {
  if (!raw.is_array() || raw.size() != count) {
    throw parse_error(0, "connect point field '" + std::string(field) + "' needs " + std::to_string(count) + " numbers");
  }
  for (std::size_t i = 0; i < count; ++i) out[i] = finite_float(raw[i], field);
}

void float_rotation(const nlohmann::json& raw, std::string_view field, float* out) {
  float parsed[4];
  float_array(raw, field, parsed, 4);
  double squared = 0.0;
  for (std::size_t i = 0; i < 4; ++i) squared += static_cast<double>(parsed[i]) * parsed[i];
  if (!(squared > 0.0)) throw parse_error(0, "connect point rotation must not be zero");
  if (std::equal(parsed, parsed + 4, out)) return;
  const double length = std::sqrt(squared);
  for (std::size_t i = 0; i < 4; ++i) out[i] = static_cast<float>(parsed[i] / length);
}

void only_keys(const nlohmann::json& raw, std::initializer_list<std::string_view> allowed) {
  for (const auto& item : raw.items()) {
    if (std::find(allowed.begin(), allowed.end(), item.key()) == allowed.end()) {
      throw parse_error(0, "connect point value has no field '" + item.key() + "'");
    }
  }
}

ConnectPoint point_value(const nlohmann::json& raw) {
  if (!raw.is_object()) throw parse_error(0, "connect point add needs an object value");
  only_keys(raw, {"parent", "name", "rotation", "translation", "scale"});
  ConnectPoint point;
  if (raw.contains("parent")) point.parent = text_value(raw.at("parent"), "parent");
  if (raw.contains("name")) point.name = text_value(raw.at("name"), "name");
  if (raw.contains("rotation")) float_rotation(raw.at("rotation"), "rotation", point.rotation);
  if (raw.contains("translation")) float_array(raw.at("translation"), "translation", point.translation, 3);
  if (raw.contains("scale")) point.scale = finite_float(raw.at("scale"), "scale");
  return point;
}

std::size_t index_of(const nlohmann::json& op, std::size_t limit, std::uint32_t block) {
  if (!op.contains("index") || !op.at("index").is_number_integer()) {
    throw parse_error(0, "connect point op needs an integer index");
  }
  const auto raw = op.at("index").get<std::int64_t>();
  if (raw < 0 || static_cast<std::uint64_t>(raw) >= limit) {
    throw parse_error(0, "connect point index " + std::to_string(raw) + " is out of range for block " +
                             std::to_string(block));
  }
  return static_cast<std::size_t>(raw);
}

std::size_t insert_index_of(const nlohmann::json& op, std::size_t size, std::uint32_t block) {
  return op.contains("index") ? index_of(op, size + 1, block) : size;
}

bool stored_in_block(const NifFile& nif, std::uint32_t block, std::string_view parent) {
  const auto stored = read_connect_parents(nif, block);
  return std::any_of(stored.points.begin(), stored.points.end(),
                     [&](const ConnectPoint& point) { return point.parent == parent; });
}

void apply_parents_op(const NifFile& nif, std::uint32_t block, ConnectParents& value, const nlohmann::json& op) {
  const auto action = text_of(op, "op");
  if (action == "add") {
    auto point = point_value(value_of(op));
    connect_detail::require_parent_node(nif, block, point.parent, false);
    const auto index = insert_index_of(op, value.points.size(), block);
    value.points.insert(value.points.begin() + static_cast<std::ptrdiff_t>(index), std::move(point));
    return;
  }
  if (action == "remove") {
    const auto index = index_of(op, value.points.size(), block);
    value.points.erase(value.points.begin() + static_cast<std::ptrdiff_t>(index));
    return;
  }
  if (action != "set") throw parse_error(0, "connect point op '" + action + "' is not add, remove or set");
  auto& point = value.points[index_of(op, value.points.size(), block)];
  const auto field = text_of(op, "field");
  const auto& raw = value_of(op);
  if (field == "parent") {
    auto parent = text_value(raw, field);
    if (parent != point.parent) {
      connect_detail::require_parent_node(nif, block, parent, stored_in_block(nif, block, parent));
    }
    point.parent = std::move(parent);
  } else if (field == "name") {
    point.name = text_value(raw, field);
  } else if (field == "rotation") {
    float_rotation(raw, field, point.rotation);
  } else if (field == "translation") {
    float_array(raw, field, point.translation, 3);
  } else if (field == "scale") {
    point.scale = finite_float(raw, field);
  } else {
    throw parse_error(0, "connect point field '" + field + "' is not editable");
  }
}

void apply_children_op(std::uint32_t block, ConnectChildren& value, const nlohmann::json& op) {
  const auto action = text_of(op, "op");
  if (action == "add") {
    const auto index = insert_index_of(op, value.names.size(), block);
    value.names.insert(value.names.begin() + static_cast<std::ptrdiff_t>(index), text_value(value_of(op), "name"));
    return;
  }
  if (action == "remove") {
    const auto index = index_of(op, value.names.size(), block);
    value.names.erase(value.names.begin() + static_cast<std::ptrdiff_t>(index));
    return;
  }
  if (action != "set") throw parse_error(0, "connect point op '" + action + "' is not add, remove or set");
  const auto field = text_of(op, "field");
  if (field == "skinned") {
    const auto& raw = value_of(op);
    if (!raw.is_boolean()) throw parse_error(0, "connect point field 'skinned' needs true or false");
    value.skinned = raw.get<bool>();
  } else if (field == "name") {
    value.names[index_of(op, value.names.size(), block)] = text_value(value_of(op), field);
  } else {
    throw parse_error(0, "connect point field '" + field + "' is not editable");
  }
}

}

std::vector<std::byte> apply_connect_point_edits_json(const NifFile& nif, std::string_view text) {
  std::map<std::uint32_t, ConnectParents> parents;
  std::map<std::uint32_t, ConnectChildren> children;
  for (const auto& op : parse_ops(text)) {
    const auto block = block_of(op);
    if (block >= nif.blocks().size()) {
      throw parse_error(0, "connect point op targets block " + std::to_string(block) + ", which is not in the file");
    }
    const auto& info = nif.blocks()[block];
    if (info.type == k_connect_parents_type) {
      auto found = parents.find(block);
      if (found == parents.end()) found = parents.emplace(block, read_connect_parents(nif, block)).first;
      apply_parents_op(nif, block, found->second, op);
    } else if (info.type == k_connect_children_type) {
      auto found = children.find(block);
      if (found == children.end()) found = children.emplace(block, read_connect_children(nif, block)).first;
      apply_children_op(block, found->second, op);
    } else {
      throw parse_error(info.offset, "block " + std::to_string(block) + " is " + info.type +
                                         ", not a connect point block");
    }
  }
  auto model = write_detail::load_model(nif);
  for (const auto& [block, value] : parents) model.blocks[block] = connect_detail::encode_parents(nif, block, value);
  for (const auto& [block, value] : children) model.blocks[block] = connect_detail::encode_children(nif, block, value);
  auto bytes = write_detail::serialize(model);
  read_nif(bytes);
  return bytes;
}

}
