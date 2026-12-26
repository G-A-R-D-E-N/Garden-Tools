#include "weapon_internal.hpp"

#include "fo4/nif/nif_write.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace fo4::weapon::detail {
namespace {

constexpr std::size_t k_weights = 4;
constexpr std::size_t k_skin_data_at = 4;

nif::Transform bone_data(const nif::Bone& bone) {
  nif::Transform out;
  std::copy(std::begin(bone.rotation), std::end(bone.rotation), out.r);
  std::copy(std::begin(bone.translation), std::end(bone.translation), out.t);
  out.s = bone.scale;
  return out;
}

bool is_identity(const nif::Transform& value) {
  constexpr float tolerance = 1.0e-5f;
  const nif::Transform identity;
  for (std::size_t i = 0; i < 9; ++i) {
    if (std::fabs(value.r[i] - identity.r[i]) > tolerance) return false;
  }
  for (std::size_t i = 0; i < 3; ++i) {
    if (std::fabs(value.t[i]) > tolerance) return false;
  }
  return std::fabs(value.s - 1.0f) <= tolerance;
}

std::uint32_t skin_data_block(const nif::NifFile& nif, std::uint32_t instance) {
  const auto offset = nif.blocks().at(instance).offset + k_skin_data_at;
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) value |= std::to_integer<std::uint32_t>(nif.bytes().at(offset + i)) << (8 * i);
  return value;
}

}  // namespace

std::vector<std::array<float, 3>> skinned_points(const nif::NifFile& nif, std::uint32_t block, const Rig& rig,
                                                 const std::vector<nif::Transform>& pose,
                                                 const std::string& attach_bone, bool* moving) {
  const auto shape = nif::read_shape(nif, block);
  std::vector<nif::Transform> matrices;
  if (moving != nullptr) *moving = false;
  for (const auto& bone : shape.bones) {
    if (bone.block < 0) {
      matrices.push_back(nif::shape_to_world(nif, block));
      continue;
    }
    const auto node = static_cast<std::uint32_t>(bone.block);
    bool own = false;
    const auto carried = mover(nif, node, rig, pose, attach_bone, &own);
    if (moving != nullptr && own) *moving = true;
    matrices.push_back(compose(carried, compose(nif::shape_to_world(nif, node), bone_data(bone))));
  }

  const auto count = shape.verts.size() / 3;
  const bool weighted = shape.weights.size() >= count * k_weights && shape.bone_indices.size() >= count * k_weights;
  std::vector<std::array<float, 3>> out;
  out.reserve(count);
  for (std::size_t v = 0; v < count; ++v) {
    const std::array<float, 3> position{shape.verts[v * 3], shape.verts[v * 3 + 1], shape.verts[v * 3 + 2]};
    std::array<float, 3> sum{};
    float total = 0.0f;
    for (std::size_t k = 0; weighted && k < k_weights; ++k) {
      const float weight = shape.weights[v * k_weights + k];
      const std::size_t bone = shape.bone_indices[v * k_weights + k];
      if (!(weight > 0.0f) || bone >= matrices.size()) continue;
      const auto moved = transform_point(matrices[bone], position);
      for (std::size_t axis = 0; axis < 3; ++axis) sum[axis] += weight * moved[axis];
      total += weight;
    }
    out.push_back(total > 0.0f ? std::array<float, 3>{sum[0] / total, sum[1] / total, sum[2] / total} : position);
  }
  return out;
}

std::vector<std::byte> move_skins(const nif::NifFile& nif, const std::set<std::uint32_t>& shapes,
                                  const nif::Transform& change, const std::map<std::uint32_t, nif::Transform>& before,
                                  const std::map<std::uint32_t, nif::Transform>& after,
                                  std::vector<std::string>& warnings) {
  std::vector<nif::Edit> edits;
  std::map<std::uint32_t, std::uint32_t> edited;
  for (const auto block : shapes) {
    const auto shape = nif::read_shape(nif, block);
    if (shape.skin_ref < 0) continue;
    if (shape.bones.empty()) {
      warnings.push_back("shape '" + shape.name + "' is skinned but has no readable bones, so it was not moved");
      continue;
    }
    const auto data = skin_data_block(nif, static_cast<std::uint32_t>(shape.skin_ref));
    if (const auto seen = edited.find(data); seen != edited.end()) {
      warnings.push_back("shape '" + shape.name + "' shares its bone data with another shape, which was moved once");
      continue;
    }
    edited.emplace(data, block);
    for (std::size_t i = 0; i < shape.bones.size(); ++i) {
      const auto& bone = shape.bones[i];
      const auto node = static_cast<std::uint32_t>(bone.block);
      if (bone.block < 0 || !before.contains(node) || !after.contains(node)) {
        warnings.push_back("bone '" + bone.name + "' of shape '" + shape.name +
                           "' is not a node of this file, so its binding was not moved");
        continue;
      }
      const auto delta = compose(inverse(after.at(node)), compose(change, before.at(node)));
      if (is_identity(delta)) continue;
      const auto bound = compose(delta, bone_data(bone));
      const auto key = "bone" + std::to_string(i);
      edits.push_back({data, key + "Rotation", std::vector<float>(std::begin(bound.r), std::end(bound.r))});
      edits.push_back({data, key + "Translation", std::vector<float>(std::begin(bound.t), std::end(bound.t))});
      edits.push_back({data, key + "Scale", bound.s});
      if (bone.radius > 0.0f) {
        const auto center = transform_point(delta, {bone.center[0], bone.center[1], bone.center[2]});
        edits.push_back({data, key + "Center", std::vector<float>(center.begin(), center.end())});
        edits.push_back({data, key + "Radius", bone.radius * delta.s});
      }
    }
  }
  if (edits.empty()) return nif.bytes();
  return nif::apply_edits(nif, edits);
}

}  // namespace fo4::weapon::detail
