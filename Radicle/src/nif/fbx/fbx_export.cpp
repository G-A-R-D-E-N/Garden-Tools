#include "fo4/nif/fbx.hpp"

#include "fbx_geometry.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <stdexcept>
#include <tuple>
#include <unordered_map>

namespace fo4::nif {
namespace {

using fbx_detail::Affine;
using fbx_detail::Element;
using fbx_detail::Point;
using fbx_detail::Value;

constexpr std::uint32_t k_version = 7400;
constexpr double k_centimetres_per_nif_unit = 1.42875;
constexpr double k_gimbal = 1e-6;

// Fixed values the FBX SDK checks against the footer id.
constexpr std::array<std::uint8_t, 16> k_file_id{0x28, 0xb3, 0x2a, 0xeb, 0xb6, 0x24, 0xcc, 0xc2,
                                                 0xbf, 0xc8, 0xb0, 0x2a, 0xa9, 0x2b, 0xfc, 0xf1};
constexpr const char* k_file_time = "1970-01-01 10:00:00:000";

Value text(std::string value) { return Value{std::move(value)}; }
Value integer(std::int32_t value) { return Value{value}; }
Value id_value(std::int64_t value) { return Value{value}; }
Value number(double value) { return Value{value}; }

Element leaf(std::string id, Value value) { return Element{std::move(id), {std::move(value)}, {}}; }

Element branch(std::string id, std::vector<Value> props, std::vector<Element> children) {
  return Element{std::move(id), std::move(props), std::move(children)};
}

Value object_name(const std::string& name, const char* kind) {
  return text(name + std::string("\x00\x01", 2) + kind);
}

Element int_property(const char* name, std::int32_t value) {
  return Element{"P", {text(name), text("int"), text("Integer"), text(""), integer(value)}, {}};
}

Element double_property(const char* name, double value) {
  return Element{"P", {text(name), text("double"), text("Number"), text(""), number(value)}, {}};
}

Element vector_property(const char* name, const char* type, const Point& value) {
  return Element{"P", {text(name), text(type), text(""), text("A"), number(value[0]), number(value[1]), number(value[2])},
                 {}};
}

Affine affine_of(const Transform& xf) {
  Affine out;
  for (std::size_t i = 0; i < 3; ++i) {
    for (std::size_t j = 0; j < 3; ++j) out.linear[i][j] = static_cast<double>(xf.r[i * 3 + j]) * xf.s;
    out.translation[i] = xf.t[i];
  }
  return out;
}

Affine bind_of(const Bone& bone) {
  Transform xf;
  std::ranges::copy(bone.translation, xf.t);
  std::ranges::copy(bone.rotation, xf.r);
  xf.s = bone.scale;
  return affine_of(xf);
}

bool finite(const Affine& m) {
  for (std::size_t i = 0; i < 3; ++i) {
    if (!std::isfinite(m.translation[i])) return false;
    for (const double value : m.linear[i]) {
      if (!std::isfinite(value)) return false;
    }
  }
  return true;
}

// Degrees for FBX rotation order XYZ, from a row-major rotation.
Point euler_of(const float (&r)[9]) {
  const double flat = std::hypot(static_cast<double>(r[0]), static_cast<double>(r[3]));
  Point out{0.0, std::atan2(-static_cast<double>(r[6]), flat), 0.0};
  if (flat > k_gimbal) {
    out[0] = std::atan2(static_cast<double>(r[7]), static_cast<double>(r[8]));
    out[2] = std::atan2(static_cast<double>(r[3]), static_cast<double>(r[0]));
  } else {
    out[0] = std::atan2(-static_cast<double>(r[5]), static_cast<double>(r[4]));
  }
  for (double& angle : out) angle *= 180.0 / std::numbers::pi;
  return out;
}

std::vector<double> column_major(const Affine& m) {
  std::vector<double> out(16, 0.0);
  for (std::size_t i = 0; i < 3; ++i) {
    for (std::size_t j = 0; j < 3; ++j) out[j * 4 + i] = m.linear[i][j];
    out[12 + i] = m.translation[i];
  }
  out[15] = 1.0;
  return out;
}

struct Baked {
  std::vector<double> positions;
  std::vector<Point> normals;
  std::vector<std::vector<std::int32_t>> bone_vertices;
  std::vector<std::vector<double>> bone_weights;
};

class Scene {
public:
  Scene(const NifFile& nif, const FbxExportOptions& options) : nif_(nif), options_(options) {}

