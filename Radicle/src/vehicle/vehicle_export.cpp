#include "fo4/vehicle/vehicle_export.hpp"

#include "../nif/import/import_blocks.hpp"
#include "../nif/shape/shape_ops_internal.hpp"
#include "../nif/write/write_blocks.hpp"
#include "../nif/write/write_model.hpp"
#include "vehicle_blocks.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/nif/shape/shape_mesh.hpp"
#include "fo4/nif/structure.hpp"
#include "fo4/vehicle/vehicle_tank.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

namespace fo4::vehicle {
namespace {

namespace write = fo4::nif::write_detail;

using Bytes = std::vector<std::byte>;
using nif::NifFile;
using nif::Transform;

constexpr std::int32_t k_bsx_vehicle = 706;
constexpr std::uint32_t k_anim_static_layer = 2;
constexpr float k_placeholder_mass = 1.0f;
constexpr float k_identity_tolerance = 1e-4f;

struct Box {
  Point min{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
  Point max{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
            std::numeric_limits<float>::lowest()};
  bool filled{false};

  void add(const Point& point) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      min[axis] = std::min(min[axis], point[axis]);
      max[axis] = std::max(max[axis], point[axis]);
    }
    filled = true;
  }
  [[nodiscard]] float middle(std::size_t axis) const { return (min[axis] + max[axis]) * 0.5f; }
  [[nodiscard]] float size(std::size_t axis) const { return max[axis] - min[axis]; }
};

struct Piece {
  std::uint32_t block;
  std::int32_t target;
};

std::vector<Point> world_points(const NifFile& file, std::uint32_t block, const nif::Shape& shape) {
  const Transform world = nif::shape_to_global(file, block);
  std::vector<Point> out(shape.verts.size() / 3);
  for (std::size_t v = 0; v < out.size(); ++v) {
    for (std::size_t row = 0; row < 3; ++row) {
      float value = 0.0f;
      for (std::size_t column = 0; column < 3; ++column) {
        value += world.r[row * 3 + column] * shape.verts[v * 3 + column];
      }
      out[v][row] = world.t[row] + world.s * value;
    }
  }
  return out;
}

bool is_identity_rotation(const Transform& transform) {
  const Transform identity;
  for (std::size_t i = 0; i < 9; ++i) {
    if (std::fabs(transform.r[i] - identity.r[i]) > k_identity_tolerance) return false;
  }
  return std::fabs(transform.s - 1.0f) <= k_identity_tolerance;
}

bool is_identity(const Transform& transform) {
  return is_identity_rotation(transform) && std::fabs(transform.t[0]) <= k_identity_tolerance &&
         std::fabs(transform.t[1]) <= k_identity_tolerance && std::fabs(transform.t[2]) <= k_identity_tolerance;
}

std::int32_t node_block(const NifFile& file, const std::string& name) {
  for (const auto& node : file.nodes()) {
    if (node.name == name) return static_cast<std::int32_t>(node.block);
  }
  return -1;
}

using detail::k_plain_shape;
using detail::type_index;

std::uint32_t add_node(Bytes& bytes, std::uint32_t parent, const std::string& name, const Transform& local) {
  auto model = write::load_model(nif::read_nif(bytes));
  const auto name_index = write::intern_string(model, name);
  const auto block = static_cast<std::uint32_t>(model.blocks.size());
  model.block_type_index.push_back(type_index(model, "NiNode"));
  model.blocks.push_back(write::ni_node(local, name_index, {}, {}));
  bytes = write::serialize(model);
  bytes = nif::append_child(nif::read_nif(bytes), parent, block);
  return block;
}

void set_local(Bytes& bytes, std::uint32_t block, const Transform& local) {
  const auto file = nif::read_nif(bytes);
  const auto layout = nif::shape_detail::read_layout(file, block);
  auto model = write::load_model(file);
  float terms[13]{};
  std::memcpy(terms, local.t, sizeof(local.t));
  std::memcpy(terms + 3, local.r, sizeof(local.r));
  terms[12] = local.s;
  std::memcpy(model.blocks[block].data() + layout.transform_at, terms, sizeof(terms));
  bytes = write::serialize(model);
}

void make_plain_shape(Bytes& bytes, std::uint32_t block) {
  const auto file = nif::read_nif(bytes);
  if (file.blocks()[block].type == k_plain_shape) return;
  const auto layout = nif::shape_detail::read_layout(file, block);
  auto model = write::load_model(file);
  model.blocks[block].resize(layout.triangles_at + layout.triangle_count * 6);
  model.block_type_index[block] = type_index(model, std::string(k_plain_shape));
  bytes = write::serialize(model);
}

void check_source(const NifFile& source, const Project& project, std::span<const ShapeAssignment> assignments) {
  if (source.roots().size() != 1 || source.node_for_block(source.roots().front()) < 0) {
    throw std::invalid_argument("the model needs one root node");
  }
  const auto& root = source.nodes()[static_cast<std::size_t>(source.node_for_block(source.roots().front()))];
  if (!is_identity(root.local)) throw std::invalid_argument("the root node must have no transform; turn the model first");
  if (root.name.empty()) throw std::invalid_argument("the root node needs a name");
  std::set<std::uint32_t> seen;
  for (const auto& assignment : assignments) {
    if (assignment.shape >= source.blocks().size() ||
        !nif::is_shape_block_type(source.blocks()[assignment.shape].type)) {
      throw std::invalid_argument("block " + std::to_string(assignment.shape) + " is not a shape");
    }
    if (!seen.insert(assignment.shape).second) {
      throw std::invalid_argument("shape " + std::to_string(assignment.shape) + " is assigned twice");
    }
    const auto shape = nif::read_shape(source, assignment.shape);
    if (shape.skin_ref >= 0) throw std::invalid_argument("skinned shapes cannot be cut into vehicle parts");
    if (assignment.triangles.size() != shape.tris.size() / 3) {
      throw std::invalid_argument("shape " + std::to_string(assignment.shape) + " has " +
                                  std::to_string(shape.tris.size() / 3) + " triangles, not " +
                                  std::to_string(assignment.triangles.size()));
    }
    for (const auto target : assignment.triangles) {
      if (target < k_deleted_triangle || target >= static_cast<std::int32_t>(project.parts.size())) {
        throw std::invalid_argument("a triangle names part " + std::to_string(target));
      }
    }
  }
}

void fit_part(Part& part, const Box& box) {
  part.box_min = box.min;
  part.box_max = box.max;
  if (!part.pivot) {
    Point pivot{box.middle(0), box.middle(1), box.middle(2)};
    if (part.kind == PartKind::turret) pivot[2] = box.min[2];
    if (part.kind == PartKind::gun) pivot[1] = box.min[1];
    part.pivot = pivot;
  }
  if (part.kind == PartKind::wheel) {
    if (!part.radius) part.radius = std::max(box.size(1), box.size(2)) * 0.5f;
    if (!part.width) part.width = box.size(0);
  }
  if (part.kind == PartKind::gun && !part.muzzle) part.muzzle = Point{box.middle(0), box.max[1], box.middle(2)};
}

std::vector<Box> measure(const NifFile& source, std::span<const ShapeAssignment> assignments, std::size_t parts,
                         Box& whole) {
  std::vector<Box> boxes(parts);
  std::map<std::uint32_t, const ShapeAssignment*> assigned;
  for (const auto& assignment : assignments) assigned[assignment.shape] = &assignment;
  for (std::uint32_t block = 0; block < source.blocks().size(); ++block) {
    if (!nif::is_shape_block_type(source.blocks()[block].type)) continue;
    const auto shape = nif::read_shape(source, block);
    const auto points = world_points(source, block, shape);
    const auto found = assigned.find(block);
    if (shape.hidden && found == assigned.end()) continue;
    for (std::size_t tri = 0; tri < shape.tris.size() / 3; ++tri) {
      const std::int32_t target = found == assigned.end() ? k_body_triangle : found->second->triangles[tri];
      if (target == k_deleted_triangle) continue;
      for (std::size_t corner = 0; corner < 3; ++corner) {
        const auto& point = points.at(shape.tris[tri * 3 + corner]);
        whole.add(point);
        if (target >= 0) boxes[static_cast<std::size_t>(target)].add(point);
      }
    }
  }
  return boxes;
}

void add_hidden_wheels(Project& project, const Box& whole) {
  const bool boat = project.type == VehicleType::boat;
  if (project.opened || (!boat && project.type != VehicleType::helicopter) || !whole.filled) return;
  const bool wheeled = std::any_of(project.parts.begin(), project.parts.end(), [](const Part& part) {
    return part.kind == PartKind::wheel || part.kind == PartKind::hidden_wheel;
  });
  if (wheeled) return;
  const std::string prefix = boat ? "BoatWheel" : "SkidWheel";
  for (const char* corner : {"FL", "FR", "RL", "RR"}) {
    Part wheel;
    wheel.name = prefix + corner;
    wheel.kind = PartKind::hidden_wheel;
    wheel.pivot = Point{corner[1] == 'L' ? whole.min[0] : whole.max[0], corner[0] == 'F' ? whole.max[1] : whole.min[1],
                        whole.min[2]};
    project.parts.push_back(std::move(wheel));
  }
}

std::vector<Piece> split_shapes(Bytes& bytes, std::span<const ShapeAssignment> assignments) {
  std::vector<Piece> pieces;
  for (const auto& assignment : assignments) {
    std::map<std::int32_t, std::vector<std::uint32_t>> groups;
    for (std::size_t tri = 0; tri < assignment.triangles.size(); ++tri) {
      groups[assignment.triangles[tri]].push_back(static_cast<std::uint32_t>(tri));
    }
    if (groups.empty() || (groups.size() == 1 && groups.begin()->first == k_body_triangle)) continue;
    make_plain_shape(bytes, assignment.shape);
    std::vector<std::int32_t> targets;
    nif::SeparateRequest request;
    request.block = assignment.shape;
    if (const auto body = groups.find(k_body_triangle); body != groups.end()) {
      targets.push_back(k_body_triangle);
      request.groups.push_back(body->second);
    }
    for (const auto& [target, tris] : groups) {
      if (target == k_body_triangle) continue;
      targets.push_back(target);
      request.groups.push_back(tris);
    }
    if (targets.size() == 1) {
      pieces.push_back({assignment.shape, targets.front()});
      continue;
    }
    nif::SeparateReport report;
    bytes = nif::separate_shape(nif::read_nif(bytes), request, &report);
    for (std::size_t g = 0; g < targets.size(); ++g) pieces.push_back({report.blocks.at(g), targets[g]});
  }
  return pieces;
}

void move_shape(Bytes& bytes, std::uint32_t shape, std::uint32_t node, const Point& node_at) {
  const auto file = nif::read_nif(bytes);
  Transform local = nif::shape_to_global(file, shape);
  for (std::size_t axis = 0; axis < 3; ++axis) local.t[axis] -= node_at[axis];
  bytes = nif::reparent_block(file, shape, node);
  set_local(bytes, shape, local);
}

struct Cloud {
  std::vector<nif::HknpVec3> points;
  std::vector<nif::HknpTriangle> triangles;
};

std::vector<Cloud> collision_clouds(const NifFile& file, const std::vector<std::uint32_t>& shapes) {
  std::vector<Cloud> clouds;
  for (const auto block : shapes) {
    const auto shape = nif::read_shape(file, block);
    Cloud cloud;
    for (const auto& point : world_points(file, block, shape)) {
      cloud.points.push_back({point[0] / nif::k_hknp_game_units_per_metre, point[1] / nif::k_hknp_game_units_per_metre,
                              point[2] / nif::k_hknp_game_units_per_metre});
    }
    for (std::size_t t = 0; t + 2 < shape.tris.size(); t += 3) {
      cloud.triangles.push_back({shape.tris[t], shape.tris[t + 1], shape.tris[t + 2]});
    }
    if (!cloud.triangles.empty()) clouds.push_back(std::move(cloud));
  }
  return clouds;
}

std::vector<std::byte> chassis_packfile(const std::vector<Cloud>& clouds, float mass,
                                        std::vector<std::string>& warnings) {
  const auto material = nif::import_detail::k_box_material_crc;
  nif::HknpSystemBody body;
  Cloud all;
  std::vector<nif::HknpCompoundChild> children;
  for (const auto& cloud : clouds) {
    try {
      nif::HknpCompoundChild child;
      child.shape = nif::make_hknp_hull(cloud.points, cloud.triangles, material);
      children.push_back(std::move(child));
    } catch (const std::exception& error) {
      warnings.push_back(std::string("a shape was left out of the collision: ") + error.what());
      continue;
    }
    const auto first = static_cast<std::uint32_t>(all.points.size());
    all.points.insert(all.points.end(), cloud.points.begin(), cloud.points.end());
    for (const auto& triangle : cloud.triangles) {
      all.triangles.push_back({triangle[0] + first, triangle[1] + first, triangle[2] + first});
    }
  }
  if (children.empty()) return {};
  auto whole = nif::make_hknp_hull(all.points, all.triangles, material, &body.inertia_orientation);
  if (children.size() == 1) {
    body.shape = std::move(whole);
  } else {
    body.mass_properties = whole.mass_properties;
    body.children = std::move(children);
  }
  body.packed_filter = k_anim_static_layer;
  body.mass = mass;
  return nif::write_hknp_packfile(nif::author_hknp_system({body}));
}

float chassis_mass(const Json& entry) {
  const auto physics = entry.find("physics");
  if (physics == entry.end() || !physics->is_object()) return k_placeholder_mass;
  const auto chassis = physics->find("chassis");
  if (chassis == physics->end() || !chassis->is_object()) return k_placeholder_mass;
  const auto mass = chassis->find("mass");
  if (mass == chassis->end() || !mass->is_number() || mass->get<float>() <= 0.0f) return k_placeholder_mass;
  return mass->get<float>();
}

bool has_collision(const NifFile& file, std::uint32_t node) {
  for (std::uint32_t block = 0; block < file.blocks().size(); ++block) {
    if (file.blocks()[block].type != "bhkNPCollisionObject") continue;
    if (nif::read_collision_object(file, block).target == static_cast<std::int32_t>(node)) return true;
  }
  return false;
}

void set_vehicle_flags(Bytes& bytes) {
  bytes = nif::set_havok_flag(nif::read_nif(bytes), true);
  auto model = write::load_model(nif::read_nif(bytes));
  for (std::size_t block = 0; block < model.blocks.size(); ++block) {
    if (model.block_types[model.block_type_index[block]] != "BSXFlags") continue;
    write::write_int(model.blocks[block], 4, k_bsx_vehicle);
  }
  bytes = write::serialize(model);
}

void remove_shapes(Bytes& bytes, std::vector<std::uint32_t> blocks) {
  while (!blocks.empty()) {
    const auto block = blocks.back();
    blocks.pop_back();
    auto removal = nif::remove_block(nif::read_nif(bytes), block);
    for (auto& other : blocks) {
      const auto found = std::find(removal.kept.begin(), removal.kept.end(), other);
      if (found == removal.kept.end()) throw std::runtime_error("internal error: a deleted shape went missing");
      other = static_cast<std::uint32_t>(found - removal.kept.begin());
    }
    bytes = std::move(removal.bytes);
  }
}

std::string numbered(const std::string& name, int index) {
  char digits[16]{};
  std::snprintf(digits, sizeof(digits), "%02d", index);
  return name + digits;
}

}

