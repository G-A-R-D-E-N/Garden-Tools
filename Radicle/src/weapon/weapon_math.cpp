#include "weapon_internal.hpp"

#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/hkx/skeleton.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <set>
#include <stdexcept>

namespace fo4::weapon::detail {
namespace {

constexpr float k_degrees_to_radians = std::numbers::pi_v<float> / 180.0f;
constexpr float k_gimbal_epsilon = 1.0e-5f;

std::array<float, 9> multiply(const std::array<float, 9>& a, const std::array<float, 9>& b) {
  std::array<float, 9> out{};
  for (std::size_t i = 0; i < 3; ++i) {
    for (std::size_t j = 0; j < 3; ++j) {
      for (std::size_t k = 0; k < 3; ++k) out[i * 3 + j] += a[i * 3 + k] * b[k * 3 + j];
    }
  }
  return out;
}

nif::Transform bone_transform(const hkx::HkxQsTransform& value) {
  return quat_transform(value.rotation[3], value.rotation[0], value.rotation[1], value.rotation[2],
                        value.translation.data(), value.scale[0]);
}

void require_ok(hkx::HkxStatus status, const char* what) {
  if (status == hkx::HkxStatus::Ok) return;
  throw std::invalid_argument(std::string(what) + " could not be read, HkxStatus " +
                              std::to_string(static_cast<int>(status)));
}

}  // namespace

nif::Transform offset_transform(const Offset& offset) {
  const float x = offset.rotation_degrees[0] * k_degrees_to_radians;
  const float y = offset.rotation_degrees[1] * k_degrees_to_radians;
  const float z = offset.rotation_degrees[2] * k_degrees_to_radians;
  const std::array<float, 9> rx{1, 0, 0, 0, std::cos(x), -std::sin(x), 0, std::sin(x), std::cos(x)};
  const std::array<float, 9> ry{std::cos(y), 0, std::sin(y), 0, 1, 0, -std::sin(y), 0, std::cos(y)};
  const std::array<float, 9> rz{std::cos(z), -std::sin(z), 0, std::sin(z), std::cos(z), 0, 0, 0, 1};
  const auto rotation = multiply(multiply(rz, rx), ry);
  nif::Transform out;
  std::copy(rotation.begin(), rotation.end(), out.r);
  std::copy(std::begin(offset.translation), std::end(offset.translation), out.t);
  out.s = offset.scale;
  return out;
}

Offset transform_offset(const nif::Transform& transform) {
  Offset out;
  std::copy(std::begin(transform.t), std::end(transform.t), out.translation);
  out.scale = transform.s;
  const float x = std::asin(std::clamp(transform.r[7], -1.0f, 1.0f));
  float y = 0.0f;
  float z = 0.0f;
  if (std::fabs(std::cos(x)) > k_gimbal_epsilon) {
    y = std::atan2(-transform.r[6], transform.r[8]);
    z = std::atan2(-transform.r[1], transform.r[4]);
  } else {
    z = std::atan2(transform.r[3], transform.r[0]);
  }
  out.rotation_degrees[0] = x / k_degrees_to_radians;
  out.rotation_degrees[1] = y / k_degrees_to_radians;
  out.rotation_degrees[2] = z / k_degrees_to_radians;
  return out;
}

nif::Transform compose(const nif::Transform& outer, const nif::Transform& inner) {
  nif::Transform out;
  for (std::size_t i = 0; i < 3; ++i) {
    float moved = 0.0f;
    for (std::size_t k = 0; k < 3; ++k) moved += outer.r[i * 3 + k] * inner.t[k];
    out.t[i] = outer.s * moved + outer.t[i];
    for (std::size_t j = 0; j < 3; ++j) {
      float value = 0.0f;
      for (std::size_t k = 0; k < 3; ++k) value += outer.r[i * 3 + k] * inner.r[k * 3 + j];
      out.r[i * 3 + j] = value;
    }
  }
  out.s = outer.s * inner.s;
  return out;
}

nif::Transform inverse(const nif::Transform& transform) {
  if (transform.s == 0.0f) throw std::invalid_argument("a transform with scale 0 cannot be inverted");
  nif::Transform out;
  out.s = 1.0f / transform.s;
  for (std::size_t i = 0; i < 3; ++i) {
    for (std::size_t j = 0; j < 3; ++j) out.r[i * 3 + j] = transform.r[j * 3 + i];
  }
  for (std::size_t i = 0; i < 3; ++i) {
    float moved = 0.0f;
    for (std::size_t k = 0; k < 3; ++k) moved += out.r[i * 3 + k] * transform.t[k];
    out.t[i] = -out.s * moved;
  }
  return out;
}

nif::Transform quat_transform(float w, float x, float y, float z, const float translation[3], float scale) {
  const float length = std::sqrt(w * w + x * x + y * y + z * z);
  nif::Transform out;
  if (length > 0.0f) {
    w /= length;
    x /= length;
    y /= length;
    z /= length;
    const std::array<float, 9> r{1 - 2 * (y * y + z * z), 2 * (x * y - z * w),     2 * (x * z + y * w),
                                 2 * (x * y + z * w),     1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
                                 2 * (x * z - y * w),     2 * (y * z + x * w),     1 - 2 * (x * x + y * y)};
    std::copy(r.begin(), r.end(), out.r);
  }
  for (std::size_t i = 0; i < 3; ++i) out.t[i] = translation[i];
  out.s = scale;
  return out;
}

std::array<float, 4> rotation_wxyz(const float r[9]) {
  std::array<float, 4> q{};
  const float trace = r[0] + r[4] + r[8];
  if (trace > 0.0f) {
    const float k = std::sqrt(trace + 1.0f) * 2.0f;
    q = {0.25f * k, (r[7] - r[5]) / k, (r[2] - r[6]) / k, (r[3] - r[1]) / k};
  } else if (r[0] > r[4] && r[0] > r[8]) {
    const float k = std::sqrt(1.0f + r[0] - r[4] - r[8]) * 2.0f;
    q = {(r[7] - r[5]) / k, 0.25f * k, (r[1] + r[3]) / k, (r[2] + r[6]) / k};
  } else if (r[4] > r[8]) {
    const float k = std::sqrt(1.0f + r[4] - r[0] - r[8]) * 2.0f;
    q = {(r[2] - r[6]) / k, (r[1] + r[3]) / k, 0.25f * k, (r[5] + r[7]) / k};
  } else {
    const float k = std::sqrt(1.0f + r[8] - r[0] - r[4]) * 2.0f;
    q = {(r[3] - r[1]) / k, (r[2] + r[6]) / k, (r[5] + r[7]) / k, 0.25f * k};
  }
  return q;
}

Vec3 transform_point(const nif::Transform& transform, const Vec3& point) {
  Vec3 out{};
  for (std::size_t i = 0; i < 3; ++i) {
    float value = 0.0f;
    for (std::size_t k = 0; k < 3; ++k) value += transform.r[i * 3 + k] * point[k];
    out[i] = transform.s * value + transform.t[i];
  }
  return out;
}

std::array<float, 12> matrix(const nif::Transform& transform) {
  std::array<float, 12> out{};
  for (std::size_t i = 0; i < 3; ++i) {
    for (std::size_t j = 0; j < 3; ++j) out[i * 4 + j] = transform.s * transform.r[i * 3 + j];
    out[i * 4 + 3] = transform.t[i];
  }
  return out;
}

std::string lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return out;
}

