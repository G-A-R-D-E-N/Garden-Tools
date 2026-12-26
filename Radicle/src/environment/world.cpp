#include "fo4/environment/world.hpp"
#include "default_water.hpp"
#include "record_reader.hpp"
#include "fo4/environment/region.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <set>
#include <string>
#include <utility>
#include "fo4/environment/cell_view.hpp"
#include <cctype>
#include <charconv>

namespace fo4::env {
namespace {

using detail::Reader;

constexpr Signature k_rvis{'R', 'V', 'I', 'S'};

constexpr std::uint16_t k_ambient_specular_form_version = 30;

std::optional<std::array<float, 2>> point2(const Reader& reader, Signature signature) {
  const auto* subrecord = reader.sized(signature, 8);
  if (subrecord == nullptr) return std::nullopt;
  return std::array<float, 2>{Reader::f32(*subrecord, 0), Reader::f32(*subrecord, 4)};
}

std::optional<CellLighting> decode_lighting(const Reader& reader, Signature signature, bool has_inherits) {
  const auto* xcll = reader.unique(signature);
  if (xcll == nullptr) return std::nullopt;
  const std::size_t ambient_size =
      reader.ref().record->header.form_version >= k_ambient_specular_form_version ? 32 : 24;
  const std::size_t tail = 40 + ambient_size;
  const auto size = xcll->data.size();
  if (size < tail) reader.fail(signature, "is shorter than its required members");

  CellLighting lighting;
  lighting.ambient = Reader::color(*xcll, 0);
  lighting.directional = Reader::color(*xcll, 4);
  lighting.fog_near_color = Reader::color(*xcll, 8);
  lighting.fog_near = Reader::f32(*xcll, 12);
  lighting.fog_far = Reader::f32(*xcll, 16);
  lighting.directional_rotation_xy = Reader::i32(*xcll, 20);
  lighting.directional_rotation_z = Reader::i32(*xcll, 24);
  lighting.directional_fade = Reader::f32(*xcll, 28);
  lighting.fog_clip_distance = Reader::f32(*xcll, 32);
  lighting.fog_power = Reader::f32(*xcll, 36);
  if (size >= tail + 4) lighting.fog_far_color = Reader::color(*xcll, tail);
  if (size >= tail + 8) lighting.fog_max = Reader::f32(*xcll, tail + 4);
  if (size >= tail + 12) lighting.light_fade_begin = Reader::f32(*xcll, tail + 8);
  if (size >= tail + 16) lighting.light_fade_end = Reader::f32(*xcll, tail + 12);
  if (has_inherits && size >= tail + 20) lighting.inherits = Reader::u32(*xcll, tail + 16);
  if (size >= tail + 24) lighting.near_height_mid = Reader::f32(*xcll, tail + 20);
  if (size >= tail + 28) lighting.near_height_range = Reader::f32(*xcll, tail + 24);
  if (size >= tail + 32) lighting.fog_color_high_near = Reader::color(*xcll, tail + 28);
  if (size >= tail + 36) lighting.fog_color_high_far = Reader::color(*xcll, tail + 32);
  if (size >= tail + 40) lighting.high_density_scale = Reader::f32(*xcll, tail + 36);
  if (size >= tail + 44) lighting.fog_near_scale = Reader::f32(*xcll, tail + 40);
  if (size >= tail + 48) lighting.fog_far_scale = Reader::f32(*xcll, tail + 44);
  if (size >= tail + 52) lighting.fog_high_near_scale = Reader::f32(*xcll, tail + 48);
  if (size >= tail + 56) lighting.fog_high_far_scale = Reader::f32(*xcll, tail + 52);
  if (size >= tail + 60) lighting.far_height_mid = Reader::f32(*xcll, tail + 56);
  if (size >= tail + 64) lighting.far_height_range = Reader::f32(*xcll, tail + 60);
  return lighting;
}

std::vector<FormKey> link_list(const Reader& reader, Signature signature) {
  std::vector<FormKey> links;
  const auto* subrecord = reader.unique(signature);
  if (subrecord == nullptr) return links;
  if (subrecord->data.size() % 4 != 0) reader.fail(signature, "must be a multiple of 4 bytes");
  for (std::size_t offset = 0; offset < subrecord->data.size(); offset += 4) {
    links.push_back(reader.link_at(*subrecord, offset));
  }
  return links;
}

std::optional<std::string_view> stored_string(const Reader& reader, Signature signature) {
  const auto* subrecord = reader.unique(signature);
  if (subrecord == nullptr) return std::nullopt;
  const auto value = zstring_view(*subrecord);
  if (!value) reader.fail(signature, "is not a single NUL-terminated string");
  return *value;
}

std::optional<FormKey> first_link(const Reader& reader, Signature signature) {
  const Subrecord* found = nullptr;
  for (const auto& sub : reader.ref().record->subrecords) {
    if (sub.signature != signature) continue;
    if (found != nullptr || sub.data.size() != 4) return std::nullopt;
    found = &sub;
  }
  if (found == nullptr) return std::nullopt;
  return reader.link_at(*found, 0);
}

void decode_cell_extras(const Reader& reader, CellData& data) {
  if (const auto* visi = reader.sized(sig_visi, 2)) data.previs_timestamp = Reader::u16(*visi, 0);
  if (const auto* pcmb = reader.sized(sig_pcmb, 2)) data.precombined_timestamp = Reader::u16(*pcmb, 0);
  data.previs_root = first_link(reader, k_rvis);
  data.regions = link_list(reader, sig_xclr);
  data.previs_references = link_list(reader, sig_xpri);
  data.acoustic_space = reader.link(sig_xcas);
  data.music_type = reader.link(sig_xcmo);
  data.sky_weather_region = reader.link(sig_xccm);
  data.god_rays = reader.link(sig_xgdr);
  data.lock_list = reader.link(sig_xill);
  if (const auto* xown = reader.sized(sig_xown, 12)) {
    data.owner = reader.link_at(*xown, 0);
  }
  if (const auto* xrnk = reader.sized(sig_xrnk, 4)) data.owner_rank = Reader::i32(*xrnk, 0);
  if (const auto* xilw = reader.sized(sig_xilw, 16)) {
    data.exterior_lod = ExteriorLod{
        reader.link_at(*xilw, 0),
        {Reader::f32(*xilw, 4), Reader::f32(*xilw, 8), Reader::f32(*xilw, 12)}};
  }
  if (const auto* xwcn = reader.sized(sig_xwcn, 4)) data.water_current_count = Reader::u32(*xwcn, 0);
  if (const auto* xwcu = reader.unique(sig_xwcu)) {
    if (xwcu->data.size() % 16 != 0) reader.fail(sig_xwcu, "must be a multiple of 16 bytes");
    for (std::size_t offset = 0; offset < xwcu->data.size(); offset += 16) {
      data.water_currents.push_back(WaterCurrent{
          {Reader::f32(*xwcu, offset), Reader::f32(*xwcu, offset + 4), Reader::f32(*xwcu, offset + 8)},
          Reader::f32(*xwcu, offset + 12)});
    }
  }
  data.water_environment_map = stored_string(reader, sig_xwem);
}

}

WorldspaceData decode_worldspace(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig_wrld);
  WorldspaceData data;
  data.parent = reader.link(sig_wnam);
  if (const auto* pnam = reader.sized(sig_pnam, 2)) data.parent_flags = Reader::u16(*pnam, 0);
  data.climate = reader.link(sig_cnam);
  data.water = reader.link(sig_nam2);
  data.lighting_template = reader.link(sig_ltmp);
  if (const auto* dnam = reader.sized(sig_dnam, 8)) {
    data.default_land_height = Reader::f32(*dnam, 0);
    data.default_water_height = Reader::f32(*dnam, 4);
  }
  data.bounds_min = point2(reader, sig_nam0);
  data.bounds_max = point2(reader, sig_nam9);
  if (const auto* flags = reader.sized(sig_data, 1)) {
    data.flags = std::to_integer<std::uint8_t>(flags->data[0]);
  }
  data.lod_water = reader.link(sig_nam3);
  data.lod_water_height = reader.f32(sig_nam4);
  if (const auto* mnam = reader.unique(sig("MNAM"))) {
    if (mnam->data.size() < 16) reader.fail(sig("MNAM"), "must be at least 16 bytes");
    data.map_usable = {Reader::i32(*mnam, 0), Reader::i32(*mnam, 4)};
    data.map_cells = {static_cast<std::int16_t>(Reader::u16(*mnam, 8)), static_cast<std::int16_t>(Reader::u16(*mnam, 10)),
                      static_cast<std::int16_t>(Reader::u16(*mnam, 12)), static_cast<std::int16_t>(Reader::u16(*mnam, 14))};
  }
  if (const auto* onam = reader.sized(sig("ONAM"), 16)) {
    data.map_offset = {Reader::f32(*onam, 0), Reader::f32(*onam, 4), Reader::f32(*onam, 8), Reader::f32(*onam, 12)};
  }
  data.lod_multiplier = reader.f32(sig("NAMA"));
  if (const auto* wctr = reader.sized(sig("WCTR"), 4)) {
    data.fixed_center = {static_cast<std::int16_t>(Reader::u16(*wctr, 0)), static_cast<std::int16_t>(Reader::u16(*wctr, 2))};
  }
  data.music = reader.link(sig("ZNAM"));
  data.encounter_zone = reader.link(sig("XEZN"));
  data.location = reader.link(sig("XLCN"));
  data.map_image = stored_string(reader, sig("ICON"));
  return data;
}

