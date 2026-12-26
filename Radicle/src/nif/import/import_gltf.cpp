#include "import_gltf_scene.hpp"
#include "import_blocks.hpp"
#include <stdexcept>
#include "fo4/nif/shader.hpp"
#include "fo4/core/constants.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/vertex_desc.hpp"
#include "../nif_internal.hpp"

// --- import_gltf_build.cpp ---
namespace fo4::nif::import_detail {
namespace {

using write_detail::Bytes;
using write_detail::Model;

struct PrimitiveBlocks {
  std::size_t shape{0};
  std::size_t shader{0};
  std::size_t texture_set{0};
  std::size_t instance{0};
  std::size_t data{0};
};

std::int32_t as_block(std::size_t block) { return static_cast<std::int32_t>(block); }

}

std::vector<std::byte> build_gltf_nif(const GltfScene& scene, const NifFile* skeleton, const ImportOptions& options) {
  const bool has_collision = options.box_collision || options.hull_collision || options.mesh_collision;
  const std::size_t node_count = scene.nodes.size();
  const bool copy_skeleton = skeleton != nullptr && scene.skinned;
  const std::size_t copy_base = 1 + node_count;
  const std::size_t copy_count = copy_skeleton ? skeleton->nodes().size() : 0;
  std::size_t next = copy_base + copy_count;

  std::vector<std::vector<PrimitiveBlocks>> plans(node_count);
  for (std::size_t n = 0; n < node_count; ++n) {
    for (const auto& primitive : scene.nodes[n].primitives) {
      PrimitiveBlocks planned;
      planned.shape = next++;
      planned.shader = next++;
      planned.texture_set = next++;
      if (!primitive.bone_names.empty()) {
        planned.instance = next++;
        planned.data = next++;
      }
      plans[n].push_back(planned);
    }
  }
  const std::size_t bsx = next++;
  std::size_t collision = 0;
  std::size_t physics = 0;
  if (has_collision) {
    collision = next++;
    physics = next++;
  }
  const std::size_t total = next;

  Model model;
  model.banner = "Gamebryo File Format, Version 20.2.0.7";
  model.version = k_nif_version;
  model.user_version = k_nif_user_version;
  model.bs_version = k_nif_bs_version;
  model.export_strings.assign(4, std::string{});
  model.roots = {0};

  std::vector<Bytes> blocks(total);
  std::vector<std::string_view> types(total);
  std::vector<std::int32_t> root_children;
  std::vector<std::vector<std::int32_t>> child_nodes(node_count);
  for (std::size_t t = 0; t < node_count; ++t) {
    const auto parent = scene.nodes[t].parent;
    if (parent < 0) {
      root_children.push_back(as_block(1 + t));
    } else {
      child_nodes[static_cast<std::size_t>(parent)].push_back(as_block(1 + t));
    }
  }

  std::unordered_map<std::string, std::size_t> bone_block;
  std::int32_t skeleton_root = 0;
  if (copy_skeleton) {
    for (std::size_t k = 0; k < copy_count; ++k) {
      const auto& node = skeleton->nodes()[k];
      bone_block.emplace(node.name, copy_base + k);
      std::vector<std::int32_t> children;
      for (const auto child : node.children) {
        const auto index = skeleton->node_for_block(child);
        if (index >= 0) children.push_back(as_block(copy_base + static_cast<std::size_t>(index)));
      }
      blocks[copy_base + k] = ni_node(node.local, write_detail::intern_string(model, node.name), {}, children);
      types[copy_base + k] = "NiNode";
      if (node.parent < 0) root_children.push_back(as_block(copy_base + k));
    }
    if (!skeleton->roots().empty()) {
      const auto root = skeleton->node_for_block(skeleton->roots().front());
      if (root >= 0) skeleton_root = as_block(copy_base + static_cast<std::size_t>(root));
    }
  }

  for (std::size_t n = 0; n < node_count; ++n) {
    const auto& node = scene.nodes[n];
    std::vector<std::int32_t> children = child_nodes[n];
    for (const auto& planned : plans[n]) children.push_back(as_block(planned.shape));
    blocks[1 + n] = ni_node(node.local, write_detail::intern_string(model, node.name), {}, children);
    types[1 + n] = "NiNode";
  }

  for (std::size_t n = 0; n < node_count; ++n) {
    for (std::size_t i = 0; i < scene.nodes[n].primitives.size(); ++i) {
      const auto& primitive = scene.nodes[n].primitives[i];
      const auto& planned = plans[n][i];
      const bool skinned = !primitive.bone_names.empty();
      blocks[planned.shape] =
          shape_block(primitive.mesh, write_detail::intern_string(model, primitive.mesh.name),
                      skinned ? as_block(planned.instance) : -1, as_block(planned.shader));
      types[planned.shape] = "BSTriShape";
      blocks[planned.shader] = shader_block(write_detail::intern_string(model, primitive.material.bgsm),
                                            as_block(planned.texture_set),
                                            k_shader_flags1 | (skinned ? k_skinned_shader_flag : 0U));
      types[planned.shader] = "BSLightingShaderProperty";
      blocks[planned.texture_set] = texture_set_block(primitive.material.diffuse, primitive.material.normal);
      types[planned.texture_set] = "BSShaderTextureSet";
      if (!skinned) continue;
      std::vector<std::int32_t> bones;
      for (const auto& name : primitive.bone_names) {
        const auto found = bone_block.find(name);
        if (found == bone_block.end()) {
          throw std::runtime_error("internal error: bone '" + name + "' is not in the skeleton copy");
        }
        bones.push_back(as_block(found->second));
      }
      blocks[planned.instance] = skin_instance_block(skeleton_root, as_block(planned.data), bones);
      types[planned.instance] = "BSSkin::Instance";
      blocks[planned.data] = bone_data_block(primitive.mesh, primitive.bone_binds);
      types[planned.data] = "BSSkin::BoneData";
    }
  }

  blocks[0] = ni_node(Transform{}, write_detail::intern_string(model, "Scene Root"), {as_block(bsx)}, root_children,
                      has_collision ? as_block(collision) : -1);
  types[0] = "NiNode";
  blocks[bsx] = bsx_block(write_detail::intern_string(model, "BSX"), has_collision ? k_box_bsx_flags : 0U);
  types[bsx] = "BSXFlags";
  if (has_collision) {
    blocks[collision] = collision_object_block(as_block(physics));
    types[collision] = "bhkNPCollisionObject";
    blocks[physics] = physics_system_block(
        collision_packfile(scene.collision_positions, scene.collision_tris, scene.bounds, options));
    types[physics] = "bhkPhysicsSystem";
  }

  for (std::size_t i = 0; i < total; ++i) {
    const std::string type(types[i]);
    auto found = std::find(model.block_types.begin(), model.block_types.end(), type);
    if (found == model.block_types.end()) {
      model.block_types.push_back(type);
      found = model.block_types.end() - 1;
    }
    model.block_type_index.push_back(static_cast<std::uint16_t>(found - model.block_types.begin()));
  }
  model.blocks = std::move(blocks);
  for (const auto& text : model.strings) {
    model.max_string_length = std::max(model.max_string_length, static_cast<std::uint32_t>(text.size()));
  }

  auto bytes = write_detail::serialize(model);
  const auto nif = read_nif(bytes);
  const auto shapes = read_shapes(nif);
  std::vector<const GltfPrimitive*> primitives;
  for (const auto& node : scene.nodes) {
    for (const auto& primitive : node.primitives) primitives.push_back(&primitive);
  }
  bool clean = shapes.size() == primitives.size();
  for (std::size_t k = 0; clean && k < shapes.size(); ++k) {
    const auto& shape = shapes[k];
    const auto& primitive = *primitives[k];
    clean = shape.warning.empty() && shape.verts.size() == 3 * primitive.mesh.positions.size() &&
            shape.tris.size() == primitive.mesh.tris.size() && shape.bones.size() == primitive.bone_names.size();
  }
  if (!clean || (has_collision && !reads_one_box_body(nif))) {
    throw std::runtime_error("internal error: the written NIF does not read back as the imported scene");
  }
  return bytes;
}

}

