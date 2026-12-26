#include "c_api_forms_internal.hpp"
#include "fo4/c_api_npc_visual.h"
#include "fo4/forms/facegen_export.hpp"
#include "fo4/forms/npc_visual.hpp"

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

struct ArmorRacesHolder {
  radicle_armor_races view{};
  TextStore text;
  std::vector<radicle_form_key> races;
};

struct ColorFormHolder {
  radicle_color_form_info view{};
  TextStore text;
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
  out.extra_parts = data_or_null(storage.extra_parts);
  out.extra_part_count = storage.extra_parts.size();
  out.tri_parts = data_or_null(storage.tri_parts);
  out.tri_part_count = storage.tri_parts.size();
  return out;
}

radicle_status parse_npc_options(const radicle_npc_visual_options* options,
                                 fo4::forms::NpcVisualOptions& settings) {
  if (options == nullptr) return RADICLE_STATUS_OK;
  // Invariant: the caller must zero the reserved bytes, so stale memory cannot change the plan.
  if (options->has_level > 1) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "has_level must be 0 or 1");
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
  return RADICLE_STATUS_OK;
}

void fill_visual_parts(TextStore& text,
                       const std::vector<fo4::forms::NpcVisualPart>& src_parts,
                       const std::vector<std::string>& src_stubs,
                       std::vector<radicle_npc_visual_part>& out_parts,
                       std::vector<const char*>& out_stubs) {
  for (const auto& part : src_parts) {
    radicle_npc_visual_part item{};
    item.mesh_entry = text.keep(std::string_view(part.mesh_entry));
    item.biped_slots = part.biped_slots;
    item.source = static_cast<uint8_t>(part.source);
    out_parts.push_back(item);
  }
  for (const auto& stub : src_stubs) out_stubs.push_back(text.keep(std::string_view(stub)));
}

radicle_status check_sig(const radicle_record* record, const char* sig, const char* err_msg) {
  if (to_ref(record)->record->header.signature != fo4::Signature::from_string(sig)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, err_msg);
  }
  return RADICLE_STATUS_OK;
}

template <typename Fn>
radicle_status catch_visual_error(Fn&& fn) {
  try {
    return fn();
  } catch (const fo4::forms::NpcVisualError& error) {
    return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
  } catch (const fo4::forms::FaceGenExportError& error) {
    return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
  }
}

}  // namespace

extern "C" {

radicle_status radicle_npc_visual_decode_ex(const radicle_env* env,
                                           const radicle_record* npc,
                                           const radicle_npc_visual_options* options,
                                           radicle_npc_visual** out_visual) {
  return guarded(env, npc, out_visual, "unknown exception while decoding the NPC_ visual plan",
                 [&](NpcVisualHolder& h) -> radicle_status {
    if (const auto s = check_sig(npc, "NPC_", "record is not an NPC_"); s != RADICLE_STATUS_OK) return s;
    return catch_visual_error([&] {
      fo4::forms::NpcVisualOptions settings;
      if (const auto s = parse_npc_options(options, settings); s != RADICLE_STATUS_OK) return s;
      const auto data = fo4::forms::decode_npc_visual(env->value, *to_ref(npc), settings);
      auto& view = h.view;
      view.npc = to_c_key(*env, data.npc);
      view.race = to_c_key(*env, data.race);
      view.has_race = static_cast<uint8_t>(data.race ? 1 : 0);
      view.race_editor_id = h.text.keep(data.race_editor_id);
      view.female = static_cast<uint8_t>(data.female ? 1 : 0);
      view.seed_dependent = static_cast<uint8_t>(data.seed_dependent ? 1 : 0);
      if (data.skin_tint) {
        view.has_skin_tint = 1;
        std::copy(data.skin_tint->begin(), data.skin_tint->end(), view.skin_tint);
      }
      view.skeleton_hkx_entry = h.text.keep(data.skeleton_hkx_entry);
      view.idle_clip_entry = h.text.keep(data.idle_clip_entry);
      fill_visual_parts(h.text, data.parts, data.stubs, h.parts, h.stubs);
      view.parts = data_or_null(h.parts);
      view.part_count = h.parts.size();
      view.stubs = data_or_null(h.stubs);
      view.stub_count = h.stubs.size();
      return RADICLE_STATUS_OK;
    });
  });
}

void radicle_npc_visual_free(radicle_npc_visual* visual) {
  clear_error();
  free_holder<NpcVisualHolder>(visual);
}

radicle_status radicle_armor_addons_decode(const radicle_env* env,
                                           const radicle_record* armor,
                                           radicle_form_key race,
                                           uint8_t female,
                                           uint8_t first_person,
                                           radicle_armor_addons** out_addons) {
  return guarded(env, armor, out_addons, "unknown exception while decoding the armor addons",
                 [&](ArmorAddonsHolder& h) -> radicle_status {
    if (const auto s = check_sig(armor, "ARMO", "record is not an ARMO"); s != RADICLE_STATUS_OK) return s;
    const auto race_key = to_form_key(race);
    if (!race_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid race key is required");
    if (female > 1 || first_person > 1) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "female and first_person must be 0 or 1");
    }
    return catch_visual_error([&] {
      const auto data =
          fo4::forms::decode_armor_addons(env->value, *to_ref(armor), *race_key, female != 0, first_person != 0);
      fill_visual_parts(h.text, data.parts, data.stubs, h.parts, h.stubs);
      auto& view = h.view;
      view.parts = data_or_null(h.parts);
      view.part_count = h.parts.size();
      view.matched_slots = data.matched_slots;
      view.stubs = data_or_null(h.stubs);
      view.stub_count = h.stubs.size();
      return RADICLE_STATUS_OK;
    });
  });
}

