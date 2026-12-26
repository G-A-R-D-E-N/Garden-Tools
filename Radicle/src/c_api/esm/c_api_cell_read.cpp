#include "c_api_land_internal.hpp"
#include "fo4/c_api_terrain.h"
#include "fo4/environment/base_records.hpp"
#include "fo4/environment/cell_view.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/environment/region.hpp"
#include "fo4/environment/terrain.hpp"
#include "fo4/text/encoding.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <deque>
#include <limits>
#include <memory>
#include <set>
#include <tuple>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using nlohmann::json;
namespace env_ns = fo4::env;

constexpr int k_world_terrain_max_radius = 4;
constexpr int k_world_terrain_default_layers = 4;

const uint8_t* bytes_or_null(std::span<const std::byte> bytes) {
  return bytes.empty() ? nullptr : reinterpret_cast<const uint8_t*>(bytes.data());
}

std::string dump(const json& value) { return value.dump(-1, ' ', false, json::error_handler_t::replace); }

json link_json(const std::optional<fo4::FormKey>& key) { return key ? json(key->to_string()) : json(nullptr); }

json optional_json(const std::optional<float>& value) { return value ? json(*value) : json(nullptr); }

json position_json(const std::optional<env_ns::Vec3>& position) {
  if (!position) return nullptr;
  return {{"x", (*position)[0]}, {"y", (*position)[1]}, {"z", (*position)[2]}};
}

std::string text_utf8(std::string_view stored) { return fo4::text::windows1252_to_utf8(stored); }

std::string editor_id_text(const env_ns::Environment& env, const env_ns::RecordRef& ref) {
  const auto meta = env.metadata(ref);
  return meta.editor_id ? text_utf8(*meta.editor_id) : std::string();
}

bool is_live_placed(const env_ns::RecordRef* ref) {
  return ref != nullptr && ref->record != nullptr && fo4::is_placed_reference_signature(ref->record->header.signature);
}

std::optional<env_ns::PlacedReferenceData> decode_or_nothing(const env_ns::Environment& env,
                                                             const env_ns::RecordRef& ref) {
  try {
    return env_ns::decode_placed_reference(env, ref);
  } catch (const env_ns::WorldDecodeError&) {
    return std::nullopt;
  }
}

class RelationList {
public:
  explicit RelationList(const env_ns::Environment& env) : env_(env) {}

  void add(std::string_view kind, const fo4::FormKey& key, const fo4::FormKey& keyword = fo4::FormKey{}) {
    if (key.owner().empty()) return;
    if (!seen_.emplace(std::string(kind), key.to_string(), keyword.to_string()).second) return;
    json entry{{"kind", std::string(kind)}, {"formKey", key.to_string()}, {"editorId", nullptr},
               {"signature", nullptr},      {"keyword", keyword_json(keyword)}, {"cell", nullptr},
               {"position", nullptr},       {"missing", true}};
    const auto* winner = env_.winner(key);
    if (winner != nullptr && winner->record != nullptr) {
      const auto meta = env_.metadata(*winner);
      if (meta.editor_id) entry["editorId"] = text_utf8(*meta.editor_id);
      entry["signature"] = meta.signature.to_string();
      entry["missing"] = false;
      if (const auto cell = env_.cell_of(*winner)) entry["cell"] = cell->to_string();
      if (is_live_placed(winner)) {
        if (const auto data = decode_or_nothing(env_, *winner)) entry["position"] = position_json(data->position);
      }
    }
    items_.push_back(std::move(entry));
  }

  json take() { return std::move(items_); }

private:
  json keyword_json(const fo4::FormKey& keyword) const {
    if (keyword.owner().empty()) return nullptr;
    json out{{"formKey", keyword.to_string()}, {"editorId", nullptr}};
    if (const auto* winner = env_.winner(keyword)) {
      const auto meta = env_.metadata(*winner);
      if (meta.editor_id) out["editorId"] = text_utf8(*meta.editor_id);
    }
    return out;
  }

  const env_ns::Environment& env_;
  std::set<std::tuple<std::string, std::string, std::string>> seen_;
  json items_ = json::array();
};

json area_json(const env_ns::RegionArea& area) {
  json points = json::array();
  for (const auto& point : area.points) points.push_back(json::array({point.x, point.y}));
  return {{"edgeFalloff", area.edge_falloff}, {"points", std::move(points)}, {"anam", optional_json(area.unknown_anam)}};
}

