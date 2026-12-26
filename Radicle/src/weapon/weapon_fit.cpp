#include "weapon_internal.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <set>
#include <stdexcept>

namespace fo4::weapon::detail {
namespace {

constexpr float k_tiny = 1.0e-3f;

struct Cloud {
  Vec3 low{};
  Vec3 high{};
  Vec3 centroid{};
  std::size_t count{0};

  float extent(std::size_t axis) const { return high[axis] - low[axis]; }
  Vec3 center() const { return {(low[0] + high[0]) * 0.5f, (low[1] + high[1]) * 0.5f, (low[2] + high[2]) * 0.5f}; }
};

Cloud rigid_cloud(const nif::NifFile& nif) {
  Cloud out;
  std::array<double, 3> sum{};
  for (const auto block : scene_blocks(nif)) {
    if (!nif::is_shape_block_type(nif.blocks()[block].type)) continue;
    const auto shape = nif::read_shape(nif, block);
    if (shape.skin_ref >= 0) continue;
    const auto world = nif::shape_to_world(nif, block);
    for (std::size_t v = 0; v + 2 < shape.verts.size(); v += 3) {
      const auto point = transform_point(world, {shape.verts[v], shape.verts[v + 1], shape.verts[v + 2]});
      for (std::size_t axis = 0; axis < 3; ++axis) {
        out.low[axis] = out.count == 0 ? point[axis] : std::min(out.low[axis], point[axis]);
        out.high[axis] = out.count == 0 ? point[axis] : std::max(out.high[axis], point[axis]);
        sum[axis] += point[axis];
      }
      ++out.count;
    }
  }
  if (out.count != 0) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      out.centroid[axis] = static_cast<float>(sum[axis] / static_cast<double>(out.count));
    }
  }
  return out;
}

std::map<std::string, Vec3> anchor_points(const nif::NifFile& nif) {
  std::map<std::string, Vec3> out;
  for (const auto block : scene_blocks(nif)) {
    if (nif.node_for_block(block) < 0) continue;
    const auto name = lower(block_name(nif, block));
    if (name.empty()) continue;
    const auto world = nif::shape_to_world(nif, block);
    out.emplace("node " + name, Vec3{world.t[0], world.t[1], world.t[2]});
  }
  for (const auto& point : placed_points(nif)) {
    out.emplace("connect point " + lower(point.name), Vec3{point.world.t[0], point.world.t[1], point.world.t[2]});
  }
  return out;
}

std::array<std::size_t, 3> axes_by_extent(const Cloud& cloud) {
  std::array<std::size_t, 3> order{0, 1, 2};
  std::stable_sort(order.begin(), order.end(),
                   [&](std::size_t a, std::size_t b) { return cloud.extent(a) > cloud.extent(b); });
  return order;
}

float determinant(const float r[9]) {
  return r[0] * (r[4] * r[8] - r[5] * r[7]) - r[1] * (r[3] * r[8] - r[5] * r[6]) + r[2] * (r[3] * r[7] - r[4] * r[6]);
}

// Constraint: maps the attachment's axes onto the reference's by extent rank, so the result is always a proper rotation.
void axis_rotation(const Cloud& base, const Cloud& moved, float out[9]) {
  const auto base_axes = axes_by_extent(base);
  const auto moved_axes = axes_by_extent(moved);
  std::fill(out, out + 9, 0.0f);
  std::size_t weakest = 0;
  float weakest_evidence = 0.0f;
  for (std::size_t rank = 0; rank < 3; ++rank) {
    const auto to = base_axes[rank];
    const auto from = moved_axes[rank];
    const float base_lean = (base.centroid[to] - base.center()[to]) / std::max(base.extent(to), k_tiny);
    const float moved_lean = (moved.centroid[from] - moved.center()[from]) / std::max(moved.extent(from), k_tiny);
    out[to * 3 + from] = (base_lean < 0.0f) == (moved_lean < 0.0f) ? 1.0f : -1.0f;
    const float evidence = std::min(std::fabs(base_lean), std::fabs(moved_lean));
    if (rank == 0 || evidence < weakest_evidence) {
      weakest = rank;
      weakest_evidence = evidence;
    }
  }
  if (determinant(out) < 0.0f) out[base_axes[weakest] * 3 + moved_axes[weakest]] *= -1.0f;
}

float spread(const std::vector<Vec3>& points, const Vec3& mean) {
  float total = 0.0f;
  for (const auto& point : points) total += std::hypot(point[0] - mean[0], point[1] - mean[1], point[2] - mean[2]);
  return total / static_cast<float>(points.size());
}

Vec3 mean_of(const std::vector<Vec3>& points) {
  Vec3 out{};
  for (const auto& point : points) {
    for (std::size_t axis = 0; axis < 3; ++axis) out[axis] += point[axis] / static_cast<float>(points.size());
  }
  return out;
}

}  // namespace

