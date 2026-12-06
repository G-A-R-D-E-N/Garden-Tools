#include "fo4/environment/base_records.hpp"
#include "record_reader.hpp"
#include "fo4/environment/weather_params.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/environment/sound.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <string>

namespace fo4::env {
namespace {

using detail::Reader;

constexpr std::size_t k_light_required_size = 48;
constexpr std::size_t k_distant_lod_slot = 260;
constexpr std::size_t k_water_visual_required_size = 188;
constexpr std::size_t k_water_silt_end = 200;
constexpr std::size_t k_water_visual_full_size = 201;
constexpr std::size_t k_weather_transition_offset = 3;

Record* find_record_to_edit(Plugin& plugin, const FormKey& key, const char (&type)[5]) {
  Record* record = nullptr;
  visit_records(plugin, [&](Record& candidate) {
    if (candidate.form_key == key) {
      if (record != nullptr) throw WorldDecodeError(std::string("duplicate ") + type + " record key");
      record = &candidate;
    }
  });
  if (record == nullptr) return nullptr;
  require_decodable(*record);
  if (record->header.signature != sig(type)) throw WorldDecodeError(std::string("expected a ") + type + " record");
  return record;
}

Subrecord& required_subrecord(Record& record, const char (&type)[5]) {
  Subrecord* slot = nullptr;
  for (auto& sub : record.subrecords) {
    if (sub.signature != sig(type)) continue;
    if (slot != nullptr) throw WorldDecodeError(std::string(type) + " is duplicated");
    slot = &sub;
  }
  if (slot == nullptr) throw WorldDecodeError(std::string(type) + " is missing");
  return *slot;
}

void mark_edited(Plugin& plugin, Record& record) {
  record.original_range.clear();
  record.header.data_size = 0;
  record.uncompressed_size = 0;
  plugin.original_range.clear();
}

std::uint32_t encode_link(const FormKey& key, const PluginFormIdContext& context) {
  try {
    return encode_plugin_form_id(key, context).value();
  } catch (const FormIdError& error) {
    throw WorldDecodeError(std::string("link encode failed: ") + error.what());
  }
}

void append_u32(std::vector<std::byte>& out, std::uint32_t value) {
  std::array<std::byte, 4> bytes{};
  std::memcpy(bytes.data(), &value, 4);
  out.insert(out.end(), bytes.begin(), bytes.end());
}

std::optional<std::string_view> text(const Reader& reader, Signature signature) {
  const auto* sub = reader.unique(signature);
  if (sub == nullptr) return std::nullopt;
  const auto value = zstring_view(*sub);
  if (!value) reader.fail(signature, "is not a single NUL-terminated string");
  return value;
}

std::optional<std::array<float, 3>> vec3(const Reader& reader, Signature signature) {
  const auto* sub = reader.sized(signature, 12);
  if (sub == nullptr) return std::nullopt;
  return reader.vec3(*sub, 0);
}

std::array<std::uint8_t, k_weather_cloud_layers> speed_bytes(const Subrecord& sub) {
  std::array<std::uint8_t, k_weather_cloud_layers> out{};
  for (std::size_t i = 0; i < out.size(); ++i) out[i] = std::to_integer<std::uint8_t>(sub.data[i]);
  return out;
}

void decode_weather_sky(const Reader& reader, std::uint16_t version, WeatherData& out) {
  const auto times = weather_time_slots(version);
  const auto base = sig("00TX").packed();
  for (const auto& sub : reader.ref().record->subrecords) {
    const auto packed = sub.signature.packed();
    if (packed < base || packed >= base + k_weather_cloud_layers) continue;
    const auto text = zstring_view(sub);
    if (!text) reader.fail(sub.signature, "is not a single NUL-terminated string");
    out.cloud_textures[packed - base] = text;
  }
  if (const auto* sub = reader.sized(sig("QNAM"), k_weather_cloud_layers)) out.cloud_speed_x = speed_bytes(*sub);
  if (const auto* sub = reader.sized(sig("RNAM"), k_weather_cloud_layers)) out.cloud_speed_y = speed_bytes(*sub);
  const std::size_t layers = version < 35 ? 4 : k_weather_cloud_layers;
  if (const auto* sub = reader.sized(sig("PNAM"), layers * times * 4)) {
    out.cloud_color_layers = layers;
    out.cloud_color_times = times;
    out.cloud_colors = sub->data;
  }
  if (const auto* sub = reader.sized(sig("JNAM"), k_weather_cloud_layers * times * 4)) {
    for (std::size_t offset = 0; offset < sub->data.size(); offset += 4) out.cloud_alphas.push_back(Reader::f32(*sub, offset));
  }
  if (const auto* sub = reader.sized(sig("NAM1"), 4)) out.disabled_cloud_layers = Reader::u32(*sub, 0);
  out.precipitation = reader.link(sig("MNAM"));
  for (const auto& sub : reader.ref().record->subrecords) {
    if (sub.signature != sig("DALC")) continue;
    if (sub.data.size() != 24 && sub.data.size() != 28 && sub.data.size() != 32) {
      reader.fail(sub.signature, "must be 24, 28 or 32 bytes");
    }
    WeatherAmbient ambient;
    for (std::size_t i = 0; i < ambient.directional.size(); ++i) ambient.directional[i] = Reader::color(sub, i * 4);
    if (sub.data.size() >= 28) ambient.specular = Reader::color(sub, 24);
    if (sub.data.size() == 32) ambient.fresnel = Reader::f32(sub, 28);
    out.ambient.push_back(ambient);
  }
}

void decode_weather_links(const Reader& reader, std::uint16_t version, WeatherData& out) {
  if (const auto* sub = reader.sized(sig("LNAM"), 4)) out.max_cloud_layers = Reader::u32(*sub, 0);
  out.visual_effect = reader.link(sig("NNAM"));
  out.sun_glare_lens = reader.link(sig("GNAM"));
  out.volatility_mult = reader.f32(sig("VNAM"));
  out.visibility_mult = reader.f32(sig("WNAM"));
  out.aurora_model = text(reader, sig("MODL"));
  if (const auto* sub = reader.sized(sig("NAM4"), 128)) {
    for (std::size_t offset = 0; offset < sub->data.size(); offset += 4) out.nam4.push_back(Reader::f32(*sub, offset));
  }
  for (const auto& sub : reader.ref().record->subrecords) {
    const auto signature = sub.signature;
    if (signature == sig("SNAM")) {
      if (sub.data.size() != 8) reader.fail(signature, "must be 8 bytes");
      out.sounds.push_back({reader.link_at(sub, 0), Reader::u32(sub, 4)});
    } else if (signature == sig("TNAM")) {
      if (sub.data.size() != 4) reader.fail(signature, "must be 4 bytes");
      out.sky_statics.push_back(reader.link_at(sub, 0));
    }
  }
  if (const auto* sub = reader.unique(sig("IMSP"))) {
    if (sub->data.size() != weather_imsp_size(version)) reader.fail(sub->signature, "does not match its form version");
    for (std::size_t offset = 0; offset < sub->data.size(); offset += 4) out.image_spaces.push_back(reader.link_at(*sub, offset));
  }
  if (const auto* sub = reader.sized(sig("WGDR"), 4 * k_weather_god_ray_slots)) {
    for (std::size_t offset = 0; offset < sub->data.size(); offset += 4) out.god_rays.push_back(reader.link_at(*sub, offset));
  }
  if (const auto* sub = reader.unique(sig("UNAM"))) {
    if (sub->data.size() != weather_unam_size(version)) reader.fail(sub->signature, "does not match its form version");
    WeatherMagic magic{{reader.link_at(*sub, 0), Reader::f32(*sub, 4)}, {reader.link_at(*sub, 8), std::nullopt}};
    if (sub->data.size() == 24) magic.weather_activate.threshold = Reader::f32(*sub, 12);
    out.magic = magic;
  }
}

}

std::optional<ByteColor> WeatherColors::color(WeatherColorGroup group, std::size_t time) const noexcept {
  const auto index = static_cast<std::size_t>(group);
  if (index >= groups || time >= times) return std::nullopt;
  const auto offset = (index * times + time) * 4;
  return ByteColor{std::to_integer<std::uint8_t>(raw[offset]), std::to_integer<std::uint8_t>(raw[offset + 1]),
                   std::to_integer<std::uint8_t>(raw[offset + 2])};
}

LightFlagInfo describe_light_flags(std::uint32_t flags) {
  const auto has = [flags](std::uint32_t bit) { return (flags & bit) != 0; };
  LightFlagInfo out;
  out.can_be_carried = has(0x2);
  out.flicker = has(0x8);
  out.off_by_default = has(0x20);
  out.pulse = has(0x80);
  out.shadow_spotlight = has(0x400);
  out.shadow_hemisphere = has(0x800);
  out.shadow_omnidirectional = has(0x1000);
  out.nonshadow_spotlight = has(0x4000);
  out.non_specular = has(0x8000);
  out.attenuation_only = has(0x10000);
  out.nonshadow_box = has(0x20000);
  out.ignore_roughness = has(0x40000);
  out.no_rim_lighting = has(0x80000);
  out.ambient_only = has(0x100000);
  out.is_spot = out.shadow_spotlight || out.nonshadow_spotlight;
  out.casts_shadows = out.shadow_spotlight || out.shadow_hemisphere || out.shadow_omnidirectional;
  return out;
}

LightRecordData decode_light(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig("LIGH"));
  LightRecordData out;
  if (const auto* sub = reader.unique(sig("DATA"))) {
    const auto size = sub->data.size();
    if (size < k_light_required_size) reader.fail(sub->signature, "is shorter than its required members");
    if (size % 4 != 0 || size > 64) reader.fail(sub->signature, "ends inside a member or past Weight");
    LightData data;
    data.time = Reader::i32(*sub, 0);
    data.radius = Reader::u32(*sub, 4);
    data.color = Reader::color(*sub, 8);
    data.flags = Reader::u32(*sub, 12);
    data.falloff_exponent = Reader::f32(*sub, 16);
    data.fov = Reader::f32(*sub, 20);
    data.near_clip = Reader::f32(*sub, 24);
    data.flicker_period = Reader::f32(*sub, 28);
    data.flicker_intensity_amplitude = Reader::f32(*sub, 32);
    data.flicker_movement_amplitude = Reader::f32(*sub, 36);
    data.constant = Reader::f32(*sub, 40);
    data.scalar = Reader::f32(*sub, 44);
    if (size >= 52) data.exponent = Reader::f32(*sub, 48);
    if (size >= 56) data.god_rays_near_clip = Reader::f32(*sub, 52);
    if (size >= 60) data.value = Reader::u32(*sub, 56);
    if (size >= 64) data.weight = Reader::f32(*sub, 60);
    out.data = data;
  }
  out.fade = reader.f32(sig("FNAM"));
  out.gobo = text(reader, sig("NAM0"));
  out.lens = reader.link(sig("LNAM"));
  out.god_rays = reader.link(sig("WGDR"));
  return out;
}

