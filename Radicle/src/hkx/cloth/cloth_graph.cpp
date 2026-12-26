#include "cloth_graph.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>

#include "fo4/core/error.hpp"
#include "fo4/hkx/layout.hpp"

namespace fo4::cloth::detail {
namespace {

constexpr std::size_t k_array_header = 16;
constexpr std::size_t k_pointer = 8;
constexpr std::uint32_t k_capacity_flag = 0x80000000u;

void require_range(const HknpPackObject& object, std::size_t at, std::size_t size) {
  if (at > object.bytes.size() || size > object.bytes.size() - at) {
    throw fo4::parse_error(at, "cloth value runs past its " + object.class_name + " object");
  }
}

std::optional<std::size_t> local_at(const HknpPackObject& object, std::size_t at) {
  for (const auto& fixup : object.local) {
    if (fixup.source == at) return fixup.target;
  }
  return std::nullopt;
}

std::size_t align16(std::size_t value) { return (value + 15u) & ~std::size_t{15}; }

}  // namespace

std::size_t class_size(std::string_view class_name) {
  const auto* layout = fo4::hkx::find_layout(class_name);
  if (!layout) throw std::invalid_argument("no Havok layout for " + std::string(class_name));
  return layout->size;
}

std::size_t field(std::string_view class_name, std::string_view path) {
  std::size_t offset = 0;
  std::string current(class_name);
  while (true) {
    const auto dot = path.find('.');
    const auto name = path.substr(0, dot);
    const auto* layout = fo4::hkx::find_layout(current);
    if (!layout) throw std::invalid_argument("no Havok layout for " + current);
    const auto members = fo4::hkx::all_members(*layout);
    const auto it = std::find_if(members.begin(), members.end(), [name](const auto& m) { return m.name == name; });
    if (it == members.end()) {
      throw std::invalid_argument("Havok class " + current + " has no member " + std::string(name));
    }
    offset += it->offset;
    if (dot == std::string_view::npos) return offset;
    current = std::string(it->type_class);
    path.remove_prefix(dot + 1);
  }
}

std::uint8_t get_u8(const HknpPackObject& object, std::size_t at) {
  require_range(object, at, 1);
  return std::to_integer<std::uint8_t>(object.bytes[at]);
}

std::uint16_t get_u16(const HknpPackObject& object, std::size_t at) {
  return static_cast<std::uint16_t>(get_u8(object, at) | (get_u8(object, at + 1) << 8));
}

std::uint32_t get_u32(const HknpPackObject& object, std::size_t at) {
  return static_cast<std::uint32_t>(get_u16(object, at)) | (static_cast<std::uint32_t>(get_u16(object, at + 2)) << 16);
}

float get_f32(const HknpPackObject& object, std::size_t at) {
  const std::uint32_t bits = get_u32(object, at);
  float value = 0.0f;
  std::memcpy(&value, &bits, sizeof value);
  return value;
}

Vec3 get_vec3(const HknpPackObject& object, std::size_t at) {
  return {get_f32(object, at), get_f32(object, at + 4), get_f32(object, at + 8)};
}

void put_u16(HknpPackObject& object, std::size_t at, std::uint16_t value) {
  require_range(object, at, 2);
  object.bytes[at] = static_cast<std::byte>(value & 0xFFu);
  object.bytes[at + 1] = static_cast<std::byte>(value >> 8);
}

void put_u32(HknpPackObject& object, std::size_t at, std::uint32_t value) {
  put_u16(object, at, static_cast<std::uint16_t>(value & 0xFFFFu));
  put_u16(object, at + 2, static_cast<std::uint16_t>(value >> 16));
}

void put_f32(HknpPackObject& object, std::size_t at, float value) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof bits);
  put_u32(object, at, bits);
}

void put_vec4(HknpPackObject& object, std::size_t at, const Vec4& value) {
  for (std::size_t i = 0; i < value.size(); ++i) put_f32(object, at + 4 * i, value[i]);
}

std::string get_string(const HknpPackObject& object, std::size_t at) {
  const auto target = local_at(object, at);
  std::string text;
  if (!target) return text;
  for (std::size_t i = *target;; ++i) {
    const auto ch = static_cast<char>(get_u8(object, i));
    if (ch == '\0') return text;
    text.push_back(ch);
  }
}

ArrayRef array_of(const HknpPackObject& object, std::size_t at, std::size_t element_size) {
  ArrayRef ref;
  ref.count = get_u32(object, at + k_pointer);
  if (ref.count == 0) return ref;
  const auto target = local_at(object, at);
  if (!target) throw fo4::parse_error(at, "cloth array has a count but no data");
  ref.offset = *target;
  require_range(object, ref.offset, 0);
  if (ref.count > (object.bytes.size() - ref.offset) / element_size) {
    throw fo4::parse_error(at, "cloth array runs past its " + object.class_name + " object");
  }
  return ref;
}

