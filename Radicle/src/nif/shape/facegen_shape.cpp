#include "customization_remap_internal.hpp"
#include "../nif_internal.hpp"
#include "fo4/nif/shape/shape_mesh.hpp"
#include "shape_ops_internal.hpp"

#include <bit>
#include <iterator>
#include <limits>
#include <map>
#include <nlohmann/json.hpp>
#include <numbers>
#include <unordered_map>

// --- customization_remap.cpp ---
namespace fo4::nif {
namespace {

constexpr std::string_view k_binary_extra = "NiBinaryExtraData";
constexpr float k_sum_tolerance = 0.01f;
constexpr std::size_t k_problem_limit = 64;

struct Owned {
  std::int32_t remap{-1};
  std::int32_t new_bones{-1};
};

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

std::uint32_t le32(const std::byte* at) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) value |= std::to_integer<std::uint32_t>(at[i]) << (8U * i);
  return value;
}

Owned owned_blocks(const NifFile& nif, std::uint32_t shape) {
  if (shape >= nif.blocks().size() || !is_shape_block_type(nif.blocks()[shape].type)) {
    throw std::invalid_argument("the remap data is read from a tri-shape block");
  }
  auto cursor = detail::block_cursor(nif, shape);
  cursor.read_i32();
  const auto count = cursor.read_u32();
  if (static_cast<std::size_t>(count) > cursor.remaining() / 4) {
    throw parse_error(cursor.absolute_offset(), "extra-data list runs past the end of its block");
  }
  Owned owned;
  for (std::uint32_t i = 0; i < count; ++i) {
    const auto ref = cursor.read_i32();
    if (ref < 0 || static_cast<std::size_t>(ref) >= nif.blocks().size()) continue;
    if (nif.blocks()[static_cast<std::size_t>(ref)].type != k_binary_extra) continue;
    auto extra = detail::block_cursor(nif, static_cast<std::uint32_t>(ref));
    const auto name_index = extra.read_i32();
    if (name_index < 0 || static_cast<std::size_t>(name_index) >= nif.strings().size()) continue;
    const auto& name = nif.strings()[static_cast<std::size_t>(name_index)];
    if (name == k_customization_remap_name) {
      if (owned.remap >= 0) throw parse_error(cursor.absolute_offset(), "the shape lists CustomizationRemapData twice");
      owned.remap = ref;
    } else if (name == k_customization_remap_new_bones_name) {
      if (owned.new_bones >= 0) {
        throw parse_error(cursor.absolute_offset(), "the shape lists CustomizationRemapNewBonesData twice");
      }
      owned.new_bones = ref;
    }
  }
  return owned;
}

std::span<const std::byte> payload_of(const NifFile& nif, std::int32_t block) {
  auto cursor = detail::block_cursor(nif, static_cast<std::uint32_t>(block));
  cursor.read_i32();
  const auto size = cursor.read_u32();
  if (static_cast<std::size_t>(size) > cursor.remaining()) {
    throw parse_error(cursor.absolute_offset(), "binary extra data runs past the end of its block");
  }
  return cursor.read_bytes(size);
}

void replace_payload(write_detail::Model& model, std::int32_t block, const write_detail::Bytes& data) {
  auto& bytes = model.blocks[static_cast<std::size_t>(block)];
  write_detail::Bytes out(bytes.begin(), bytes.begin() + 4);
  write_detail::append_int(out, static_cast<std::uint32_t>(data.size()));
  out.insert(out.end(), data.begin(), data.end());
  bytes = std::move(out);
}

RemapRecord decode_record(const std::byte* at) {
  RemapRecord record;
  for (std::size_t k = 0; k < 4; ++k) {
    const auto bits = static_cast<std::uint16_t>(std::to_integer<std::uint32_t>(at[2 * k]) |
                                                 (std::to_integer<std::uint32_t>(at[2 * k + 1]) << 8U));
    record.weight[k] = half_to_float(bits);
    record.bone[k] = std::to_integer<std::uint8_t>(at[8 + k]);
  }
  return record;
}

write_detail::Bytes encode_records(const std::vector<RemapRecord>& records) {
  write_detail::Bytes out;
  for (std::size_t v = 0; v < records.size(); ++v) {
    for (const float weight : records[v].weight) {
      if (!std::isfinite(weight) || weight < 0.0f || weight > 1.0f) {
        throw std::invalid_argument("remap record " + std::to_string(v) + " has an invalid weight");
      }
    }
    remap_detail::append_record(out, records[v]);
  }
  return out;
}