std::vector<MagicEffectRow> decode_magic_effects(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref);
  const auto record_type = ref.record->header.signature;
  if (record_type != sig("ALCH") && record_type != sig("ENCH") && record_type != sig("INGR") && record_type != sig("SPEL")) {
    throw WorldDecodeError("expected an ALCH, ENCH, INGR or SPEL record");
  }
  std::vector<MagicEffectRow> out;
  const auto& subrecords = ref.record->subrecords;
  std::size_t index = 0;
  while (index < subrecords.size() && subrecords[index].signature != sig("EFID")) ++index;
  while (index < subrecords.size()) {
    const auto& efid = subrecords[index];
    if (efid.data.size() != 4) reader.fail(efid.signature, "must be four bytes");
    if (index + 1 >= subrecords.size() || subrecords[index + 1].signature != sig("EFIT")) {
      reader.fail(efid.signature, "has no EFIT after it");
    }
    const auto& efit = subrecords[index + 1];
    if (efit.data.size() != 12) reader.fail(efit.signature, "must be twelve bytes");
    MagicEffectRow row;
    row.effect = reader.link_at(efid, 0);
    row.magnitude = Reader::f32(efit, 0);
    row.area = Reader::u32(efit, 4);
    row.duration = Reader::u32(efit, 8);
    index += 2;
    for (bool first = true; index < subrecords.size() && subrecords[index].signature != sig("EFID"); ++index, first = false) {
      const auto signature = subrecords[index].signature;
      if (signature == sig("CTDA")) {
        row.conditional = true;
      } else if (first || (signature != sig("CIS1") && signature != sig("CIS2"))) {
        reader.fail(signature, "is not a condition run (CTDA, CIS1, CIS2) after EFIT");
      }
    }
    out.push_back(row);
  }
  return out;
}