std::optional<std::size_t> pointer_at(const HknpPackObject& object, std::size_t at) {
  for (const auto& fixup : object.global) {
    if (fixup.source == at) return fixup.object;
  }
  return std::nullopt;
}

std::vector<std::size_t> pointer_array(const HknpPackObject& object, std::size_t at) {
  const auto ref = array_of(object, at, k_pointer);
  std::vector<std::size_t> targets(ref.count, k_none);
  for (std::size_t i = 0; i < ref.count; ++i) {
    targets[i] = pointer_at(object, ref.offset + k_pointer * i).value_or(k_none);
  }
  return targets;
}

void set_flat_array(HknpPackObject& object, std::size_t at, std::size_t element_size,
                    const std::vector<std::byte>& bytes) {
  require_range(object, at, k_array_header);
  const std::size_t count = bytes.size() / element_size;
  const auto target = local_at(object, at);
  std::size_t begin = align16(object.bytes.size());
  std::size_t end = begin;
  if (target) {
    begin = *target;
    end = object.bytes.size();
    for (const auto& fixup : object.local) {
      if (fixup.target > begin) end = std::min<std::size_t>(end, fixup.target);
    }
    require_range(object, begin, end - begin);
  } else {
    if (count == 0) return;
    object.bytes.resize(begin, std::byte{0});
    end = begin;
  }

  std::vector<std::byte> region(bytes);
  region.resize(align16(region.size()), std::byte{0});
  const auto delta = static_cast<std::int64_t>(region.size()) - static_cast<std::int64_t>(end - begin);
  const auto moved = [end, delta](std::uint32_t offset) {
    return offset >= end ? static_cast<std::uint32_t>(offset + delta) : offset;
  };
  if (target) {
    for (auto& fixup : object.local) {
      fixup.source = moved(fixup.source);
      if (fixup.source != at) fixup.target = moved(fixup.target);
    }
    for (auto& fixup : object.global) fixup.source = moved(fixup.source);
  }
  object.bytes.erase(object.bytes.begin() + static_cast<std::ptrdiff_t>(begin),
                     object.bytes.begin() + static_cast<std::ptrdiff_t>(end));
  object.bytes.insert(object.bytes.begin() + static_cast<std::ptrdiff_t>(begin), region.begin(), region.end());

  if (count == 0) {
    std::erase_if(object.local, [at](const auto& fixup) { return fixup.source == at; });
  } else if (!target) {
    const auto where = std::find_if(object.local.begin(), object.local.end(),
                                    [at](const auto& fixup) { return fixup.source > at; });
    object.local.insert(where, {static_cast<std::uint32_t>(at), static_cast<std::uint32_t>(begin)});
  }
  put_u32(object, at + k_pointer, static_cast<std::uint32_t>(count));
  put_u32(object, at + k_pointer + 4, static_cast<std::uint32_t>(count) | k_capacity_flag);
}

std::vector<std::size_t> find_objects(const HknpPackfile& pack, std::string_view class_name) {
  std::vector<std::size_t> found;
  for (std::size_t i = 0; i < pack.objects.size(); ++i) {
    if (pack.objects[i].class_name == class_name) found.push_back(i);
  }
  return found;
}