write_detail::Bytes encode_new_bones(const std::vector<RemapNewBone>& new_bones) {
  write_detail::Bytes out;
  for (const auto& bone : new_bones) out.insert(out.end(), bone.raw.begin(), bone.raw.end());
  return out;
}

std::uint16_t type_index(write_detail::Model& model, std::string_view type) {
  auto found = std::find(model.block_types.begin(), model.block_types.end(), std::string(type));
  if (found == model.block_types.end()) {
    model.block_types.emplace_back(type);
    found = model.block_types.end() - 1;
  }
  return static_cast<std::uint16_t>(found - model.block_types.begin());
}

std::uint32_t append_block(write_detail::Model& model, std::string_view type, write_detail::Bytes bytes) {
  model.blocks.push_back(std::move(bytes));
  model.block_type_index.push_back(type_index(model, type));
  return static_cast<std::uint32_t>(model.blocks.size() - 1);
}

void add_extra_ref(write_detail::Model& model, std::uint32_t shape, std::uint32_t extra) {
  auto& bytes = model.blocks[shape];
  if (bytes.size() < 8) throw parse_error(0, "shape block is shorter than its extra-data list");
  const auto count = write_detail::read_int<std::uint32_t>(bytes, 4);
  const auto at = 8 + 4 * static_cast<std::size_t>(count);
  if (at > bytes.size()) throw parse_error(0, "extra-data list runs past the end of its shape block");
  write_detail::Bytes ref;
  write_detail::append_int(ref, static_cast<std::int32_t>(extra));
  bytes.insert(bytes.begin() + static_cast<std::ptrdiff_t>(at), ref.begin(), ref.end());
  write_detail::write_int(bytes, 4, count + 1);
}

void add_binary_extra(write_detail::Model& model, std::uint32_t shape, std::string_view name,
                      const write_detail::Bytes& data) {
  write_detail::Bytes block;
  write_detail::append_int(block, write_detail::intern_string(model, std::string(name)));
  write_detail::append_int(block, static_cast<std::uint32_t>(data.size()));
  block.insert(block.end(), data.begin(), data.end());
  add_extra_ref(model, shape, append_block(model, k_binary_extra, std::move(block)));
}

}

std::string remap_new_bone_name(const RemapNewBone& bone) {
  std::string name;
  for (std::size_t i = 0; i < k_remap_new_bone_name_bytes; ++i) {
    const auto ch = std::to_integer<unsigned char>(bone.raw[i]);
    if (ch == 0) break;
    name.push_back(static_cast<char>(ch));
  }
  return name;
}

std::array<float, 16> remap_new_bone_matrix(const RemapNewBone& bone) {
  std::array<float, 16> matrix{};
  for (std::size_t i = 0; i < matrix.size(); ++i) {
    matrix[i] = std::bit_cast<float>(le32(bone.raw.data() + k_remap_new_bone_matrix_at + 4 * i));
  }
  return matrix;
}

void set_remap_new_bone_matrix(RemapNewBone& bone, const std::array<float, 16>& matrix) {
  for (std::size_t i = 0; i < matrix.size(); ++i) {
    const auto bits = std::bit_cast<std::uint32_t>(matrix[i]);
    for (std::size_t k = 0; k < 4; ++k) {
      bone.raw[k_remap_new_bone_matrix_at + 4 * i + k] = static_cast<std::byte>((bits >> (8U * k)) & 0xFFU);
    }
  }
}

CustomizationRemap read_customization_remap(const NifFile& nif, std::uint32_t shape) {
  const auto owned = owned_blocks(nif, shape);
  CustomizationRemap remap;
  remap.remap_block = owned.remap;
  remap.new_bones_block = owned.new_bones;
  if (owned.remap >= 0) {
    const auto data = payload_of(nif, owned.remap);
    const auto offset = nif.blocks()[static_cast<std::size_t>(owned.remap)].offset;
    if (data.size() % k_remap_record_bytes != 0) {
      throw parse_error(offset, "CustomizationRemapData is not a whole number of 12-byte records");
    }
    remap.records.resize(data.size() / k_remap_record_bytes);
    for (std::size_t v = 0; v < remap.records.size(); ++v) {
      remap.records[v] = decode_record(data.data() + v * k_remap_record_bytes);
    }
  }
  if (owned.new_bones >= 0) {
    const auto data = payload_of(nif, owned.new_bones);
    if (data.size() % k_remap_new_bone_bytes != 0) {
      throw parse_error(nif.blocks()[static_cast<std::size_t>(owned.new_bones)].offset,
                        "CustomizationRemapNewBonesData is not a whole number of 208-byte entries");
    }
    remap.new_bones.resize(data.size() / k_remap_new_bone_bytes);
    for (std::size_t i = 0; i < remap.new_bones.size(); ++i) {
      std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(i * k_remap_new_bone_bytes), k_remap_new_bone_bytes,
                  remap.new_bones[i].raw.begin());
    }
  }
  return remap;
}