AddOnNodeData decode_add_on_node(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig("ADDN"));
  AddOnNodeData out;
  if (const auto* sub = reader.sized(sig("DATA"), 4)) out.node_index = Reader::u32(*sub, 0);
  out.light = reader.link(sig("LNAM"));
  out.model = text(reader, sig("MODL"));
  if (const auto* sub = reader.sized(sig("DNAM"), 4)) {
    out.master_particle_cap = Reader::u16(*sub, 0);
    out.flags = Reader::u16(*sub, 2);
  }
  return out;
}

BendableSplineData decode_bendable_spline(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig("BNDS"));
  BendableSplineData out;
  if (const auto* sub = reader.unique(sig("DNAM"))) {
    const auto size = sub->data.size();
    if (size != 0 && size != 4 && size != 6 && size != 8 && size != 20 && size != 24 && size != 28) {
      reader.fail(sub->signature, "ends inside a member");
    }
    if (size >= 4) out.default_tiles = Reader::f32(*sub, 0);
    if (size >= 6) out.default_slices = Reader::u16(*sub, 4);
    if (size >= 8) out.tiles_relative_to_length = Reader::u16(*sub, 6) != 0;
    if (size >= 20) out.default_color = std::array<float, 3>{Reader::f32(*sub, 8), Reader::f32(*sub, 12),
                                                            Reader::f32(*sub, 16)};
    if (size >= 24) out.wind_sensibility = Reader::f32(*sub, 20);
    if (size >= 28) out.wind_flexibility = Reader::f32(*sub, 24);
  }
  out.texture = reader.link(sig("TNAM"));
  return out;
}

std::optional<FormKey> decode_layer_parent(const Environment& env, const RecordRef& ref) {
  return Reader(env, ref, sig("LAYR")).link(sig("PNAM"));
}

ClimateData decode_climate(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig("CLMT"));
  ClimateData out;
  if (const auto* sub = reader.unique(sig("WLST"))) {
    if (sub->data.size() % 12 != 0) reader.fail(sub->signature, "must be a multiple of 12 bytes");
    for (std::size_t offset = 0; offset < sub->data.size(); offset += 12) {
      out.weathers.push_back({reader.link_at(*sub, offset), Reader::i32(*sub, offset + 4),
                              reader.link_at(*sub, offset + 8)});
    }
  }
  out.sun_texture = text(reader, sig("FNAM"));
  out.sun_glare_texture = text(reader, sig("GNAM"));
  if (const auto* sub = reader.sized(sig("TNAM"), 6)) {
    const auto byte = [&](std::size_t offset) { return std::to_integer<std::uint8_t>(sub->data[offset]); };
    out.timing = ClimateTiming{byte(0), byte(1), byte(2), byte(3), byte(4), byte(5)};
  }
  return out;
}

bool set_climate_timing(Plugin& plugin, const FormKey& key, const ClimateTiming& timing) {
  auto* record = find_record_to_edit(plugin, key, "CLMT");
  if (record == nullptr) return false;
  auto& slot = required_subrecord(*record, "TNAM");
  if (slot.data.size() != 6) throw WorldDecodeError("CLMT requires a six-byte TNAM");
  const std::array bytes{std::byte{timing.sunrise_begin}, std::byte{timing.sunrise_end},
                         std::byte{timing.sunset_begin}, std::byte{timing.sunset_end},
                         std::byte{timing.volatility}, std::byte{timing.moons_phase_length}};
  if (std::equal(bytes.begin(), bytes.end(), slot.data.begin())) return true;
  std::copy(bytes.begin(), bytes.end(), slot.data.begin());
  mark_edited(plugin, *record);
  return true;
}

bool set_climate_weathers(Plugin& plugin, const FormKey& key, std::span<const ClimateWeather> weathers) {
  auto* record = find_record_to_edit(plugin, key, "CLMT");
  if (record == nullptr) return false;
  const auto context = plugin_form_id_context(plugin);
  std::vector<std::byte> bytes;
  bytes.reserve(weathers.size() * 12);
  for (const auto& entry : weathers) {
    append_u32(bytes, encode_link(entry.weather, context));
    append_u32(bytes, static_cast<std::uint32_t>(entry.chance));
    append_u32(bytes, encode_link(entry.global, context));
  }
  const bool present = std::any_of(record->subrecords.begin(), record->subrecords.end(),
                                   [](const Subrecord& sub) { return sub.signature == sig("WLST"); });
  if (!present) {
    if (bytes.empty()) return true;
    Subrecord list;
    list.signature = sig("WLST");
    list.data = std::move(bytes);
    const auto at = std::find_if(record->subrecords.begin(), record->subrecords.end(),
                                 [](const Subrecord& sub) { return sub.signature != sig("EDID"); });
    record->subrecords.insert(at, std::move(list));
    mark_edited(plugin, *record);
    return true;
  }
  auto& list = required_subrecord(*record, "WLST");
  if (list.data.size() % 12 != 0) throw WorldDecodeError("CLMT WLST must be a multiple of 12 bytes");
  if (bytes == list.data) return true;
  list.data = std::move(bytes);
  mark_edited(plugin, *record);
  return true;
}

WeatherData decode_weather(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig("WTHR"));
  WeatherData out;
  if (const auto* sub = reader.unique(sig("DATA"))) {
    if (sub->data.size() != weather_data_size(ref.record->header.form_version)) {
      reader.fail(sub->signature, "does not match its form version");
    }
    const auto byte = [&](std::size_t offset) { return std::to_integer<std::uint8_t>(sub->data[offset]); };
    WeatherParameters p{byte(0), byte(3), byte(4), byte(5), byte(6), byte(7), byte(8), byte(9), byte(10),
                        byte(11), Reader::color(*sub, 12), byte(15), byte(16), byte(17), byte(18), std::nullopt};
    if (sub->data.size() == 20) p.wind_turbulence = byte(19);
    out.parameters = p;
  }
  if (const auto* sub = reader.unique(sig("NAM0"))) {
    const auto version = ref.record->header.form_version;
    if (sub->data.size() != weather_nam0_size(version)) {
      reader.fail(sub->signature, "does not match its form version");
    }
    out.colors = WeatherColors{weather_time_slots(version), weather_color_groups(version), sub->data};
  }
  if (const auto* sub = reader.unique(sig("FNAM"))) {
    if (sub->data.size() != weather_fnam_size(ref.record->header.form_version)) {
      reader.fail(sub->signature, "does not match its form version");
    }
    for (std::size_t offset = 0; offset < sub->data.size(); offset += 4) {
      out.fog_distances.push_back(Reader::f32(*sub, offset));
    }
  }
  decode_weather_sky(reader, ref.record->header.form_version, out);
  decode_weather_links(reader, ref.record->header.form_version, out);
  return out;
}

