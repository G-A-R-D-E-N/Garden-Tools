#include "fo4/forms/effect_visuals.hpp"
#include "fo4/binary/checked.hpp"

#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <cstring>
#include <span>

namespace fo4::forms {
namespace {

using fo4::binary::checked::read_f32;
using fo4::binary::checked::read_u32;

const Signature sig_arto_record = Signature::from_string("ARTO");
const Signature sig_efsh_record = Signature::from_string("EFSH");

std::string read_zstring(std::span<const std::byte> data) {
  std::string value;
  for (const auto byte : data) {
    const auto ch = std::to_integer<unsigned char>(byte);
    if (ch == 0) break;
    value.push_back(static_cast<char>(ch));
  }
  return value;
}

const Record& require_record(const Plugin& plugin, const FormKey& key, Signature expected) {
  const auto* record = find_record(plugin, key);
  if (record == nullptr) throw EffectVisualsError("no such record: " + key.to_string());
  if (record->header.signature != expected) {
    throw EffectVisualsError(key.to_string() + " is a " + record->header.signature.to_string() +
                             ", not a " + expected.to_string());
  }
  return *record;
}

std::string string_field(const Record& record, Signature signature) {
  const auto* sub = find_subrecord(record, signature);
  return sub == nullptr ? std::string{} : read_zstring(sub->data);
}

EffectObjectBounds read_bounds(const Record& record) {
  EffectObjectBounds bounds{};
  const auto* obnd = find_subrecord(record, sig_obnd);
  if (obnd == nullptr) return bounds;
  if (obnd->data.size() != 12) {
    throw EffectVisualsError(record.header.signature.to_string() + " OBND is " +
                             std::to_string(obnd->data.size()) + " bytes, expected 12");
  }
  for (std::size_t i = 0; i < bounds.size(); ++i) {
    std::memcpy(&bounds[i], obnd->data.data() + i * 2, 2);
  }
  return bounds;
}

FormKey read_link(const Record& record, Signature signature, const PluginFormIdContext& context) {
  const auto* sub = find_subrecord(record, signature);
  if (sub == nullptr) return FormKey{};
  if (sub->data.size() != 4) {
    throw EffectVisualsError(record.header.signature.to_string() + " " + signature.to_string() +
                             " is " + std::to_string(sub->data.size()) + " bytes, expected 4");
  }
  const auto raw = RawFormId{read_u32(sub->data, 0)};
  return raw.is_null() ? FormKey{} : resolve_plugin_form_id(raw, context);
}

EffectRgb rgb_at(std::span<const std::byte> data, std::size_t offset) {
  return {std::to_integer<std::uint8_t>(data[offset]),
          std::to_integer<std::uint8_t>(data[offset + 1]),
          std::to_integer<std::uint8_t>(data[offset + 2])};
}

}

ArtObjectRecord decode_art_object(const Plugin& plugin, const FormKey& key) {
  const auto& record = require_record(plugin, key, sig_arto_record);
  const auto context = plugin_form_id_context(plugin);

  ArtObjectRecord out;
  out.editor_id = string_field(record, sig_edid);
  out.bounds = read_bounds(record);
  out.model = string_field(record, sig_modl);

  if (const auto* dnam = find_subrecord(record, sig_dnam)) {
    if (dnam->data.size() != 4) {
      throw EffectVisualsError("ARTO DNAM is " + std::to_string(dnam->data.size()) +
                               " bytes, expected 4");
    }
    out.has_art_type = true;
    out.art_type_raw = read_u32(dnam->data, 0);
    if (out.art_type_raw <= 2) out.art_type = static_cast<ArtObjectType>(out.art_type_raw);
  }
  if (const auto* modc = find_subrecord(record, sig_modc)) {
    if (modc->data.size() != 4) {
      throw EffectVisualsError("ARTO MODC is " + std::to_string(modc->data.size()) +
                               " bytes, expected 4");
    }
    out.color_remapping = read_f32(modc->data, 0);
  }
  out.material_swap = read_link(record, sig_mods, context);
  out.preview_transform = read_link(record, sig_ptrn, context);
  return out;
}

EffectShaderRecord decode_effect_shader(const Plugin& plugin, const FormKey& key) {
  const auto& record = require_record(plugin, key, sig_efsh_record);

  if (record.header.form_version < k_efsh_dnam_min_form_version) {
    throw EffectVisualsError("EFSH form version " + std::to_string(record.header.form_version) +
                             " predates the DNAM layout");
  }
  const auto* dnam = find_subrecord(record, sig_dnam);
  if (dnam == nullptr) throw EffectVisualsError("EFSH DNAM is missing");
  if (dnam->data.size() < k_efsh_dnam_size) {
    throw EffectVisualsError("EFSH DNAM is " + std::to_string(dnam->data.size()) +
                             " bytes, expected at least " + std::to_string(k_efsh_dnam_size));
  }
  const std::span<const std::byte> d{dnam->data};

  EffectShaderRecord out;
  out.editor_id = string_field(record, sig_edid);
  out.fill_texture = string_field(record, sig_icon);
  out.particle_shader_texture = string_field(record, sig_ico2);
  out.holes_texture = string_field(record, sig_nam7);
  out.membrane_palette_texture = string_field(record, sig_nam8);
  out.particle_palette_texture = string_field(record, sig_nam9);
  out.model = string_field(record, sig_modl);

  auto& v = out.data;
  v.membrane_source_blend = read_u32(d, 0);
  v.membrane_blend_op = read_u32(d, 4);
  v.membrane_z_test = read_u32(d, 8);
  v.fill_color_key1 = rgb_at(d, 12);
  v.fill_alpha_fade_in = read_f32(d, 16);
  v.fill_full_alpha_time = read_f32(d, 20);
  v.fill_alpha_fade_out = read_f32(d, 24);
  v.fill_persistent_alpha_ratio = read_f32(d, 28);
  v.fill_alpha_pulse_amplitude = read_f32(d, 32);
  v.fill_alpha_pulse_frequency = read_f32(d, 36);
  v.fill_anim_speed_u = read_f32(d, 40);
  v.fill_anim_speed_v = read_f32(d, 44);
  v.edge_falloff = read_f32(d, 48);
  v.edge_color = rgb_at(d, 52);
  v.edge_alpha_fade_in = read_f32(d, 56);
  v.edge_full_alpha_time = read_f32(d, 60);
  v.edge_alpha_fade_out = read_f32(d, 64);
  v.edge_persistent_alpha_ratio = read_f32(d, 68);
  v.edge_alpha_pulse_amplitude = read_f32(d, 72);
  v.edge_alpha_pulse_frequency = read_f32(d, 76);
  v.fill_full_alpha_ratio = read_f32(d, 80);
  v.edge_full_alpha_ratio = read_f32(d, 84);
  v.membrane_dest_blend = read_u32(d, 88);
  v.holes_start_time = read_f32(d, 92);
  v.holes_end_time = read_f32(d, 96);
  v.holes_start_value = read_f32(d, 100);
  v.holes_end_value = read_f32(d, 104);
  v.fill_color_key2 = rgb_at(d, 112);
  v.fill_color_key3 = rgb_at(d, 116);
  v.unknown_byte = std::to_integer<std::uint8_t>(d[120]);
  for (std::size_t i = 0; i < 3; ++i) {
    v.fill_color_scale[i] = read_f32(d, 121 + i * 4);
    v.fill_color_time[i] = read_f32(d, 133 + i * 4);
  }
  v.flags = read_u32(d, 145);
  v.fill_texture_scale_u = read_f32(d, 149);
  v.fill_texture_scale_v = read_f32(d, 153);
  return out;
}

}