  FbxResult run() {
    const auto shapes = read_shapes(nif_);
    for (const auto& shape : shapes) {
      for (const auto& bone : shape.bones) {
        if (bone.block >= 0) bone_blocks_[static_cast<std::uint32_t>(bone.block)] = true;
      }
    }
    add_nodes();
    add_extra_bones();
    for (const auto& shape : shapes) add_shape(shape);
    if (models_ == 0) throw std::runtime_error("this NIF has no nodes or readable shapes to export");
    out_.bytes = fbx_detail::write_document(document(), k_version);
    return std::move(out_);
  }

private:
  std::int64_t next() { return ++last_id_; }

  void connect(std::int64_t child, std::int64_t parent) {
    connections_.push_back(Element{"C", {text("OO"), id_value(child), id_value(parent)}, {}});
  }

  void connect(std::int64_t child, std::int64_t parent, const char* property) {
    connections_.push_back(Element{"C", {text("OP"), id_value(child), id_value(parent), text(property)}, {}});
  }

  std::int64_t add_object(const char* kind, const std::string& name, const char* name_kind, const char* subclass,
                          std::vector<Element> children) {
    const auto id = next();
    objects_.push_back(
        branch(kind, {id_value(id), object_name(name, name_kind), text(subclass)}, std::move(children)));
    ++counts_[kind];
    return id;
  }

  std::int64_t add_model(const std::string& name, const char* subclass, const Point& translation, const Point& rotation,
                         double scale, std::int64_t parent) {
    std::vector<Element> properties;
    properties.push_back(vector_property("Lcl Translation", "Lcl Translation", translation));
    properties.push_back(vector_property("Lcl Rotation", "Lcl Rotation", rotation));
    properties.push_back(vector_property("Lcl Scaling", "Lcl Scaling", {scale, scale, scale}));
    properties.push_back(int_property("DefaultAttributeIndex", 0));
    properties.push_back(Element{"P", {text("InheritType"), text("enum"), text(""), text(""), integer(1)}, {}});
    const auto id = add_object("Model", name, "Model", subclass,
                               {leaf("Version", integer(232)), branch("Properties70", {}, std::move(properties)),
                                leaf("Culling", text("CullingOff"))});
    connect(id, parent);
    ++models_;
    return id;
  }

  std::int64_t add_model(const std::string& name, const char* subclass, const Transform& xf, std::int64_t parent) {
    return add_model(name, subclass, {xf.t[0], xf.t[1], xf.t[2]}, euler_of(xf.r), xf.s, parent);
  }

  void add_attribute(std::int64_t model, const std::string& name, const char* subclass, const char* flags) {
    const auto id = add_object("NodeAttribute", name, "NodeAttribute", subclass, {leaf("TypeFlags", text(flags))});
    connect(id, model);
  }

  bool top_level(std::int32_t parent) const {
    return parent < 0 || nif_.nodes()[static_cast<std::size_t>(parent)].parent < 0;
  }

  bool is_bone_node(const Node& node) const {
    return bone_blocks_.contains(node.block) ||
           std::ranges::find(options_.bone_nodes, node.name) != options_.bone_nodes.end();
  }

  void add_nodes() {
    const auto& nodes = nif_.nodes();
    node_ids_.assign(nodes.size(), 0);
    std::vector<std::size_t> pending;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
      if (nodes[i].parent < 0) pending.push_back(i);
    }
    for (std::size_t head = 0; head < pending.size() && head < nodes.size(); ++head) {
      const auto i = pending[head];
      const auto& node = nodes[i];
      const bool bone = is_bone_node(node);
      if (node.parent >= 0 || bone) {
        const std::int64_t parent_id = node.parent >= 0 ? node_ids_[static_cast<std::size_t>(node.parent)] : 0;
        const bool top = parent_id == 0;
        const Transform xf = top ? shape_to_world(nif_, node.block) : node.local;
        const std::string name = node.name.empty() ? std::string("Node") : node.name;
        node_ids_[i] = add_model(name, bone ? "LimbNode" : "Null", xf, parent_id);
        add_attribute(node_ids_[i], name, bone ? "LimbNode" : "Null", bone ? "Skeleton" : "Null");
      }
      for (const auto child : node.children) {
        const auto index = nif_.node_for_block(child);
        if (index >= 0) pending.push_back(static_cast<std::size_t>(index));
      }
    }
  }

