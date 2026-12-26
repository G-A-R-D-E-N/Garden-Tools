#include "fo4/forms/weather.hpp"
#include "form_io.hpp"

#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/record_edit.hpp"

#include <algorithm>
#include <array>
#include <string_view>

namespace fo4::forms {
namespace {

constexpr std::uint16_t k_weather_legacy_cloud_form_version = 35;
constexpr std::uint32_t k_cloud_tex_base = Signature::from_string("00TX").packed();

std::uint32_t read_u32(std::span<const std::byte> data, std::size_t offset) {
  if (offset + 4 > data.size()) {
    throw WeatherError("WTHR payload truncated while reading u32");
  }
  return fio::read_le<std::uint32_t>(data, offset);
}

float read_f32(std::span<const std::byte> data, std::size_t offset) {
  if (offset + 4 > data.size()) {
    throw WeatherError("WTHR payload truncated while reading f32");
  }
  return fio::read_le<float>(data, offset);
}

std::optional<std::string> decode_zstring(const std::vector<std::byte>& data) {
  if (data.empty() || data.back() != std::byte{0} ||
      std::find(data.begin(), data.end() - 1, std::byte{0}) != data.end() - 1) {
    return std::nullopt;
  }
  return std::string(reinterpret_cast<const char*>(data.data()), data.size() - 1);
}

std::optional<FormKey> decode_optional_form(const PluginFormIdContext& ctx,
                                            std::span<const std::byte> data,
                                            std::size_t offset,
                                            std::string_view label) {
  const auto raw = RawFormId{read_u32(data, offset)};
  if (raw.is_null()) {
    return std::nullopt;
  }
  try {
    return resolve_plugin_form_id(raw, ctx);
  } catch (const FormIdError& error) {
    throw WeatherError(std::string(label) + " FormID resolve failed: " + error.what());
  }
}

const Subrecord* unique_optional(const Record& record, Signature signature, std::string_view name) {
  const Subrecord* found = nullptr;
  for (const auto& sub : record.subrecords) {
    if (sub.signature != signature) {
      continue;
    }
    if (found != nullptr) {
      throw WeatherError("WTHR contains duplicate " + std::string(name));
    }
    found = &sub;
  }
  return found;
}

const Subrecord& unique_required(const Record& record, Signature signature, std::string_view name) {
  const auto* found = unique_optional(record, signature, name);
  if (found == nullptr) {
    throw WeatherError("WTHR is missing required " + std::string(name));
  }
  return *found;
}

const Subrecord& require_exact(const Record& record, Signature sig, std::string_view name, std::size_t size) {
  const auto& sub = unique_required(record, sig, name);
  if (sub.data.size() != size) {
    throw WeatherError(std::string(name) + " must be exactly " + std::to_string(size) + " bytes");
  }
  return sub;
}

const Subrecord& require_versioned(const Record& record, Signature sig, std::string_view name, std::size_t size) {
  const auto& sub = unique_required(record, sig, name);
  if (sub.data.size() != size) {
    throw WeatherError(std::string(name) + " size does not match its form version");
  }
  return sub;
}

void decode_clouds(Weather& result, const Record& record) {
  for (const auto& sub : record.subrecords) {
    const auto packed = sub.signature.packed();
    if (packed >= k_cloud_tex_base && packed < k_cloud_tex_base + k_weather_cloud_layer_slots) {
      const auto text = decode_zstring(sub.data);
      if (!text) {
        throw WeatherError("cloud texture subrecord is not a NUL-terminated path");
      }
      result.cloud_textures[packed - k_cloud_tex_base] = *text;
    }
  }
  const auto copy_speeds = [&](auto& out, Signature sig, std::string_view name) {
    const auto& sub = require_exact(record, sig, name, k_weather_cloud_layer_slots);
    for (std::size_t i = 0; i < k_weather_cloud_layer_slots; ++i) {
      out[i] = fio::u8_at(sub.data, i);
    }
  };
  copy_speeds(result.cloud_speed_y, sig_rnam, "RNAM");
  copy_speeds(result.cloud_speed_x, sig_qnam, "QNAM");

  const std::size_t layers = result.form_version < k_weather_legacy_cloud_form_version ? 4u : k_weather_cloud_layer_slots;
  const auto& pnam = require_versioned(record, sig_pnam, "PNAM", layers * weather_time_slots(result.form_version) * 4);
  result.cloud_color_layer_count = static_cast<std::uint32_t>(layers);
  result.cloud_colors.resize(pnam.data.size() / 4);
  for (std::size_t i = 0; i < result.cloud_colors.size(); ++i) {
    result.cloud_colors[i] = read_u32(pnam.data, i * 4);
  }

  const auto& jnam = require_versioned(record, sig_jnam, "JNAM",
                                       k_weather_cloud_layer_slots * weather_time_slots(result.form_version) * 4);
  if (jnam.data.size() / k_weather_cloud_layer_slots != result.cloud_colors.size() * 4 / result.cloud_color_layer_count) {
    throw WeatherError("JNAM times per layer do not match PNAM");
  }
  result.cloud_alphas.resize(jnam.data.size() / 4);
  for (std::size_t i = 0; i < result.cloud_alphas.size(); ++i) {
    result.cloud_alphas[i] = read_f32(jnam.data, i * 4);
  }
}

void decode_lists(Weather& result, const Record& record, const PluginFormIdContext& ctx) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature == sig_snam) {
      if (sub.data.size() != 8) {
        throw WeatherError("SNAM must be exactly 8 bytes");
      }
      result.snam.push_back({decode_optional_form(ctx, sub.data, 0, "SNAM"), read_u32(sub.data, 4)});
    } else if (sub.signature == sig_tnam) {
      if (sub.data.size() != 4) {
        throw WeatherError("TNAM must be exactly 4 bytes");
      }
      result.tnam.push_back(decode_optional_form(ctx, sub.data, 0, "TNAM"));
    } else if (sub.signature == sig_dalc) {
      if (sub.data.size() != 24 && sub.data.size() != 28 && sub.data.size() != 32) {
        throw WeatherError("DALC must be 24, 28, or 32 bytes");
      }
      WeatherAmbientColors a;
      for (std::size_t i = 0; i < a.directional.size(); ++i) {
        a.directional[i] = read_u32(sub.data, i * 4);
      }
      if (sub.data.size() >= 28) {
        a.specular = read_u32(sub.data, 24);
      }
      if (sub.data.size() == 32) {
        a.fresnel = read_f32(sub.data, 28);
      }
      result.dalc.push_back(a);
    }
  }
  if (result.dalc.size() != weather_dalc_count(result.form_version)) {
    throw WeatherError("WTHR DALC count does not match its form version");
  }
}

