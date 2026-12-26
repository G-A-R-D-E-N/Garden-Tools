#include "weapon_internal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <set>
#include <stdexcept>

namespace fo4::weapon::detail {
namespace {

constexpr std::size_t k_leaf_triangles = 8;
constexpr float k_ray_epsilon = 1.0e-7f;
constexpr std::array<Vec3, 3> k_rays{Vec3{0.8017f, 0.5345f, 0.2673f}, Vec3{-0.2357f, 0.9428f, 0.2357f},
                                     Vec3{0.3015f, -0.3015f, -0.9045f}};

Vec3 minus(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
float dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 cross(const Vec3& a, const Vec3& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

float triangle_distance_squared(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) {
  const auto ab = minus(b, a);
  const auto ac = minus(c, a);
  const auto ap = minus(p, a);
  const auto squared = [&](float v, float w) {
    const Vec3 closest{a[0] + ab[0] * v + ac[0] * w, a[1] + ab[1] * v + ac[1] * w, a[2] + ab[2] * v + ac[2] * w};
    const auto d = minus(p, closest);
    return dot(d, d);
  };
  const float d1 = dot(ab, ap);
  const float d2 = dot(ac, ap);
  if (d1 <= 0.0f && d2 <= 0.0f) return squared(0.0f, 0.0f);
  const auto bp = minus(p, b);
  const float d3 = dot(ab, bp);
  const float d4 = dot(ac, bp);
  if (d3 >= 0.0f && d4 <= d3) return squared(1.0f, 0.0f);
  const float vc = d1 * d4 - d3 * d2;
  if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) return squared(d1 / (d1 - d3), 0.0f);
  const auto cp = minus(p, c);
  const float d5 = dot(ab, cp);
  const float d6 = dot(ac, cp);
  if (d6 >= 0.0f && d5 <= d6) return squared(0.0f, 1.0f);
  const float vb = d5 * d2 - d1 * d6;
  if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) return squared(0.0f, d2 / (d2 - d6));
  const float va = d3 * d6 - d5 * d4;
  if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f) {
    const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
    return squared(1.0f - w, w);
  }
  const float sum = va + vb + vc;
  if (sum == 0.0f) return squared(0.0f, 0.0f);
  return squared(vb / sum, vc / sum);
}

class Solid {
public:
  Solid(std::vector<Vec3> verts, const std::vector<std::uint16_t>& indices) : verts_(std::move(verts)) {
    for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
      const std::array<std::uint32_t, 3> tri{indices[i], indices[i + 1], indices[i + 2]};
      if (tri[0] < verts_.size() && tri[1] < verts_.size() && tri[2] < verts_.size()) tris_.push_back(tri);
    }
    if (!tris_.empty()) build(0, tris_.size());
  }

  const std::vector<Vec3>& verts() const noexcept { return verts_; }

  // Invariant: the depth is in the mesh's own units; empty when the point is outside.
  std::optional<float> depth(const Vec3& point) const {
    if (tris_.empty() || distance_squared_to_box(nodes_.front(), point) > 0.0f) return std::nullopt;
    int odd = 0;
    for (const auto& ray : k_rays) odd += static_cast<int>(crossings(point, ray) % 2);
    if (odd < 2) return std::nullopt;
    float best = std::numeric_limits<float>::max();
    nearest(0, point, best);
    return std::sqrt(best);
  }

private:
  struct Node {
    Vec3 low{};
    Vec3 high{};
    std::size_t first{0};
    std::size_t count{0};
    std::size_t right{0};
  };

  std::size_t build(std::size_t first, std::size_t count) {
    Node node;
    node.first = first;
    node.count = count;
    node.low.fill(std::numeric_limits<float>::max());
    node.high.fill(std::numeric_limits<float>::lowest());
    for (std::size_t t = first; t < first + count; ++t) {
      for (const auto index : tris_[t]) {
        for (std::size_t axis = 0; axis < 3; ++axis) {
          node.low[axis] = std::min(node.low[axis], verts_[index][axis]);
          node.high[axis] = std::max(node.high[axis], verts_[index][axis]);
        }
      }
    }
    const auto at = nodes_.size();
    nodes_.push_back(node);
    if (count <= k_leaf_triangles) return at;
    std::size_t axis = 0;
    for (std::size_t i = 1; i < 3; ++i) {
      if (node.high[i] - node.low[i] > node.high[axis] - node.low[axis]) axis = i;
    }
    const auto middle = count / 2;
    const auto begin = tris_.begin() + static_cast<std::ptrdiff_t>(first);
    std::nth_element(begin, begin + static_cast<std::ptrdiff_t>(middle), begin + static_cast<std::ptrdiff_t>(count),
                     [&](const auto& a, const auto& b) {
                       return verts_[a[0]][axis] + verts_[a[1]][axis] + verts_[a[2]][axis] <
                              verts_[b[0]][axis] + verts_[b[1]][axis] + verts_[b[2]][axis];
                     });
    build(first, middle);
    const auto right = build(first + middle, count - middle);
    nodes_[at].right = right;
    nodes_[at].count = 0;
    return at;
  }

