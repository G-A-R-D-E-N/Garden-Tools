#include "c_api_forms_internal.hpp"
#include "fo4/c_api_npc_visual.h"
#include "fo4/forms/facegen_export.hpp"
#include "fo4/forms/npc_visual.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using namespace radicle_c_forms_detail;

struct NpcVisualHolder {
  radicle_npc_visual view{};
  TextStore text;
  std::vector<radicle_npc_visual_part> parts;
  std::vector<const char*> stubs;
};

struct ArmorAddonsHolder {
  radicle_armor_addons view{};
  TextStore text;
  std::vector<radicle_npc_visual_part> parts;
  std::vector<const char*> stubs;
};

struct HeadPartStorage {
  std::vector<radicle_form_key> extra_parts;
  std::vector<radicle_head_part_tri> tri_parts;
};

struct RaceFaceGenHolder {
  radicle_race_facegen view{};
  TextStore text;
  std::vector<std::vector<const char*>> tint_masks;
  std::vector<std::vector<radicle_race_tint_template_color>> tint_colors;
  std::vector<radicle_race_tint_layer> tint_layers;
  std::vector<std::vector<radicle_race_morph_preset>> morph_presets;
  std::vector<std::vector<uint32_t>> morph_slider_indices;
  std::vector<radicle_race_morph_group> morph_groups;
  std::vector<radicle_race_morph_slider> morph_sliders;
  std::vector<radicle_race_face_morph_region> face_morph_regions;
  std::vector<HeadPartStorage> head_part_storage;
  std::vector<radicle_head_part> default_head_parts;
  std::vector<const char*> stubs;
};

struct FaceGenExportHolder {
  radicle_facegen_export view{};
  fo4::forms::FaceGenExport data;
  std::vector<radicle_facegen_file> files;
  std::vector<const char*> notes;
};

struct NpcFaceGenHolder {
  radicle_npc_facegen view{};
  TextStore text;
  std::vector<HeadPartStorage> head_part_storage;
  std::vector<radicle_head_part> head_parts;
  std::vector<radicle_npc_tint_layer> tint_layers;
  std::vector<radicle_npc_face_bone_morph> face_bone_morphs;
  std::vector<radicle_npc_morph_slider_weight> morph_sliders;
  std::vector<const char*> stubs;
};

radicle_color_form fill_color_form(const radicle_env& env,
                                   TextStore& text,
                                   const fo4::forms::ColorForm& data) {
  radicle_color_form out{};
  out.form_key = to_c_key(env, data.form_key);
  out.editor_id = text.keep(std::string_view(data.editor_id));
  out.flags = data.flags;
  out.raw_color = data.raw_color;
  std::copy(data.rgba.begin(), data.rgba.end(), out.rgba);
  out.remapping_index = data.remapping_index;
  return out;
}

radicle_head_part fill_head_part(const radicle_env& env,
                                 TextStore& text,
                                 HeadPartStorage& storage,
                                 const fo4::forms::HeadPart& data) {
  radicle_head_part out{};
  out.form_key = to_c_key(env, data.form_key);
  out.editor_id = text.keep(std::string_view(data.editor_id));
  out.model_entry = text.keep(std::string_view(data.model_entry));
  out.flags = data.flags;
  out.part_type = data.part_type;
  out.has_texture_set = static_cast<uint8_t>(data.texture_set ? 1 : 0);
  out.texture_set = to_c_key(env, data.texture_set);
  out.has_material_swap = static_cast<uint8_t>(data.material_swap ? 1 : 0);
  out.material_swap = to_c_key(env, data.material_swap);
  out.has_color = static_cast<uint8_t>(data.color ? 1 : 0);
  out.color = to_c_key(env, data.color);
  out.has_valid_races = static_cast<uint8_t>(data.valid_races ? 1 : 0);
  out.valid_races = to_c_key(env, data.valid_races);
  storage.extra_parts.reserve(data.extra_parts.size());
  for (const auto& extra : data.extra_parts) {
    storage.extra_parts.push_back(to_c_key(env, extra));
  }
  storage.tri_parts.reserve(data.tri_parts.size());
  for (const auto& tri : data.tri_parts) {
    radicle_head_part_tri item{};
    item.part_type = tri.part_type;
    item.mesh_entry = text.keep(std::string_view(tri.mesh_entry));
    storage.tri_parts.push_back(item);
  }
  out.extra_parts = storage.extra_parts.empty() ? nullptr : storage.extra_parts.data();
  out.extra_part_count = storage.extra_parts.size();
  out.tri_parts = storage.tri_parts.empty() ? nullptr : storage.tri_parts.data();
  out.tri_part_count = storage.tri_parts.size();
  return out;
}

}  // namespace

