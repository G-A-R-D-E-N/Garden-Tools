#include "fo4/forms/volumetric_lighting.hpp"

#include "fo4/binary/checked.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <span>
#include <string_view>

namespace fo4::forms {
namespace {

using fo4::binary::checked::read_f32;

const Signature sig_gdry_record = Signature::from_string("GDRY");
const Signature sig_voli_record = Signature::from_string("VOLI");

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
  if (record == nullptr) throw VolumetricLightingError("no such record: " + key.to_string());
  if (record->header.signature != expected) {
    throw VolumetricLightingError(key.to_string() + " is a " + record->header.signature.to_string() +
                                  ", not a " + expected.to_string());
  }
  return *record;
}

std::optional<float> optional_f32(const Record& record, std::string_view tag) {
  const auto sig = Signature::from_string(tag);
  const auto* sub = find_subrecord(record, sig);
  if (sub == nullptr) return std::nullopt;
  if (sub->data.size() != 4) {
    throw VolumetricLightingError(record.header.signature.to_string() + " " + sig.to_string() +
                                  " is " + std::to_string(sub->data.size()) + " bytes, expected 4");
  }
  return read_f32(sub->data, 0);
}

}  // namespace

GodRaysRecord decode_god_rays(const Plugin& plugin, const FormKey& key) {
  const auto& record = require_record(plugin, key, sig_gdry_record);
  const auto* data = find_subrecord(record, sig_data);
  if (data == nullptr) throw VolumetricLightingError("GDRY DATA is missing");
  if (data->data.size() != k_gdry_data_size) {
    throw VolumetricLightingError("GDRY DATA is " + std::to_string(data->data.size()) +
                                  " bytes, expected " + std::to_string(k_gdry_data_size));
  }

  const std::span<const std::byte> d{data->data};
  GodRaysRecord out;
  if (const auto* edid = find_subrecord(record, sig_edid)) out.editor_id = read_zstring(edid->data);
  out.back_color = {read_f32(d, 0), read_f32(d, 4), read_f32(d, 8)};
  out.forward_color = {read_f32(d, 12), read_f32(d, 16), read_f32(d, 20)};
  out.intensity = read_f32(d, 24);
  out.air_color_scale = read_f32(d, 28);
  out.back_color_scale = read_f32(d, 32);
  out.forward_color_scale = read_f32(d, 36);
  out.back_phase = read_f32(d, 40);
  out.air_color = {read_f32(d, 44), read_f32(d, 48), read_f32(d, 52)};
  out.forward_phase = read_f32(d, 56);
  return out;
}

VolumetricLightingRecord decode_volumetric_lighting(const Plugin& plugin, const FormKey& key) {
  const auto& record = require_record(plugin, key, sig_voli_record);

  VolumetricLightingRecord out;
  if (const auto* edid = find_subrecord(record, sig_edid)) out.editor_id = read_zstring(edid->data);
  out.intensity = optional_f32(record, "CNAM");
  out.custom_color_contribution = optional_f32(record, "DNAM");
  out.color_red = optional_f32(record, "ENAM");
  out.color_green = optional_f32(record, "FNAM");
  out.color_blue = optional_f32(record, "GNAM");
  out.density_contribution = optional_f32(record, "HNAM");
  out.density_size = optional_f32(record, "INAM");
  out.density_wind_speed = optional_f32(record, "JNAM");
  out.density_falling_speed = optional_f32(record, "KNAM");
  out.phase_contribution = optional_f32(record, "LNAM");
  out.phase_scattering = optional_f32(record, "MNAM");
  out.falloff_range_factor = optional_f32(record, "NNAM");
  out.noise_contribution = optional_f32(record, "ONAM");
  return out;
}

}  // namespace fo4::forms