  static float distance_squared_to_box(const Node& node, const Vec3& point) {
    float out = 0.0f;
    for (std::size_t axis = 0; axis < 3; ++axis) {
      const float over = std::max({node.low[axis] - point[axis], 0.0f, point[axis] - node.high[axis]});
      out += over * over;
    }
    return out;
  }

  static bool ray_meets_box(const Node& node, const Vec3& origin, const Vec3& ray) {
    float enter = 0.0f;
    float leave = std::numeric_limits<float>::max();
    for (std::size_t axis = 0; axis < 3; ++axis) {
      float a = (node.low[axis] - origin[axis]) / ray[axis];
      float b = (node.high[axis] - origin[axis]) / ray[axis];
      if (a > b) std::swap(a, b);
      enter = std::max(enter, a);
      leave = std::min(leave, b);
    }
    return enter <= leave;
  }

  std::size_t crossings(const Vec3& origin, const Vec3& ray) const {
    std::size_t total = 0;
    std::vector<std::size_t> open{0};
    while (!open.empty()) {
      const auto at = open.back();
      open.pop_back();
      const auto& node = nodes_[at];
      if (!ray_meets_box(node, origin, ray)) continue;
      if (node.count == 0) {
        open.push_back(at + 1);
        open.push_back(node.right);
        continue;
      }
      for (std::size_t t = node.first; t < node.first + node.count; ++t) {
        const auto& a = verts_[tris_[t][0]];
        const auto edge1 = minus(verts_[tris_[t][1]], a);
        const auto edge2 = minus(verts_[tris_[t][2]], a);
        const auto p = cross(ray, edge2);
        const float det = dot(edge1, p);
        if (std::fabs(det) < k_ray_epsilon) continue;
        const auto s = minus(origin, a);
        const float u = dot(s, p) / det;
        if (u < 0.0f || u > 1.0f) continue;
        const auto q = cross(s, edge1);
        const float v = dot(ray, q) / det;
        if (v < 0.0f || u + v > 1.0f) continue;
        if (dot(edge2, q) / det > k_ray_epsilon) ++total;
      }
    }
    return total;
  }

  void nearest(std::size_t at, const Vec3& point, float& best) const {
    const auto& node = nodes_[at];
    if (distance_squared_to_box(node, point) >= best) return;
    if (node.count != 0) {
      for (std::size_t t = node.first; t < node.first + node.count; ++t) {
        best = std::min(best, triangle_distance_squared(point, verts_[tris_[t][0]], verts_[tris_[t][1]],
                                                        verts_[tris_[t][2]]));
      }
      return;
    }
    nearest(at + 1, point, best);
    nearest(node.right, point, best);
  }

  std::vector<Vec3> verts_;
  std::vector<std::array<std::uint32_t, 3>> tris_;
  std::vector<Node> nodes_;
};

struct Part {
  std::uint32_t block{0};
  std::string name;
  nif::Transform rest;
  bool moving{false};
  bool skinned{false};
  std::vector<std::uint16_t> tris;
  Solid solid;
};

std::vector<Part> parts_of(const nif::NifFile& nif, const Rig& rig, const std::string& attach_bone,
                           const std::vector<nif::Transform>& pose) {
  std::vector<Part> out;
  for (const auto block : scene_blocks(nif)) {
    if (!nif::is_shape_block_type(nif.blocks()[block].type)) continue;
    const auto shape = nif::read_shape(nif, block);
    if (shape.hidden || shape.tris.empty()) continue;
    const bool skinned = shape.skin_ref >= 0;
    std::vector<Vec3> verts;
    bool moving = false;
    if (skinned) {
      skinned_points(nif, block, rig, pose, attach_bone, &moving);
      verts = skinned_points(nif, block, Rig{}, {}, attach_bone);
    } else {
      for (std::size_t v = 0; v + 2 < shape.verts.size(); v += 3) {
        verts.push_back({shape.verts[v], shape.verts[v + 1], shape.verts[v + 2]});
      }
      mover(nif, block, rig, pose, attach_bone, &moving);
    }
    out.push_back({block, shape.name, skinned ? nif::Transform{} : nif::shape_to_world(nif, block), moving, skinned,
                   shape.tris, Solid(std::move(verts), shape.tris)});
  }
  return out;
}

