#include "fo4/forms/cell_edit.hpp"

#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/core/flags.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/plugin/mutation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::forms {
namespace {

struct Refusal {
  CellEditStatus status;
};

constexpr std::uint16_t k_ambient_specular_form_version = 30;
constexpr std::size_t k_lighting_base_size = 40;
constexpr std::size_t k_owner_size = 12;
constexpr std::size_t k_lighting_extension_size = 20;
constexpr std::size_t k_exterior_lod_size = 16;
constexpr std::uint32_t k_cell_header_flags = 0x80u | 0x20000u | 0x80000u;

constexpr std::initializer_list<const char*> k_cell_order = {
    "EDID", "FULL", "DATA", "VISI", "RVIS", "PCMB", "XCLC", "XCLL", "CNAM", "ZNAM", "TVDT", "MHDT", "LTMP",
    "XCLW", "XCLR", "XLCN", "XWCN", "XWCU", "XCWT", "XOWN", "XRNK", "XILL", "XILW", "XWEM", "XCCM", "XCAS",
    "XEZN", "XCMO", "XCIM", "XGDR", "XPRI", "XCRI"};

std::size_t rank_of(Signature field) {
  std::size_t rank = 0;
  for (const auto* text : k_cell_order) {
    if (field == Signature::from_string(text)) return rank;
    ++rank;
  }
  return rank;
}

}  // namespace

std::size_t cell_subrecord_rank(Signature field) { return rank_of(field); }