  void add_extra_bones() {
    const auto& nodes = nif_.nodes();
    for (const auto& bone : options_.added_bones) {
      std::int64_t parent = 0;
      if (!bone.parent.empty()) {
        const auto found = std::ranges::find(nodes, bone.parent, &Node::name);
        if (found == nodes.end()) {
          out_.warnings.push_back("bone '" + bone.name + "' names a missing node and was left out");
          continue;
        }
        parent = node_ids_[static_cast<std::size_t>(found - nodes.begin())];
      }
      const auto id = add_model(bone.name, "LimbNode", {bone.position[0], bone.position[1], bone.position[2]},
                                {0.0, 0.0, bone.yaw_degrees}, bone.scale, parent);
      add_attribute(id, bone.name, "LimbNode", "Skeleton");
    }
  }

  std::int64_t bone_model(const Bone& bone, const Affine& world) {
    if (bone.block >= 0) {
      const auto index = nif_.node_for_block(static_cast<std::uint32_t>(bone.block));
      if (index >= 0 && node_ids_[static_cast<std::size_t>(index)] != 0) {
        return node_ids_[static_cast<std::size_t>(index)];
      }
    }
    const std::string name = bone.name.empty() ? std::string("Bone") : bone.name;
    const auto found = loose_bones_.find(name);
    if (found != loose_bones_.end()) return found->second;
    Affine rigid;
    fbx_detail::rigid_part(world, rigid);
    Transform xf;
    for (std::size_t i = 0; i < 3; ++i) {
      xf.t[i] = static_cast<float>(rigid.translation[i]);
      for (std::size_t j = 0; j < 3; ++j) xf.r[i * 3 + j] = static_cast<float>(rigid.linear[i][j]);
    }
    const auto id = add_model(name, "LimbNode", xf, 0);
    add_attribute(id, name, "LimbNode", "Skeleton");
    loose_bones_.emplace(name, id);
    return id;
  }

  std::vector<Affine> bone_worlds(const Shape& shape) const {
    std::vector<Affine> worlds(shape.bones.size());
    std::vector<bool> placed(shape.bones.size(), false);
    Affine skin_to_model;
    bool anchored = false;
    for (std::size_t j = 0; j < shape.bones.size(); ++j) {
      const auto& bone = shape.bones[j];
      if (bone.block < 0 || nif_.node_for_block(static_cast<std::uint32_t>(bone.block)) < 0) continue;
      worlds[j] = affine_of(shape_to_world(nif_, static_cast<std::uint32_t>(bone.block)));
      placed[j] = true;
      if (!anchored) skin_to_model = worlds[j] * bind_of(bone);
      anchored = true;
    }
    for (std::size_t j = 0; j < shape.bones.size(); ++j) {
      if (!placed[j]) worlds[j] = skin_to_model * fbx_detail::inverse(bind_of(shape.bones[j]));
    }
    return worlds;
  }