void radicle_armor_addons_free(radicle_armor_addons* addons) {
  clear_error();
  free_holder<ArmorAddonsHolder>(addons);
}

radicle_status radicle_armor_biped_slots_decode(const radicle_env* env,
                                                const radicle_record* armor,
                                                radicle_armor_biped_slots* out_slots) {
  return guarded(env, armor, out_slots, "unknown exception while decoding the armor BOD2 slots",
                 [&](radicle_armor_biped_slots& out) -> radicle_status {
    if (const auto s = check_sig(armor, "ARMO", "record is not an ARMO"); s != RADICLE_STATUS_OK) return s;
    return catch_visual_error([&] {
      const auto data = fo4::forms::decode_armor_biped_slots(*to_ref(armor));
      out.has_bod2 = static_cast<uint8_t>(data.has_bod2 ? 1 : 0);
      out.has_armor_type = static_cast<uint8_t>(data.has_armor_type ? 1 : 0);
      out.first_person_flags = data.first_person_flags;
      out.armor_type = data.armor_type;
      return RADICLE_STATUS_OK;
    });
  });
}

}  // extern "C"

namespace {

template <typename Data>
void fill_race_facegen_tint_layers(const radicle_env& env, const Data& data, RaceFaceGenHolder& h) {
  h.tint_masks.resize(data.tint_layers.size());
  h.tint_colors.resize(data.tint_layers.size());
  h.tint_layers.reserve(data.tint_layers.size());
  for (std::size_t i = 0; i < data.tint_layers.size(); ++i) {
    const auto& src = data.tint_layers[i];
    auto& masks = h.tint_masks[i];
    for (const auto& mask : src.mask_textures) {
      masks.push_back(h.text.keep(std::string_view(mask)));
    }
    auto& colors = h.tint_colors[i];
    colors.reserve(src.template_colors.size());
    for (const auto& tc : src.template_colors) {
      radicle_race_tint_template_color item{};
      item.has_color_form = static_cast<uint8_t>(tc.color_form ? 1 : 0);
      item.color_form = to_c_key(env, tc.color_form);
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
    item.group_name = h.text.keep(std::string_view(src.group_name));
    item.group_name_string_id = src.group_name_string_id;
    item.mask_textures = data_or_null(masks);
    item.mask_texture_count = masks.size();
    item.template_colors = data_or_null(colors);
    item.template_color_count = colors.size();
    h.tint_layers.push_back(item);
  }
}

}  // namespace

extern "C" {

radicle_status radicle_race_facegen_decode(const radicle_env* env,
                                           const radicle_record* race,
                                           uint8_t female,
                                           radicle_race_facegen** out_facegen) {
  return guarded(env, race, out_facegen, "unknown exception while decoding the RACE facegen data",
                 [&](RaceFaceGenHolder& h) -> radicle_status {
    if (const auto s = check_sig(race, "RACE", "record is not a RACE"); s != RADICLE_STATUS_OK) return s;
    if (female > 1) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "female must be 0 or 1");
    return catch_visual_error([&] {
      const auto data = fo4::forms::decode_race_facegen(env->value, *to_ref(race), female != 0);
      auto& view = h.view;
      view.race = to_c_key(*env, data.race);
      view.race_editor_id = h.text.keep(data.race_editor_id);
      view.female = static_cast<uint8_t>(data.female ? 1 : 0);
      if (data.default_hair_color) {
        view.has_default_hair_color = 1;
        view.default_hair_color = fill_color_form(*env, h.text, *data.default_hair_color);
      }
      fill_race_facegen_tint_layers(*env, data, h);

      h.morph_presets.resize(data.morph_groups.size());
      h.morph_slider_indices.resize(data.morph_groups.size());
      h.morph_groups.reserve(data.morph_groups.size());
      for (std::size_t i = 0; i < data.morph_groups.size(); ++i) {
        const auto& src = data.morph_groups[i];
        auto& presets = h.morph_presets[i];
        presets.reserve(src.presets.size());
        for (const auto& p : src.presets) {
          radicle_race_morph_preset item{};
          item.index = p.index;
          item.name = h.text.keep(std::string_view(p.name));
          item.name_string_id = p.name_string_id;
          item.morph_name = h.text.keep(std::string_view(p.morph_name));
          item.has_texture_set = static_cast<uint8_t>(p.texture_set ? 1 : 0);
          item.texture_set = to_c_key(*env, p.texture_set);
          item.playable = static_cast<uint8_t>(p.playable ? 1 : 0);
          presets.push_back(item);
        }
        h.morph_slider_indices[i] = src.slider_indices;
        auto& indices = h.morph_slider_indices[i];
        radicle_race_morph_group group{};
        group.name = h.text.keep(std::string_view(src.name));
        group.mask_index = src.mask_index;
        group.female = static_cast<uint8_t>(src.female ? 1 : 0);
        group.presets = data_or_null(presets);
        group.preset_count = presets.size();
        group.slider_indices = data_or_null(indices);
        group.slider_index_count = indices.size();
        h.morph_groups.push_back(group);
      }

      h.morph_sliders.reserve(data.morph_sliders.size());
      for (const auto& src : data.morph_sliders) {
        radicle_race_morph_slider item{};
        item.id = src.id;
        item.min_morph_name = h.text.keep(std::string_view(src.min_morph_name));
        item.max_morph_name = h.text.keep(std::string_view(src.max_morph_name));
        item.female = static_cast<uint8_t>(src.female ? 1 : 0);
        h.morph_sliders.push_back(item);
      }

      h.face_morph_regions.reserve(data.face_morph_regions.size());
      for (const auto& src : data.face_morph_regions) {
        radicle_race_face_morph_region item{};
        item.index = src.index;
        item.name = h.text.keep(std::string_view(src.name));
        item.name_string_id = src.name_string_id;
        item.female = static_cast<uint8_t>(src.female ? 1 : 0);
        h.face_morph_regions.push_back(item);
      }

      h.head_part_storage.resize(data.default_head_parts.size());
      h.default_head_parts.reserve(data.default_head_parts.size());
      for (std::size_t i = 0; i < data.default_head_parts.size(); ++i) {
        h.default_head_parts.push_back(
            fill_head_part(*env, h.text, h.head_part_storage[i], data.default_head_parts[i]));
      }
      for (const auto& stub : data.stubs) h.stubs.push_back(h.text.keep(std::string_view(stub)));

      view.tint_layers = data_or_null(h.tint_layers);
      view.tint_layer_count = h.tint_layers.size();
      view.morph_groups = data_or_null(h.morph_groups);
      view.morph_group_count = h.morph_groups.size();
      view.morph_sliders = data_or_null(h.morph_sliders);
      view.morph_slider_count = h.morph_sliders.size();
      view.face_morph_regions = data_or_null(h.face_morph_regions);
      view.face_morph_region_count = h.face_morph_regions.size();
      view.default_head_parts = data_or_null(h.default_head_parts);
      view.default_head_part_count = h.default_head_parts.size();
      view.stubs = data_or_null(h.stubs);
      view.stub_count = h.stubs.size();
      return RADICLE_STATUS_OK;
    });
  });
}

void radicle_race_facegen_free(radicle_race_facegen* facegen) {
  clear_error();
  free_holder<RaceFaceGenHolder>(facegen);
}

radicle_status radicle_npc_facegen_decode_ex(const radicle_env* env,
                                             const radicle_record* npc,
                                             const radicle_npc_visual_options* options,
                                             radicle_npc_facegen** out_facegen) {
  return guarded(env, npc, out_facegen, "unknown exception while decoding the NPC_ facegen data",
                 [&](NpcFaceGenHolder& h) -> radicle_status {
    if (const auto s = check_sig(npc, "NPC_", "record is not an NPC_"); s != RADICLE_STATUS_OK) return s;
    return catch_visual_error([&] {
      fo4::forms::NpcVisualOptions settings;
      if (const auto s = parse_npc_options(options, settings); s != RADICLE_STATUS_OK) return s;
      const auto data = fo4::forms::decode_npc_facegen(env->value, *to_ref(npc), settings);
      auto& view = h.view;
      view.npc = to_c_key(*env, data.npc);
      view.race = to_c_key(*env, data.race);
      view.has_race = static_cast<uint8_t>(data.race ? 1 : 0);
      view.race_editor_id = h.text.keep(data.race_editor_id);
      view.female = static_cast<uint8_t>(data.female ? 1 : 0);
      view.seed_dependent = static_cast<uint8_t>(data.seed_dependent ? 1 : 0);
      if (data.skin_tint) {
        view.has_skin_tint = 1;
        std::copy(data.skin_tint->begin(), data.skin_tint->end(), view.skin_tint);
      }
      if (data.hair_color) {
        view.has_hair_color = 1;
        view.hair_color = fill_color_form(*env, h.text, *data.hair_color);
      }
      if (data.facial_hair_color) {
        view.has_facial_hair_color = 1;
        view.facial_hair_color = fill_color_form(*env, h.text, *data.facial_hair_color);
      }
      if (data.facial_morph_intensity) {
        view.has_facial_morph_intensity = 1;
        view.facial_morph_intensity = *data.facial_morph_intensity;
      }
      if (data.body_morph_regions) {
        view.has_body_morph_regions = 1;
        std::copy(data.body_morph_regions->begin(), data.body_morph_regions->end(), view.body_morph_regions);
      }

      h.head_part_storage.resize(data.head_parts.size());
      h.head_parts.reserve(data.head_parts.size());
      for (std::size_t i = 0; i < data.head_parts.size(); ++i) {
        h.head_parts.push_back(fill_head_part(*env, h.text, h.head_part_storage[i], data.head_parts[i]));
      }

      h.tint_layers.reserve(data.tint_layers.size());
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
        item.group_name = h.text.keep(std::string_view(src.group_name));
        item.group_name_string_id = src.group_name_string_id;
        item.mask_texture = h.text.keep(std::string_view(src.mask_texture));
        h.tint_layers.push_back(item);
      }

      h.face_bone_morphs.reserve(data.face_bone_morphs.size());
      for (const auto& src : data.face_bone_morphs) {
        radicle_npc_face_bone_morph item{};
        item.region_index = src.region_index;
        std::copy(src.position.begin(), src.position.end(), item.position);
        std::copy(src.rotation.begin(), src.rotation.end(), item.rotation);
        item.scale = src.scale;
        item.region_name = h.text.keep(std::string_view(src.region_name));
        item.region_name_string_id = src.region_name_string_id;
        h.face_bone_morphs.push_back(item);
      }

      h.morph_sliders.reserve(data.morph_sliders.size());
      for (const auto& src : data.morph_sliders) {
        radicle_npc_morph_slider_weight item{};
        item.key = src.key;
        item.value = src.value;
        item.tri_morph_name = h.text.keep(std::string_view(src.tri_morph_name));
        item.tri_weight = src.tri_weight;
        item.preset_name = h.text.keep(std::string_view(src.preset_name));
        item.preset_name_string_id = src.preset_name_string_id;
        h.morph_sliders.push_back(item);
      }
      for (const auto& stub : data.stubs) h.stubs.push_back(h.text.keep(std::string_view(stub)));

      view.head_parts = data_or_null(h.head_parts);
      view.head_part_count = h.head_parts.size();
      view.tint_layers = data_or_null(h.tint_layers);
      view.tint_layer_count = h.tint_layers.size();
      view.face_bone_morphs = data_or_null(h.face_bone_morphs);
      view.face_bone_morph_count = h.face_bone_morphs.size();
      view.morph_sliders = data_or_null(h.morph_sliders);
      view.morph_slider_count = h.morph_sliders.size();
      view.stubs = data_or_null(h.stubs);
      view.stub_count = h.stubs.size();
      return RADICLE_STATUS_OK;
    });
  });
}

