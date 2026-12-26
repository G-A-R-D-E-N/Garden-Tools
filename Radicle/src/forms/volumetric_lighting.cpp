#include "fo4/forms/volumetric_lighting.hpp"
#include "form_io.hpp"

namespace fo4::forms {

GodRaysRecord decode_god_rays(const Plugin& plugin, const FormKey& key) {
  const auto& record = fio::require_record<VolumetricLightingError>(plugin, key, fo4::sig("GDRY"));
  const auto& d = fio::require_sized<VolumetricLightingError>(record, sig_data, k_gdry_data_size).data;
  const auto f = [&](std::size_t o) { return fo4::binary::checked::read_f32(d, o); };

  GodRaysRecord out;
  out.editor_id = fio::string_field(record, sig_edid);
  out.back_color = {f(0), f(4), f(8)};
  out.forward_color = {f(12), f(16), f(20)};
  out.intensity = f(24);
  out.air_color_scale = f(28);
  out.back_color_scale = f(32);
  out.forward_color_scale = f(36);
  out.back_phase = f(40);
  out.air_color = {f(44), f(48), f(52)};
  out.forward_phase = f(56);
  return out;
}

VolumetricLightingRecord decode_volumetric_lighting(const Plugin& plugin, const FormKey& key) {
  const auto& record = fio::require_record<VolumetricLightingError>(plugin, key, fo4::sig("VOLI"));
  const auto f = [&](std::string_view tag) { return fio::optional_f32<VolumetricLightingError>(record, fo4::sig(tag)); };

  VolumetricLightingRecord out;
  out.editor_id = fio::string_field(record, sig_edid);
  out.intensity = f("CNAM");
  out.custom_color_contribution = f("DNAM");
  out.color_red = f("ENAM");
  out.color_green = f("FNAM");
  out.color_blue = f("GNAM");
  out.density_contribution = f("HNAM");
  out.density_size = f("INAM");
  out.density_wind_speed = f("JNAM");
  out.density_falling_speed = f("KNAM");
  out.phase_contribution = f("LNAM");
  out.phase_scattering = f("MNAM");
  out.falloff_range_factor = f("NNAM");
  out.noise_contribution = f("ONAM");
  return out;
}

}  // namespace fo4::forms
