#include "c_api_forms_internal.hpp"
#include "fo4/c_api_cell_edit.h"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"

#include <nlohmann/json.hpp>

#include <new>

#include <cmath>
#include <cstdint>
#include <limits>
#include <map>

namespace {

using namespace radicle_c_forms_detail;
using nlohmann::json;

std::int64_t integer_value(const json& value, const std::string& name, std::int64_t minimum, std::int64_t maximum) {
  if (!value.is_number_integer()) throw std::invalid_argument(name + " must be an integer");
  if (value.is_number_unsigned() && value.get<std::uint64_t>() > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
    throw std::invalid_argument(name + " is out of range");
  }
  const auto number = value.get<std::int64_t>();
  if (number < minimum || number > maximum) throw std::invalid_argument(name + " is out of range");
  return number;
}

float float_value(const json& value, const std::string& name) {
  if (!value.is_number()) throw std::invalid_argument(name + " must be a number");
  const auto number = value.get<float>();
  if (!std::isfinite(number)) throw std::invalid_argument(name + " is out of range");
  return number;
}

std::optional<fo4::FormKey> link_value(const json& value, const std::string& name) {
  if (value.is_null()) return std::nullopt;
  if (!value.is_string()) throw std::invalid_argument(name + " must be a FormKey or null");
  return fo4::FormKey::parse(value.get<std::string>());
}

fo4::FormKey required_link(const json& value, const std::string& name) {
  const auto key = link_value(value, name);
  if (!key) throw std::invalid_argument(name + " must be a FormKey");
  return *key;
}

const json& member(const json& object, const char* name) {
  if (!object.is_object()) throw std::invalid_argument("expected an object");
  const auto found = object.find(name);
  if (found == object.end()) throw std::invalid_argument(std::string("missing ") + name);
  return *found;
}

std::optional<float> optional_float_member(const json& object, const char* name) {
  const auto found = object.find(name);
  if (found == object.end() || found->is_null()) return std::nullopt;
  return float_value(*found, name);
}

template <typename T>
T unsigned_member(const json& object, const char* name, std::int64_t maximum) {
  return static_cast<T>(integer_value(member(object, name), name, 0, maximum));
}

std::array<float, 2> point_value(const json& value, const std::string& name) {
  if (!value.is_array() || value.size() != 2) throw std::invalid_argument(name + " must be an [x, y] array");
  return {float_value(value[0], name), float_value(value[1], name)};
}

template <typename T>
std::array<T, 2> integer_pair(const json& value, const std::string& name, std::int64_t minimum, std::int64_t maximum) {
  if (!value.is_array() || value.size() != 2) throw std::invalid_argument(name + " must be an array of 2 integers");
  return {static_cast<T>(integer_value(value[0], name, minimum, maximum)),
          static_cast<T>(integer_value(value[1], name, minimum, maximum))};
}

using WorldEditSetter = void (*)(fo4::forms::WorldEdit& edit, const json& value, const std::string& name);

const std::map<std::string, WorldEditSetter>& world_edit_setters() {
  static const std::map<std::string, WorldEditSetter> setters{
      {"Flags", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) {
         edit.flags = static_cast<std::uint8_t>(integer_value(value, name, 0, 255));
       }},
      {"ParentFlags", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) {
         edit.parent_flags = static_cast<std::uint16_t>(integer_value(value, name, 0, 65535));
       }},
      {"Parent", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) { edit.parent = link_value(value, name); }},
      {"Climate", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) { edit.climate = link_value(value, name); }},
      {"Water", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) { edit.water = link_value(value, name); }},
      {"LightingTemplate", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) {
         edit.lighting_template = link_value(value, name);
       }},
      {"DefaultLandHeight", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) {
         edit.default_land_height = float_value(value, name);
       }},
      {"DefaultWaterHeight", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) {
         edit.default_water_height = float_value(value, name);
       }},
      {"BoundsMin", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) { edit.bounds_min = point_value(value, name); }},
      {"BoundsMax", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) { edit.bounds_max = point_value(value, name); }},
      {"LodWater", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) { edit.lod_water = link_value(value, name); }},
      {"LodWaterHeight", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) {
         edit.lod_water_height = float_value(value, name);
       }},
      {"MapUsable", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) {
         edit.map_usable = integer_pair<std::int32_t>(value, name, INT32_MIN, INT32_MAX);
       }},
      {"MapNW", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) {
         edit.map_nw = integer_pair<std::int16_t>(value, name, INT16_MIN, INT16_MAX);
       }},
      {"MapSE", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) {
         edit.map_se = integer_pair<std::int16_t>(value, name, INT16_MIN, INT16_MAX);
       }},
      {"FixedCenter", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) {
         edit.fixed_center = integer_pair<std::int16_t>(value, name, INT16_MIN, INT16_MAX);
       }},
      {"LodMultiplier", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) {
         edit.lod_multiplier = float_value(value, name);
       }},
      {"MapOffset", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) {
         if (!value.is_array() || value.size() != 4) throw std::invalid_argument(name + " must be [scale, x, y, z]");
         edit.map_offset = std::array<float, 4>{float_value(value[0], name), float_value(value[1], name),
                                                float_value(value[2], name), float_value(value[3], name)};
       }},
      {"Music", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) { edit.music = link_value(value, name); }},
      {"EncounterZone", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) {
         edit.encounter_zone = link_value(value, name);
       }},
      {"Location", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) { edit.location = link_value(value, name); }},
      {"MapImage", [](fo4::forms::WorldEdit& edit, const json& value, const std::string& name) {
         if (!value.is_string() && !value.is_null()) throw std::invalid_argument(name + " must be a path or null");
         edit.map_image = value.is_null() ? std::string() : value.get<std::string>();
       }},
  };
  return setters;
}