std::vector<std::string> animated_node_names(const nif::NifFile& weapon) {
  std::vector<std::string> out;
  std::set<std::string> seen;
  for (const auto block : scene_blocks(weapon)) {
    if (weapon.node_for_block(block) < 0) continue;
    auto name = block_name(weapon, block);
    if (!name.empty() && seen.insert(lower(name)).second) out.push_back(std::move(name));
  }
  return out;
}

std::vector<PartChoice> assign_parts(const nif::NifFile& weapon, const nif::NifFile& attachment,
                                     const std::map<std::uint32_t, std::string>& chosen) {
  const auto nodes = animated_node_names(weapon);
  const auto matching = [&](const std::string& name) -> const std::string* {
    const auto wanted = lower(name);
    for (const auto& node : nodes) {
      if (lower(node) == wanted) return &node;
    }
    return nullptr;
  };
  std::vector<PartChoice> out;
  std::set<std::uint32_t> used;
  const auto root = root_block(attachment);
  for (const auto block : scene_blocks(attachment)) {
    if (!nif::is_shape_block_type(attachment.blocks()[block].type)) continue;
    PartChoice part;
    part.block = block;
    part.name = block_name(attachment, block);
    part.skinned = nif::read_shape(attachment, block).skin_ref >= 0;
    if (const auto choice = chosen.find(block); choice != chosen.end()) {
      used.insert(block);
      if (!choice->second.empty()) {
        const auto* node = matching(choice->second);
        if (!node) throw std::invalid_argument("the reference weapon has no node named '" + choice->second + "'");
        part.node = *node;
      }
      part.method = "chosen";
    } else if (part.skinned) {
      part.method = "skinned shape, bound through its bones";
    } else {
      for (auto at = attachment.parent(block); at >= 0 && static_cast<std::uint32_t>(at) != root;
           at = attachment.parent(static_cast<std::uint32_t>(at))) {
        if (const auto* node = matching(block_name(attachment, static_cast<std::uint32_t>(at)))) {
          part.node = *node;
          part.method = "parent node has the same name";
          break;
        }
      }
      if (part.node.empty()) {
        const auto name = lower(part.name);
        for (const auto& node : nodes) {
          if (name.starts_with(lower(node)) && node.size() > part.node.size()) part.node = node;
        }
        part.method = part.node.empty() ? "no matching name, left static" : "shape name starts with the node name";
      }
    }
    out.push_back(std::move(part));
  }
  for (const auto& [block, node] : chosen) {
    if (!used.contains(block)) {
      throw std::invalid_argument("block " + std::to_string(block) + " is not a shape of the attachment");
    }
  }
  return out;
}

Proposal propose_alignment(const nif::NifFile& weapon, const nif::NifFile& attachment, bool match_length) {
  Proposal out;
  const auto base = rigid_cloud(weapon);
  const auto moved = rigid_cloud(attachment);
  const bool geometry = base.count != 0 && moved.count != 0;

  const auto base_anchors = anchor_points(weapon);
  std::vector<Vec3> to;
  std::vector<Vec3> from;
  for (const auto& [name, point] : anchor_points(attachment)) {
    const auto found = base_anchors.find(name);
    if (found == base_anchors.end()) continue;
    out.anchors.push_back(name);
    to.push_back(found->second);
    from.push_back(point);
  }

  nif::Transform change;
  if (geometry) {
    axis_rotation(base, moved, change.r);
    out.rotation_method = "longest extents lined up, ends chosen by where the vertices lean";
  } else {
    out.rotation_method = "no rigid geometry in both files, left unrotated";
  }

  const float longest_base = std::max({base.extent(0), base.extent(1), base.extent(2)});
  const float longest_moved = std::max({moved.extent(0), moved.extent(1), moved.extent(2)});
  const float spread_from = from.size() > 1 ? spread(from, mean_of(from)) : 0.0f;
  const float spread_to = to.size() > 1 ? spread(to, mean_of(to)) : 0.0f;
  if (match_length && geometry && longest_moved > k_tiny && longest_base > k_tiny) {
    change.s = longest_base / longest_moved;
    out.scale_method = "longest extent matched to the reference";
  } else if (spread_from > k_tiny && spread_to > k_tiny) {
    change.s = spread_to / spread_from;
    out.scale_method = "spacing of the shared points";
  } else {
    out.scale_method = "unchanged";
  }

  if (!to.empty()) {
    const auto target = mean_of(to);
    const auto source = transform_point(change, mean_of(from));
    for (std::size_t axis = 0; axis < 3; ++axis) change.t[axis] = target[axis] - source[axis];
    out.translation_method = "average of " + std::to_string(to.size()) + " shared node and connect point positions";
  } else if (geometry) {
    const auto target = base.center();
    const auto source = transform_point(change, moved.center());
    for (std::size_t axis = 0; axis < 3; ++axis) change.t[axis] = target[axis] - source[axis];
    out.translation_method = "bounding box centres";
  } else {
    out.translation_method = "nothing to compare, left in place";
  }
  out.offset = transform_offset(change);
  return out;
}

}  // namespace fo4::weapon::detail