std::vector<std::byte> write_customization_remap(const NifFile& nif, std::uint32_t shape,
                                                 const CustomizationRemap& remap) {
  const auto owned = owned_blocks(nif, shape);
  if (owned.remap < 0) throw std::invalid_argument("the shape owns no CustomizationRemapData block to replace");
  if (!remap.new_bones.empty() && owned.new_bones < 0) {
    throw std::invalid_argument("the shape owns no CustomizationRemapNewBonesData block to replace");
  }
  const auto vertices = read_shape(nif, shape).verts.size() / 3;
  if (remap.records.size() != vertices) {
    throw std::invalid_argument("the remap needs one record per vertex");
  }
  const auto records = encode_records(remap.records);
  auto model = write_detail::load_model(nif);
  replace_payload(model, owned.remap, records);
  if (owned.new_bones >= 0 && (!remap.new_bones.empty() || remap.new_bones_block >= 0)) {
    replace_payload(model, owned.new_bones, encode_new_bones(remap.new_bones));
  }
  return write_detail::serialize(model);
}

std::vector<std::byte> create_customization_remap(const NifFile& nif, std::uint32_t shape,
                                                  const CustomizationRemap& remap) {
  const auto owned = owned_blocks(nif, shape);
  const bool records = !remap.records.empty();
  const bool bones = !remap.new_bones.empty();
  if (!records && !bones) throw std::invalid_argument("there is no remap data to create");
  if (records && owned.remap >= 0) {
    throw std::invalid_argument("the shape already owns a CustomizationRemapData block");
  }
  if (bones && owned.new_bones >= 0) {
    throw std::invalid_argument("the shape already owns a CustomizationRemapNewBonesData block");
  }
  if (records && remap.records.size() != read_shape(nif, shape).verts.size() / 3) {
    throw std::invalid_argument("the remap needs one record per vertex");
  }
  auto model = write_detail::load_model(nif);
  if (records) add_binary_extra(model, shape, k_customization_remap_name, encode_records(remap.records));
  if (bones) add_binary_extra(model, shape, k_customization_remap_new_bones_name, encode_new_bones(remap.new_bones));
  auto out = write_detail::serialize(model);
  read_nif(out);
  return out;
}

std::vector<std::string> validate_customization_remap(const CustomizationRemap& remap, std::size_t skin_bone_count,
                                                      std::size_t vertex_count) {
  std::vector<std::string> problems;
  std::size_t more = 0;
  const auto report = [&problems, &more](std::string text) {
    if (problems.size() < k_problem_limit) {
      problems.push_back(std::move(text));
    } else {
      ++more;
    }
  };
  const auto bones = skin_bone_count + remap.new_bones.size();
  if (remap.remap_block >= 0 && remap.records.size() != vertex_count) {
    report("CustomizationRemapData holds " + std::to_string(remap.records.size()) + " records for " +
           std::to_string(vertex_count) + " vertices");
  }
  for (std::size_t v = 0; v < remap.records.size(); ++v) {
    const auto& record = remap.records[v];
    float sum = 0.0f;
    bool valid = true;
    for (std::size_t k = 0; k < 4; ++k) {
      if (!std::isfinite(record.weight[k]) || record.weight[k] < 0.0f) {
        valid = false;
        continue;
      }
      sum += record.weight[k];
      if (record.weight[k] > 0.0f && record.bone[k] >= bones) {
        report("record " + std::to_string(v) + " names index " + std::to_string(record.bone[k]) + ", past " +
               std::to_string(bones) + " bones");
      }
    }
    if (!valid) {
      report("record " + std::to_string(v) + " has a negative or non-finite weight");
    } else if (!(std::fabs(sum - 1.0f) <= k_sum_tolerance)) {
      report("record " + std::to_string(v) + " weights sum to " + std::to_string(sum));
    }
  }
  if (more != 0) problems.push_back("and " + std::to_string(more) + " more");
  return problems;
}

std::vector<RemapRecord> reindex_remap_records(std::span<const RemapRecord> records,
                                               std::span<const std::int32_t> source_of_vertex) {
  std::vector<RemapRecord> out;
  out.reserve(source_of_vertex.size());
  for (std::size_t v = 0; v < source_of_vertex.size(); ++v) {
    const auto source = source_of_vertex[v];
    if (source < 0 || static_cast<std::size_t>(source) >= records.size()) {
      throw std::invalid_argument("vertex " + std::to_string(v) + " names no source record of the remap");
    }
    out.push_back(records[static_cast<std::size_t>(source)]);
  }
  return out;
}