void radicle_npc_facegen_free(radicle_npc_facegen* facegen) {
  clear_error();
  free_holder<NpcFaceGenHolder>(facegen);
}

radicle_status radicle_npc_facegen_export(const radicle_env* env,
                                          const radicle_assets* assets,
                                          const radicle_record* npc,
                                          radicle_facegen_export** out_export) {
  return guarded(env, npc, out_export, "unknown exception while exporting the NPC_ facegen",
                 [&](FaceGenExportHolder& h) -> radicle_status {
    if (assets == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "assets are required");
    if (const auto s = check_sig(npc, "NPC_", "record is not an NPC_"); s != RADICLE_STATUS_OK) return s;
    return catch_visual_error([&] {
      h.data = fo4::forms::export_npc_facegen(env->value, *to_ref(npc), assets->value);
      for (const auto& file : h.data.files) {
        h.files.push_back({file.path.c_str(), reinterpret_cast<const uint8_t*>(file.bytes.data()), file.bytes.size()});
      }
      for (const auto& note : h.data.notes) h.notes.push_back(note.c_str());
      h.view.files = data_or_null(h.files);
      h.view.file_count = h.files.size();
      h.view.notes = data_or_null(h.notes);
      h.view.note_count = h.notes.size();
      return RADICLE_STATUS_OK;
    });
  });
}

