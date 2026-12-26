#include "fo4/forms/effect_visuals.hpp"
#include "form_io.hpp"

namespace fo4::forms {
namespace {

EffectRgb rgb_at(std::span<const std::byte> d, std::size_t off) {
  return {fio::u8_at(d, off), fio::u8_at(d, off + 1), fio::u8_at(d, off + 2)};
}

}  // namespace

ArtObjectRecord decode_art_object(const Plugin& plugin, const FormKey& key) {
  const auto& record = fio::require_record<EffectVisualsError>(plugin, key, fo4::sig("ARTO"));
  const auto ctx = plugin_form_id_context(plugin);
  ArtObjectRecord out;
  out.editor_id = fio::string_field(record, sig_edid);
  if (const auto* obnd = fio::optional_sized<EffectVisualsError>(record, sig_obnd, 12)) {
    out.bounds = fio::decode_bounds_lossy(obnd->data);
  }
  out.model = fio::string_field(record, sig_modl);
  if (const auto* dnam = fio::optional_sized<EffectVisualsError>(record, sig_dnam, 4)) {
    out.has_art_type = true;
    out.art_type_raw = fo4::binary::checked::read_u32(dnam->data, 0);
    if (out.art_type_raw <= 2) {
      out.art_type = static_cast<ArtObjectType>(out.art_type_raw);
    }
  }
  if (const auto modc = fio::optional_f32<EffectVisualsError>(record, sig_modc)) {
    out.color_remapping = *modc;
  }
  out.material_swap = fio::slot_field<EffectVisualsError>(record, sig_mods, ctx);
  out.preview_transform = fio::slot_field<EffectVisualsError>(record, sig_ptrn, ctx);
  return out;
}

EffectShaderRecord decode_effect_shader(const Plugin& plugin, const FormKey& key) {
  const auto& record = fio::require_record<EffectVisualsError>(plugin, key, fo4::sig("EFSH"));
  if (record.header.form_version < k_efsh_dnam_min_form_version) {
    throw EffectVisualsError("EFSH form version " + std::to_string(record.header.form_version) +
                             " predates the DNAM layout");
  }
  const auto* dnam = find_subrecord(record, sig_dnam);
  if (dnam == nullptr) {
    throw EffectVisualsError("EFSH DNAM is missing");
  }
  if (dnam->data.size() < k_efsh_dnam_size) {
    throw EffectVisualsError("EFSH DNAM is " + std::to_string(dnam->data.size()) +
                             " bytes, expected at least " + std::to_string(k_efsh_dnam_size));
  }
  const std::span<const std::byte> d{dnam->data};
  const auto u32 = [&](std::size_t o) { return fo4::binary::checked::read_u32(d, o); };
  const auto f32 = [&](std::size_t o) { return fo4::binary::checked::read_f32(d, o); };

  EffectShaderRecord out;
  out.editor_id = fio::string_field(record, sig_edid);
  out.fill_texture = fio::string_field(record, sig_icon);
  out.particle_shader_texture = fio::string_field(record, sig_ico2);
  out.holes_texture = fio::string_field(record, sig_nam7);
  out.membrane_palette_texture = fio::string_field(record, sig_nam8);
  out.particle_palette_texture = fio::string_field(record, sig_nam9);
  out.model = fio::string_field(record, sig_modl);

  auto& v = out.data;
  v.membrane_source_blend = u32(0);
  v.membrane_blend_op = u32(4);
  v.membrane_z_test = u32(8);
  v.fill_color_key1 = rgb_at(d, 12);
  v.fill_alpha_fade_in = f32(16);
  v.fill_full_alpha_time = f32(20);
  v.fill_alpha_fade_out = f32(24);
  v.fill_persistent_alpha_ratio = f32(28);
  v.fill_alpha_pulse_amplitude = f32(32);
  v.fill_alpha_pulse_frequency = f32(36);
  v.fill_anim_speed_u = f32(40);
  v.fill_anim_speed_v = f32(44);
  v.edge_falloff = f32(48);
  v.edge_color = rgb_at(d, 52);
  v.edge_alpha_fade_in = f32(56);
  v.edge_full_alpha_time = f32(60);
  v.edge_alpha_fade_out = f32(64);
  v.edge_persistent_alpha_ratio = f32(68);
  v.edge_alpha_pulse_amplitude = f32(72);
  v.edge_alpha_pulse_frequency = f32(76);
  v.fill_full_alpha_ratio = f32(80);
  v.edge_full_alpha_ratio = f32(84);
  v.membrane_dest_blend = u32(88);
  v.holes_start_time = f32(92);
  v.holes_end_time = f32(96);
  v.holes_start_value = f32(100);
  v.holes_end_value = f32(104);
  v.fill_color_key2 = rgb_at(d, 112);
  v.fill_color_key3 = rgb_at(d, 116);
  v.unknown_byte = fio::u8_at(d, 120);
  for (std::size_t i = 0; i < 3; ++i) {
    v.fill_color_scale[i] = f32(121 + i * 4);
    v.fill_color_time[i] = f32(133 + i * 4);
  }
  v.flags = u32(145);
  v.fill_texture_scale_u = f32(149);
  v.fill_texture_scale_v = f32(153);
  return out;
}

}  // namespace fo4::forms