namespace remap_detail {

void append_record(write_detail::Bytes& out, const RemapRecord& record) {
  for (const float weight : record.weight) write_detail::append_int(out, write_detail::half_bits(weight));
  for (const auto bone : record.bone) out.push_back(std::byte{bone});
}

RemapRecord record_at(const write_detail::Bytes& bytes, std::size_t at) {
  if (at > bytes.size() || bytes.size() - at < k_remap_record_bytes) {
    throw std::invalid_argument("a remap record runs past its vertex");
  }
  return decode_record(bytes.data() + at);
}

void store_records(write_detail::Model& model, std::int32_t block, std::span<const RemapRecord> records) {
  write_detail::Bytes data;
  for (const auto& record : records) append_record(data, record);
  replace_payload(model, block, data);
}

std::int32_t clone_extra(write_detail::Model& model, std::uint32_t shape, std::int32_t block) {
  const auto source = static_cast<std::size_t>(block);
  auto copy = model.blocks[source];
  const auto type = model.block_type_index[source];
  model.blocks.push_back(std::move(copy));
  model.block_type_index.push_back(type);
  const auto added = static_cast<std::int32_t>(model.blocks.size() - 1);
  auto& bytes = model.blocks[shape];
  const auto count = write_detail::read_int<std::uint32_t>(bytes, 4);
  for (std::size_t i = 0; i < count; ++i) {
    const auto at = 8 + 4 * i;
    if (write_detail::read_int<std::int32_t>(bytes, at) != block) continue;
    write_detail::write_int(bytes, at, added);
    return added;
  }
  throw std::invalid_argument("the shape does not list the extra-data block it should copy");
}

std::optional<std::string> load_for_op(const NifFile& nif, std::uint32_t shape, CustomizationRemap& remap) {
  try {
    remap = read_customization_remap(nif, shape);
  } catch (const parse_error& error) {
    return std::string("its remap data cannot be read: ") + error.what();
  }
  if (remap.remap_block < 0) {
    remap.records.clear();
    return std::nullopt;
  }
  for (std::uint32_t other = 0; other < nif.blocks().size(); ++other) {
    if (other == shape || !is_shape_block_type(nif.blocks()[other].type)) continue;
    try {
      if (owned_blocks(nif, other).remap == remap.remap_block) {
        return "its CustomizationRemapData block is shared with shape block " + std::to_string(other);
      }
    } catch (const parse_error&) {
      continue;
    }
  }
  const auto vertices = read_shape(nif, shape).verts.size() / 3;
  if (remap.records.size() != vertices) {
    return "its CustomizationRemapData holds " + std::to_string(remap.records.size()) + " records for " +
           std::to_string(vertices) + " vertices, so a vertex-count change cannot follow it";
  }
  for (const auto& record : remap.records) {
    for (const float weight : record.weight) {
      if (!std::isfinite(weight)) return std::string("its CustomizationRemapData holds a non-finite weight");
    }
  }
  return std::nullopt;
}

}

}

