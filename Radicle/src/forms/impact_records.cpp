#include "fo4/forms/impact_records.hpp"
#include "form_io.hpp"

namespace fo4::forms {

Impact decode_impact(const Plugin& plugin, const FormKey& key) {
  const auto& record = fio::require_record<ImpactRecordError>(plugin, key, fo4::sig("IPCT"));
  const auto ctx = plugin_form_id_context(plugin);
  const auto& data = fio::require_sized<ImpactRecordError>(record, sig_data, k_ipct_data_size);
  const auto link = [&](std::string_view tag) { return fio::optional_link<ImpactRecordError>(record, fo4::sig(tag), ctx); };

  Impact out;
  out.editor_id = fio::string_field(record, sig_edid);
  if (const auto* modl = find_subrecord(record, sig_modl)) {
    out.model = fio::read_zstring_lossy(modl->data);
  }
  if (const auto* modt = find_subrecord(record, sig_modt)) {
    out.model_texture_data = std::vector<std::byte>{modt->data.begin(), modt->data.end()};
  }
  out.model_color_remapping = fio::optional_f32<ImpactRecordError>(record, fo4::sig("MODC"));
  out.material_swap = link("MODS");

  const auto& d = data.data;
  out.effect_duration = fo4::binary::checked::read_f32(d, 0);
  out.effect_orientation = fo4::binary::checked::read_u32(d, 4);
  out.angle_threshold = fo4::binary::checked::read_f32(d, 8);
  out.placement_radius = fo4::binary::checked::read_f32(d, 12);
  out.sound_level = fo4::binary::checked::read_u32(d, 16);
  out.flags = fio::u8_at(d, 20);
  out.impact_result = fio::u8_at(d, 21);

  if (const auto* dodt = fio::optional_sized<ImpactRecordError>(record, sig_dodt, k_ipct_dodt_size)) {
    const auto& b = dodt->data;
    out.decal = ImpactDecal{
        fo4::binary::checked::read_f32(b, 0),  fo4::binary::checked::read_f32(b, 4),
        fo4::binary::checked::read_f32(b, 8),  fo4::binary::checked::read_f32(b, 12),
        fo4::binary::checked::read_f32(b, 16), fo4::binary::checked::read_f32(b, 20),
        fo4::binary::checked::read_f32(b, 24), fio::u8_at(b, 28),
        fio::u8_at(b, 29),                     fio::u8_at(b, 32),
        fio::u8_at(b, 33),                     fio::u8_at(b, 34)};
  }

  out.texture_set = link("DNAM");
  out.secondary_texture_set = link("ENAM");
  out.sound1 = link("SNAM");
  out.sound2 = link("NAM1");
  out.hazard = link("NAM2");
  out.footstep_explosion = link("NAM3");
  out.footstep_particle_max_distance = fio::optional_f32<ImpactRecordError>(record, fo4::sig("FNAM"));
  return out;
}

ImpactDataSet decode_impact_data_set(const Plugin& plugin, const FormKey& key) {
  const auto& record = fio::require_record<ImpactRecordError>(plugin, key, sig_ipds);
  const auto ctx = plugin_form_id_context(plugin);
  ImpactDataSet out;
  out.editor_id = fio::string_field(record, sig_edid);
  for (const auto& sub : record.subrecords) {
    if (sub.signature != sig_pnam) {
      continue;
    }
    if (sub.data.size() != k_ipds_pnam_size) {
      throw ImpactRecordError("IPDS PNAM is " + std::to_string(sub.data.size()) +
                              " bytes, expected " + std::to_string(k_ipds_pnam_size));
    }
    out.impacts.emplace_back(fio::decode_slot(sub.data, 0, ctx), fio::decode_slot(sub.data, 4, ctx));
  }
  return out;
}

}  // namespace fo4::forms