bool set_weather_colors(Plugin& plugin, const FormKey& key, WeatherColorGroup group, std::span<const ByteColor> times) {
  auto* record = find_record_to_edit(plugin, key, "WTHR");
  if (record == nullptr) return false;
  const auto version = record->header.form_version;
  auto& nam0 = required_subrecord(*record, "NAM0");
  if (nam0.data.size() != weather_nam0_size(version)) throw WorldDecodeError("NAM0 does not match its form version");
  const auto index = static_cast<std::size_t>(group);
  if (index >= weather_color_groups(version)) throw WorldDecodeError("weather color group is not stored at this form version");
  const auto slots = weather_time_slots(version);
  if (times.size() != slots) throw WorldDecodeError("NAM0 colour group needs one colour per time slot");
  bool changed = false;
  for (std::size_t time = 0; time < slots; ++time) {
    auto* out = nam0.data.data() + (index * slots + time) * 4;
    const std::array bytes{std::byte{times[time].red}, std::byte{times[time].green}, std::byte{times[time].blue}};
    if (std::equal(bytes.begin(), bytes.end(), out)) continue;
    std::copy(bytes.begin(), bytes.end(), out);
    changed = true;
  }
  if (changed) mark_edited(plugin, *record);
  return true;
}

bool set_weather_fog(Plugin& plugin, const FormKey& key, std::span<const float> distances) {
  auto* record = find_record_to_edit(plugin, key, "WTHR");
  if (record == nullptr) return false;
  auto& fnam = required_subrecord(*record, "FNAM");
  const auto size = weather_fnam_size(record->header.form_version);
  if (fnam.data.size() != size || distances.size() * 4 != size) {
    throw WorldDecodeError("FNAM needs one float per stored fog distance");
  }
  std::vector<std::byte> bytes(size);
  std::memcpy(bytes.data(), distances.data(), size);
  if (bytes == fnam.data) return true;
  fnam.data = std::move(bytes);
  mark_edited(plugin, *record);
  return true;
}

bool set_weather_transition(Plugin& plugin, const FormKey& key, std::uint8_t transition_delta) {
  auto* record = find_record_to_edit(plugin, key, "WTHR");
  if (record == nullptr) return false;
  auto& data = required_subrecord(*record, "DATA");
  if (data.data.size() != weather_data_size(record->header.form_version)) {
    throw WorldDecodeError("DATA does not match its form version");
  }
  auto& slot = data.data[k_weather_transition_offset];
  if (slot == std::byte{transition_delta}) return true;
  slot = std::byte{transition_delta};
  mark_edited(plugin, *record);
  return true;
}

std::vector<StaticCollectionPart> decode_static_collection(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig("SCOL"));
  std::vector<StaticCollectionPart> parts;
  bool open = false;
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature == sig("ONAM")) {
      if (sub.data.size() != 4) reader.fail(sub.signature, "must be 4 bytes");
      parts.push_back({reader.link_at(sub, 0), {}});
      open = true;
    } else if (sub.signature == sig("DATA")) {
      if (!open) reader.fail(sub.signature, "does not follow an ONAM");
      if (sub.data.size() % 28 != 0) reader.fail(sub.signature, "must be a multiple of 28 bytes");
      for (std::size_t offset = 0; offset < sub.data.size(); offset += 28) {
        parts.back().placements.push_back({reader.vec3(sub, offset), reader.vec3(sub, offset + 12),
                                           Reader::f32(sub, offset + 24)});
      }
      open = false;
    }
  }
  return parts;
}

StaticDistantLod decode_static_distant_lod(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig("STAT"));
  StaticDistantLod out;
  const auto* sub = reader.unique(sig("MNAM"));
  if (sub == nullptr) return out;
  const auto size = sub->data.size();
  if (size % k_distant_lod_slot != 0 || size > k_distant_lod_slot * k_distant_lod_levels) {
    reader.fail(sub->signature, "must be up to four 260-byte mesh slots");
  }
  out.levels = size / k_distant_lod_slot;
  for (std::size_t level = 0; level < out.levels; ++level) {
    const auto* begin = reinterpret_cast<const char*>(sub->data.data()) + level * k_distant_lod_slot;
    const auto* end = static_cast<const char*>(std::memchr(begin, 0, k_distant_lod_slot));
    if (end == nullptr) reader.fail(sub->signature, "has a mesh slot without a NUL terminator");
    if (end != begin) out.meshes[level] = std::string_view{begin, static_cast<std::size_t>(end - begin)};
  }
  return out;
}

std::optional<FormKey> decode_activator_water_type(const Environment& env, const RecordRef& ref) {
  return Reader(env, ref, sig("ACTI")).link(sig("WNAM"));
}

float transition_hours(std::uint8_t transition_delta, float min_hours, float max_hours) {
  return static_cast<float>(transition_delta) / 255.0f * (max_hours - min_hours) + min_hours;
}