// --- facegen_bones.cpp ---
namespace fo4::nif {
namespace {

constexpr std::string_view k_skin_prefix = "skin_";
constexpr std::string_view k_skin_bone_prefix = "skin_bone_";

struct Aff {
  std::array<double, 9> r{1, 0, 0, 0, 1, 0, 0, 0, 1};
  std::array<double, 3> t{};
};

Aff mul(const Aff& a, const Aff& b) {
  Aff out;
  for (std::size_t i = 0; i < 3; ++i) {
    for (std::size_t j = 0; j < 3; ++j) out.r[3 * i + j] = a.r[3 * i] * b.r[j] + a.r[3 * i + 1] * b.r[3 + j] + a.r[3 * i + 2] * b.r[6 + j];
    out.t[i] = a.r[3 * i] * b.t[0] + a.r[3 * i + 1] * b.t[1] + a.r[3 * i + 2] * b.t[2] + a.t[i];
  }
  return out;
}

Aff inverse(const Aff& a) {
  const auto& m = a.r;
  const double c00 = m[4] * m[8] - m[5] * m[7];
  const double c01 = m[5] * m[6] - m[3] * m[8];
  const double c02 = m[3] * m[7] - m[4] * m[6];
  const double det = m[0] * c00 + m[1] * c01 + m[2] * c02;
  if (std::abs(det) < 1e-12) throw std::invalid_argument("a face bone transform is singular");
  Aff out;
  out.r = {c00 / det, (m[2] * m[7] - m[1] * m[8]) / det, (m[1] * m[5] - m[2] * m[4]) / det,
           c01 / det, (m[0] * m[8] - m[2] * m[6]) / det, (m[2] * m[3] - m[0] * m[5]) / det,
           c02 / det, (m[1] * m[6] - m[0] * m[7]) / det, (m[0] * m[4] - m[1] * m[3]) / det};
  for (std::size_t i = 0; i < 3; ++i) out.t[i] = -(out.r[3 * i] * a.t[0] + out.r[3 * i + 1] * a.t[1] + out.r[3 * i + 2] * a.t[2]);
  return out;
}

Aff from_transform(const Transform& x) {
  Aff out;
  for (std::size_t i = 0; i < 9; ++i) out.r[i] = static_cast<double>(x.r[i]) * static_cast<double>(x.s);
  for (std::size_t i = 0; i < 3; ++i) out.t[i] = x.t[i];
  return out;
}

Aff euler_xyz(const double degrees[3]) {
  const double radians = std::numbers::pi / 180.0;
  const double cx = std::cos(degrees[0] * radians), sx = std::sin(degrees[0] * radians);
  const double cy = std::cos(degrees[1] * radians), sy = std::sin(degrees[1] * radians);
  const double cz = std::cos(degrees[2] * radians), sz = std::sin(degrees[2] * radians);
  Aff x, y, z;
  x.r = {1, 0, 0, 0, cx, -sx, 0, sx, cx};
  y.r = {cy, 0, sy, 0, 1, 0, -sy, 0, cy};
  z.r = {cz, -sz, 0, sz, cz, 0, 0, 0, 1};
  return mul(mul(x, y), z);
}

double interpolate(double value, float minimum, float maximum) {
  return value >= 0.0 ? value * maximum : -value * minimum;
}

FaceBoneAxes read_axes(const nlohmann::json& limits) {
  FaceBoneAxes out;
  const auto read = [&limits](const char* key, float (&dest)[3]) {
    const auto& value = limits.at(key);
    dest[0] = value.at("x").get<float>();
    dest[1] = value.at("y").get<float>();
    dest[2] = value.at("z").get<float>();
  };
  read("Position", out.position);
  read("Rotation", out.rotation);
  read("Scale", out.scale);
  return out;
}

struct Rig {
  std::vector<std::int32_t> parent;
  std::vector<Aff> rest_local;
};

Aff nif_world(const NifFile& nif, std::size_t node) {
  Aff world = from_transform(nif.nodes()[node].local);
  for (auto parent = nif.nodes()[node].parent; parent >= 0; parent = nif.nodes()[static_cast<std::size_t>(parent)].parent) {
    world = mul(from_transform(nif.nodes()[static_cast<std::size_t>(parent)].local), world);
  }
  return world;
}

Rig build_rig(const NifFile& rig, const NifFile& skeleton) {
  const auto& nodes = rig.nodes();
  std::unordered_map<std::string, std::size_t> by_name;
  for (std::size_t i = 0; i < nodes.size(); ++i) by_name[nodes[i].name] = i;
  std::unordered_map<std::string, std::string> skeleton_parent;
  for (const auto& node : skeleton.nodes()) {
    if (node.parent >= 0) skeleton_parent[node.name] = skeleton.nodes()[static_cast<std::size_t>(node.parent)].name;
  }
  Rig out;
  out.parent.assign(nodes.size(), -1);
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    out.parent[i] = nodes[i].parent;
    if (!nodes[i].name.starts_with(k_skin_bone_prefix)) continue;
    const auto named = skeleton_parent.find(nodes[i].name);
    if (named == skeleton_parent.end()) continue;
    const auto found = by_name.find(named->second);
    if (found != by_name.end()) out.parent[i] = static_cast<std::int32_t>(found->second);
  }
  std::vector<Aff> world;
  for (std::size_t i = 0; i < nodes.size(); ++i) world.push_back(nif_world(rig, i));
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    const auto parent = out.parent[i];
    out.rest_local.push_back(parent >= 0 ? mul(inverse(world[static_cast<std::size_t>(parent)]), world[i]) : world[i]);
  }
  return out;
}

std::vector<Aff> world_of(const Rig& rig, const std::vector<Aff>& local) {
  const std::size_t count = local.size();
  std::vector<Aff> world(count);
  std::vector<std::uint8_t> done(count, 0);
  for (std::size_t start = 0; start < count; ++start) {
    std::vector<std::size_t> chain;
    for (auto at = static_cast<std::int32_t>(start); at >= 0 && done[static_cast<std::size_t>(at)] == 0;
         at = rig.parent[static_cast<std::size_t>(at)]) {
      if (chain.size() > count) throw std::invalid_argument("the face bone hierarchy has a cycle");
      chain.push_back(static_cast<std::size_t>(at));
    }
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
      const auto parent = rig.parent[*it];
      world[*it] = parent >= 0 ? mul(world[static_cast<std::size_t>(parent)], local[*it]) : local[*it];
      done[*it] = 1;
    }
  }
  return world;
}

}  // namespace

