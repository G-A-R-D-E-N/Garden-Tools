#include "fo4/c_api_effect_records.h"
#include "fo4/c_api_dialogue.h"
#include "fo4/c_api_behavior.h"
#include "fo4/c_api_conditions.h"

#include "c_api_forms_internal.hpp"

#include "fo4/forms/effect_visuals.hpp"
#include "fo4/forms/impact_records.hpp"
#include "fo4/forms/proj_expl_hazd.hpp"
#include "fo4/forms/scene.hpp"
#include "fo4/environment/placed.hpp"

#include <ranges>

// --- c_api_effect_records.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
namespace forms = fo4::forms;

struct Field {
  std::string name;
  std::vector<double> values;
};

struct Link {
  std::string name;
  radicle_form_key key;
};

struct Text {
  std::string name;
  std::string value;
};

}  // namespace

struct radicle_effect_record {
  std::string signature;
  std::string editor_id;
  std::vector<Field> fields;
  std::vector<Link> links;
  std::vector<Text> texts;
};

namespace {

class Out {
 public:
  Out(const radicle_env& env, radicle_effect_record& record) : env_(env), record_(record) {}

  void num(const char* name, double value) { record_.fields.push_back({name, {value}}); }

  void opt(const char* name, const std::optional<float>& value) {
    if (value)
      num(name, static_cast<double>(*value));
  }

  template <typename Range> void vec(const char* name, const Range& range) {
    record_.fields.push_back({name, std::vector<double>(range.begin(), range.end())});
  }

  void rgb(const char* name, const forms::EffectRgb& c) { vec(name, std::array<int, 3>{c.r, c.g, c.b}); }

  void link(const char* name, const fo4::FormKey& key) {
    record_.links.push_back({name, to_c_key(env_, std::optional<fo4::FormKey>{key})});
  }

  void link(const char* name, const std::optional<fo4::FormKey>& key) {
    if (key)
      link(name, *key);
  }

  void text(const char* name, const std::string& value) {
    record_.texts.push_back({name, fo4::text::windows1252_to_utf8(value)});
  }

  void text(const char* name, const std::optional<std::string>& value) {
    if (value)
      text(name, *value);
  }

  void editor_id(const std::string& value) { record_.editor_id = fo4::text::windows1252_to_utf8(value); }