LightingTemplateData decode_lighting_template(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("LGTM"));
  LightingTemplateData data;
  data.lighting = decode_lighting(reader, sig_data, false);
  data.god_rays = reader.link(Signature::from_string("WGDR"));
  return data;
}

CellData decode_cell(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig_cell);
  CellData data;
  if (const auto* flags = reader.unique(sig_data)) {
    if (flags->data.size() == 1) {
      data.flags = std::to_integer<std::uint8_t>(flags->data[0]);
    } else if (flags->data.size() == 2) {
      data.flags = Reader::u16(*flags, 0);
    } else {
      reader.fail(sig_data, "must be 1 or 2 bytes");
    }
  }
  if (const auto* xclc = reader.unique(sig_xclc)) {
    if (xclc->data.size() != 8 && xclc->data.size() != 12) reader.fail(sig_xclc, "must be 8 or 12 bytes");
    CellGrid grid{Reader::i32(*xclc, 0), Reader::i32(*xclc, 4), std::nullopt};
    if (xclc->data.size() == 12) grid.land_flags = std::to_integer<std::uint8_t>(xclc->data[8]);
    data.grid = grid;
  }
  data.lighting = decode_lighting(reader, sig_xcll, true);
  data.lighting_template = reader.link(sig_ltmp);
  data.water_height = reader.f32(sig_xclw);
  data.image_space = reader.link(sig_xcim);
  data.encounter_zone = reader.link(sig_xezn);
  data.location = reader.link(sig_xlcn);
  data.worldspace = env.world_of(ref);
  data.water = reader.link(sig_xcwt);
  decode_cell_extras(reader, data);
  return data;
}

