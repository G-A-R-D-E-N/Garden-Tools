#include "cloth_mesh.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

namespace fo4::cloth::detail {
namespace {

constexpr std::size_t k_block_vertices = 16;
constexpr std::size_t k_matrix_bytes = 64;

struct BlendType {
  std::string_view member;
  std::string_view element;
  std::size_t influences;
};

constexpr std::array<BlendType, 4> k_blends{{
    {"fourBlendEntries", "hclObjectSpaceDeformerFourBlendEntryBlock", 4},
    {"threeBlendEntries", "hclObjectSpaceDeformerThreeBlendEntryBlock", 3},
    {"twoBlendEntries", "hclObjectSpaceDeformerTwoBlendEntryBlock", 2},
    {"oneBlendEntries", "hclObjectSpaceDeformerOneBlendEntryBlock", 1},
}};

std::size_t element_field(const BlendType& blend, std::string_view name) { return field(blend.element, name); }

std::string deformer_path(std::string_view member) { return "objectSpaceDeformer." + std::string(member); }

// Constraint: the fourth int16 of a packed vector is the high half of a float that scales the other three.
float unpack_scale(std::uint16_t exponent) {
  return std::bit_cast<float>(static_cast<std::uint32_t>(exponent) << 16U) * 65536.0f;
}

std::array<std::uint16_t, 4> pack_vector(const Vec3& v, int power) {
  std::array<std::uint16_t, 4> out{};
  const float scale = std::ldexp(1.0f, power);
  for (std::size_t i = 0; i < 3; ++i) {
    const long value = std::clamp(std::lround(v[i] / scale), -32767L, 32767L);
    out[i] = static_cast<std::uint16_t>(static_cast<std::int16_t>(value));
  }
  out[3] = static_cast<std::uint16_t>((power + 111) << 7);
  return out;
}

std::array<std::uint16_t, 4> pack_position(const Vec3& v) {
  const float largest = std::max({std::fabs(v[0]), std::fabs(v[1]), std::fabs(v[2])});
  int power = -15;
  while (power < 16 && largest > 32767.0f * std::ldexp(1.0f, power)) ++power;
  return pack_vector(v, power);
}

struct Quantized {
  std::vector<std::uint16_t> bones;
  std::vector<std::uint8_t> weights;
};

Quantized quantize(std::vector<Weight> weights) {
  std::stable_sort(weights.begin(), weights.end(), [](const auto& a, const auto& b) { return a.weight > b.weight; });
  if (weights.size() > 4) weights.resize(4);
  float total = 0.0f;
  for (const auto& w : weights) total += w.weight;
  if (!(total > 0.0f)) throw std::invalid_argument("a simulated vertex has no skin weight");
  Quantized out;
  int used = 0;
  for (const auto& w : weights) {
    const int byte = static_cast<int>(std::lround(w.weight / total * 255.0f));
    if (byte <= 0) continue;
    out.bones.push_back(w.bone);
    out.weights.push_back(static_cast<std::uint8_t>(std::min(byte, 255)));
    used += out.weights.back();
  }
  out.weights.front() = static_cast<std::uint8_t>(out.weights.front() + 255 - used);
  return out;
}

Matrix triangle_frame(const std::vector<Vec3>& positions, const Triangle& t) {
  const Vec3 a = positions.at(t[0]);
  const Vec3 b = positions.at(t[1]);
  const Vec3 c = positions.at(t[2]);
  const Vec3 centre = scaled(plus(plus(a, b), c), 1.0f / 3.0f);
  const std::array<Vec3, 4> columns{minus(a, centre), minus(b, centre), cross(minus(a, centre), minus(b, centre)),
                                    centre};
  Matrix out;
  for (std::size_t r = 0; r < 3; ++r) {
    for (std::size_t col = 0; col < 4; ++col) out.m[r][col] = columns[col][r];
  }
  return out;
}

std::vector<std::byte> bit_words(const std::set<std::size_t>& bits, std::size_t count) {
  Rows words{4, {}};
  words.bytes.resize((count + 31) / 32 * 4, std::byte{0});
  std::vector<std::uint32_t> values((count + 31) / 32, 0);
  for (const std::size_t bit : bits) {
    if (bit < count) values[bit / 32] |= 1U << (bit % 32);
  }
  for (std::size_t i = 0; i < values.size(); ++i) words.u32(4 * i, values[i]);
  return words.bytes;
}

}  // namespace

Vec3 plus(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vec3 minus(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec3 scaled(const Vec3& a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }
Vec3 cross(const Vec3& a, const Vec3& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
float dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
float length(const Vec3& a) { return std::sqrt(dot(a, a)); }
Vec3 normalized(const Vec3& a) {
  const float size = length(a);
  return size > 0.0f ? scaled(a, 1.0f / size) : Vec3{};
}

Matrix multiply(const Matrix& a, const Matrix& b) {
  Matrix out;
  for (std::size_t r = 0; r < 3; ++r) {
    for (std::size_t c = 0; c < 4; ++c) {
      out.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] + a.m[r][2] * b.m[2][c] + (c == 3 ? a.m[r][3] : 0.0);
    }
  }
  return out;
}

Matrix inverse(const Matrix& a) {
  const auto& m = a.m;
  const auto cofactor = [&m](std::size_t r, std::size_t c) {
    return m[(r + 1) % 3][(c + 1) % 3] * m[(r + 2) % 3][(c + 2) % 3] -
           m[(r + 1) % 3][(c + 2) % 3] * m[(r + 2) % 3][(c + 1) % 3];
  };
  const double determinant = m[0][0] * cofactor(0, 0) + m[0][1] * cofactor(0, 1) + m[0][2] * cofactor(0, 2);
  if (!(std::fabs(determinant) > 1e-12)) throw std::invalid_argument("a bone or triangle transform is flat");
  Matrix out;
  for (std::size_t r = 0; r < 3; ++r) {
    for (std::size_t c = 0; c < 3; ++c) out.m[r][c] = cofactor(c, r) / determinant;
  }
  for (std::size_t r = 0; r < 3; ++r) {
    out.m[r][3] = -(out.m[r][0] * m[0][3] + out.m[r][1] * m[1][3] + out.m[r][2] * m[2][3]);
  }
  return out;
}

Vec3 transform_point(const Matrix& a, const Vec3& p) {
  Vec3 out{};
  for (std::size_t r = 0; r < 3; ++r) {
    out[r] = static_cast<float>(a.m[r][0] * p[0] + a.m[r][1] * p[1] + a.m[r][2] * p[2] + a.m[r][3]);
  }
  return out;
}

Matrix translation(const Vec3& t) {
  Matrix out;
  for (std::size_t r = 0; r < 3; ++r) out.m[r][3] = t[r];
  return out;
}

float largest_difference(const Matrix& a, const Matrix& b) {
  double largest = 0.0;
  for (std::size_t r = 0; r < 3; ++r) {
    for (std::size_t c = 0; c < 4; ++c) largest = std::max(largest, std::fabs(a.m[r][c] - b.m[r][c]));
  }
  return static_cast<float>(largest);
}

Matrix read_matrix4(const HknpPackObject& object, std::size_t at) {
  Matrix out;
  for (std::size_t c = 0; c < 4; ++c) {
    for (std::size_t r = 0; r < 3; ++r) out.m[r][c] = get_f32(object, at + 16 * c + 4 * r);
  }
  return out;
}

void append_matrix4(std::vector<std::byte>& out, const Matrix& value) {
  Rows rows{k_matrix_bytes, std::move(out)};
  const std::size_t at = rows.add();
  for (std::size_t c = 0; c < 4; ++c) {
    for (std::size_t r = 0; r < 3; ++r) rows.f32(at + 16 * c + 4 * r, static_cast<float>(value.m[r][c]));
    rows.f32(at + 16 * c + 12, c == 3 ? 1.0f : 0.0f);
  }
  out = std::move(rows.bytes);
}

std::size_t Rows::add() {
  bytes.resize(bytes.size() + size, std::byte{0});
  return bytes.size() - size;
}

void Rows::u8(std::size_t at, std::uint32_t value) { bytes.at(at) = static_cast<std::byte>(value & 0xFFU); }

void Rows::u16(std::size_t at, std::uint32_t value) {
  u8(at, value);
  u8(at + 1, value >> 8U);
}

void Rows::u32(std::size_t at, std::uint32_t value) {
  u16(at, value);
  u16(at + 2, value >> 16U);
}

void Rows::f32(std::size_t at, float value) { u32(at, std::bit_cast<std::uint32_t>(value)); }

void set_rows(HknpPackObject& object, std::string_view class_name, std::string_view path, const Rows& rows) {
  set_flat_array(object, field(class_name, path), rows.size, rows.bytes);
}

void set_u16s(HknpPackObject& object, std::string_view class_name, std::string_view path,
              const std::vector<std::uint16_t>& values) {
  Rows rows{2, {}};
  for (const auto value : values) rows.u16(rows.add(), value);
  set_rows(object, class_name, path, rows);
}

std::vector<SkinVertex> read_skin(const HknpPackfile& pack, std::size_t skin_op) {
  const auto& op = pack.objects.at(skin_op);
  const std::string_view name = "hclObjectSpaceSkinPNOperator";
  const auto subset = read_u16s(op, field(name, "transformSubset"));
  const auto controls = array_of(op, field(name, deformer_path("controlBytes")), 1);
  const std::size_t local_size = class_size("hclObjectSpaceDeformerLocalBlockPN");
  const auto locals = array_of(op, field(name, "localPNs"), local_size);
  if (locals.count != controls.count) {
    throw std::invalid_argument("this cloth skins its particles without packed positions and normals");
  }
  const std::size_t position_at = field("hclObjectSpaceDeformerLocalBlockPN", "localPosition");
  const std::size_t normal_at = field("hclObjectSpaceDeformerLocalBlockPN", "localNormal");

  std::vector<SkinVertex> out;
  std::array<std::size_t, 4> next{};
  for (std::size_t block = 0; block < controls.count; ++block) {
    const std::size_t type = get_u8(op, controls.offset + block);
    if (type >= k_blends.size()) throw std::invalid_argument("the skin operator names an unknown blend block");
    const BlendType& blend = k_blends[type];
    const std::size_t size = class_size(blend.element);
    const auto entries = array_of(op, field(name, deformer_path(blend.member)), size);
    if (next[type] >= entries.count) throw std::invalid_argument("the skin operator is short of blend blocks");
    const std::size_t entry = entries.offset + size * next[type]++;
    const std::size_t local = locals.offset + local_size * block;
    for (std::size_t slot = 0; slot < k_block_vertices; ++slot) {
      const auto vertex = get_u16(op, entry + element_field(blend, "vertexIndices") + 2 * slot);
      if (vertex >= out.size()) out.resize(vertex + std::size_t{1});
      SkinVertex& target = out[vertex];
      const auto unpack = [&](std::size_t base) {
        const std::size_t at = base + 8 * slot;
        const float scale = unpack_scale(get_u16(op, at + 6));
        Vec3 v{};
        for (std::size_t i = 0; i < 3; ++i) {
          v[i] = static_cast<float>(static_cast<std::int16_t>(get_u16(op, at + 2 * i))) * scale;
        }
        return v;
      };
      target.position = unpack(local + position_at);
      target.normal = unpack(local + normal_at);
      target.weights.clear();
      for (std::size_t i = 0; i < blend.influences; ++i) {
        const std::size_t lane = slot * blend.influences + i;
        const auto bone = get_u16(op, entry + element_field(blend, "boneIndices") + 2 * lane);
        if (bone >= subset.size()) throw std::invalid_argument("a skin weight names a bone past the subset");
        const float weight =
            blend.influences == 1
                ? 1.0f
                : static_cast<float>(get_u8(op, entry + element_field(blend, "boneWeights") + lane)) / 255.0f;
        target.weights.push_back({subset[bone], weight});
      }
    }
  }
  return out;
}

void write_skin(HknpPackfile& pack, std::size_t skin_op, const std::vector<SkinVertex>& vertices,
                const std::vector<Matrix>& bone_models) {
  if (vertices.empty() || vertices.size() > 0x10000) throw std::invalid_argument("unsupported simulated vertex count");
  std::vector<Quantized> quantized;
  std::set<std::uint16_t> used;
  for (const auto& vertex : vertices) {
    quantized.push_back(quantize(vertex.weights));
    used.insert(quantized.back().bones.begin(), quantized.back().bones.end());
  }
  const std::vector<std::uint16_t> subset(used.begin(), used.end());

  auto& op = pack.objects.at(skin_op);
  const std::string_view name = "hclObjectSpaceSkinPNOperator";
  Rows locals{class_size("hclObjectSpaceDeformerLocalBlockPN"), {}};
  Rows controls{1, {}};
  const std::size_t position_at = field("hclObjectSpaceDeformerLocalBlockPN", "localPosition");
  const std::size_t normal_at = field("hclObjectSpaceDeformerLocalBlockPN", "localNormal");

  for (std::size_t type = 0; type < k_blends.size(); ++type) {
    const BlendType& blend = k_blends[type];
    std::vector<std::size_t> members;
    for (std::size_t v = 0; v < vertices.size(); ++v) {
      if (quantized[v].bones.size() == blend.influences) members.push_back(v);
    }
    Rows entries{class_size(blend.element), {}};
    for (std::size_t first = 0; first < members.size(); first += k_block_vertices) {
      const std::size_t entry = entries.add();
      const std::size_t local = locals.add();
      controls.u8(controls.add(), static_cast<std::uint32_t>(type));
      for (std::size_t slot = 0; slot < k_block_vertices; ++slot) {
        const std::size_t v = members[std::min(first + slot, members.size() - 1)];
        entries.u16(entry + element_field(blend, "vertexIndices") + 2 * slot, static_cast<std::uint32_t>(v));
        for (std::size_t i = 0; i < blend.influences; ++i) {
          const std::size_t lane = slot * blend.influences + i;
          const auto bone = std::lower_bound(subset.begin(), subset.end(), quantized[v].bones[i]) - subset.begin();
          entries.u16(entry + element_field(blend, "boneIndices") + 2 * lane, static_cast<std::uint32_t>(bone));
          if (blend.influences > 1) {
            entries.u8(entry + element_field(blend, "boneWeights") + lane, quantized[v].weights[i]);
          }
        }
        const auto position = pack_position(vertices[v].position);
        const auto normal = pack_vector(normalized(vertices[v].normal), -15);
        for (std::size_t i = 0; i < 4; ++i) {
          locals.u16(local + position_at + 8 * slot + 2 * i, position[i]);
          locals.u16(local + normal_at + 8 * slot + 2 * i, normal[i]);
        }
      }
    }
    set_rows(op, name, deformer_path(blend.member), entries);
  }
  set_rows(op, name, deformer_path("controlBytes"), controls);
  set_rows(op, name, "localPNs", locals);
  put_u16(op, field(name, deformer_path("startVertexIndex")), 0);
  put_u16(op, field(name, deformer_path("endVertexIndex")), static_cast<std::uint16_t>(vertices.size() - 1));
  set_u16s(op, name, "transformSubset", subset);

  std::vector<std::byte> binds;
  for (const auto bone : subset) append_matrix4(binds, inverse(bone_models.at(bone)));
  set_flat_array(op, field(name, "boneFromSkinMeshTransforms"), k_matrix_bytes, binds);
}

std::vector<Vec3> vertex_normals(const std::vector<Vec3>& positions, const std::vector<Triangle>& triangles) {
  std::vector<Vec3> normals(positions.size(), Vec3{});
  for (const auto& t : triangles) {
    const Vec3 face =
        cross(minus(positions.at(t[1]), positions.at(t[0])), minus(positions.at(t[2]), positions.at(t[0])));
    for (const auto i : t) normals[i] = plus(normals[i], face);
  }
  for (auto& normal : normals) normal = normalized(normal);
  return normals;
}

std::optional<BendGeometry> bend_geometry(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d,
                                          const Vec3& normal_a) {
  const float edge = length(minus(d, c));
  if (!(edge > 1e-5f)) return std::nullopt;
  const Vec3 along = scaled(minus(d, c), 1.0f / edge);
  const auto split = [&](const Vec3& p) {
    const Vec3 offset = minus(p, c);
    const float t = dot(offset, along);
    return std::pair{t, minus(offset, scaled(along, t))};
  };
  const auto [ta, pa] = split(a);
  const auto [tb, pb] = split(b);
  const float ha = length(pa);
  const float hb = length(pb);
  if (!(ha > 1e-4f) || !(hb > 1e-4f)) return std::nullopt;
  const float foot = (ta * hb + tb * ha) / (ha + hb) / edge;
  BendGeometry out;
  out.weights = {hb / (ha + hb), ha / (ha + hb), foot - 1.0f, -foot};
  const Vec3 fold = plus(scaled(pa, 1.0f / ha), scaled(pb, 1.0f / hb));
  const float curvature = length(fold) / (ha + hb);
  out.curvature = dot(fold, normal_a) < 0.0f ? -curvature : curvature;
  return out;
}

MeshData read_mesh(const HknpPackfile& pack, const SimCloth& cloth) {
  MeshData mesh;
  const auto map = reference_vertex_map(pack, cloth);
  if (map.empty()) throw std::invalid_argument("this cloth has no particle to reference vertex map");
  const auto& sim = pack.objects[cloth.object];
  mesh.particles = read_particles(pack, cloth);
  mesh.positions = read_pose(pack, cloth);
  if (mesh.positions.size() != mesh.particles.size()) {
    throw std::invalid_argument("this cloth has a rest pose of a different size than its particles");
  }
  const auto indices = read_u16s(sim, field("hclSimClothData", "triangleIndices"));
  for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
    const Triangle t{indices[i], indices[i + 1], indices[i + 2]};
    for (const auto p : t) {
      if (p >= mesh.particles.size()) throw std::invalid_argument("a cloth triangle names a missing particle");
    }
    mesh.triangles.push_back(t);
  }
  for (const auto vertex : map) {
    if (vertex < 0) throw std::invalid_argument("a particle has no reference vertex");
    mesh.reference_of.push_back(static_cast<std::uint16_t>(vertex));
  }
  mesh.reference_count = cloth.reference_vertices;
  const auto masks = array_of(sim, field("hclSimClothData", "staticCollisionMasks"), 4);
  for (std::size_t i = 0; i < masks.count; ++i) mesh.collision_masks.push_back(get_u32(sim, masks.offset + 4 * i));
  const auto flags = array_of(sim, field("hclSimClothData", "perParticlePinchDetectionEnabledFlags"), 1);
  for (std::size_t i = 0; i < flags.count; ++i) mesh.pinch_flags.push_back(get_u8(sim, flags.offset + i));
  return mesh;
}

void write_mesh(HknpPackfile& pack, const SimCloth& cloth, const MeshData& mesh) {
  const std::size_t count = mesh.particles.size();
  if (count == 0 || count > 0xFFFF) throw std::invalid_argument("unsupported particle count");
  if (cloth.map_op == k_none || cloth.move_op == k_none || cloth.pose == k_none) {
    throw std::invalid_argument("this cloth lacks a move, copy or rest pose object");
  }
  auto& sim = pack.objects[cloth.object];
  const std::string_view sim_class = "hclSimClothData";

  Rows particles{class_size("hclSimClothDataParticleData"), {}};
  particles.bytes.resize(particles.size * count, std::byte{0});
  set_rows(sim, sim_class, "particleDatas", particles);
  write_particles(pack, cloth, mesh.particles);

  std::vector<std::uint16_t> fixed;
  Rows pairs{class_size("hclMoveParticlesOperatorVertexParticlePair"), {}};
  for (std::size_t i = 0; i < count; ++i) {
    if (mesh.particles[i].inverse_mass != 0.0f) continue;
    fixed.push_back(static_cast<std::uint16_t>(i));
    const std::size_t at = pairs.add();
    pairs.u16(at + field("hclMoveParticlesOperatorVertexParticlePair", "vertexIndex"), mesh.reference_of[i]);
    pairs.u16(at + field("hclMoveParticlesOperatorVertexParticlePair", "particleIndex"),
              static_cast<std::uint32_t>(i));
  }
  if (fixed.size() == count) throw std::invalid_argument("at least one particle must stay free");
  set_u16s(sim, sim_class, "fixedParticles", fixed);
  set_rows(pack.objects[cloth.move_op], "hclMoveParticlesOperator", "vertexParticlePairs", pairs);

  std::vector<std::uint16_t> indices;
  for (const auto& t : mesh.triangles) indices.insert(indices.end(), t.begin(), t.end());
  set_u16s(sim, sim_class, "triangleIndices", indices);
  Rows flips{1, {}};
  flips.bytes.resize((mesh.triangles.size() + 7) / 8, std::byte{0});
  set_rows(sim, sim_class, "triangleFlips", flips);
  Rows masks{4, {}};
  for (const auto mask : mesh.collision_masks) masks.u32(masks.add(), mask);
  set_rows(sim, sim_class, "staticCollisionMasks", masks);
  Rows flags{1, {}};
  for (const auto flag : mesh.pinch_flags) flags.u8(flags.add(), flag);
  set_rows(sim, sim_class, "perParticlePinchDetectionEnabledFlags", flags);
  put_u32(sim, field(sim_class, "maxCollisionPairs"),
          static_cast<std::uint32_t>((count - fixed.size()) * cloth.collidables.size()));

  auto& pose = pack.objects[cloth.pose];
  const auto old = array_of(pose, field("hclSimClothPose", "positions"), sizeof(Vec4));
  const float w = old.count > 0 ? get_f32(pose, old.offset + 12) : 1.0f;
  Rows positions{sizeof(Vec4), {}};
  for (const auto& p : mesh.positions) {
    const std::size_t at = positions.add();
    for (std::size_t i = 0; i < 3; ++i) positions.f32(at + 4 * i, p[i]);
    positions.f32(at + 12, w);
  }
  set_rows(pose, "hclSimClothPose", "positions", positions);

  auto& map = pack.objects[cloth.map_op];
  if (map.class_name == "hclGatherAllVerticesOperator") {
    set_u16s(map, "hclGatherAllVerticesOperator", "vertexInputFromVertexOutput", mesh.reference_of);
  } else {
    for (std::size_t i = 0; i < count; ++i) {
      if (mesh.reference_of[i] != i) throw std::invalid_argument("a copied cloth needs one reference vertex each");
    }
    if (mesh.reference_count != count) throw std::invalid_argument("a copied cloth needs one reference vertex each");
    put_u32(map, field("hclCopyVerticesOperator", "numberOfVertices"), static_cast<std::uint32_t>(count));
  }

  const std::size_t data = only_object(pack, "hclClothData");
  const auto buffers = pointer_array(pack.objects[data], field("hclClothData", "bufferDefinitions"));
  const auto resize_buffer = [&](std::uint32_t index, std::size_t vertices) {
    if (index >= buffers.size() || buffers[index] >= pack.objects.size()) {
      throw std::invalid_argument("an operator names a missing cloth buffer");
    }
    auto& buffer = pack.objects[buffers[index]];
    put_u32(buffer, field("hclBufferDefinition", "numVertices"), static_cast<std::uint32_t>(vertices));
    const std::size_t triangles_at = field("hclBufferDefinition", "numTriangles");
    if (get_u32(buffer, triangles_at) != 0) {
      put_u32(buffer, triangles_at, static_cast<std::uint32_t>(mesh.triangles.size()));
    }
  };
  const std::string_view map_class = map.class_name == "hclGatherAllVerticesOperator"
                                         ? "hclGatherAllVerticesOperator"
                                         : "hclCopyVerticesOperator";
  resize_buffer(get_u32(pack.objects[cloth.move_op], field("hclMoveParticlesOperator", "refBufferIdx")),
                mesh.reference_count);
  resize_buffer(get_u32(map, field(map_class, "outputBufferIdx")), count);
}

void write_deform(HknpPackfile& pack, std::size_t deform_op, const std::vector<DeformBone>& bones,
                  const std::vector<Vec3>& positions, const std::vector<Triangle>& triangles) {
  auto& op = pack.objects.at(deform_op);
  const std::string_view element = "hclSimpleMeshBoneDeformOperatorTriangleBonePair";
  Rows pairs{class_size(element), {}};
  std::vector<std::byte> locals;
  for (const auto& bone : bones) {
    const std::size_t at = pairs.add();
    const std::size_t bone_offset = std::size_t{bone.transform} * k_matrix_bytes;
    const std::size_t triangle_offset = std::size_t{bone.triangle} * 6;
    if (bone_offset > 0xFFFF || triangle_offset > 0xFFFF) {
      throw std::invalid_argument("too many bones or triangles for the bone deform operator");
    }
    pairs.u16(at + field(element, "boneOffset"), static_cast<std::uint32_t>(bone_offset));
    pairs.u16(at + field(element, "triangleOffset"), static_cast<std::uint32_t>(triangle_offset));
    append_matrix4(locals, multiply(inverse(triangle_frame(positions, triangles.at(bone.triangle))), bone.model));
  }
  set_rows(op, "hclSimpleMeshBoneDeformOperator", "triangleBonePairs", pairs);
  set_flat_array(op, field("hclSimpleMeshBoneDeformOperator", "localBoneTransforms"), k_matrix_bytes, locals);
}

std::vector<DeformBone> read_deform(const HknpPackfile& pack, std::size_t deform_op,
                                    const std::vector<Vec3>& positions, const std::vector<Triangle>& triangles) {
  const auto& op = pack.objects.at(deform_op);
  const std::string_view element = "hclSimpleMeshBoneDeformOperatorTriangleBonePair";
  const std::size_t size = class_size(element);
  const auto pairs = array_of(op, field("hclSimpleMeshBoneDeformOperator", "triangleBonePairs"), size);
  const auto locals =
      array_of(op, field("hclSimpleMeshBoneDeformOperator", "localBoneTransforms"), k_matrix_bytes);
  if (locals.count != pairs.count) throw std::invalid_argument("the bone deform operator lists differ in length");
  std::vector<DeformBone> bones;
  for (std::size_t i = 0; i < pairs.count; ++i) {
    const std::size_t at = pairs.offset + size * i;
    DeformBone bone;
    bone.transform = get_u16(op, at + field(element, "boneOffset")) / k_matrix_bytes;
    bone.triangle = get_u16(op, at + field(element, "triangleOffset")) / 6U;
    if (bone.triangle >= triangles.size()) throw std::invalid_argument("a bone follows a missing triangle");
    bone.model = multiply(triangle_frame(positions, triangles[bone.triangle]),
                          read_matrix4(op, locals.offset + k_matrix_bytes * i));
    bones.push_back(bone);
  }
  return bones;
}

Matrix local_matrix(const std::array<float, k_pose_floats>& pose) {
  const float x = pose[4], y = pose[5], z = pose[6], w = pose[7];
  const float rotation[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)},
                                {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)},
                                {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)}};
  Matrix out;
  for (std::size_t r = 0; r < 3; ++r) {
    for (std::size_t c = 0; c < 3; ++c) out.m[r][c] = static_cast<double>(rotation[r][c]) * pose[8 + c];
    out.m[r][3] = pose[r];
  }
  return out;
}

