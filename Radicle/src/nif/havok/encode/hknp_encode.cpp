#include "hknp_encode_internal.hpp"

#include <algorithm>
#include <utility>

// --- hknp_encode.cpp ---
namespace fo4::nif {
namespace {

using namespace hknp_detail;

constexpr std::uint32_t k_vertex_w = 0x3f000000U;
constexpr std::uint32_t k_one_w = 0x3f800000U;
constexpr std::uint32_t k_sphere_flags = 0x01000111U;
constexpr std::uint32_t k_capsule_flags = 0x010001c3U;
constexpr std::uint32_t k_spare_plane_w = 0xff7fffeeU;
constexpr std::uint8_t k_capsule_face_min_half_angle = 4;
constexpr std::uint8_t k_box_face_min_half_angle = 128;
constexpr std::uint32_t k_box_shape_flags = 0x01000143U;
constexpr float k_box_max_radius = 0.01f;
constexpr float k_capsule_pad_divisor = 99.0f;
constexpr std::size_t k_max_convex_vertices = 255;
constexpr std::size_t k_max_loop = 0xFF;

struct ClassHash {
  std::string_view name;
  std::uint32_t hash;
};

constexpr std::array<ClassHash, 16> k_class_hashes{{
    {"hkClass", 0x33d42383U},
    {"hkClassMember", 0xb0efa719U},
    {"hkClassEnum", 0x8a3609cfU},
    {"hkClassEnumItem", 0xce6f8a6cU},
    {"hknpPhysicsSystemData", 0xb857718bU},
    {"hknpConvexPolytopeShape", 0x3ce9b3e3U},
    {"hkRefCountedProperties", 0x7c574867U},
    {"hknpShapeMassProperties", 0xe9191728U},
    {"hknpSphereShape", 0x741e9012U},
    {"hknpCapsuleShape", 0x60a75f4cU},
    {"hknpConvexShape", 0xc8f7c10dU},
    {"hknpDynamicCompoundShape", 0x4620d11cU},
    {"hknpDynamicCompoundShapeData", 0xf33dc3ccU},
    {"hknpCompressedMeshShape", 0x5f60d536U},
    {"hknpCompressedMeshShapeData", 0xa2bdfc59U},
    {"hknpBSMaterialProperties", 0xa3e47a9aU},
}};

template <std::size_t N>
bool all_finite(const std::array<float, N>& values) {
  return std::all_of(values.begin(), values.end(), [](float value) { return std::isfinite(value); });
}

void put_array(HknpPackObject& object, std::size_t field, std::size_t count, std::size_t payload) {
  put_u16(object, field, to_u16(count));
  put_u16(object, field + 2, to_u16(payload - field));
}

void put_packed_vec3(HknpPackObject& object, std::size_t at, const HknpVec3& value) {
  float largest = 0.0f;
  for (const float component : value) largest = std::max(largest, std::fabs(component));
  int exponent = -96;
  if (largest > 0.0f) static_cast<void>(std::frexp(largest, &exponent));
  exponent = std::max(exponent, -96);
  const float scale = std::ldexp(1.0f, -exponent) * 32768.0f;
  for (std::size_t k = 0; k < 3; ++k) {
    double mantissa = std::round(static_cast<double>(value[k]) * static_cast<double>(scale));
    mantissa = std::clamp(mantissa, -32768.0, 32767.0);
    put_u16(object, at + 2 * k, static_cast<std::uint16_t>(static_cast<std::int16_t>(mantissa)));
  }
  put_u16(object, at + 6, static_cast<std::uint16_t>((exponent + 96) << 7));
}

HknpPackObject make_mass(const HknpMassProperties& mass) {
  HknpPackObject object = make_object("hknpShapeMassProperties", 0x30);
  put_packed_vec3(object, 0x10, mass.center);
  put_packed_vec3(object, 0x18, mass.inertia_raw);
  put_u32(object, 0x20, static_cast<std::uint32_t>(mass.packed_orientation));
  put_u32(object, 0x24, static_cast<std::uint32_t>(mass.packed_orientation >> 32));
  put_f32(object, 0x28, mass.mass);
  put_f32(object, 0x2c, mass.volume);
  return object;
}

HknpPackObject make_refcounted_properties(std::uint32_t mass_object) {
  HknpPackObject object = make_object("hkRefCountedProperties", 0x20);
  put_u32(object, 8, 1);
  put_u32(object, 12, 0x80000001U);
  put_u32(object, 24, 0xF100U);
  add_local(object, 0, 16);
  add_global(object, 16, mass_object);
  return object;
}

HknpPackObject make_sphere_object(const HknpShape& shape) {
  HknpPackObject object = make_object("hknpSphereShape", 0x80);
  put_u32(object, 0x10, k_sphere_flags);
  put_f32(object, 0x14, shape.radius);
  put_u32(object, 0x18, shape.material_crc);
  put_array(object, 0x30, 4, 0x40);
  for (std::size_t i = 0; i < 4; ++i) {
    put_vec3(object, 0x40 + 16 * i, shape.point_a);
    put_u32(object, 0x40 + 16 * i + 12, k_vertex_w);
  }
  return object;
}

HknpPackObject make_convex_object(const HknpShape& shape) {
  const std::size_t count = shape.vertices.size();
  if (count > k_max_convex_vertices) {
    throw std::invalid_argument("a convex shape holds at most 255 vertices");
  }
  HknpPackObject object = make_object("hknpConvexShape", align16(0x40 + 16 * count));
  put_u32(object, 0x10, shape.shape_flags);
  put_f32(object, 0x14, shape.convex_radius);
  put_u32(object, 0x18, shape.material_crc);
  put_array(object, 0x30, count, 0x40);
  for (std::size_t i = 0; i < count; ++i) {
    put_vec3(object, 0x40 + 16 * i, shape.vertices[i]);
    put_u32(object, 0x40 + 16 * i + 12, k_vertex_w | static_cast<std::uint32_t>(i));
  }
  return object;
}

HknpPackObject make_polytope_object(const HknpShape& shape) {
  const std::size_t nv = shape.vertices.size();
  const std::size_t np = shape.planes.size();
  const std::size_t nf = shape.faces.size();
  if (shape.face_min_half_angles.size() != nf) {
    throw std::invalid_argument("each polytope face needs a min half angle");
  }
  std::size_t ni = 0;
  std::size_t used = 0;
  for (const auto& loop : shape.faces) {
    if (loop.size() > k_max_loop) {
      throw std::invalid_argument("a polytope face loop holds at most 255 indices");
    }
    ni += loop.size();
    for (const std::uint8_t index : loop) {
      if (std::size_t{index} >= nv) {
        throw std::invalid_argument("a polytope face names a vertex outside the vertex list");
      }
      used = std::max(used, std::size_t{index} + 1);
    }
  }
  const std::size_t last_used = used == 0 ? 0 : used - 1;
  const std::size_t va = 0x50;
  const std::size_t pa = va + 16 * nv;
  const std::size_t fa = pa + 16 * np;
  const std::size_t ia = fa + 4 * ((nf + 3) / 4 * 4);
  HknpPackObject object = make_object("hknpConvexPolytopeShape", align16(ia + ni));
  put_u32(object, 0x10, shape.shape_flags);
  put_f32(object, 0x14, shape.convex_radius);
  put_u32(object, 0x18, shape.material_crc);
  put_array(object, 0x30, nv, va);
  put_array(object, 0x40, np, pa);
  put_array(object, 0x44, nf, fa);
  put_array(object, 0x48, ni, ia);
  for (std::size_t i = 0; i < nv; ++i) {
    const auto w_index = static_cast<std::uint32_t>(std::min(i, last_used));
    put_vec3(object, va + 16 * i, shape.vertices[i]);
    put_u32(object, va + 16 * i + 12, k_vertex_w | w_index);
  }
  for (std::size_t i = 0; i < np; ++i) put_vec4(object, pa + 16 * i, shape.planes[i]);
  std::size_t first = 0;
  for (std::size_t f = 0; f < nf; ++f) {
    const auto& loop = shape.faces[f];
    put_u16(object, fa + 4 * f, to_u16(first));
    put_u8(object, fa + 4 * f + 2, static_cast<std::uint8_t>(loop.size()));
    put_u8(object, fa + 4 * f + 3, shape.face_min_half_angles[f]);
    for (std::size_t k = 0; k < loop.size(); ++k) object.bytes[ia + first + k] = std::byte{loop[k]};
    first += loop.size();
  }
  return object;
}

HknpPackObject make_capsule_object(const HknpShape& shape) {
  const float core = shape.radius * hknp_detail::k_capsule_core_factor;
  const float pad = core / k_capsule_pad_divisor;
  const HknpVec3& a = shape.point_a;
  const HknpVec3& b = shape.point_b;
  const HknpVec3 ab = subtracted(b, a);
  const float length = std::sqrt(dot(ab, ab));
  HknpVec3 axis{0.0f, 0.0f, 1.0f};
  if (length > 1e-12f) axis = scaled(ab, 1.0f / length);
  const HknpVec3 e0 = scaled(axis, -1.0f);
  std::size_t pick_axis = 0;
  for (std::size_t k = 1; k < 3; ++k) {
    if (std::fabs(e0[k]) < std::fabs(e0[pick_axis])) pick_axis = k;
  }
  HknpVec3 pick{};
  pick[pick_axis] = 1.0f;
  const HknpVec3 across = added(pick, scaled(e0, -dot(pick, e0)));
  const HknpVec3 e1 = scaled(across, 1.0f / std::sqrt(dot(across, across)));
  const HknpVec3 e2 = cross(axis, e1);
  const HknpVec3 centre = scaled(added(a, b), 0.5f);
  const float hl = length / 2.0f + pad;

  HknpPackObject object = make_object("hknpCapsuleShape", 0x1b0);
  put_u32(object, 0x10, k_capsule_flags);
  put_f32(object, 0x14, core);
  put_u32(object, 0x18, shape.material_crc);
  put_array(object, 0x30, 8, 0x70);
  put_array(object, 0x40, 8, 0xf0);
  put_array(object, 0x44, 6, 0x170);
  put_array(object, 0x48, 24, 0x190);
  put_vec3(object, 0x50, a);
  put_u32(object, 0x5c, k_one_w);
  put_vec3(object, 0x60, b);
  put_u32(object, 0x6c, k_one_w);
  for (std::size_t i = 0; i < 8; ++i) {
    const float along = (i & 1U) != 0 ? hl : -hl;
    const float across_e1 = (i & 2U) != 0 ? pad : -pad;
    const float across_e2 = (i & 4U) != 0 ? pad : -pad;
    const HknpVec3 offset = added(scaled(e0, along), added(scaled(e1, across_e1), scaled(e2, across_e2)));
    put_vec3(object, 0x70 + 16 * i, added(centre, offset));
    put_u32(object, 0x70 + 16 * i + 12, k_vertex_w | static_cast<std::uint32_t>(i));
  }
  const std::array<HknpVec3, 6> normals{{e1, scaled(e2, -1.0f), e2, scaled(e1, -1.0f), e0, scaled(e0, -1.0f)}};
  const std::array<float, 6> extents{pad, pad, pad, pad, hl, hl};
  for (std::size_t p = 0; p < 6; ++p) {
    const float w = -(dot(normals[p], centre) + extents[p]);
    put_vec4(object, 0xf0 + 16 * p, HknpVec4{normals[p][0], normals[p][1], normals[p][2], w});
  }
  put_u32(object, 0x15c, k_spare_plane_w);
  put_u32(object, 0x16c, k_spare_plane_w);
  constexpr std::array<std::uint8_t, 24> indices{7, 6, 2, 3, 3, 2, 0, 1, 7, 5, 4, 6,
                                                 1, 0, 4, 5, 1, 5, 7, 3, 2, 6, 4, 0};
  for (std::size_t f = 0; f < 6; ++f) {
    put_u16(object, 0x170 + 4 * f, to_u16(f * 4));
    put_u8(object, 0x170 + 4 * f + 2, 4);
    put_u8(object, 0x170 + 4 * f + 3, k_capsule_face_min_half_angle);
  }
  for (std::size_t i = 0; i < indices.size(); ++i) put_u8(object, 0x190 + i, indices[i]);
  return object;
}

HknpPackObject encode_shape(const HknpShape& shape) {
  const bool sphere_or_capsule =
      shape.kind == HknpShapeKind::sphere || shape.kind == HknpShapeKind::capsule;
  if (sphere_or_capsule && !(shape.radius > 0.0f)) {
    throw std::invalid_argument("a sphere or capsule needs a positive radius");
  }
  if (shape.kind == HknpShapeKind::sphere) return make_sphere_object(shape);
  if (shape.kind == HknpShapeKind::capsule) return make_capsule_object(shape);
  if (shape.kind == HknpShapeKind::scaled_convex) {
    throw std::invalid_argument("a scaled convex shape is not authored; scale the compound instance instead");
  }
  if (shape.kind == HknpShapeKind::convex && shape.class_name == "hknpConvexShape") return make_convex_object(shape);
  if (shape.kind == HknpShapeKind::convex && shape.class_name == "hknpConvexPolytopeShape") {
    return make_polytope_object(shape);
  }
  throw std::invalid_argument("shape class " + shape.class_name + " cannot be authored");
}

void add_class(HknpPackfile& pack, const std::string& name) {
  for (const auto& known : pack.classes) {
    if (known.name == name) return;
  }
  const auto found = std::find_if(k_class_hashes.begin(), k_class_hashes.end(),
                                  [&name](const ClassHash& entry) { return entry.name == name; });
  if (found != k_class_hashes.end()) pack.classes.push_back(HknpClassName{found->hash, name});
}

}

HknpShape make_hknp_box(const HknpVec3& center, const HknpVec3& half_extents, std::uint32_t material_crc) {
  if (!all_finite(half_extents) ||
      std::any_of(half_extents.begin(), half_extents.end(), [](float half) { return !(half > 0.0f); })) {
    throw std::invalid_argument("box half extents must be finite and positive");
  }
  const float smallest_half = std::min({half_extents[0], half_extents[1], half_extents[2]});
  const float radius = std::min(k_box_max_radius, smallest_half / 2.0f);
  const HknpVec3 inner{half_extents[0] - radius, half_extents[1] - radius, half_extents[2] - radius};
  HknpShape shape;
  shape.kind = HknpShapeKind::convex;
  shape.class_name = "hknpConvexPolytopeShape";
  shape.shape_flags = k_box_shape_flags;
  shape.convex_radius = radius;
  shape.material_crc = material_crc;
  constexpr std::array<float, 8> sign_x{1, 1, 1, -1, 1, -1, -1, -1};
  constexpr std::array<float, 8> sign_y{1, -1, 1, 1, -1, 1, -1, -1};
  constexpr std::array<float, 8> sign_z{1, 1, -1, 1, -1, -1, 1, -1};
  for (std::size_t i = 0; i < 8; ++i) {
    shape.vertices.push_back({center[0] + sign_x[i] * inner[0], center[1] + sign_y[i] * inner[1],
                              center[2] + sign_z[i] * inner[2]});
  }
  const std::array<HknpVec3, 6> normals{{{0, 0, 1}, {0, 0, -1}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}}};
  const std::array<std::size_t, 6> axes{2, 2, 0, 0, 1, 1};
  for (std::size_t p = 0; p < 6; ++p) {
    const auto& n = normals[p];
    shape.planes.push_back({n[0], n[1], n[2], -(dot(n, center) + inner[axes[p]])});
  }
  shape.planes.push_back({0.0f, 0.0f, 1.0f, 0.0f});
  shape.planes.push_back({0.0f, 0.0f, 0.0f, 0.0f});
  constexpr std::array<std::array<std::uint8_t, 4>, 6> loops{
      {{0, 3, 6, 1}, {7, 5, 2, 4}, {0, 1, 4, 2}, {3, 5, 7, 6}, {5, 3, 0, 2}, {7, 4, 1, 6}}};
  for (const auto& loop : loops) {
    shape.faces.emplace_back(loop.begin(), loop.end());
    shape.face_min_half_angles.push_back(k_box_face_min_half_angle);
  }
  const float hx = half_extents[0];
  const float hy = half_extents[1];
  const float hz = half_extents[2];
  const float volume = 8.0f * hx * hy * hz;
  shape.has_mass_properties = true;
  shape.mass_properties.center = center;
  shape.mass_properties.volume = volume;
  shape.mass_properties.mass = volume;
  shape.mass_properties.inertia_raw = {volume * (hy * hy + hz * hz) / 2.0f, volume * (hx * hx + hz * hz) / 2.0f,
                                       volume * (hx * hx + hy * hy) / 2.0f};
  shape.mass_properties.packed_orientation = k_identity_mass_orientation;
  return shape;
}