WaterData decode_water(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig("WATR"));
  WaterData out;
  if (const auto* sub = reader.sized(sig("FNAM"), 1)) out.flags = std::to_integer<std::uint8_t>(sub->data[0]);
  if (const auto* sub = reader.unique(sig("DNAM"))) {
    const auto size = sub->data.size();
    if (size < k_water_visual_required_size) reader.fail(sub->signature, "is shorter than its required members");
    if (size > k_water_visual_full_size) reader.fail(sub->signature, "ends past Screen Space Reflections");
    WaterVisual v;
    v.fog_depth_amount = Reader::f32(*sub, 0);
    v.fog_shallow_color = Reader::color(*sub, 4);
    v.fog_deep_color = Reader::color(*sub, 8);
    v.fog_color_shallow_range = Reader::f32(*sub, 12);
    v.fog_color_deep_range = Reader::f32(*sub, 16);
    v.fog_shallow_alpha = Reader::f32(*sub, 20);
    v.fog_deep_alpha = Reader::f32(*sub, 24);
    v.fog_alpha_shallow_range = Reader::f32(*sub, 28);
    v.fog_alpha_deep_range = Reader::f32(*sub, 32);
    v.fog_underwater_color = Reader::color(*sub, 36);
    v.fog_underwater_amount = Reader::f32(*sub, 40);
    v.fog_underwater_near = Reader::f32(*sub, 44);
    v.fog_underwater_far = Reader::f32(*sub, 48);
    v.normal_magnitude = Reader::f32(*sub, 52);
    v.shallow_normal_falloff = Reader::f32(*sub, 56);
    v.deep_normal_falloff = Reader::f32(*sub, 60);
    v.reflectivity_amount = Reader::f32(*sub, 64);
    v.fresnel_amount = Reader::f32(*sub, 68);
    v.surface_effect_falloff = Reader::f32(*sub, 72);
    v.displacement_force = Reader::f32(*sub, 76);
    v.displacement_velocity = Reader::f32(*sub, 80);
    v.displacement_falloff = Reader::f32(*sub, 84);
    v.displacement_dampener = Reader::f32(*sub, 88);
    v.displacement_starting_size = Reader::f32(*sub, 92);
    v.reflection_color = Reader::color(*sub, 96);
    v.sun_specular_power = Reader::f32(*sub, 100);
    v.sun_specular_magnitude = Reader::f32(*sub, 104);
    v.sun_sparkle_power = Reader::f32(*sub, 108);
    v.sun_sparkle_magnitude = Reader::f32(*sub, 112);
    v.interior_specular_radius = Reader::f32(*sub, 116);
    v.interior_specular_brightness = Reader::f32(*sub, 120);
    v.interior_specular_power = Reader::f32(*sub, 124);
    for (std::size_t layer = 0; layer < 3; ++layer) {
      auto& n = v.noise[layer];
      n.wind_direction = Reader::f32(*sub, 128 + layer * 4);
      n.wind_speed = Reader::f32(*sub, 140 + layer * 4);
      n.amplitude_scale = Reader::f32(*sub, 152 + layer * 4);
      n.uv_scale = Reader::f32(*sub, 164 + layer * 4);
      n.noise_falloff = Reader::f32(*sub, 176 + layer * 4);
    }
    if (size >= k_water_silt_end) {
      v.silt_amount = Reader::f32(*sub, 188);
      v.silt_light_color = Reader::color(*sub, 192);
      v.silt_dark_color = Reader::color(*sub, 196);
    }
    if (size >= k_water_visual_full_size) v.screen_space_reflections = sub->data[200] != std::byte{0};
    out.visual = v;
  }
  out.noise_textures = {text(reader, sig("NAM2")), text(reader, sig("NAM3")), text(reader, sig("NAM4"))};
  out.linear_velocity = vec3(reader, sig("NAM0"));
  out.angular_velocity = vec3(reader, sig("NAM1"));
  return out;
}

}

namespace fo4::env {
namespace {

using detail::Reader;
std::string_view string(const Reader& reader, const Subrecord& sub) {
  const auto value = zstring_view(sub);
  if (!value) reader.fail(sub.signature, "must be a single NUL-terminated string");
  return *value;
}

std::optional<std::string_view> sound_text(const Reader& reader, Signature tag) {
  const auto* sub = reader.unique(tag);
  return sub ? std::optional{string(reader, *sub)} : std::nullopt;
}

void links(const Reader& reader, const Subrecord& sub, std::vector<FormKey>& out) {
  if (sub.data.size() % 4 != 0) reader.fail(sub.signature, "must contain complete four-byte links");
  for (std::size_t i = 0; i < sub.data.size(); i += 4) out.push_back(reader.link_at(sub, i));
}

constexpr std::size_t k_max_sound_depth = 8;
constexpr std::size_t k_max_sound_visits = 4096;
constexpr std::size_t k_max_sound_files = 4096;

const RecordRef& linked(const Environment& env, const Record& owner, Signature link,
                        const std::optional<FormKey>& key) {
  const auto* target = key ? env.winner(*key) : nullptr;
  if (target == nullptr) Reader::fail(owner, link, "must link to a loaded sound descriptor");
  return *target;
}

void collect_descriptor(const Environment& env, const RecordRef& ref, std::size_t depth,
                        std::vector<FormKey>& path, std::vector<std::string_view>& out, std::size_t& visits) {
  const auto& record = *ref.record;
  if (depth >= k_max_sound_depth) Reader::fail(record, sig("SNDR"), "exceeds the sound descriptor depth limit");
  if (++visits > k_max_sound_visits) Reader::fail(record, sig("SNDR"), "exceeds the sound descriptor visit limit");
  if (std::find(path.begin(), path.end(), record.form_key) != path.end()) {
    Reader::fail(record, sig("SNDR"), "links back to an ancestor descriptor");
  }
  path.push_back(record.form_key);
  const auto data = decode_sound_descriptor(env, ref);
  if (!data.kind || *data.kind == 0x1EEF540Au) {
    out.insert(out.end(), data.files.begin(), data.files.end());
  } else if (*data.kind == 0x54651A43u) {
    for (const auto& child : data.descriptors) {
      collect_descriptor(env, linked(env, record, sig("DNAM"), child), depth + 1, path, out, visits);
    }
  } else {
    collect_descriptor(env, linked(env, record, sig("BNAM"), data.base_descriptor), depth + 1, path, out, visits);
    for (const auto& rate : data.rate_files) out.push_back(rate.file);
  }
  if (out.size() > k_max_sound_files) Reader::fail(record, sig("SNDR"), "exceeds the sound file limit");
  path.pop_back();
}

}

std::vector<SoundRateFile> decode_sound_rate_files(const Record& record) {
  try {
    return parse_sound_rate_files(record);
  } catch (const RecordShapeError& error) {
    throw WorldDecodeError(error.what());
  }
}

SoundDescriptorData decode_sound_descriptor(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig("SNDR"));
  SoundDescriptorData out;
  if (const auto* kind = reader.sized(sig("CNAM"), 4)) {
    out.kind = Reader::u32(*kind, 0);
    if (out.kind != 0x1EEF540Au && out.kind != 0x54651A43u && out.kind != 0xED157AE3u) {
      reader.fail(sig("CNAM"), "unsupported descriptor kind");
    }
  }
  out.category = reader.link(sig("GNAM"));
  out.alternate = reader.link(sig("SNAM"));
  out.output_model = reader.link(sig("ONAM"));
  if (out.kind == 0xED157AE3u) {
    out.base_descriptor = reader.link(sig("BNAM"));
  } else if (const auto* sub = reader.sized(sig("BNAM"), 6)) {
    out.playback = SoundPlayback{static_cast<std::int8_t>(std::to_integer<std::uint8_t>(sub->data[0])),
                                static_cast<std::int8_t>(std::to_integer<std::uint8_t>(sub->data[1])),
                                std::to_integer<std::uint8_t>(sub->data[2]),
                                std::to_integer<std::uint8_t>(sub->data[3]), Reader::u16(*sub, 4)};
  }
  out.rate_files = decode_sound_rate_files(*ref.record);
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature == sig("ANAM")) out.files.push_back(string(reader, sub));
    else if (sub.signature == sig("LNAM")) {
      if (sub.data.size() != 4) reader.fail(sub.signature, "controls must be four bytes");
      std::array<std::uint8_t, 4> bytes{};
      for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = std::to_integer<std::uint8_t>(sub.data[i]);
      out.controls = bytes;
    } else if (sub.signature == sig("DNAM")) {
      if (sub.data.size() != 4) reader.fail(sub.signature, "must be one descriptor link");
      out.descriptors.push_back(reader.link_at(sub, 0));
    }
  }
  return out;
}

