#include "fo4/c_api_nif.h"

#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_json_reply.hpp"
#include "c_api_nif_internal.hpp"
#include "fo4/core/error.hpp"
#include "fo4/hkx/character_workspace.hpp"
#include "fo4/nif/anim.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/nif/shader.hpp"
#include "fo4/nif/skin/skin.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <stdexcept>
#include <type_traits>

namespace {

using namespace radicle_c_detail;
using json = nlohmann::json;
namespace nif = fo4::nif;

json tree_value(const nif::TreeValue& value) {
  return std::visit(
      [](const auto& held) -> json {
        if constexpr (std::is_same_v<std::decay_t<decltype(held)>, std::vector<nif::TreeFlag>>) {
          json flags = json::array();
          for (const auto& flag : held) flags.push_back({{"key", flag.key}, {"label", flag.label}, {"on", flag.on}});
          return flags;
        } else {
          return held;
        }
      },
      value);
}

json tree_json(const nif::NifTree& tree) {
  json blocks = json::array();
  for (const auto& block : tree.blocks) {
    json fields = json::array();
    for (const auto& field : block.fields) {
      fields.push_back({{"key", field.key}, {"label", field.label}, {"type", field.type}, {"value", tree_value(field.value)}});
    }
    blocks.push_back({{"id", block.id},
                      {"type", block.type},
                      {"name", block.name},
                      {"group", block.group},
                      {"cat", block.cat},
                      {"fields", std::move(fields)}});
  }
  return {{"fo4", tree.fo4}, {"blocks", std::move(blocks)}};
}

const char* kind_name(nif::HknpShapeKind kind) {
  switch (kind) {
    case nif::HknpShapeKind::convex: return "convex";
    case nif::HknpShapeKind::sphere: return "sphere";
    case nif::HknpShapeKind::capsule: return "capsule";
    case nif::HknpShapeKind::scaled_convex: return "scaled_convex";
    case nif::HknpShapeKind::compound: return "compound";
    case nif::HknpShapeKind::compressed_mesh: return "compressed_mesh";
  }
  return "unknown";
}

const char* issue_name(nif::CollisionIssue issue) {
  switch (issue) {
    case nif::CollisionIssue::dangling_object: return "dangling_object";
    case nif::CollisionIssue::system_without_object: return "system_without_object";
    case nif::CollisionIssue::body_out_of_range: return "body_out_of_range";
    case nif::CollisionIssue::layer_zero: return "layer_zero";
    case nif::CollisionIssue::bsx_mismatch: return "bsx_mismatch";
    case nif::CollisionIssue::one_child_compound: return "one_child_compound";
    case nif::CollisionIssue::unsupported_shape: return "unsupported_shape";
    case nif::CollisionIssue::unread_atom: return "unread_atom";
    case nif::CollisionIssue::undecodable_system: return "undecodable_system";
  }
  return "unknown";
}

std::size_t triangle_count(const nif::HknpShape& shape) {
  if (shape.kind == nif::HknpShapeKind::compressed_mesh) return shape.mesh_triangles.size();
  std::size_t count = 0;
  for (const auto& face : shape.faces) count += face.size() >= 3 ? face.size() - 2 : 0;
  return count;
}

json hex_list(const std::set<std::uint32_t>& values) {
  json out = json::array();
  for (const auto value : values) {
    std::array<char, 11> text{};
    std::snprintf(text.data(), text.size(), "0x%08X", static_cast<unsigned>(value));
    out.push_back(text.data());
  }
  return out;
}

json body_json(const nif::HknpSystem& system, std::size_t index) {
  const auto& body = system.bodies[index];
  std::set<std::uint32_t> crcs{body.resolved_material_crc};
  json shape{{"kind", "unsupported"}, {"class", ""}, {"vertices", 0}, {"triangles", 0}};
  if (body.shape >= 0 && static_cast<std::size_t>(body.shape) < system.shapes.size()) {
    const auto& source = system.shapes[static_cast<std::size_t>(body.shape)];
    const auto vertices = source.kind == nif::HknpShapeKind::compressed_mesh ? source.mesh_vertices.size()
                                                                            : source.vertices.size();
    shape = {{"kind", kind_name(source.kind)},
             {"class", source.class_name},
             {"vertices", vertices},
             {"triangles", triangle_count(source)}};
    crcs.insert(source.material_crc);
    for (const auto& triangle : source.mesh_triangles) crcs.insert(triangle.material_crc);
  }
  const bool has_mass = body.dynamic && body.motion_index < system.inertias.size();
  return {{"index", index},
          {"motion", body.dynamic ? "dynamic" : "static"},
          {"mass", has_mass ? system.inertias[body.motion_index].mass : 0.0f},
          {"layer", body.packed_filter & 0x7FU},
          {"materialCrcs", hex_list(crcs)},
          {"shape", std::move(shape)}};
}

json system_json(const nif::NifFile& file, const nif::CollisionBlob& blob, const nif::CollisionOwner& owner) {
  std::string node;
  if (owner.target_node >= 0 && static_cast<std::size_t>(owner.target_node) < file.nodes().size()) {
    node = file.nodes()[static_cast<std::size_t>(owner.target_node)].name;
  }
  json entry{{"block", blob.block},       {"owner", owner.owner},         {"owned", owner.owner >= 0},
             {"bodyId", owner.body_id},   {"node", node},                 {"bodies", json::array()},
             {"constraints", json::array()}, {"unsupported", json::array()}};
  try {
    const auto system = nif::decode_hknp_system(nif::read_hknp_packfile(blob.bytes));
    for (std::size_t i = 0; i < system.bodies.size(); ++i) entry["bodies"].push_back(body_json(system, i));
    for (const auto& constraint : system.constraints) {
      entry["constraints"].push_back(
          {{"kind", constraint.kind}, {"child", constraint.child_body}, {"parent", constraint.parent_body}});
    }
    for (const auto& unsupported : system.unsupported) {
      entry["unsupported"].push_back({{"class", unsupported.class_name}, {"object", unsupported.object}});
    }
  } catch (const fo4::parse_error& error) {
    entry["error"] = error.parse_message();
  }
  return entry;
}

// Invariant: owned systems come in the order of radicle_nif_collision_owner, which a donor index counts.
json collision_report_json(const radicle_nif& handle) {
  json systems = json::array();
  for (const auto& blob : handle.collisions) {
    if (blob.owners.empty()) systems.push_back(system_json(handle.file, blob, nif::CollisionOwner{}));
    for (const auto& owner : blob.owners) systems.push_back(system_json(handle.file, blob, owner));
  }
  json findings = json::array();
  for (const auto& finding : nif::lint_collision(handle.file)) {
    findings.push_back({{"issue", issue_name(finding.issue)}, {"block", finding.block}});
  }
  return {{"systems", std::move(systems)}, {"findings", std::move(findings)}};
}

json key_channel_json(const std::string& name, const nif::KeyChannel& channel, std::size_t components,
                      bool quaternion) {
  const auto numbers = nif::key_number_count(channel.interpolation, components, quaternion);
  json keys = json::array();
  for (std::size_t i = 0; i < channel.keys.size(); ++i) {
    const auto& bytes = channel.keys[i].value;
    if (bytes.size() != numbers * 4) {
      throw std::invalid_argument("key " + std::to_string(i) + " of " + name + " holds " +
                                  std::to_string(bytes.size()) + " bytes, not " + std::to_string(numbers * 4));
    }
    json value = json::array();
    for (std::size_t at = 0; at < numbers; ++at) {
      std::uint32_t bits = 0;
      for (std::size_t shift = 0; shift < 4; ++shift) {
        bits |= std::uint32_t{std::to_integer<std::uint8_t>(bytes[at * 4 + shift])} << (8 * shift);
      }
      value.push_back(std::bit_cast<float>(bits));
    }
    keys.push_back({{"time", channel.keys[i].time}, {"value", std::move(value)}});
  }
  return {{"channel", name},
          {"interpolation", channel.interpolation},
          {"components", components},
          {"keys", std::move(keys)}};
}

json controller_keys_json(const nif::NifFile& file, std::uint32_t block) {
  const auto current = nif::read_controller_keys(file, block);
  const auto& type = current.block_type;
  if (type == "NiBoolData" || type == "NiTextKeyExtraData") {
    throw std::invalid_argument(type + " keys are not float values, so they cannot be read as key channels");
  }
  json channels = json::array();
  const auto list = [&](const char* name, nif::KeyChannel channel, std::size_t components, bool quaternion) {
    if (channel.interpolation != 0 && !channel.keys.empty()) {
      channels.push_back(key_channel_json(name, channel, components, quaternion));
    }
  };
  if (type == "NiTransformData" || type == "NiKeyframeData") {
    list("translation", current.translations, 3, false);
    list("scale", current.scales, 1, false);
    if (current.rotation_type == nif::k_key_xyz) {
      list("rotation_x", current.rotation_xyz[0], 1, false);
      list("rotation_y", current.rotation_xyz[1], 1, false);
      list("rotation_z", current.rotation_xyz[2], 1, false);
    } else {
      auto rotation = current.rotation_quat;
      rotation.interpolation = current.rotation_type;
      list("rotation_quat", std::move(rotation), 4, true);
    }
  } else {
    list("data", current.data, type == "NiPosData" ? 3 : 1, false);
  }
  return {{"block", block}, {"block_type", type}, {"channels", std::move(channels)}};
}

double display_float(float value) {
  char text[32];
  for (int digits = 1; digits <= 9; ++digits) {
    std::snprintf(text, sizeof text, "%.*g", digits, static_cast<double>(value));
    if (std::strtof(text, nullptr) == value) break;
  }
  return std::strtod(text, nullptr);
}

nif::Shape shape_for_block(const nif::NifFile& file, std::uint32_t block) {
  if (block >= file.blocks().size() || !nif::is_shape_block_type(file.blocks()[block].type)) {
    throw std::invalid_argument("block " + std::to_string(block) + " is not a tri-shape");
  }
  return nif::read_shape(file, block);
}

json influences_json(const nif::NifFile& file, std::uint32_t block, std::uint32_t vertex) {
  const auto shape = shape_for_block(file, block);
  if (vertex >= shape.verts.size() / 3) {
    throw std::invalid_argument("there is no vertex " + std::to_string(vertex));
  }
  json names = json::array();
  for (const auto& bone : shape.bones) names.push_back(bone.name);
  json list = json::array();
  for (const auto& influence : nif::influences_of(shape, vertex)) {
    const auto bone = static_cast<std::size_t>(influence.bone);
    list.push_back({{"bone", influence.bone},
                    {"name", bone < shape.bones.size() ? shape.bones[bone].name : std::string{}},
                    {"weight", display_float(influence.weight)}});
  }
  return {{"block", block},          {"name", shape.name},         {"vertex", vertex},
          {"bones", std::move(names)}, {"influences", std::move(list)}};
}

json influenced_by_json(const nif::NifFile& file, std::uint32_t block, std::int32_t bone, float minimum) {
  const auto shape = shape_for_block(file, block);
  const auto found = nif::influenced_by(shape, bone, minimum);
  json out{{"block", block},
           {"name", shape.name},
           {"bone", found.bone},
           {"bone_name", found.name},
           {"vertices", found.vertices},
           {"weight", display_float(found.weight)},
           {"minimum", display_float(minimum)}};
  if (found.any()) {
    out["min"] = {display_float(found.min[0]), display_float(found.min[1]), display_float(found.min[2])};
    out["max"] = {display_float(found.max[0]), display_float(found.max[1]), display_float(found.max[2])};
  }
  return out;
}

json skin_report_json(const nif::NifFile& file, std::uint32_t block) {
  const auto shape = shape_for_block(file, block);
  const auto report = nif::validate_skin(file, shape);
  json findings = json::array();
  for (const auto& finding : report.findings) {
    findings.push_back({{"level", finding.level == nif::SkinFindingLevel::error ? "error" : "warning"},
                        {"where", finding.where},
                        {"what", finding.what}});
  }
  return {{"block", report.block},
          {"name", shape.name},
          {"bones", report.bones},
          {"bind_transforms", report.bind_transforms},
          {"used_bones", report.used_bones},
          {"ok", report.ok()},
          {"errors", report.errors()},
          {"warnings", report.warnings()},
          {"findings", std::move(findings)}};
}

json binding_json(const nif::SkinBindingReport& report, const std::vector<std::string>& skeleton) {
  json bones = json::array();
  for (const auto& bone : report.bones) {
    const auto matched = bone.skeleton_bone >= 0 ? skeleton.at(static_cast<std::size_t>(bone.skeleton_bone)) : std::string{};
    bones.push_back({{"name", bone.name},
                     {"match", nif::skin_bone_match_name(bone.match)},
                     {"skeleton_bone", bone.skeleton_bone},
                     {"skeleton_bone_name", matched},
                     {"via", bone.via},
                     {"source", bone.source},
                     {"ambiguous", bone.ambiguous},
                     {"weighted_vertices", bone.weighted_vertices}});
  }
  return {{"block", report.block},
          {"name", report.name},
          {"vertices", report.vertices},
          {"fully_bound_vertices", report.fully_bound_vertices},
          {"exact", report.exact},
          {"node_chain", report.node_chain},
          {"skin_parent", report.skin_parent},
          {"unmatched", report.unmatched},
          {"ambiguous", report.ambiguous},
          {"complete", report.complete()},
          {"warning", report.warning},
          {"bones", std::move(bones)}};
}

json skin_binding_json(const nif::NifFile& file, std::optional<std::uint32_t> block, const char* skeleton_path,
                       const char* tree_path) {
  const auto skeleton = fo4::hkx::read_skeleton_bone_names_file(utf8_path(skeleton_path));
  std::optional<nif::NifFile> tree;
  std::vector<nif::SkinNodeSource> sources;
  if (tree_path && *tree_path) {
    const auto path = utf8_path(tree_path);
    tree.emplace(nif::read_nif_file(path).nif);
    const auto label = path.filename().u8string();
    sources.push_back({&*tree, std::string(label.begin(), label.end())});
  }
  sources.push_back({&file, "body NIF"});
  const auto bound = nif::bind_skin_shapes(file, block, skeleton, sources);
  if (bound.status != nif::SkinShapesStatus::ok) throw std::invalid_argument(bound.message);
  json shapes = json::array();
  for (const auto& report : bound.shapes) shapes.push_back(binding_json(report, skeleton));
  json refused = json::array();
  for (const auto& item : bound.refused) {
    refused.push_back({{"block", item.block}, {"name", item.name}, {"reason", item.reason}});
  }
  return {{"skeleton", {{"path", skeleton_path}, {"bones", skeleton.size()}}},
          {"shapes", std::move(shapes)},
          {"refused", std::move(refused)},
          {"unskinned", bound.unskinned}};
}

bool has_shader_flag(const nif::ShaderFlags& flags, std::string_view name) {
  const auto names = nif::shader_flag_names(flags);
  return std::find(names.begin(), names.end(), name) != names.end();
}

struct ShaderDraw {
  bool vertex_colors{true};
  std::optional<std::uint32_t> texture_clamp;
};

// Constraint: an unreadable shader block keeps the shape drawable with its vertex colours.
ShaderDraw shader_draw(const nif::NifFile& file, std::int32_t shader) {
  ShaderDraw out;
  if (shader < 0 || static_cast<std::size_t>(shader) >= file.blocks().size())
    return out;
  const auto index = static_cast<std::uint32_t>(shader);
  const auto& type = file.blocks()[index].type;
  try {
    if (type == "BSLightingShaderProperty") {
      const auto lighting = nif::read_lighting_shader(file, index);
      out.vertex_colors = has_shader_flag(lighting.flags, "Vertex_Colors");
      out.texture_clamp = lighting.texture_clamp;
    } else if (type == "BSEffectShaderProperty") {
      const auto effect = nif::read_effect_shader(file, index);
      out.vertex_colors = has_shader_flag(effect.flags, "Vertex_Colors");
      out.texture_clamp = effect.texture_clamp;
    }
  } catch (const fo4::parse_error&) {
    return ShaderDraw{};
  }
  return out;
}

json effect_json(const nif::EffectShader& effect, const std::optional<nif::AlphaProperty>& alpha) {
  const auto& color = effect.base_color;
  json out{{"baseColor", {color[0], color[1], color[2], color[3]}},
           {"baseColorScale", effect.base_color_scale},
           {"emissiveColor", {color[0], color[1], color[2]}},
           {"emissiveMultiple", effect.base_color_scale},
           {"useFalloff", has_shader_flag(effect.flags, "Use_Falloff")},
           {"falloffStartAngle", effect.falloff_start_angle},
           {"falloffStopAngle", effect.falloff_stop_angle},
           {"falloffStartOpacity", effect.falloff_start_opacity},
           {"falloffStopOpacity", effect.falloff_stop_opacity},
           {"softFalloffDepth", effect.soft_falloff_depth},
           {"softEffect", has_shader_flag(effect.flags, "Soft_Effect")},
           {"paletteColor", has_shader_flag(effect.flags, "GreyscaleToPalette_Color")},
           {"paletteAlpha", has_shader_flag(effect.flags, "GreyscaleToPalette_Alpha")},
           {"vertexAlpha", has_shader_flag(effect.flags, "Vertex_Alpha")},
           {"twoSided", has_shader_flag(effect.flags, "Double_Sided")},
           {"alphaBlend", alpha && alpha->blend_enabled}};
  if (alpha) {
    out["alphaSrcBlend"] = static_cast<std::uint32_t>(alpha->source_blend);
    out["alphaDstBlend"] = static_cast<std::uint32_t>(alpha->destination_blend);
  }
  return out;
}

// Constraint: a float goes out as its own shortest text, not as the 17 digits of the widened double.
json float_array(const std::vector<float>& values) {
  json::array_t out;
  out.reserve(values.size());
  char text[32];
  for (const float value : values) {
    const auto end = std::to_chars(text, text + sizeof text, value).ptr;
    double shortest = value;
    std::from_chars(text, end, shortest);
    out.emplace_back(shortest);
  }
  return out;
}

// Invariant: bit 0 of a material's TileFlags is TileV and bit 1 is TileU.
json material_json(const fo4::material::ResolvedMaterial& m) {
  using fo4::material::ResolvedMaterial;
  json out{{"diffuse", m.textures[fo4::material::k_slot_diffuse]},
           {"normal", m.textures[fo4::material::k_slot_normal]},
           {"smoothSpec", m.textures[fo4::material::k_slot_smooth_spec]},
           {"glow", m.has_glow ? m.textures[fo4::material::k_slot_glow] : std::string{}},
           {"alphaBlend", m.alpha_mode == fo4::material::AlphaMode::blend},
           {"blendSrc", static_cast<std::uint32_t>(m.blend_src)},
           {"blendDst", static_cast<std::uint32_t>(m.blend_dst)},
           {"alphaTest", m.alpha_test},
           {"alphaTestRef", m.alpha_threshold},
           {"alpha", m.alpha},
           {"twoSided", m.two_sided},
           {"uvOffset", {m.uv_offset[0], m.uv_offset[1]}},
           {"uvScale", {m.uv_scale[0], m.uv_scale[1]}},
           {"emitEnabled", m.emits},
           {"emittanceColor", {m.emissive.r, m.emissive.g, m.emissive.b}},
           {"emittanceMult", m.emissive_mult},
           {"smoothness", m.smoothness},
           {"format", m.source == ResolvedMaterial::Source::bgsm ? "BGSM" : "BGEM"}};
  if (m.tile_flags) {
    out["tileU"] = (*m.tile_flags & 2U) != 0U;
    out["tileV"] = (*m.tile_flags & 1U) != 0U;
  }
  return out;
}

// Constraint: a material that cannot be read leaves the shape on its NIF textures; it must not fail the model.
void add_material(json& out, const radicle_nif& nif, const nif::GeometryShape& shape, const radicle_assets& assets) {
  const auto source = std::find_if(nif.shapes.begin(), nif.shapes.end(),
                                   [&](const nif::Shape& candidate) { return candidate.block == shape.block; });
  if (source == nif.shapes.end()) return;
  try {
    const auto resolved = fo4::material::resolve_material(nif.file, *source, assets.value);
    if (resolved.source != fo4::material::ResolvedMaterial::Source::nif_only) {
      out["material"] = material_json(resolved);
      if (out.contains("effect") && out["effect"].is_object()) {
        auto& effect = out["effect"];
        effect["twoSided"] = resolved.two_sided;
        effect["alphaBlend"] = resolved.alpha_mode == fo4::material::AlphaMode::blend;
        effect["alphaSrcBlend"] = static_cast<std::uint32_t>(resolved.blend_src);
        effect["alphaDstBlend"] = static_cast<std::uint32_t>(resolved.blend_dst);
      }
    }
  } catch (const std::exception&) {
    return;
  }
}

json shape_draw_json(const radicle_nif& nif, const nif::GeometryShape& shape, const radicle_assets* assets) {
  const auto& file = nif.file;
  json textures = json::array();
  for (const auto& slot : shape.textures)
    textures.push_back({{"slot", slot.slot}, {"path", slot.path}});
  if (textures.empty() && shape.effect && !shape.effect->source_texture.empty()) {
    textures.push_back({{"slot", 0}, {"path", shape.effect->source_texture}});
  }
  json out{{"block", shape.block},
           {"name", shape.name},
           {"verts", float_array(shape.verts)},
           {"tris", shape.tris},
           {"normals", float_array(shape.normals)},
           {"uvs", float_array(shape.uvs)},
           {"textures", std::move(textures)},
           {"skinned", shape.skinned},
           {"shaderType", shape.shader_kind}};
  if (!shape.material.empty())
    out["shader"] = shape.material;
  if (!shape.uvs2.empty())
    out["uvs2"] = float_array(shape.uvs2);
  const auto draw = shader_draw(file, shape.shader_ref);
  if (!shape.colors.empty() && draw.vertex_colors)
    out["vertexColors"] = float_array(shape.colors);
  if (draw.texture_clamp)
    out["textureClamp"] = *draw.texture_clamp;
  if (shape.billboard) {
    out["billboard"] = true;
    out["billboardMode"] = shape.billboard_mode;
    out["world"] = nif::transform_column_major(shape.world);
  }
  if (shape.effect) {
    out["effectShader"] = true;
    out["effect"] = effect_json(*shape.effect, shape.alpha);
  }
  if (nif::is_material_path(shape.material)) {
    out["bgsmPath"] = shape.material;
    if (assets != nullptr) add_material(out, nif, shape, *assets);
  }
  return out;
}

json geometry_json(const radicle_nif& nif, const radicle_assets* assets) {
  const auto report = nif::geometry_nif(nif.file);
  json shapes = json::array();
  std::vector<const nif::GeometryShape*> markers;
  for (const auto& shape : report.shapes) {
    if (nif::is_editor_marker_name(shape.name)) {
      markers.push_back(&shape);
    } else if (!shape.hidden) {
      shapes.push_back(shape_draw_json(nif, shape, assets));
    }
  }
  json out{{"fo4", report.fo4}, {"fileVersion", nif.file.version()}, {"userVersion", nif.file.user_version()}};
  if (shapes.empty() && !markers.empty()) {
    json only = json::array();
    for (const auto* shape : markers)
      only.push_back(shape_draw_json(nif, *shape, assets));
    out["editorOnly"] = true;
    out["markerShapes"] = std::move(only);
  }
  out["shapes"] = std::move(shapes);
  return out;
}

template <typename Build>
radicle_status reply_json(const radicle_nif* handle, uint8_t** out_json, size_t* out_size, Build build) {
  clear_error();
  if (out_json) *out_json = nullptr;
  if (out_size) *out_size = 0;
  if (!handle || !out_json || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif, out_json and out_size are required");
  }
  return guard_exceptions("unknown exception while reporting on a NIF",
                          [&] { return copy_json(build(), out_json, out_size); });
}

}  // namespace