json region_object_json(const env_ns::RegionObject& object) {
  return {{"object", object.object.to_string()},
          {"parentIndex", object.parent_index},
          {"density", object.density},
          {"clustering", object.clustering},
          {"minSlope", object.min_slope},
          {"maxSlope", object.max_slope},
          {"flags", object.flags},
          {"radiusWithParent", object.radius_with_parent},
          {"radius", object.radius},
          {"minHeight", object.min_height},
          {"maxHeight", object.max_height},
          {"sink", object.sink},
          {"sinkVariance", object.sink_variance},
          {"sizeVariance", object.size_variance},
          {"angleVariance", json::array({object.angle_variance[0], object.angle_variance[1], object.angle_variance[2]})}};
}

json entry_json(const env_ns::RegionDataEntry& entry, std::size_t index) {
  json objects = json::array();
  for (const auto& object : entry.objects) objects.push_back(region_object_json(object));
  json grasses = json::array();
  for (const auto& grass : entry.grasses) grasses.push_back(grass.to_string());
  json weathers = json::array();
  for (const auto& weather : entry.weathers) {
    weathers.push_back({{"weather", weather.weather.to_string()}, {"chance", weather.chance}, {"global", link_json(weather.global)}});
  }
  json sounds = json::array();
  for (const auto& sound : entry.sounds) {
    sounds.push_back({{"sound", sound.sound.to_string()}, {"flags", sound.flags}, {"chance", sound.chance}});
  }
  json map_name = nullptr;
  if (entry.map_name.kind == env_ns::NameKind::inline_text) map_name = {{"text", text_utf8(entry.map_name.text)}};
  if (entry.map_name.kind == env_ns::NameKind::string_id) map_name = {{"stringId", entry.map_name.string_id}};
  return {{"source", index},
          {"type", entry.type},
          {"override", entry.override_value},
          {"priority", entry.priority},
          {"music", link_json(entry.music)},
          {"mapName", std::move(map_name)},
          {"objects", std::move(objects)},
          {"grasses", std::move(grasses)},
          {"weathers", std::move(weathers)},
          {"sounds", std::move(sounds)},
          {"lodMultiplier", optional_json(entry.lod_display_distance_multiplier)},
          {"occlusion", optional_json(entry.occlusion_accuracy_dist)}};
}

json region_json(const env_ns::Environment& env, const env_ns::RecordRef& ref, const env_ns::RegionData& data) {
  json areas = json::array();
  for (const auto& area : data.areas) areas.push_back(area_json(area));
  json entries = json::array();
  for (std::size_t index = 0; index < data.entries.size(); ++index) entries.push_back(entry_json(data.entries[index], index));
  json color = nullptr;
  if (data.map_color) color = json::array({data.map_color->red, data.map_color->green, data.map_color->blue});
  return {{"formKey", env.metadata(ref).form_key.to_string()},
          {"editorId", editor_id_text(env, ref)},
          {"mapColor", std::move(color)},
          {"worldspace", link_json(data.worldspace)},
          {"areas", std::move(areas)},
          {"entries", std::move(entries)}};
}

json weather_color_row(const env_ns::WeatherColors& colors, env_ns::WeatherColorGroup group) {
  json row = json::array();
  for (std::size_t time = 0; time < colors.times; ++time) {
    const auto color = colors.color(group, time);
    if (!color) return nullptr;
    row.push_back(json::array({color->red, color->green, color->blue}));
  }
  return row;
}

json weather_sky_json(const env_ns::Environment& env, const env_ns::RecordRef& ref, const env_ns::ClimateWeather& entry) {
  using Group = env_ns::WeatherColorGroup;
  const auto data = env_ns::decode_weather(env, ref);
  const std::pair<std::string_view, Group> groups[] = {
      {"skyUpper", Group::sky_upper}, {"skyLower", Group::sky_lower}, {"horizon", Group::horizon},
      {"ambient", Group::ambient},    {"sunlight", Group::sunlight},  {"fogNear", Group::fog_near},
      {"fogFar", Group::fog_far},
  };
  json colors = json::object();
  if (data.colors) {
    for (const auto& [name, group] : groups) colors[std::string(name)] = weather_color_row(*data.colors, group);
  }
  json fog = nullptr;
  if (data.fog_distances.size() >= 4) {
    fog = json::array({data.fog_distances[0], data.fog_distances[1], data.fog_distances[2], data.fog_distances[3]});
  }
  return {{"formKey", env.metadata(ref).form_key.to_string()},
          {"editorId", editor_id_text(env, ref)},
          {"chance", entry.chance},
          {"colors", std::move(colors)},
          {"fog", std::move(fog)}};
}