PrevisRoot decode_previs_root(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig_cell);
  PrevisRoot out;
  out.root = first_link(reader, k_rvis);

  if (!out.root) {
    for (const auto& sub : ref.record->subrecords) {
      if (sub.signature == k_rvis) out.malformed = true;
    }
  }
  return out;
}

namespace {

const RecordRef* winning_type(const Environment& env, const std::optional<FormKey>& key,
                              Signature signature) {
  if (!key || key->owner().empty()) return nullptr;
  const auto* ref = env.winner(*key);
  return ref && ref->record->header.signature == signature && !env.metadata(*ref).deleted
             ? ref : nullptr;
}

std::uint16_t effective_parent_flags(const Record& record) {
  std::uint16_t flags = 0;
  for (const auto& sub : record.subrecords) {
    if (sub.signature == sig_wnam) flags = 0xFFFFu;
    if (sub.signature == sig_pnam) flags = Reader::u16(sub, 0);
  }
  return flags;
}

WorldspaceData inherited_world(const Environment& env, const RecordRef& root, std::uint16_t bit) {
  const auto* current = &root;
  std::set<FormKey> visited;
  for (;;) {
    if (!visited.insert(current->record->form_key).second) {
      throw WorldDecodeError("cyclic worldspace parent inheritance");
    }
    auto world = decode_worldspace(env, *current);
    const auto flags = effective_parent_flags(*current->record);
    const auto* parent = winning_type(env, world.parent, sig_wrld);
    if (parent == nullptr || (flags & bit) == 0) return world;
    current = parent;
  }
}

float loaded_water_height(float raw) {
  constexpr float limit = 2147483648.0f;
  if (raw >= limit) return raw;
  if (!std::isfinite(raw) || raw < -limit) return -limit;
  const auto integer = static_cast<std::int32_t>(raw);
  return static_cast<float>(integer) + (raw - static_cast<float>(integer) >= 0.5f ? 1.0f : 0.0f);
}

}