std::uint32_t root_block(const nif::NifFile& nif) {
  if (nif.roots().empty()) throw std::invalid_argument("the NIF has no root block");
  return nif.roots().front();
}

std::vector<std::uint32_t> scene_blocks(const nif::NifFile& nif) {
  const auto root = root_block(nif);
  std::vector<std::uint32_t> out{root};
  std::set<std::uint32_t> seen{root};
  for (std::size_t at = 0; at < out.size(); ++at) {
    for (const auto child : nif.children(out[at])) {
      if (seen.insert(child).second) out.push_back(child);
    }
  }
  out.erase(out.begin());
  return out;
}

std::string block_name(const nif::NifFile& nif, std::uint32_t block) {
  const auto& info = nif.blocks().at(block);
  if (info.size < 4) return {};
  std::uint32_t index = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    index |= std::to_integer<std::uint32_t>(nif.bytes()[info.offset + i]) << (8 * i);
  }
  return index < nif.strings().size() ? nif.strings()[index] : std::string{};
}

std::optional<std::uint32_t> find_node(const nif::NifFile& nif, std::string_view name) {
  const auto wanted = lower(name);
  for (const auto block : scene_blocks(nif)) {
    if (nif.node_for_block(block) >= 0 && lower(block_name(nif, block)) == wanted) return block;
  }
  return std::nullopt;
}

std::vector<PlacedPoint> placed_points(const nif::NifFile& nif) {
  std::vector<PlacedPoint> out;
  for (const auto block : nif::connect_point_blocks(nif)) {
    if (nif.blocks()[block].type != nif::k_connect_parents_type) continue;
    const auto parents = nif::read_connect_parents(nif, block);
    for (std::size_t index = 0; index < parents.points.size(); ++index) {
      const auto& point = parents.points[index];
      const auto node = find_node(nif, point.parent);
      const auto parent_world = nif::shape_to_world(nif, node ? *node : root_block(nif));
      const auto local = quat_transform(point.rotation[0], point.rotation[1], point.rotation[2], point.rotation[3],
                                        point.translation, point.scale);
      out.push_back({block, index, point.name, point.parent, compose(parent_world, local)});
    }
  }
  return out;
}