struct TerrainHolder {
  radicle_world_terrain view{};
  std::vector<env_ns::CellTerrain> described;
  std::vector<std::vector<std::byte>> colors;
  std::vector<std::vector<radicle_terrain_layer>> layers;
  std::deque<std::string> plugins;
  std::vector<radicle_cell_terrain> cells;
};

struct TerrainWindow {
  int64_t x_first;
  int64_t x_last;
  int64_t y_first;
  int64_t y_last;
};

void fill_terrain(const radicle_env& env, const fo4::FormKey& world, const TerrainWindow& window, std::size_t layer_limit,
                  TerrainHolder& holder) {
  for (int64_t y = window.y_first; y <= window.y_last; ++y) {
    for (int64_t x = window.x_first; x <= window.x_last; ++x) {
      try {
        if (auto terrain = env_ns::describe_cell_terrain(env.value, world, static_cast<int32_t>(x), static_cast<int32_t>(y), layer_limit)) {
          holder.described.push_back(std::move(*terrain));
        }
      } catch (const env_ns::WorldDecodeError&) {
        ++holder.view.malformed_cells;
      }
    }
  }
  holder.layers.resize(holder.described.size());
  holder.colors.resize(holder.described.size());
  for (std::size_t i = 0; i < holder.described.size(); ++i) {
    const auto& terrain = holder.described[i];
    holder.colors[i].assign(terrain.colors.begin(), terrain.colors.end());
    for (const auto& layer : terrain.layers) {
      holder.layers[i].push_back({layer.diffuse.c_str(), layer.weights.data(), layer.weights.size()});
    }
    const auto cell_key = to_c_key(env, terrain.cell);
    const char* plugin = nullptr;
    if (cell_key.plugin != nullptr) {
      holder.plugins.emplace_back(cell_key.plugin);
      plugin = holder.plugins.back().c_str();
    }
    holder.cells.push_back({{plugin, cell_key.local_id}, terrain.grid_x, terrain.grid_y, terrain.heights.base,
                             terrain.heights.heights.data(), terrain.heights.heights.size(),
                             bytes_or_null(holder.colors[i]), holder.colors[i].size(), data_or_null(holder.layers[i]),
                             holder.layers[i].size()});
  }
}

struct PaintHolder {
  radicle_land_paint view{};
  radicle_c_land_detail::PaintStorage storage;
};

void add_incoming_relations(const radicle_env& env, const fo4::FormKey& key, const env_ns::PlacedReferenceData& data,
                            RelationList& relations) {
  const auto& environment = env.value;
  std::set<std::string> visited;
  for (const auto& hit : reference_graph(env).referenced_by(key)) {
    if (!visited.insert(hit.source.to_string()).second) continue;
    const auto* source = environment.winner(hit.source);
    if (!is_live_placed(source) || source->record->header.flags.is_deleted()) continue;
    const auto other = decode_or_nothing(environment, *source);
    if (!other) continue;
    if (other->enable_parent && other->enable_parent->reference == key) relations.add("enableChild", hit.source);
    for (const auto& linked : other->linked_references) {
      if (linked.reference == key) relations.add("linkedFrom", hit.source, linked.keyword);
    }
    for (const auto& parent : other->activate_parents) {
      if (parent.reference == key) relations.add("activateChild", hit.source);
    }
    if (other->teleport && other->teleport->door == key && !(data.teleport && data.teleport->door == hit.source)) {
      relations.add("teleportFrom", hit.source);
    }
  }
}

}  // namespace

