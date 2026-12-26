#include "import_gltf_scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace fo4::nif::import_detail {
namespace {

using gltf_detail::Document;
using gltf_detail::element;
using gltf_detail::Frame;
using gltf_detail::Matrix;
using gltf_detail::multiply;
using gltf_detail::node_matrix;

constexpr std::size_t k_none = static_cast<std::size_t>(-1);
constexpr std::size_t k_max_node_depth = 256;
constexpr std::size_t k_max_import_primitives = 4096;
constexpr std::size_t k_max_import_vertices = 4u * 1024u * 1024u;
constexpr std::size_t k_max_import_indices = 8u * 1024u * 1024u;
constexpr double k_frame_tolerance = 1e-5;
constexpr double k_metres_per_unit = 0.0142875;
constexpr Matrix k_nif_units_root{k_metres_per_unit, 0.0, 0.0, 0.0, 0.0, 0.0, -k_metres_per_unit, 0.0,
                                  0.0, k_metres_per_unit, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0};
constexpr Matrix k_identity{1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0};

bool is_nif_units_root(const Matrix& m) {
  for (std::size_t i = 0; i < 16; ++i) {
    if (std::fabs(m[i] - k_nif_units_root[i]) > k_frame_tolerance) return false;
  }
  return true;
}

Matrix matrix_from_transform(const Transform& xf) {
  Matrix m{};
  for (std::size_t col = 0; col < 3; ++col) {
    for (std::size_t row = 0; row < 3; ++row) {
      m[col * 4 + row] = static_cast<double>(xf.s) * static_cast<double>(xf.r[row * 3 + col]);
    }
  }
  m[12] = xf.t[0];
  m[13] = xf.t[1];
  m[14] = xf.t[2];
  m[15] = 1.0;
  return m;
}

std::vector<std::size_t> children_of(const nlohmann::json& node, std::size_t count) {
  std::vector<std::size_t> children;
  for (const auto& child : node.value("children", nlohmann::json::array())) {
    const auto index = child.get<std::size_t>();
    if (index >= count) throw std::runtime_error("glTF node lists child " + std::to_string(index) + " that does not exist");
    children.push_back(index);
  }
  return children;
}

struct ImportGeometryBudget {
  std::size_t primitives = 0;
  std::size_t vertices = 0;
  std::size_t indices = 0;
};

std::size_t require_unsigned(const nlohmann::json& value, const std::string& shape_name, const char* what) {
  if (!value.is_number_unsigned()) {
    throw std::runtime_error("glTF shape '" + shape_name + "' has non-integer " + what);
  }
  return value.get<std::size_t>();
}

void reserve_primitive_budget(const Document& doc, const nlohmann::json& primitive, const std::string& shape_name,
                              ImportGeometryBudget& budget) {
  if (budget.primitives >= k_max_import_primitives) {
    throw std::runtime_error("glTF exceeds the maximum primitive count (" + std::to_string(k_max_import_primitives) + ")");
  }
  ++budget.primitives;
  if (!primitive.is_object() || !primitive.contains("attributes") || !primitive.at("attributes").is_object()) return;
  const auto& attributes = primitive.at("attributes");
  if (!attributes.contains("POSITION")) return;
  const auto& pos_accessor = element(doc.json, "accessors", require_unsigned(attributes.at("POSITION"), shape_name, "POSITION accessor index"));
  if (!pos_accessor.is_object() || !pos_accessor.contains("count")) return;
  const auto pos_count = require_unsigned(pos_accessor.at("count"), shape_name, "POSITION accessor count");

  std::size_t idx_count = pos_count;
  if (primitive.contains("indices")) {
    const auto& idx_accessor = element(doc.json, "accessors", require_unsigned(primitive.at("indices"), shape_name, "indices accessor index"));
    if (idx_accessor.is_object() && idx_accessor.contains("count")) {
      idx_count = require_unsigned(idx_accessor.at("count"), shape_name, "indices accessor count");
    }
  }
  const std::size_t retained_vertices = attributes.contains("NORMAL") ? pos_count : std::max(pos_count, idx_count);
  if (idx_count > k_max_import_indices - budget.indices) {
    throw std::runtime_error("glTF shape '" + shape_name + "' exceeds the cumulative triangle index budget (" +
                             std::to_string(k_max_import_indices) + ")");
  }
  if (retained_vertices > k_max_import_vertices - budget.vertices) {
    throw std::runtime_error("glTF shape '" + shape_name + "' exceeds the cumulative vertex budget (" +
                             std::to_string(k_max_import_vertices) + ")");
  }
  budget.indices += idx_count;
  budget.vertices += retained_vertices;
}

class Walk {
public:
  Walk(const Document& doc, const ImportOptions& options, const BoneNames* bones, const NifFile* skeleton,
       Frame frame, std::vector<bool> joints)
      : doc_(doc), options_(options), bones_(bones), frame_(frame), joints_(std::move(joints)),
        seen_(doc.json.at("nodes").size(), false) {
    constexpr float inf = std::numeric_limits<float>::infinity();
    scene_.bounds = {Vec3{inf, inf, inf}, Vec3{-inf, -inf, -inf}};
    if (skeleton != nullptr && bones_ != nullptr) {
      for (const auto& node : skeleton->nodes()) {
        const auto found = bones_->find(node.name);
        if (found != bones_->end() && found->second == 1) {
          bone_world_.emplace(node.name, matrix_from_transform(shape_to_world(*skeleton, node.block)));
        }
      }
    }
  }