std::vector<SimCloth> find_sim_cloths(const HknpPackfile& pack) {
  const auto valid = [&pack](std::size_t i, std::string_view class_name) {
    return i < pack.objects.size() && pack.objects[i].class_name == class_name;
  };
  std::vector<SimCloth> cloths;
  for (const std::size_t object : find_objects(pack, "hclSimClothData")) {
    SimCloth cloth;
    cloth.object = object;
    const auto& sim = pack.objects[object];
    for (const std::size_t set : pointer_array(sim, field("hclSimClothData", "staticConstraintSets"))) {
      if (set >= pack.objects.size()) continue;
      const auto& row = pack.objects[set];
      cloth.sets.push_back({set, row.class_name, get_string(row, field("hclConstraintSet", "name"))});
    }
    for (const std::size_t c : pointer_array(sim, field("hclSimClothData", "perInstanceCollidables"))) {
      if (valid(c, "hclCollidable")) cloth.collidables.push_back(c);
    }
    const auto poses = pointer_array(sim, field("hclSimClothData", "simClothPoses"));
    if (!poses.empty() && valid(poses.front(), "hclSimClothPose")) cloth.pose = poses.front();

    for (const std::size_t data : find_objects(pack, "hclClothData")) {
      const auto& owner = pack.objects[data];
      const auto sims = pointer_array(owner, field("hclClothData", "simClothDatas"));
      const auto it = std::find(sims.begin(), sims.end(), object);
      if (it == sims.end()) continue;
      const auto sim_index = static_cast<std::uint32_t>(it - sims.begin());
      const auto ops = pointer_array(owner, field("hclClothData", "operators"));
      std::size_t deform_input = k_none;
      for (const std::size_t op : ops) {
        if (valid(op, "hclSimulateOperator") &&
            get_u32(pack.objects[op], field("hclSimulateOperator", "simClothIndex")) == sim_index) {
          cloth.simulate_op = op;
        } else if (valid(op, "hclMoveParticlesOperator") &&
                   get_u32(pack.objects[op], field("hclMoveParticlesOperator", "simClothIndex")) == sim_index) {
          cloth.move_op = op;
        } else if (cloth.simulate_op != k_none && deform_input == k_none &&
                   valid(op, "hclSimpleMeshBoneDeformOperator")) {
          deform_input = get_u32(pack.objects[op], field("hclSimpleMeshBoneDeformOperator", "inputBufferIdx"));
        }
      }
      if (cloth.move_op == k_none) continue;
      const auto reference =
          get_u32(pack.objects[cloth.move_op], field("hclMoveParticlesOperator", "refBufferIdx"));
      const auto buffers = pointer_array(owner, field("hclClothData", "bufferDefinitions"));
      if (reference < buffers.size() && buffers[reference] < pack.objects.size()) {
        cloth.reference_vertices =
            get_u32(pack.objects[buffers[reference]], field("hclBufferDefinition", "numVertices"));
      }
      for (const std::size_t op : ops) {
        const bool gather = valid(op, "hclGatherAllVerticesOperator");
        if (!gather && !valid(op, "hclCopyVerticesOperator")) continue;
        const std::string_view name = gather ? "hclGatherAllVerticesOperator" : "hclCopyVerticesOperator";
        const auto& row = pack.objects[op];
        if (get_u32(row, field(name, "outputBufferIdx")) == deform_input &&
            get_u32(row, field(name, "inputBufferIdx")) == reference) {
          cloth.map_op = op;
          break;
        }
      }
    }
    cloths.push_back(std::move(cloth));
  }
  return cloths;
}

std::vector<Particle> read_particles(const HknpPackfile& pack, const SimCloth& cloth) {
  const auto& sim = pack.objects[cloth.object];
  const std::size_t size = class_size("hclSimClothDataParticleData");
  const auto ref = array_of(sim, field("hclSimClothData", "particleDatas"), size);
  std::vector<Particle> particles(ref.count);
  for (std::size_t i = 0; i < ref.count; ++i) {
    const std::size_t at = ref.offset + size * i;
    particles[i].mass = get_f32(sim, at + field("hclSimClothDataParticleData", "mass"));
    particles[i].inverse_mass = get_f32(sim, at + field("hclSimClothDataParticleData", "invMass"));
    particles[i].radius = get_f32(sim, at + field("hclSimClothDataParticleData", "radius"));
    particles[i].friction = get_f32(sim, at + field("hclSimClothDataParticleData", "friction"));
  }
  return particles;
}

void write_particles(HknpPackfile& pack, const SimCloth& cloth, const std::vector<Particle>& particles) {
  auto& sim = pack.objects[cloth.object];
  const std::size_t size = class_size("hclSimClothDataParticleData");
  const auto ref = array_of(sim, field("hclSimClothData", "particleDatas"), size);
  float total = 0.0f;
  float largest = 0.0f;
  for (std::size_t i = 0; i < ref.count && i < particles.size(); ++i) {
    const std::size_t at = ref.offset + size * i;
    put_f32(sim, at + field("hclSimClothDataParticleData", "mass"), particles[i].mass);
    put_f32(sim, at + field("hclSimClothDataParticleData", "invMass"), particles[i].inverse_mass);
    put_f32(sim, at + field("hclSimClothDataParticleData", "radius"), particles[i].radius);
    put_f32(sim, at + field("hclSimClothDataParticleData", "friction"), particles[i].friction);
    total += particles[i].mass;
    largest = std::max(largest, particles[i].radius);
  }
  put_f32(sim, field("hclSimClothData", "totalMass"), total);
  put_f32(sim, field("hclSimClothData", "maxParticleRadius"), largest);
}

std::vector<Vec3> read_pose(const HknpPackfile& pack, const SimCloth& cloth) {
  std::vector<Vec3> positions;
  if (cloth.pose == k_none) return positions;
  const auto& pose = pack.objects[cloth.pose];
  const auto ref = array_of(pose, field("hclSimClothPose", "positions"), sizeof(Vec4));
  for (std::size_t i = 0; i < ref.count; ++i) positions.push_back(get_vec3(pose, ref.offset + sizeof(Vec4) * i));
  return positions;
}