fo4::forms::WorldEdit world_edit_from(const json& changes) {
  fo4::forms::WorldEdit edit;
  const auto& setters = world_edit_setters();
  for (const auto& item : changes.items()) {
    const auto setter = setters.find(item.key());
    if (setter == setters.end()) throw std::invalid_argument("a world edit has no property " + item.key());
    setter->second(edit, item.value(), item.key());
  }
  return edit;
}

fo4::env::RegionArea area_from(const json& value) {
  fo4::env::RegionArea area;
  area.edge_falloff = unsigned_member<std::uint32_t>(value, "edgeFalloff", UINT32_MAX);
  const auto& points = member(value, "points");
  if (!points.is_array()) throw std::invalid_argument("points must be an array");
  for (const auto& point : points) {
    if (!point.is_array() || point.size() != 2) throw std::invalid_argument("a point must be [x, y]");
    area.points.push_back({float_value(point[0], "x"), float_value(point[1], "y")});
  }
  area.unknown_anam = optional_float_member(value, "anam");
  return area;
}

fo4::env::RegionObject object_from(const json& value) {
  fo4::env::RegionObject object;
  object.object = required_link(member(value, "object"), "object");
  object.parent_index = unsigned_member<std::uint16_t>(value, "parentIndex", UINT16_MAX);
  object.density = float_value(member(value, "density"), "density");
  object.clustering = unsigned_member<std::uint8_t>(value, "clustering", 255);
  object.min_slope = unsigned_member<std::uint8_t>(value, "minSlope", 255);
  object.max_slope = unsigned_member<std::uint8_t>(value, "maxSlope", 255);
  object.flags = unsigned_member<std::uint8_t>(value, "flags", 255);
  object.radius_with_parent = unsigned_member<std::uint16_t>(value, "radiusWithParent", UINT16_MAX);
  object.radius = unsigned_member<std::uint16_t>(value, "radius", UINT16_MAX);
  object.min_height = float_value(member(value, "minHeight"), "minHeight");
  object.max_height = float_value(member(value, "maxHeight"), "maxHeight");
  object.sink = float_value(member(value, "sink"), "sink");
  object.sink_variance = float_value(member(value, "sinkVariance"), "sinkVariance");
  object.size_variance = float_value(member(value, "sizeVariance"), "sizeVariance");
  const auto& angles = member(value, "angleVariance");
  if (!angles.is_array() || angles.size() != 3) throw std::invalid_argument("angleVariance must have three values");
  for (std::size_t index = 0; index < 3; ++index) {
    object.angle_variance[index] = static_cast<std::uint16_t>(integer_value(angles[index], "angleVariance", 0, UINT16_MAX));
  }
  return object;
}

void read_map_name(const json& name, fo4::forms::RegionEditEntry& entry) {
  if (const auto text = name.find("text"); text != name.end()) {
    if (!text->is_string()) throw std::invalid_argument("mapName text must be a string");
    const auto utf8 = text->get<std::string>();
    entry.map_name = fo4::text::utf8_to_windows1252(utf8).value_or(utf8);
  } else if (const auto bytes = name.find("bytes"); bytes != name.end()) {
    if (!bytes->is_array()) throw std::invalid_argument("mapName bytes must be an array");
    std::string raw;
    for (const auto& byte : *bytes) raw.push_back(static_cast<char>(integer_value(byte, "mapName bytes", 0, 255)));
    entry.map_name = std::move(raw);
  } else {
    entry.map_name_id = unsigned_member<std::uint32_t>(name, "stringId", UINT32_MAX);
  }
}