namespace hknp_detail {

std::uint32_t append_shape(HknpPackfile& pack, const HknpShape& shape) {
  if (shape.kind == HknpShapeKind::compound) {
    throw std::invalid_argument("a compound body is authored from its children");
  }
  const auto first = static_cast<std::uint32_t>(pack.objects.size());
  if (shape.kind == HknpShapeKind::compressed_mesh) {
    std::vector<HknpPackObject> objects = encode_mesh_objects(shape, first);
    for (auto& object : objects)
      pack.objects.push_back(std::move(object));
    return first;
  }
  HknpPackObject object = encode_shape_object(shape);
  const bool with_mass = shape.kind == HknpShapeKind::convex && shape.has_mass_properties;
  if (with_mass)
    add_global(object, 0x20, first + 1);
  pack.objects.push_back(std::move(object));
  if (with_mass) {
    pack.objects.push_back(make_properties_object(first + 2));
    pack.objects.push_back(make_mass_object(shape.mass_properties));
  }
  return first;
}

HknpPackObject encode_shape_object(const HknpShape& shape) { return encode_shape(shape); }

bool shape_is_finite(const HknpShape& shape) {
  if (!std::isfinite(shape.radius) || !std::isfinite(shape.convex_radius)) return false;
  if (!all_finite(shape.point_a) || !all_finite(shape.point_b)) return false;
  for (const auto& vertex : shape.vertices) {
    if (!all_finite(vertex)) return false;
  }
  for (const auto& vertex : shape.mesh_vertices) {
    if (!all_finite(vertex)) return false;
  }
  const std::size_t face_planes = std::min(shape.planes.size(), shape.faces.size());
  for (std::size_t i = 0; i < face_planes; ++i) {
    if (!all_finite(shape.planes[i])) return false;
  }
  if (!shape.has_mass_properties) return true;
  const auto& mass = shape.mass_properties;
  return all_finite(mass.center) && all_finite(mass.inertia_raw) && std::isfinite(mass.volume) &&
         std::isfinite(mass.mass);
}

void add_pack_class(HknpPackfile& pack, const std::string& name) { add_class(pack, name); }

HknpPackObject make_mass_object(const HknpMassProperties& mass) { return make_mass(mass); }

HknpPackObject make_properties_object(std::uint32_t mass_object) { return make_refcounted_properties(mass_object); }

}

}