std::vector<std::uint16_t> read_u16s(const HknpPackObject& object, std::size_t at) {
  const auto ref = array_of(object, at, 2);
  std::vector<std::uint16_t> values(ref.count);
  for (std::size_t i = 0; i < ref.count; ++i) values[i] = get_u16(object, ref.offset + 2 * i);
  return values;
}

std::vector<std::int32_t> reference_vertex_map(const HknpPackfile& pack, const SimCloth& cloth) {
  if (cloth.map_op == k_none || cloth.move_op == k_none) return {};
  const std::size_t count = read_particles(pack, cloth).size();
  std::vector<std::int32_t> map(count, -1);
  const auto& op = pack.objects[cloth.map_op];
  if (op.class_name == "hclGatherAllVerticesOperator") {
    const auto gathered =
        read_u16s(op, field("hclGatherAllVerticesOperator", "vertexInputFromVertexOutput"));
    for (std::size_t i = 0; i < count && i < gathered.size(); ++i) {
      map[i] = gathered[i] == 0xFFFFu ? -1 : static_cast<std::int32_t>(gathered[i]);
    }
  } else {
    const auto in = get_u32(op, field("hclCopyVerticesOperator", "startVertexIn"));
    const auto out = get_u32(op, field("hclCopyVerticesOperator", "startVertexOut"));
    const auto copied = get_u32(op, field("hclCopyVerticesOperator", "numberOfVertices"));
    for (std::size_t i = out; i < count && i - out < copied; ++i) map[i] = static_cast<std::int32_t>(i - out + in);
  }
  const auto& move = pack.objects[cloth.move_op];
  const std::size_t size = class_size("hclMoveParticlesOperatorVertexParticlePair");
  const auto pairs = array_of(move, field("hclMoveParticlesOperator", "vertexParticlePairs"), size);
  for (std::size_t i = 0; i < pairs.count; ++i) {
    const std::size_t at = pairs.offset + size * i;
    const auto vertex = get_u16(move, at + field("hclMoveParticlesOperatorVertexParticlePair", "vertexIndex"));
    const auto particle = get_u16(move, at + field("hclMoveParticlesOperatorVertexParticlePair", "particleIndex"));
    if (particle >= count || map[particle] != static_cast<std::int32_t>(vertex)) return {};
  }
  return map;
}

Collidable read_collidable(const HknpPackfile& pack, std::size_t object) {
  const auto& row = pack.objects[object];
  Collidable out;
  out.object = object;
  out.name = get_string(row, field("hclCollidable", "name"));
  const std::size_t transform = field("hclCollidable", "transform");
  for (std::size_t c = 0; c < 4; ++c) {
    for (std::size_t i = 0; i < 4; ++i) out.transform[c][i] = get_f32(row, transform + 16 * c + 4 * i);
  }
  const auto shape = pointer_at(row, field("hclCollidable", "shape"));
  if (!shape || *shape >= pack.objects.size()) return out;
  out.shape = *shape;
  const auto& geometry = pack.objects[*shape];
  if (geometry.class_name == "hclCapsuleShape") {
    Capsule capsule;
    capsule.start = get_vec3(geometry, field("hclCapsuleShape", "start"));
    capsule.end = get_vec3(geometry, field("hclCapsuleShape", "end"));
    capsule.start_radius = get_f32(geometry, field("hclCapsuleShape", "radius"));
    capsule.end_radius = capsule.start_radius;
    out.capsule = capsule;
  } else if (geometry.class_name == "hclTaperedCapsuleShape") {
    Capsule capsule;
    capsule.start = get_vec3(geometry, field("hclTaperedCapsuleShape", "small"));
    capsule.end = get_vec3(geometry, field("hclTaperedCapsuleShape", "big"));
    capsule.start_radius = get_f32(geometry, field("hclTaperedCapsuleShape", "smallRadius"));
    capsule.end_radius = get_f32(geometry, field("hclTaperedCapsuleShape", "bigRadius"));
    capsule.tapered = true;
    out.capsule = capsule;
  }
  return out;
}

Vec3 to_model_space(const std::array<Vec4, 4>& transform, const Vec3& local) {
  Vec3 out{};
  for (std::size_t i = 0; i < 3; ++i) {
    out[i] = transform[0][i] * local[0] + transform[1][i] * local[1] + transform[2][i] * local[2] + transform[3][i];
  }
  return out;
}

}  // namespace fo4::cloth::detail