extern "C" {

radicle_status radicle_env_reference_relations(const radicle_env* env, radicle_form_key reference, char** out_json) {
  clear_error();
  if (!all_present(env, out_json)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_json are required");
  *out_json = nullptr;
  return guarded("unknown exception while classifying reference relations", [&] {
    const auto key = to_form_key(reference);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    const auto& environment = env->value;
    const auto* winner = environment.winner(*key);
    if (winner == nullptr || winner->record == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "placed reference is not present");
    if (!is_live_placed(winner)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not a placed reference");
    const auto data = env_ns::decode_placed_reference(environment, *winner);

    RelationList relations(environment);
    if (data.enable_parent) relations.add("enableParent", data.enable_parent->reference);
    for (const auto& linked : data.linked_references) relations.add("linkedRef", linked.reference, linked.keyword);
    for (const auto& parent : data.activate_parents) relations.add("activateParent", parent.reference);
    if (data.teleport) relations.add("teleportDoor", data.teleport->door);

    add_incoming_relations(*env, *key, data, relations);

    const auto cell = environment.cell_of(*winner);
    return copy_out_string(dump({{"formKey", key->to_string()},
                                 {"cell", cell ? json(cell->to_string()) : json(nullptr)},
                                 {"position", position_json(data.position)},
                                 {"relations", relations.take()}}),
                           out_json);
  });
}

radicle_status radicle_region_decode_json(const radicle_env* env, const radicle_record* record, char** out_json) {
  clear_error();
  if (!all_present(env, record, out_json)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, record and out_json are required");
  *out_json = nullptr;
  if (!belongs_to_env(env, to_ref(record))) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record does not belong to this environment");
  return guarded("unknown exception while decoding REGN", [&] {
    const auto& ref = *to_ref(record);
    if (ref.record->header.signature != fo4::Signature::from_string("REGN")) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not a REGN");
    }
    return copy_out_string(dump(region_json(env->value, ref, env_ns::decode_region(env->value, ref))), out_json);
  });
}

radicle_status radicle_env_world_regions_json(const radicle_env* env, radicle_form_key worldspace, char** out_json) {
  clear_error();
  if (!all_present(env, out_json)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_json are required");
  *out_json = nullptr;
  return guarded("unknown exception while listing world regions", [&] {
    const auto world = to_form_key(worldspace);
    if (!world) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    json regions = json::array();
    json unreadable = json::array();
    for (const auto* ref : env->value.winners_of(fo4::Signature::from_string("REGN"))) {
      if (ref->record->header.flags.is_deleted()) continue;
      try {
        const auto data = env_ns::decode_region(env->value, *ref);
        if (data.worldspace != world) continue;
        regions.push_back(region_json(env->value, *ref, data));
      } catch (const std::exception& error) {
        unreadable.push_back({{"formKey", env->value.metadata(*ref).form_key.to_string()}, {"error", error.what()}});
      }
    }
    return copy_out_string(dump({{"worldspace", world->to_string()}, {"regions", std::move(regions)}, {"unreadable", std::move(unreadable)}}),
                           out_json);
  });
}

radicle_status radicle_env_cell_sky_json(const radicle_env* env, radicle_form_key cell, char** out_json) {
  clear_error();
  if (!all_present(env, out_json)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_json are required");
  *out_json = nullptr;
  return guarded("unknown exception while reading the cell sky", [&] {
    const auto key = to_form_key(cell);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    const auto& environment = env->value;
    const auto summary = env_ns::describe_cell(environment, *key);
    if (!summary) return fail(RADICLE_STATUS_NOT_FOUND, "cell not found");

    json weathers = json::array();
    json failed = json::array();
    json timing = nullptr;
    json climate_key = nullptr;
    const auto* world = summary->interior || !summary->worldspace ? nullptr : environment.winner(*summary->worldspace);
    const auto* climate = world != nullptr ? env_ns::resolve_climate(environment, *world) : nullptr;
    if (climate != nullptr) {
      const auto data = env_ns::decode_climate(environment, *climate);
      climate_key = environment.metadata(*climate).form_key.to_string();
      if (data.timing) {
        timing = {{"sunriseBegin", data.timing->sunrise_begin_hours()},
                  {"sunriseEnd", data.timing->sunrise_end_hours()},
                  {"sunsetBegin", data.timing->sunset_begin_hours()},
                  {"sunsetEnd", data.timing->sunset_end_hours()}};
      }
      for (const auto& entry : data.weathers) {
        const auto* weather = environment.winner(entry.weather);
        if (weather == nullptr || weather->record->header.flags.is_deleted() ||
            weather->record->header.signature != fo4::Signature::from_string("WTHR")) {
          continue;
        }
        try {
          weathers.push_back(weather_sky_json(environment, *weather, entry));
        } catch (const std::exception& error) {
          failed.push_back({{"formKey", environment.metadata(*weather).form_key.to_string()}, {"error", error.what()}});
        }
      }
    }
    return copy_out_string(dump({{"cellFormKey", summary->key.to_string()},
                                 {"climateFormKey", climate_key},
                                 {"timing", timing},
                                 {"weathers", weathers},
                                 {"failed", failed}}),
                           out_json);
  });
}

radicle_status radicle_env_world_terrain(const radicle_env* env, radicle_form_key worldspace, int32_t center_x,
                                         int32_t center_y, int32_t radius, int32_t max_layers,
                                         radicle_world_terrain** out_terrain) {
  clear_error();
  if (!all_present(env, out_terrain)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_terrain are required");
  *out_terrain = nullptr;
  if (radius < 0 || radius > k_world_terrain_max_radius) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "radius must be 0 to 4");
  }
  if (max_layers < 0 || max_layers > static_cast<int32_t>(env_ns::k_cell_terrain_max_layers)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "max_layers must be 0 to 8");
  }
  const int64_t x_first = static_cast<int64_t>(center_x) - radius;
  const int64_t x_last = static_cast<int64_t>(center_x) + radius;
  const int64_t y_first = static_cast<int64_t>(center_y) - radius;
  const int64_t y_last = static_cast<int64_t>(center_y) + radius;
  constexpr int64_t k_grid_min = std::numeric_limits<int32_t>::min();
  constexpr int64_t k_grid_max = std::numeric_limits<int32_t>::max();
  if (x_first < k_grid_min || x_last > k_grid_max || y_first < k_grid_min || y_last > k_grid_max) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "terrain window leaves the 32-bit cell grid");
  }
  const auto layer_limit = static_cast<std::size_t>(max_layers == 0 ? k_world_terrain_default_layers : max_layers);
  return guarded("unknown exception while describing world terrain", [&] {
    const auto world = to_form_key(worldspace);
    if (!world) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    if (env->value.winner(*world) == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "worldspace not found");
    auto holder = std::make_unique<TerrainHolder>();
    fill_terrain(*env, *world, {x_first, x_last, y_first, y_last}, layer_limit, *holder);
    holder->view.cells = data_or_null(holder->cells);
    holder->view.cell_count = holder->cells.size();
    return finish_holder(std::move(holder), out_terrain);
  });
}

void radicle_world_terrain_free(radicle_world_terrain* terrain) { free_holder<TerrainHolder>(terrain); }

radicle_status radicle_landscape_paint(const radicle_env* env, const radicle_record* record, radicle_land_paint** out_paint) {
  return guarded(env, record, out_paint, "unknown exception while decoding LAND paint", [&](PaintHolder& holder) {
    radicle_c_land_detail::fill_paint(*env, env_ns::decode_landscape(env->value, *to_ref(record)), holder.storage,
                                      holder.view);
  }, "env, record and out_paint are required");
}

void radicle_landscape_paint_free(radicle_land_paint* paint) { free_holder<PaintHolder>(paint); }

radicle_status radicle_worldspace_get_extra(const radicle_env* env, const radicle_record* record,
                                            radicle_worldspace_extra* out_extra) {
  return guarded(env, record, out_extra, "unknown exception while decoding WRLD", [&](radicle_worldspace_extra& extra) {
    const auto data = env_ns::decode_worldspace(env->value, *to_ref(record));
    if (data.map_usable) {
      extra.has_map_usable = 1;
      extra.map_usable[0] = (*data.map_usable)[0];
      extra.map_usable[1] = (*data.map_usable)[1];
    }
    if (data.map_cells) {
      extra.has_map_cells = 1;
      extra.map_nw[0] = (*data.map_cells)[0];
      extra.map_nw[1] = (*data.map_cells)[1];
      extra.map_se[0] = (*data.map_cells)[2];
      extra.map_se[1] = (*data.map_cells)[3];
    }
    if (data.map_offset) {
      extra.has_map_offset = 1;
      std::copy(data.map_offset->begin(), data.map_offset->end(), extra.map_offset);
    }
    if (data.lod_multiplier) {
      extra.has_lod_multiplier = 1;
      extra.lod_multiplier = *data.lod_multiplier;
    }
    if (data.fixed_center) {
      extra.has_fixed_center = 1;
      extra.fixed_center[0] = (*data.fixed_center)[0];
      extra.fixed_center[1] = (*data.fixed_center)[1];
    }
    extra.music = to_c_key(*env, data.music);
    extra.encounter_zone = to_c_key(*env, data.encounter_zone);
    extra.location = to_c_key(*env, data.location);
    extra.map_image = stored_text(*env, data.map_image);
  });
}

radicle_status radicle_env_navmesh_persistent(const radicle_env* env, radicle_form_key cell, radicle_form_key navmesh,
                                              int32_t* out_persistent) {
  clear_error();
  if (!all_present(env, out_persistent)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_persistent are required");
  return guarded("unknown exception while reading navmesh persistence", [&] {
    const auto cell_key = to_form_key(cell);
    const auto navmesh_key = to_form_key(navmesh);
    if (!cell_key || !navmesh_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    const auto nav = fo4::Signature::from_string("NAVM");
    for (const auto& child : env->value.cell_children(*cell_key)) {
      if (child.ref->record->header.signature == nav && child.ref->record->form_key == *navmesh_key) {
        *out_persistent = child.persistent ? 1 : 0;
        return RADICLE_STATUS_OK;
      }
    }
    return fail(RADICLE_STATUS_NOT_FOUND, "navmesh is not a child of the cell");
  });
}

}  // extern "C"