WaterSelection resolve_water(const Environment& env, const RecordRef& ref) {
  WaterSelection result;
  const RecordRef* world_ref = nullptr;
  std::optional<FormKey> water;
  if (ref.record && ref.record->header.signature == sig_wrld) {
    world_ref = winning_type(env, ref.record->form_key, sig_wrld);
  } else {
    const auto* winner = ref.record ? env.winner(ref.record->form_key) : nullptr;
    const auto cell = decode_cell(env, winner ? *winner : ref);
    const auto flags = cell.flags.value_or(0);
    if (cell.water && !cell.water->owner().empty()) {
      water = cell.water;
      if (winning_type(env, water, Signature{'W', 'A', 'T', 'R'}) == nullptr) {
        water.reset();
      }
    }
    if ((flags & 1u) == 0) world_ref = winning_type(env, cell.worldspace, sig_wrld);
    if ((flags & 3u) == 2u) {
      const auto height = loaded_water_height(cell.water_height.value_or(std::numeric_limits<float>::max()));
      if (height < 2147483648.0f) result.height = height;
      else if (world_ref) result.height = inherited_world(env, *world_ref, 1).default_water_height.value_or(0.0f);
    }
  }
  if (world_ref) {
    if (!water) water = inherited_world(env, *world_ref, 8).water;
    if (ref.record->header.signature == sig_wrld) {
      result.height = inherited_world(env, *world_ref, 1).default_water_height.value_or(0.0f);
    }
  }
  result.record = winning_type(env, water, Signature{'W', 'A', 'T', 'R'});
  if (result.record) result.water = result.record->record->form_key;
  else {
    result.uses_default_water = true;
    result.water = FormKey{PluginKey::from_filename(k_default_water_plugin), LocalFormId{k_default_water_local}};
    result.record = winning_type(env, result.water, Signature{'W', 'A', 'T', 'R'});
  }
  return result;
}

const RecordRef* resolve_climate(const Environment& env, const RecordRef& ref) {
  if (!ref.record || ref.record->header.signature != sig_wrld) {
    throw WorldDecodeError("resolve_climate requires a WRLD record");
  }
  const auto* world_ref = winning_type(env, ref.record->form_key, sig_wrld);
  if (world_ref == nullptr) return nullptr;
  return winning_type(env, inherited_world(env, *world_ref, 0x10).climate,
                      Signature{'C', 'L', 'M', 'T'});
}

std::vector<const RecordRef*> worldspace_map_markers(const Environment& env, const FormKey& world) {
  constexpr auto xmrk = Signature::from_string("XMRK");
  std::vector<const RecordRef*> cells = env.worldspace_cells(world);
  if (const auto* top = env.worldspace_top_cell(world)) cells.insert(cells.begin(), top);
  std::vector<const RecordRef*> markers;
  for (const auto* cell : cells) {
    for (const auto& child : env.cell_children(cell->record->form_key)) {
      const auto& record = *child.ref->record;
      if (record.header.signature != sig_refr) continue;
      const auto has_marker = std::any_of(record.subrecords.begin(), record.subrecords.end(),
                                          [&](const Subrecord& sub) { return sub.signature == xmrk; });
      if (has_marker) markers.push_back(child.ref);
    }
  }
  return markers;
}

}