  static Baked bake(const Shape& shape, const std::vector<Affine>& worlds) {
    const std::size_t count = shape.verts.size() / 3;
    Baked out;
    out.bone_vertices.resize(shape.bones.size());
    out.bone_weights.resize(shape.bones.size());
    std::vector<Affine> skinning;
    for (std::size_t j = 0; j < worlds.size(); ++j) skinning.push_back(worlds[j] * bind_of(shape.bones[j]));
    const bool weighted = !skinning.empty() && shape.weights.size() >= count * 4 && shape.bone_indices.size() >= count * 4;
    for (std::size_t v = 0; v < count; ++v) {
      const Point source{shape.verts[v * 3], shape.verts[v * 3 + 1], shape.verts[v * 3 + 2]};
      Point normal{0.0, 0.0, 1.0};
      if (shape.normals.size() >= count * 3) {
        normal = {shape.normals[v * 3], shape.normals[v * 3 + 1], shape.normals[v * 3 + 2]};
      }
      Point position = source;
      if (!skinning.empty()) {
        position = fbx_detail::apply(skinning.front(), source);
        Point moved{};
        Point turned{};
        double total = 0.0;
        for (std::size_t k = 0; weighted && k < 4; ++k) {
          const double weight = shape.weights[v * 4 + k];
          const std::size_t j = shape.bone_indices[v * 4 + k];
          if (!(weight > 0.0) || j >= skinning.size()) continue;
          const auto point = fbx_detail::apply(skinning[j], source);
          const auto axis = fbx_detail::rotate(skinning[j], normal);
          for (std::size_t c = 0; c < 3; ++c) {
            moved[c] += weight * point[c];
            turned[c] += weight * axis[c];
          }
          total += weight;
          out.bone_vertices[j].push_back(static_cast<std::int32_t>(v));
          out.bone_weights[j].push_back(weight);
        }
        if (total > 0.0) {
          position = {moved[0] / total, moved[1] / total, moved[2] / total};
          normal = turned;
        } else {
          normal = fbx_detail::rotate(skinning.front(), normal);
        }
      }
      out.positions.insert(out.positions.end(), position.begin(), position.end());
      out.normals.push_back(fbx_detail::normalized(normal, {0.0, 0.0, 1.0}));
    }
    return out;
  }

  static bool usable(const Shape& shape) {
    const std::size_t count = shape.verts.size() / 3;
    if (count == 0 || shape.tris.empty() || shape.tris.size() % 3 != 0) return false;
    if (std::ranges::any_of(shape.tris, [count](auto index) { return static_cast<std::size_t>(index) >= count; })) {
      return false;
    }
    return std::ranges::all_of(shape.verts, [](float value) { return std::isfinite(value); });
  }

  static Element layer(const char* id, const char* mapping, const char* reference, const char* name,
                       std::vector<Element> data) {
    std::vector<Element> children{leaf("Version", integer(101)), leaf("Name", text(name)),
                                  leaf("MappingInformationType", text(mapping)),
                                  leaf("ReferenceInformationType", text(reference))};
    for (auto& element : data) children.push_back(std::move(element));
    return branch(id, {integer(0)}, std::move(children));
  }

  std::int64_t add_geometry(const Shape& shape, const std::string& name, Baked& baked) {
    const std::size_t count = shape.verts.size() / 3;
    std::vector<std::int32_t> polygons;
    std::vector<std::int32_t> corners;
    std::vector<double> normals;
    for (std::size_t c = 0; c < shape.tris.size(); ++c) {
      const auto vertex = static_cast<std::int32_t>(shape.tris[c]);
      polygons.push_back(c % 3 == 2 ? ~vertex : vertex);
      corners.push_back(vertex);
      const auto& normal = baked.normals[static_cast<std::size_t>(vertex)];
      normals.insert(normals.end(), normal.begin(), normal.end());
    }

    std::vector<Element> children;
    children.push_back(leaf("GeometryVersion", integer(124)));
    children.push_back(leaf("Vertices", Value{std::move(baked.positions)}));
    children.push_back(leaf("PolygonVertexIndex", Value{std::move(polygons)}));
    children.push_back(layer("LayerElementNormal", "ByPolygonVertex", "Direct", "",
                             {leaf("Normals", Value{std::move(normals)})}));
    std::vector<std::string> layers{"LayerElementNormal"};
    if (shape.uvs.size() >= count * 2) {
      std::vector<double> uvs;
      for (std::size_t v = 0; v < count; ++v) {
        uvs.push_back(shape.uvs[v * 2]);
        uvs.push_back(1.0 - static_cast<double>(shape.uvs[v * 2 + 1]));
      }
      children.push_back(layer("LayerElementUV", "ByPolygonVertex", "IndexToDirect", "UVMap",
                               {leaf("UV", Value{std::move(uvs)}), leaf("UVIndex", Value{corners})}));
      layers.emplace_back("LayerElementUV");
    }
    if (shape.colors.size() >= count * 4) {
      std::vector<double> colours(shape.colors.begin(),
                                  shape.colors.begin() + static_cast<std::ptrdiff_t>(count * 4));
      children.push_back(layer("LayerElementColor", "ByPolygonVertex", "IndexToDirect", "Col",
                               {leaf("Colors", Value{std::move(colours)}), leaf("ColorIndex", Value{corners})}));
      layers.emplace_back("LayerElementColor");
    }
    children.push_back(layer("LayerElementMaterial", "AllSame", "IndexToDirect", "",
                             {leaf("Materials", Value{std::vector<std::int32_t>{0}})}));
    layers.emplace_back("LayerElementMaterial");
    std::vector<Element> listed{leaf("Version", integer(100))};
    for (const auto& type : layers) {
      listed.push_back(branch("LayerElement", {}, {leaf("Type", text(type)), leaf("TypedIndex", integer(0))}));
    }
    children.push_back(branch("Layer", {integer(0)}, std::move(listed)));
    return add_object("Geometry", name, "Geometry", "Mesh", std::move(children));
  }

