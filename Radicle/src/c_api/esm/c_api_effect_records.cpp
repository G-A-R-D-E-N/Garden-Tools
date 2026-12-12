#include "fo4/c_api_effect_records.h"

#include "../core/c_api_env_internal.hpp"
#include "fo4/forms/effect_visuals.hpp"
#include "fo4/forms/impact_records.hpp"
#include "fo4/forms/proj_expl_hazd.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <vector>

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

radicle_status radicle_effect_record_decode(const radicle_env* env, const radicle_record* record,
                                            radicle_effect_record** out_decoded) {
  clear_error();
  if (out_decoded)
    *out_decoded = nullptr;
  if (env == nullptr || record == nullptr || out_decoded == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, record and out_decoded are required");
  }
  if (!belongs_to_env(env, to_ref(record))) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record does not belong to this environment");
  }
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

radicle_status radicle_effect_record_field(const radicle_effect_record* decoded, size_t index,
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

radicle_status radicle_effect_record_link(const radicle_effect_record* decoded, size_t index,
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

radicle_status radicle_effect_record_text(const radicle_effect_record* decoded, size_t index,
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