namespace fo4::env {
namespace {

using detail::Reader;

constexpr std::size_t k_object_stride = 52;
constexpr std::size_t k_grass_stride = 8;
constexpr std::size_t k_weather_stride = 12;
constexpr std::size_t k_sound_stride = 12;

std::uint8_t byte_at(const Subrecord& subrecord, std::size_t offset) {
  return std::to_integer<std::uint8_t>(subrecord.data[offset]);
}

bool is_entry_payload(Signature signature) {
  return signature == sig("RDMO") || signature == sig("RDMP") || signature == sig("RDOT") ||
         signature == sig("RDGS") || signature == sig("RDWT") || signature == sig("RDSA");
}

bool payload_matches_type(std::uint32_t type, Signature signature) {
  switch (type) {
    case 2:
      return signature == sig("RDOT");
    case 3:
      return signature == sig("RDWT");
    case 4:
      return signature == sig("RDMP");
    case 6:
      return signature == sig("RDGS");
    case 7:
      return signature == sig("RDMO") || signature == sig("RDSA");
    default:
      return false;
  }
}

void require_stride(const Reader& reader, const Subrecord& subrecord, std::size_t stride) {
  if (subrecord.data.size() % stride != 0) {
    reader.fail(subrecord.signature, "must be a multiple of " + std::to_string(stride) + " bytes");
  }
}

RecordName stored_name(const Environment& env, const RecordRef& ref, const Reader& reader,
                       const Subrecord& subrecord) {
  if (env.plugins().at(ref.plugin).localized) {
    if (subrecord.data.size() != 4) reader.fail(subrecord.signature, "string ID must be four bytes");
    return {NameKind::string_id, {}, Reader::u32(subrecord, 0)};
  }
  const auto text = zstring_view(subrecord);
  if (!text) reader.fail(subrecord.signature, "invalid inline text");
  return {NameKind::inline_text, *text, 0};
}

RegionArea read_area(const Reader& reader, const Subrecord& subrecord) {
  if (subrecord.data.size() != 4) reader.fail(subrecord.signature, "edge fall-off must be four bytes");
  return RegionArea{Reader::u32(subrecord, 0), {}, std::nullopt};
}

void read_points(const Reader& reader, const Subrecord& subrecord, RegionArea& area) {
  require_stride(reader, subrecord, 8);
  for (std::size_t offset = 0; offset < subrecord.data.size(); offset += 8) {
    area.points.push_back(
        RegionPoint{Reader::f32(subrecord, offset), Reader::f32(subrecord, offset + 4)});
  }
}

RegionDataEntry read_entry_header(const Reader& reader, const Subrecord& subrecord) {
  if (subrecord.data.size() != 8) reader.fail(subrecord.signature, "data header must be eight bytes");
  RegionDataEntry entry;
  entry.type = Reader::u32(subrecord, 0);
  entry.override_value = byte_at(subrecord, 4);
  entry.priority = byte_at(subrecord, 5);
  return entry;
}

void read_objects(const Reader& reader, const Subrecord& subrecord, RegionDataEntry& entry) {
  require_stride(reader, subrecord, k_object_stride);
  for (std::size_t base = 0; base < subrecord.data.size(); base += k_object_stride) {
    RegionObject object;
    object.object = reader.link_at(subrecord, base);
    object.parent_index = Reader::u16(subrecord, base + 4);
    object.density = Reader::f32(subrecord, base + 8);
    object.clustering = byte_at(subrecord, base + 12);
    object.min_slope = byte_at(subrecord, base + 13);
    object.max_slope = byte_at(subrecord, base + 14);
    object.flags = byte_at(subrecord, base + 15);
    object.radius_with_parent = Reader::u16(subrecord, base + 16);
    object.radius = Reader::u16(subrecord, base + 18);
    object.min_height = Reader::f32(subrecord, base + 20);
    object.max_height = Reader::f32(subrecord, base + 24);
    object.sink = Reader::f32(subrecord, base + 28);
    object.sink_variance = Reader::f32(subrecord, base + 32);
    object.size_variance = Reader::f32(subrecord, base + 36);
    object.angle_variance = {Reader::u16(subrecord, base + 40), Reader::u16(subrecord, base + 42),
                             Reader::u16(subrecord, base + 44)};
    entry.objects.push_back(object);
  }
}

void read_grasses(const Reader& reader, const Subrecord& subrecord, RegionDataEntry& entry) {
  require_stride(reader, subrecord, k_grass_stride);
  for (std::size_t base = 0; base < subrecord.data.size(); base += k_grass_stride) {
    entry.grasses.push_back(reader.link_at(subrecord, base));
  }
}

void read_weathers(const Reader& reader, const Subrecord& subrecord, RegionDataEntry& entry) {
  require_stride(reader, subrecord, k_weather_stride);
  for (std::size_t base = 0; base < subrecord.data.size(); base += k_weather_stride) {
    RegionWeather weather;
    weather.weather = reader.link_at(subrecord, base);
    weather.chance = Reader::u32(subrecord, base + 4);
    if (Reader::u32(subrecord, base + 8) != 0) weather.global = reader.link_at(subrecord, base + 8);
    entry.weathers.push_back(weather);
  }
}

void read_sounds(const Reader& reader, const Subrecord& subrecord, RegionDataEntry& entry) {
  require_stride(reader, subrecord, k_sound_stride);
  for (std::size_t base = 0; base < subrecord.data.size(); base += k_sound_stride) {
    entry.sounds.push_back(RegionSound{reader.link_at(subrecord, base),
                                       Reader::u32(subrecord, base + 4),
                                       Reader::f32(subrecord, base + 8)});
  }
}

bool on_segment(const RegionPoint& a, const RegionPoint& b, double x, double y) {
  const double cross = (static_cast<double>(b.x) - a.x) * (y - a.y) - (static_cast<double>(b.y) - a.y) * (x - a.x);
  return cross == 0.0 && x >= std::min(a.x, b.x) && x <= std::max(a.x, b.x) &&
         y >= std::min(a.y, b.y) && y <= std::max(a.y, b.y);
}

bool area_contains(const RegionArea& area, double x, double y) {
  const auto& pts = area.points;
  if (pts.size() < 3) return false;
  bool inside = false;
  for (std::size_t i = 0, j = pts.size() - 1; i < pts.size(); j = i++) {
    if (on_segment(pts[j], pts[i], x, y)) return true;
    if ((pts[i].y > y) != (pts[j].y > y) &&
        x < (static_cast<double>(pts[j].x) - pts[i].x) * (y - pts[i].y) / (static_cast<double>(pts[j].y) - pts[i].y) + pts[i].x) {
      inside = !inside;
    }
  }
  return inside;
}

int weather_priority(const RegionData& data) {
  for (const auto& entry : data.entries) {
    if (entry.type == 3) return entry.priority;
  }
  return -1;
}

}

RegionData decode_region(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig("REGN"));
  RegionData data;
  if (const auto* rclr = reader.sized(sig("RCLR"), 4)) data.map_color = Reader::color(*rclr, 0);
  data.worldspace = reader.link(sig("WNAM"));

