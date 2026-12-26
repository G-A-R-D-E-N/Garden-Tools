#include "fo4/nif/fbx.hpp"

#include "../import/import_gltf_scene.hpp"
#include "../import/import_blocks.hpp"
#include "fbx_geometry.hpp"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace fo4::nif {
namespace {

using fbx_detail::Affine;
using fbx_detail::Element;
using fbx_detail::Point;
using fbx_detail::Polygons;
using import_detail::GltfPrimitive;
using import_detail::Vec3;

constexpr double k_metres_per_nif_unit = 0.0142875;
constexpr double k_metres_per_fbx_unit = 0.01;
constexpr std::size_t k_max_node_depth = 256;
constexpr std::size_t k_max_models = 16384;
constexpr std::size_t k_max_primitives = 4096;
constexpr std::size_t k_max_vertices = 4u * 1024u * 1024u;
constexpr std::size_t k_max_indices = 8u * 1024u * 1024u;
constexpr std::size_t k_max_shape_vertices = 65535;
constexpr std::size_t k_max_joints = 256;

std::string lowered(std::string text) {
  std::ranges::transform(text, text.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return text;
}

std::optional<double> number_of(const fbx_detail::Value& value) {
  if (const auto* held = std::get_if<double>(&value)) return *held;
  if (const auto* held = std::get_if<float>(&value)) return *held;
  if (const auto* held = std::get_if<std::int32_t>(&value)) return *held;
  if (const auto* held = std::get_if<std::int64_t>(&value)) return static_cast<double>(*held);
  if (const auto* held = std::get_if<std::int16_t>(&value)) return *held;
  if (const auto* held = std::get_if<bool>(&value)) return *held ? 1.0 : 0.0;
  return std::nullopt;
}

std::optional<std::int64_t> id_of(const Element& element, std::size_t prop) {
  if (element.props.size() <= prop) return std::nullopt;
  if (const auto* held = std::get_if<std::int64_t>(&element.props[prop])) return *held;
  if (const auto* held = std::get_if<std::int32_t>(&element.props[prop])) return *held;
  return std::nullopt;
}

std::string string_at(const Element& element, std::size_t prop) {
  if (element.props.size() <= prop) return {};
  const auto* text = std::get_if<std::string>(&element.props[prop]);
  return text == nullptr ? std::string{} : *text;
}

struct Properties {
  const Element* own{nullptr};
  const Element* defaults{nullptr};

  const Element* find(std::string_view name) const {
    for (const auto* list : {own, defaults}) {
      if (list == nullptr) continue;
      for (const auto& entry : list->children) {
        if (entry.id == "P" && string_at(entry, 0) == name) return &entry;
      }
    }
    return nullptr;
  }

  double number(std::string_view name, double fallback) const {
    const auto* entry = find(name);
    if (entry == nullptr || entry->props.size() < 5) return fallback;
    const auto value = number_of(entry->props[4]);
    return value && std::isfinite(*value) ? *value : fallback;
  }

  int integer(std::string_view name, int fallback) const {
    const double value = number(name, fallback);
    return value >= -1000.0 && value <= 1000.0 ? static_cast<int>(value) : fallback;
  }

  Point vector(std::string_view name, const Point& fallback) const {
    const auto* entry = find(name);
    if (entry == nullptr || entry->props.size() < 7) return fallback;
    Point out{};
    for (std::size_t k = 0; k < 3; ++k) {
      const auto value = number_of(entry->props[4 + k]);
      if (!value || !std::isfinite(*value)) return fallback;
      out[k] = *value;
    }
    return out;
  }
};

struct Object {
  const Element* element{nullptr};
  std::string name;
  std::string subclass;
};

struct Link {
  std::int64_t object{0};
  std::string property;
};

class Graph {
public:
  explicit Graph(const fbx_detail::Document& document) : root_(document.root) {
    const auto* objects = root_.child("Objects");
    if (objects == nullptr) throw std::runtime_error("FBX file has no objects");
    for (const auto& element : objects->children) {
      const auto id = id_of(element, 0);
      if (!id) continue;
      Object made;
      made.element = &element;
      made.name = string_at(element, 1);
      made.name = made.name.substr(0, made.name.find(std::string("\x00\x01", 2)));
      made.subclass = string_at(element, 2);
      if (objects_.emplace(*id, std::move(made)).second) order_.push_back(*id);
    }
    if (const auto* connections = root_.child("Connections")) {
      for (const auto& connection : connections->children) {
        const auto source = id_of(connection, 1);
        const auto target = id_of(connection, 2);
        if (connection.id != "C" || !source || !target || !objects_.contains(*source)) continue;
        sources_[*target].push_back({*source, string_at(connection, 3)});
        targets_[*source].push_back(*target);
      }
    }
  }

  const std::vector<std::int64_t>& order() const { return order_; }
  const Object& object(std::int64_t id) const { return objects_.at(id); }

  bool is(std::int64_t id, std::string_view kind) const {
    const auto found = objects_.find(id);
    return found != objects_.end() && found->second.element->id == kind;
  }

  const std::vector<Link>& sources(std::int64_t id) const {
    static const std::vector<Link> none;
    const auto found = sources_.find(id);
    return found == sources_.end() ? none : found->second;
  }

  std::vector<std::int64_t> sources(std::int64_t id, std::string_view kind, std::string_view subclass = {}) const {
    std::vector<std::int64_t> out;
    for (const auto& link : sources(id)) {
      if (is(link.object, kind) && (subclass.empty() || object(link.object).subclass == subclass)) {
        out.push_back(link.object);
      }
    }
    return out;
  }

  std::optional<std::int64_t> parent_model(std::int64_t id) const {
    const auto found = targets_.find(id);
    if (found == targets_.end()) return std::nullopt;
    for (const auto target : found->second) {
      if (is(target, "Model")) return target;
    }
    return std::nullopt;
  }

  bool has(std::string_view kind, std::string_view subclass = {}) const {
    return std::ranges::any_of(objects_, [&](const auto& entry) {
      return entry.second.element->id == kind && (subclass.empty() || entry.second.subclass == subclass);
    });
  }

  Properties properties(std::int64_t id) const {
    const auto& element = *object(id).element;
    Properties out;
    out.own = element.child("Properties70");
    out.defaults = template_of(element.id);
    return out;
  }

  Properties settings() const {
    Properties out;
    if (const auto* global = root_.child("GlobalSettings")) out.own = global->child("Properties70");
    return out;
  }

private:
  const Element* template_of(std::string_view kind) const {
    const auto* definitions = root_.child("Definitions");
    if (definitions == nullptr) return nullptr;
    for (const auto& type : definitions->children) {
      if (type.id != "ObjectType" || string_at(type, 0) != kind) continue;
      const auto* found = type.child("PropertyTemplate");
      return found == nullptr ? nullptr : found->child("Properties70");
    }
    return nullptr;
  }

  const Element& root_;
  std::unordered_map<std::int64_t, Object> objects_;
  std::vector<std::int64_t> order_;
  std::unordered_map<std::int64_t, std::vector<Link>> sources_;
  std::unordered_map<std::int64_t, std::vector<std::int64_t>> targets_;
};

struct Transforms {
  Affine local;
  Affine geometric;
  int inherit_type{0};
};

Transforms model_transforms(const Properties& p) {
  const Point zero{0.0, 0.0, 0.0};
  const Point one{1.0, 1.0, 1.0};
  const bool active = p.number("RotationActive", 0.0) != 0.0;
  const int order = active ? p.integer("RotationOrder", 0) : 0;
  const auto pre = active ? p.vector("PreRotation", zero) : zero;
  const auto post = active ? p.vector("PostRotation", zero) : zero;
  const auto rotation_pivot = p.vector("RotationPivot", zero);
  const auto scaling_pivot = p.vector("ScalingPivot", zero);
  const auto back = [](const Point& v) { return Point{-v[0], -v[1], -v[2]}; };
  Transforms out;
  out.local = fbx_detail::translation_by(p.vector("Lcl Translation", zero)) *
              fbx_detail::translation_by(p.vector("RotationOffset", zero)) *
              fbx_detail::translation_by(rotation_pivot) * fbx_detail::rotation_by(pre, 0) *
              fbx_detail::rotation_by(p.vector("Lcl Rotation", zero), order) *
              fbx_detail::transposed_linear(fbx_detail::rotation_by(post, 0)) *
              fbx_detail::translation_by(back(rotation_pivot)) *
              fbx_detail::translation_by(p.vector("ScalingOffset", zero)) *
              fbx_detail::translation_by(scaling_pivot) * fbx_detail::scale_by(p.vector("Lcl Scaling", one)) *
              fbx_detail::translation_by(back(scaling_pivot));
  out.geometric = fbx_detail::translation_by(p.vector("GeometricTranslation", zero)) *
                  fbx_detail::rotation_by(p.vector("GeometricRotation", zero), 0) *
                  fbx_detail::scale_by(p.vector("GeometricScaling", one));
  out.inherit_type = p.integer("InheritType", 0);
  return out;
}

Affine axis_matrix(const Graph& graph, FbxUpAxis choice, std::vector<std::string>& warnings) {
  struct Axis {
    int index;
    int sign;
  };
  Axis up{1, 1};
  Axis front{2, 1};
  Axis coord{0, 1};
  if (choice == FbxUpAxis::z) {
    up = {2, 1};
    front = {1, -1};
  } else if (choice == FbxUpAxis::file) {
    const auto settings = graph.settings();
    if (settings.find("UpAxis") == nullptr) warnings.push_back("the file has no axis settings; read as Y up");
    const auto read = [&](const char* name, const char* sign, const Axis& fallback) {
      return Axis{settings.integer(name, fallback.index), settings.integer(sign, fallback.sign)};
    };
    up = read("UpAxis", "UpAxisSign", up);
    front = read("FrontAxis", "FrontAxisSign", front);
    coord = read("CoordAxis", "CoordAxisSign", coord);
  }
  const std::array<Axis, 3> rows{Axis{coord.index, coord.sign}, Axis{front.index, -front.sign},
                                 Axis{up.index, up.sign}};
  Affine out;
  for (std::size_t i = 0; i < 3; ++i) {
    if (rows[i].index < 0 || rows[i].index > 2 || (rows[i].sign != 1 && rows[i].sign != -1)) {
      throw std::runtime_error("FBX axis settings are not valid");
    }
    out.linear[i] = {0.0, 0.0, 0.0};
    out.linear[i][static_cast<std::size_t>(rows[i].index)] = rows[i].sign;
  }
  if (fbx_detail::determinant(out) != 1.0) {
    throw std::runtime_error("FBX axis settings do not describe a right-handed set of axes");
  }
  return out;
}

struct Skin {
  std::vector<std::string> bones;
  std::vector<std::vector<std::pair<double, std::uint16_t>>> weights;
  std::optional<Affine> mesh_world;
};

std::optional<Skin> read_skin(const Graph& graph, std::int64_t geometry, std::size_t points, const std::string& mesh) {
  const auto skins = graph.sources(geometry, "Deformer", "Skin");
  if (skins.empty()) return std::nullopt;
  Skin out;
  out.weights.resize(points);
  std::set<std::string> seen;
  for (const auto cluster : graph.sources(skins.front(), "Deformer", "Cluster")) {
    const auto& element = *graph.object(cluster).element;
    const auto indices = fbx_detail::integers_of(element.child("Indexes"));
    const auto weights = fbx_detail::doubles_of(element.child("Weights"));
    const auto transform = fbx_detail::doubles_of(element.child("Transform"));
    const auto link = fbx_detail::doubles_of(element.child("TransformLink"));
    if (!out.mesh_world && transform.size() == 16 && link.size() == 16) {
      out.mesh_world = fbx_detail::from_column_major(link) * fbx_detail::from_column_major(transform);
    }
    if (indices.size() != weights.size()) {
      throw std::runtime_error("FBX mesh '" + mesh + "' has a skin cluster whose indices and weights differ in number");
    }
    if (std::ranges::none_of(weights, [](double w) { return w > 0.0; })) continue;
    const auto bones = graph.sources(cluster, "Model");
    const std::string bone = bones.empty() ? std::string{} : graph.object(bones.front()).name;
    if (bone.empty()) throw std::runtime_error("FBX mesh '" + mesh + "' is skinned to a bone with no name");
    if (!seen.insert(bone).second) {
      throw std::runtime_error("FBX mesh '" + mesh + "' is skinned to two bones named '" + bone + "'");
    }
    if (out.bones.size() == k_max_joints) {
      throw std::runtime_error("FBX mesh '" + mesh + "' is skinned to more than 256 bones");
    }
    const auto joint = static_cast<std::uint16_t>(out.bones.size());
    out.bones.push_back(bone);
    for (std::size_t i = 0; i < indices.size(); ++i) {
      if (indices[i] < 0 || static_cast<std::uint64_t>(indices[i]) >= points || !std::isfinite(weights[i])) {
        throw std::runtime_error("FBX mesh '" + mesh + "' has a skin weight for a vertex it does not have");
      }
      if (weights[i] > 0.0) out.weights[static_cast<std::size_t>(indices[i])].emplace_back(weights[i], joint);
    }
  }
  if (out.bones.empty()) return std::nullopt;
  return out;
}

struct Placed {
  std::int64_t id{0};
  std::int32_t parent{-1};
  Affine world;
  Affine geometry_world;
};

struct Part {
  std::int64_t geometry{0};
  Polygons polygons;
  std::optional<Skin> skin;
  std::string name;
};

std::optional<std::string> texture_path(const Graph& graph, std::int64_t material, std::string_view slot,
                                        std::vector<std::string>& warnings) {
  for (const auto& link : graph.sources(material)) {
    if (!graph.is(link.object, "Texture") || (link.property != slot && !(slot == "NormalMap" && link.property == "Bump"))) {
      continue;
    }
    const auto& element = *graph.object(link.object).element;
    std::string refused;
    std::string reason;
    for (const char* field : {"FileName", "RelativeFilename"}) {
      const auto value = fbx_detail::text_of(element.child(field));
      if (value.empty()) continue;
      refused = value;
      if (!lowered(value).ends_with(".dds")) continue;
      try {
        return import_detail::recorded_path(value, "textures", "texture");
      } catch (const std::runtime_error& error) {
        reason = error.what();
      }
    }
    if (!refused.empty()) {
      warnings.push_back("texture '" + refused + "' is not a .dds under a textures folder; the chosen texture is used" +
                         (reason.empty() ? std::string() : " (" + reason + ")"));
    }
  }
  return std::nullopt;
}

import_detail::GltfMaterial material_of(const Graph& graph, std::optional<std::int64_t> material,
                                        const ImportOptions& options, std::vector<std::string>& warnings) {
  import_detail::GltfMaterial out{options.tex_diffuse, options.tex_normal, options.material};
  if (!material) return out;
  const auto& name = graph.object(*material).name;
  if (lowered(name).ends_with(".bgsm")) out.bgsm = import_detail::data_path(name, "materials", "material BGSM");
  if (auto found = texture_path(graph, *material, "DiffuseColor", warnings)) out.diffuse = *found;
  if (auto found = texture_path(graph, *material, "NormalMap", warnings)) out.normal = *found;
  return out;
}

std::string suffix_of(const std::string& material, std::uint32_t index) {
  std::string out = material;
  if (lowered(out).ends_with(".bgsm")) {
    out.resize(out.size() - 5);
    out = out.substr(out.find_last_of("\\/") + 1);
  }
  return out.empty() ? std::to_string(index) : out;
}

struct Budget {
  std::size_t primitives{0};
  std::size_t vertices{0};
  std::size_t indices{0};
  std::size_t points{0};
};

Vec3 narrow(const Point& p, const std::string& name) {
  Vec3 out{};
  for (std::size_t k = 0; k < 3; ++k) {
    out[k] = static_cast<float>(p[k]);
    if (!std::isfinite(out[k])) throw std::runtime_error("FBX mesh '" + name + "' has coordinates too large for a NIF");
  }
  return out;
}

class Builder {
public:
  Builder(const Graph& graph, const FbxImportOptions& options, const NifFile* skeleton,
          std::vector<std::string>& warnings)
      : graph_(graph), options_(options), skeleton_(skeleton), warnings_(warnings) {
    constexpr float inf = std::numeric_limits<float>::infinity();
    scene_.bounds = {Vec3{inf, inf, inf}, Vec3{-inf, -inf, -inf}};
    if (skeleton_ != nullptr) {
      for (const auto& node : skeleton_->nodes()) bones_[node.name].push_back(node.block);
    }
  }

  import_detail::GltfScene run() {
    place_models();
    read_parts();
    convert();
    emit();
    if (budget_.primitives == 0) throw std::runtime_error("FBX has no meshes to import");
    return std::move(scene_);
  }

private:
  void visit(std::int64_t id, std::int32_t parent, const Affine& parent_world, std::size_t depth) {
    if (depth > k_max_node_depth) {
      throw std::runtime_error("FBX node hierarchy is deeper than " + std::to_string(k_max_node_depth) + " levels");
    }
    if (!visited_.insert(id).second) return;
    if (placed_.size() >= k_max_models) throw std::runtime_error("FBX has more nodes than the import budget");
    const auto transforms = model_transforms(graph_.properties(id));
    Affine world = parent_world * transforms.local;
    if (parent >= 0 && transforms.inherit_type == 2) {
      Affine parent_rigid;
      if (!fbx_detail::rigid_part(parent_world, parent_rigid)) {
        throw std::runtime_error("FBX node uses InheritType 2 under a singular parent transform");
      }
      const Point translation = world.translation;
      parent_rigid.translation = {0.0, 0.0, 0.0};
      Affine local_linear = transforms.local;
      local_linear.translation = {0.0, 0.0, 0.0};
      world = parent_rigid * local_linear;
      world.translation = translation;
    }
    const auto self = static_cast<std::int32_t>(placed_.size());
    placed_.push_back({id, parent, world, world * transforms.geometric});
    for (const auto child : graph_.sources(id, "Model")) visit(child, self, world, depth + 1);
  }

  void place_models() {
    for (const auto id : graph_.order()) {
      if (graph_.is(id, "Model") && !graph_.parent_model(id)) visit(id, -1, Affine{}, 1);
    }
  }

  void read_parts() {
    parts_.resize(placed_.size());
    std::size_t skipped = 0;
    for (std::size_t n = 0; n < placed_.size(); ++n) {
      for (const auto geometry : graph_.sources(placed_[n].id, "Geometry", "Mesh")) {
        if (++meshes_ > k_max_primitives) throw std::runtime_error("FBX has more meshes than the import budget");
        const auto& object = graph_.object(geometry);
        Part part;
        part.geometry = geometry;
        part.name = !object.name.empty() ? object.name : graph_.object(placed_[n].id).name;
        part.polygons = fbx_detail::read_polygons(*object.element, part.name);
        part.skin = read_skin(graph_, geometry, part.polygons.points.size(), part.name);
        skipped += part.polygons.skipped;
        skinned_ = skinned_ || part.skin.has_value();
        budget_.indices += part.polygons.corners.size();
        budget_.points += part.polygons.points.size();
        if (budget_.indices > k_max_indices || budget_.points > k_max_vertices) {
          throw std::runtime_error("FBX meshes exceed the import budget");
        }
        parts_[n].push_back(std::move(part));
      }
    }
    if (skipped != 0) warnings_.push_back(std::to_string(skipped) + " points or lines were left out");
  }

  void convert() {
    const double unit = graph_.settings().number("UnitScaleFactor", 1.0);
    if (!(unit > 0.0)) throw std::runtime_error("FBX unit scale is not a positive number");
    const double scale = unit * k_metres_per_fbx_unit / k_metres_per_nif_unit;
    if (skinned_ && (options_.yaw_degrees != 0.0f || options_.drop_to_ground)) {
      throw std::runtime_error("a skinned mesh stays where its skeleton is; turn off the turn and drop to ground");
    }
    convert_ = fbx_detail::rotation_by({0.0, 0.0, options_.yaw_degrees}, 0) *
               fbx_detail::scale_by({scale, scale, scale}) * axis_matrix(graph_, options_.up_axis, warnings_);
    if (!options_.drop_to_ground) return;
    double lowest = std::numeric_limits<double>::infinity();
    for (std::size_t n = 0; n < placed_.size(); ++n) {
      for (const auto& part : parts_[n]) {
        const Affine full = convert_ * placed_[n].geometry_world;
        for (const auto corner : part.polygons.corners) {
          lowest = std::min(lowest, fbx_detail::apply(full, part.polygons.points[corner])[2]);
        }
      }
    }
    if (std::isfinite(lowest)) convert_ = fbx_detail::translation_by({0.0, 0.0, -lowest}) * convert_;
  }

  bool keeps(std::size_t n) const {
    const auto& object = graph_.object(placed_[n].id);
    if (object.subclass == "Camera" || object.subclass == "Light" || object.subclass == "CameraSwitcher") {
      return !parts_[n].empty();
    }
    // A skinned mesh takes its bones from the skeleton NIF, so the FBX copies of them are not emitted.
    return !(skinned_ && parts_[n].empty() && (object.subclass == "LimbNode" || bones_.contains(object.name)));
  }

  Transform local_transform(const Affine& parent, const Affine& node, const std::string& name) const {
    const Affine local = fbx_detail::inverse(parent) * node;
    Transform out;
    for (std::size_t i = 0; i < 3; ++i) {
      out.t[i] = static_cast<float>(local.translation[i]);
      if (!std::isfinite(out.t[i])) throw std::runtime_error("FBX node '" + name + "' is too far from the origin");
      for (std::size_t j = 0; j < 3; ++j) out.r[i * 3 + j] = static_cast<float>(local.linear[i][j]);
    }
    return out;
  }

  void emit() {
    std::vector<std::int32_t> emitted(placed_.size(), -1);
    std::vector<Affine> frames;
    for (std::size_t n = 0; n < placed_.size(); ++n) {
      const auto& placed = placed_[n];
      const std::int32_t parent = placed.parent < 0 ? -1 : emitted[static_cast<std::size_t>(placed.parent)];
      if (!keeps(n)) {
        emitted[n] = parent;
        continue;
      }
      const auto& object = graph_.object(placed.id);
      const std::string name = object.name.empty() ? std::string("Node") : object.name;
      const bool holds_skin =
          std::ranges::any_of(parts_[n], [](const Part& part) { return part.skin.has_value(); });
      Affine frame;
      if (!holds_skin && !fbx_detail::rigid_part(convert_ * placed.world, frame)) {
        warnings_.push_back("node '" + name + "' is scaled flat; its rotation was dropped");
      }
      const Affine above = parent < 0 ? Affine{} : frames[static_cast<std::size_t>(parent)];
      import_detail::GltfNode node;
      node.name = name;
      node.parent = parent;
      node.local = local_transform(above, frame, name);
      emitted[n] = static_cast<std::int32_t>(scene_.nodes.size());
      scene_.nodes.push_back(std::move(node));
      frames.push_back(frame);
      for (const auto& part : parts_[n]) add_shapes(placed, part, frame);
    }
  }

  std::vector<Transform> binds_for(const Skin& skin, const std::string& mesh) const {
    if (skeleton_ == nullptr) {
      throw std::runtime_error("FBX mesh '" + mesh + "' is skinned to '" + skin.bones.front() +
                               "', but no skeleton NIF was chosen to bind it to");
    }
    std::vector<Transform> binds;
    for (const auto& name : skin.bones) {
      const auto found = bones_.find(name);
      if (found == bones_.end()) {
        throw std::runtime_error("FBX mesh '" + mesh + "' is skinned to bone '" + name +
                                 "', which is not a bone in the chosen skeleton");
      }
      if (found->second.size() > 1) {
        throw std::runtime_error("FBX mesh '" + mesh + "' is skinned to bone '" + name +
                                 "', which names more than one skeleton bone");
      }
      const Transform bone = shape_to_world(*skeleton_, found->second.front());
      if (!(bone.s > 0.0f)) throw std::runtime_error("skeleton bone '" + name + "' has no usable scale");
      Transform bind;
      bind.s = 1.0f / bone.s;
      for (std::size_t i = 0; i < 3; ++i) {
        float moved = 0.0f;
        for (std::size_t j = 0; j < 3; ++j) {
          bind.r[i * 3 + j] = bone.r[j * 3 + i];
          moved += bone.r[j * 3 + i] * bone.t[j];
        }
        bind.t[i] = -moved / bone.s;
      }
      binds.push_back(bind);
    }
    return binds;
  }

  void add_shapes(const Placed& placed, const Part& part, const Affine& frame) {
    const auto& polygons = part.polygons;
    const bool skinned = part.skin.has_value();
    Affine geometry_world = placed.geometry_world;
    if (skinned && part.skin->mesh_world) {
      const Affine geometric = fbx_detail::inverse(placed.world) * placed.geometry_world;
      geometry_world = *part.skin->mesh_world * geometric;
    }
    const Affine full = convert_ * geometry_world;
    const bool mirrored = fbx_detail::determinant(full) < 0.0;
    const Affine normal_matrix = fbx_detail::determinant(full) == 0.0
                                     ? full
                                     : fbx_detail::transposed_linear(fbx_detail::inverse(full));
    const Affine into_node = fbx_detail::inverse(frame);
    const Affine turn = fbx_detail::transposed_linear(frame);

    const auto materials = graph_.sources(placed.id, "Material");
    std::map<std::uint32_t, std::vector<std::size_t>> groups;
    for (std::size_t p = 0; p < polygons.size(); ++p) {
      std::uint32_t material = polygons.materials[p];
      if (material >= materials.size()) material = 0;
      groups[material].push_back(p);
    }

    std::vector<Transform> binds;
    if (skinned) binds = binds_for(*part.skin, part.name);
    std::size_t unweighted = 0;

    for (const auto& [index, list] : groups) {
      std::optional<std::int64_t> material;
      if (index < materials.size()) material = materials[index];
      GltfPrimitive primitive;
      primitive.material = material_of(graph_, material, options_.nif, warnings_);
      auto& mesh = primitive.mesh;
      mesh.name = part.name;
      if (groups.size() > 1) {
        mesh.name += "_" + suffix_of(material ? graph_.object(*material).name : std::string{}, index);
      }

      std::map<std::array<std::uint32_t, 10>, std::uint32_t> welded;
      const auto vertex_of = [&](std::uint32_t corner) {
        const std::uint32_t point = polygons.corners[corner];
        const Point normal = fbx_detail::normalized(
            fbx_detail::rotate(normal_matrix, polygons.normals[corner]), {0.0, 0.0, 1.0});
        const Vec3 local_normal =
            narrow(fbx_detail::normalized(fbx_detail::rotate(turn, normal), {0.0, 0.0, 1.0}), part.name);
        std::array<std::uint32_t, 10> key{point,
                                          std::bit_cast<std::uint32_t>(local_normal[0]),
                                          std::bit_cast<std::uint32_t>(local_normal[1]),
                                          std::bit_cast<std::uint32_t>(local_normal[2]),
                                          std::bit_cast<std::uint32_t>(polygons.uvs[corner][0]),
                                          std::bit_cast<std::uint32_t>(polygons.uvs[corner][1]),
                                          0,
                                          0,
                                          0,
                                          0};
        if (!polygons.colours.empty()) {
          for (std::size_t k = 0; k < 4; ++k) key[6 + k] = std::bit_cast<std::uint32_t>(polygons.colours[corner][k]);
        }
        const auto [found, fresh] = welded.try_emplace(key, static_cast<std::uint32_t>(mesh.positions.size()));
        if (!fresh) return found->second;
        if (mesh.positions.size() == k_max_shape_vertices) {
          throw std::runtime_error("FBX mesh '" + mesh.name +
                                   "' has more than 65535 vertices; split it in the modelling tool");
        }
        const Point world = fbx_detail::apply(full, polygons.points[point]);
        const Vec3 model = narrow(world, part.name);
        for (std::size_t k = 0; k < 3; ++k) {
          scene_.bounds[0][k] = std::min(scene_.bounds[0][k], model[k]);
          scene_.bounds[1][k] = std::max(scene_.bounds[1][k], model[k]);
        }
        mesh.positions.push_back(narrow(fbx_detail::apply(into_node, world), part.name));
        mesh.normals.push_back(local_normal);
        mesh.uvs.push_back(polygons.uvs[corner]);
        if (!polygons.colours.empty()) mesh.colours.push_back(polygons.colours[corner]);
        if (skinned) add_weights(*part.skin, point, mesh, unweighted);
        return found->second;
      };

      for (const auto polygon : list) {
        for (auto triangle : fbx_detail::triangulate(polygons, polygon)) {
          if (mirrored) std::swap(triangle[1], triangle[2]);
          for (const auto corner : triangle) mesh.tris.push_back(vertex_of(corner));
        }
      }
      if (mesh.tris.empty()) continue;

      if (++budget_.primitives > k_max_primitives) throw std::runtime_error("FBX has more shapes than the import budget");
      budget_.vertices += mesh.positions.size();
      if (budget_.vertices > k_max_vertices) throw std::runtime_error("FBX meshes exceed the import budget");
      import_detail::add_tangent_frame(mesh);
      for (const auto* axes : {&mesh.tangents, &mesh.bitangents}) {
        for (const auto& axis : *axes) {
          if (!std::isfinite(axis[0] + axis[1] + axis[2])) {
            throw std::runtime_error("FBX mesh '" + mesh.name + "' is too large to build a tangent frame");
          }
        }
      }
      if (skinned) {
        primitive.bone_names = part.skin->bones;
        primitive.bone_binds = binds;
      }
      if (options_.nif.hull_collision || options_.nif.mesh_collision) {
        const auto base = static_cast<std::uint32_t>(scene_.collision_positions.size());
        for (const auto& position : mesh.positions) {
          const auto world = fbx_detail::apply(frame, {position[0], position[1], position[2]});
          scene_.collision_positions.push_back(narrow(world, part.name));
        }
        for (const auto corner : mesh.tris) scene_.collision_tris.push_back(base + corner);
      }
      scene_.skinned = scene_.skinned || skinned;
      scene_.nodes.back().primitives.push_back(std::move(primitive));
    }
    if (unweighted != 0) {
      warnings_.push_back(std::to_string(unweighted) + " vertices of '" + part.name + "' have no bone weight");
    }
  }

  static void add_weights(const Skin& skin, std::uint32_t point, import_detail::Mesh& mesh, std::size_t& unweighted) {
    auto influences = skin.weights[point];
    std::ranges::stable_sort(influences, [](const auto& a, const auto& b) { return a.first > b.first; });
    influences.resize(std::min<std::size_t>(influences.size(), 4));
    double total = 0.0;
    for (const auto& influence : influences) total += influence.first;
    import_detail::Influence bones{};
    import_detail::Vec4 weights{0.0f, 0.0f, 0.0f, 0.0f};
    for (std::size_t k = 0; k < influences.size() && total > 0.0; ++k) {
      bones[k] = static_cast<std::uint8_t>(influences[k].second);
      weights[k] = static_cast<float>(influences[k].first / total);
    }
    if (!(total > 0.0)) ++unweighted;
    mesh.bones.push_back(bones);
    mesh.weights.push_back(weights);
  }

  const Graph& graph_;
  const FbxImportOptions& options_;
  const NifFile* skeleton_;
  std::vector<std::string>& warnings_;
  std::unordered_map<std::string, std::vector<std::uint32_t>> bones_;
  std::unordered_set<std::int64_t> visited_;
  std::vector<Placed> placed_;
  std::vector<std::vector<Part>> parts_;
  Affine convert_;
  bool skinned_{false};
  std::size_t meshes_{0};
  Budget budget_;
  import_detail::GltfScene scene_;
};

}

FbxResult import_fbx(std::span<const std::byte> fbx, const FbxImportOptions& options) {
  import_detail::validate_import_collision(options.nif);
  if (!std::isfinite(options.yaw_degrees)) throw std::invalid_argument("the turn angle is not a finite number");
  const auto document = fbx_detail::parse_document(fbx);
  const Graph graph(document);
  std::optional<NifFile> skeleton;
  if (!options.nif.skeleton.empty()) skeleton.emplace(read_nif(options.nif.skeleton));
  FbxResult out;
  if (graph.has("AnimationStack")) out.warnings.emplace_back("the file's animation is not imported");
  if (graph.has("Deformer", "BlendShape")) out.warnings.emplace_back("blend shapes are not imported");
  Builder builder(graph, options, skeleton ? &*skeleton : nullptr, out.warnings);
  const auto scene = builder.run();
  out.bytes = import_detail::build_gltf_nif(scene, skeleton ? &*skeleton : nullptr, options.nif);
  std::set<std::string> said;
  std::erase_if(out.warnings, [&](const std::string& text) { return !said.insert(text).second; });
  return out;
}

}