  std::int64_t material_for(const Shape& shape, const std::string& shape_name) {
    const std::string name = shape.material.empty() ? shape_name + "_material" : shape.material;
    const std::string diffuse = shape.textures.empty() ? std::string{} : shape.textures[0];
    const std::string normal = shape.textures.size() < 2 ? std::string{} : shape.textures[1];
    const auto key = std::make_tuple(name, diffuse, normal);
    const auto found = materials_.find(key);
    if (found != materials_.end()) return found->second;
    const auto material = add_object(
        "Material", name, "Material", "",
        {leaf("Version", integer(102)), leaf("ShadingModel", text("phong")), leaf("MultiLayer", integer(0))});
    for (const auto& [path, slot] : {std::pair{diffuse, "DiffuseColor"}, std::pair{normal, "NormalMap"}}) {
      if (path.empty()) continue;
      const auto texture = add_object("Texture", slot, "Texture", "",
                                      {leaf("Type", text("TextureVideoClip")), leaf("Version", integer(202)),
                                       leaf("FileName", text(path)), leaf("RelativeFilename", text(path))});
      connect(texture, material, slot);
    }
    materials_.emplace(key, material);
    return material;
  }

  void add_skin(const Shape& shape, std::int64_t geometry, const std::vector<Affine>& worlds, const Baked& baked) {
    const auto skin = add_object("Deformer", shape.name, "Deformer", "Skin",
                                 {leaf("Version", integer(101)), leaf("Link_DeformAcuracy", number(50.0))});
    connect(skin, geometry);
    for (std::size_t j = 0; j < shape.bones.size(); ++j) {
      std::vector<Element> children{leaf("Version", integer(100)),
                                    Element{"UserData", {text(""), text("")}, {}}};
      if (!baked.bone_vertices[j].empty()) {
        children.push_back(leaf("Indexes", Value{baked.bone_vertices[j]}));
        children.push_back(leaf("Weights", Value{baked.bone_weights[j]}));
      }
      children.push_back(leaf("Transform", Value{column_major(fbx_detail::inverse(worlds[j]))}));
      children.push_back(leaf("TransformLink", Value{column_major(worlds[j])}));
      const auto cluster = add_object("Deformer", shape.bones[j].name, "SubDeformer", "Cluster", std::move(children));
      connect(cluster, skin);
      connect(bone_model(shape.bones[j], worlds[j]), cluster);
    }
  }