  GltfScene run(const std::vector<std::size_t>& roots, std::size_t frame_node);

private:
  void visit(std::size_t index, std::int32_t emitted_parent, const Matrix& parent_world, std::size_t depth = 1);
  void add_primitives(const nlohmann::json& node, std::size_t self, const Matrix& world);

  const Document& doc_;
  const ImportOptions& options_;
  const BoneNames* bones_;
  std::unordered_map<std::string, Matrix> bone_world_;
  Frame frame_;
  std::vector<bool> joints_;
  std::vector<bool> seen_;
  ImportGeometryBudget budget_;
  GltfScene scene_;
};

GltfScene Walk::run(const std::vector<std::size_t>& roots, std::size_t frame_node) {
  for (const auto root : roots) {
    if (root == frame_node) {
      const auto& json = element(doc_.json, "nodes", root);
      if (json.contains("mesh")) {
        throw std::runtime_error("glTF NIF-units root node '" + json.value("name", std::string{}) +
                                 "' carries a mesh, which the importer does not place");
      }
      for (const auto child : children_of(json, seen_.size())) visit(child, -1, k_identity);
    } else {
      visit(root, -1, k_identity);
    }
  }
  const auto primitive_count = std::accumulate(scene_.nodes.begin(), scene_.nodes.end(), std::size_t{0},
                                               [](std::size_t total, const GltfNode& node) {
                                                 return total + node.primitives.size();
                                               });
  if (primitive_count == 0) throw std::runtime_error("glTF has no triangle meshes to import");
  return std::move(scene_);
}

void Walk::visit(std::size_t index, std::int32_t emitted_parent, const Matrix& parent_world, std::size_t depth) {
  if (depth > k_max_node_depth) {
    throw std::runtime_error("glTF node hierarchy is deeper than " + std::to_string(k_max_node_depth) + " levels");
  }
  if (seen_[index]) {
    throw std::runtime_error("glTF node " + std::to_string(index) + " has more than one parent or sits in a cycle");
  }
  seen_[index] = true;
  const auto& json = element(doc_.json, "nodes", index);
  const auto name = json.value("name", std::string{});
  const auto local = node_matrix(json);
  const auto world = multiply(parent_world, local);
  if (joints_[index]) {
    if (json.contains("mesh")) {
      throw std::runtime_error("glTF node '" + name + "' is a joint and also holds a mesh; move the mesh to its own node");
    }
    for (const auto child : children_of(json, seen_.size())) visit(child, -1, world, depth + 1);
    return;
  }

  GltfNode node;
  node.name = name;
  node.parent = emitted_parent;
  node.local = frame_.transform(emitted_parent >= 0 ? local : world, "node '" + name + "'");
  const auto self = scene_.nodes.size();
  scene_.nodes.push_back(std::move(node));
  if (json.contains("mesh")) add_primitives(json, self, world);
  for (const auto child : children_of(json, seen_.size())) visit(child, static_cast<std::int32_t>(self), world, depth + 1);
}

void Walk::add_primitives(const nlohmann::json& node, std::size_t self, const Matrix& world) {
  const auto node_name = node.value("name", std::string{});
  const auto& mesh = element(doc_.json, "meshes", node.at("mesh").get<std::size_t>());
  const auto mesh_name = mesh.value("name", std::string{});
  std::optional<std::size_t> skin;
  if (node.contains("skin")) skin = node.at("skin").get<std::size_t>();
  const auto& primitives = mesh.at("primitives");
  for (std::size_t p = 0; p < primitives.size(); ++p) {
    std::string shape = mesh_name.empty() ? node_name : mesh_name;
    if (p > 0) shape += "_" + std::to_string(p);
    reserve_primitive_budget(doc_, primitives.at(p), shape, budget_);
    auto primitive = decode_primitive(doc_, primitives.at(p), shape, skin, frame_, bones_, options_);
    const bool skinned = !primitive.bone_names.empty();
    const auto placement = frame_.conjugate(world);
    std::vector<Matrix> skin_to_model;
    if (skinned) {
      skin_to_model.reserve(primitive.bone_names.size());
      for (std::size_t j = 0; j < primitive.bone_names.size(); ++j) {
        const auto found = bone_world_.find(primitive.bone_names[j]);
        const Matrix world_m = found != bone_world_.end() ? found->second : k_identity;
        skin_to_model.push_back(multiply(world_m, matrix_from_transform(primitive.bone_binds[j])));
      }
    }
    auto model_point = [&](const Vec3& vertex, std::size_t index, const std::vector<Influence>& bones,
                           const std::vector<Vec4>& weights) -> Vec3 {
      if (!skinned) return gltf_detail::apply(placement, vertex);
      Vec3 blended{0.0f, 0.0f, 0.0f};
      float total = 0.0f;
      if (index < bones.size() && index < weights.size()) {
        const auto& influences = bones[index];
        const auto& w = weights[index];
        for (std::size_t k = 0; k < 4; ++k) {
          if (w[k] <= 0.0f || influences[k] >= skin_to_model.size()) continue;
          const Vec3 moved = gltf_detail::apply(skin_to_model[influences[k]], vertex);
          for (std::size_t c = 0; c < 3; ++c) blended[c] += w[k] * moved[c];
          total += w[k];
        }
      }
      if (total > 0.0f) return blended;
      return skin_to_model.empty() ? vertex : gltf_detail::apply(skin_to_model.front(), vertex);
    };
    const bool collect_collision_mesh = options_.hull_collision || options_.mesh_collision;
    const bool separate_collision = collect_collision_mesh && !primitive.collision_positions.empty();
    const auto collision_base = static_cast<std::uint32_t>(scene_.collision_positions.size());
    for (std::size_t v = 0; v < primitive.mesh.positions.size(); ++v) {
      const Vec3 corner = model_point(primitive.mesh.positions[v], v, primitive.mesh.bones, primitive.mesh.weights);
      for (std::size_t k = 0; k < 3; ++k) {
        scene_.bounds[0][k] = std::min(scene_.bounds[0][k], corner[k]);
        scene_.bounds[1][k] = std::max(scene_.bounds[1][k], corner[k]);
      }
      if (collect_collision_mesh && !separate_collision) scene_.collision_positions.push_back(corner);
    }
    if (collect_collision_mesh) {
      if (separate_collision) {
        for (std::size_t v = 0; v < primitive.collision_positions.size(); ++v) {
          scene_.collision_positions.push_back(
              model_point(primitive.collision_positions[v], v, primitive.collision_bones, primitive.collision_weights));
        }
      }
      const auto& tris = separate_collision ? primitive.collision_tris : primitive.mesh.tris;
      for (const auto index : tris) {
        scene_.collision_tris.push_back(collision_base + index);
      }
    }
    scene_.skinned = scene_.skinned || skinned;
    scene_.nodes[self].primitives.push_back(std::move(primitive));
  }
}

std::vector<std::size_t> collect_scene_roots(const Document& doc, const nlohmann::json& nodes) {
  const std::size_t count = nodes.size();
  std::vector<std::size_t> parent(count, k_none);
  for (std::size_t i = 0; i < count; ++i) {
    for (const auto child : children_of(nodes.at(i), count)) {
      if (parent[child] != k_none) {
        throw std::runtime_error("glTF node " + std::to_string(child) + " has more than one parent");
      }
      parent[child] = i;
    }
  }

  std::vector<std::size_t> roots;
  if (doc.json.contains("scenes") && !doc.json.at("scenes").empty()) {
    const auto scene = doc.json.value("scene", std::size_t{0});
    for (const auto& root : element(doc.json, "scenes", scene).value("nodes", nlohmann::json::array())) {
      roots.push_back(root.get<std::size_t>());
    }
  } else {
    for (std::size_t i = 0; i < count; ++i) {
      if (parent[i] == k_none) roots.push_back(i);
    }
  }
  for (const auto root : roots) {
    if (root >= count) throw std::runtime_error("glTF scene lists node " + std::to_string(root) + " that does not exist");
  }
  return roots;
}

std::size_t find_nif_units_root(const nlohmann::json& nodes, const std::vector<std::size_t>& roots) {
  std::size_t frame_node = k_none;
  for (const auto root : roots) {
    if (is_nif_units_root(node_matrix(nodes.at(root)))) {
      frame_node = root;
      break;
    }
  }
  if (frame_node != k_none) {
    for (const auto root : roots) {
      if (root == frame_node) continue;
      throw std::runtime_error(
          "glTF scene mixes an exporter NIF-units root with other scene roots; "
          "group meshes under the exporter root or import without the mixed layout");
    }
  }
  return frame_node;
}

std::vector<bool> collect_skin_joints(const Document& doc, std::size_t count) {
  std::vector<bool> joints(count, false);
  if (!doc.json.contains("skins")) return joints;
  for (const auto& skin : doc.json.at("skins")) {
    for (const auto& joint : skin.at("joints")) {
      const auto index = joint.get<std::size_t>();
      if (index >= count) throw std::runtime_error("glTF skin lists joint " + std::to_string(index) + " that does not exist");
      joints[index] = true;
    }
  }
  return joints;
}

}

GltfScene read_scene(const Document& doc, const ImportOptions& options, const BoneNames* bones,
                     const NifFile* skeleton) {
  if (!doc.json.contains("nodes") || doc.json.at("nodes").empty()) throw std::runtime_error("glTF has no nodes");
  const auto& nodes = doc.json.at("nodes");
  const auto roots = collect_scene_roots(doc, nodes);
  const auto frame_node = find_nif_units_root(nodes, roots);
  auto joints = collect_skin_joints(doc, nodes.size());
  Walk walk(doc, options, bones, skeleton, Frame{frame_node != k_none}, std::move(joints));
  return walk.run(roots, frame_node);
}

}
