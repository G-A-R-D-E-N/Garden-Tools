#include "fo4/nif/shape/facegen_bones.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <numbers>
#include <stdexcept>
#include <string>
#include <unordered_map>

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