void decode_tail(Weather& result, const Record& record, const PluginFormIdContext& ctx) {
  if (const auto* wgdr = unique_optional(record, sig_wgdr, "WGDR")) {
    if (wgdr->data.size() != 32) {
      throw WeatherError("WGDR must be exactly 32 bytes");
    }
    result.has_wgdr = true;
    for (std::size_t i = 0; i < k_weather_god_ray_slots; ++i) {
      result.wgdr[i] = decode_optional_form(ctx, wgdr->data, i * 4, "WGDR");
    }
  }
  if (const auto* gnam = unique_optional(record, sig_gnam, "GNAM")) {
    if (gnam->data.size() != 4) {
      throw WeatherError("GNAM must be exactly 4 bytes");
    }
    result.gnam = decode_optional_form(ctx, gnam->data, 0, "GNAM");
  }
  if (const auto* modl = unique_optional(record, sig_modl, "MODL")) {
    result.modl = decode_zstring(modl->data);
    if (!result.modl) {
      throw WeatherError("MODL is not a NUL-terminated path");
    }
  }
  if (const auto* modt = unique_optional(record, sig_modt, "MODT")) {
    result.modt = modt->data;
  }
  if (const auto* unam = unique_optional(record, sig_unam, "UNAM")) {
    if (unam->data.size() != weather_unam_size(result.form_version)) {
      throw WeatherError("UNAM size does not match its form version");
    }
    result.has_unam = true;
    result.unam[0] = {decode_optional_form(ctx, unam->data, 0, "UNAM+00"), read_f32(unam->data, 4)};
    result.unam[1].spell = decode_optional_form(ctx, unam->data, 8, "UNAM+08");
    if (unam->data.size() == 24) {
      result.unam[1].threshold = read_f32(unam->data, 12);
    }
  }
  const auto opt_f32 = [&](Signature sig, std::string_view name, std::optional<float>& dst) {
    if (const auto* s = unique_optional(record, sig, name)) {
      if (s->data.size() != 4) {
        throw WeatherError(std::string(name) + " must be exactly 4 bytes");
      }
      dst = read_f32(s->data, 0);
    }
  };
  opt_f32(sig_vnam, "VNAM", result.vnam);
  opt_f32(sig_wnam, "WNAM", result.wnam);
}

Record& require_wthr_record(Plugin& plugin, const FormKey& key) {
  auto* record = fo4::detail::find_mutable_record(plugin, key);
  if (record == nullptr) {
    throw WeatherError("WTHR record not found: " + key.to_string());
  }
  if (record->header.signature != sig_wthr) {
    throw WeatherError("record is not WTHR: " + key.to_string());
  }
  return *record;
}

Subrecord* unique_mnam_slot(Record& record) {
  Subrecord* slot = nullptr;
  for (auto& sub : record.subrecords) {
    if (sub.signature != sig_mnam) {
      continue;
    }
    if (slot != nullptr) {
      throw WeatherError("WTHR contains duplicate MNAM");
    }
    slot = &sub;
  }
  if (slot == nullptr) {
    throw WeatherError("WTHR is missing required MNAM");
  }
  if (slot->data.size() != 4) {
    throw WeatherError("MNAM must be exactly 4 bytes");
  }
  return slot;
}