VehicleModel export_vehicle_nif(const NifFile& source, const Project& requested,
                                std::span<const ShapeAssignment> assignments) {
  VehicleModel out;
  out.project = requested;
  Project& project = out.project;
  name_parts(project);
  check_source(source, project, assignments);

  Box whole;
  const auto marked = project.parts.size();
  const auto boxes = measure(source, assignments, marked, whole);
  std::vector<bool> create(marked, false);
  for (std::size_t i = 0; i < marked; ++i) {
    Part& part = project.parts[i];
    const bool present = node_block(source, part.name) >= 0;
    if (boxes[i].filled) {
      if (present) throw std::invalid_argument("the model already has a node named " + part.name);
      fit_part(part, boxes[i]);
      create[i] = true;
    } else if (!present) {
      if (part.kind != PartKind::lean && part.kind != PartKind::hidden_wheel) {
        throw std::invalid_argument("part " + part.name + " takes no triangles");
      }
      create[i] = true;
    }
  }
  add_hidden_wheels(project, whole);
  TankLayout tank;
  if (project.type == VehicleType::tank) {
    tank = tank_layout(project, out.warnings);
    for (const auto& hidden : tank.physics_wheels) {
      const bool listed = std::any_of(project.parts.begin(), project.parts.end(),
                                      [&](const Part& part) { return part.name == hidden.name; });
      if (!listed) project.parts.push_back(hidden);
    }
  }
  for (std::size_t i = marked; i < project.parts.size(); ++i) {
    create.push_back(node_block(source, project.parts[i].name) < 0);
  }

  Bytes bytes = source.bytes();
  const auto root = source.roots().front();
  auto pieces = split_shapes(bytes, assignments);

  std::map<std::string, std::pair<std::uint32_t, Point>> nodes;
  std::uint32_t base = root;
  for (std::size_t i = 0; i < project.parts.size(); ++i) {
    const Part& part = project.parts[i];
    if (part.kind != PartKind::lean) continue;
    if (create[i]) {
      const auto children = nif::read_nif(bytes).children(root);
      base = add_node(bytes, root, part.name, {});
      for (const auto child : children) bytes = nif::reparent_block(nif::read_nif(bytes), child, base);
      out.nodes.push_back(part.name);
      create[i] = false;
    } else {
      base = static_cast<std::uint32_t>(node_block(nif::read_nif(bytes), part.name));
    }
    nodes[part.name] = {base, Point{}};
  }

  const auto chain_of = [&](const std::string& name) -> const Chain* {
    for (const auto& chain : tank.chains) {
      if (chain.node == name) return &chain;
    }
    return nullptr;
  };
  const auto place_under = [&](const Part& part) -> std::pair<std::uint32_t, Point> {
    if (part.parent.empty()) return {base, Point{}};
    if (const auto found = nodes.find(part.parent); found != nodes.end()) return found->second;
    const auto file = nif::read_nif(bytes);
    const auto block = node_block(file, part.parent);
    if (block < 0) throw std::invalid_argument(part.name + " hangs under a node that is not there: " + part.parent);
    const auto world = nif::shape_to_global(file, static_cast<std::uint32_t>(block));
    if (!is_identity_rotation(world)) throw std::invalid_argument(part.parent + " is rotated, so parts cannot hang under it");
    return {static_cast<std::uint32_t>(block), Point{world.t[0], world.t[1], world.t[2]}};
  };

  std::vector<bool> waiting = create;
  for (std::size_t i = 0; i < project.parts.size(); ++i) {
    if (chain_of(project.parts[i].name) != nullptr) waiting[i] = false;
  }
  for (bool progressed = true; progressed;) {
    progressed = false;
    for (std::size_t i = 0; i < project.parts.size(); ++i) {
      if (!waiting[i]) continue;
      const Part& part = project.parts[i];
      const bool parent_waits = std::any_of(project.parts.begin(), project.parts.end(), [&](const Part& other) {
        return other.name == part.parent && waiting[static_cast<std::size_t>(&other - project.parts.data())];
      });
      if (parent_waits) continue;
      const auto [parent, parent_at] = place_under(part);
      const Point at = part.pivot.value_or(Point{});
      Transform local;
      for (std::size_t axis = 0; axis < 3; ++axis) local.t[axis] = at[axis] - parent_at[axis];
      nodes[part.name] = {add_node(bytes, parent, part.name, local), at};
      out.nodes.push_back(part.name);
      waiting[i] = false;
      progressed = true;
    }
  }
  if (std::find(waiting.begin(), waiting.end(), true) != waiting.end()) {
    throw std::invalid_argument("the parts' parents form a loop");
  }

  for (std::size_t i = 0; i < project.parts.size(); ++i) {
    const Part& part = project.parts[i];
    if (part.kind != PartKind::gun || !create[i] || !part.muzzle) continue;
    const auto& gun = nodes.at(part.name);
    Transform local;
    for (std::size_t axis = 0; axis < 3; ++axis) local.t[axis] = (*part.muzzle)[axis] - gun.second[axis];
    add_node(bytes, gun.first, std::string(k_muzzle_node), local);
  }

  std::vector<std::uint32_t> first_links;
  for (const auto& chain : tank.chains) {
    for (int k = 0; k < chain.count; ++k) {
      const auto& pose = chain.links[static_cast<std::size_t>(k)];
      Transform local;
      for (std::size_t axis = 0; axis < 3; ++axis) local.t[axis] = pose.position[axis];
      const float c = std::cos(pose.angle);
      const float s = std::sin(pose.angle);
      local.r[4] = c;
      local.r[5] = -s;
      local.r[7] = s;
      local.r[8] = c;
      const auto node = add_node(bytes, base, numbered(chain.node, k), local);
      if (k == 0) nodes[chain.node] = {node, Point{}};
    }
  }

  std::vector<std::uint32_t> deleted;
  for (const auto& piece : pieces) {
    if (piece.target == k_body_triangle) continue;
    if (piece.target == k_deleted_triangle) {
      deleted.push_back(piece.block);
      continue;
    }
    const Part& part = project.parts[static_cast<std::size_t>(piece.target)];
    const Chain* chain = chain_of(part.name);
    const auto& node = nodes.at(part.name);
    move_shape(bytes, piece.block, node.first, chain != nullptr ? *part.pivot : node.second);
    if (chain == nullptr) continue;
    for (int k = 1; k < chain->count; ++k) {
      bytes = nif::duplicate_block(nif::read_nif(bytes), piece.block);
      const auto file = nif::read_nif(bytes);
      const auto copy = static_cast<std::uint32_t>(file.blocks().size() - 1);
      bytes = nif::append_child(file, static_cast<std::uint32_t>(node_block(file, numbered(chain->node, k))), copy);
    }
  }
  for (const auto& chain : tank.chains) {
    for (int k = 0; k < chain.count; ++k) out.nodes.push_back(numbered(chain.node, k));
  }

  const auto file = nif::read_nif(bytes);
  std::vector<std::byte> packfile;
  if (!(project.opened && has_collision(file, root))) {
    std::vector<std::uint32_t> chosen = project.collision_shapes;
    if (chosen.empty()) {
      for (std::uint32_t block = 0; block < source.blocks().size(); ++block) {
        if (nif::is_shape_block_type(source.blocks()[block].type)) chosen.push_back(block);
      }
    }
    std::vector<std::uint32_t> body;
    for (const auto block : chosen) {
      if (block >= source.blocks().size() || !nif::is_shape_block_type(source.blocks()[block].type)) {
        throw std::invalid_argument("collision names block " + std::to_string(block) + ", which is not a shape");
      }
      const bool gone = std::any_of(pieces.begin(), pieces.end(), [block](const Piece& piece) {
        return piece.block == block && piece.target != k_body_triangle;
      });
      if (!gone && !nif::read_shape(source, block).hidden) body.push_back(block);
    }
    packfile = chassis_packfile(collision_clouds(file, body), chassis_mass(project.entry), out.warnings);
    if (packfile.empty()) out.warnings.push_back("no body shape could be made into collision");
  }

  for (std::uint32_t block = 0; block < file.blocks().size(); ++block) {
    if (!nif::is_shape_block_type(file.blocks()[block].type)) continue;
    const auto shape = nif::read_shape(file, block);
    if (shape.shader_ref < 0 ||
        file.blocks()[static_cast<std::size_t>(shape.shader_ref)].type != "BSLightingShaderProperty") {
      out.warnings.push_back(shape.name + ": the shape has no lighting shader");
    }
  }

  std::sort(deleted.begin(), deleted.end());
  remove_shapes(bytes, deleted);
  if (!packfile.empty()) {
    const auto live = nif::read_nif(bytes);
    const auto& node = live.nodes()[static_cast<std::size_t>(live.node_for_block(live.roots().front()))];
    bytes = nif::set_node_collision(live, node.name, packfile, 0U);
  }
  set_vehicle_flags(bytes);
  out.bytes = std::move(bytes);
  return out;
}

nif::FbxResult export_vehicle_fbx(const NifFile& source, const Project& project,
                                  std::span<const ShapeAssignment> assignments) {
  auto model = export_vehicle_nif(source, project, assignments);
  nif::FbxExportOptions options;
  options.bone_nodes = model.nodes;
  for (const auto& part : model.project.parts) options.bone_nodes.push_back(part.name);
  for (const auto& point : model.project.mod_points) {
    options.added_bones.push_back({point.name, point.node, point.at, point.yaw_degrees, point.scale});
  }
  auto out = nif::export_fbx(nif::read_nif(model.bytes), options);
  out.warnings.insert(out.warnings.begin(), model.warnings.begin(), model.warnings.end());
  return out;
}

}