// --- import_gltf.cpp ---
namespace fo4::nif {

std::vector<std::byte> import_gltf(std::span<const std::byte> bytes, const ImportOptions& options,
                                   const GltfUriLoader& load_uri) {
  import_detail::validate_import_collision(options);
  try {
    const auto doc = gltf_detail::open_document(bytes, load_uri);
    std::optional<NifFile> skeleton;
    import_detail::BoneNames bones;
    if (!options.skeleton.empty()) {
      skeleton.emplace(read_nif(options.skeleton));
      for (const auto& node : skeleton->nodes()) ++bones[node.name];
    }
    const auto scene =
        import_detail::read_scene(doc, options, skeleton ? &bones : nullptr, skeleton ? &*skeleton : nullptr);
    return import_detail::build_gltf_nif(scene, skeleton ? &*skeleton : nullptr, options);
  } catch (const nlohmann::json::exception& error) {
    throw std::runtime_error(std::string("glTF JSON is not valid: ") + error.what());
  }
}

}

// --- tree_internal.hpp ---
namespace fo4::nif::detail {

inline TreeField text_field(std::string key, std::string label, std::string value, std::string_view type = "string") {
  return TreeField{std::move(key), std::move(label), std::string(type), std::move(value)};
}

inline TreeField readonly_field(std::string key, std::string label, std::string value) {
  return text_field(std::move(key), std::move(label), std::move(value), "readonly");
}

inline TreeField tex_field(std::string key, std::string label, std::string value) {
  return text_field(std::move(key), std::move(label), std::move(value), "tex");
}

inline TreeField number_field(std::string key, std::string label, float value, std::string_view type = "float") {
  return TreeField{std::move(key), std::move(label), std::string(type), value};
}

inline TreeField integer_field(std::string key, std::string label, std::uint32_t value) {
  return TreeField{std::move(key), std::move(label), "int", value};
}

inline TreeField numbers_field(std::string key, std::string label, std::vector<float> values, std::string_view type) {
  return TreeField{std::move(key), std::move(label), std::string(type), std::move(values)};
}

inline TreeField bool_field(std::string key, std::string label, bool value) {
  return TreeField{std::move(key), std::move(label), "bool", value};
}

inline TreeField flags_field(std::string key, std::string label, std::vector<TreeFlag> flags) {
  return TreeField{std::move(key), std::move(label), "flags", std::move(flags)};
}

inline std::string block_ref_text(std::int32_t ref) {
  return ref < 0 ? std::string("none") : "block " + std::to_string(ref);
}

std::vector<TreeField> lighting_shader_fields(const NifFile& nif, std::uint32_t block);
std::vector<TreeField> effect_shader_fields(const NifFile& nif, std::uint32_t block);
std::vector<TreeField> water_shader_fields(const NifFile& nif, std::uint32_t block);
std::vector<TreeField> sky_shader_fields(const NifFile& nif, std::uint32_t block);
std::vector<TreeField> alpha_property_fields(const NifFile& nif, std::uint32_t block);
std::vector<TreeField> texture_set_fields(const NifFile& nif, std::uint32_t block);

}