std::vector<FaceBoneRegion> parse_face_bone_regions(std::string_view json) {
  std::vector<FaceBoneRegion> out;
  try {
    const auto parsed = nlohmann::json::parse(json.begin(), json.end());
    if (!parsed.is_array()) throw std::invalid_argument("facial bone region table: the top level is not an array");
    for (const auto& region : parsed) {
      FaceBoneRegion entry;
      entry.id = region.at("ID").get<std::uint32_t>();
      for (const auto& bone : region.at("BonesA")) {
        entry.bones.push_back({bone.at("Bone").get<std::string>(), read_axes(bone.at("Minima")), read_axes(bone.at("Maxima"))});
      }
      out.push_back(std::move(entry));
    }
  } catch (const nlohmann::json::exception& error) {
    throw std::invalid_argument(std::string("facial bone region table: ") + error.what());
  }
  return out;
}

std::optional<std::vector<float>> apply_face_bones(const NifFile& rig_nif, std::uint32_t shape_block, const NifFile& skeleton,
                                                   std::span<const FaceBoneRegion> regions,
                                                   std::span<const FaceBoneMorph> morphs, float intensity,
                                                   std::span<const float> positions) {
  const auto shape = read_shape(rig_nif, shape_block);
  const std::size_t vertices = shape.verts.size() / 3;
  if (shape.bones.empty() || shape.weights.size() != vertices * 4 || shape.bone_indices.size() != vertices * 4) {
    throw std::invalid_argument("the face bone rig shape has no skin weights");
  }
  if (positions.size() != shape.verts.size()) throw std::invalid_argument("the face bone rig shape has a different vertex count");

  const auto rig = build_rig(rig_nif, skeleton);
  std::unordered_map<std::string, std::size_t> by_name;
  for (std::size_t i = 0; i < rig_nif.nodes().size(); ++i) by_name[rig_nif.nodes()[i].name] = i;
  std::unordered_map<std::uint32_t, const FaceBoneRegion*> table;
  for (const auto& region : regions) table[region.id] = &region;

  auto local = rig.rest_local;
  bool moved = false;
  for (const auto& morph : morphs) {
    const auto region = table.find(morph.region);
    if (region == table.end()) continue;
    double v[7];
    for (std::size_t k = 0; k < 7; ++k) v[k] = static_cast<double>(morph.values[k]) * static_cast<double>(intensity);
    for (const auto& limit : region->second->bones) {
      const auto found = by_name.find(std::string(k_skin_prefix) + limit.bone);
      if (found == by_name.end()) continue;
      double dp[3], dr[3], ds[3];
      for (std::size_t k = 0; k < 3; ++k) {
        dp[k] = interpolate(v[k], limit.minima.position[k], limit.maxima.position[k]);
        dr[k] = -interpolate(v[3 + k], limit.minima.rotation[k], limit.maxima.rotation[k]);
        ds[k] = interpolate(v[6], limit.minima.scale[k], limit.maxima.scale[k]);
      }
      auto& bone = local[found->second];
      for (std::size_t i = 0; i < 3; ++i) bone.t[i] += bone.r[3 * i] * dp[0] + bone.r[3 * i + 1] * dp[1] + bone.r[3 * i + 2] * dp[2];
      bone.r = mul(Aff{bone.r, {}}, euler_xyz(dr)).r;
      for (std::size_t i = 0; i < 3; ++i) {
        for (std::size_t j = 0; j < 3; ++j) bone.r[3 * i + j] *= 1.0 + ds[j];
      }
      moved = true;
    }
  }
  if (!moved) return std::nullopt;

  const auto world = world_of(rig, local);
  const auto rest_world = world_of(rig, rig.rest_local);
  std::vector<Aff> delta(shape.bones.size());
  for (std::size_t k = 0; k < shape.bones.size(); ++k) {
    const auto node = rig_nif.node_for_block(static_cast<std::uint32_t>(shape.bones[k].block));
    if (node < 0) continue;
    Transform data;
    std::copy(std::begin(shape.bones[k].rotation), std::end(shape.bones[k].rotation), std::begin(data.r));
    std::copy(std::begin(shape.bones[k].translation), std::end(shape.bones[k].translation), std::begin(data.t));
    data.s = shape.bones[k].scale;
    const auto bind = from_transform(data);
    const auto now = mul(world[static_cast<std::size_t>(node)], bind);
    const auto rest = mul(rest_world[static_cast<std::size_t>(node)], bind);
    for (std::size_t i = 0; i < 9; ++i) delta[k].r[i] = now.r[i] - rest.r[i];
    for (std::size_t i = 0; i < 3; ++i) delta[k].t[i] = now.t[i] - rest.t[i];
  }

  std::vector<float> out(positions.begin(), positions.end());
  for (std::size_t v = 0; v < vertices; ++v) {
    const double x[3] = {positions[3 * v], positions[3 * v + 1], positions[3 * v + 2]};
    for (std::size_t j = 0; j < 4; ++j) {
      const double weight = shape.weights[4 * v + j];
      if (weight == 0.0) continue;
      const auto& d = delta[shape.bone_indices[4 * v + j]];
      for (std::size_t i = 0; i < 3; ++i) {
        out[3 * v + i] += static_cast<float>(weight * (d.r[3 * i] * x[0] + d.r[3 * i + 1] * x[1] + d.r[3 * i + 2] * x[2] + d.t[i]));
      }
    }
  }
  return out;
}

}  // namespace fo4::nif

