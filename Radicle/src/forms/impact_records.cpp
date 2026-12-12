#include "fo4/forms/impact_records.hpp"

#include "fo4/binary/checked.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"


namespace fo4::forms {
namespace {

using fo4::binary::checked::read_f32;
using fo4::binary::checked::read_u32;

const Signature sig_ipct_local = Signature::from_string("IPCT");

std::string read_zstring(std::span<const std::byte> data) {
  std::string value;
  for (const auto byte : data) {
    const auto ch = std::to_integer<unsigned char>(byte);
    if (ch == 0) break;
    value.push_back(static_cast<char>(ch));
  }
  return value;
}

std::uint8_t u8_at(std::span<const std::byte> data, std::size_t offset) {
  return std::to_integer<std::uint8_t>(data[offset]);
}

const Record& require_record(const Plugin& plugin, const FormKey& key, Signature expected) {
  const auto* record = find_record(plugin, key);
  if (record == nullptr) throw ImpactRecordError("no such record: " + key.to_string());
  if (record->header.signature != expected) {
    throw ImpactRecordError(key.to_string() + " is a " + record->header.signature.to_string() +
                            ", not a " + expected.to_string());
  }
  return *record;
}

const Subrecord* optional_sized(const Record& record, Signature signature, std::size_t size) {
  const auto* sub = find_subrecord(record, signature);
  if (sub != nullptr && sub->data.size() != size) {
    throw ImpactRecordError(record.header.signature.to_string() + " " + signature.to_string() +
                            " is " + std::to_string(sub->data.size()) + " bytes, expected " +
                            std::to_string(size));
  }
  return sub;
}

FormKey decode_slot(std::span<const std::byte> data, std::size_t offset,
                    const PluginFormIdContext& context) {
  const auto raw = RawFormId{read_u32(data, offset)};
  if (raw.is_null()) return FormKey{};
  return resolve_plugin_form_id(raw, context);
}

std::optional<FormKey> optional_link(const Record& record, std::string_view signature,
                                     const PluginFormIdContext& context) {
  const auto* sub = optional_sized(record, Signature::from_string(signature), 4);
  if (sub == nullptr) return std::nullopt;
  return decode_slot(sub->data, 0, context);
}

}  // namespace

Impact decode_impact(const Plugin& plugin, const FormKey& key) {
  const auto& record = require_record(plugin, key, sig_ipct_local);
  const auto context = plugin_form_id_context(plugin);

  const auto* data = optional_sized(record, sig_data, k_ipct_data_size);
  if (data == nullptr) throw ImpactRecordError("IPCT DATA is missing");

  Impact out;
  if (const auto* edid = find_subrecord(record, sig_edid)) out.editor_id = read_zstring(edid->data);
  if (const auto* modl = find_subrecord(record, sig_modl)) out.model = read_zstring(modl->data);
  if (const auto* modt = find_subrecord(record, sig_modt)) {
    out.model_texture_data = std::vector<std::byte>{modt->data.begin(), modt->data.end()};
  }
  if (const auto* modc = optional_sized(record, Signature::from_string("MODC"), 4)) {
    out.model_color_remapping = read_f32(modc->data, 0);
  }
  out.material_swap = optional_link(record, "MODS", context);

  const auto& d = data->data;
  out.effect_duration = read_f32(d, 0);
  out.effect_orientation = read_u32(d, 4);
  out.angle_threshold = read_f32(d, 8);
  out.placement_radius = read_f32(d, 12);
  out.sound_level = read_u32(d, 16);
  out.flags = u8_at(d, 20);
  out.impact_result = u8_at(d, 21);

  if (const auto* dodt = optional_sized(record, sig_dodt, k_ipct_dodt_size)) {
    const auto& b = dodt->data;
    ImpactDecal decal;
    decal.min_width = read_f32(b, 0);
    decal.max_width = read_f32(b, 4);
    decal.min_height = read_f32(b, 8);
    decal.max_height = read_f32(b, 12);
    decal.depth = read_f32(b, 16);
    decal.shininess = read_f32(b, 20);
    decal.parallax_scale = read_f32(b, 24);
    decal.parallax_passes = u8_at(b, 28);
    decal.flags = u8_at(b, 29);
    decal.color_red = u8_at(b, 32);
    decal.color_green = u8_at(b, 33);
    decal.color_blue = u8_at(b, 34);
    out.decal = decal;
  }

  out.texture_set = optional_link(record, "DNAM", context);
  out.secondary_texture_set = optional_link(record, "ENAM", context);
  out.sound1 = optional_link(record, "SNAM", context);
  out.sound2 = optional_link(record, "NAM1", context);
  out.hazard = optional_link(record, "NAM2", context);
  out.footstep_explosion = optional_link(record, "NAM3", context);
  if (const auto* fnam = optional_sized(record, Signature::from_string("FNAM"), 4)) {
    out.footstep_particle_max_distance = read_f32(fnam->data, 0);
  }
  return out;
}

ImpactDataSet decode_impact_data_set(const Plugin& plugin, const FormKey& key) {
  const auto& record = require_record(plugin, key, sig_ipds);
  const auto context = plugin_form_id_context(plugin);

  ImpactDataSet out;
  if (const auto* edid = find_subrecord(record, sig_edid)) out.editor_id = read_zstring(edid->data);
  for (const auto& sub : record.subrecords) {
    if (sub.signature != sig_pnam) continue;
    if (sub.data.size() != k_ipds_pnam_size) {
      throw ImpactRecordError("IPDS PNAM is " + std::to_string(sub.data.size()) +
                              " bytes, expected " + std::to_string(k_ipds_pnam_size));
    }
    out.impacts.emplace_back(decode_slot(sub.data, 0, context), decode_slot(sub.data, 4, context));
  }
  return out;
}

}  // namespace fo4::forms
