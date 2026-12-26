#include "fo4/nif/turn.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <set>
#include <span>
#include <string>

#include "../nif_internal.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"

namespace fo4::nif {
namespace {

using Matrix = std::array<double, 9>;
using Quat = std::array<double, 4>;

constexpr std::size_t k_av_transform_bytes = 52;
constexpr std::size_t k_body_position_at = 0x30;
constexpr std::size_t k_body_orientation_at = 0x40;

struct Motion {
  Matrix r{1, 0, 0, 0, 1, 0, 0, 0, 1};
  Quat q{0, 0, 0, 1};
  double lift{0.0};

  template <class T> std::array<float, 3> rotate(const T* p) const {
    std::array<float, 3> out{};
    for (std::size_t i = 0; i < 3; ++i) {
      out[i] = static_cast<float>(r[3 * i] * p[0] + r[3 * i + 1] * p[1] + r[3 * i + 2] * p[2]);
    }
    return out;
  }
};

// Invariant: quaternions here are x, y, z, w; the product applies `inner` first.
Quat product(const Quat& outer, const Quat& inner) {
  const auto [ax, ay, az, aw] = outer;
  const auto [bx, by, bz, bw] = inner;
  return {aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
          aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz};
}

Matrix matrix_of(const Quat& q) {
  const auto [x, y, z, w] = q;
  return {1 - 2 * (y * y + z * z), 2 * (x * y - z * w),     2 * (x * z + y * w),
          2 * (x * y + z * w),     1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
          2 * (x * z - y * w),     2 * (y * z + x * w),     1 - 2 * (x * x + y * y)};
}

Motion motion_for(const TurnOptions& options) {
  constexpr double k_half_radians = 3.14159265358979323846 / 360.0;
  const double half = static_cast<double>(options.yaw_degrees) * k_half_radians;
  Motion motion;
  motion.q = {0.0, 0.0, std::sin(half), std::cos(half)};
  if (options.drawn_y_up) {
    const double quarter = 90.0 * k_half_radians;
    motion.q = product(motion.q, {std::sin(quarter), 0.0, 0.0, std::cos(quarter)});
  }
  motion.r = matrix_of(motion.q);
  return motion;
}

bool is_identity(const Transform& transform) {
  constexpr float k_tolerance = 1e-4f;
  if (std::abs(transform.s - 1.0f) > k_tolerance) return false;
  for (std::size_t i = 0; i < 3; ++i) {
    if (std::abs(transform.t[i]) > k_tolerance) return false;
    for (std::size_t j = 0; j < 3; ++j) {
      if (std::abs(transform.r[3 * i + j] - (i == j ? 1.0f : 0.0f)) > k_tolerance) return false;
    }
  }
  return true;
}

std::uint32_t require_turnable(const NifFile& nif, std::vector<std::string>& warnings) {
  if (nif.roots().size() != 1) throw parse_error(0, "turning needs a NIF with exactly one root");
  const auto root = nif.roots().front();
  if (nif.node_for_block(root) < 0) throw parse_error(0, "turning needs a root node");
  if (!is_identity(block_transform(nif, root))) {
    throw parse_error(0, "the root node has its own transform; clear it before turning the model");
  }
  std::set<std::string> kept;
  for (std::uint32_t i = 0; i < nif.blocks().size(); ++i) {
    const auto& type = nif.blocks()[i].type;
    if (type == "BSSkin::Instance" || type == "NiSkinInstance") {
      throw parse_error(0, "a skinned model stays where its skeleton is");
    }
    if (type == "NiControllerSequence") {
      throw parse_error(0, "this model is animated; its sequences would undo the turn");
    }
    if (type == "BSBound" || type == "BSMultiBound" || type == "BSPackedCombinedGeomDataExtra" ||
        type == "BSPackedCombinedSharedGeomDataExtra") {
      kept.insert(type);
    }
  }
  for (const auto& type : kept) warnings.push_back(type + " was left as it was and no longer matches the model");
  return root;
}

std::set<std::uint32_t> root_descendants(const NifFile& nif, std::uint32_t root) {
  std::set<std::uint32_t> seen;
  std::vector<std::uint32_t> queue{root};
  seen.insert(root);
  while (!queue.empty()) {
    const std::uint32_t current = queue.back();
    queue.pop_back();
    const std::int32_t index = nif.node_for_block(current);
    if (index < 0)
      continue;
    for (const auto child : nif.nodes()[static_cast<std::size_t>(index)].children) {
      if (child < nif.blocks().size() && seen.insert(child).second) {
        queue.push_back(child);
      }
    }
  }
  return seen;
}

double lowest_point(const NifFile& nif, std::uint32_t root, const Motion& motion) {
  double lowest = std::numeric_limits<double>::infinity();
  const auto descendants = root_descendants(nif, root);
  for (const auto& shape : read_shapes(nif)) {
    if (shape.hidden || !descendants.contains(shape.block))
      continue;
    const Transform placed = shape_to_global(nif, shape.block);
    for (std::size_t v = 0; v + 2 < shape.verts.size(); v += 3) {
      std::array<double, 3> at{};
      for (std::size_t i = 0; i < 3; ++i) {
        at[i] = placed.t[i] + placed.s * (placed.r[3 * i] * shape.verts[v] + placed.r[3 * i + 1] * shape.verts[v + 1] +
                                          placed.r[3 * i + 2] * shape.verts[v + 2]);
      }
      lowest = std::min(lowest, motion.r[6] * at[0] + motion.r[7] * at[1] + motion.r[8] * at[2]);
    }
  }
  if (!std::isfinite(lowest)) throw parse_error(0, "the model has no visible geometry to rest on the ground");
  return lowest;
}

std::vector<std::byte> block_copy(const NifFile& nif, std::uint32_t block) {
  const auto& info = nif.blocks().at(block);
  const auto first = nif.bytes().begin() + static_cast<std::ptrdiff_t>(info.offset);
  return {first, first + static_cast<std::ptrdiff_t>(info.size)};
}

void move_child(NifFile& nif, std::uint32_t block, const Motion& motion) {
  auto cursor = detail::block_cursor(nif, block);
  Transform transform = detail::read_av_header(cursor, nif).transform;
  const std::size_t at = cursor.absolute_offset() - nif.blocks()[block].offset - k_av_transform_bytes;

  const auto moved = motion.rotate(transform.t);
  std::array<float, 13> values{moved[0], moved[1], static_cast<float>(moved[2] + motion.lift)};
  for (std::size_t i = 0; i < 3; ++i) {
    for (std::size_t j = 0; j < 3; ++j) {
      values[3 + 3 * i + j] = static_cast<float>(motion.r[3 * i] * transform.r[j] + motion.r[3 * i + 1] * transform.r[3 + j] +
                                                 motion.r[3 * i + 2] * transform.r[6 + j]);
    }
  }
  values[12] = transform.s;

  auto bytes = block_copy(nif, block);
  if (at + k_av_transform_bytes > bytes.size()) throw parse_error(at, "a child of the root has a short transform");
  std::memcpy(bytes.data() + at, values.data(), k_av_transform_bytes);
  detail::overwrite_block_bytes(nif, block, bytes);
}

// Invariant: an empty, workshop or root-named parent places the point in the root's frame.
void move_connect_points(NifFile& nif, const std::string& root_name, const Motion& motion) {
  for (const auto block : connect_point_blocks(nif)) {
    if (nif.blocks()[block].type != k_connect_parents_type) continue;
    const auto parents = read_connect_parents(nif, block);
    auto bytes = block_copy(nif, block);
    std::size_t at = 2 * sizeof(std::uint32_t);
    for (const auto& point : parents.points) {
      at += sizeof(std::uint32_t) + point.parent.size();
      at += sizeof(std::uint32_t) + point.name.size();
      if (at + 7 * sizeof(float) > bytes.size()) throw parse_error(at, "a connect point runs past its block");
      const bool in_root = point.parent.empty() || point.parent == k_workshop_connect_parent || point.parent == root_name;
      if (in_root) {
        const Quat turned = product(motion.q, {point.rotation[1], point.rotation[2], point.rotation[3], point.rotation[0]});
        const auto moved = motion.rotate(point.translation);
        const std::array<float, 7> values{
            static_cast<float>(turned[3]), static_cast<float>(turned[0]), static_cast<float>(turned[1]),
            static_cast<float>(turned[2]), moved[0],                      moved[1],
            static_cast<float>(moved[2] + motion.lift)};
        std::memcpy(bytes.data() + at, values.data(), sizeof(values));
      }
      at += 8 * sizeof(float);
    }
    detail::overwrite_block_bytes(nif, block, bytes);
  }
}

void move_body(std::vector<std::byte>& data, std::size_t cinfo, const HknpBody& body, const Motion& motion) {
  if (cinfo + k_body_orientation_at + 4 * sizeof(float) > data.size()) {
    throw parse_error(cinfo, "a physics body runs past the physics system");
  }
  auto position = motion.rotate(body.position.data());
  position[2] = static_cast<float>(position[2] + motion.lift / k_hknp_game_units_per_metre);
  const Quat turned = product(motion.q, {body.orientation[0], body.orientation[1], body.orientation[2], body.orientation[3]});
  std::array<float, 4> orientation{};
  for (std::size_t i = 0; i < 4; ++i) orientation[i] = static_cast<float>(turned[i]);
  std::memcpy(data.data() + cinfo + k_body_position_at, position.data(), sizeof(position));
  std::memcpy(data.data() + cinfo + k_body_orientation_at, orientation.data(), sizeof(orientation));
}

// Bodies owned by child nodes follow their node, so only the root's own bodies are rewritten.
std::vector<std::byte> move_root_collision(const NifFile& nif, std::uint32_t root, const Motion& motion) {
  std::vector<std::byte> bytes = nif.bytes();
  for (const auto& blob : read_collision_blobs(nif)) {
    std::set<std::uint32_t> bodies;
    for (const auto& owner : blob.owners) {
      if (owner.target == static_cast<std::int32_t>(root)) bodies.insert(owner.body_id);
    }
    if (bodies.empty()) continue;
    HknpSystem system = decode_hknp_system(read_hknp_packfile(blob.bytes));
    if (system.root_class != "hknpPhysicsSystemData" || !system.constraints.empty()) {
      throw parse_error(0, "the root carries jointed collision, which cannot be turned");
    }
    for (const auto id : bodies) {
      if (id >= system.bodies.size()) throw parse_error(0, "a collision object names a body its system does not have");
      const HknpBody& body = system.bodies[id];
      if (body.dynamic) throw parse_error(0, "the root carries a moving physics body, which cannot be turned");
      move_body(system.packfile.objects.front().bytes, body.cinfo_offset, body, motion);
    }
    bytes = replace_collision_blob(read_nif(bytes), blob.block, write_hknp_packfile(system.packfile));
  }
  return bytes;
}

}  // namespace

TurnResult turn_model(const NifFile& nif, const TurnOptions& options) {
  if (!std::isfinite(options.yaw_degrees)) throw parse_error(0, "the turn angle is not a finite number");
  TurnResult result;
  const auto root = require_turnable(nif, result.warnings);
  Motion motion = motion_for(options);
  if (options.drop_to_ground)
    motion.lift = -lowest_point(nif, root, motion);

  NifFile work = read_nif(nif.bytes());
  const Node root_node = work.nodes()[static_cast<std::size_t>(work.node_for_block(root))];
  for (const auto child : root_node.children) {
    if (child < work.blocks().size()) move_child(work, child, motion);
  }
  move_connect_points(work, root_node.name, motion);
  result.bytes = move_root_collision(read_nif(work.bytes()), root, motion);
  return result;
}

}  // namespace fo4::nif
