#include "pbr_upgrade_internal.hpp"

#include "asset_file_read.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/material/material_file.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/nif/shader.hpp"
#include "fo4/nif/structure.hpp"

#include <algorithm>
#include <exception>
#include <set>
#include <span>
#include <utility>

namespace fo4::archive::pbr {
namespace {

constexpr std::string_view k_lighting_type = "BSLightingShaderProperty";
constexpr std::string_view k_env_flag = "Environment_Mapping";
constexpr std::size_t k_slot_count = 10;
constexpr std::size_t k_lighting_slot = 8;
constexpr std::size_t k_reflectance_slot = 9;

struct SetPlan {
  SurfaceTextures textures;
  std::vector<std::string> current;
};

bool has_flag(const std::vector<std::string>& names, std::string_view name) {
  return std::ranges::find(names, name) != names.end();
}

std::string slot_text(const std::vector<std::string>& textures, std::size_t slot) {
  if (slot >= textures.size()) return {};
  return std::string(material::text(textures[slot]));
}

std::optional<std::string> material_data_path(std::string_view name) {
  std::string path(name);
  std::ranges::replace(path, '\\', '/');
  const auto found = ("/" + lowered_data_path(path)).rfind("/materials/");
  if (found != std::string::npos) path.erase(0, found);
  return rooted_data_path(path, "materials");
}

bool uses_texture_prefix(const std::vector<std::string>& textures) {
  bool any = false;
  for (const std::size_t slot : {std::size_t{0}, std::size_t{1}, std::size_t{7}}) {
    const auto path = lowered_data_path(slot_text(textures, slot));
    if (path.empty()) continue;
    if (path.starts_with("textures/")) return true;
    any = true;
  }
  return !any;
}

std::string nif_texture_path(std::string_view texture, bool prefixed) {
  auto path = rooted_data_path(texture, "textures").value_or(std::string(texture));
  if (!prefixed) path.erase(0, std::string_view("textures/").size());
  std::ranges::replace(path, '/', '\\');
  return path;
}

material::PbrSurface inline_surface(const nif::LightingShader& shader, const std::vector<std::string>& flags) {
  material::PbrSurface surface;
  surface.diffuse = slot_text(shader.textures, 0);
  surface.smooth_spec = slot_text(shader.textures, 7);
  surface.envmap = slot_text(shader.textures, 4);
  surface.smoothness = shader.smoothness;
  surface.envmap_scale = shader.shader_type == static_cast<std::uint32_t>(nif::LightingMaterialType::EnvMap)
                             ? shader.env_map_scale
                             : 1.0F;
  surface.translucent = has_flag(flags, "Tree_Anim");
  surface.emissive_unmasked = has_flag(flags, "Own_Emit") && slot_text(shader.textures, 2).empty();
  return surface;
}

bool is_skin_or_grass(const std::vector<std::string>& flags) {
  return has_flag(flags, "Skin_Tint") || has_flag(flags, "Face") || has_flag(flags, "Hair") ||
         has_flag(flags, "Grass_Vertex_Lighting") || has_flag(flags, "Grass_Billboard");
}

bool can_take_slots(const nif::LightingShader& shader, std::vector<std::string>& notes) {
  if (shader.textures.size() < k_slot_count) {
    notes.push_back("a texture set has only " + std::to_string(shader.textures.size()) + " slots");
    return false;
  }
  if (!slot_text(shader.textures, k_reflectance_slot).empty()) {
    notes.push_back("a texture set already fills slot 9");
    return false;
  }
  return true;
}

}  // namespace

void Planner::plan_mesh(const std::filesystem::path& path, std::size_t folder, const std::string& data_path) {
  PlannedItem item;
  item.report.source = io::generic_utf8(path);
  std::vector<std::string> notes;
  try {
    const auto bytes = detail::read_file_u8(path);
    const auto mesh = nif::read_nif(std::as_bytes(std::span(bytes)));
    const auto block_count = static_cast<std::uint32_t>(mesh.blocks().size());
    std::map<std::uint32_t, SetPlan> sets;
    std::vector<std::string> inline_outputs;
    std::set<std::uint32_t> accepted;

    for (std::uint32_t block = 0; block < block_count; ++block) {
      if (mesh.blocks()[block].type != k_lighting_type) continue;
      const auto shader = nif::read_lighting_shader(mesh, block);
      if (shader.texture_set_ref < 0) continue;
      const auto flags = nif::shader_flag_names(shader.flags);
      if (has_flag(flags, "Menu_Screen") || has_flag(flags, "Pipboy_Screen")) {
        notes.push_back("a screen shader is left as it is");
        continue;
      }
      const std::string name(material::text(shader.name));
      const auto lowered = lowered_data_path(name);
      if (lowered.ends_with(".bgem")) continue;

      std::optional<SurfaceTextures> textures;
      if (lowered.ends_with(".bgsm")) {
        const auto material_path = material_data_path(name);
        if (!material_path) {
          notes.push_back("a material path leaves the Data folder: " + name);
          continue;
        }
        const auto index = plan_material(folder, *material_path, *material_path, {});
        if (items_[index].report.status != PbrStatus::ready) {
          notes.push_back(*material_path + ": " + items_[index].report.detail);
          continue;
        }
        item.needs.push_back(index);
        const bool env_map = shader.shader_type == static_cast<std::uint32_t>(nif::LightingMaterialType::EnvMap) ||
                             has_flag(flags, k_env_flag);
        if (!env_map) {
          notes.push_back("materials without envmap drive their textures, so their sets stay as they are");
          continue;
        }
        if (!can_take_slots(shader, notes)) continue;
        textures = material_textures(index);
      } else {
        if (!can_take_slots(shader, notes)) continue;
        if (is_skin_or_grass(flags)) {
          notes.push_back("skin, hair and grass shaders are not upgraded");
          continue;
        }
        if (slot_text(shader.textures, 0).empty()) continue;
        textures = plan_surface(folder, inline_surface(shader, flags), notes);
        inline_outputs.insert(inline_outputs.end(), textures->outputs.begin(), textures->outputs.end());
      }
      if (!textures) continue;
      accepted.insert(block);

      const auto set = static_cast<std::uint32_t>(shader.texture_set_ref);
      const auto [planned, fresh] = sets.try_emplace(set, SetPlan{*textures, shader.textures});
      if (!fresh && (planned->second.textures.lighting != textures->lighting ||
                     planned->second.textures.reflectance != textures->reflectance)) {
        notes.push_back("shaders sharing a texture set want different maps; the first one wins");
      }
    }

    for (std::uint32_t block = 0; block < block_count; ++block) {
      if (mesh.blocks()[block].type != k_lighting_type || accepted.contains(block)) continue;
      const auto shader = nif::read_lighting_shader(mesh, block);
      if (shader.texture_set_ref < 0 || sets.erase(static_cast<std::uint32_t>(shader.texture_set_ref)) == 0) continue;
      notes.push_back("a shader that is left as it is shares a texture set, so that set stays too");
    }

    std::vector<nif::Edit> edits;
    for (const auto& [set, plan] : sets) {
      const bool prefixed = uses_texture_prefix(plan.current);
      edits.push_back({set, "tex" + std::to_string(k_lighting_slot),
                       nif_texture_path(plan.textures.lighting, prefixed)});
      edits.push_back({set, "tex" + std::to_string(k_reflectance_slot),
                       nif_texture_path(plan.textures.reflectance, prefixed)});
      if (!slot_text(plan.current, 4).empty()) edits.push_back({set, "tex4", std::string{}});
    }
    std::vector<std::uint32_t> demote;
    for (std::uint32_t block = 0; block < block_count; ++block) {
      if (mesh.blocks()[block].type != k_lighting_type) continue;
      const auto shader = nif::read_lighting_shader(mesh, block);
      if (shader.texture_set_ref < 0 || !sets.contains(static_cast<std::uint32_t>(shader.texture_set_ref))) continue;
      auto flags = nif::shader_flag_names(shader.flags);
      if (std::erase(flags, std::string(k_env_flag)) != 0) edits.push_back({block, "shaderFlags", std::move(flags)});
      if (shader.shader_type == static_cast<std::uint32_t>(nif::LightingMaterialType::EnvMap)) demote.push_back(block);
    }

    if (edits.empty()) {
      item.report.status = PbrStatus::skipped;
      notes.insert(notes.begin(), "the mesh needs no change");
    } else {
      auto edited = nif::apply_edits(mesh, edits);
      if (!demote.empty()) edited = nif::demote_env_map_shaders(nif::read_nif(edited), demote);
      item.files.push_back(Output{data_path, std::move(edited)});
      item.textures = inline_outputs;
      item.report.outputs.push_back(data_path);
      item.report.outputs.insert(item.report.outputs.end(), inline_outputs.begin(), inline_outputs.end());
    }
  } catch (const std::exception& error) {
    item.report.status = PbrStatus::failed;
    notes.emplace_back(error.what());
  }
  item.report.detail = joined_notes(notes);
  items_.push_back(std::move(item));
}

}  // namespace fo4::archive::pbr