  RegionArea* area = nullptr;
  RegionDataEntry* entry = nullptr;
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature == sig("RPLI")) {
      data.areas.push_back(read_area(reader, sub));
      area = &data.areas.back();
      entry = nullptr;
      continue;
    }
    if (sub.signature == sig("RPLD")) {
      if (area == nullptr) reader.fail(sub.signature, "appears before any RPLI edge fall-off");
      read_points(reader, sub, *area);
      continue;
    }
    if (sub.signature == sig("RDAT")) {
      data.entries.push_back(read_entry_header(reader, sub));
      entry = &data.entries.back();
      continue;
    }
    if (sub.signature == sig("RLDM")) {
      if (entry == nullptr) reader.fail(sub.signature, "appears outside an open RDAT data entry");
      if (sub.data.size() != 4) reader.fail(sub.signature, "must be four bytes");
      entry->lod_display_distance_multiplier = Reader::f32(sub, 0);
      continue;
    }
    if (sub.signature == sig("ANAM")) {
      if (sub.data.size() != 4) reader.fail(sub.signature, "must be four bytes");
      if (entry != nullptr) {
        entry->occlusion_accuracy_dist = Reader::f32(sub, 0);
      } else if (area != nullptr) {
        area->unknown_anam = Reader::f32(sub, 0);
      } else {
        reader.fail(sub.signature, "appears before any RPLI edge fall-off");
      }
      continue;
    }
    if (!is_entry_payload(sub.signature)) continue;
    if (entry == nullptr) reader.fail(sub.signature, "appears outside an open RDAT data entry");
    if (!payload_matches_type(entry->type, sub.signature)) {
      reader.fail(sub.signature,
                  "does not belong to region data type " + std::to_string(entry->type));
    }
    if (sub.signature == sig("RDMO")) {
      if (sub.data.size() != 4) reader.fail(sub.signature, "music link must be four bytes");
      entry->music = reader.link_at(sub, 0);
    } else if (sub.signature == sig("RDMP")) {
      entry->map_name = stored_name(env, ref, reader, sub);
    } else if (sub.signature == sig("RDOT")) {
      read_objects(reader, sub, *entry);
    } else if (sub.signature == sig("RDGS")) {
      read_grasses(reader, sub, *entry);
    } else if (sub.signature == sig("RDWT")) {
      read_weathers(reader, sub, *entry);
    } else if (sub.signature == sig("RDSA")) {
      read_sounds(reader, sub, *entry);
    }
  }
  return data;
}