// --- hknp_encode_compound.cpp ---
namespace fo4::nif {
namespace {

using namespace hknp_detail;

constexpr std::uint32_t k_dynamic_compound_flags = 0x02020004U;
constexpr std::uint32_t k_half_w = 0x3f000000U;
constexpr std::size_t k_instance_base = 0xd0;
constexpr std::size_t k_instance_stride = 0x80;
constexpr std::size_t k_node_base = 0x40;
constexpr std::size_t k_node_stride = 0x20;
constexpr std::size_t k_max_children = 4096;
constexpr float k_empty_min = 3.402823466e+38f;
constexpr float k_empty_max = -3.402823466e+38f;

struct Box {
  HknpVec3 low{k_empty_min, k_empty_min, k_empty_min};
  HknpVec3 high{k_empty_max, k_empty_max, k_empty_max};
};

void expand(Box& box, const HknpVec3& point) {
  for (std::size_t k = 0; k < 3; ++k) {
    box.low[k] = std::min(box.low[k], point[k]);
    box.high[k] = std::max(box.high[k], point[k]);
  }
}

void merge(Box& into, const Box& other) {
  for (std::size_t k = 0; k < 3; ++k) {
    into.low[k] = std::min(into.low[k], other.low[k]);
    into.high[k] = std::max(into.high[k], other.high[k]);
  }
}

bool box_is_finite(const Box& box) {
  for (std::size_t k = 0; k < 3; ++k) {
    if (!std::isfinite(box.low[k]) || !std::isfinite(box.high[k]) || box.low[k] > box.high[k]) return false;
  }
  return true;
}

Box shape_box(const HknpShape& shape) {
  Box box;
  switch (shape.kind) {
    case HknpShapeKind::sphere:
      for (std::size_t k = 0; k < 3; ++k) {
        box.low[k] = shape.point_a[k] - shape.radius;
        box.high[k] = shape.point_a[k] + shape.radius;
      }
      return box;
    case HknpShapeKind::capsule:
      for (std::size_t k = 0; k < 3; ++k) {
        box.low[k] = std::min(shape.point_a[k], shape.point_b[k]) - shape.radius;
        box.high[k] = std::max(shape.point_a[k], shape.point_b[k]) + shape.radius;
      }
      return box;
    case HknpShapeKind::convex:
      if (shape.vertices.empty()) {
        throw std::invalid_argument("a convex compound child needs vertices to bound");
      }
      for (const auto& vertex : shape.vertices) expand(box, vertex);
      for (std::size_t k = 0; k < 3; ++k) {
        box.low[k] -= shape.convex_radius;
        box.high[k] += shape.convex_radius;
      }
      return box;
    case HknpShapeKind::compressed_mesh:
      if (shape.mesh_triangles.empty()) {
        throw std::invalid_argument("a compressed mesh compound child needs triangles to bound");
      }
      for (const auto& triangle : shape.mesh_triangles) {
        const std::size_t used = triangle.quad ? 4 : 3;
        for (std::size_t k = 0; k < used; ++k) {
          if (triangle.indices[k] >= shape.mesh_vertices.size()) {
            throw std::invalid_argument("a compressed mesh compound child names a vertex outside its list");
          }
          expand(box, shape.mesh_vertices[triangle.indices[k]]);
        }
      }
      return box;
    case HknpShapeKind::scaled_convex:
      throw std::invalid_argument("a scaled convex compound child is not authored; scale the instance instead");
    case HknpShapeKind::compound:
      throw std::invalid_argument("a compound cannot hold another compound");
  }
  throw std::invalid_argument("unknown compound child shape kind");
}

Box placed_box(const Box& box, const HknpInstance& placement) {
  Box out;
  for (int corner = 0; corner < 8; ++corner) {
    HknpVec3 point{(corner & 1) != 0 ? box.high[0] : box.low[0], (corner & 2) != 0 ? box.high[1] : box.low[1],
                   (corner & 4) != 0 ? box.high[2] : box.low[2]};
    for (std::size_t k = 0; k < 3; ++k) point[k] *= placement.scale[k];
    const HknpVec3 rotated{dot(placement.rotation_rows[0], point), dot(placement.rotation_rows[1], point),
                           dot(placement.rotation_rows[2], point)};
    expand(out, added(rotated, placement.translation));
  }
  return out;
}

bool placement_is_finite(const HknpInstance& placement) {
  for (const auto& row : placement.rotation_rows) {
    for (const float value : row) {
      if (!std::isfinite(value)) return false;
    }
  }
  for (std::size_t k = 0; k < 3; ++k) {
    if (!std::isfinite(placement.translation[k]) || !std::isfinite(placement.scale[k])) return false;
    if (placement.scale[k] == 0.0f) return false;
  }
  return true;
}

struct TreeNode {
  Box box;
  std::size_t parent{0};
  std::size_t left{0};
  std::size_t right{0};
  std::size_t instance{0};
  bool leaf{false};
};

std::size_t build_tree(std::vector<TreeNode>& nodes, std::vector<std::size_t>& order, const std::vector<Box>& boxes,
                       std::size_t first, std::size_t last, std::size_t parent) {
  const std::size_t self = nodes.size();
  TreeNode node;
  node.parent = parent;
  for (std::size_t k = first; k < last; ++k) merge(node.box, boxes[order[k]]);
  nodes.push_back(node);
  if (last - first == 1) {
    nodes[self].leaf = true;
    nodes[self].instance = order[first];
    return self;
  }
  std::size_t axis = 0;
  for (std::size_t k = 1; k < 3; ++k) {
    if (nodes[self].box.high[k] - nodes[self].box.low[k] >
        nodes[self].box.high[axis] - nodes[self].box.low[axis]) {
      axis = k;
    }
  }
  std::stable_sort(order.begin() + static_cast<std::ptrdiff_t>(first), order.begin() + static_cast<std::ptrdiff_t>(last),
                   [&boxes, axis](std::size_t a, std::size_t b) {
                     return boxes[a].low[axis] + boxes[a].high[axis] < boxes[b].low[axis] + boxes[b].high[axis];
                   });
  const std::size_t mid = first + (last - first) / 2;
  nodes[self].left = build_tree(nodes, order, boxes, first, mid, self);
  nodes[self].right = build_tree(nodes, order, boxes, mid, last, self);
  return self;
}

HknpPackObject make_compound_data(const std::vector<Box>& boxes, std::vector<std::size_t>& leaf_of_instance) {
  const std::size_t count = boxes.size();
  const std::size_t records = 2 * count + 1;
  HknpPackObject object = make_object("hknpDynamicCompoundShapeData", k_node_base + k_node_stride * records);
  put_u32(object, 0x18, static_cast<std::uint32_t>(records));
  put_u32(object, 0x1c, 0x80000000U | static_cast<std::uint32_t>(records));
  put_u32(object, 0x20, static_cast<std::uint32_t>(2 * count));
  put_u32(object, 0x28, static_cast<std::uint32_t>(count));
  put_u32(object, 0x30, 1);
  add_local(object, 0x10, static_cast<std::uint32_t>(k_node_base));

  std::vector<TreeNode> nodes(1);
  std::vector<std::size_t> order(count);
  for (std::size_t i = 0; i < count; ++i) order[i] = i;
  build_tree(nodes, order, boxes, 0, count, 0);

  leaf_of_instance.assign(count, 0);
  for (std::size_t i = 1; i < nodes.size(); ++i) {
    const TreeNode& node = nodes[i];
    const std::size_t at = k_node_base + k_node_stride * i;
    put_vec3(object, at, node.box.low);
    put_u32(object, at + 0x0c, k_half_w | static_cast<std::uint32_t>(node.parent));
    put_vec3(object, at + 0x10, node.box.high);
    if (node.leaf) {
      put_u16(object, at + 0x1c, 0);
      put_u16(object, at + 0x1e, to_u16(node.instance));
      leaf_of_instance[node.instance] = i;
    } else {
      put_u16(object, at + 0x1c, to_u16(i + 1));
      put_u16(object, at + 0x1e, to_u16(node.right));
    }
  }
  return object;
}

void put_instance(HknpPackObject& object, std::size_t at, const HknpInstance& placement, std::size_t leaf) {
  for (std::size_t row = 0; row < 3; ++row) put_vec3(object, at + 0x10 * row, placement.rotation_rows[row]);
  put_f32(object, at + 0x0c, 0.5f);
  put_f32(object, at + 0x1c, 0.0f);
  put_f32(object, at + 0x2c, 0.5f);
  put_vec3(object, at + 0x30, placement.translation);
  put_u32(object, at + 0x3c, k_half_w | static_cast<std::uint32_t>(leaf));
  put_vec3(object, at + 0x40, placement.scale);
  put_f32(object, at + 0x4c, 1.0f);
  put_u32(object, at + 0x58, 0xffffffffU);
}

}

namespace hknp_detail {

std::uint32_t append_compound_shape(HknpPackfile& pack, const std::vector<HknpCompoundChild>& children) {
  if (children.empty() || children.size() > k_max_children) {
    throw std::invalid_argument("a compound needs between 1 and 4096 children");
  }
  std::vector<Box> placed_boxes;
  Box compound_box;
  placed_boxes.reserve(children.size());
  for (const auto& child : children) {
    if (!placement_is_finite(child.placement)) {
      throw std::invalid_argument("a compound instance transform must be finite with a non-zero scale");
    }
    const Box local = shape_box(child.shape);
    if (!box_is_finite(local)) {
      throw std::invalid_argument("a compound child has no finite bounds");
    }
    const Box placed = placed_box(local, child.placement);
    placed_boxes.push_back(placed);
    merge(compound_box, placed);
  }

  const std::size_t compound_index = pack.objects.size();
  pack.objects.push_back(make_object("hknpDynamicCompoundShape", 0));

  std::vector<std::size_t> leaf_of_instance;
  HknpPackObject data = make_compound_data(placed_boxes, leaf_of_instance);

  std::vector<std::uint32_t> child_objects;
  child_objects.reserve(children.size());
  for (const auto& child : children) child_objects.push_back(append_shape(pack, child.shape));

  const std::size_t data_index = pack.objects.size();
  pack.objects.push_back(std::move(data));

  HknpPackObject compound =
      make_object("hknpDynamicCompoundShape", k_instance_base + k_instance_stride * children.size());
  put_u32(compound, 0x10, k_dynamic_compound_flags);
  put_f32(compound, 0x14, 0.0f);
  put_u32(compound, 0x18, children.front().shape.material_crc);
  put_u32(compound, 0x30, 0xffffffffU);
  put_u32(compound, 0x44, 0x80000000U);
  put_u32(compound, 0x54, 0x80000000U);
  put_u32(compound, 0x58, 0xffffffffU);
  put_array_descriptor(compound, 0x60, static_cast<std::uint32_t>(children.size()),
                       0x80000000U | static_cast<std::uint32_t>(children.size()));
  add_local(compound, 0x60, static_cast<std::uint32_t>(k_instance_base));
  put_u32(compound, 0x70, 0xffffffffU);
  put_vec3(compound, 0x80, compound_box.low);
  put_f32(compound, 0x8c, 0.5f);
  put_vec3(compound, 0x90, compound_box.high);
  put_u32(compound, 0xa0, 1);
  for (std::size_t i = 0; i < children.size(); ++i) {
    put_instance(compound, k_instance_base + k_instance_stride * i, children[i].placement, leaf_of_instance[i]);
    add_global(compound, static_cast<std::uint32_t>(k_instance_base + k_instance_stride * i + 0x50),
               static_cast<std::uint32_t>(child_objects[i]));
  }
  add_global(compound, 0xc0, static_cast<std::uint32_t>(data_index));
  pack.objects[compound_index] = std::move(compound);
  return static_cast<std::uint32_t>(compound_index);
}

}
}