void radicle_facegen_export_free(radicle_facegen_export* facegen_export) {
  clear_error();
  free_holder<FaceGenExportHolder>(facegen_export);
}

radicle_status radicle_npc_facegen_state(const radicle_env* env,
                                         const radicle_assets* assets,
                                         const radicle_record* npc,
                                         uint8_t* out_state) {
  return guarded(env, npc, out_state, "unknown exception while checking the NPC_ facegen",
                 [&](uint8_t& out) -> radicle_status {
    if (assets == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "assets are required");
    if (const auto s = check_sig(npc, "NPC_", "record is not an NPC_"); s != RADICLE_STATUS_OK) return s;
    return catch_visual_error([&] {
      out = static_cast<uint8_t>(fo4::forms::npc_facegen_state(env->value, *to_ref(npc), assets->value));
      return RADICLE_STATUS_OK;
    });
  });
}

radicle_status radicle_armor_races_decode(const radicle_env* env,
                                          const radicle_record* armor,
                                          radicle_armor_races** out_races) {
  return guarded(env, armor, out_races, "unknown exception while decoding armor races",
                 [&](ArmorRacesHolder& h) -> radicle_status {
    if (const auto s = check_sig(armor, "ARMO", "record is not an ARMO"); s != RADICLE_STATUS_OK) return s;
    const auto& ref = *to_ref(armor);
    const auto races = fo4::forms::decode_armor_races(env->value, ref);
    const auto default_race = fo4::forms::decode_armor_default_race(env->value, ref, races);
    h.races.reserve(races.size());
    for (const auto& race : races) {
      h.races.push_back(radicle_form_key{h.text.keep(race.owner().filename()), race.local().value()});
    }
    h.view.races = data_or_null(h.races);
    h.view.race_count = h.races.size();
    if (default_race.has_value()) {
      h.view.default_race =
          radicle_form_key{h.text.keep(default_race->owner().filename()), default_race->local().value()};
      h.view.has_default_race = 1;
    }
    return RADICLE_STATUS_OK;
  });
}

void radicle_armor_races_free(radicle_armor_races* races) {
  clear_error();
  free_holder<ArmorRacesHolder>(races);
}

radicle_status radicle_color_form_decode(const radicle_env* env,
                                         const radicle_record* color_form,
                                         radicle_color_form_info** out_info) {
  return guarded(env, color_form, out_info, "unknown exception while decoding a CLFM",
                 [&](ColorFormHolder& h) -> radicle_status {
    if (const auto s = check_sig(color_form, "CLFM", "record is not a CLFM"); s != RADICLE_STATUS_OK) return s;
    return catch_visual_error([&] {
      bool has_cnam = false;
      const auto data = fo4::forms::decode_color_form(*to_ref(color_form), &has_cnam);
      if (!has_cnam) return fail(RADICLE_STATUS_NOT_FOUND, "CLFM has no CNAM");
      h.view.color = fill_color_form(*env, h.text, data);
      return RADICLE_STATUS_OK;
    });
  });
}

void radicle_color_form_free(radicle_color_form_info* info) {
  clear_error();
  free_holder<ColorFormHolder>(info);
}

}  // extern "C"