fo4::forms::RegionEditEntry entry_from(const json& value) {
  fo4::forms::RegionEditEntry entry;
  if (const auto source = value.find("source"); source != value.end() && !source->is_null()) {
    entry.source = static_cast<std::size_t>(integer_value(*source, "source", 0, INT32_MAX));
  }
  entry.type = unsigned_member<std::uint32_t>(value, "type", UINT32_MAX);
  entry.override_value = unsigned_member<std::uint8_t>(value, "override", 255);
  entry.priority = unsigned_member<std::uint8_t>(value, "priority", 255);
  if (const auto music = value.find("music"); music != value.end()) entry.music = link_value(*music, "music");
  if (const auto name = value.find("mapName"); name != value.end() && !name->is_null()) read_map_name(*name, entry);
  for (const auto& item : member(value, "objects")) entry.objects.push_back(object_from(item));
  for (const auto& item : member(value, "grasses")) entry.grasses.push_back(required_link(item, "grass"));
  for (const auto& item : member(value, "weathers")) {
    fo4::env::RegionWeather weather;
    weather.weather = required_link(member(item, "weather"), "weather");
    weather.chance = unsigned_member<std::uint32_t>(item, "chance", UINT32_MAX);
    if (const auto global = item.find("global"); global != item.end()) weather.global = link_value(*global, "global");
    entry.weathers.push_back(weather);
  }
  for (const auto& item : member(value, "sounds")) {
    fo4::env::RegionSound sound;
    if (const auto link = link_value(member(item, "sound"), "sound")) sound.sound = *link;
    sound.flags = unsigned_member<std::uint32_t>(item, "flags", UINT32_MAX);
    sound.chance = float_value(member(item, "chance"), "chance");
    entry.sounds.push_back(sound);
  }
  entry.lod_multiplier = optional_float_member(value, "lodMultiplier");
  entry.occlusion_accuracy_dist = optional_float_member(value, "occlusion");
  return entry;
}

fo4::forms::RegionEdit region_edit_from(const json& changes) {
  fo4::forms::RegionEdit edit;
  for (const auto& item : changes.items()) {
    const std::string& name = item.key();
    const auto& value = item.value();
    if (name == "mapColor") {
      if (!value.is_array() || value.size() != 3) throw std::invalid_argument("mapColor must be [red, green, blue]");
      edit.map_color = fo4::env::ByteColor{static_cast<std::uint8_t>(integer_value(value[0], name, 0, 255)),
                                           static_cast<std::uint8_t>(integer_value(value[1], name, 0, 255)),
                                           static_cast<std::uint8_t>(integer_value(value[2], name, 0, 255))};
    } else if (name == "worldspace") {
      edit.worldspace = required_link(value, name);
    } else if (name == "areas") {
      if (!value.is_array()) throw std::invalid_argument("areas must be an array");
      std::vector<fo4::env::RegionArea> areas;
      for (const auto& area : value) areas.push_back(area_from(area));
      edit.areas = std::move(areas);
    } else if (name == "entries") {
      if (!value.is_array()) throw std::invalid_argument("entries must be an array");
      std::vector<fo4::forms::RegionEditEntry> entries;
      for (const auto& entry : value) entries.push_back(entry_from(entry));
      edit.entries = std::move(entries);
    } else throw std::invalid_argument("a region edit has no property " + name);
  }
  return edit;
}