namespace {

Subrecord* insertion_point(Record& record, Signature field) {
  const auto target = rank_of(field);
  return std::find_if(record.subrecords.begin(), record.subrecords.end(),
                      [&](const Subrecord& sub) { return rank_of(sub.signature) > target; });
}

Subrecord* unique_subrecord(Record& record, Signature field) {
  return fo4::unique_subrecord(record, field, [&] { throw Refusal{CellEditStatus::malformed}; });
}

void put(Record& record, Signature field, std::vector<std::byte> data) {
  if (auto* existing = unique_subrecord(record, field)) {
    existing->data = std::move(data);
    return;
  }
  Subrecord sub;
  sub.signature = field;
  sub.data = std::move(data);
  record.subrecords.insert(insertion_point(record, field), std::move(sub));
}

template <class T>
std::vector<std::byte> bytes_of(T value) {
  std::vector<std::byte> data(sizeof(T));
  std::memcpy(data.data(), &value, sizeof(T));
  return data;
}

template <class T>
void store(std::vector<std::byte>& data, std::size_t offset, T value) {
  std::memcpy(data.data() + offset, &value, sizeof(T));
}

void store_color(std::vector<std::byte>& data, std::size_t offset, const std::array<std::uint8_t, 3>& color) {
  for (std::size_t channel = 0; channel < color.size(); ++channel) {
    data[offset + channel] = std::byte{color[channel]};
  }
}

float require_finite(float value) {
  if (!std::isfinite(value)) throw Refusal{CellEditStatus::invalid_value};
  return value;
}

bool is_null(const FormKey& key) {
  return key.owner().empty() && key.local().value() == 0;
}

std::uint32_t link_raw(const Plugin& plugin,
                       const fo4::env::Environment& env,
                       const FormKey& key,
                       std::initializer_list<Signature> allowed) {
  if (key.owner().empty()) throw Refusal{CellEditStatus::target_missing};
  const auto& owner = key.owner();
  const bool known = owner == plugin.key ||
                     std::any_of(plugin.header.masters.begin(), plugin.header.masters.end(),
                                 [&](const auto& master) { return master.key == owner; });
  if (!known) throw Refusal{CellEditStatus::target_not_master};
  const Record* target = find_record(plugin, key);
  if (target == nullptr) {
    const auto* winner = env.winner(key);
    if (winner == nullptr) throw Refusal{CellEditStatus::target_missing};
    target = winner->record;
  }
  if (std::find(allowed.begin(), allowed.end(), target->header.signature) == allowed.end()) {
    throw Refusal{CellEditStatus::target_type_not_allowed};
  }
  return encode_plugin_form_id(key, plugin_form_id_context(plugin)).value();
}

void store_link(const Plugin& plugin,
                const fo4::env::Environment& env,
                Record& record,
                Signature field,
                const std::optional<FormKey>& key,
                std::initializer_list<Signature> allowed) {
  if (!key || is_null(*key)) {
    erase_subrecords(record, field);
    return;
  }
  put(record, field, bytes_of(link_raw(plugin, env, *key, allowed)));
}

void store_owner(const Plugin& plugin,
                 const fo4::env::Environment& env,
                 Record& record,
                 const std::optional<FormKey>& owner) {
  if (!owner || is_null(*owner)) {
    erase_subrecords(record, sig("XOWN"));
    erase_subrecords(record, sig("XRNK"));
    return;
  }
  const auto raw = link_raw(plugin, env, *owner, {sig("FACT"), sig("NPC_")});
  auto* existing = unique_subrecord(record, sig("XOWN"));
  auto data = existing ? existing->data : std::vector<std::byte>(k_owner_size, std::byte{0});
  if (data.size() != k_owner_size) throw Refusal{CellEditStatus::malformed};
  store(data, 0, raw);
  put(record, sig("XOWN"), std::move(data));
}

void store_regions(const Plugin& plugin,
                   const fo4::env::Environment& env,
                   Record& record,
                   const std::vector<FormKey>& regions) {
  if (regions.empty()) {
    erase_subrecords(record, sig("XCLR"));
    return;
  }
  std::vector<std::byte> data;
  for (const auto& region : regions) {
    const auto encoded = bytes_of(link_raw(plugin, env, region, {sig("REGN")}));
    data.insert(data.end(), encoded.begin(), encoded.end());
  }
  put(record, sig("XCLR"), std::move(data));
}

void store_flags(Record& record, std::uint16_t flags) {
  const auto* data = unique_subrecord(record, sig("DATA"));
  if (data != nullptr && (data->data.empty() || data->data.size() > 2)) {
    throw Refusal{CellEditStatus::malformed};
  }
  const bool interior_now =
      data != nullptr && (std::to_integer<std::uint8_t>(data->data[0]) & 1u) != 0;
  if (interior_now != ((flags & 1u) != 0)) throw Refusal{CellEditStatus::interior_flag_locked};
  put(record, sig("DATA"), bytes_of(flags));
}

void store_lighting(Record& record, const CellLightingEdit& edit) {
  const std::size_t ambient_size =
      record.header.form_version >= k_ambient_specular_form_version ? 32 : 24;
  const std::size_t required = k_lighting_base_size + ambient_size;
  auto* existing = unique_subrecord(record, sig("XCLL"));
  auto data = existing ? existing->data : std::vector<std::byte>(required, std::byte{0});
  if (data.size() < required) throw Refusal{CellEditStatus::malformed};
  const bool extended = edit.fog_far_color || edit.fog_max || edit.light_fade_begin || edit.light_fade_end ||
                        edit.inherits;
  if (extended && data.size() < required + k_lighting_extension_size) {
    const auto old_size = data.size();
    data.resize(required + k_lighting_extension_size, std::byte{0});
    if (old_size < required + 8) store(data, required + 4, 1.0f);
  }
  if (!existing) {
    store(data, 28, 1.0f);
    store(data, 36, 1.0f);
  }
  if (edit.ambient) store_color(data, 0, *edit.ambient);
  if (edit.directional) store_color(data, 4, *edit.directional);
  if (edit.fog_near_color) store_color(data, 8, *edit.fog_near_color);
  if (edit.fog_near) store(data, 12, require_finite(*edit.fog_near));
  if (edit.fog_far) store(data, 16, require_finite(*edit.fog_far));
  if (edit.directional_rotation_xy) store(data, 20, *edit.directional_rotation_xy);
  if (edit.directional_rotation_z) store(data, 24, *edit.directional_rotation_z);
  if (edit.directional_fade) store(data, 28, require_finite(*edit.directional_fade));
  if (edit.fog_clip_distance) store(data, 32, require_finite(*edit.fog_clip_distance));
  if (edit.fog_power) store(data, 36, require_finite(*edit.fog_power));
  if (edit.fog_far_color) store_color(data, required, *edit.fog_far_color);
  if (edit.fog_max) store(data, required + 4, require_finite(*edit.fog_max));
  if (edit.light_fade_begin) store(data, required + 8, require_finite(*edit.light_fade_begin));
  if (edit.light_fade_end) store(data, required + 12, require_finite(*edit.light_fade_end));
  if (edit.inherits) store(data, required + 16, *edit.inherits);
  put(record, sig("XCLL"), std::move(data));
}

void store_record_flags(Record& record, std::uint32_t flags) {
  const auto current = record.header.flags.value();
  record.header.flags = RecordFlags{(current & ~k_cell_header_flags) | (flags & k_cell_header_flags)};
}

void store_exterior_lod(const Plugin& plugin, const fo4::env::Environment& env, Record& record, const CellEdit& edit) {
  const auto& world = edit.exterior_lod_worldspace;
  if (world && (!*world || is_null(**world))) {
    erase_subrecords(record, sig("XILW"));
    return;
  }
  auto* existing = unique_subrecord(record, sig("XILW"));
  auto data = existing ? existing->data : std::vector<std::byte>(k_exterior_lod_size, std::byte{0});
  if (data.size() != k_exterior_lod_size) throw Refusal{CellEditStatus::malformed};
  if (world) store(data, 0, link_raw(plugin, env, **world, {sig("WRLD")}));
  if (edit.exterior_lod_x) store(data, 4, require_finite(*edit.exterior_lod_x));
  if (edit.exterior_lod_y) store(data, 8, require_finite(*edit.exterior_lod_y));
  if (edit.exterior_lod_z) store(data, 12, require_finite(*edit.exterior_lod_z));
  put(record, sig("XILW"), std::move(data));
}

bool same_editor_id(std::string_view left, std::string_view right) {
  return std::equal(left.begin(), left.end(), right.begin(), right.end(), [](char a, char b) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    return lower(a) == lower(b);
  });
}