struct Rig::Data {
  hkx::HkxSkeleton skeleton;
  hkx::HkxAnimation animation;
  hkx::HkxAnimationBinding binding;
  hkx::HkxAnimation base;
  hkx::HkxAnimationBinding base_binding;
  bool has_base{false};
};

Rig::Rig(std::span<const std::byte> skeleton, std::span<const std::byte> clip, std::span<const std::byte> base,
         std::vector<std::string>& warnings) {
  if (skeleton.empty()) {
    if (!clip.empty() || !base.empty()) {
      warnings.emplace_back("an animation needs a skeleton; the animation is ignored");
    }
    return;
  }
  auto data = std::make_shared<Data>();
  hkx::HkxPackfile packfile;
  require_ok(hkx::read_packfile(skeleton, packfile), "the skeleton packfile");
  require_ok(hkx::read_skeleton(packfile, data->skeleton), "the skeleton");
  names_ = data->skeleton.bone_names;
  for (std::size_t i = 0; i < names_.size(); ++i) index_.emplace(lower(names_[i]), i);
  if (!clip.empty()) {
    hkx::HkxPackfile animation;
    require_ok(hkx::read_packfile(clip, animation), "the animation packfile");
    require_ok(hkx::read_animation(animation, data->animation), "the animation");
    require_ok(hkx::read_binding(animation, data->binding), "the animation binding");
    const bool additive = data->binding.blend_hint != 0;
    if (additive && !base.empty()) {
      hkx::HkxPackfile under;
      require_ok(hkx::read_packfile(base, under), "the base pose packfile");
      require_ok(hkx::read_animation(under, data->base), "the base pose animation");
      require_ok(hkx::read_binding(under, data->base_binding), "the base pose binding");
      if (data->base_binding.blend_hint != 0) throw std::invalid_argument("the base pose clip is itself additive");
      data->has_base = true;
    } else if (additive) {
      warnings.emplace_back("the clip is additive and no base pose clip was given; it is shown over the reference pose");
    }
    animated_ = true;
    duration_ = data->animation.duration;
    frame_count_ = data->animation.frame_count;
  }
  data_ = std::move(data);
}

std::optional<std::size_t> Rig::bone(std::string_view name) const {
  const auto found = index_.find(lower(name));
  if (found == index_.end()) return std::nullopt;
  return found->second;
}

std::vector<nif::Transform> Rig::pose(float time) const {
  std::vector<nif::Transform> out;
  if (!data_) return out;
  std::vector<hkx::HkxQsTransform> local = data_->skeleton.reference_pose;
  if (data_->has_base) {
    require_ok(hkx::layer_pose(data_->skeleton, data_->base, data_->base_binding, time, local), "the base pose");
  }
  if (animated_) {
    require_ok(hkx::layer_pose(data_->skeleton, data_->animation, data_->binding, time, local), "the animation pose");
  }
  std::vector<hkx::HkxQsTransform> model;
  require_ok(hkx::model_space_pose(data_->skeleton, local, model), "the model space pose");
  out.reserve(model.size());
  for (const auto& value : model) out.push_back(bone_transform(value));
  return out;
}

nif::Transform mover(const nif::NifFile& weapon, std::uint32_t block, const Rig& rig,
                     const std::vector<nif::Transform>& pose, const std::string& attach_bone, bool* own_bone) {
  if (own_bone != nullptr) *own_bone = false;
  if (!rig.loaded()) return {};
  const auto root = root_block(weapon);
  auto current = static_cast<std::int32_t>(block);
  for (std::size_t steps = 0; current >= 0 && steps <= weapon.blocks().size(); ++steps) {
    const auto at = static_cast<std::uint32_t>(current);
    if (at == root) break;
    if (weapon.node_for_block(at) >= 0) {
      if (const auto bone = rig.bone(block_name(weapon, at))) {
        if (own_bone != nullptr) *own_bone = lower(block_name(weapon, at)) != lower(attach_bone);
        return compose(pose.at(*bone), inverse(nif::shape_to_world(weapon, at)));
      }
    }
    current = weapon.parent(at);
  }
  const auto attach = rig.bone(attach_bone);
  return attach ? pose.at(*attach) : nif::Transform{};
}

}  // namespace fo4::weapon::detail