extern "C" {

radicle_status radicle_npc_visual_decode_ex(const radicle_env* env,
                                           const radicle_record* npc,
                                           const radicle_npc_visual_options* options,
                                           radicle_npc_visual** out_visual) {
  clear_error();
  if (out_visual != nullptr) *out_visual = nullptr;
  if (const auto status = require_env_record(env, npc, out_visual); status != RADICLE_STATUS_OK) return status;
  const auto& ref = *to_ref(npc);
  if (ref.record->header.signature != fo4::Signature::from_string("NPC_")) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not an NPC_");
  }
  return guarded("unknown exception while decoding the NPC_ visual plan", [&] {
    try {
      fo4::forms::NpcVisualOptions settings;
      if (options != nullptr) {
        // Invariant: the caller must zero the reserved bytes, so stale memory cannot change the plan.
        if (options->has_level > 1) {
          return fail(RADICLE_STATUS_INVALID_ARGUMENT, "has_level must be 0 or 1");
        }
        if (options->reserved[0] != 0 || options->reserved[1] != 0 || options->reserved[2] != 0) {
          return fail(RADICLE_STATUS_INVALID_ARGUMENT, "reserved bytes must be zero");
        }
        if (options->has_level != 0) {
          if (options->level == 0 || options->level > 0xFFFFu) {
            return fail(RADICLE_STATUS_INVALID_ARGUMENT, "level must be between 1 and 65535");
          }
          settings.level = static_cast<std::uint16_t>(options->level);
        }
        settings.seed = options->seed;
      }
      const auto data = fo4::forms::decode_npc_visual(env->value, ref, settings);
      auto holder = std::make_unique<NpcVisualHolder>();
      auto& view = holder->view;
      view.npc = to_c_key(*env, data.npc);
      view.race = to_c_key(*env, data.race);
      view.has_race = static_cast<uint8_t>(data.race ? 1 : 0);
      view.race_editor_id = holder->text.keep(data.race_editor_id);
      view.female = static_cast<uint8_t>(data.female ? 1 : 0);
      view.seed_dependent = static_cast<uint8_t>(data.seed_dependent ? 1 : 0);
      if (data.skin_tint) {
        view.has_skin_tint = 1;
        std::copy(data.skin_tint->begin(), data.skin_tint->end(), view.skin_tint);
      }
      view.skeleton_hkx_entry = holder->text.keep(data.skeleton_hkx_entry);
      view.idle_clip_entry = holder->text.keep(data.idle_clip_entry);
      for (const auto& part : data.parts) {
        radicle_npc_visual_part item{};
        item.mesh_entry = holder->text.keep(std::string_view(part.mesh_entry));
        item.biped_slots = part.biped_slots;
        item.source = static_cast<uint8_t>(part.source);
        holder->parts.push_back(item);
      }
      for (const auto& stub : data.stubs) holder->stubs.push_back(holder->text.keep(std::string_view(stub)));
      view.parts = holder->parts.empty() ? nullptr : holder->parts.data();
      view.part_count = holder->parts.size();
      view.stubs = holder->stubs.empty() ? nullptr : holder->stubs.data();
      view.stub_count = holder->stubs.size();
      view.internal = holder.get();
      *out_visual = &holder.release()->view;
      return RADICLE_STATUS_OK;
    } catch (const fo4::forms::NpcVisualError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

void radicle_npc_visual_free(radicle_npc_visual* visual) {
  clear_error();
  if (visual == nullptr) return;
  delete static_cast<NpcVisualHolder*>(visual->internal);
}

radicle_status radicle_armor_addons_decode(const radicle_env* env,
                                           const radicle_record* armor,
                                           radicle_form_key race,
                                           uint8_t female,
                                           uint8_t first_person,
                                           radicle_armor_addons** out_addons) {
  clear_error();
  if (out_addons != nullptr) *out_addons = nullptr;
  if (const auto status = require_env_record(env, armor, out_addons); status != RADICLE_STATUS_OK) return status;
  const auto& ref = *to_ref(armor);
  if (ref.record->header.signature != fo4::Signature::from_string("ARMO")) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not an ARMO");
  }
  const auto race_key = to_form_key(race);
  if (!race_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid race key is required");
  if (female > 1 || first_person > 1) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "female and first_person must be 0 or 1");
  }
  return guarded("unknown exception while decoding the armor addons", [&] {
    try {
      const auto data =
          fo4::forms::decode_armor_addons(env->value, ref, *race_key, female != 0, first_person != 0);
      auto holder = std::make_unique<ArmorAddonsHolder>();
      for (const auto& part : data.parts) {
        radicle_npc_visual_part item{};
        item.mesh_entry = holder->text.keep(std::string_view(part.mesh_entry));
        item.biped_slots = part.biped_slots;
        item.source = static_cast<uint8_t>(part.source);
        holder->parts.push_back(item);
      }
      for (const auto& stub : data.stubs) holder->stubs.push_back(holder->text.keep(std::string_view(stub)));
      auto& view = holder->view;
      view.parts = holder->parts.empty() ? nullptr : holder->parts.data();
      view.part_count = holder->parts.size();
      view.matched_slots = data.matched_slots;
      view.stubs = holder->stubs.empty() ? nullptr : holder->stubs.data();
      view.stub_count = holder->stubs.size();
      view.internal = holder.get();
      *out_addons = &holder.release()->view;
      return RADICLE_STATUS_OK;
    } catch (const fo4::forms::NpcVisualError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

void radicle_armor_addons_free(radicle_armor_addons* addons) {
  clear_error();
  if (addons == nullptr) return;
  delete static_cast<ArmorAddonsHolder*>(addons->internal);
}

radicle_status radicle_armor_biped_slots_decode(const radicle_env* env,
                                                const radicle_record* armor,
                                                radicle_armor_biped_slots* out_slots) {
  clear_error();
  if (out_slots != nullptr) *out_slots = radicle_armor_biped_slots{};
  if (const auto status = require_env_record(env, armor, out_slots); status != RADICLE_STATUS_OK) return status;
  const auto& ref = *to_ref(armor);
  if (ref.record->header.signature != fo4::Signature::from_string("ARMO")) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not an ARMO");
  }
  return guarded("unknown exception while decoding the armor BOD2 slots", [&] {
    try {
      const auto data = fo4::forms::decode_armor_biped_slots(ref);
      out_slots->has_bod2 = static_cast<uint8_t>(data.has_bod2 ? 1 : 0);
      out_slots->has_armor_type = static_cast<uint8_t>(data.has_armor_type ? 1 : 0);
      out_slots->first_person_flags = data.first_person_flags;
      out_slots->armor_type = data.armor_type;
      return RADICLE_STATUS_OK;
    } catch (const fo4::forms::NpcVisualError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

radicle_status radicle_race_facegen_decode(const radicle_env* env,
                                           const radicle_record* race,
                                           uint8_t female,
                                           radicle_race_facegen** out_facegen) {
  clear_error();
  if (out_facegen != nullptr) *out_facegen = nullptr;
  if (const auto status = require_env_record(env, race, out_facegen); status != RADICLE_STATUS_OK) return status;
  const auto& ref = *to_ref(race);
  if (ref.record->header.signature != fo4::Signature::from_string("RACE")) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not a RACE");
  }
  if (female > 1) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "female must be 0 or 1");
  }
  return guarded("unknown exception while decoding the RACE facegen data", [&] {
    try {
      const auto data = fo4::forms::decode_race_facegen(env->value, ref, female != 0);
      auto holder = std::make_unique<RaceFaceGenHolder>();
      auto& view = holder->view;
      view.race = to_c_key(*env, data.race);
      view.race_editor_id = holder->text.keep(data.race_editor_id);
      view.female = static_cast<uint8_t>(data.female ? 1 : 0);
      if (data.default_hair_color) {
        view.has_default_hair_color = 1;
        view.default_hair_color = fill_color_form(*env, holder->text, *data.default_hair_color);
      }

      holder->tint_masks.resize(data.tint_layers.size());
      holder->tint_colors.resize(data.tint_layers.size());
      holder->tint_layers.reserve(data.tint_layers.size());
      for (std::size_t i = 0; i < data.tint_layers.size(); ++i) {
        const auto& src = data.tint_layers[i];
        auto& masks = holder->tint_masks[i];
        for (const auto& mask : src.mask_textures) {
          masks.push_back(holder->text.keep(std::string_view(mask)));
        }
        auto& colors = holder->tint_colors[i];
        colors.reserve(src.template_colors.size());
        for (const auto& tc : src.template_colors) {
          radicle_race_tint_template_color item{};
          item.has_color_form = static_cast<uint8_t>(tc.color_form ? 1 : 0);
          item.color_form = to_c_key(*env, tc.color_form);
          std::copy(tc.rgba.begin(), tc.rgba.end(), item.rgba);
          item.color_flags = tc.color_flags;
          item.remapping_index = tc.remapping_index;
          item.alpha = tc.alpha;
          item.template_index = tc.template_index;
          item.blend_op = tc.blend_op;
          colors.push_back(item);
        }
        radicle_race_tint_layer item{};
        item.slot = src.slot;
        item.index = src.index;
        item.flags = src.flags;
        item.blend_op = src.blend_op;
        item.default_value = src.default_value;
        item.category_index = src.category_index;
        item.female = static_cast<uint8_t>(src.female ? 1 : 0);
        item.group_name = holder->text.keep(std::string_view(src.group_name));
        item.group_name_string_id = src.group_name_string_id;
        item.mask_textures = masks.empty() ? nullptr : masks.data();
        item.mask_texture_count = masks.size();
        item.template_colors = colors.empty() ? nullptr : colors.data();
        item.template_color_count = colors.size();
        holder->tint_layers.push_back(item);
      }

      holder->morph_presets.resize(data.morph_groups.size());
      holder->morph_slider_indices.resize(data.morph_groups.size());
      holder->morph_groups.reserve(data.morph_groups.size());
      for (std::size_t i = 0; i < data.morph_groups.size(); ++i) {
        const auto& src = data.morph_groups[i];
        auto& presets = holder->morph_presets[i];
        presets.reserve(src.presets.size());
        for (const auto& p : src.presets) {
          radicle_race_morph_preset item{};
          item.index = p.index;
          item.name = holder->text.keep(std::string_view(p.name));
          item.name_string_id = p.name_string_id;
          item.morph_name = holder->text.keep(std::string_view(p.morph_name));
          item.has_texture_set = static_cast<uint8_t>(p.texture_set ? 1 : 0);
          item.texture_set = to_c_key(*env, p.texture_set);
          item.playable = static_cast<uint8_t>(p.playable ? 1 : 0);
          presets.push_back(item);
        }
        holder->morph_slider_indices[i] = src.slider_indices;
        auto& indices = holder->morph_slider_indices[i];
        radicle_race_morph_group group{};
        group.name = holder->text.keep(std::string_view(src.name));
        group.mask_index = src.mask_index;
        group.female = static_cast<uint8_t>(src.female ? 1 : 0);
        group.presets = presets.empty() ? nullptr : presets.data();
        group.preset_count = presets.size();
        group.slider_indices = indices.empty() ? nullptr : indices.data();
        group.slider_index_count = indices.size();
        holder->morph_groups.push_back(group);
      }

      holder->morph_sliders.reserve(data.morph_sliders.size());
      for (const auto& src : data.morph_sliders) {
        radicle_race_morph_slider item{};
        item.id = src.id;
        item.min_morph_name = holder->text.keep(std::string_view(src.min_morph_name));
        item.max_morph_name = holder->text.keep(std::string_view(src.max_morph_name));
        item.female = static_cast<uint8_t>(src.female ? 1 : 0);
        holder->morph_sliders.push_back(item);
      }

      holder->face_morph_regions.reserve(data.face_morph_regions.size());
      for (const auto& src : data.face_morph_regions) {
        radicle_race_face_morph_region item{};
        item.index = src.index;
        item.name = holder->text.keep(std::string_view(src.name));
        item.name_string_id = src.name_string_id;
        item.female = static_cast<uint8_t>(src.female ? 1 : 0);
        holder->face_morph_regions.push_back(item);
      }

      holder->head_part_storage.resize(data.default_head_parts.size());
      holder->default_head_parts.reserve(data.default_head_parts.size());
      for (std::size_t i = 0; i < data.default_head_parts.size(); ++i) {
        holder->default_head_parts.push_back(
            fill_head_part(*env, holder->text, holder->head_part_storage[i], data.default_head_parts[i]));
      }

      for (const auto& stub : data.stubs) {
        holder->stubs.push_back(holder->text.keep(std::string_view(stub)));
      }

      view.tint_layers = holder->tint_layers.empty() ? nullptr : holder->tint_layers.data();
      view.tint_layer_count = holder->tint_layers.size();
      view.morph_groups = holder->morph_groups.empty() ? nullptr : holder->morph_groups.data();
      view.morph_group_count = holder->morph_groups.size();
      view.morph_sliders = holder->morph_sliders.empty() ? nullptr : holder->morph_sliders.data();
      view.morph_slider_count = holder->morph_sliders.size();
      view.face_morph_regions = holder->face_morph_regions.empty() ? nullptr : holder->face_morph_regions.data();
      view.face_morph_region_count = holder->face_morph_regions.size();
      view.default_head_parts = holder->default_head_parts.empty() ? nullptr : holder->default_head_parts.data();
      view.default_head_part_count = holder->default_head_parts.size();
      view.stubs = holder->stubs.empty() ? nullptr : holder->stubs.data();
      view.stub_count = holder->stubs.size();
      view.internal = holder.get();
      *out_facegen = &holder.release()->view;
      return RADICLE_STATUS_OK;
    } catch (const fo4::forms::NpcVisualError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

void radicle_race_facegen_free(radicle_race_facegen* facegen) {
  clear_error();
  if (facegen == nullptr) return;
  delete static_cast<RaceFaceGenHolder*>(facegen->internal);
}

radicle_status radicle_npc_facegen_decode_ex(const radicle_env* env,
                                             const radicle_record* npc,
                                             const radicle_npc_visual_options* options,
                                             radicle_npc_facegen** out_facegen) {
  clear_error();
  if (out_facegen != nullptr) *out_facegen = nullptr;
  if (const auto status = require_env_record(env, npc, out_facegen); status != RADICLE_STATUS_OK) return status;
  const auto& ref = *to_ref(npc);
  if (ref.record->header.signature != fo4::Signature::from_string("NPC_")) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not an NPC_");
  }
  return guarded("unknown exception while decoding the NPC_ facegen data", [&] {
    try {
      fo4::forms::NpcVisualOptions settings;
      if (options != nullptr) {
        if (options->has_level > 1) {
          return fail(RADICLE_STATUS_INVALID_ARGUMENT, "has_level must be 0 or 1");
        }
        if (options->reserved[0] != 0 || options->reserved[1] != 0 || options->reserved[2] != 0) {
          return fail(RADICLE_STATUS_INVALID_ARGUMENT, "reserved bytes must be zero");
        }
        if (options->has_level != 0) {
          if (options->level == 0 || options->level > 0xFFFFu) {
            return fail(RADICLE_STATUS_INVALID_ARGUMENT, "level must be between 1 and 65535");
          }
          settings.level = static_cast<std::uint16_t>(options->level);
        }
        settings.seed = options->seed;
      }
      const auto data = fo4::forms::decode_npc_facegen(env->value, ref, settings);
      auto holder = std::make_unique<NpcFaceGenHolder>();
      auto& view = holder->view;
      view.npc = to_c_key(*env, data.npc);
      view.race = to_c_key(*env, data.race);
      view.has_race = static_cast<uint8_t>(data.race ? 1 : 0);
      view.race_editor_id = holder->text.keep(data.race_editor_id);
      view.female = static_cast<uint8_t>(data.female ? 1 : 0);
      view.seed_dependent = static_cast<uint8_t>(data.seed_dependent ? 1 : 0);
      if (data.skin_tint) {
        view.has_skin_tint = 1;
        std::copy(data.skin_tint->begin(), data.skin_tint->end(), view.skin_tint);
      }
      if (data.hair_color) {
        view.has_hair_color = 1;
        view.hair_color = fill_color_form(*env, holder->text, *data.hair_color);
      }
      if (data.facial_hair_color) {
        view.has_facial_hair_color = 1;
        view.facial_hair_color = fill_color_form(*env, holder->text, *data.facial_hair_color);
      }
      if (data.facial_morph_intensity) {
        view.has_facial_morph_intensity = 1;
        view.facial_morph_intensity = *data.facial_morph_intensity;
      }
      if (data.body_morph_regions) {
        view.has_body_morph_regions = 1;
        std::copy(data.body_morph_regions->begin(), data.body_morph_regions->end(), view.body_morph_regions);
      }

      holder->head_part_storage.resize(data.head_parts.size());
      holder->head_parts.reserve(data.head_parts.size());
      for (std::size_t i = 0; i < data.head_parts.size(); ++i) {
        holder->head_parts.push_back(
            fill_head_part(*env, holder->text, holder->head_part_storage[i], data.head_parts[i]));
      }

      holder->tint_layers.reserve(data.tint_layers.size());
      for (const auto& src : data.tint_layers) {
        radicle_npc_tint_layer item{};
        item.data_type = src.data_type;
        item.index = src.index;
        item.value = src.value;
        item.has_color = static_cast<uint8_t>(src.has_color ? 1 : 0);
        std::copy(src.color.begin(), src.color.end(), item.color);
        item.has_template_color_index = static_cast<uint8_t>(src.has_template_color_index ? 1 : 0);
        item.template_color_index = src.template_color_index;
        item.resolved_from_race = static_cast<uint8_t>(src.resolved_from_race ? 1 : 0);
        item.slot = src.slot;
        item.flags = src.flags;
        item.blend_op = src.blend_op;
        item.group_name = holder->text.keep(std::string_view(src.group_name));
        item.group_name_string_id = src.group_name_string_id;
        item.mask_texture = holder->text.keep(std::string_view(src.mask_texture));
        holder->tint_layers.push_back(item);
      }

      holder->face_bone_morphs.reserve(data.face_bone_morphs.size());
      for (const auto& src : data.face_bone_morphs) {
        radicle_npc_face_bone_morph item{};
        item.region_index = src.region_index;
        std::copy(src.position.begin(), src.position.end(), item.position);
        std::copy(src.rotation.begin(), src.rotation.end(), item.rotation);
        item.scale = src.scale;
        item.region_name = holder->text.keep(std::string_view(src.region_name));
        item.region_name_string_id = src.region_name_string_id;
        holder->face_bone_morphs.push_back(item);
      }

      holder->morph_sliders.reserve(data.morph_sliders.size());
      for (const auto& src : data.morph_sliders) {
        radicle_npc_morph_slider_weight item{};
        item.key = src.key;
        item.value = src.value;
        item.tri_morph_name = holder->text.keep(std::string_view(src.tri_morph_name));
        item.tri_weight = src.tri_weight;
        item.preset_name = holder->text.keep(std::string_view(src.preset_name));
        item.preset_name_string_id = src.preset_name_string_id;
        holder->morph_sliders.push_back(item);
      }

      for (const auto& stub : data.stubs) {
        holder->stubs.push_back(holder->text.keep(std::string_view(stub)));
      }

      view.head_parts = holder->head_parts.empty() ? nullptr : holder->head_parts.data();
      view.head_part_count = holder->head_parts.size();
      view.tint_layers = holder->tint_layers.empty() ? nullptr : holder->tint_layers.data();
      view.tint_layer_count = holder->tint_layers.size();
      view.face_bone_morphs = holder->face_bone_morphs.empty() ? nullptr : holder->face_bone_morphs.data();
      view.face_bone_morph_count = holder->face_bone_morphs.size();
      view.morph_sliders = holder->morph_sliders.empty() ? nullptr : holder->morph_sliders.data();
      view.morph_slider_count = holder->morph_sliders.size();
      view.stubs = holder->stubs.empty() ? nullptr : holder->stubs.data();
      view.stub_count = holder->stubs.size();
      view.internal = holder.get();
      *out_facegen = &holder.release()->view;
      return RADICLE_STATUS_OK;
    } catch (const fo4::forms::NpcVisualError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

void radicle_npc_facegen_free(radicle_npc_facegen* facegen) {
  clear_error();
  if (facegen == nullptr) return;
  delete static_cast<NpcFaceGenHolder*>(facegen->internal);
}

radicle_status radicle_npc_facegen_export(const radicle_env* env,
                                          const radicle_assets* assets,
                                          const radicle_record* npc,
                                          radicle_facegen_export** out_export) {
  clear_error();
  if (out_export != nullptr) *out_export = nullptr;
  if (const auto status = require_env_record(env, npc, out_export); status != RADICLE_STATUS_OK) return status;
  if (assets == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "assets are required");
  const auto& ref = *to_ref(npc);
  if (ref.record->header.signature != fo4::Signature::from_string("NPC_")) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not an NPC_");
  }
  return guarded("unknown exception while exporting the NPC_ facegen", [&] {
    try {
      auto holder = std::make_unique<FaceGenExportHolder>();
      holder->data = fo4::forms::export_npc_facegen(env->value, ref, assets->value);
      for (const auto& file : holder->data.files) {
        holder->files.push_back({file.path.c_str(), reinterpret_cast<const uint8_t*>(file.bytes.data()), file.bytes.size()});
      }
      for (const auto& note : holder->data.notes) holder->notes.push_back(note.c_str());
      auto& view = holder->view;
      view.files = holder->files.empty() ? nullptr : holder->files.data();
      view.file_count = holder->files.size();
      view.notes = holder->notes.empty() ? nullptr : holder->notes.data();
      view.note_count = holder->notes.size();
      view.internal = holder.get();
      *out_export = &holder.release()->view;
      return RADICLE_STATUS_OK;
    } catch (const fo4::forms::NpcVisualError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    } catch (const fo4::forms::FaceGenExportError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

void radicle_facegen_export_free(radicle_facegen_export* facegen_export) {
  clear_error();
  if (facegen_export == nullptr) return;
  delete static_cast<FaceGenExportHolder*>(facegen_export->internal);
}

radicle_status radicle_npc_facegen_state(const radicle_env* env,
                                         const radicle_assets* assets,
                                         const radicle_record* npc,
                                         uint8_t* out_state) {
  clear_error();
  if (const auto status = require_env_record(env, npc, out_state); status != RADICLE_STATUS_OK) return status;
  if (assets == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "assets are required");
  const auto& ref = *to_ref(npc);
  if (ref.record->header.signature != fo4::Signature::from_string("NPC_")) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not an NPC_");
  }
  return guarded("unknown exception while checking the NPC_ facegen", [&] {
    try {
      *out_state = static_cast<uint8_t>(fo4::forms::npc_facegen_state(env->value, ref, assets->value));
      return RADICLE_STATUS_OK;
    } catch (const fo4::forms::NpcVisualError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

}  // extern "C"