 private:
  const radicle_env& env_;
  radicle_effect_record& record_;
};

void put(Out& o, const forms::Impact& v) {
  o.editor_id(v.editor_id);
  o.text("model", v.model);
  if (v.model_texture_data)
    o.vec("model_texture_data",
          *v.model_texture_data | std::views::transform([](std::byte b) { return static_cast<int>(b); }));
  o.opt("model_color_remapping", v.model_color_remapping);
  o.link("material_swap", v.material_swap);
  o.num("effect_duration", v.effect_duration);
  o.num("effect_orientation", v.effect_orientation);
  o.num("angle_threshold", v.angle_threshold);
  o.num("placement_radius", v.placement_radius);
  o.num("sound_level", v.sound_level);
  o.num("flags", v.flags);
  o.num("impact_result", v.impact_result);
  if (v.decal) {
    const auto& d = *v.decal;
    o.num("decal_min_width", d.min_width);
    o.num("decal_max_width", d.max_width);
    o.num("decal_min_height", d.min_height);
    o.num("decal_max_height", d.max_height);
    o.num("decal_depth", d.depth);
    o.num("decal_shininess", d.shininess);
    o.num("decal_parallax_scale", d.parallax_scale);
    o.num("decal_parallax_passes", d.parallax_passes);
    o.num("decal_flags", d.flags);
    o.vec("decal_color", std::array<int, 3>{d.color_red, d.color_green, d.color_blue});
  }
  o.link("texture_set", v.texture_set);
  o.link("secondary_texture_set", v.secondary_texture_set);
  o.link("sound1", v.sound1);
  o.link("sound2", v.sound2);
  o.link("hazard", v.hazard);
  o.link("footstep_explosion", v.footstep_explosion);
  o.opt("footstep_particle_max_distance", v.footstep_particle_max_distance);
}

void put(Out& o, const forms::ImpactDataSet& v) {
  o.editor_id(v.editor_id);
  for (const auto& [first, second] : v.impacts) {
    o.link("first", first);
    o.link("second", second);
  }
}

void put(Out& o, const forms::ProjectileCreation& v) {
  o.editor_id(v.editor_id);
  o.vec("bounds", v.bounds);
  o.num("flags", v.flags);
  o.num("type", v.type);
  o.num("gravity", v.gravity);
  o.num("speed", v.speed);
  o.num("range", v.range);
  o.link("light", v.light);
  o.link("muzzle_flash_light", v.muzzle_flash_light);
  o.num("explosion_proximity", v.explosion_proximity);
  o.num("explosion_timer", v.explosion_timer);
  o.link("explosion_type", v.explosion_type);
  o.link("active_sound_loop", v.active_sound_loop);
  o.num("muzzle_flash_duration", v.muzzle_flash_duration);
  o.num("fade_out_time", v.fade_out_time);
  o.num("force", v.force);
  o.link("countdown_sound", v.countdown_sound);
  o.link("deactivate_sound", v.deactivate_sound);
  o.link("default_weapon_source", v.default_weapon_source);
  o.num("cone_spread", v.cone_spread);
  o.num("collision_radius", v.collision_radius);
  o.num("lifetime", v.lifetime);
  o.num("relaunch_interval", v.relaunch_interval);
  o.link("decal_data", v.decal_data);
  o.link("collision_layer", v.collision_layer);
  o.num("tracer_frequency", v.tracer_frequency);
  o.link("vats_projectile", v.vats_projectile);
  o.text("muzzle_flash_model", v.muzzle_flash_model);
  o.num("sound_level", v.sound_level);
  o.text("name", v.name);
}

void put(Out& o, const forms::ExplosionCreation& v) {
  o.editor_id(v.editor_id);
  o.vec("bounds", v.bounds);
  o.link("light", v.light);
  o.link("sound1", v.sound1);
  o.link("sound2", v.sound2);
  o.link("impact_data_set", v.impact_data_set);
  o.link("impact_placed_object", v.impact_placed_object);
  o.link("spawn_projectile", v.spawn_projectile);
  o.num("force", v.force);
  o.num("damage", v.damage);
  o.num("inner_radius", v.inner_radius);
  o.num("outer_radius", v.outer_radius);
  o.num("image_space_radius", v.image_space_radius);
  o.num("vertical_offset_mult", v.vertical_offset_mult);
  o.num("flags", v.flags);
  o.num("sound_level", v.sound_level);
  o.num("placed_object_fade_delay", v.placed_object_fade_delay);
  o.num("stagger_magnitude", v.stagger_magnitude);
  o.vec("spawn_projectile_vector", v.spawn_projectile_vector);
  o.num("projectile_spread", v.projectile_spread);
  o.num("projectile_count", v.projectile_count);
  o.text("name", v.name);
}

void put(Out& o, const forms::HazardCreation& v) {
  o.editor_id(v.editor_id);
  o.vec("bounds", v.bounds);
  o.text("model", v.model);
  if (v.model_texture_data)
    o.vec("model_texture_data",
          *v.model_texture_data | std::views::transform([](std::byte b) { return static_cast<int>(b); }));
  o.num("limit", v.limit);
  o.num("radius", v.radius);
  o.num("lifetime", v.lifetime);
  o.num("image_space_radius", v.image_space_radius);
  o.num("target_interval", v.target_interval);
  o.num("flags", v.flags);
  o.link("spell", v.spell);
  o.link("light", v.light);
  o.link("impact_data_set", v.impact_data_set);
  o.link("sound", v.sound);
  o.num("full_effect_radius", v.full_effect_radius);
  o.num("taper_weight", v.taper_weight);
  o.num("taper_curve", v.taper_curve);
  o.text("name", v.name);
}

void put(Out& o, const forms::ArtObjectRecord& v) {
  o.editor_id(v.editor_id);
  o.vec("bounds", v.bounds);
  o.text("model", v.model);
  o.num("art_type_raw", v.art_type_raw);
  o.num("has_art_type", v.has_art_type);
  o.opt("color_remapping", v.color_remapping);
  o.link("material_swap", v.material_swap);
  o.link("preview_transform", v.preview_transform);
}

void put(Out& o, const forms::EffectShaderRecord& v) {
  o.editor_id(v.editor_id);
  o.text("fill_texture", v.fill_texture);
  o.text("particle_shader_texture", v.particle_shader_texture);
  o.text("holes_texture", v.holes_texture);
  o.text("membrane_palette_texture", v.membrane_palette_texture);
  o.text("particle_palette_texture", v.particle_palette_texture);
  o.text("model", v.model);
  const auto& d = v.data;
  o.num("membrane_source_blend", d.membrane_source_blend);
  o.num("membrane_blend_op", d.membrane_blend_op);
  o.num("membrane_z_test", d.membrane_z_test);
  o.rgb("fill_color_key1", d.fill_color_key1);
  o.num("fill_alpha_fade_in", d.fill_alpha_fade_in);
  o.num("fill_full_alpha_time", d.fill_full_alpha_time);
  o.num("fill_alpha_fade_out", d.fill_alpha_fade_out);
  o.num("fill_persistent_alpha_ratio", d.fill_persistent_alpha_ratio);
  o.num("fill_alpha_pulse_amplitude", d.fill_alpha_pulse_amplitude);
  o.num("fill_alpha_pulse_frequency", d.fill_alpha_pulse_frequency);
  o.num("fill_anim_speed_u", d.fill_anim_speed_u);
  o.num("fill_anim_speed_v", d.fill_anim_speed_v);
  o.num("edge_falloff", d.edge_falloff);
  o.rgb("edge_color", d.edge_color);
  o.num("edge_alpha_fade_in", d.edge_alpha_fade_in);
  o.num("edge_full_alpha_time", d.edge_full_alpha_time);
  o.num("edge_alpha_fade_out", d.edge_alpha_fade_out);
  o.num("edge_persistent_alpha_ratio", d.edge_persistent_alpha_ratio);
  o.num("edge_alpha_pulse_amplitude", d.edge_alpha_pulse_amplitude);
  o.num("edge_alpha_pulse_frequency", d.edge_alpha_pulse_frequency);
  o.num("fill_full_alpha_ratio", d.fill_full_alpha_ratio);
  o.num("edge_full_alpha_ratio", d.edge_full_alpha_ratio);
  o.num("membrane_dest_blend", d.membrane_dest_blend);
  o.num("holes_start_time", d.holes_start_time);
  o.num("holes_end_time", d.holes_end_time);
  o.num("holes_start_value", d.holes_start_value);
  o.num("holes_end_value", d.holes_end_value);
  o.rgb("fill_color_key2", d.fill_color_key2);
  o.rgb("fill_color_key3", d.fill_color_key3);
  o.num("unknown_byte", d.unknown_byte);
  o.vec("fill_color_scale", d.fill_color_scale);
  o.vec("fill_color_time", d.fill_color_time);
  o.num("flags", d.flags);
  o.num("fill_texture_scale_u", d.fill_texture_scale_u);
  o.num("fill_texture_scale_v", d.fill_texture_scale_v);
}

bool decode_into(Out& o, const std::string& signature, const fo4::Plugin& plugin, const fo4::FormKey& key) {
  if (signature == "IPCT")
    put(o, forms::decode_impact(plugin, key));
  else if (signature == "IPDS")
    put(o, forms::decode_impact_data_set(plugin, key));
  else if (signature == "EXPL")
    put(o, forms::decode_explosion(plugin, key));
  else if (signature == "PROJ")
    put(o, forms::decode_projectile(plugin, key));
  else if (signature == "ARTO")
    put(o, forms::decode_art_object(plugin, key));
  else if (signature == "EFSH")
    put(o, forms::decode_effect_shader(plugin, key));
  else if (signature == "HAZD")
    put(o, forms::decode_hazard(plugin, key));
  else
    return false;
  return true;
}

template <typename T>
const T* row_at(const std::vector<T>* rows, size_t index, const char* what, radicle_status& status) {
  if (!rows) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "decoded is required");
    return nullptr;
  }
  if (index >= rows->size()) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, what);
    return nullptr;
  }
  status = RADICLE_STATUS_OK;
  return &(*rows)[index];
}

}  // namespace