std::string_view stored_text(const Subrecord& subrecord) {
  std::string_view text(reinterpret_cast<const char*>(subrecord.data.data()), subrecord.data.size());
  if (const auto end = text.find('\0'); end != std::string_view::npos) text = text.substr(0, end);
  return text;
}

// Requires: the new editor ID is non-empty, holds no NUL and is not used by another CELL in the patch.
void store_editor_id(const Plugin& plugin, Record& record, const std::string& editor_id) {
  if (editor_id.empty() || editor_id.find('\0') != std::string::npos) throw Refusal{CellEditStatus::invalid_value};
  const auto stored = stored_editor_id(editor_id);
  bool taken = false;
  visit_records(plugin, [&](const Record& other) {
    if (taken || other.header.signature != sig("CELL") || other.form_key == record.form_key) return;
    for (const auto& subrecord : other.subrecords) {
      if (subrecord.signature == sig("EDID") && same_editor_id(stored_text(subrecord), stored)) taken = true;
    }
  });
  if (taken) throw Refusal{CellEditStatus::invalid_value};
  auto data = std::vector<std::byte>(stored.size() + 1);
  std::memcpy(data.data(), stored.data(), stored.size());
  put(record, sig("EDID"), std::move(data));
}

void apply_edit(const Plugin& plugin, const fo4::env::Environment& env, Record& record, const CellEdit& edit) {
  if (edit.editor_id) store_editor_id(plugin, record, *edit.editor_id);
  if (edit.flags) store_flags(record, *edit.flags);
  if (edit.lighting) store_lighting(record, *edit.lighting);
  if (edit.lighting_template) {
    store_link(plugin, env, record, sig("LTMP"), *edit.lighting_template, {sig("LGTM")});
  }
  if (edit.water_height) put(record, sig("XCLW"), bytes_of(require_finite(*edit.water_height)));
  if (edit.regions) store_regions(plugin, env, record, *edit.regions);
  if (edit.water) store_link(plugin, env, record, sig("XCWT"), *edit.water, {sig("WATR")});
  if (edit.location) store_link(plugin, env, record, sig("XLCN"), *edit.location, {sig("LCTN")});
  if (edit.image_space) store_link(plugin, env, record, sig("XCIM"), *edit.image_space, {sig("IMGS")});
  if (edit.encounter_zone) {
    store_link(plugin, env, record, sig("XEZN"), *edit.encounter_zone, {sig("ECZN")});
  }
  if (edit.acoustic_space) {
    store_link(plugin, env, record, sig("XCAS"), *edit.acoustic_space, {sig("ASPC")});
  }
  if (edit.music_type) store_link(plugin, env, record, sig("XCMO"), *edit.music_type, {sig("MUSC")});
  if (edit.sky_weather_region) {
    store_link(plugin, env, record, sig("XCCM"), *edit.sky_weather_region, {sig("REGN")});
  }
  if (edit.god_rays) store_link(plugin, env, record, sig("XGDR"), *edit.god_rays, {sig("GDRY")});
  if (edit.lock_list) {
    store_link(plugin, env, record, sig("XILL"), *edit.lock_list, {sig("FLST"), sig("NPC_")});
  }
  if (edit.owner) store_owner(plugin, env, record, *edit.owner);
  if (edit.owner_rank) put(record, sig("XRNK"), bytes_of(*edit.owner_rank));
  if (edit.record_flags) store_record_flags(record, *edit.record_flags);
  if (edit.exterior_lod_worldspace || edit.exterior_lod_x || edit.exterior_lod_y || edit.exterior_lod_z) {
    store_exterior_lod(plugin, env, record, edit);
  }
}

}

