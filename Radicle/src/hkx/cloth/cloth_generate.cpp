#include "fo4/hkx/cloth/edit.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>

#include <nlohmann/json.hpp>

#include "../../nif/shape/shape_ops_internal.hpp"
#include "../../nif/write/write_model.hpp"
#include "../../nif/write/write_refs.hpp"
#include "cloth_mesh.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/shader.hpp"
#include "fo4/nif/skin/skin.hpp"

namespace fo4::cloth {
namespace {

using namespace detail;
using nlohmann::json;
namespace wd = fo4::nif::write_detail;
using fo4::nif::Bone;
using fo4::nif::NifFile;
using fo4::nif::Shape;

constexpr std::string_view k_standard = "hclStandardLinkConstraintSet";
constexpr std::string_view k_stretch = "hclStretchLinkConstraintSet";
constexpr std::string_view k_bend = "hclBendStiffnessConstraintSet";
constexpr std::string_view k_local = "hclLocalRangeConstraintSet";
constexpr std::size_t k_skin_bone_limit = 255;
constexpr std::uint32_t k_skinned_shader_flag = 0x2U;
// Constraint: existing skin bind transforms must agree with the donor skeleton this closely, in game units.
constexpr float k_bind_tolerance = 1.0f;

struct Options {
  std::optional<std::uint32_t> mesh_block;
  std::vector<std::uint32_t> render_blocks;
  float pin_fraction{0.0f};
  std::string anchor;
  float max_distance{std::numeric_limits<float>::max()};
};

Options parse_options(std::string_view text) {
  Options out;
  try {
    const json document = json::parse(text.begin(), text.end());
    if (!document.is_object()) throw std::invalid_argument("cloth generate options must be an object");
    if (document.contains("meshBlock")) out.mesh_block = document.at("meshBlock").get<std::uint32_t>();
    if (document.contains("renderBlocks")) {
      out.render_blocks = document.at("renderBlocks").get<std::vector<std::uint32_t>>();
    }
    out.pin_fraction = document.at("pinFraction").get<float>();
    if (document.contains("anchor")) out.anchor = document.at("anchor").get<std::string>();
    if (document.contains("maxDistance")) out.max_distance = document.at("maxDistance").get<float>();
  } catch (const json::exception& error) {
    throw std::invalid_argument(std::string("cloth generate options: ") + error.what());
  }
  if (!(out.pin_fraction > 0.0f && out.pin_fraction < 1.0f)) {
    throw std::invalid_argument("pinFraction must be above 0 and below 1");
  }
  if (!(out.max_distance > 0.0f)) throw std::invalid_argument("maxDistance must be greater than zero");
  return out;
}

std::vector<SkeletonBone> read_skeleton(const HknpPackObject& object) {
  for (const std::string_view member : {"referenceFloats", "floatSlots", "localFrames", "partitions"}) {
    if (get_u32(object, field("hkaSkeleton", member) + 8) != 0) {
      throw std::invalid_argument("the donor skeleton carries " + std::string(member) + ", which cannot be rebuilt");
    }
  }
  const std::size_t bone_size = class_size("hkaBone");
  const auto bones = array_of(object, field("hkaSkeleton", "bones"), bone_size);
  const auto parents = array_of(object, field("hkaSkeleton", "parentIndices"), 2);
  const auto poses = array_of(object, field("hkaSkeleton", "referencePose"), 4 * k_pose_floats);
  if (parents.count != bones.count || poses.count != bones.count) {
    throw std::invalid_argument("the donor skeleton lists differ in length");
  }
  std::vector<SkeletonBone> out(bones.count);
  for (std::size_t i = 0; i < bones.count; ++i) {
    const std::size_t at = bones.offset + bone_size * i;
    out[i].name = get_string(object, at + field("hkaBone", "name"));
    out[i].locked = get_u8(object, at + field("hkaBone", "lockTranslation"));
    out[i].parent = static_cast<std::int16_t>(get_u16(object, parents.offset + 2 * i));
    if (out[i].parent >= static_cast<int>(i)) throw std::invalid_argument("the donor skeleton is out of order");
    for (std::size_t k = 0; k < k_pose_floats; ++k) {
      out[i].pose[k] = get_f32(object, poses.offset + 4 * k_pose_floats * i + 4 * k);
    }
  }
  return out;
}

std::array<float, 4> quaternion_of(const Matrix& value) {
  const auto& m = value.m;
  const double trace = m[0][0] + m[1][1] + m[2][2];
  std::array<double, 4> q{};
  if (trace > 0.0) {
    const double s = std::sqrt(trace + 1.0) * 2.0;
    q = {(m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s, s / 4.0};
  } else {
    std::size_t i = m[1][1] > m[0][0] ? 1 : 0;
    if (m[2][2] > m[i][i]) i = 2;
    const std::size_t j = (i + 1) % 3, k = (i + 2) % 3;
    const double s = std::sqrt(m[i][i] - m[j][j] - m[k][k] + 1.0) * 2.0;
    q[i] = s / 4.0;
    q[j] = (m[j][i] + m[i][j]) / s;
    q[k] = (m[k][i] + m[i][k]) / s;
    q[3] = (m[k][j] - m[j][k]) / s;
  }
  return {static_cast<float>(q[0]), static_cast<float>(q[1]), static_cast<float>(q[2]), static_cast<float>(q[3])};
}

void rebuild_skeleton(HknpPackObject& object, const std::vector<SkeletonBone>& bones) {
  const std::size_t header = class_size("hkaSkeleton");
  const std::size_t name_at = field("hkaSkeleton", "name");
  const std::string name = get_string(object, name_at);
  object.bytes.resize(header);
  object.local.clear();

  const auto reserve = [&object](std::size_t size) {
    const std::size_t at = (object.bytes.size() + 15U) & ~std::size_t{15};
    object.bytes.resize(at + size, std::byte{0});
    return at;
  };
  const auto point = [&object](std::size_t source, std::size_t target) {
    object.local.push_back({static_cast<std::uint32_t>(source), static_cast<std::uint32_t>(target)});
  };
  const auto text = [&](std::size_t source, const std::string& value) {
    const std::size_t at = reserve(value.size() + 1);
    for (std::size_t i = 0; i < value.size(); ++i) object.bytes[at + i] = static_cast<std::byte>(value[i]);
    point(source, at);
  };
  const auto array = [&](std::string_view member, std::size_t element) {
    const std::size_t at = field("hkaSkeleton", member);
    const std::size_t data = reserve(element * bones.size());
    point(at, data);
    put_u32(object, at + 8, static_cast<std::uint32_t>(bones.size()));
    put_u32(object, at + 12, static_cast<std::uint32_t>(bones.size()) | 0x80000000U);
    return data;
  };

  text(name_at, name);
  const std::size_t parents = array("parentIndices", 2);
  for (std::size_t i = 0; i < bones.size(); ++i) {
    put_u16(object, parents + 2 * i, static_cast<std::uint16_t>(static_cast<std::int16_t>(bones[i].parent)));
  }
  const std::size_t bone_size = class_size("hkaBone");
  const std::size_t rows = array("bones", bone_size);
  for (std::size_t i = 0; i < bones.size(); ++i) {
    const std::size_t at = rows + bone_size * i;
    object.bytes[at + field("hkaBone", "lockTranslation")] = static_cast<std::byte>(bones[i].locked);
    text(at + field("hkaBone", "name"), bones[i].name);
  }
  const std::size_t poses = array("referencePose", 4 * k_pose_floats);
  for (std::size_t i = 0; i < bones.size(); ++i) {
    for (std::size_t k = 0; k < k_pose_floats; ++k) {
      put_f32(object, poses + 4 * k_pose_floats * i + 4 * k, bones[i].pose[k]);
    }
  }
}

Matrix matrix_of(const float (&rotation)[9], const float (&offset)[3], float scale) {
  Matrix out;
  for (std::size_t r = 0; r < 3; ++r) {
    for (std::size_t c = 0; c < 3; ++c) out.m[r][c] = static_cast<double>(rotation[3 * r + c]) * scale;
    out.m[r][3] = offset[r];
  }
  return out;
}

Matrix shape_matrix(const NifFile& nif, std::uint32_t block) {
  const auto xf = fo4::nif::shape_to_global(nif, block);
  return matrix_of(xf.r, xf.t, xf.s);
}

Vec3 vertex_of(const Shape& shape, std::size_t i) {
  return {shape.verts[3 * i], shape.verts[3 * i + 1], shape.verts[3 * i + 2]};
}

struct DonorValues {
  float free_mass{0.0f};
  float radius{0.0f};
  float friction{0.0f};
  float standard{0.0f};
  float stretch{0.0f};
  float stretch_slack{1.0f};
  float bend{0.0f};
  std::array<float, 3> range{};
};

float average(double sum, std::size_t count) {
  return count == 0 ? 0.0f : static_cast<float>(sum / static_cast<double>(count));
}

struct LinkRows {
  std::string element;
  std::size_t size{0};
  std::size_t offset{0};
  std::size_t count{0};
};

LinkRows link_rows(const HknpPackObject& object, std::string_view member, std::string_view element) {
  const std::size_t size = class_size(element);
  const auto ref = array_of(object, field(object.class_name, member), size);
  return {std::string(element), size, ref.offset, ref.count};
}

DonorValues donor_values(const HknpPackfile& pack, const SimCloth& cloth) {
  DonorValues out;
  const auto particles = read_particles(pack, cloth);
  const auto pose = read_pose(pack, cloth);
  double mass = 0.0, radius = 0.0, friction = 0.0;
  std::size_t free = 0;
  for (const auto& p : particles) {
    radius += p.radius;
    friction += p.friction;
    if (p.inverse_mass == 0.0f) continue;
    mass += p.mass;
    ++free;
  }
  if (free == 0 || particles.size() != pose.size()) throw std::invalid_argument("the donor cloth has no free particle");
  out.free_mass = average(mass, free);
  out.radius = average(radius, particles.size());
  out.friction = average(friction, particles.size());

  std::set<std::string> seen;
  for (const auto& ref : cloth.sets) {
    const auto& object = pack.objects[ref.object];
    if (!seen.insert(ref.class_name).second) {
      throw std::invalid_argument("the donor cloth has two " + ref.class_name + " sets");
    }
    double first = 0.0, second = 0.0, third = 0.0;
    std::size_t counted = 0;
    if (ref.class_name == k_local) {
      const auto rows = link_rows(object, "localConstraints", "hclLocalRangeConstraintSetLocalConstraint");
      for (std::size_t i = 0; i < rows.count; ++i, ++counted) {
        const std::size_t at = rows.offset + rows.size * i;
        first += get_f32(object, at + field(rows.element, "maximumDistance"));
        second += get_f32(object, at + field(rows.element, "maxNormalDistance"));
        third += get_f32(object, at + field(rows.element, "minNormalDistance"));
      }
      out.range = {average(first, counted), average(second, counted), average(third, counted)};
      continue;
    }
    const bool bend = ref.class_name == k_bend;
    if (!bend && ref.class_name != k_standard && ref.class_name != k_stretch) {
      throw std::invalid_argument("generation cannot fill a " + ref.class_name + "; pick another donor");
    }
    const auto rows = link_rows(object, "links", ref.class_name + "Link");
    for (std::size_t i = 0; i < rows.count; ++i) {
      const std::size_t at = rows.offset + rows.size * i;
      const auto particle = [&](std::string_view member) {
        const auto index = get_u16(object, at + field(rows.element, member));
        if (index >= particles.size()) throw std::invalid_argument("a donor link names a missing particle");
        return static_cast<std::size_t>(index);
      };
      if (bend) {
        double factor = 0.0;
        for (const auto& [p, w] : {std::pair{"particleA", "weightA"}, std::pair{"particleB", "weightB"},
                                   std::pair{"particleC", "weightC"}, std::pair{"particleD", "weightD"}}) {
          const float weight = get_f32(object, at + field(rows.element, w));
          factor += particles[particle(p)].inverse_mass * weight * weight;
        }
        if (!(factor > 0.0)) continue;
        first += get_f32(object, at + field(rows.element, "bendStiffness")) * factor;
        ++counted;
        continue;
      }
      const std::size_t a = particle("particleA");
      const std::size_t b = particle("particleB");
      const float factor =
          ref.class_name == k_stretch ? 1.0f : particles[a].inverse_mass + particles[b].inverse_mass;
      const float apart = length(minus(pose[a], pose[b]));
      if (!(factor > 0.0f) || !(apart > 0.0f)) continue;
      first += get_f32(object, at + field(rows.element, "stiffness")) * factor;
      second += get_f32(object, at + field(rows.element, "restLength")) / apart;
      ++counted;
    }
    if (bend) out.bend = average(first, counted);
    if (ref.class_name == k_standard) out.standard = average(first, counted);
    if (ref.class_name == k_stretch) {
      out.stretch = average(first, counted);
      if (counted > 0) out.stretch_slack = average(second, counted);
    }
  }
  return out;
}

void write_sets(HknpPackfile& pack, const SimCloth& cloth, const MeshData& mesh, const DonorValues& donor) {
  const auto& positions = mesh.positions;
  const auto inverse_mass = [&mesh](std::size_t i) { return mesh.particles[i].inverse_mass; };
  std::map<std::pair<std::uint16_t, std::uint16_t>, std::vector<std::size_t>> edges;
  for (std::size_t t = 0; t < mesh.triangles.size(); ++t) {
    for (std::size_t k = 0; k < 3; ++k) {
      const auto a = mesh.triangles[t][k];
      const auto b = mesh.triangles[t][(k + 1) % 3];
      edges[{std::min(a, b), std::max(a, b)}].push_back(t);
    }
  }
  for (const auto& ref : cloth.sets) {
    auto& object = pack.objects[ref.object];
    if (ref.class_name == k_local) {
      const std::string_view element = "hclLocalRangeConstraintSetLocalConstraint";
      Rows rows{class_size(element), {}};
      for (std::size_t i = 0; i < positions.size(); ++i) {
        if (inverse_mass(i) == 0.0f) continue;
        const std::size_t at = rows.add();
        rows.u16(at + field(element, "particleIndex"), static_cast<std::uint32_t>(i));
        rows.u16(at + field(element, "referenceVertex"), mesh.reference_of[i]);
        rows.f32(at + field(element, "maximumDistance"), donor.range[0]);
        rows.f32(at + field(element, "maxNormalDistance"), donor.range[1]);
        rows.f32(at + field(element, "minNormalDistance"), donor.range[2]);
      }
      set_rows(object, ref.class_name, "localConstraints", rows);
      continue;
    }
    const std::string element = ref.class_name + "Link";
    Rows rows{class_size(element), {}};
    const auto distance_link = [&](std::size_t a, std::size_t b, float rest, float stiffness) {
      const std::size_t at = rows.add();
      rows.u16(at + field(element, "particleA"), static_cast<std::uint32_t>(a));
      rows.u16(at + field(element, "particleB"), static_cast<std::uint32_t>(b));
      rows.f32(at + field(element, "restLength"), rest);
      rows.f32(at + field(element, "stiffness"), stiffness);
    };
    if (ref.class_name == k_standard) {
      for (const auto& entry : edges) {
        const auto edge = entry.first;
        const float factor = inverse_mass(edge.first) + inverse_mass(edge.second);
        if (!(factor > 0.0f)) continue;
        distance_link(edge.first, edge.second, length(minus(positions[edge.first], positions[edge.second])),
                      donor.standard / factor);
      }
    } else if (ref.class_name == k_stretch) {
      for (std::size_t i = 0; i < positions.size(); ++i) {
        if (inverse_mass(i) == 0.0f) continue;
        std::size_t anchor = i;
        float nearest = std::numeric_limits<float>::max();
        for (std::size_t j = 0; j < positions.size(); ++j) {
          if (inverse_mass(j) != 0.0f) continue;
          const float apart = length(minus(positions[i], positions[j]));
          if (apart < nearest) {
            nearest = apart;
            anchor = j;
          }
        }
        if (anchor != i) distance_link(anchor, i, nearest * donor.stretch_slack, donor.stretch);
      }
    } else {
      for (const auto& entry : edges) {
        const auto edge = entry.first;
        const auto& owners = entry.second;
        if (owners.size() != 2) continue;
        const auto opposite = [&](std::size_t t) {
          for (const auto p : mesh.triangles[t]) {
            if (p != edge.first && p != edge.second) return p;
          }
          return edge.first;
        };
        const auto a = opposite(owners[0]);
        const auto b = opposite(owners[1]);
        if (a == b) continue;
        const auto& face = mesh.triangles[owners[0]];
        const Vec3 normal = cross(minus(positions[face[1]], positions[face[0]]),
                                  minus(positions[face[2]], positions[face[0]]));
        const auto bend =
            bend_geometry(positions[a], positions[b], positions[edge.first], positions[edge.second], normal);
        if (!bend) continue;
        const std::array<std::uint16_t, 4> ends{a, b, edge.first, edge.second};
        float factor = 0.0f;
        for (std::size_t k = 0; k < 4; ++k) factor += inverse_mass(ends[k]) * bend->weights[k] * bend->weights[k];
        if (!(factor > 0.0f)) continue;
        const std::size_t at = rows.add();
        const std::array<std::string_view, 4> weight_names{"weightA", "weightB", "weightC", "weightD"};
        const std::array<std::string_view, 4> particle_names{"particleA", "particleB", "particleC", "particleD"};
        for (std::size_t k = 0; k < 4; ++k) {
          rows.f32(at + field(element, weight_names[k]), bend->weights[k]);
          rows.u16(at + field(element, particle_names[k]), ends[k]);
        }
        rows.f32(at + field(element, "bendStiffness"), donor.bend / factor);
        rows.f32(at + field(element, "restCurvature"), bend->curvature);
      }
    }
    set_rows(object, ref.class_name, "links", rows);
  }
}

struct Closest {
  float distance{0.0f};
  std::array<float, 3> barycentric{};
};

Closest closest_on_triangle(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) {
  const Vec3 ab = minus(b, a), ac = minus(c, a), ap = minus(p, a);
  const auto at = [&](float u, float v, float w) {
    const Vec3 q = plus(plus(scaled(a, u), scaled(b, v)), scaled(c, w));
    return Closest{length(minus(p, q)), {u, v, w}};
  };
  const float d1 = dot(ab, ap), d2 = dot(ac, ap);
  if (d1 <= 0.0f && d2 <= 0.0f) return at(1.0f, 0.0f, 0.0f);
  const Vec3 bp = minus(p, b);
  const float d3 = dot(ab, bp), d4 = dot(ac, bp);
  if (d3 >= 0.0f && d4 <= d3) return at(0.0f, 1.0f, 0.0f);
  const float vc = d1 * d4 - d3 * d2;
  if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
    const float v = d1 / (d1 - d3);
    return at(1.0f - v, v, 0.0f);
  }
  const Vec3 cp = minus(p, c);
  const float d5 = dot(ab, cp), d6 = dot(ac, cp);
  if (d6 >= 0.0f && d5 <= d6) return at(0.0f, 0.0f, 1.0f);
  const float vb = d5 * d2 - d1 * d6;
  if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
    const float w = d2 / (d2 - d6);
    return at(1.0f - w, 0.0f, w);
  }
  const float va = d3 * d6 - d5 * d4;
  if (va <= 0.0f && d4 - d3 >= 0.0f && d5 - d6 >= 0.0f) {
    const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
    return at(0.0f, 1.0f - w, w);
  }
  const float scale = 1.0f / (va + vb + vc);
  const float v = vb * scale, w = vc * scale;
  return at(1.0f - v - w, v, w);
}

// Invariant: bone numbers below the triangle count are cloth bones; original skin bones are offset by it.
using Blend = std::vector<std::pair<std::size_t, float>>;

struct RenderShape {
  Shape shape;
  bool skinned{false};
  Matrix to_model;
  std::map<std::size_t, Blend> changed;
  std::set<std::size_t> bones;
};

void bind_vertices(RenderShape& render, const MeshData& mesh, float max_distance) {
  const std::size_t cloth_bones = mesh.triangles.size();
  double edge = 0.0;
  for (const auto& t : mesh.triangles) edge += length(minus(mesh.positions[t[0]], mesh.positions[t[1]]));
  const float softness = 0.25f * average(edge, cloth_bones);
  for (std::size_t v = 0; v < render.shape.verts.size() / 3; ++v) {
    const Vec3 p = transform_point(render.to_model, vertex_of(render.shape, v));
    std::vector<std::pair<float, std::size_t>> near;
    Closest best{std::numeric_limits<float>::max(), {}};
    std::size_t best_triangle = 0;
    for (std::size_t t = 0; t < cloth_bones; ++t) {
      const auto& tri = mesh.triangles[t];
      const auto hit =
          closest_on_triangle(p, mesh.positions[tri[0]], mesh.positions[tri[1]], mesh.positions[tri[2]]);
      near.emplace_back(hit.distance, t);
      if (hit.distance < best.distance) {
        best = hit;
        best_triangle = t;
      }
    }
    float share = 1.0f;
    if (render.skinned) {
      share = 0.0f;
      for (std::size_t k = 0; k < 3; ++k) {
        if (mesh.particles[mesh.triangles[best_triangle][k]].inverse_mass != 0.0f) share += best.barycentric[k];
      }
      if (best.distance > max_distance) share = 0.0f;
    }
    if (!(share > 1.0f / 255.0f)) continue;
    share = std::min(share, 1.0f);
    const std::size_t kept = std::min<std::size_t>(4, near.size());
    std::partial_sort(near.begin(), near.begin() + static_cast<std::ptrdiff_t>(kept), near.end());
    Blend blend;
    float total = 0.0f;
    for (std::size_t i = 0; i < kept; ++i) {
      const float d = near[i].first + softness;
      blend.emplace_back(near[i].second, 1.0f / (d * d));
      total += blend.back().second;
    }
    for (auto& [bone, weight] : blend) weight *= share / total;
    if (render.skinned) {
      for (std::size_t k = 0; k < 4; ++k) {
        const float weight = render.shape.weights[4 * v + k] * (1.0f - share);
        if (weight > 0.0f) blend.emplace_back(cloth_bones + render.shape.bone_indices[4 * v + k], weight);
      }
    }
    std::stable_sort(blend.begin(), blend.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    if (blend.size() > 4) blend.resize(4);
    total = 0.0f;
    for (const auto& [bone, weight] : blend) total += weight;
    for (auto& [bone, weight] : blend) {
      weight /= total;
      if (bone < cloth_bones) render.bones.insert(bone);
    }
    render.changed[v] = std::move(blend);
  }
}

Bone cloth_bone(const std::string& name, std::uint32_t block, const Matrix& model, const RenderShape& render,
                std::size_t number) {
  Bone bone;
  bone.name = name;
  bone.block = static_cast<std::int32_t>(block);
  const Matrix bind = multiply(inverse(model), render.to_model);
  const double scale = std::sqrt(bind.m[0][0] * bind.m[0][0] + bind.m[1][0] * bind.m[1][0] +
                                 bind.m[2][0] * bind.m[2][0]);
  for (std::size_t r = 0; r < 3; ++r) {
    for (std::size_t c = 0; c < 3; ++c) bone.rotation[3 * r + c] = static_cast<float>(bind.m[r][c] / scale);
    bone.translation[r] = static_cast<float>(bind.m[r][3]);
  }
  bone.scale = static_cast<float>(scale);
  std::vector<Vec3> points;
  for (const auto& [vertex, blend] : render.changed) {
    for (const auto& [used, weight] : blend) {
      if (used == number) points.push_back(transform_point(bind, vertex_of(render.shape, vertex)));
    }
  }
  Vec3 centre{};
  for (const auto& p : points) centre = plus(centre, scaled(p, 1.0f / static_cast<float>(points.size())));
  for (std::size_t i = 0; i < 3; ++i) bone.center[i] = centre[i];
  for (const auto& p : points) bone.radius = std::max(bone.radius, length(minus(p, centre)));
  return bone;
}

// Constraint: slot_of maps a blend bone number to the bone's place in the shape's skin list.
void write_weights(wd::Bytes& bytes, const fo4::nif::shape_detail::Layout& layout, const RenderShape& render,
                   const std::map<std::size_t, std::size_t>& slot_of, std::size_t cloth_bones) {
  for (const auto& [vertex, blend] : render.changed) {
    const std::size_t at = layout.vertices_at + vertex * layout.stride + layout.skin_at;
    for (std::size_t k = 0; k < 4; ++k) {
      std::size_t slot = 0;
      float weight = 0.0f;
      if (k < blend.size()) {
        slot = blend[k].first < cloth_bones ? slot_of.at(blend[k].first) : blend[k].first - cloth_bones;
        weight = blend[k].second;
      }
      wd::write_int(bytes, at + 2 * k, wd::half_bits(weight));
      bytes.at(at + 8 + k) = static_cast<std::byte>(slot);
    }
  }
}

std::uint16_t block_type_of(wd::Model& model, std::string_view type) {
  for (std::size_t i = 0; i < model.block_types.size(); ++i) {
    if (model.block_types[i] == type) return static_cast<std::uint16_t>(i);
  }
  model.block_types.emplace_back(type);
  return static_cast<std::uint16_t>(model.block_types.size() - 1);
}

std::uint32_t add_block(wd::Model& model, std::string_view type, wd::Bytes bytes) {
  model.block_type_index.push_back(block_type_of(model, type));
  model.blocks.push_back(std::move(bytes));
  return static_cast<std::uint32_t>(model.blocks.size() - 1);
}

void append_float(wd::Bytes& bytes, float value) { wd::append_int(bytes, std::bit_cast<std::uint32_t>(value)); }

wd::Bytes node_block(std::int32_t name, std::uint32_t flags, const Matrix& local) {
  wd::Bytes out;
  wd::append_int(out, name);
  wd::append_int(out, std::uint32_t{0});
  wd::append_int(out, std::int32_t{-1});
  wd::append_int(out, flags);
  for (std::size_t r = 0; r < 3; ++r) append_float(out, static_cast<float>(local.m[r][3]));
  for (std::size_t r = 0; r < 3; ++r) {
    for (std::size_t c = 0; c < 3; ++c) append_float(out, static_cast<float>(local.m[r][c]));
  }
  append_float(out, 1.0f);
  wd::append_int(out, std::int32_t{-1});
  wd::append_int(out, std::uint32_t{0});
  return out;
}

struct Generated {
  std::vector<std::byte> pack;
  MeshData mesh;
  std::vector<std::string> bone_names;
  std::vector<Matrix> bone_models;
  std::vector<RenderShape> shapes;
};

std::vector<RenderShape> render_shapes(const NifFile& target, const Options& options,
                                       std::optional<std::uint32_t> mesh_in_target) {
  std::vector<RenderShape> out;
  const bool explicit_selection = !options.render_blocks.empty();
  std::set<std::uint32_t> wanted(options.render_blocks.begin(), options.render_blocks.end());
  for (auto& shape : fo4::nif::read_shapes(target)) {
    if (explicit_selection ? wanted.erase(shape.block) == 0 : mesh_in_target == shape.block)
      continue;
    if (shape.verts.empty()) throw std::invalid_argument("shape " + shape.name + " has no vertex data");
    RenderShape render;
    render.skinned = shape.skin_ref >= 0;
    if (render.skinned) {
      const std::size_t vertices = shape.verts.size() / 3;
      if (target.blocks().at(static_cast<std::uint32_t>(shape.skin_ref)).type != "BSSkin::Instance" ||
          shape.weights.size() != 4 * vertices || shape.bone_indices.size() != 4 * vertices) {
        throw std::invalid_argument("shape " + shape.name + " has a skin that cannot be extended");
      }
    }
    render.shape = std::move(shape);
    out.push_back(std::move(render));
  }
  if (!wanted.empty()) throw std::invalid_argument("renderBlocks names a block that is not a shape");
  if (out.empty()) throw std::invalid_argument("there is no shape to bind the cloth to");
  return out;
}

Generated build_cloth(const NifFile& target, const NifFile& donor, const NifFile& mesh_nif, const Options& options) {
  if (nif_cloth_count(donor) == 0) throw std::invalid_argument("the donor NIF has no cloth");
  HknpPackfile pack = fo4::nif::read_hknp_packfile(nif_cloth_payload(donor, 0));
  const auto cloths = find_sim_cloths(pack);
  if (cloths.size() != 1) throw std::invalid_argument("generation needs a donor with exactly one simulation cloth");
  const SimCloth& cloth = cloths.front();
  if (cloth.map_op == k_none || cloth.move_op == k_none || cloth.simulate_op == k_none || cloth.pose == k_none ||
      pack.objects[cloth.map_op].class_name != "hclCopyVerticesOperator") {
    throw std::invalid_argument("generation needs a donor that skins, moves, simulates and copies its particles");
  }
  const std::size_t skin_op = only_object(pack, "hclObjectSpaceSkinPNOperator");
  const std::size_t deform_op = only_object(pack, "hclSimpleMeshBoneDeformOperator");
  const std::size_t skeleton_object = only_object(pack, "hkaSkeleton");
  const std::size_t transform_set = only_object(pack, "hclTransformSetDefinition");
  const DonorValues values = donor_values(pack, cloth);
  const auto old_bones = read_skeleton(pack.objects[skeleton_object]);
  const auto old_models = model_pose(old_bones);

  std::map<std::string, std::size_t> by_name;
  for (std::size_t i = 0; i < old_bones.size(); ++i) by_name.emplace(old_bones[i].name, i);
  const auto subset = read_u16s(pack.objects[skin_op], field("hclObjectSpaceSkinPNOperator", "transformSubset"));
  if (subset.empty() || subset.front() >= old_bones.size()) {
    throw std::invalid_argument("the donor skin operator names no skeleton bone");
  }
  std::size_t anchor = subset.front();
  if (!options.anchor.empty()) {
    const auto it = by_name.find(options.anchor);
    if (it == by_name.end()) throw std::invalid_argument("the donor skeleton has no bone " + options.anchor);
    anchor = it->second;
  }

  auto& sim = pack.objects[cloth.object];
  const std::size_t map_path = field("hclSimClothData", "collidableTransformMap.transformIndices");
  const auto collidable_map = array_of(sim, map_path, 4);
  const std::size_t transfer_at = field("hclSimClothData", "transferMotionData.transformIndex");
  std::vector<bool> needed(old_bones.size(), false);
  const auto need = [&](std::size_t bone) {
    if (bone >= old_bones.size()) throw std::invalid_argument("the donor cloth names a missing bone");
    for (int i = static_cast<int>(bone); i >= 0; i = old_bones[static_cast<std::size_t>(i)].parent) {
      needed[static_cast<std::size_t>(i)] = true;
    }
  };
  need(anchor);
  need(get_u32(sim, transfer_at));
  for (std::size_t i = 0; i < collidable_map.count; ++i) need(get_u32(sim, collidable_map.offset + 4 * i));

  std::vector<bool> removed(old_bones.size(), false);
  const std::size_t pair_size = class_size("hclSimpleMeshBoneDeformOperatorTriangleBonePair");
  const auto pairs = array_of(pack.objects[deform_op],
                              field("hclSimpleMeshBoneDeformOperator", "triangleBonePairs"), pair_size);
  for (std::size_t i = 0; i < pairs.count; ++i) {
    const std::size_t bone = get_u16(pack.objects[deform_op], pairs.offset + pair_size * i) / 64U;
    if (bone < removed.size()) removed[bone] = true;
  }
  std::vector<SkeletonBone> bones;
  std::vector<std::size_t> renumbered(old_bones.size(), k_none);
  for (std::size_t i = 0; i < old_bones.size(); ++i) {
    const int parent = old_bones[i].parent;
    removed[i] = !needed[i] && (removed[i] || (parent >= 0 && removed[static_cast<std::size_t>(parent)]));
    if (removed[i]) continue;
    renumbered[i] = bones.size();
    bones.push_back(old_bones[i]);
    if (parent >= 0) bones.back().parent = static_cast<int>(renumbered[static_cast<std::size_t>(parent)]);
  }

  const bool same_file = mesh_nif.bytes() == target.bytes();
  std::optional<std::uint32_t> mesh_block = options.mesh_block;
  const auto mesh_shapes = fo4::nif::read_shapes(mesh_nif);
  if (!mesh_block) {
    if (mesh_shapes.size() != 1) throw std::invalid_argument("pick the simulation mesh shape with meshBlock");
    mesh_block = mesh_shapes.front().block;
  }
  Generated out;
  out.shapes = render_shapes(target, options, same_file ? mesh_block : std::nullopt);

  std::optional<Matrix> skin_space;
  const auto bind_space = [&](const Shape& shape) {
    std::optional<Matrix> found;
    for (const auto& bone : shape.bones) {
      const auto it = by_name.find(bone.name);
      if (it == by_name.end() || removed[it->second]) continue;
      const Matrix candidate =
          multiply(old_models[it->second], matrix_of(bone.rotation, bone.translation, bone.scale));
      if (!found) found = candidate;
      if (largest_difference(*found, candidate) > k_bind_tolerance) {
        throw std::invalid_argument("the donor skeleton does not match the bind pose of " + shape.name +
                                    " at bone " + bone.name);
      }
    }
    if (!found) throw std::invalid_argument("the donor skeleton shares no bone with shape " + shape.name);
    return *found;
  };
  for (auto& render : out.shapes) {
    if (!render.skinned) continue;
    render.to_model = bind_space(render.shape);
    if (!skin_space) skin_space = render.to_model;
  }
  for (auto& render : out.shapes) {
    if (!render.skinned) render.to_model = shape_matrix(target, render.shape.block);
  }

  const auto source = fo4::nif::read_shape(mesh_nif, *mesh_block);
  if (source.verts.empty() || source.tris.size() < 3) {
    throw std::invalid_argument("the simulation mesh has no triangles");
  }
  const Matrix source_space =
      source.skin_ref >= 0 ? bind_space(source)
                           : multiply(skin_space.value_or(Matrix{}), shape_matrix(mesh_nif, *mesh_block));

  MeshData& mesh = out.mesh;
  std::map<std::array<long long, 3>, std::uint16_t> welded;
  for (std::size_t i = 0; i + 2 < source.tris.size(); i += 3) {
    std::array<Vec3, 3> corner{};
    for (std::size_t k = 0; k < 3; ++k) {
      const std::size_t v = source.tris[i + k];
      if (3 * v + 2 >= source.verts.size()) throw std::invalid_argument("the simulation mesh is truncated");
      corner[k] = transform_point(source_space, vertex_of(source, v));
    }
    if (!(length(cross(minus(corner[1], corner[0]), minus(corner[2], corner[0]))) > 1e-4f)) continue;
    Triangle triangle{};
    for (std::size_t k = 0; k < 3; ++k) {
      const std::array<long long, 3> key{std::llround(corner[k][0] * 1000.0), std::llround(corner[k][1] * 1000.0),
                                         std::llround(corner[k][2] * 1000.0)};
      const auto [it, added] = welded.emplace(key, static_cast<std::uint16_t>(mesh.positions.size()));
      if (added) mesh.positions.push_back(corner[k]);
      triangle[k] = it->second;
    }
    mesh.triangles.push_back(triangle);
    if (mesh.triangles.size() >= k_skin_bone_limit) {
      throw std::invalid_argument("the simulation mesh needs fewer than 255 triangles, one bone each");
    }
  }
  if (mesh.triangles.empty()) throw std::invalid_argument("the simulation mesh has only flat triangles");

  float low = std::numeric_limits<float>::max(), high = std::numeric_limits<float>::lowest();
  for (const auto& p : mesh.positions) {
    low = std::min(low, p[2]);
    high = std::max(high, p[2]);
  }
  const float cut = high - options.pin_fraction * (high - low);
  std::size_t pinned = 0;
  for (const auto& p : mesh.positions) {
    Particle particle{values.free_mass, 1.0f / values.free_mass, values.radius, values.friction};
    if (p[2] >= cut) {
      particle.mass = 0.0f;
      particle.inverse_mass = 0.0f;
      ++pinned;
    }
    mesh.particles.push_back(particle);
  }
  if (pinned == mesh.particles.size()) {
    throw std::invalid_argument("every particle would be pinned; the simulation mesh needs height");
  }
  for (std::size_t i = 0; i < mesh.particles.size(); ++i) {
    mesh.reference_of.push_back(static_cast<std::uint16_t>(i));
  }
  mesh.reference_count = mesh.particles.size();
  const auto masks = array_of(sim, field("hclSimClothData", "staticCollisionMasks"), 4);
  if (masks.count > 0) mesh.collision_masks.assign(mesh.particles.size(), get_u32(sim, masks.offset));
  const auto flags = array_of(sim, field("hclSimClothData", "perParticlePinchDetectionEnabledFlags"), 1);
  if (flags.count > 0) mesh.pinch_flags.assign(mesh.particles.size(), get_u8(sim, flags.offset));

  const auto normals = vertex_normals(mesh.positions, mesh.triangles);
  std::vector<SkinVertex> skin(mesh.particles.size());
  for (std::size_t i = 0; i < skin.size(); ++i) {
    skin[i].position = mesh.positions[i];
    skin[i].normal = normals[i];
    const RenderShape* closest = nullptr;
    std::size_t vertex = 0;
    float best = std::numeric_limits<float>::max();
    for (const auto& render : out.shapes) {
      if (!render.skinned) continue;
      for (std::size_t v = 0; v < render.shape.verts.size() / 3; ++v) {
        const float apart = length(minus(transform_point(render.to_model, vertex_of(render.shape, v)),
                                         mesh.positions[i]));
        if (apart < best) {
          best = apart;
          vertex = v;
          closest = &render;
        }
      }
    }
    if (closest != nullptr) {
      for (std::size_t k = 0; k < 4; ++k) {
        const float weight = closest->shape.weights[4 * vertex + k];
        const std::size_t slot = closest->shape.bone_indices[4 * vertex + k];
        if (!(weight > 0.0f) || slot >= closest->shape.bones.size()) continue;
        const auto it = by_name.find(closest->shape.bones[slot].name);
        if (it == by_name.end() || removed[it->second]) continue;
        skin[i].weights.push_back({static_cast<std::uint16_t>(renumbered[it->second]), weight});
      }
    }
    if (skin[i].weights.empty()) {
      skin[i].weights.push_back({static_cast<std::uint16_t>(renumbered[anchor]), 1.0f});
    }
  }

  std::set<std::string> taken;
  for (const auto& node : target.nodes()) taken.insert(node.name);
  for (const auto& bone : bones) taken.insert(bone.name);
  out.bone_models = model_pose(bones);
  const std::size_t kept = bones.size();
  const std::size_t parent = renumbered[anchor];
  const Matrix parent_inverse = inverse(out.bone_models[parent]);
  std::vector<DeformBone> deform;
  std::size_t number = 1;
  for (std::size_t t = 0; t < mesh.triangles.size(); ++t) {
    std::array<char, 32> name{};
    do {
      std::snprintf(name.data(), name.size(), "Cloth_Bone%03zu", number++);
    } while (taken.contains(name.data()));
    Vec3 centre{};
    for (const auto p : mesh.triangles[t]) centre = plus(centre, scaled(mesh.positions[p], 1.0f / 3.0f));
    const Matrix model = translation(centre);
    const Matrix local = multiply(parent_inverse, model);
    SkeletonBone bone = bones[parent];
    bone.name = name.data();
    bone.parent = static_cast<int>(parent);
    bone.locked = 0;
    const auto q = quaternion_of(local);
    for (std::size_t k = 0; k < 4; ++k) bone.pose[4 + k] = q[k];
    for (std::size_t k = 0; k < 3; ++k) {
      bone.pose[k] = static_cast<float>(local.m[k][3]);
      bone.pose[8 + k] = 1.0f;
    }
    bones.push_back(bone);
    out.bone_names.push_back(bone.name);
    out.bone_models.push_back(model);
    deform.push_back({static_cast<std::uint32_t>(kept + t), static_cast<std::uint32_t>(t), model});
  }

  for (std::size_t i = 0; i < collidable_map.count; ++i) {
    const std::size_t at = collidable_map.offset + 4 * i;
    put_u32(sim, at, static_cast<std::uint32_t>(renumbered[get_u32(sim, at)]));
  }
  put_u32(sim, transfer_at, static_cast<std::uint32_t>(renumbered[get_u32(sim, transfer_at)]));
  put_u32(pack.objects[transform_set], field("hclTransformSetDefinition", "numTransforms"),
          static_cast<std::uint32_t>(bones.size()));
  write_mesh(pack, cloth, mesh);
  write_sets(pack, cloth, mesh, values);
  write_skin(pack, skin_op, skin, out.bone_models);
  write_deform(pack, deform_op, deform, mesh.positions, mesh.triangles);
  rebuild_skeleton(pack.objects[skeleton_object], bones);
  write_bone_usage(pack, cloth);
  out.pack = fo4::nif::write_hknp_packfile(pack);
  out.bone_models.erase(out.bone_models.begin(), out.bone_models.begin() + static_cast<std::ptrdiff_t>(kept));

  for (auto& render : out.shapes) bind_vertices(render, mesh, options.max_distance);
  if (std::all_of(out.shapes.begin(), out.shapes.end(), [](const auto& render) { return render.bones.empty(); })) {
    throw std::invalid_argument("the simulation mesh is too far from every shape to drive it");
  }
  return out;
}

struct Instance {
  std::vector<std::size_t> bones;
  std::vector<const RenderShape*> shapes;
};

void extend_skin(const NifFile& target, wd::Model& model, std::uint32_t block, const Instance& instance,
                 const Generated& cloth, const std::vector<std::uint32_t>& nodes) {
  const std::size_t cloth_bones = cloth.mesh.triangles.size();
  wd::Bytes& skin = model.blocks.at(block);
  if (skin.size() < 16) throw fo4::parse_error(0, "truncated skin instance");
  const auto data = wd::read_int<std::int32_t>(skin, 4);
  const std::size_t count = wd::read_int<std::uint32_t>(skin, 8);
  if (data < 0 || static_cast<std::size_t>(data) >= model.blocks.size() || count > (skin.size() - 16) / 4) {
    throw fo4::parse_error(0, "skin instance does not match its bone data");
  }
  if (count + instance.bones.size() > k_skin_bone_limit) {
    throw std::invalid_argument("the skin would pass 255 bones; use a coarser simulation mesh");
  }
  wd::Bytes& bind = model.blocks[static_cast<std::size_t>(data)];
  if (bind.size() < 4 || wd::read_int<std::uint32_t>(bind, 0) != count) {
    throw fo4::parse_error(0, "skin instance does not match its bone data");
  }
  const std::size_t scales = wd::read_int<std::uint32_t>(skin, 12 + 4 * count);
  std::map<std::size_t, std::size_t> slots;
  wd::Bytes refs;
  for (const std::size_t number : instance.bones) {
    slots[number] = count + slots.size();
    wd::append_int(refs, static_cast<std::int32_t>(nodes[number]));
    const Bone bone = cloth_bone(cloth.bone_names[number], nodes[number], cloth.bone_models[number],
                                 *instance.shapes.front(), number);
    for (const float value : bone.center) append_float(bind, value);
    append_float(bind, bone.radius);
    for (const float value : bone.rotation) append_float(bind, value);
    for (const float value : bone.translation) append_float(bind, value);
    append_float(bind, bone.scale);
  }
  wd::write_int(bind, 0, static_cast<std::uint32_t>(count + slots.size()));
  if (scales != 0) {
    for (std::size_t i = 0; i < 3 * slots.size(); ++i) append_float(skin, 1.0f);
    wd::write_int(skin, 12 + 4 * count, static_cast<std::uint32_t>(scales + slots.size()));
  }
  skin.insert(skin.begin() + static_cast<std::ptrdiff_t>(12 + 4 * count), refs.begin(), refs.end());
  wd::write_int(skin, 8, static_cast<std::uint32_t>(count + slots.size()));
  for (const RenderShape* render : instance.shapes) {
    write_weights(model.blocks.at(render->shape.block),
                  fo4::nif::shape_detail::read_layout(target, render->shape.block), *render, slots, cloth_bones);
  }
}

}  // namespace

std::vector<std::byte> nif_with_generated_cloth(const NifFile& target, const NifFile& donor, const NifFile& mesh,
                                                std::string_view options_json) {
  const Options options = parse_options(options_json);
  if (nif_cloth_count(target) != 0) throw std::invalid_argument("the NIF already has cloth");
  const Generated cloth = build_cloth(target, donor, mesh, options);

  auto model = wd::load_model(target);
  wd::require_fo4_version(model, "BSClothExtraData");
  if (model.roots.empty() || model.roots.front() < 0 ||
      target.node_for_block(static_cast<std::uint32_t>(model.roots.front())) < 0) {
    throw std::invalid_argument("the NIF has no root node to hold the cloth");
  }
  const auto root = static_cast<std::uint32_t>(model.roots.front());
  const std::uint32_t flags =
      target.nodes()[static_cast<std::size_t>(target.node_for_block(root))].flags;

  std::vector<std::uint32_t> nodes;
  for (std::size_t i = 0; i < cloth.bone_names.size(); ++i) {
    const std::int32_t name = wd::intern_string(model, cloth.bone_names[i]);
    nodes.push_back(add_block(model, "NiNode", node_block(name, flags, cloth.bone_models[i])));
    const auto children = wd::child_list(model, root);
    if (!children) throw std::invalid_argument("the root node has no child list");
    wd::Bytes ref;
    wd::append_int(ref, static_cast<std::int32_t>(nodes.back()));
    wd::Bytes& holder = model.blocks[root];
    holder.insert(holder.begin() + static_cast<std::ptrdiff_t>(children->first + 4 * children->count), ref.begin(),
                  ref.end());
    wd::write_int(holder, children->count_at, static_cast<std::uint32_t>(children->count + 1));
  }

  wd::Bytes extra;
  wd::append_int(extra, std::int32_t{-1});
  wd::append_int(extra, static_cast<std::uint32_t>(cloth.pack.size()));
  extra.insert(extra.end(), cloth.pack.begin(), cloth.pack.end());
  const std::uint32_t extra_block = add_block(model, "BSClothExtraData", std::move(extra));
  {
    wd::Bytes& holder = model.blocks[root];
    const auto refs = wd::read_int<std::uint32_t>(holder, 4);
    if (refs > (holder.size() - 8) / 4) throw fo4::parse_error(4, "root extra data list exceeds its block");
    wd::Bytes ref;
    wd::append_int(ref, static_cast<std::int32_t>(extra_block));
    holder.insert(holder.begin() + static_cast<std::ptrdiff_t>(8 + 4 * refs), ref.begin(), ref.end());
    wd::write_int(holder, 4, refs + 1);
  }

  std::map<std::uint32_t, Instance> instances;
  for (const auto& render : cloth.shapes) {
    if (!render.skinned || render.bones.empty()) continue;
    Instance& instance = instances[static_cast<std::uint32_t>(render.shape.skin_ref)];
    if (!instance.shapes.empty()) throw std::invalid_argument("two bound shapes share one skin instance");
    instance.shapes.push_back(&render);
    instance.bones.assign(render.bones.begin(), render.bones.end());
  }
  for (const auto& [block, instance] : instances) extend_skin(target, model, block, instance, cloth, nodes);

  std::vector<std::byte> bytes = wd::serialize(model);
  const std::size_t cloth_bones = cloth.mesh.triangles.size();
  for (const auto& render : cloth.shapes) {
    if (render.skinned || render.bones.empty()) continue;
    std::vector<Bone> bones;
    std::map<std::size_t, std::size_t> slots;
    for (const std::size_t number : render.bones) {
      slots[number] = bones.size();
      bones.push_back(
          cloth_bone(cloth.bone_names[number], nodes[number], cloth.bone_models[number], render, number));
    }
    const auto unskinned = fo4::nif::read_nif(bytes);
    const auto skinned = fo4::nif::read_nif(
        fo4::nif::create_skin(unskinned, render.shape.block, static_cast<std::int32_t>(root), bones));
    auto edited = wd::load_model(skinned);
    write_weights(edited.blocks.at(render.shape.block),
                  fo4::nif::shape_detail::read_layout(skinned, render.shape.block), render, slots, cloth_bones);
    const auto shader = render.shape.shader_ref;
    if (shader < 0 || skinned.blocks().at(static_cast<std::uint32_t>(shader)).type != "BSLightingShaderProperty") {
      throw std::invalid_argument("shape " + render.shape.name + " needs a lighting shader to be skinned");
    }
    const auto at = fo4::nif::read_lighting_shader(skinned, static_cast<std::uint32_t>(shader)).offsets.flags;
    wd::Bytes& property = edited.blocks.at(static_cast<std::size_t>(shader));
    wd::write_int(property, at, wd::read_int<std::uint32_t>(property, at) | k_skinned_shader_flag);
    bytes = wd::serialize(edited);
  }
  return bytes;
}

}  // namespace fo4::cloth