// --- tree.cpp ---
namespace fo4::nif {
namespace {

using detail::block_ref_text;
using detail::bool_field;
using detail::integer_field;
using detail::number_field;
using detail::numbers_field;
using detail::readonly_field;
using detail::text_field;
using detail::tex_field;

constexpr std::size_t k_shape_texture_slots = 10;

std::string field_text(const std::vector<TreeField>& fields, std::string_view key) {
  for (const auto& field : fields) {
    if (field.key != key) continue;
    if (const auto* text = std::get_if<std::string>(&field.value)) return *text;
  }
  return {};
}

template <typename Build>
TreeBlock make_block(const NifFile& nif, std::uint32_t block, std::string group, std::string cat, Build build) {
  const auto type = nif.blocks().at(block).type;
  std::vector<TreeField> fields;
  try {
    fields = build();
  } catch (const parse_error& error) {
    fields.push_back(readonly_field("readError", "Read error", error.parse_message()));
  }
  auto name = field_text(fields, "name");
  return TreeBlock{block, type, std::move(name), std::move(group), std::move(cat), std::move(fields)};
}

std::vector<TreeField> node_fields(const Node& node) {
  std::vector<TreeField> fields;
  fields.push_back(text_field("name", "Name", node.name));
  fields.push_back(numbers_field("translation", "Translation", {node.local.t[0], node.local.t[1], node.local.t[2]},
                                 "vec3"));
  fields.push_back(number_field("scale", "Scale", node.local.s));
  return fields;
}

void append_vertex_desc_fields(std::vector<TreeField>& fields, const VertexDesc& desc) {
  std::string attributes = vertex_attribute_name(VertexAttribute::Position);
  for (std::size_t index = 1; index < k_vertex_attribute_count; ++index) {
    const auto attribute = static_cast<VertexAttribute>(index);
    if (!desc.has(attribute)) continue;
    attributes += ", ";
    attributes += vertex_attribute_name(attribute);
  }
  fields.push_back(readonly_field("vertexSize", "Vertex size", std::to_string(desc.size_bytes()) + " bytes"));
  fields.push_back(readonly_field("vertexAttributes", "Vertex attributes", attributes));
  fields.push_back(readonly_field("fullPrecision", "Full precision positions", desc.full_precision() ? "yes" : "no"));
}

std::vector<TreeField> shape_fields(const NifFile& nif, std::uint32_t block) {
  const auto shape = read_shape(nif, block);
  const auto transform = block_transform(nif, block);
  const auto shader_type = shape.shader_ref >= 0
      ? nif.blocks().at(static_cast<std::size_t>(shape.shader_ref)).type
      : std::string{};
  std::vector<TreeField> fields;
  fields.push_back(text_field("name", "Name", shape.name));
  fields.push_back(numbers_field("translation", "Translation", {transform.t[0], transform.t[1], transform.t[2]},
                                 "vec3"));
  fields.push_back(readonly_field("verts", "Vertices", std::to_string(shape.verts.size() / 3)));
  fields.push_back(readonly_field("tris", "Triangles", std::to_string(shape.tris.size() / 3)));
  fields.push_back(readonly_field("shaderType", "Shader", shader_type));
  fields.push_back(text_field("material", "Material (.bgsm)", shape.material));
  for (std::size_t slot = 0; slot < k_shape_texture_slots; ++slot) {
    fields.push_back(tex_field("tex" + std::to_string(slot), "Texture " + std::to_string(slot),
                               slot < shape.textures.size() ? shape.textures[slot] : std::string{}));
  }
  fields.push_back(readonly_field("skin", "Skin", block_ref_text(shape.skin_ref)));
  append_vertex_desc_fields(fields, read_vertex_desc(nif, block));
  if (shape.alpha_ref >= 0) {
    if (static_cast<std::size_t>(shape.alpha_ref) >= nif.blocks().size()) {
      throw parse_error(nif.blocks().at(block).offset, "alpha property reference is out of range");
    }
    const auto alpha = read_alpha(nif, static_cast<std::uint32_t>(shape.alpha_ref));
    fields.push_back(bool_field("alphaBlend", "Alpha blend", alpha.blend_enabled));
    fields.push_back(bool_field("alphaTest", "Alpha test", alpha.test_enabled));
    fields.push_back(number_field("alphaThreshold", "Alpha threshold", static_cast<float>(alpha.threshold), "int"));
  }
  return fields;
}

std::vector<TreeField> shape_fallback_fields(const NifFile& nif, std::uint32_t block, const parse_error& error) {
  std::vector<TreeField> fields;
  try {
    auto cursor = detail::block_cursor(nif, block);
    fields.push_back(text_field("name", "Name", detail::read_string_ref(cursor, nif)));
  } catch (const parse_error&) {
    fields.push_back(text_field("name", "Name", {}));
  }
  fields.push_back(readonly_field("readError", "Read error", error.parse_message()));
  return fields;
}

std::vector<TreeField> collision_object_fields(const NifFile& nif, std::uint32_t block) {
  const auto object = read_collision_object(nif, block);
  std::vector<TreeField> fields;
  fields.push_back(readonly_field("target", "Target", block_ref_text(object.target)));
  fields.push_back(number_field("flags", "Flags", static_cast<float>(object.flags), "int"));
  fields.push_back(readonly_field("system", "Data", block_ref_text(object.system)));
  fields.push_back(integer_field("bodyId", "Body ID", object.body_id));
  return fields;
}

std::vector<TreeField> collision_system_fields(const NifFile& nif, std::uint32_t block) {
  auto cursor = detail::block_cursor(nif, block);
  const auto size = cursor.read_u32();
  std::vector<TreeField> fields;
  fields.push_back(readonly_field("bytes", "Packfile bytes", std::to_string(size)));
  return fields;
}

std::vector<TreeField> skin_instance_fields(const NifFile& nif, std::uint32_t block) {
  auto cursor = detail::block_cursor(nif, block);
  cursor.read_i32();
  const auto data = cursor.read_i32();
  const auto bone_count = cursor.read_u32();
  std::vector<TreeField> fields;
  fields.push_back(readonly_field("skinData", "Bone data", block_ref_text(data)));
  fields.push_back(readonly_field("bones", "Bones", std::to_string(bone_count)));
  return fields;
}

std::string bone_text(const std::vector<float>& values) {
  std::string text;
  for (const auto value : values) {
    if (!text.empty()) text += ", ";
    text += std::to_string(value);
  }
  return text;
}

std::vector<TreeField> bone_data_fields(const NifFile& nif, std::uint32_t block) {
  auto cursor = detail::block_cursor(nif, block);
  const auto count = cursor.read_u32();
  std::vector<TreeField> fields;
  fields.push_back(readonly_field("transforms", "Transforms", std::to_string(count)));
  for (std::size_t bone = 0; bone < static_cast<std::size_t>(count); ++bone) {
    if (cursor.remaining() < detail::k_bone_transform_bytes) {
      throw parse_error(cursor.absolute_offset(), "bone transform list runs past the end of its block");
    }
    const auto key = "bone" + std::to_string(bone);
    const auto label = "Bone " + std::to_string(bone) + " ";
    std::vector<float> center(3);
    for (auto& value : center) value = cursor.read_f32();
    const auto radius = cursor.read_f32();
    std::vector<float> rotation(9);
    for (auto& value : rotation) value = cursor.read_f32();
    std::vector<float> translation(3);
    for (auto& value : translation) value = cursor.read_f32();
    const auto scale = cursor.read_f32();
    fields.push_back(numbers_field(key + "Center", label + "center", center, "vec3"));
    fields.push_back(number_field(key + "Radius", label + "radius", radius));
    fields.push_back(readonly_field(key + "Rotation", label + "rotation (read-only)", bone_text(rotation)));
    fields.push_back(numbers_field(key + "Translation", label + "translation", translation, "vec3"));
    fields.push_back(number_field(key + "Scale", label + "scale", scale));
  }
  return fields;
}

std::vector<TreeField> bsx_fields(const NifFile& nif, std::uint32_t block) {
  auto cursor = detail::block_cursor(nif, block);
  const auto name = detail::read_string_ref(cursor, nif);
  const auto flags = read_bsx_flags(nif, block);
  std::vector<TreeField> fields;
  fields.push_back(text_field("name", "Name", name));
  fields.push_back(integer_field("flags", "Flags", flags));
  fields.push_back(bool_field("editorMarker", "Editor marker", is_editor_marker(flags)));
  return fields;
}

std::vector<TreeField> unknown_fields(const NifFile& nif, std::uint32_t block) {
  std::vector<TreeField> fields;
  fields.push_back(readonly_field("size", "Size", std::to_string(nif.blocks().at(block).size)));
  return fields;
}

TreeBlock describe_block(const NifFile& nif, std::uint32_t block) {
  const auto& type = nif.blocks().at(block).type;
  const auto node = nif.node_for_block(block);
  if (node >= 0) {
    const auto& entry = nif.nodes().at(static_cast<std::size_t>(node));
    return make_block(nif, block, "Nodes", "node", [&entry] { return node_fields(entry); });
  }
  if (is_shape_block_type(type)) {
    std::vector<TreeField> fields;
    try {
      fields = shape_fields(nif, block);
    } catch (const parse_error& error) {
      fields = shape_fallback_fields(nif, block, error);
    }
    auto name = field_text(fields, "name");
    return TreeBlock{block, type, std::move(name), "Shapes", "shape", std::move(fields)};
  }
  if (type.starts_with("bhk")) {
    if (type == "bhkNPCollisionObject") {
      return make_block(nif, block, "Collision", "collision",
                        [&nif, block] { return collision_object_fields(nif, block); });
    }
    if (type == "bhkPhysicsSystem" || type == "bhkRagdollSystem") {
      return make_block(nif, block, "Collision", "collision",
                        [&nif, block] { return collision_system_fields(nif, block); });
    }
    return make_block(nif, block, "Collision", "collision", [&nif, block] { return unknown_fields(nif, block); });
  }
  if (type == "BSLightingShaderProperty") {
    return make_block(nif, block, "Extra", "shader", [&nif, block] { return detail::lighting_shader_fields(nif, block); });
  }
  if (type == "BSEffectShaderProperty") {
    return make_block(nif, block, "Extra", "shader", [&nif, block] { return detail::effect_shader_fields(nif, block); });
  }
  if (type == "BSWaterShaderProperty") {
    return make_block(nif, block, "Extra", "shader", [&nif, block] { return detail::water_shader_fields(nif, block); });
  }
  if (type == "BSSkyShaderProperty") {
    return make_block(nif, block, "Extra", "shader", [&nif, block] { return detail::sky_shader_fields(nif, block); });
  }
  if (type == "NiAlphaProperty") {
    return make_block(nif, block, "Extra", "alpha", [&nif, block] { return detail::alpha_property_fields(nif, block); });
  }
  if (type == "BSShaderTextureSet") {
    return make_block(nif, block, "Extra", "texture", [&nif, block] { return detail::texture_set_fields(nif, block); });
  }
  if (type == "BSSkin::Instance") {
    return make_block(nif, block, "Extra", "skin", [&nif, block] { return skin_instance_fields(nif, block); });
  }
  if (type == "BSSkin::BoneData") {
    return make_block(nif, block, "Extra", "skin", [&nif, block] { return bone_data_fields(nif, block); });
  }
  if (type == "BSXFlags") {
    return make_block(nif, block, "Extra", "property", [&nif, block] { return bsx_fields(nif, block); });
  }
  return make_block(nif, block, "Extra", "block", [&nif, block] { return unknown_fields(nif, block); });
}

}

NifTree describe_nif(const NifFile& nif) {
  NifTree tree;
  tree.fo4 = nif.bs_version() == k_nif_bs_version;
  tree.blocks.reserve(nif.blocks().size());
  for (std::uint32_t block = 0; block < nif.blocks().size(); ++block) {
    tree.blocks.push_back(describe_block(nif, block));
  }
  return tree;
}

}