std::optional<SoundRepeat> decode_sound_repeat(const Record& record) {
  try {
    return parse_sound_repeat(record);
  } catch (const RecordShapeError& error) {
    throw WorldDecodeError(error.what());
  }
}

SoundMarkerData decode_sound_marker(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig("SOUN"));
  return {reader.link(sig("SDSC")), decode_sound_repeat(*ref.record)};
}

MusicTypeData decode_music_type(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig("MUSC"));
  MusicTypeData out;
  if (const auto* sub = reader.sized(sig("FNAM"), 4)) out.flags = Reader::u32(*sub, 0);
  if (const auto* sub = reader.sized(sig("PNAM"), 4)) {
    out.priority = Reader::u16(*sub, 0);
    out.ducking_hundredths = Reader::u16(*sub, 2);
  }
  out.fade_duration = reader.f32(sig("WNAM"));
  if (const auto* sub = reader.unique(sig("TNAM"))) links(reader, *sub, out.tracks);
  return out;
}

FootstepData decode_footstep(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig("FSTP"));
  return {reader.link(sig("DATA")), sound_text(reader, sig("ANAM"))};
}

std::array<std::uint32_t, 5> decode_footstep_counts(const Record& record) {
  try {
    return parse_footstep_counts(record);
  } catch (const RecordShapeError& error) {
    throw WorldDecodeError(error.what());
  }
}

FootstepSetData decode_footstep_set(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig("FSTS"));
  FootstepSetData out;
  const auto counts = decode_footstep_counts(*ref.record);
  const auto* data = reader.unique(sig("DATA"));
  if (!data) return out;
  std::size_t offset = 0;
  for (std::size_t category = 5; category-- > 0;) {
    for (std::uint32_t i = 0; i < counts[category]; ++i, offset += 4) {
      out.categories[category].push_back(reader.link_at(*data, offset));
    }
  }
  return out;
}

std::vector<std::string_view> resolve_sound_files(const Environment& env, const RecordRef& ref) {
  std::vector<std::string_view> out;
  std::vector<FormKey> path;
  std::size_t visits = 0;
  if (ref.record->header.signature == sig("SOUN")) {
    const auto marker = decode_sound_marker(env, ref);
    collect_descriptor(env, linked(env, *ref.record, sig("SDSC"), marker.descriptor), 0, path, out, visits);
  } else {
    collect_descriptor(env, ref, 0, path, out, visits);
  }
  return out;
}

std::optional<std::size_t> select_rate_file_index(const std::vector<SoundRateFile>& rate_files, std::uint32_t rpm) {
  std::optional<std::size_t> previous;
  for (std::size_t i = 0; i < rate_files.size(); ++i) {
    if (rate_files[i].rpm == 0) continue;
    if (!previous) {
      previous = i;
      if (rpm <= rate_files[i].rpm) return i;
      continue;
    }
    if (rpm <= rate_files[i].rpm) {
      return rpm - rate_files[*previous].rpm < rate_files[i].rpm - rpm ? *previous : i;
    }
    previous = i;
  }
  return previous;
}

std::size_t select_standard_file_index(std::size_t count, std::size_t draw_index,
                                       std::optional<std::size_t> previous_index) {
  if (draw_index >= count) throw WorldDecodeError("sound file draw is outside the file list");
  if (count > 1 && previous_index && draw_index == *previous_index) return (draw_index + 1) % count;
  return draw_index;
}

double sound_frequency_factor(std::int8_t frequency_shift) {
  return std::clamp(1.0 + frequency_shift * 0.01, 0.1, 2.0);
}

bool sound_is_looping(std::uint8_t loop_control) { return (loop_control & 0x38u) != 0; }