extern "C" {

radicle_status radicle_nif_geometry_json_with_assets(const radicle_nif* nif,
                                                     const radicle_assets* assets,
                                                     uint8_t** out_json,
                                                     size_t* out_size) {
  return reply_json(nif, out_json, out_size, [&] { return geometry_json(*nif, assets); });
}

radicle_status radicle_nif_geometry_json(const radicle_nif* nif, uint8_t** out_json, size_t* out_size) {
  return reply_json(nif, out_json, out_size, [&] { return geometry_json(*nif, nullptr); });
}

radicle_status radicle_nif_describe_json(const radicle_nif* nif, uint8_t** out_json, size_t* out_size) {
  return reply_json(nif, out_json, out_size, [&] { return tree_json(fo4::nif::describe_nif(nif->file)); });
}

radicle_status radicle_nif_collision_report_json(const radicle_nif* nif, uint8_t** out_json, size_t* out_size) {
  return reply_json(nif, out_json, out_size, [&] { return collision_report_json(*nif); });
}

radicle_status radicle_nif_controller_keys_json(const radicle_nif* nif,
                                                uint32_t block,
                                                uint8_t** out_json,
                                                size_t* out_size) {
  return reply_json(nif, out_json, out_size, [&] { return controller_keys_json(nif->file, block); });
}

radicle_status radicle_nif_skin_influences_json(const radicle_nif* nif,
                                                uint32_t block,
                                                uint32_t vertex,
                                                uint8_t** out_json,
                                                size_t* out_size) {
  return reply_json(nif, out_json, out_size, [&] { return influences_json(nif->file, block, vertex); });
}

radicle_status radicle_nif_skin_influenced_by_json(const radicle_nif* nif,
                                                   uint32_t block,
                                                   int32_t bone,
                                                   float minimum,
                                                   uint8_t** out_json,
                                                   size_t* out_size) {
  return reply_json(nif, out_json, out_size, [&] { return influenced_by_json(nif->file, block, bone, minimum); });
}

radicle_status radicle_nif_skin_report_json(const radicle_nif* nif,
                                            uint32_t block,
                                            uint8_t** out_json,
                                            size_t* out_size) {
  return reply_json(nif, out_json, out_size, [&] { return skin_report_json(nif->file, block); });
}

radicle_status radicle_nif_skin_binding_json(const radicle_nif* nif,
                                             const uint32_t* block,
                                             const char* skeleton_hkx_path,
                                             const char* skeleton_nif_path,
                                             uint8_t** out_json,
                                             size_t* out_size) {
  if (!skeleton_hkx_path || !*skeleton_hkx_path) {
    clear_error();
    if (out_json) *out_json = nullptr;
    if (out_size) *out_size = 0;
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "skeleton_hkx_path is required");
  }
  const auto wanted = block ? std::optional<std::uint32_t>(*block) : std::nullopt;
  return reply_json(nif, out_json, out_size, [&] {
    return skin_binding_json(nif->file, wanted, skeleton_hkx_path, skeleton_nif_path);
  });
}

}