extern "C" {

radicle_status radicle_effect_record_decode(const radicle_env* env,  const radicle_record* record, 
    radicle_effect_record** out_decoded) {
  clear_error();
  if (out_decoded)
    *out_decoded = nullptr;
  if (!radicle_c_detail::all_present(env, record, out_decoded))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, record and out_decoded are required");
  if (!belongs_to_env(env, to_ref(record))) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record does not belong to this environment");
  return guarded("unknown exception while decoding an effect record", [&] {
    const auto& ref = *to_ref(record);
    auto decoded = std::make_unique<radicle_effect_record>();
    decoded->signature = ref.record->header.signature.to_string();
    Out out(*env, *decoded);
    try {
      if (!decode_into(out, decoded->signature, env->value.plugin(ref.plugin), ref.record->form_key)) {
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not an IPCT, IPDS, EXPL, PROJ, ARTO, EFSH or HAZD");
      }
    } catch (const forms::ImpactRecordError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    } catch (const forms::EffectVisualsError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    } catch (const forms::ProjExplHazdError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
    *out_decoded = decoded.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_effect_record_free(radicle_effect_record* decoded) {
  clear_error();
  delete decoded;
}

radicle_status radicle_effect_record_info_get(const radicle_effect_record* decoded, 
    radicle_effect_record_info* out_info) {
  clear_error();
  if (!decoded || !out_info)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "decoded and out_info are required");
  *out_info = {decoded->signature.c_str(), decoded->editor_id.c_str(), decoded->fields.size(), decoded->links.size(),
               decoded->texts.size()};
  return RADICLE_STATUS_OK;
}

radicle_status radicle_effect_record_field(const radicle_effect_record* decoded,  size_t index, 
    radicle_effect_field* out_field) {
  clear_error();
  if (!out_field)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_field is required");
  radicle_status status = RADICLE_STATUS_OK;
  const Field* row = row_at(decoded ? &decoded->fields : nullptr, index, "field index is out of range", status);
  if (!row)
    return status;
  *out_field = {row->name.c_str(), row->values.data(), row->values.size()};
  return RADICLE_STATUS_OK;
}

radicle_status radicle_effect_record_link(const radicle_effect_record* decoded,  size_t index, 
    radicle_effect_link* out_link) {
  clear_error();
  if (!out_link)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_link is required");
  radicle_status status = RADICLE_STATUS_OK;
  const Link* row = row_at(decoded ? &decoded->links : nullptr, index, "link index is out of range", status);
  if (!row)
    return status;
  *out_link = {row->name.c_str(), row->key};
  return RADICLE_STATUS_OK;
}

radicle_status radicle_effect_record_text(const radicle_effect_record* decoded,  size_t index, 
    radicle_effect_text* out_text) {
  clear_error();
  if (!out_text)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_text is required");
  radicle_status status = RADICLE_STATUS_OK;
  const Text* row = row_at(decoded ? &decoded->texts : nullptr, index, "text index is out of range", status);
  if (!row)
    return status;
  *out_text = {row->name.c_str(), row->value.c_str()};
  return RADICLE_STATUS_OK;
}

}  // extern "C"

// --- c_api_scene_start.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using namespace radicle_c_forms_detail;
using Status = fo4::forms::SceneStartSceneStatus;

radicle_status status_result(Status status) {
  switch (status) {
    case Status::ok:
    case Status::unchanged:
      return RADICLE_STATUS_OK;
    case Status::record_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
    case Status::action_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "scene has no action at that index");
    case Status::action_not_start_scene:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "action is not a type-4 Start Scene action");
    case Status::index_out_of_range:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "the start scene index is past the entries the action holds");
    case Status::structure_invalid:
      return fail(RADICLE_STATUS_PARSE_ERROR,
                  "the entry does not read back at its index, so the plugin is unchanged");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown start scene authoring status");
}

struct StartSceneHolder {
  radicle_scene_start_entries view{};
  std::vector<radicle_scene_start_entry> entries;
  std::vector<std::vector<radicle_dialogue_condition>> conditions;
  std::deque<std::string> text;
  // Constraint: a returned form key points at its owner's file name, so the names live in a deque that keeps every c_str() stable for the holder's lifetime.
  std::deque<std::string> plugins;
};

radicle_form_key owned_key(StartSceneHolder& holder, const fo4::FormKey& key) {
  if (key.owner().empty()) return {nullptr, 0};
  holder.plugins.emplace_back(key.owner().filename());
  return {holder.plugins.back().c_str(), key.local().value()};
}

const char* utf8_text(std::deque<std::string>& text, const std::optional<std::string>& value) {
  if (!value) return nullptr;
  text.push_back(fo4::text::windows1252_to_utf8(*value));
  return text.back().c_str();
}

radicle_dialogue_condition condition_row(std::deque<std::string>& text,
                                        const fo4::CtdaCondition& condition) {
  return {condition.flags_byte,
          condition.comparison_raw,
          condition.function,
          condition.unknown2,
          condition.param1,
          condition.param2,
          condition.run_on,
          condition.reference,
          condition.unknown3,
          utf8_text(text, condition.parameter1_string),
          utf8_text(text, condition.parameter2_string)};
}

radicle_status entry_from_spec(const radicle_scene_start_entry_spec& spec,
                               fo4::forms::SceneStartSceneEntry& entry) {
  if (spec.has_phase_name != 0 && spec.has_phase_name != 1) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "has_phase_name must be 0 or 1");
  const auto scene = to_form_key(spec.scene);
  if (!scene) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid scene form key is required");
  // Constraint: SSPN is stored Windows-1252, so convert UTF-8 here to avoid mojibake on readback.
  std::optional<std::string> phase_name;
  if (spec.phase_name != nullptr) {
    if (!fo4::text::is_valid_utf8(spec.phase_name)) return bad_text();
    phase_name = fo4::text::utf8_to_windows1252(spec.phase_name);
    if (!phase_name) return bad_text();
  }
  if (spec.conditions == nullptr && spec.condition_count != 0) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "conditions must be present when the count is not");
  }
  entry.scene = *scene;
  entry.phase_index = spec.phase_index;
  if (spec.has_phase_name != 0) {
    entry.phase_name = phase_name ? std::move(*phase_name) : std::string{};
  }
  // Constraint: refuse non-Windows-1252 condition text before copying so rejected calls stay byte-identical.
  entry.conditions.resize(spec.condition_count);
  for (std::size_t at = 0; at < spec.condition_count; ++at) {
    if (!to_ctda(spec.conditions[at], entry.conditions[at])) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "condition text is not representable in Windows-1252");
    }
  }
  return RADICLE_STATUS_OK;
}

