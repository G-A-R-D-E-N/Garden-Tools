#include "fo4/nif/collision/collision.hpp"
#include "../import/import_blocks.hpp"
#include "../write/write_model.hpp"
#include "../nif_internal.hpp"
#include "../write/write_refs.hpp"
#include "fo4/core/constants.hpp"
#include "../write/write_blocks.hpp"
#include "fo4/nif/nif_write.hpp"

#include <bit>
#include <map>
#include <set>

// --- collision_build.cpp ---
namespace fo4::nif {
namespace {

constexpr std::size_t k_axes = 3;
constexpr std::size_t k_max_hull_vertices = 255;
constexpr float k_min_tolerance = 1e-6f;
constexpr std::uint16_t k_no_index = 0xFFFFU;

using Vec3 = std::array<double, k_axes>;
using PositionKey = std::array<std::uint32_t, k_axes>;

Vec3 sub(const Vec3& a, const Vec3& b) { return Vec3{a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec3 cross(const Vec3& a, const Vec3& b) {
  return Vec3{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
double dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
double length(const Vec3& a) { return std::sqrt(dot(a, a)); }

PositionKey key_of(const float* position) {
  return PositionKey{std::bit_cast<std::uint32_t>(position[0]), std::bit_cast<std::uint32_t>(position[1]),
                     std::bit_cast<std::uint32_t>(position[2])};
}

struct Face {
  std::array<std::uint16_t, 3> corners{};
  Vec3 normal{};
  double offset{0.0};
  double area{0.0};
};

}

MeshHull build_convex_hull_from_mesh(std::span<const float> verts, std::span<const std::uint16_t> tris,
                                    std::uint32_t material_crc, float tolerance_nif_units,
                                    float game_units_per_metre) {
  if (verts.size() % k_axes != 0 || verts.empty()) throw std::invalid_argument("mesh vertices must be whole xyz positions");
  if (tris.size() % k_axes != 0 || tris.empty()) throw std::invalid_argument("mesh triangles must be whole faces");
  if (!std::isfinite(tolerance_nif_units) || tolerance_nif_units < 0.0f) {
    throw std::invalid_argument("hull tolerance must be finite and non-negative");
  }
  if (!(game_units_per_metre > 0.0f) || !std::isfinite(game_units_per_metre)) {
    throw std::invalid_argument("game units per metre must be finite and positive");
  }
  const auto vertex_count = verts.size() / k_axes;
  for (const float value : verts) {
    if (!std::isfinite(value)) throw std::invalid_argument("a mesh vertex position is not finite");
  }
  for (const auto index : tris) {
    if (static_cast<std::size_t>(index) >= vertex_count) throw std::invalid_argument("a mesh triangle index is out of range");
  }
  const double slack = std::max(static_cast<double>(tolerance_nif_units), static_cast<double>(k_min_tolerance));

  std::vector<Vec3> positions;
  positions.reserve(vertex_count);
  for (std::size_t v = 0; v < vertex_count; ++v) {
    positions.push_back(Vec3{verts[3 * v], verts[3 * v + 1], verts[3 * v + 2]});
  }

  std::vector<bool> referenced(vertex_count, false);
  for (std::size_t face = 0; face + k_axes <= tris.size(); face += k_axes) {
    const auto a = tris[face], b = tris[face + 1], c = tris[face + 2];
    if (a == b || b == c || a == c) continue;
    referenced[a] = true;
    referenced[b] = true;
    referenced[c] = true;
  }
  std::map<PositionKey, std::uint16_t> distinct_of_key;
  std::vector<std::uint16_t> distinct_of_vertex(vertex_count, k_no_index);
  std::vector<Vec3> distinct;
  for (std::size_t v = 0; v < vertex_count; ++v) {
    if (!referenced[v]) continue;
    const auto key = key_of(&verts[3 * v]);
    const auto [found, inserted] = distinct_of_key.try_emplace(key, static_cast<std::uint16_t>(distinct.size()));
    if (inserted) distinct.push_back(positions[v]);
    distinct_of_vertex[v] = found->second;
  }
  if (distinct.empty()) throw std::invalid_argument("the mesh has no referenced vertex position");
  if (distinct.size() > k_max_hull_vertices) {
    throw std::invalid_argument("the mesh has more than 255 distinct vertex positions, which a convex shape cannot hold");
  }

  std::vector<Face> faces;
  std::set<std::array<std::uint16_t, k_axes>> seen_corners;
  std::map<std::pair<std::uint16_t, std::uint16_t>, std::size_t> edge_uses;
  std::size_t considered = 0;
  for (std::size_t face = 0; face + k_axes <= tris.size(); face += k_axes) {
    const auto first = distinct_of_vertex[tris[face]];
    const auto second = distinct_of_vertex[tris[face + 1]];
    const auto third = distinct_of_vertex[tris[face + 2]];
    if (first == k_no_index || second == k_no_index || third == k_no_index) continue;
    if (first == second || second == third || first == third) continue;
    auto corners = std::array<std::uint16_t, k_axes>{first, second, third};
    std::sort(corners.begin(), corners.end());
    if (!seen_corners.insert(corners).second) continue;
    for (std::size_t a = 0; a < k_axes; ++a) {
      for (std::size_t b = a + 1; b < k_axes; ++b) ++edge_uses[{corners[a], corners[b]}];
    }
    const Vec3 normal = cross(sub(distinct[second], distinct[first]), sub(distinct[third], distinct[first]));
    const double area2 = length(normal);
    if (!(area2 > 1e-12)) continue;
    ++considered;
    const Vec3 unit{normal[0] / area2, normal[1] / area2, normal[2] / area2};
    const double offset = dot(unit, distinct[first]);
    bool outward = true;
    bool inward = true;
    bool others = false;
    for (std::size_t p = 0; p < distinct.size(); ++p) {
      if (p == first || p == second || p == third) continue;
      others = true;
      const double side = dot(unit, distinct[p]) - offset;
      if (side > slack) outward = false;
      if (side < -slack) inward = false;
    }
    if (!others || (!outward && !inward)) continue;
    faces.push_back(Face{{first, second, third}, unit, offset, area2 / 2.0});
  }
  if (faces.empty()) throw std::invalid_argument("the mesh has no supporting plane, so it has no convex hull face");

  std::vector<bool> supported(distinct.size(), false);
  for (std::size_t p = 0; p < distinct.size(); ++p) {
    for (const auto& face : faces) {
      if (std::fabs(dot(face.normal, distinct[p]) - face.offset) <= slack) {
        supported[p] = true;
        break;
      }
    }
  }
  for (std::size_t p = 0; p < distinct.size(); ++p) {
    if (!supported[p]) throw std::invalid_argument("a mesh vertex lies inside every hull plane, so the mesh is not convex");
  }
  if (distinct.size() < 4) throw std::invalid_argument("the mesh hull has fewer than four vertices, so it is not volumetric");

  Vec3 centroid{0.0, 0.0, 0.0};
  Vec3 low = distinct.front();
  Vec3 high = distinct.front();
  for (const auto& point : distinct) {
    for (std::size_t axis = 0; axis < k_axes; ++axis) {
      low[axis] = std::min(low[axis], point[axis]);
      high[axis] = std::max(high[axis], point[axis]);
      centroid[axis] += point[axis];
    }
  }
  for (std::size_t axis = 0; axis < k_axes; ++axis) centroid[axis] /= static_cast<double>(distinct.size());
  double thinnest = std::numeric_limits<double>::max();
  for (std::size_t axis = 0; axis < k_axes; ++axis) thinnest = std::min(thinnest, high[axis] - low[axis]);
  if (!(thinnest > slack)) throw std::invalid_argument("the mesh hull has no axis thicker than the tolerance");

  double nearest = std::numeric_limits<double>::max();
  double volume = 0.0;
  for (const auto& face : faces) {
    const double distance = std::fabs(dot(face.normal, centroid) - face.offset);
    nearest = std::min(nearest, distance);
    volume += face.area * distance / 3.0;
  }
  if (!(nearest > slack)) throw std::invalid_argument("the mesh hull is flat: no vertex lies off a face plane by more than the tolerance");
  for (const auto& entry : edge_uses) {
    if (entry.second != 2) {
      throw std::invalid_argument("the mesh surface is not closed, so its hull volume cannot be established");
    }
  }

  std::vector<std::uint16_t> compact(distinct.size(), k_no_index);
  std::vector<HknpVec3> hull_vertices;
  hull_vertices.reserve(distinct.size());
  for (std::size_t v = 0; v < vertex_count; ++v) {
    if (!referenced[v]) continue;
    const auto p = distinct_of_vertex[v];
    if (p == k_no_index || compact[p] != k_no_index) continue;
    compact[p] = static_cast<std::uint16_t>(hull_vertices.size());
    const auto& point = distinct[p];
    hull_vertices.push_back(HknpVec3{static_cast<float>(point[0] / game_units_per_metre),
                                     static_cast<float>(point[1] / game_units_per_metre),
                                     static_cast<float>(point[2] / game_units_per_metre)});
  }

  MeshHull hull;
  hull.shape.kind = HknpShapeKind::convex;
  hull.shape.class_name = "hknpConvexShape";
  hull.shape.shape_flags = k_convex_shape_flags;
  hull.shape.convex_radius = 0.0f;
  hull.shape.material_crc = material_crc;
  hull.shape.vertices = std::move(hull_vertices);
  hull.nearest_face_distance_metres = static_cast<float>(nearest / game_units_per_metre);
  hull.volume_metres3 = static_cast<float>(volume / (static_cast<double>(game_units_per_metre) *
                                                    static_cast<double>(game_units_per_metre) *
                                                    static_cast<double>(game_units_per_metre)));
  hull.triangles_considered = considered;
  hull.distinct_positions = distinct.size();
  hull.face_indices.reserve(faces.size() * k_axes);
  for (const auto& face : faces) {
    for (const auto corner : face.corners) hull.face_indices.push_back(compact[corner]);
  }
  return hull;
}

std::vector<std::byte> encode_collision_payload(std::span<const float> verts, std::span<const std::uint16_t> tris,
                                               std::uint32_t material_crc, const HknpStaticBody& body,
                                               float tolerance_nif_units, float game_units_per_metre) {
  const auto hull = build_convex_hull_from_mesh(verts, tris, material_crc, tolerance_nif_units, game_units_per_metre);
  return write_hknp_packfile(author_hknp_static_body(hull.shape, body));
}

std::vector<std::byte> replace_collision_blob(const NifFile& nif, std::uint32_t block, std::span<const std::byte> payload) {
  if (block >= nif.blocks().size()) {
    throw parse_error(0, "collision block " + std::to_string(block) + " is not in the file");
  }
  const auto& info = nif.blocks()[block];
  if (!is_collision_system_type(info.type)) {
    throw parse_error(info.offset, "block " + std::to_string(block) + " is not a bhkPhysicsSystem or bhkRagdollSystem");
  }
  if (info.size < 4) throw parse_error(info.offset, "the collision block is shorter than its length prefix");
  const auto stored = static_cast<std::size_t>(write_detail::read_int<std::uint32_t>(nif.bytes(), info.offset));
  if (stored + 4 > info.size) {
    throw parse_error(info.offset, "the collision blob length runs past the end of its block");
  }
  if (payload.empty()) throw std::invalid_argument("a collision payload may not be empty");
  if (payload.size() > std::numeric_limits<std::uint32_t>::max()) {
    throw std::invalid_argument("the collision payload is too large for its length prefix");
  }
  read_hknp_packfile(payload);
  auto model = write_detail::load_model(nif);
  const auto tail_length = info.size - 4 - stored;
  const auto tail = std::span<const std::byte>(nif.bytes()).subspan(info.offset + 4 + stored, tail_length);
  std::vector<std::byte> bytes(4 + payload.size() + tail.size());
  const auto size = static_cast<std::uint32_t>(payload.size());
  for (std::size_t i = 0; i < 4; ++i) {
    bytes[i] = static_cast<std::byte>(static_cast<std::uint8_t>((size >> (8 * i)) & 0xFFU));
  }
  std::copy(payload.begin(), payload.end(), bytes.begin() + 4);
  std::copy(tail.begin(), tail.end(), bytes.begin() + 4 + static_cast<std::ptrdiff_t>(payload.size()));
  model.blocks[block] = std::move(bytes);
  auto out = write_detail::serialize(model);
  read_nif(out);
  return out;
}
}

// --- collision_attach.cpp ---
namespace fo4::nif {
namespace {

using namespace write_detail;

constexpr std::string_view k_collision_object = "bhkNPCollisionObject";
constexpr std::string_view k_physics_system = "bhkPhysicsSystem";
constexpr std::string_view k_ragdoll_system = "bhkRagdollSystem";
constexpr std::string_view k_bsx_flags = "BSXFlags";
constexpr std::string_view k_bsx_name = "BSX";
constexpr std::string_view k_cloth_extra = "BSClothExtraData";
constexpr std::uint16_t k_collision_owner_flags = 0x80;
constexpr std::uint32_t k_havok_bsx_bit = 2;
constexpr std::size_t k_object_data_at = 6;
constexpr std::size_t k_av_collision_base = 68;

bool is_system(std::string_view type) { return type == k_physics_system || type == k_ragdoll_system; }

void require_size(const Bytes& bytes, std::size_t size) {
  if (bytes.size() < size) throw parse_error(0, "block is shorter than its reference layout");
}

std::string_view type_of(const Model& model, std::int32_t block) {
  if (block < 0 || static_cast<std::size_t>(block) >= model.blocks.size()) return {};
  return write_detail::block_type(model, static_cast<std::uint32_t>(block));
}

std::uint32_t find_node(const NifFile& nif, std::string_view name) {
  const Node* found = nullptr;
  std::size_t matches = 0;
  for (const auto& node : nif.nodes()) {
    if (node.name != name) continue;
    if (matches++ == 0) found = &node;
  }
  if (matches > 1) {
    throw parse_error(0, "node '" + std::string(name) + "' names " + std::to_string(matches) +
                             " nodes in this NIF; the node is ambiguous");
  }
  if (found == nullptr) throw parse_error(0, "no node named '" + std::string(name) + "' in the NIF");
  return found->block;
}

bool under_editor_marker(const NifFile& nif, std::uint32_t block) {
  for (auto current = nif.parent(block); current >= 0; current = nif.parent(static_cast<std::uint32_t>(current))) {
    const auto index = nif.node_for_block(static_cast<std::uint32_t>(current));
    if (index >= 0 && is_editor_marker_name(nif.nodes()[static_cast<std::size_t>(index)].name)) return true;
  }
  return false;
}

void append_under_node(const NifFile& nif, const Shape& shape, std::uint32_t node,
                       std::vector<import_detail::Vec3>& positions, std::vector<std::uint32_t>& tris) {
  std::vector<Transform> chain;
  auto current = static_cast<std::int32_t>(shape.block);
  for (std::size_t steps = 0; current >= 0 && static_cast<std::uint32_t>(current) != node; ++steps) {
    if (steps > nif.blocks().size()) throw parse_error(0, "parent chain contains a cycle");
    chain.push_back(block_transform(nif, static_cast<std::uint32_t>(current)));
    current = nif.parent(static_cast<std::uint32_t>(current));
  }
  if (current < 0) return;
  if (shape.hidden || is_editor_marker_name(shape.name) || under_editor_marker(nif, shape.block)) return;
  if (shape.skin_ref >= 0) {
    throw std::invalid_argument("shape '" + shape.name +
                                "' under the node is skinned; collision cannot be generated from skin-space vertices");
  }
  const auto base = static_cast<std::uint32_t>(positions.size());
  for (std::size_t i = 0; i + 2 < shape.verts.size(); i += 3) {
    import_detail::Vec3 point{shape.verts[i], shape.verts[i + 1], shape.verts[i + 2]};
    for (const auto& xf : chain) {
      const auto local = point;
      for (std::size_t row = 0; row < 3; ++row) {
        const float turned = xf.r[row * 3] * local[0] + xf.r[row * 3 + 1] * local[1] + xf.r[row * 3 + 2] * local[2];
        point[row] = xf.s * turned + xf.t[row];
      }
    }
    if (!std::isfinite(point[0]) || !std::isfinite(point[1]) || !std::isfinite(point[2])) {
      throw std::invalid_argument("a shape vertex is not finite; collision needs finite geometry");
    }
    positions.push_back(point);
  }
  for (const auto index : shape.tris) tris.push_back(base + index);
}

std::size_t collision_slot(const Bytes& bytes) { return k_av_collision_base + 4 * std::size_t{uint_at(bytes, 4)}; }

std::uint16_t type_index(Model& model, std::string_view type) {
  auto found = std::find(model.block_types.begin(), model.block_types.end(), std::string(type));
  if (found == model.block_types.end()) {
    model.block_types.emplace_back(type);
    found = model.block_types.end() - 1;
  }
  return static_cast<std::uint16_t>(found - model.block_types.begin());
}

std::uint32_t append_block(Model& model, std::string_view type, Bytes bytes) {
  model.blocks.push_back(std::move(bytes));
  model.block_type_index.push_back(type_index(model, type));
  return static_cast<std::uint32_t>(model.blocks.size() - 1);
}

void add_extra_ref(Model& model, std::uint32_t block, std::uint32_t extra) {
  auto& bytes = model.blocks[block];
  const auto count = uint_at(bytes, 4);
  require_size(bytes, 8 + 4 * std::size_t{count});
  Bytes ref;
  append_int(ref, static_cast<std::int32_t>(extra));
  bytes.insert(bytes.begin() + static_cast<std::ptrdiff_t>(8 + 4 * std::size_t{count}), ref.begin(), ref.end());
  write_int(bytes, 4, count + 1);
}

std::vector<std::uint32_t> holders_of(const Model& model, std::uint32_t target) {
  std::vector<std::uint32_t> holders;
  for (std::uint32_t block = 0; block < model.blocks.size(); ++block) {
    for (const auto offset : write_detail::ref_offsets(model, block)) {
      if (int_at(model.blocks[block], offset) == static_cast<std::int32_t>(target)) {
        holders.push_back(block);
        break;
      }
    }
  }
  return holders;
}

bool removable(const Model& model, std::int32_t target, const std::vector<std::uint32_t>& removing) {
  if (target < 0 || static_cast<std::size_t>(target) >= model.blocks.size()) return false;
  if (std::find(model.roots.begin(), model.roots.end(), target) != model.roots.end()) return false;
  const auto holders = holders_of(model, static_cast<std::uint32_t>(target));
  return std::all_of(holders.begin(), holders.end(), [&removing](std::uint32_t holder) {
    return std::find(removing.begin(), removing.end(), holder) != removing.end();
  });
}

void retire_object(const Model& model, std::int32_t object, std::vector<std::uint32_t>& removing) {
  if (!removable(model, object, removing)) return;
  removing.push_back(static_cast<std::uint32_t>(object));
  const auto system = int_at(model.blocks[static_cast<std::size_t>(object)], k_object_data_at);
  if (is_system(type_of(model, system)) && removable(model, system, removing)) {
    removing.push_back(static_cast<std::uint32_t>(system));
  }
}

void remove_blocks(Model& model, std::vector<std::uint32_t> removed) {
  if (removed.empty()) return;
  std::sort(removed.begin(), removed.end());
  removed.erase(std::unique(removed.begin(), removed.end()), removed.end());
  const auto count = static_cast<std::int32_t>(model.blocks.size());
  const auto renumber = [&removed, count](std::int32_t value) {
    if (value < 0) return value;
    if (value >= count) throw parse_error(0, "reference lies outside the block table");
    const auto target = static_cast<std::uint32_t>(value);
    if (std::binary_search(removed.begin(), removed.end(), target)) {
      throw parse_error(0, "a block still references a removed collision block");
    }
    const auto below = std::lower_bound(removed.begin(), removed.end(), target) - removed.begin();
    return value - static_cast<std::int32_t>(below);
  };
  for (std::uint32_t block = 0; block < model.blocks.size(); ++block) {
    if (std::binary_search(removed.begin(), removed.end(), block)) continue;
    for (const auto offset : write_detail::ref_offsets(model, block)) {
      write_int(model.blocks[block], offset, renumber(int_at(model.blocks[block], offset)));
    }
  }
  for (auto& root : model.roots) root = renumber(root);
  for (auto it = removed.rbegin(); it != removed.rend(); ++it) {
    const auto index = static_cast<std::ptrdiff_t>(*it);
    model.blocks.erase(model.blocks.begin() + index);
    model.block_type_index.erase(model.block_type_index.begin() + index);
  }
}

std::vector<std::byte> finish(const Model& model) {
  auto bytes = write_detail::serialize(model);
  read_nif(bytes);
  return bytes;
}

Bytes object_bytes(std::int32_t target, std::int32_t system, std::uint32_t body_id) {
  Bytes out;
  append_int(out, target);
  append_int(out, k_collision_owner_flags);
  append_int(out, system);
  append_int(out, body_id);
  return out;
}

Bytes system_bytes(std::span<const std::byte> packfile) {
  Bytes out;
  append_int(out, static_cast<std::uint32_t>(packfile.size()));
  out.insert(out.end(), packfile.begin(), packfile.end());
  return out;
}

std::optional<std::uint32_t> find_block(const NifFile& nif, std::string_view type) {
  for (std::size_t block = 0; block < nif.blocks().size(); ++block) {
    if (nif.blocks()[block].type == type) return static_cast<std::uint32_t>(block);
  }
  return std::nullopt;
}

}

std::vector<std::byte> set_node_collision(const NifFile& nif, std::string_view node_name,
                                          std::span<const std::byte> packfile, std::uint32_t body_id) {
  const auto system = decode_hknp_system(read_hknp_packfile(packfile));
  if (body_id >= system.bodies.size()) {
    throw std::invalid_argument("body id " + std::to_string(body_id) + " is not a body of the packfile");
  }
  auto model = write_detail::load_model(nif);
  const auto node = find_node(nif, node_name);
  const auto slot = collision_slot(model.blocks[node]);
  const auto old_object = int_at(model.blocks[node], slot);
  if (old_object >= 0 && type_of(model, old_object) != k_collision_object) {
    throw parse_error(0, "node's collision reference is not a bhkNPCollisionObject");
  }
  if (old_object >= 0 &&
      type_of(model, int_at(model.blocks[static_cast<std::size_t>(old_object)], k_object_data_at)) == k_ragdoll_system) {
    throw parse_error(0, "node's collision is part of a ragdoll system; replacing it would detach the bone");
  }

  const auto object = static_cast<std::uint32_t>(model.blocks.size());
  const auto target = static_cast<std::int32_t>(node);
  append_block(model, k_collision_object, object_bytes(target, static_cast<std::int32_t>(object + 1), body_id));
  append_block(model, k_physics_system, system_bytes(packfile));
  write_int(model.blocks[node], slot, static_cast<std::int32_t>(object));

  std::vector<std::uint32_t> removing;
  if (old_object >= 0) retire_object(model, old_object, removing);
  remove_blocks(model, removing);
  return finish(model);
}

std::vector<std::byte> ensure_havok_flag(std::vector<std::byte> bytes) {
  const auto nif = read_nif(bytes);
  const auto findings = lint_collision(nif);
  const auto missing = [](const CollisionFinding& finding) { return finding.issue == CollisionIssue::bsx_mismatch; };
  if (std::none_of(findings.begin(), findings.end(), missing)) return bytes;
  return set_havok_flag(nif, true);
}

std::vector<std::byte> generate_node_collision(const NifFile& nif, std::string_view node_name, std::string_view kind,
                                               float mass_kg) {
  ImportOptions options;
  options.box_collision = kind == "box";
  options.hull_collision = kind == "hull";
  options.mesh_collision = kind == "mesh";
  options.body_mass = mass_kg;
  if (!options.box_collision && !options.hull_collision && !options.mesh_collision) {
    throw std::invalid_argument("collision kind must be box, hull or mesh");
  }
  import_detail::validate_import_collision(options);
  const auto node = find_node(nif, node_name);
  std::vector<import_detail::Vec3> positions;
  std::vector<std::uint32_t> tris;
  for (const auto& shape : read_shapes(nif)) append_under_node(nif, shape, node, positions, tris);
  if (positions.empty()) {
    throw std::invalid_argument("node '" + std::string(node_name) + "' has no visible shape geometry to build collision from");
  }
  const auto packfile =
      import_detail::collision_packfile(positions, tris, import_detail::bounds_of(positions), options);
  return ensure_havok_flag(set_node_collision(nif, node_name, packfile, 0U));
}

std::vector<std::byte> remove_node_collision(const NifFile& nif, std::string_view node_name) {
  auto model = write_detail::load_model(nif);
  const auto node = find_node(nif, node_name);
  const auto slot = collision_slot(model.blocks[node]);
  const auto object = int_at(model.blocks[node], slot);
  if (object < 0) return finish(model);
  if (type_of(model, object) != k_collision_object) {
    throw parse_error(0, "node's collision reference is not a bhkNPCollisionObject");
  }
  const auto system = int_at(model.blocks[static_cast<std::size_t>(object)], k_object_data_at);
  if (type_of(model, system) == k_ragdoll_system && holders_of(model, static_cast<std::uint32_t>(system)).size() > 1) {
    throw parse_error(0, "node's collision is part of a ragdoll system other objects use; removing it would detach the bone");
  }
  write_int(model.blocks[node], slot, std::int32_t{-1});
  std::vector<std::uint32_t> removing;
  retire_object(model, object, removing);
  remove_blocks(model, removing);
  return finish(model);
}

std::vector<std::byte> copy_cloth_extra_data(const NifFile& nif, std::string_view node_name, const NifFile& donor) {
  const auto source = find_block(donor, k_cloth_extra);
  if (!source) throw parse_error(0, "donor NIF has no BSClothExtraData block");
  const auto& info = donor.blocks()[*source];
  const auto slice = std::span<const std::byte>(donor.bytes()).subspan(info.offset, info.size);
  Bytes block(slice.begin(), slice.end());
  auto cursor = detail::block_cursor(donor, *source);
  const auto name = cursor.read_i32();
  if (name >= 0 && static_cast<std::size_t>(name) >= donor.strings().size()) {
    throw parse_error(info.offset, "donor BSClothExtraData names a string outside the string table");
  }

  auto model = write_detail::load_model(nif);
  const auto node = find_node(nif, node_name);
  const auto name_index = name >= 0 ? intern_string(model, donor.strings()[static_cast<std::size_t>(name)])
                                    : std::int32_t{-1};
  write_int(block, 0, name_index);
  const auto cloth = append_block(model, k_cloth_extra, std::move(block));
  add_extra_ref(model, node, cloth);
  return finish(model);
}

std::vector<std::byte> set_havok_flag(const NifFile& nif, bool enabled) {
  if (nif.roots().empty()) throw parse_error(0, "NIF has no root block");
  const auto root = nif.roots().front();
  if (nif.node_for_block(root) < 0) {
    throw parse_error(nif.blocks()[root].offset, "root block is not a node, so its BSXFlags cannot be set");
  }
  auto model = write_detail::load_model(nif);
  std::optional<std::uint32_t> flags_block;
  const auto count = uint_at(model.blocks[root], 4);
  for (std::size_t i = 0; i < count; ++i) {
    const auto ref = int_at(model.blocks[root], 8 + 4 * i);
    if (type_of(model, ref) == k_bsx_flags) {
      flags_block = static_cast<std::uint32_t>(ref);
      break;
    }
  }
  if (flags_block) {
    for (const auto holder : holders_of(model, *flags_block)) {
      if (holder == root) continue;
      const auto node = nif.node_for_block(holder);
      const auto owner = node >= 0 ? "node '" + nif.nodes()[static_cast<std::size_t>(node)].name + "'"
                                   : "block " + std::to_string(holder);
      throw parse_error(0, "BSXFlags block " + std::to_string(*flags_block) + " is also referenced by " + owner +
                               ", so the root's Havok flag cannot be changed");
    }
    auto& bytes = model.blocks[*flags_block];
    const auto flags = uint_at(bytes, 4);
    write_int(bytes, 4, enabled ? (flags | k_havok_bsx_bit) : (flags & ~k_havok_bsx_bit));
  } else if (enabled) {
    Bytes block;
    append_int(block, intern_string(model, std::string(k_bsx_name)));
    append_int(block, k_havok_bsx_bit);
    add_extra_ref(model, root, append_block(model, k_bsx_flags, std::move(block)));
  }
  return finish(model);
}

}

// --- physics_nif.cpp ---
namespace fo4::nif {
namespace {

using write_detail::Bytes;

constexpr std::uint32_t k_physics_material_crc = 0x064003D4U;
constexpr std::int32_t k_bsx_block = 1;
constexpr std::int32_t k_physics_system_block = 3;

HknpSystemBody static_mesh_body(HknpShape shape) {
  HknpSystemBody body;
  body.shape = std::move(shape);
  body.mass = 0.0f;
  return body;
}

constexpr std::size_t k_section_budget = 480;
constexpr std::size_t k_max_bodies = 255;

HknpShape compressed_shape() {
  HknpShape shape;
  shape.kind = HknpShapeKind::compressed_mesh;
  shape.class_name = "hknpCompressedMeshShape";
  shape.material_crc = k_physics_material_crc;
  return shape;
}

HknpShape shape_for_range(const std::vector<HknpVec3>& vertices, const std::vector<HknpMeshTriangle>& triangles,
                          std::size_t first, std::size_t last) {
  auto shape = compressed_shape();
  std::vector<std::int64_t> local(vertices.size(), -1);
  for (std::size_t t = first; t < last; ++t) {
    HknpMeshTriangle triangle = triangles[t];
    const auto used = triangle.quad ? 4U : 3U;
    for (std::uint32_t k = 0; k < used; ++k) {
      const auto global = triangle.indices[k];
      if (local[global] < 0) {
        local[global] = static_cast<std::int64_t>(shape.mesh_vertices.size());
        shape.mesh_vertices.push_back(vertices[global]);
      }
      triangle.indices[k] = static_cast<std::uint32_t>(local[global]);
    }
    shape.mesh_triangles.push_back(triangle);
  }
  return shape;
}

void append_bodies(std::vector<HknpSystemBody>& bodies, const std::vector<HknpVec3>& vertices,
                   const std::vector<HknpMeshTriangle>& triangles, std::size_t first, std::size_t last) {
  auto shape = shape_for_range(vertices, triangles, first, last);
  if (hknp_section_count(shape) <= k_section_budget || last - first <= 1U) {
    bodies.push_back(static_mesh_body(std::move(shape)));
    return;
  }
  if (bodies.size() + 2U > k_max_bodies) {
    throw std::invalid_argument("a cell physics NIF needs more than 255 bodies to hold its sections");
  }
  const auto middle = first + (last - first) / 2U;
  append_bodies(bodies, vertices, triangles, first, middle);
  append_bodies(bodies, vertices, triangles, middle, last);
}

Bytes build_packfile(std::span<const PhysicsMeshInput> meshes) {
  std::vector<HknpVec3> vertices;
  std::vector<HknpMeshTriangle> triangles;
  for (const auto& mesh : meshes) {
    if (mesh.positions.size() % 3U != 0) {
      throw std::invalid_argument("a cell physics mesh needs xyz positions");
    }
    const auto count = mesh.positions.size() / 3U;
    if (count == 0 || mesh.indices.size() < 3) continue;
    if (vertices.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()) - count) {
      throw std::invalid_argument("a cell physics mesh names more vertices than a triangle index can hold");
    }
    const auto base = static_cast<std::uint32_t>(vertices.size());
    for (std::size_t v = 0; v < count; ++v) {
      vertices.push_back({mesh.positions[3 * v] / k_hknp_game_units_per_metre,
                          mesh.positions[3 * v + 1] / k_hknp_game_units_per_metre,
                          mesh.positions[3 * v + 2] / k_hknp_game_units_per_metre});
    }
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
      const auto a = mesh.indices[i];
      const auto b = mesh.indices[i + 1];
      const auto c = mesh.indices[i + 2];
      if (static_cast<std::size_t>(a) >= count || static_cast<std::size_t>(b) >= count ||
          static_cast<std::size_t>(c) >= count) {
        throw std::invalid_argument("a cell physics mesh triangle index runs past its vertex list");
      }
      HknpMeshTriangle triangle;
      triangle.indices = {base + a, base + b, base + c, 0U};
      triangle.material_crc = k_physics_material_crc;
      triangles.push_back(triangle);
    }
  }
  if (vertices.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
    throw std::invalid_argument("a cell physics mesh names more vertices than a triangle index can hold");
  }
  if (triangles.empty()) throw std::invalid_argument("a cell physics NIF needs at least one triangle");
  std::vector<HknpSystemBody> bodies;
  append_bodies(bodies, vertices, triangles, 0, triangles.size());
  if (bodies.empty()) throw std::invalid_argument("a cell physics NIF needs at least one triangle");
  if (bodies.size() > k_max_bodies) throw std::invalid_argument("a cell physics NIF holds at most 255 bodies");
  return write_hknp_packfile(author_hknp_system(bodies));
}

}

std::vector<std::byte> build_physics_nif(std::string_view node_name, std::span<const PhysicsMeshInput> meshes) {
  const auto packfile = build_packfile(meshes);
  write_detail::Model model;
  model.banner = "Gamebryo File Format, Version 20.2.0.7";
  model.version = k_nif_version;
  model.user_version = k_nif_user_version;
  model.bs_version = k_nif_bs_version;
  model.export_strings.assign(4, std::string{});
  model.block_types = {"NiNode", "BSXFlags", "bhkNPCollisionObject", "bhkPhysicsSystem"};
  model.block_type_index = {0, 1, 2, 3};
  model.roots = {0};
  const auto root_name = write_detail::intern_string(model, std::string(node_name));
  const auto bsx_name = write_detail::intern_string(model, "BSX");
  model.blocks = {write_detail::ni_node(Transform{}, root_name, {k_bsx_block}, {}, -1),
                  write_detail::bsx_block(bsx_name, 0U), write_detail::collision_object_block(k_physics_system_block),
                  write_detail::physics_system_block(packfile)};
  for (const auto& text : model.strings) {
    model.max_string_length = std::max(model.max_string_length, static_cast<std::uint32_t>(text.size()));
  }
  auto bytes = write_detail::serialize(model);
  read_nif(bytes);
  return bytes;
}

}