std::vector<Matrix> model_pose(const std::vector<SkeletonBone>& bones) {
  std::vector<Matrix> out;
  for (const auto& bone : bones) {
    const Matrix local = local_matrix(bone.pose);
    out.push_back(bone.parent < 0 ? local : multiply(out[static_cast<std::size_t>(bone.parent)], local));
  }
  return out;
}

std::size_t only_object(const HknpPackfile& pack, std::string_view class_name) {
  const auto found = find_objects(pack, class_name);
  if (found.size() != 1) {
    throw std::invalid_argument("the cloth needs exactly one " + std::string(class_name));
  }
  return found.front();
}

void write_bone_usage(HknpPackfile& pack, const SimCloth& cloth) {
  const std::size_t data = only_object(pack, "hclClothData");
  const std::size_t skin = only_object(pack, "hclObjectSpaceSkinPNOperator");
  const std::size_t deform = only_object(pack, "hclSimpleMeshBoneDeformOperator");
  const std::size_t bone_count = get_u32(pack.objects[only_object(pack, "hclTransformSetDefinition")],
                                         field("hclTransformSetDefinition", "numTransforms"));

  std::set<std::size_t> skinned, simulated, written;
  for (const auto bone : read_u16s(pack.objects[skin], field("hclObjectSpaceSkinPNOperator", "transformSubset"))) {
    skinned.insert(bone);
  }
  simulated = skinned;
  const auto& sim = pack.objects[cloth.object];
  const auto map = array_of(sim, field("hclSimClothData", "collidableTransformMap.transformIndices"), 4);
  for (std::size_t i = 0; i < map.count; ++i) simulated.insert(get_u32(sim, map.offset + 4 * i));
  simulated.insert(get_u32(sim, field("hclSimClothData", "transferMotionData.transformIndex")));
  const std::size_t pair_size = class_size("hclSimpleMeshBoneDeformOperatorTriangleBonePair");
  const auto pairs = array_of(pack.objects[deform],
                              field("hclSimpleMeshBoneDeformOperator", "triangleBonePairs"), pair_size);
  for (std::size_t i = 0; i < pairs.count; ++i) {
    written.insert(get_u16(pack.objects[deform], pairs.offset + pair_size * i) / k_matrix_bytes);
  }

  const auto operators = pointer_array(pack.objects[data], field("hclClothData", "operators"));
  for (const std::size_t state : pointer_array(pack.objects[data], field("hclClothData", "clothStateDatas"))) {
    if (state >= pack.objects.size()) continue;
    auto& object = pack.objects[state];
    const auto used = array_of(object, field("hclClothState", "operators"), 4);
    bool simulates = false;
    for (std::size_t i = 0; i < used.count; ++i) {
      const auto index = get_u32(object, used.offset + 4 * i);
      simulates = simulates || (index < operators.size() && operators[index] == cloth.simulate_op);
    }
    const std::size_t access_size = class_size("hclClothStateTransformSetAccess");
    const auto access = array_of(object, field("hclClothState", "usedTransformSets"), access_size);
    for (std::size_t a = 0; a < access.count; ++a) {
      const std::size_t list = access.offset + access_size * a +
                               field("hclClothStateTransformSetAccess",
                                     "transformSetUsage.perComponentTransformTrackers");
      const std::size_t tracker_size = class_size("hclTransformSetUsageTransformTracker");
      const std::size_t tracker_count = array_of(object, list, tracker_size).count;
      for (std::size_t t = 0; t < tracker_count; ++t) {
        for (const std::string_view member : {"read", "readBeforeWrite", "written"}) {
          const std::set<std::size_t> none;
          const auto& source = member == "written" ? written : (simulates ? simulated : skinned);
          const auto tracker = array_of(object, list, tracker_size).offset + tracker_size * t;
          const std::size_t at = tracker + field("hclTransformSetUsageTransformTracker", member);
          set_flat_array(object, at, 4, bit_words(t == 0 ? source : none, bone_count));
          // Constraint: an hkBitField is its word array followed by the bit count.
          put_u32(object, at + 16, static_cast<std::uint32_t>(bone_count));
        }
      }
    }
  }
}

}  // namespace fo4::cloth::detail