LocationRefTypesData decode_location_ref_types(const Environment& env, const RecordRef& ref) {
  const detail::Reader reader(env, ref, sig("LCTN"));
  LocationRefTypesData out;
  std::set<FormKey> removed;
  const auto try_link = [&](std::uint32_t raw) -> std::optional<FormKey> {
    if (raw == 0u) return std::nullopt;
    try {
      const auto key = env.resolve_link(ref, RawFormId{raw});
      if (key.owner().empty()) return std::nullopt;
      return key;
    } catch (const FormIdError&) {
      return std::nullopt;
    }
  };
  const auto read_i16 = [](const Subrecord& sub, std::size_t offset) {
    std::int16_t value = 0;
    std::memcpy(&value, sub.data.data() + offset, 2);
    return value;
  };
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature != sig("RCSR")) continue;
    for (std::size_t offset = 0; offset + 4 <= sub.data.size(); offset += 4) {
      if (auto key = try_link(detail::Reader::u32(sub, offset))) {
        removed.insert(*key);
        out.removed_refs.push_back(std::move(*key));
      }
    }
  }
  const auto scan_special = [&](Signature sub_sig, bool is_added) {
    for (const auto& sub : ref.record->subrecords) {
      if (sub.signature != sub_sig) continue;
      for (std::size_t offset = 0; offset + 16 <= sub.data.size(); offset += 16) {
        const auto ref_type = try_link(detail::Reader::u32(sub, offset));
        const auto reference = try_link(detail::Reader::u32(sub, offset + 4));
        if (!ref_type || !reference) continue;
        LocationSpecialRef entry;
        entry.ref_type = *ref_type;
        entry.reference = *reference;
        entry.location = try_link(detail::Reader::u32(sub, offset + 8));
        entry.grid_y = read_i16(sub, offset + 12);
        entry.grid_x = read_i16(sub, offset + 14);
        entry.added = is_added;
        entry.removed = removed.contains(*reference);
        out.special_refs.push_back(std::move(entry));
      }
    }
  };
  scan_special(sig("ACSR"), true);
  scan_special(sig("LCSR"), false);
  return out;
}

double sound_sidechain_send(std::uint8_t sidechain_control) { return std::clamp(sidechain_control * 0.01, 0.0, 1.0); }

double sound_small_rumble_send(std::uint8_t rumble_control) { return (rumble_control & 0x0Fu) / 15.0; }

double sound_big_rumble_send(std::uint8_t rumble_control) { return (rumble_control >> 4) / 15.0; }

namespace {

constexpr std::size_t k_imad_dnam_legacy_size = 244;
constexpr std::size_t k_imad_dnam_modern_size = 252;
constexpr std::size_t k_imad_color_key_stride = 20;
constexpr std::size_t k_imad_scalar_key_stride = 8;
constexpr std::uint16_t k_imad_vignette_min_form_version = 118;

struct ImadScalarCurveSpec {
  ImadScalarCurve curve;
  Signature signature;
  std::uint16_t min_form_version;
};

constexpr Signature imad_mult_sig(std::uint8_t index) {
  return Signature::from_bytes(0x44414900u | static_cast<std::uint32_t>(index));
}

constexpr Signature imad_add_sig(std::uint8_t index) {
  return Signature::from_bytes(0x44414940u | static_cast<std::uint32_t>(index));
}

constexpr std::array<ImadScalarCurveSpec, k_imad_scalar_curve_count> k_imad_scalar_specs = {{
    {ImadScalarCurve::blur_radius, Signature::from_string("BNAM"), 0},
    {ImadScalarCurve::double_vision_strength, Signature::from_string("VNAM"), 0},
    {ImadScalarCurve::radial_blur_strength, Signature::from_string("RNAM"), 0},
    {ImadScalarCurve::radial_blur_ramp_up, Signature::from_string("SNAM"), 0},
    {ImadScalarCurve::radial_blur_start, Signature::from_string("UNAM"), 0},
    {ImadScalarCurve::radial_blur_ramp_down, Signature::from_string("NAM1"), 0},
    {ImadScalarCurve::radial_blur_down_start, Signature::from_string("NAM2"), 0},
    {ImadScalarCurve::dof_strength, Signature::from_string("WNAM"), 0},
    {ImadScalarCurve::dof_distance, Signature::from_string("XNAM"), 0},
    {ImadScalarCurve::dof_range, Signature::from_string("YNAM"), 0},
    {ImadScalarCurve::dof_vignette_radius, Signature::from_string("NAM5"), k_imad_vignette_min_form_version},
    {ImadScalarCurve::dof_vignette_strength, Signature::from_string("NAM6"), k_imad_vignette_min_form_version},
    {ImadScalarCurve::motion_blur_strength, Signature::from_string("NAM4"), 0},
    {ImadScalarCurve::hdr_eye_adapt_speed_mult, imad_mult_sig(0), 0},
    {ImadScalarCurve::hdr_eye_adapt_speed_add, imad_add_sig(0), 0},
    {ImadScalarCurve::hdr_bloom_blur_radius_mult, imad_mult_sig(1), 0},
    {ImadScalarCurve::hdr_bloom_blur_radius_add, imad_add_sig(1), 0},
    {ImadScalarCurve::hdr_bloom_threshold_mult, imad_mult_sig(2), 0},
    {ImadScalarCurve::hdr_bloom_threshold_add, imad_add_sig(2), 0},
    {ImadScalarCurve::hdr_bloom_scale_mult, imad_mult_sig(3), 0},
    {ImadScalarCurve::hdr_bloom_scale_add, imad_add_sig(3), 0},
    {ImadScalarCurve::hdr_target_lum_min_mult, imad_mult_sig(4), 0},
    {ImadScalarCurve::hdr_target_lum_min_add, imad_add_sig(4), 0},
    {ImadScalarCurve::hdr_target_lum_max_mult, imad_mult_sig(5), 0},
    {ImadScalarCurve::hdr_target_lum_max_add, imad_add_sig(5), 0},
    {ImadScalarCurve::hdr_sunlight_scale_mult, imad_mult_sig(6), 0},
    {ImadScalarCurve::hdr_sunlight_scale_add, imad_add_sig(6), 0},
    {ImadScalarCurve::hdr_sky_scale_mult, imad_mult_sig(7), 0},
    {ImadScalarCurve::hdr_sky_scale_add, imad_add_sig(7), 0},
    {ImadScalarCurve::hdr_unused_8_mult, imad_mult_sig(8), 0},
    {ImadScalarCurve::hdr_unused_8_add, imad_add_sig(8), 0},
    {ImadScalarCurve::hdr_unused_9_mult, imad_mult_sig(9), 0},
    {ImadScalarCurve::hdr_unused_9_add, imad_add_sig(9), 0},
    {ImadScalarCurve::hdr_unused_10_mult, imad_mult_sig(10), 0},
    {ImadScalarCurve::hdr_unused_10_add, imad_add_sig(10), 0},
    {ImadScalarCurve::hdr_unused_11_mult, imad_mult_sig(11), 0},
    {ImadScalarCurve::hdr_unused_11_add, imad_add_sig(11), 0},
    {ImadScalarCurve::hdr_unused_12_mult, imad_mult_sig(12), 0},
    {ImadScalarCurve::hdr_unused_12_add, imad_add_sig(12), 0},
    {ImadScalarCurve::hdr_unused_13_mult, imad_mult_sig(13), 0},
    {ImadScalarCurve::hdr_unused_13_add, imad_add_sig(13), 0},
    {ImadScalarCurve::hdr_unused_14_mult, imad_mult_sig(14), 0},
    {ImadScalarCurve::hdr_unused_14_add, imad_add_sig(14), 0},
    {ImadScalarCurve::hdr_unused_15_mult, imad_mult_sig(15), 0},
    {ImadScalarCurve::hdr_unused_15_add, imad_add_sig(15), 0},
    {ImadScalarCurve::hdr_unused_16_mult, imad_mult_sig(16), 0},
    {ImadScalarCurve::hdr_unused_16_add, imad_add_sig(16), 0},
    {ImadScalarCurve::cinematic_saturation_mult, imad_mult_sig(17), 0},
    {ImadScalarCurve::cinematic_saturation_add, imad_add_sig(17), 0},
    {ImadScalarCurve::cinematic_brightness_mult, imad_mult_sig(18), 0},
    {ImadScalarCurve::cinematic_brightness_add, imad_add_sig(18), 0},
    {ImadScalarCurve::cinematic_contrast_mult, imad_mult_sig(19), 0},
    {ImadScalarCurve::cinematic_contrast_add, imad_add_sig(19), 0},
    {ImadScalarCurve::cinematic_unused_mult, imad_mult_sig(20), 0},
    {ImadScalarCurve::cinematic_unused_add, imad_add_sig(20), 0},
}};

std::vector<ImadColorKey> decode_imad_color_curve(const Reader& reader, Signature signature) {
  const auto* sub = reader.unique(signature);
  if (sub == nullptr) return {};
  if (sub->data.size() % k_imad_color_key_stride != 0) {
    reader.fail(signature, "must be a multiple of 20 bytes");
  }
  const std::size_t count = sub->data.size() / k_imad_color_key_stride;
  std::vector<ImadColorKey> keys;
  keys.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    const std::size_t off = i * k_imad_color_key_stride;
    keys.push_back({
        Reader::f32(*sub, off),
        Reader::f32(*sub, off + 4),
        Reader::f32(*sub, off + 8),
        Reader::f32(*sub, off + 12),
        Reader::f32(*sub, off + 16),
    });
  }
  return keys;
}