radicle_status edit_outcome(radicle_world_edit_status status, const char* what) {
  switch (status) {
    case RADICLE_WORLD_EDIT_EDITED: return RADICLE_STATUS_OK;
    case RADICLE_WORLD_EDIT_WORLD_MISSING: return fail(RADICLE_STATUS_NOT_FOUND, (std::string("no ") + what + " with that key").c_str());
    case RADICLE_WORLD_EDIT_WORLD_DELETED: return fail(RADICLE_STATUS_NOT_FOUND, (std::string("the winning ") + what + " is deleted").c_str());
    case RADICLE_WORLD_EDIT_NOT_A_WORLD: return fail(RADICLE_STATUS_INVALID_ARGUMENT, (std::string("the key does not name a ") + what).c_str());
    case RADICLE_WORLD_EDIT_TARGET_MISSING: return fail(RADICLE_STATUS_NOT_FOUND, "a link target is not in the environment");
    case RADICLE_WORLD_EDIT_TARGET_TYPE_NOT_ALLOWED: return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a link target has a record type this field does not accept");
    case RADICLE_WORLD_EDIT_TARGET_NOT_MASTER: return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a link target must come from a master of the patch");
    case RADICLE_WORLD_EDIT_INVALID_VALUE: return fail(RADICLE_STATUS_INVALID_ARGUMENT, "an edit value is out of range or does not fit its data type");
    case RADICLE_WORLD_EDIT_MALFORMED: return fail(RADICLE_STATUS_PARSE_ERROR, (std::string("the ") + what + " record is malformed").c_str());
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown edit status");
}

const char* copied_from_name(const radicle_env& env, const std::string& filename) {
  const auto index = env.value.find_plugin(filename);
  if (!index) return nullptr;
  return env.value.plugin(*index).key.filename().data();
}

template <class Fn>
radicle_status json_guarded(const char* what, Fn&& fn) {
  return guarded(what, [&] {
    try {
      return fn();
    } catch (const json::exception& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const std::invalid_argument& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

std::optional<json> parse_changes(const char* text) {
  auto changes = json::parse(text);
  if (!changes.is_object() || changes.empty()) return std::nullopt;
  return changes;
}

}  // namespace

static_assert(static_cast<int>(fo4::forms::WorldEditStatus::edited) == RADICLE_WORLD_EDIT_EDITED);
static_assert(static_cast<int>(fo4::forms::WorldEditStatus::world_missing) == RADICLE_WORLD_EDIT_WORLD_MISSING);
static_assert(static_cast<int>(fo4::forms::WorldEditStatus::world_deleted) == RADICLE_WORLD_EDIT_WORLD_DELETED);
static_assert(static_cast<int>(fo4::forms::WorldEditStatus::not_a_world) == RADICLE_WORLD_EDIT_NOT_A_WORLD);
static_assert(static_cast<int>(fo4::forms::WorldEditStatus::target_missing) == RADICLE_WORLD_EDIT_TARGET_MISSING);
static_assert(static_cast<int>(fo4::forms::WorldEditStatus::target_type_not_allowed) == RADICLE_WORLD_EDIT_TARGET_TYPE_NOT_ALLOWED);
static_assert(static_cast<int>(fo4::forms::WorldEditStatus::target_not_master) == RADICLE_WORLD_EDIT_TARGET_NOT_MASTER);
static_assert(static_cast<int>(fo4::forms::WorldEditStatus::invalid_value) == RADICLE_WORLD_EDIT_INVALID_VALUE);
static_assert(static_cast<int>(fo4::forms::WorldEditStatus::malformed) == RADICLE_WORLD_EDIT_MALFORMED);
static_assert(static_cast<int>(fo4::forms::RegionEditStatus::edited) == static_cast<int>(RADICLE_WORLD_EDIT_EDITED));
static_assert(static_cast<int>(fo4::forms::RegionEditStatus::region_missing) == static_cast<int>(RADICLE_WORLD_EDIT_WORLD_MISSING));
static_assert(static_cast<int>(fo4::forms::RegionEditStatus::region_deleted) == static_cast<int>(RADICLE_WORLD_EDIT_WORLD_DELETED));
static_assert(static_cast<int>(fo4::forms::RegionEditStatus::not_a_region) == static_cast<int>(RADICLE_WORLD_EDIT_NOT_A_WORLD));
static_assert(static_cast<int>(fo4::forms::RegionEditStatus::target_missing) == static_cast<int>(RADICLE_WORLD_EDIT_TARGET_MISSING));
static_assert(static_cast<int>(fo4::forms::RegionEditStatus::target_type_not_allowed) == static_cast<int>(RADICLE_WORLD_EDIT_TARGET_TYPE_NOT_ALLOWED));
static_assert(static_cast<int>(fo4::forms::RegionEditStatus::target_not_master) == static_cast<int>(RADICLE_WORLD_EDIT_TARGET_NOT_MASTER));
static_assert(static_cast<int>(fo4::forms::RegionEditStatus::invalid_value) == static_cast<int>(RADICLE_WORLD_EDIT_INVALID_VALUE));
static_assert(static_cast<int>(fo4::forms::RegionEditStatus::malformed) == static_cast<int>(RADICLE_WORLD_EDIT_MALFORMED));

extern "C" {

radicle_status radicle_plugin_set_world_properties(radicle_plugin* patch, const radicle_env* env, radicle_form_key world,
                                                   const char* changes_json, radicle_world_edit_status* out_status,
                                                   const char** out_copied_from) try {
  clear_error();
  if (out_copied_from != nullptr) *out_copied_from = nullptr;
  const auto key = to_form_key(world);
  if (!all_present(patch, env, changes_json, out_status, out_copied_from) || !key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, a valid worldspace key, changes_json and both outputs are required");
  }
  return json_guarded("unknown exception while editing a worldspace", [&] {
    const auto changes = parse_changes(changes_json);
    if (!changes) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "changes_json must be a nonempty object");
    const auto edit = world_edit_from(*changes);
    auto work = patch->value;
    const auto result = fo4::forms::edit_world(work, env->value, *key, edit);
    *out_status = static_cast<radicle_world_edit_status>(result.status);
    if (result.status != fo4::forms::WorldEditStatus::edited) return edit_outcome(static_cast<radicle_world_edit_status>(result.status), "WRLD");
    patch->value = std::move(work);
    *out_copied_from = copied_from_name(*env, result.copied_from);
    return RADICLE_STATUS_OK;
  });
} catch (const std::bad_alloc&) {
  return fail(RADICLE_STATUS_OUT_OF_MEMORY, "out of memory");
}

radicle_status radicle_plugin_set_region(radicle_plugin* patch, const radicle_env* env, radicle_form_key region,
                                         const char* changes_json, radicle_region_edit_status* out_status,
                                         const char** out_copied_from) try {
  clear_error();
  if (out_copied_from != nullptr) *out_copied_from = nullptr;
  const auto key = to_form_key(region);
  if (!all_present(patch, env, changes_json, out_status, out_copied_from) || !key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, a valid region key, changes_json and both outputs are required");
  }
  return json_guarded("unknown exception while editing a region", [&] {
    const auto changes = parse_changes(changes_json);
    if (!changes) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "changes_json must be a nonempty object");
    const auto edit = region_edit_from(*changes);
    auto work = patch->value;
    const auto result = fo4::forms::edit_region(work, env->value, *key, edit);
    if (result.status == fo4::forms::RegionEditStatus::map_name_unresolved) {
      *out_status = RADICLE_REGION_EDIT_INVALID_VALUE;
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "the region's map name is a string-table ID, which a non-localized patch cannot hold");
    }
    *out_status = static_cast<radicle_region_edit_status>(result.status);
    if (result.status != fo4::forms::RegionEditStatus::edited) return edit_outcome(static_cast<radicle_world_edit_status>(result.status), "REGN");
    patch->value = std::move(work);
    *out_copied_from = copied_from_name(*env, result.copied_from);
    return RADICLE_STATUS_OK;
  });
} catch (const std::bad_alloc&) {
  return fail(RADICLE_STATUS_OUT_OF_MEMORY, "out of memory");
}

radicle_status radicle_plugin_create_region(radicle_plugin* patch, const radicle_env* env, radicle_form_key worldspace,
                                            const char* editor_id, radicle_form_key* out_key) try {
  clear_error();
  if (out_key != nullptr) *out_key = {nullptr, 0};
  const auto world = to_form_key(worldspace);
  if (!all_present(patch, env, editor_id, out_key) || !world || *editor_id == '\0') {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, a valid worldspace key, a nonempty editor_id and out_key are required");
  }
  if (!text_representable(editor_id)) return bad_text();
  return json_guarded("unknown exception while creating a region", [&] {
    const auto stored = fo4::text::utf8_to_windows1252(editor_id);
    if (!stored) return bad_text();
    auto work = patch->value;
    const auto created = fo4::create_record(work, fo4::Signature::from_string("REGN"), *stored);
    if (created.status != fo4::RecordCreateStatus::created) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a region could not be created with that editor ID");
    }
    fo4::forms::RegionEdit edit;
    edit.worldspace = *world;
    const auto result = fo4::forms::edit_region(work, env->value, created.key, edit);
    if (result.status != fo4::forms::RegionEditStatus::edited) return edit_outcome(static_cast<radicle_world_edit_status>(result.status), "REGN");
    patch->value = std::move(work);
    *out_key = {patch->value.key.filename().data(), created.key.local().value()};
    return RADICLE_STATUS_OK;
  });
} catch (const std::bad_alloc&) {
  return fail(RADICLE_STATUS_OUT_OF_MEMORY, "out of memory");
}

}  // extern "C"