CellEditResult edit_cell(Plugin& patch,
                         const fo4::env::Environment& env,
                         const FormKey& cell,
                         const CellEdit& edit) {
  auto next = patch;
  std::string copied_from;
  if (find_record(next, cell) == nullptr) {
    const auto* winner = env.winner(cell);
    if (winner == nullptr) return {CellEditStatus::cell_missing, {}};
    if (winner->record->header.flags.is_deleted()) return {CellEditStatus::cell_deleted, {}};
    if (winner->record->header.signature != sig("CELL")) return {CellEditStatus::not_a_cell, {}};
    const auto& source = env.plugin(winner->plugin);
    if (copy_cell_as_override(next, source, cell) != CellOverrideStatus::inserted) {
      return {CellEditStatus::cell_missing, {}};
    }
    copied_from = std::string(source.key.filename());
  }

  auto* record = detail::locate_mutable_record(next, cell);
  if (record == nullptr || record->header.signature != sig("CELL")) {
    return {CellEditStatus::not_a_cell, {}};
  }
  try {
    apply_edit(next, env, *record, edit);
  } catch (const Refusal& refusal) {
    return {refusal.status, {}};
  } catch (const FormIdError&) {
    return {CellEditStatus::invalid_value, {}};
  }
  detail::mark_record_modified(next, *record);
  patch = std::move(next);
  return {CellEditStatus::edited, copied_from};
}

std::vector<CellPropertyDescriptor> cell_property_descriptors() {
  using Kind = CellPropertyKind;
  constexpr double float_min = -std::numeric_limits<float>::max();
  constexpr double float_max = std::numeric_limits<float>::max();
  constexpr double int_min = std::numeric_limits<std::int32_t>::min();
  constexpr double int_max = std::numeric_limits<std::int32_t>::max();
  return {
      {"Flags", "Flags", Kind::flags, 0, 65535, false, {}},
      {"RecordFlags", "Record flags", Kind::flags, 0, 4294967295.0, false, {}},
      {"LightingAmbient", "Ambient color", Kind::colour, 0, 255, false, {}},
      {"LightingDirectional", "Directional color", Kind::colour, 0, 255, false, {}},
      {"LightingFogNearColor", "Fog color near", Kind::colour, 0, 255, false, {}},
      {"LightingFogNear", "Fog near", Kind::scalar, float_min, float_max, false, {}},
      {"LightingFogFar", "Fog far", Kind::scalar, float_min, float_max, false, {}},
      {"LightingDirectionalRotationXY", "Directional rotation XY", Kind::scalar, int_min, int_max, false, {}},
      {"LightingDirectionalRotationZ", "Directional rotation Z", Kind::scalar, int_min, int_max, false, {}},
      {"LightingDirectionalFade", "Directional fade", Kind::scalar, float_min, float_max, false, {}},
      {"LightingFogClipDistance", "Fog clip distance", Kind::scalar, float_min, float_max, false, {}},
      {"LightingFogPower", "Fog power", Kind::scalar, float_min, float_max, false, {}},
      {"LightingFogFarColor", "Fog color far", Kind::colour, 0, 255, false, {}},
      {"LightingFogMax", "Fog max", Kind::scalar, float_min, float_max, false, {}},
      {"LightingLightFadeBegin", "Light fade begin", Kind::scalar, float_min, float_max, false, {}},
      {"LightingLightFadeEnd", "Light fade end", Kind::scalar, float_min, float_max, false, {}},
      {"LightingInherits", "Inherit from template", Kind::flags, 0, 4294967295.0, false, {}},
      {"LightingTemplate", "Lighting template", Kind::link, 0, 0, false, {"LGTM"}},
      {"WaterHeight", "Water height", Kind::scalar, float_min, float_max, false, {}},
      {"Water", "Water", Kind::link, 0, 0, false, {"WATR"}},
      {"ImageSpace", "Image space", Kind::link, 0, 0, false, {"IMGS"}},
      {"EncounterZone", "Encounter zone", Kind::link, 0, 0, false, {"ECZN"}},
      {"Location", "Location", Kind::link, 0, 0, false, {"LCTN"}},
      {"AcousticSpace", "Acoustic space", Kind::link, 0, 0, false, {"ASPC"}},
      {"MusicType", "Music type", Kind::link, 0, 0, false, {"MUSC"}},
      {"SkyWeatherRegion", "Sky/weather from region", Kind::link, 0, 0, false, {"REGN"}},
      {"GodRays", "God rays", Kind::link, 0, 0, false, {"GDRY"}},
      {"LockList", "Lock list", Kind::link, 0, 0, false, {"FLST", "NPC_"}},
      {"Owner", "Owner", Kind::link, 0, 0, false, {"FACT", "NPC_"}},
      {"OwnerRank", "Faction rank", Kind::scalar, int_min, int_max, false, {}},
      {"Regions", "Regions", Kind::link, 0, 0, true, {"REGN"}},
      {"ExteriorLodWorldspace", "Exterior LOD worldspace", Kind::link, 0, 0, false, {"WRLD"}},
      {"ExteriorLodOffsetX", "Exterior LOD offset X", Kind::scalar, float_min, float_max, false, {}},
      {"ExteriorLodOffsetY", "Exterior LOD offset Y", Kind::scalar, float_min, float_max, false, {}},
      {"ExteriorLodOffsetZ", "Exterior LOD offset Z", Kind::scalar, float_min, float_max, false, {}},
  };
}

}