void require_spgd_target(const Plugin& plugin, std::span<const Plugin* const> env, const FormKey& target) {
  const Record* found = find_record(plugin, target);
  for (const auto* p : env) {
    if (found == nullptr && p != nullptr) {
      found = find_record(*p, target);
    }
  }
  if (found == nullptr) {
    throw WeatherError("MNAM target could not be resolved for SPGD validation");
  }
  if (found->header.signature != sig_spgd) {
    throw WeatherError("MNAM target must be SPGD");
  }
}

}  // namespace

Weather decode_weather(const Plugin& plugin, const FormKey& key) {
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) {
    throw WeatherError("WTHR record not found: " + key.to_string());
  }
  if (record->header.signature != sig_wthr) {
    throw WeatherError("record is not WTHR: " + key.to_string());
  }

  Weather result;
  result.key = key;
  result.record_flags = record->header.flags;
  result.form_version = record->header.form_version;
  const auto ctx = plugin_form_id_context(plugin);

  decode_clouds(result, *record);
  if (const auto* edid = unique_optional(*record, sig_edid, "EDID")) {
    result.editor_id = decode_zstring(edid->data);
    if (!result.editor_id) {
      throw WeatherError("EDID is not a NUL-terminated string");
    }
  }
  result.lnam = require_exact(*record, sig_lnam, "LNAM", 4).data;
  result.mnam = decode_optional_form(ctx, require_exact(*record, sig_mnam, "MNAM", 4).data, 0, "MNAM");
  result.nnam = decode_optional_form(ctx, require_exact(*record, sig_nnam, "NNAM", 4).data, 0, "NNAM");
  result.nam0 = require_versioned(*record, sig_nam0, "NAM0", weather_nam0_size(result.form_version)).data;
  if (const auto* nam4 = unique_optional(*record, sig_nam4, "NAM4")) {
    if (nam4->data.size() != 128) {
      throw WeatherError("NAM4 must be exactly 128 bytes when present");
    }
    result.nam4 = nam4->data;
  }
  result.fnam = require_versioned(*record, sig_fnam, "FNAM", weather_fnam_size(result.form_version)).data;
  result.data = require_versioned(*record, sig_data, "DATA", weather_data_size(result.form_version)).data;
  result.nam1_bits = read_u32(require_exact(*record, sig_nam1, "NAM1", 4).data, 0);

  decode_lists(result, *record, ctx);
  const auto& imsp = require_versioned(*record, sig_imsp, "IMSP", weather_imsp_size(result.form_version));
  result.imsp_count = static_cast<std::uint8_t>(imsp.data.size() / 4);
  for (std::uint8_t i = 0; i < result.imsp_count; ++i) {
    result.imsp[i] = decode_optional_form(ctx, imsp.data, i * 4u, "IMSP");
  }
  decode_tail(result, *record, ctx);
  return result;
}

bool set_weather_mnam(Plugin& plugin, const FormKey& key, const std::optional<FormKey>& mnam,
                      std::span<const Plugin* const> environment) {
  auto next = plugin;
  auto* record = &require_wthr_record(next, key);
  auto* slot = unique_mnam_slot(*record);
  if (mnam) {
    require_spgd_target(next, environment, *mnam);
  }
  if (decode_optional_form(plugin_form_id_context(next), slot->data, 0, "MNAM") == mnam) {
    return false;
  }

  if (mnam && !mnam->owner().empty() && mnam->owner() != next.key &&
      !fo4::detail::has_master(next, mnam->owner())) {
    std::vector<MasterDescriptor> masters;
    masters.reserve(next.header.masters.size() + 1);
    for (const auto& m : next.header.masters) {
      masters.push_back({m.key, m.kind});
    }
    PluginKind kind = mnam->owner().looks_light() ? PluginKind::light : PluginKind::full;
    for (const auto* c : environment) {
      if (c != nullptr && c->key == mnam->owner()) {
        kind = classify_plugin_kind(c->header.tes4_flags, c->key);
        break;
      }
    }
    masters.push_back({mnam->owner(), kind});
    next = remap_plugin_masters(std::move(next), std::move(masters));
    record = &require_wthr_record(next, key);
    slot = unique_mnam_slot(*record);
  }

  RawFormId encoded{0};
  if (mnam) {
    try {
      encoded = encode_plugin_form_id(*mnam, plugin_form_id_context(next));
    } catch (const FormIdError& error) {
      throw WeatherError(std::string("MNAM encode failed: ") + error.what());
    }
  }
  slot->data = fio::le_bytes(encoded.value());
  fo4::detail::mark_record_modified(next, *record);
  plugin = std::move(next);
  return true;
}

}  // namespace fo4::forms