std::vector<ImadScalarKey> decode_imad_scalar_curve(const Reader& reader, Signature signature) {
  const auto* sub = reader.unique(signature);
  if (sub == nullptr) return {};
  if (sub->data.size() % k_imad_scalar_key_stride != 0) {
    reader.fail(signature, "must be a multiple of 8 bytes");
  }
  const std::size_t count = sub->data.size() / k_imad_scalar_key_stride;
  std::vector<ImadScalarKey> keys;
  keys.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    const std::size_t off = i * k_imad_scalar_key_stride;
    keys.push_back({Reader::f32(*sub, off), Reader::f32(*sub, off + 4)});
  }
  return keys;
}

}

ImageSpaceModifierData decode_image_space_modifier(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig("IMAD"));
  ImageSpaceModifierData out;
  if (const auto* dnam = reader.unique(sig("DNAM"))) {
    if (dnam->data.size() != k_imad_dnam_legacy_size && dnam->data.size() != k_imad_dnam_modern_size) {
      reader.fail(sig("DNAM"), "must be 244 or 252 bytes");
    }
    ImadData d;
    d.animatable_flags = Reader::u32(*dnam, 0);
    d.duration = Reader::f32(*dnam, 4);
    d.radial_blur_use_target = Reader::u32(*dnam, 200);
    d.radial_blur_center = {Reader::f32(*dnam, 204), Reader::f32(*dnam, 208)};
    d.dof_use_target = std::to_integer<std::uint8_t>(dnam->data[224]);
    d.dof_flags = std::to_integer<std::uint8_t>(dnam->data[225]);
    out.data = d;
  }
  out.tint_keys = decode_imad_color_curve(reader, sig("TNAM"));
  out.fade_keys = decode_imad_color_curve(reader, sig("NAM3"));
  const std::uint16_t form_version = ref.record->header.form_version;
  for (const auto& spec : k_imad_scalar_specs) {
    if (form_version < spec.min_form_version) continue;
    out.scalar_curves[static_cast<std::size_t>(spec.curve)] = decode_imad_scalar_curve(reader, spec.signature);
  }
  return out;
}

float evaluate_imad_scalar(std::span<const ImadScalarKey> keys, float time, float default_value) noexcept {
  if (keys.empty() || std::isnan(time)) return default_value;
  if (keys.size() == 1u || time <= keys.front().time) return keys.front().value;
  for (std::size_t i = 0; i + 1u < keys.size(); ++i) {
    if (time <= keys[i + 1u].time) {
      const float span = keys[i + 1u].time - keys[i].time;
      if (span <= 0.0f) return keys[i + 1u].value;
      const float alpha = (time - keys[i].time) / span;
      return keys[i].value + (keys[i + 1u].value - keys[i].value) * alpha;
    }
  }
  return keys.back().value;
}

ImadColorSample evaluate_imad_color(std::span<const ImadColorKey> keys, float time,
                                    ImadColorSample default_color) noexcept {
  if (keys.empty() || std::isnan(time)) return default_color;
  if (keys.size() == 1u || time <= keys.front().time) {
    const auto& k = keys.front();
    return {k.r, k.g, k.b, k.a};
  }
  for (std::size_t i = 0; i + 1u < keys.size(); ++i) {
    if (time <= keys[i + 1u].time) {
      const auto& a = keys[i];
      const auto& b = keys[i + 1u];
      const float span = b.time - a.time;
      if (span <= 0.0f) return {b.r, b.g, b.b, b.a};
      const float t = (time - a.time) / span;
      return {
          a.r + (b.r - a.r) * t,
          a.g + (b.g - a.g) * t,
          a.b + (b.b - a.b) * t,
          a.a + (b.a - a.a) * t,
      };
    }
  }
  const auto& last = keys.back();
  return {last.r, last.g, last.b, last.a};
}

}