struct SkinVertex {
  Vec3 position{};
  std::array<float, 4> weights{};
  std::array<std::size_t, 4> bones{};
};

struct SkinBone {
  std::optional<std::size_t> rig;
  nif::Transform data;
};

struct SkinShape {
  std::vector<SkinBone> bones;
  std::vector<SkinVertex> verts;
};

std::vector<SkinShape> skin_of(const nif::NifFile& body, const Rig& rig, std::vector<std::string>& warnings) {
  std::vector<SkinShape> out;
  std::size_t unmatched = 0;
  for (const auto& shape : nif::read_shapes(body)) {
    if (shape.skin_ref < 0 || shape.hidden) continue;
    SkinShape skin;
    for (const auto& bone : shape.bones) {
      SkinBone entry;
      entry.rig = rig.bone(bone.name);
      if (!entry.rig) ++unmatched;
      std::copy(std::begin(bone.rotation), std::end(bone.rotation), entry.data.r);
      std::copy(std::begin(bone.translation), std::end(bone.translation), entry.data.t);
      entry.data.s = bone.scale;
      skin.bones.push_back(entry);
    }
    const auto count = shape.verts.size() / 3;
    if (shape.weights.size() < count * 4 || shape.bone_indices.size() < count * 4) continue;
    for (std::size_t v = 0; v < count; ++v) {
      SkinVertex vertex;
      vertex.position = {shape.verts[v * 3], shape.verts[v * 3 + 1], shape.verts[v * 3 + 2]};
      for (std::size_t k = 0; k < 4; ++k) {
        vertex.weights[k] = shape.weights[v * 4 + k];
        vertex.bones[k] = shape.bone_indices[v * 4 + k];
      }
      skin.verts.push_back(vertex);
    }
    out.push_back(std::move(skin));
  }
  if (out.empty()) warnings.emplace_back("the body NIF has no skinned shapes, so hands are not checked");
  if (unmatched != 0) {
    warnings.push_back(std::to_string(unmatched) + " body skin bones are not in the skeleton and stay at rest");
  }
  return out;
}

std::vector<Vec3> posed_body(const std::vector<SkinShape>& body, const std::vector<nif::Transform>& pose) {
  std::vector<Vec3> out;
  for (const auto& shape : body) {
    std::vector<nif::Transform> matrices;
    for (const auto& bone : shape.bones) {
      matrices.push_back(bone.rig ? compose(pose.at(*bone.rig), bone.data) : nif::Transform{});
    }
    for (const auto& vertex : shape.verts) {
      Vec3 sum{};
      float total = 0.0f;
      for (std::size_t k = 0; k < 4; ++k) {
        if (!(vertex.weights[k] > 0.0f) || vertex.bones[k] >= matrices.size()) continue;
        const auto moved = transform_point(matrices[vertex.bones[k]], vertex.position);
        for (std::size_t axis = 0; axis < 3; ++axis) sum[axis] += vertex.weights[k] * moved[axis];
        total += vertex.weights[k];
      }
      if (total > 0.0f) {
        out.push_back({sum[0] / total, sum[1] / total, sum[2] / total});
      } else {
        out.push_back(vertex.position);
      }
    }
  }
  return out;
}

struct Posed {
  nif::Transform world;
  nif::Transform inverse_world;
};

std::vector<Posed> posed_parts(const nif::NifFile& nif, std::vector<Part>& parts, const Rig& rig,
                               const std::vector<nif::Transform>& pose, const std::string& attach_bone) {
  std::vector<Posed> out;
  for (auto& part : parts) {
    if (part.skinned) {
      part.solid = Solid(skinned_points(nif, part.block, rig, pose, attach_bone), part.tris);
      out.push_back({});
      continue;
    }
    const auto world = compose(mover(nif, part.block, rig, pose, attach_bone, nullptr), part.rest);
    out.push_back({world, inverse(world)});
  }
  return out;
}