std::vector<FormKey> regions_at(const Environment& env, const FormKey& world, float x, float y) {
  std::vector<std::pair<int, FormKey>> hits;
  for (const auto* ref : env.winners_of(sig("REGN"))) {
    const auto data = decode_region(env, *ref);
    if (data.worldspace != world) continue;
    const bool inside = std::any_of(data.areas.begin(), data.areas.end(),
                                    [&](const RegionArea& area) { return area_contains(area, x, y); });
    if (inside) hits.emplace_back(weather_priority(data), env.metadata(*ref).form_key);
  }
  std::stable_sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  std::vector<FormKey> keys;
  for (const auto& hit : hits) keys.push_back(hit.second);
  return keys;
}

}

namespace fo4::env {
namespace {

char fold(char ch) noexcept {
  return static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
}

std::string lowered(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(), fold);
  return out;
}

std::string_view trim(std::string_view text) noexcept {
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
  return text;
}

std::size_t find_folded(std::string_view haystack, std::string_view needle, std::size_t from = 0) noexcept {
  if (needle.empty()) return 0;
  if (from > haystack.size() || haystack.size() - from < needle.size()) return std::string_view::npos;
  const auto it = std::search(haystack.begin() + static_cast<std::ptrdiff_t>(from), haystack.end(),
                              needle.begin(), needle.end(),
                              [](char a, char b) { return fold(a) == b; });
  return it == haystack.end() ? std::string_view::npos
                              : static_cast<std::size_t>(it - haystack.begin());
}

bool contains_folded(std::string_view haystack, std::string_view needle) noexcept {
  return find_folded(haystack, needle) != std::string_view::npos;
}

bool starts_with_folded(std::string_view text, std::string_view prefix) noexcept {
  return text.size() >= prefix.size() && find_folded(text.substr(0, prefix.size()), prefix) == 0;
}

bool equals_folded(std::string_view a, std::string_view lower_b) noexcept {
  return a.size() == lower_b.size() && starts_with_folded(a, lower_b);
}

bool word_start(std::string_view text, std::size_t at) noexcept {
  if (at == 0) return true;
  const auto prev = static_cast<unsigned char>(text[at - 1]);
  const auto here = static_cast<unsigned char>(text[at]);
  if (!std::isalnum(prev)) return true;
  if (std::islower(prev) && std::isupper(here)) return true;
  return std::isdigit(prev) != std::isdigit(here);
}

bool has_word_start(std::string_view text, std::string_view token) noexcept {
  for (auto at = find_folded(text, token); at != std::string_view::npos;
       at = find_folded(text, token, at + 1)) {
    if (word_start(text, at)) return true;
  }
  return false;
}

std::optional<std::int32_t> parse_int(std::string_view text) noexcept {
  text = trim(text);
  if (!text.empty() && text.front() == '+') text.remove_prefix(1);
  std::int32_t value = 0;
  const auto* end = text.data() + text.size();
  const auto [ptr, ec] = std::from_chars(text.data(), end, value);
  if (text.empty() || ec != std::errc{} || ptr != end) return std::nullopt;
  return value;
}

std::optional<std::pair<std::int32_t, std::int32_t>> parse_grid(std::string_view text) {
  auto split = text.find(',');
  if (split == std::string_view::npos) {
    const auto first = text.find_first_of(" \t");
    if (first == std::string_view::npos) return std::nullopt;
    split = first;
  }
  const auto x = parse_int(text.substr(0, split));
  const auto y = parse_int(text.substr(split + 1));
  if (!x || !y) return std::nullopt;
  return std::pair{*x, *y};
}

std::optional<std::uint32_t> parse_form_id(std::string_view text) noexcept {
  const bool prefixed = text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
  if (prefixed) text.remove_prefix(2);
  if (text.empty() || text.size() > 8) return std::nullopt;
  const bool has_digit = std::any_of(text.begin(), text.end(),
                                     [](char ch) { return std::isdigit(static_cast<unsigned char>(ch)) != 0; });
  if (!prefixed && (text.size() < 4 || !has_digit)) return std::nullopt;
  std::uint32_t value = 0;
  const auto* end = text.data() + text.size();
  const auto [ptr, ec] = std::from_chars(text.data(), end, value, 16);
  if (ec != std::errc{} || ptr != end) return std::nullopt;
  return value;
}

bool form_id_matches(std::uint32_t query, std::size_t digits, std::uint32_t local) noexcept {
  constexpr std::uint32_t k_full_local = 0x00FFFFFFu;
  constexpr std::uint32_t k_light_local = 0x00000FFFu;
  if (digits <= 6) return (local & k_full_local) == query;
  if ((query >> 24) == 0xFEu) return (local & k_light_local) == (query & k_light_local);
  return (local & k_full_local) == (query & k_full_local);
}

std::size_t form_id_digits(std::string_view text) noexcept {
  const bool prefixed = text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
  return prefixed ? text.size() - 2 : text.size();
}

}  // namespace