// --- tree_shader.cpp ---
namespace fo4::nif::detail {
namespace {

constexpr std::size_t k_texture_slots = 10;
constexpr std::size_t k_greyscale_slot = 1;
constexpr std::size_t k_env_map_slot = 2;
constexpr std::size_t k_normal_slot = 3;
constexpr std::size_t k_env_mask_slot = 4;

std::string flag_label(std::string_view name) {
  std::string label(name);
  for (char& ch : label) {
    if (ch == '_') ch = ' ';
  }
  return label;
}

std::vector<TreeFlag> flag_toggles(const ShaderFlags& flags) {
  std::vector<TreeFlag> toggles;
  const auto value = flags.value();
  toggles.reserve(shader_flag_count());
  for (std::size_t bit = 0; bit < shader_flag_count(); ++bit) {
    const char* name = shader_flag_name(bit);
    if (!name) continue;
    toggles.push_back({name, flag_label(name), (value >> bit & 1U) != 0});
  }
  return toggles;
}

std::vector<float> floats(const float* values, std::size_t count) {
  return std::vector<float>(values, values + count);
}

std::string texture_slot(const std::vector<std::string>& textures, std::size_t slot) {
  return slot < textures.size() ? textures[slot] : std::string{};
}

void append_texture_slots(std::vector<TreeField>& fields, const std::vector<std::string>& textures) {
  for (std::size_t slot = 0; slot < k_texture_slots; ++slot) {
    fields.push_back(tex_field("tex" + std::to_string(slot), "Texture " + std::to_string(slot),
                               texture_slot(textures, slot)));
  }
}

}

std::vector<TreeField> lighting_shader_fields(const NifFile& nif, std::uint32_t block) {
  const auto shader = read_lighting_shader(nif, block);
  std::vector<TreeField> fields;
  fields.push_back(text_field("name", "Name", shader.name));
  fields.push_back(readonly_field("materialClass", "Material class",
                                  std::string(lighting_type_name(shader.shader_type))));
  fields.push_back(flags_field("shaderFlags", "Shader flags", flag_toggles(shader.flags)));
  fields.push_back(numbers_field("uvOffset", "UV offset", floats(shader.uv_offset, 2), "vec2"));
  fields.push_back(numbers_field("uvScale", "UV scale", floats(shader.uv_scale, 2), "vec2"));
  fields.push_back(numbers_field("emissiveColor", "Emissive color", floats(shader.emissive_color, 3), "vec3"));
  fields.push_back(number_field("emissiveMultiple", "Emissive multiple", shader.emissive_multiple));
  if (shader.has_root_material) fields.push_back(text_field("rootMaterial", "Root material", shader.root_material));
  fields.push_back(number_field("textureClamp", "Texture clamp mode", static_cast<float>(shader.texture_clamp), "int"));
  fields.push_back(number_field("alpha", "Alpha", shader.alpha));
  fields.push_back(number_field("refractionStrength", "Refraction strength", shader.refraction_strength));
  fields.push_back(number_field("smoothness", "Smoothness", shader.smoothness));
  fields.push_back(numbers_field("specularColor", "Specular color", floats(shader.specular_color, 3), "vec3"));
  fields.push_back(number_field("specularStrength", "Specular strength", shader.specular_strength));
  fields.push_back(number_field("subsurfaceRolloff", "Subsurface rolloff", shader.subsurface_rolloff));
  fields.push_back(number_field("rimlightPower", "Rimlight power", shader.rimlight_power));
  if (shader.has_backlight) fields.push_back(number_field("backlightPower", "Backlight power", shader.backlight_power));
  if (shader.has_grayscale_to_palette_scale) {
    fields.push_back(number_field("grayscaleToPaletteScale", "Grayscale to palette scale",
                                  shader.grayscale_to_palette_scale));
  }
  fields.push_back(number_field("fresnelPower", "Fresnel power", shader.fresnel_power));
  if (shader.has_wetness) {
    fields.push_back(number_field("wetnessSpecScale", "Wetness spec scale", shader.wetness.spec_scale));
    fields.push_back(number_field("wetnessSpecPower", "Wetness spec power", shader.wetness.spec_power));
    fields.push_back(number_field("wetnessMinVar", "Wetness min var", shader.wetness.min_var));
    fields.push_back(number_field("wetnessEnvMapScale", "Wetness env map scale", shader.wetness.env_map_scale));
    fields.push_back(number_field("wetnessFresnelPower", "Wetness fresnel power", shader.wetness.fresnel_power));
    fields.push_back(number_field("wetnessMetalness", "Wetness metalness", shader.wetness.metalness));
  }
  if (shader.has_env_map) {
    fields.push_back(number_field("envMapScale", "Environment map scale", shader.env_map_scale));
    fields.push_back(bool_field("envMapSSR", "Use screen space reflections", shader.env_map_ssr != 0));
    fields.push_back(bool_field("envMapWetnessSSR", "Wetness control: use SSR", shader.env_map_wetness_ssr != 0));
  }
  if (shader.has_skin_tint) {
    fields.push_back(numbers_field("skinTintColor", "Skin tint color", floats(shader.skin_tint, 3), "vec3"));
    fields.push_back(number_field("skinTintAlpha", "Skin tint alpha", shader.skin_tint[3]));
  }
  if (shader.has_hair_tint) {
    fields.push_back(numbers_field("hairTintColor", "Hair tint color", floats(shader.hair_tint, 3), "vec3"));
  }
  if (shader.has_snow) {
    fields.push_back(numbers_field("sparkleParameters", "Sparkle parameters", floats(shader.snow, 3), "vec3"));
    fields.push_back(number_field("sparkleW", "Sparkle W", shader.snow[3]));
  }
  if (shader.has_parallax_occ) {
    fields.push_back(number_field("parallaxMaxPasses", "Max passes", shader.parallax_occ[0]));
    fields.push_back(number_field("parallaxScale", "Parallax scale", shader.parallax_occ[1]));
  }
  if (shader.has_multi_layer_parallax) {
    fields.push_back(number_field("multiLayerThickness", "Inner layer thickness", shader.multi_layer_parallax[0]));
    fields.push_back(number_field("multiLayerRefractionScale", "Refraction scale",
                                  shader.multi_layer_parallax[1]));
    fields.push_back(numbers_field("multiLayerInnerScale", "Inner layer texture scale",
                                   floats(shader.multi_layer_parallax + 2, 2), "vec2"));
    fields.push_back(number_field("multiLayerEnvMapStrength", "Env map strength",
                                  shader.multi_layer_parallax[4]));
  }
  if (shader.has_eye) {
    fields.push_back(number_field("eyeCubemapScale", "Eye cubemap scale", shader.eye_cubemap_scale));
    fields.push_back(numbers_field("leftEyeCenter", "Left eye reflection center", floats(shader.eye_left, 3), "vec3"));
    fields.push_back(numbers_field("rightEyeCenter", "Right eye reflection center", floats(shader.eye_right, 3),
                                   "vec3"));
  }
  return fields;
}

std::vector<TreeField> effect_shader_fields(const NifFile& nif, std::uint32_t block) {
  const auto shader = read_effect_shader(nif, block);
  std::vector<TreeField> fields;
  fields.push_back(text_field("name", "Name", shader.name));
  fields.push_back(flags_field("shaderFlags", "Shader flags", flag_toggles(shader.flags)));
  fields.push_back(numbers_field("uvOffset", "UV offset", floats(shader.uv_offset, 2), "vec2"));
  fields.push_back(numbers_field("uvScale", "UV scale", floats(shader.uv_scale, 2), "vec2"));
  fields.push_back(tex_field("sourceTexture", "Source texture", shader.source_texture));
  fields.push_back(number_field("textureClamp", "Texture clamp mode", static_cast<float>(shader.texture_clamp), "int"));
  fields.push_back(number_field("lightingInfluence", "Lighting influence",
                                static_cast<float>(shader.lighting_influence), "int"));
  fields.push_back(number_field("envMapMinLOD", "Env map min LOD", static_cast<float>(shader.env_map_min_lod), "int"));
  fields.push_back(number_field("falloffStartAngle", "Falloff start angle", shader.falloff_start_angle));
  fields.push_back(number_field("falloffStopAngle", "Falloff stop angle", shader.falloff_stop_angle));
  fields.push_back(number_field("falloffStartOpacity", "Falloff start opacity", shader.falloff_start_opacity));
  fields.push_back(number_field("falloffStopOpacity", "Falloff stop opacity", shader.falloff_stop_opacity));
  fields.push_back(numbers_field("baseColor", "Base color", floats(shader.base_color, 3), "vec3"));
  fields.push_back(number_field("baseColorAlpha", "Base color alpha", shader.base_color[3]));
  fields.push_back(number_field("baseColorScale", "Base color scale", shader.base_color_scale));
  fields.push_back(number_field("softFalloffDepth", "Soft falloff depth", shader.soft_falloff_depth));
  const auto& textures = shader.textures;
  fields.push_back(tex_field("greyscaleTexture", "Greyscale texture", texture_slot(textures, k_greyscale_slot)));
  if (shader.offsets.env_map_scale != 0) {
    fields.push_back(tex_field("envMapTexture", "Env map texture", texture_slot(textures, k_env_map_slot)));
    fields.push_back(tex_field("normalTexture", "Normal texture", texture_slot(textures, k_normal_slot)));
    fields.push_back(tex_field("envMaskTexture", "Env mask texture", texture_slot(textures, k_env_mask_slot)));
    fields.push_back(number_field("envMapScale", "Environment map scale", shader.env_map_scale));
  }
  return fields;
}

std::vector<TreeField> water_shader_fields(const NifFile& nif, std::uint32_t block) {
  const auto shader = read_water_shader(nif, block);
  std::vector<TreeField> fields;
  fields.push_back(readonly_field("name", "Name", shader.name));
  fields.push_back(flags_field("shaderFlags", "Shader flags", flag_toggles(shader.flags)));
  fields.push_back(numbers_field("uvOffset", "UV offset", floats(shader.uv_offset, 2), "vec2"));
  fields.push_back(numbers_field("uvScale", "UV scale", floats(shader.uv_scale, 2), "vec2"));
  fields.push_back(readonly_field("waterFlags", "Water flags", std::to_string(shader.water_flags)));
  return fields;
}

std::vector<TreeField> sky_shader_fields(const NifFile& nif, std::uint32_t block) {
  const auto shader = read_sky_shader(nif, block);
  std::vector<TreeField> fields;
  fields.push_back(readonly_field("name", "Name", shader.name));
  fields.push_back(flags_field("shaderFlags", "Shader flags", flag_toggles(shader.flags)));
  fields.push_back(numbers_field("uvOffset", "UV offset", floats(shader.uv_offset, 2), "vec2"));
  fields.push_back(numbers_field("uvScale", "UV scale", floats(shader.uv_scale, 2), "vec2"));
  fields.push_back(readonly_field("filename", "Filename", shader.filename));
  fields.push_back(
      readonly_field("skyObjectType", "Sky object type", std::to_string(shader.sky_object_type)));
  return fields;
}

std::vector<TreeField> alpha_property_fields(const NifFile& nif, std::uint32_t block) {
  const auto alpha = read_alpha(nif, block);
  std::vector<TreeField> fields;
  fields.push_back(text_field("name", "Name", alpha.name));
  fields.push_back(number_field("flags", "Flags", static_cast<float>(alpha.flags), "int"));
  fields.push_back(bool_field("alphaBlend", "Alpha blend", alpha.blend_enabled));
  fields.push_back(text_field("sourceBlend", "Source blend", alpha_blend_name(alpha.source_blend)));
  fields.push_back(text_field("destinationBlend", "Destination blend",
                              alpha_blend_name(alpha.destination_blend)));
  fields.push_back(bool_field("alphaTest", "Alpha test", alpha.test_enabled));
  fields.push_back(text_field("testFunction", "Test function", alpha_test_name(alpha.test_function)));
  fields.push_back(number_field("threshold", "Threshold", static_cast<float>(alpha.threshold), "int"));
  return fields;
}

std::vector<TreeField> texture_set_fields(const NifFile& nif, std::uint32_t block) {
  const auto textures = detail::read_texture_set(nif, block);
  std::vector<TreeField> fields;
  fields.push_back(readonly_field("slots", "Slots", std::to_string(textures.size())));
  append_texture_slots(fields, textures);
  return fields;
}

}