radicle_status author(radicle_plugin* plugin, radicle_form_key scene, size_t action_index,
                      size_t index, const radicle_scene_start_entry_spec* spec, bool insert) {
  clear_error();
  const auto key = to_form_key(scene);
  if (plugin == nullptr || !key || spec == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "plugin, a valid scene key and a spec are required");
  }
  return guarded("unknown exception while writing a Start Scene entry", [&] {
    fo4::forms::SceneStartSceneEntry entry;
    if (const auto refused = entry_from_spec(*spec, entry); refused != RADICLE_STATUS_OK) {
      return refused;
    }
    try {
      const auto status = insert ? fo4::forms::insert_scene_start_scene(plugin->value, *key,
                                                                       action_index, index, entry)
                                 : fo4::forms::update_scene_start_scene(plugin->value, *key,
                                                                       action_index, index, entry);
      return status_result(status);
    } catch (const std::exception& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_scene_start_scenes(const radicle_plugin* plugin,  radicle_form_key scene, 
    size_t action_index,  const radicle_scene_start_entries** out_entries) {
  clear_error();
  const auto key = to_form_key(scene);
  if (plugin == nullptr || !key || out_entries == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "plugin, a valid scene key and out_entries are required");
  }
  *out_entries = nullptr;
  return guarded("unknown exception while decoding a Start Scene action", [&] {
    try {
      const auto entries =
          fo4::forms::read_scene_start_scenes(plugin->value, *key, action_index);
      if (!entries.has_value()) {
        return fail(RADICLE_STATUS_NOT_FOUND,
                    "scene has no action at that index or the action is not a type-4 Start Scene action");
      }
      auto holder = std::make_unique<StartSceneHolder>();
      holder->entries.reserve(entries->size());
      holder->conditions.resize(entries->size());
      for (std::size_t at = 0; at < entries->size(); ++at) {
        const auto& source = (*entries)[at];
        radicle_scene_start_entry row{};
        row.scene = owned_key(*holder, source.scene);
        row.phase_index = source.phase_index;
        if (source.phase_name) {
          row.has_phase_name = 1;
          row.phase_name = utf8_text(holder->text, source.phase_name);
        }
        for (const auto& condition : source.conditions) {
          holder->conditions[at].push_back(condition_row(holder->text, condition));
        }
        row.conditions = holder->conditions[at].data();
        row.condition_count = holder->conditions[at].size();
        holder->entries.push_back(row);
      }
      holder->view.entries = holder->entries.data();
      holder->view.count = holder->entries.size();
      holder->view.internal = holder.get();
      *out_entries = &holder.release()->view;
      return RADICLE_STATUS_OK;
    } catch (const std::exception& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

void radicle_scene_start_entries_free(const radicle_scene_start_entries* entries) {
  clear_error();
  if (entries != nullptr) delete static_cast<StartSceneHolder*>(entries->internal);
}

radicle_status radicle_plugin_insert_scene_start_scene(radicle_plugin* plugin,  radicle_form_key scene, 
    size_t action_index,  size_t index,  const radicle_scene_start_entry_spec* spec) {
  return author(plugin, scene, action_index, index, spec, true);
}

radicle_status radicle_plugin_update_scene_start_scene(radicle_plugin* plugin,  radicle_form_key scene, 
    size_t action_index,  size_t index,  const radicle_scene_start_entry_spec* spec) {
  return author(plugin, scene, action_index, index, spec, false);
}

radicle_status radicle_plugin_remove_scene_start_scene(radicle_plugin* plugin,  radicle_form_key scene, 
    size_t action_index,  size_t index) {
  clear_error();
  const auto key = to_form_key(scene);
  if (plugin == nullptr || !key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and a valid scene key are required");
  return guarded("unknown exception while removing a Start Scene entry", [&] {
    try {
      return status_result(
          fo4::forms::remove_scene_start_scene(plugin->value, *key, action_index, index));
    } catch (const std::exception& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

}  // namespace

// --- c_api_package_rules.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

radicle_status invalid_argument(const char* message) { return fail(RADICLE_STATUS_INVALID_ARGUMENT, message); }

fo4::env::PackageScheduleFields core_schedule(const radicle_package_schedule_fields& in) {
  fo4::env::PackageScheduleFields out;
  out.month = in.month;
  out.weekday = in.weekday;
  out.date = in.date;
  out.hour = in.hour;
  out.minute = in.minute;
  out.duration_minutes = in.duration_minutes;
  return out;
}

fo4::env::ScheduleClock core_clock(const radicle_schedule_clock& in) {
  fo4::env::ScheduleClock out;
  out.minute_of_day = in.minute_of_day;
  out.month = in.month;
  out.weekday = in.weekday;
  out.date = in.date;
  out.previous_month = in.previous_month;
  out.previous_weekday = in.previous_weekday;
  out.previous_date = in.previous_date;
  return out;
}

fo4::env::ConditionRow core_row(const radicle_condition& in) {
  fo4::env::ConditionRow out;
  out.flags_byte = in.flags_byte;
  out.comparison_raw = in.comparison_raw;
  out.function = in.function;
  out.run_on = in.run_on;
  out.reference = in.reference;
  return out;
}

fo4::env::ConditionValue core_value(const radicle_condition_value& in) {
  fo4::env::ConditionValue out;
  out.known = in.known != 0;
  out.value = in.value;
  out.global_known = in.global_known != 0;
  out.global_value = in.global_value;
  out.resolved_run_on = in.resolved_run_on;
  out.resolved_reference = in.resolved_reference;
  return out;
}

radicle_condition_verdict c_verdict(fo4::env::ConditionVerdict in) {
  switch (in) {
    case fo4::env::ConditionVerdict::false_value: return RADICLE_CONDITION_VERDICT_FALSE;
    case fo4::env::ConditionVerdict::true_value: return RADICLE_CONDITION_VERDICT_TRUE;
    case fo4::env::ConditionVerdict::unevaluable: return RADICLE_CONDITION_VERDICT_UNEVALUABLE;
  }
  return RADICLE_CONDITION_VERDICT_UNEVALUABLE;
}

radicle_package_candidate_reason c_reason(fo4::env::CandidateReason in) {
  switch (in) {
    case fo4::env::CandidateReason::selected: return RADICLE_PACKAGE_REASON_SELECTED;
    case fo4::env::CandidateReason::forced: return RADICLE_PACKAGE_REASON_FORCED;
    case fo4::env::CandidateReason::overridden: return RADICLE_PACKAGE_REASON_OVERRIDDEN;
    case fo4::env::CandidateReason::not_reached: return RADICLE_PACKAGE_REASON_NOT_REACHED;
    case fo4::env::CandidateReason::schedule_outside_window: return RADICLE_PACKAGE_REASON_SCHEDULE_OUTSIDE_WINDOW;
    case fo4::env::CandidateReason::schedule_unevaluable: return RADICLE_PACKAGE_REASON_SCHEDULE_UNEVALUABLE;
    case fo4::env::CandidateReason::condition_false: return RADICLE_PACKAGE_REASON_CONDITION_FALSE;
    case fo4::env::CandidateReason::condition_unevaluable: return RADICLE_PACKAGE_REASON_CONDITION_UNEVALUABLE;
  }
  return RADICLE_PACKAGE_REASON_NOT_REACHED;
}

radicle_package_selection_status c_selection_status(fo4::env::SelectionStatus in) {
  switch (in) {
    case fo4::env::SelectionStatus::selected: return RADICLE_PACKAGE_SELECTION_SELECTED;
    case fo4::env::SelectionStatus::none_eligible: return RADICLE_PACKAGE_SELECTION_NONE_ELIGIBLE;
    case fo4::env::SelectionStatus::undecided: return RADICLE_PACKAGE_SELECTION_UNDECIDED;
  }
  return RADICLE_PACKAGE_SELECTION_UNDECIDED;
}

}  // namespace

extern "C" {

radicle_status radicle_schedule_window(const radicle_package_schedule_fields* schedule, 
    const radicle_schedule_clock* clock,  radicle_schedule_window_result* out) {
  clear_error();
  if (!schedule || !clock || !out) return invalid_argument("schedule, clock and output are required");
  const auto window = fo4::env::schedule_window(core_schedule(*schedule), core_clock(*clock));
  out->evaluable = window.evaluable ? 1 : 0;
  out->in_window = window.in_window ? 1 : 0;
  out->start_minute = window.start_minute;
  out->end_minute = window.end_minute;
  out->minutes_remaining = window.minutes_remaining;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_conditions_evaluate(const radicle_condition* rows,  const radicle_condition_value* values, 
    size_t count,  radicle_condition_result* out) {
  clear_error();
  if (!out || (count > 0 && (!rows || !values))) return invalid_argument("rows, values and output are required");
  return guarded("unknown exception while evaluating conditions", [&] {
    std::vector<fo4::env::ConditionRow> core_rows;
    std::vector<fo4::env::ConditionValue> core_values;
    core_rows.reserve(count);
    core_values.reserve(count);
    for (size_t i = 0; i < count; ++i) {
      core_rows.push_back(core_row(rows[i]));
      core_values.push_back(core_value(values[i]));
    }
    const auto result = fo4::env::evaluate_conditions(core_rows, core_values);
    out->verdict = c_verdict(result.verdict);
    out->first_unevaluable_row = result.first_unevaluable_row;
    out->first_unevaluable_function = result.first_unevaluable_function;
    out->rows_evaluated = result.rows_evaluated;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_package_select(const radicle_package_candidate* candidates,  size_t count, 
    const radicle_schedule_clock* clock,  int32_t forced_index,  radicle_package_candidate_reason* reasons, 
    radicle_package_selection* out) {
  clear_error();
  if (!clock || !out || (count > 0 && !candidates)) return invalid_argument("candidates, clock and output are required");
  return guarded("unknown exception while selecting a package", [&] {
    std::vector<std::vector<fo4::env::ConditionRow>> rows(count);
    std::vector<std::vector<fo4::env::ConditionValue>> values(count);
    std::vector<fo4::env::PackageCandidate> core;
    core.reserve(count);
    for (size_t i = 0; i < count; ++i) {
      const radicle_package_candidate& in = candidates[i];
      if (in.condition_value_count != in.condition_count) return invalid_argument("each candidate needs one condition value per condition");
      if (in.condition_count > 0 && (!in.conditions || !in.condition_values)) {
        return invalid_argument("candidate conditions and values are required");
      }
      for (size_t j = 0; j < in.condition_count; ++j) {
        rows[i].push_back(core_row(in.conditions[j]));
        values[i].push_back(core_value(in.condition_values[j]));
      }
      fo4::env::PackageCandidate candidate;
      candidate.schedule = core_schedule(in.schedule);
      candidate.conditions = std::span<const fo4::env::ConditionRow>(rows[i]);
      candidate.values = std::span<const fo4::env::ConditionValue>(values[i]);
      core.push_back(candidate);
    }
    fo4::env::PackageSelection selection;
    try {
      selection = fo4::env::select_package(core, core_clock(*clock), forced_index);
    } catch (const std::out_of_range& error) {
      return invalid_argument(error.what());
    }
    if (reasons) {
      for (size_t i = 0; i < count; ++i) reasons[i] = c_reason(selection.reasons[i]);
    }
    out->status = c_selection_status(selection.status);
    out->selected_index = selection.selected_index;
    out->blocking_index = selection.blocking_index;
    return RADICLE_STATUS_OK;
  });
}

}  // extern "C"