  void add_shape(const Shape& shape) {
    const std::string name = shape.name.empty() ? std::string("Shape") : shape.name;
    if (!usable(shape)) {
      out_.warnings.push_back("shape '" + name + "' has no readable geometry and was left out" +
                              (shape.warning.empty() ? std::string{} : ": " + shape.warning));
      return;
    }
    if (shape.skin_lost) out_.warnings.push_back("the skin of shape '" + name + "' could not be read");

    std::vector<Affine> worlds;
    bool skinned = !shape.bones.empty();
    if (skinned) {
      worlds = bone_worlds(shape);
      skinned = std::ranges::all_of(worlds, [](const Affine& m) {
        return finite(m) && fbx_detail::determinant(m) != 0.0;
      });
      if (!skinned) {
        out_.warnings.push_back("shape '" + name + "' has a bone transform that cannot be used; exported unskinned");
        worlds.clear();
      }
    }
    Baked baked = bake(shape, worlds);

    std::int64_t model = 0;
    if (skinned) {
      model = add_model(name, "Mesh", {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, 1.0, 0);
    } else {
      const bool top = top_level(shape.parent_node);
      const Transform xf = top ? shape_to_world(nif_, shape.block) : block_transform(nif_, shape.block);
      model = add_model(name, "Mesh", xf, top ? 0 : node_ids_[static_cast<std::size_t>(shape.parent_node)]);
    }
    const auto geometry = add_geometry(shape, name, baked);
    connect(geometry, model);
    connect(material_for(shape, name), model);
    if (skinned) add_skin(shape, geometry, worlds, baked);
  }

  Element document() {
    Element root;
    std::vector<std::byte> file_id;
    for (const auto value : k_file_id) file_id.push_back(std::byte{value});
    root.children.push_back(branch("FBXHeaderExtension", {},
                                   {leaf("FBXHeaderVersion", integer(1003)),
                                    leaf("FBXVersion", integer(static_cast<std::int32_t>(k_version))),
                                    leaf("Creator", text("Radicle"))}));
    root.children.push_back(leaf("FileId", Value{fbx_detail::Raw{std::move(file_id)}}));
    root.children.push_back(leaf("CreationTime", text(k_file_time)));
    root.children.push_back(leaf("Creator", text("Radicle")));

    std::vector<Element> settings{
        int_property("UpAxis", 2),    int_property("UpAxisSign", 1),
        int_property("FrontAxis", 1), int_property("FrontAxisSign", -1),
        int_property("CoordAxis", 0), int_property("CoordAxisSign", 1),
        double_property("UnitScaleFactor", k_centimetres_per_nif_unit),
        double_property("OriginalUnitScaleFactor", k_centimetres_per_nif_unit)};
    root.children.push_back(branch(
        "GlobalSettings", {}, {leaf("Version", integer(1000)), branch("Properties70", {}, std::move(settings))}));

    const auto document_id = next();
    root.children.push_back(branch(
        "Documents", {},
        {leaf("Count", integer(1)),
         branch("Document", {id_value(document_id), text("Scene"), text("Scene")},
                {leaf("RootNode", id_value(0))})}));
    root.children.push_back(branch("References", {}, {}));

    std::int32_t total = 1;
    std::vector<Element> types{branch("ObjectType", {text("GlobalSettings")}, {leaf("Count", integer(1))})};
    for (const auto& [kind, count] : counts_) {
      total += count;
      types.push_back(branch("ObjectType", {text(kind)}, {leaf("Count", integer(count))}));
    }
    std::vector<Element> definitions{leaf("Version", integer(100)), leaf("Count", integer(total))};
    for (auto& type : types) definitions.push_back(std::move(type));
    root.children.push_back(branch("Definitions", {}, std::move(definitions)));
    root.children.push_back(branch("Objects", {}, std::move(objects_)));
    root.children.push_back(branch("Connections", {}, std::move(connections_)));
    root.children.push_back(branch("Takes", {}, {leaf("Current", text(""))}));
    return root;
  }

  const NifFile& nif_;
  const FbxExportOptions& options_;
  FbxResult out_;
  std::vector<Element> objects_;
  std::vector<Element> connections_;
  std::map<std::string, std::int32_t> counts_;
  std::map<std::tuple<std::string, std::string, std::string>, std::int64_t> materials_;
  std::unordered_map<std::uint32_t, bool> bone_blocks_;
  std::unordered_map<std::string, std::int64_t> loose_bones_;
  std::vector<std::int64_t> node_ids_;
  std::int64_t last_id_{1000000};
  std::size_t models_{0};
};

}

FbxResult export_fbx(const NifFile& nif, const FbxExportOptions& options) { return Scene(nif, options).run(); }

}