CellSearchQuery parse_cell_search(std::string_view text) {
  CellSearchQuery query;
  const auto trimmed = trim(text);
  query.text = lowered(trimmed);
  query.grid = parse_grid(trimmed);
  query.form_id = parse_form_id(trimmed);
  std::size_t at = 0;
  while (at < query.text.size()) {
    const auto begin = query.text.find_first_not_of(" \t", at);
    if (begin == std::string::npos) break;
    const auto end = query.text.find_first_of(" \t", begin);
    query.tokens.push_back(query.text.substr(begin, end == std::string::npos ? std::string::npos : end - begin));
    at = end == std::string::npos ? query.text.size() : end;
  }
  return query;
}

std::optional<CellSearchRank> rank_cell_search(const CellSearchQuery& query,
                                               const CellSearchFields& fields) {
  if (query.text.empty()) return CellSearchRank::any_field;
  if (query.grid && fields.grid && *query.grid == *fields.grid) return CellSearchRank::exact;
  if (query.form_id && form_id_matches(*query.form_id, form_id_digits(query.text), fields.local_form_id)) {
    return CellSearchRank::exact;
  }
  if (equals_folded(fields.editor_id, query.text)) return CellSearchRank::exact;
  if (starts_with_folded(fields.editor_id, query.text)) return CellSearchRank::editor_id_prefix;
  if (starts_with_folded(fields.name, query.text)) return CellSearchRank::name_prefix;

  const auto every = [&](auto&& matches) {
    return std::all_of(query.tokens.begin(), query.tokens.end(), matches);
  };
  if (every([&](const std::string& token) {
        return has_word_start(fields.editor_id, token) || has_word_start(fields.name, token);
      })) {
    return CellSearchRank::word_starts;
  }
  if (every([&](const std::string& token) {
        return contains_folded(fields.editor_id, token) || contains_folded(fields.name, token);
      })) {
    return CellSearchRank::title_contains;
  }
  if (every([&](const std::string& token) {
        if (contains_folded(fields.editor_id, token) || contains_folded(fields.name, token) ||
            contains_folded(fields.form_key, token)) {
          return true;
        }
        return std::any_of(fields.context.begin(), fields.context.end(),
                           [&](std::string_view field) { return contains_folded(field, token); });
      })) {
    return CellSearchRank::any_field;
  }
  return std::nullopt;
}

}  // namespace fo4::env