struct BodyHit {
  std::size_t vertices{0};
  float depth{0.0f};
  std::string part;
};

BodyHit body_hits(const std::vector<Vec3>& body, const std::vector<Part>& parts, const std::vector<Posed>& posed,
                  float tolerance) {
  BodyHit out;
  for (const auto& point : body) {
    bool hit = false;
    for (std::size_t i = 0; i < parts.size(); ++i) {
      const auto depth = parts[i].solid.depth(transform_point(posed[i].inverse_world, point));
      if (!depth) continue;
      const float scaled = *depth * posed[i].world.s;
      if (scaled <= tolerance) continue;
      hit = true;
      if (scaled > out.depth) {
        out.depth = scaled;
        out.part = parts[i].name;
      }
    }
    if (hit) ++out.vertices;
  }
  return out;
}

}  // namespace

std::vector<ClipFrame> check_clipping(const nif::NifFile& weapon, const nif::NifFile& fitted, const nif::NifFile* body,
                                      const Rig& rig, const ClipRequest& request,
                                      std::vector<std::string>& warnings) {
  const auto count = rig.animated() ? std::clamp<std::size_t>(request.frames, 1, k_max_clip_frames) : 1;
  const auto rest_pose = rig.pose(0.0f);
  auto base_parts = parts_of(weapon, rig, request.attach_bone, rest_pose);
  auto new_parts = parts_of(fitted, rig, request.attach_bone, rest_pose);
  if (new_parts.empty()) warnings.emplace_back("the new weapon has no visible shapes to check");

  std::vector<SkinShape> skin;
  if (body != nullptr) {
    if (rig.loaded()) {
      skin = skin_of(*body, rig, warnings);
    } else {
      warnings.emplace_back("hands are only checked with a skeleton loaded");
    }
  }

  std::set<std::array<std::size_t, 3>> inside_at_rest;
  const auto part_hits = [&](const std::vector<Posed>& posed, ClipFrame* frame) {
    std::set<std::pair<std::size_t, std::size_t>> counted;
    for (std::size_t from = 0; from < new_parts.size(); ++from) {
      for (std::size_t into = 0; into < new_parts.size(); ++into) {
        if (from == into || !(new_parts[from].moving || new_parts[into].moving)) continue;
        const auto& verts = new_parts[from].solid.verts();
        for (std::size_t v = 0; v < verts.size(); ++v) {
          const auto world = transform_point(posed[from].world, verts[v]);
          const auto depth = new_parts[into].solid.depth(transform_point(posed[into].inverse_world, world));
          if (!depth || *depth * posed[into].world.s <= request.tolerance) continue;
          if (frame == nullptr) {
            inside_at_rest.insert({from, into, v});
          } else if (!inside_at_rest.contains({from, into, v})) {
            counted.insert({from, v});
            if (*depth * posed[into].world.s > frame->part_depth) {
              frame->part_depth = *depth * posed[into].world.s;
              frame->part_pair = new_parts[from].name + " into " + new_parts[into].name;
            }
          }
        }
      }
    }
    if (frame != nullptr) frame->part_vertices = counted.size();
  };
  {
    std::vector<Posed> at_rest;
    for (const auto& part : new_parts) at_rest.push_back({part.rest, inverse(part.rest)});
    part_hits(at_rest, nullptr);
  }

  std::vector<ClipFrame> out;
  for (std::size_t i = 0; i < count; ++i) {
    ClipFrame frame;
    frame.time = count > 1 ? rig.duration() * static_cast<float>(i) / static_cast<float>(count - 1) : 0.0f;
    const auto pose = rig.pose(frame.time);
    const auto base_posed = posed_parts(weapon, base_parts, rig, pose, request.attach_bone);
    const auto new_posed = posed_parts(fitted, new_parts, rig, pose, request.attach_bone);
    if (!skin.empty()) {
      const auto points = posed_body(skin, pose);
      const auto now = body_hits(points, new_parts, new_posed, request.tolerance);
      const auto before = body_hits(points, base_parts, base_posed, request.tolerance);
      frame.body_vertices = now.vertices;
      frame.body_depth = now.depth;
      frame.body_part = now.part;
      frame.base_body_vertices = before.vertices;
      frame.base_body_depth = before.depth;
    }
    if (rig.loaded()) part_hits(new_posed, &frame);
    out.push_back(std::move(frame));
  }
  return out;
}

}  // namespace fo4::weapon::detail