// --- facegen_shape.cpp ---
namespace fo4::nif {
namespace {

using write_detail::write_int;

constexpr std::size_t k_axes = 3;
constexpr std::size_t k_descriptor_high_back = 14;
constexpr std::uint32_t k_facegen_bit = 1U << 9;
constexpr float k_inside_slack = -1e-5f;

using shape_detail::Vec3;

Vec3 at(std::span<const float> flat, std::size_t v) { return {flat[v * 3], flat[v * 3 + 1], flat[v * 3 + 2]}; }

float corner_angle(const Vec3& a, const Vec3& b) {
  const float length = std::sqrt(shape_detail::dot(a, a) * shape_detail::dot(b, b));
  return length > 0.0f ? std::acos(std::clamp(shape_detail::dot(a, b) / length, -1.0f, 1.0f)) : 0.0f;
}

std::vector<Vec3> welded_normals(std::span<const float> positions, std::span<const std::uint16_t> tris,
                                 const std::vector<std::uint32_t>& point, std::size_t points) {
  using shape_detail::cross;
  using shape_detail::sub;
  std::vector<Vec3> sum(points, Vec3{});
  for (std::size_t f = 0; f + 2 < tris.size(); f += 3) {
    const std::array<Vec3, 3> p{at(positions, tris[f]), at(positions, tris[f + 1]), at(positions, tris[f + 2])};
    const Vec3 face = cross(sub(p[1], p[0]), sub(p[2], p[0]));
    if (shape_detail::dot(face, face) <= 0.0f) continue;
    const Vec3 n = shape_detail::unit(face);
    for (std::size_t k = 0; k < 3; ++k) {
      const float angle = corner_angle(sub(p[(k + 1) % 3], p[k]), sub(p[(k + 2) % 3], p[k]));
      sum[point[tris[f + k]]] = shape_detail::add(sum[point[tris[f + k]]], shape_detail::scale(n, angle));
    }
  }
  std::vector<Vec3> out(positions.size() / 3, Vec3{});
  for (std::size_t v = 0; v < out.size(); ++v) {
    const auto& n = sum[point[v]];
    if (shape_detail::dot(n, n) > 0.0f) out[v] = shape_detail::unit(n);
  }
  return out;
}

}

std::vector<std::byte> write_shape_positions(const NifFile& nif, std::uint32_t block, std::span<const float> positions) {
  if (block >= nif.blocks().size() || !is_shape_block_type(nif.blocks()[block].type)) {
    throw std::invalid_argument("block " + std::to_string(block) + " is not a tri-shape");
  }
  const auto layout = shape_detail::read_layout(nif, block);
  if (positions.size() != layout.vertex_count * k_axes) {
    throw std::invalid_argument("the position count does not match the shape's vertex count");
  }
  auto model = write_detail::load_model(nif);
  auto& bytes = model.blocks[block];
  for (std::size_t v = 0; v < layout.vertex_count; ++v) {
    const auto vertex = layout.vertices_at + v * layout.stride;
    for (std::size_t k = 0; k < k_axes; ++k) {
      const float value = positions[v * k_axes + k];
      if (layout.full) {
        write_int(bytes, vertex + k * 4, std::bit_cast<std::uint32_t>(value));
      } else {
        write_int(bytes, vertex + k * 2, write_detail::half_bits_even(value));
      }
    }
  }
  return write_detail::serialize(model);
}

MorphNormalField rasterize_morph_normals(std::span<const float> base, std::span<const float> morphed, std::span<const float> uvs,
                                         std::span<const std::uint16_t> tris, int size) {
  const auto vertices = base.size() / k_axes;
  if (base.size() % k_axes != 0 || morphed.size() != base.size() || uvs.size() != vertices * 2 || tris.size() % 3 != 0 || size <= 0) {
    throw std::invalid_argument("the morph normal inputs do not describe one triangle mesh");
  }
  if (std::any_of(tris.begin(), tris.end(), [&](std::uint16_t index) { return index >= vertices; })) {
    throw std::invalid_argument("a triangle names a vertex the mesh lacks");
  }
  std::map<Vec3, std::uint32_t> point_of;
  std::vector<std::uint32_t> point(vertices);
  for (std::size_t v = 0; v < vertices; ++v) {
    point[v] = point_of.try_emplace(at(base, v), static_cast<std::uint32_t>(point_of.size())).first->second;
  }
  const auto base_normals = welded_normals(base, tris, point, point_of.size());
  const auto morphed_normals = welded_normals(morphed, tris, point, point_of.size());

  MorphNormalField field;
  field.size = size;
  field.base.assign(static_cast<std::size_t>(size) * size * k_axes, 0.0f);
  field.morphed = field.base;
  for (std::size_t f = 0; f < tris.size(); f += 3) {
    const std::array<std::size_t, 3> v{tris[f], tris[f + 1], tris[f + 2]};
    std::array<float, 3> x{};
    std::array<float, 3> y{};
    for (std::size_t k = 0; k < 3; ++k) {
      x[k] = uvs[v[k] * 2] * static_cast<float>(size) - 0.5f;
      y[k] = uvs[v[k] * 2 + 1] * static_cast<float>(size) - 0.5f;
    }
    const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    if (area == 0.0f) continue;
    const int x0 = std::max(0, static_cast<int>(std::floor(*std::min_element(x.begin(), x.end()))));
    const int x1 = std::min(size - 1, static_cast<int>(std::ceil(*std::max_element(x.begin(), x.end()))));
    const int y0 = std::max(0, static_cast<int>(std::floor(*std::min_element(y.begin(), y.end()))));
    const int y1 = std::min(size - 1, static_cast<int>(std::ceil(*std::max_element(y.begin(), y.end()))));
    for (int py = y0; py <= y1; ++py) {
      for (int px = x0; px <= x1; ++px) {
        const auto fx = static_cast<float>(px);
        const auto fy = static_cast<float>(py);
        const std::array<float, 3> w{((x[1] - fx) * (y[2] - fy) - (x[2] - fx) * (y[1] - fy)) / area,
                                     ((x[2] - fx) * (y[0] - fy) - (x[0] - fx) * (y[2] - fy)) / area,
                                     ((x[0] - fx) * (y[1] - fy) - (x[1] - fx) * (y[0] - fy)) / area};
        if (w[0] < k_inside_slack || w[1] < k_inside_slack || w[2] < k_inside_slack) continue;
        Vec3 b{};
        Vec3 m{};
        for (std::size_t k = 0; k < 3; ++k) {
          b = shape_detail::add(b, shape_detail::scale(base_normals[v[k]], w[k]));
          m = shape_detail::add(m, shape_detail::scale(morphed_normals[v[k]], w[k]));
        }
        if (shape_detail::dot(b, b) <= 0.0f || shape_detail::dot(m, m) <= 0.0f) continue;
        b = shape_detail::unit(b);
        m = shape_detail::unit(m);
        const auto texel = (static_cast<std::size_t>(py) * size + px) * k_axes;
        std::copy(b.begin(), b.end(), field.base.begin() + static_cast<std::ptrdiff_t>(texel));
        std::copy(m.begin(), m.end(), field.morphed.begin() + static_cast<std::ptrdiff_t>(texel));
      }
    }
  }
  return field;
}

std::vector<std::byte> mark_facegen_shapes(const NifFile& nif) {
  auto model = write_detail::load_model(nif);
  for (std::uint32_t block = 0; block < nif.blocks().size(); ++block) {
    if (!is_shape_block_type(nif.blocks()[block].type)) continue;
    const auto layout = shape_detail::read_layout(nif, block);
    auto& bytes = model.blocks[block];
    const auto at = layout.vertices_at - k_descriptor_high_back;
    write_int(bytes, at, write_detail::read_int<std::uint32_t>(bytes, at) | k_facegen_bit);
  }
  return write_detail::serialize(model);
}

}  // namespace fo4::nif
