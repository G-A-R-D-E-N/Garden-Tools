#include "c_api_lod_internal.hpp"

#include "fo4/core/error.hpp"
#include "fo4/core/hash.hpp"
#include "fo4/lod/lod_surface.hpp"
#include "fo4/lod/object_atlas.hpp"
#include "fo4/lod/object_candidates.hpp"
#include "fo4/lod/terrain_heightfield.hpp"
#include "fo4/lod/terrain_tile.hpp"
#include "fo4/text/encoding.hpp"
#include "fo4/io/path_text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <system_error>

namespace {

using namespace radicle_c_detail;
using namespace radicle_lod_detail;

std::vector<std::filesystem::path> split_paths(std::string_view text) {
  std::vector<std::filesystem::path> paths;
  std::size_t position = 0;
  while (position <= text.size()) {
    const auto end = text.find('\n', position);
    auto line = end == std::string_view::npos ? text.substr(position) : text.substr(position, end - position);
    position = end == std::string_view::npos ? text.size() + 1 : end + 1;
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (!line.empty()) paths.push_back(utf8_path(line));
  }
  return paths;
}

using namespace fo4::lod;

// Invariant: non-finite floats become null so the payload always parses as JSON.
std::string json_number(float value) { return std::isfinite(value) ? std::to_string(value) : std::string{"null"}; }

template <std::size_t N>
std::string json_numbers(const std::array<float, N>& values) {
  std::string out;
  for (std::size_t index = 0; index < N; ++index) {
    if (index != 0) out.push_back(',');
    out += json_number(values[index]);
  }
  return out;
}

std::string json_form_key(const fo4::FormKey& key) {
  return "{\"plugin\":" + json_quote(key.owner().filename()) + ",\"localId\":" +
         std::to_string(key.local().value()) + "}";
}

std::uint64_t digest_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return 0;
  std::uint64_t hash = fo4::k_fnv64_offset;
  std::array<char, 1U << 16> buffer{};
  while (in) {
    in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    const auto read = static_cast<std::size_t>(in.gcount());
    hash = fo4::fnv1a64(std::string_view{buffer.data(), read}, hash);
  }
  return hash;
}

std::uint64_t digest_bytes(std::span<const std::byte> bytes) {
  return fo4::fnv1a64_bytes(bytes);
}

// Constraint: an input is keyed by file name, size and content or archive write time, never by absolute path.
std::optional<fo4::lod::LodInput> input_for_file(const std::filesystem::path& path, bool digest_content) {
  std::error_code status;
  const auto size = std::filesystem::file_size(path, status);
  if (status) return std::nullopt;
  const auto stamp = std::filesystem::last_write_time(path, status);
  if (status) return std::nullopt;
  return fo4::lod::LodInput{fo4::io::utf8(path.filename()), static_cast<std::uint64_t>(size),
                            digest_content ? digest_file(path) : 0,
                            digest_content ? 0 : static_cast<std::uint64_t>(stamp.time_since_epoch().count())};
}

// Invariant: a tile is rebuilt when a plugin changes, and the lodsettings file is an input too.
std::optional<fo4::lod::LodInput> settings_input(const radicle_lod& lod, const fo4::lod::LodWorld& world) {
  if (!fo4::lod::lod_worldspace_name_is_safe(world.name)) return std::nullopt;
  try {
    const auto path = fo4::lod::lod_settings_path(world.name);
    const auto location = lod.assets->locate(path);
    if (!location.has_value()) return std::nullopt;
    const auto bytes = lod.assets->read(*location);
    return fo4::lod::LodInput{path, static_cast<std::uint64_t>(bytes.size()), digest_bytes(bytes)};
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

// Constraint: a data folder with no loose mesh, material or texture folder has no per-tile input to collect.
bool has_loose_object_folders(const std::filesystem::path& data_dir) {
  std::error_code status;
  for (const auto* folder : {"Meshes", "Materials", "Textures"}) {
    if (std::filesystem::is_directory(data_dir / folder, status)) return true;
  }
  return false;
}

}  // namespace

namespace radicle_lod_detail {

void release_payload(uint8_t* bytes) { std::free(bytes); }

std::vector<std::uint8_t> to_payload(std::string_view text) {
  return std::vector<std::uint8_t>(text.begin(), text.end());
}

LodInputList tile_inputs(const radicle_lod& lod, const fo4::lod::LodWorld& world) {
  auto inputs = lod.plugin_inputs;
  inputs.insert(inputs.end(), lod.archive_inputs.begin(), lod.archive_inputs.end());
  if (auto settings = settings_input(lod, world)) inputs.push_back(std::move(*settings));
  return inputs;
}

// Invariant: an object tile and an atlas map carry the options input after the shared files; terrain never does.
LodInputList object_inputs_of(const LodInputList& shared, const fo4::lod::ObjectLodOptions& options) {
  auto list = shared;
  list.push_back(fo4::lod::object_options_input(options));
  return list;
}

// Invariant: a tile's own loose files are collected without terrain culling, so plan, generate and verify agree.
LodInputsByTile loose_inputs_by_tile(const radicle_lod& lod, const fo4::lod::LodWorld& world,
                                     std::int32_t level_min, std::int32_t level_max,
                                     fo4::lod::ObjectLooseMeshCache& meshes) {
  LodInputsByTile extras;
  if (lod.data_dir.empty() || !has_loose_object_folders(lod.data_dir)) return extras;
  // Invariant: a partial scope bakes no object tile, so nothing collects a per-tile loose input for it.
  if (fo4::lod::lod_level_scope_is_partial(world.settings, level_min, level_max)) return extras;
  const auto no_land = std::make_shared<const fo4::lod::LandGrids>();
  fo4::lod::for_each_object_level(world.settings, [&](std::int32_t level) {
    // Constraint: only a level in scope can bake, so a level outside it collects no input.
    if (level < level_min || level > level_max) return;
    const auto candidates = fo4::lod::collect_object_lod_candidates(*lod.environment, world.key, level, no_land);
    fo4::lod::collect_object_loose_inputs(*lod.assets, world.settings, world.name, level, candidates, extras, meshes);
  });
  return extras;
}

// Invariant: one tile's input list is the shared files plus that tile's own loose files, never another tile's.
LodInputList tile_input_list(const LodInputList& shared, const LodInputsByTile& extras, const std::string& key) {
  const auto found = extras.find(key);
  if (found == extras.end() || found->second.empty()) return shared;
  auto list = shared;
  list.insert(list.end(), found->second.begin(), found->second.end());
  return list;
}

// Invariant: verification also covers the files already on disk, so a stray tile never goes unreported.
std::vector<fo4::lod::LodTile> archive_tiles(const radicle_lod& lod, const std::string& world,
                                             std::map<std::string, std::uintmax_t>& sizes) {
  std::vector<fo4::lod::LodTile> tiles;
  const auto root = std::string{"Meshes\\Terrain\\"} + world + "\\";
  for (const auto* extension : {".btr", ".bto"}) {
    for (const auto& path : lod.assets->list(root, extension, false)) {
      try {
        auto tile = fo4::lod::parse_lod_tile_path(path.path);
        if (!tile.has_value()) continue;
        // Constraint: a listing key is lower-cased, so the size must come from the listing, not a rebuilt path.
        auto& size = sizes[fo4::lod::lod_ledger_key(*tile)];
        size = std::max(size, static_cast<std::uintmax_t>(path.size));
        tiles.push_back(std::move(*tile));
      } catch (const std::invalid_argument&) {
        continue;
      }
    }
  }
  return tiles;
}

}  // namespace radicle_lod_detail

radicle_status radicle_lod_open(const char* plugin_paths, const char* data_dir, const char* archive_paths,
                                radicle_lod** out_lod) {
  clear_error();
  if (out_lod == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out session is required");
  out_lod[0] = nullptr;
  if (plugin_paths == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin paths are required");
  return guard_exceptions("lod open failed", [&]() -> radicle_status {
    const auto plugins = split_paths(plugin_paths);
    if (plugins.empty()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "at least one plugin path is required");
    const std::vector<std::filesystem::path> roots{
        data_dir == nullptr || *data_dir == '\0' ? std::filesystem::path{} : utf8_path(data_dir)};
    const auto archives = archive_paths == nullptr ? std::vector<std::filesystem::path>{} : split_paths(archive_paths);
    auto session = std::make_unique<radicle_lod>();
    session->data_dir = roots.front();
    session->environment = std::make_unique<fo4::env::Environment>(fo4::env::Environment::load(plugins));
    session->assets =
        std::make_unique<fo4::archive::AssetResolver>(fo4::archive::AssetResolver::open_roots(roots, archives));
    session->plugin_inputs.reserve(plugins.size());
    for (const auto& plugin : plugins) {
      if (auto input = input_for_file(plugin, true)) session->plugin_inputs.push_back(std::move(*input));
    }
    session->archive_inputs.reserve(archives.size());
    for (const auto& archive : archives) {
      if (auto input = input_for_file(archive, false)) session->archive_inputs.push_back(std::move(*input));
    }
    out_lod[0] = session.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_lod_destroy(radicle_lod* lod) { delete lod; }

namespace {

fo4::lod::ObjectLodOptions options_from_c(const radicle_lod_options& options) {
  fo4::lod::ObjectLodOptions out;
  out.atlas_width = options.atlas_width;
  out.atlas_height = options.atlas_height;
  out.max_texture_size = options.max_texture_size;
  const auto format = [](std::int32_t value) {
    return static_cast<fo4::lod::ObjectAtlasFormat>(value >= 0 && value <= 7 ? value : 255);
  };
  out.diffuse_format = format(options.diffuse_format);
  out.normal_format = format(options.normal_format);
  out.specular_format = format(options.specular_format);
  out.default_alpha_threshold = options.default_alpha_threshold;
  out.use_source_alpha_threshold = options.use_source_alpha_threshold != 0;
  out.no_tangents = options.no_tangents != 0;
  out.no_vertex_colors = options.no_vertex_colors != 0;
  out.use_backlight_power = options.use_backlight_power != 0;
  out.uv_range = options.uv_range;
  out.brightness = options.brightness;
  return out;
}

radicle_lod_options options_to_c(const fo4::lod::ObjectLodOptions& options) {
  radicle_lod_options out{};
  out.atlas_width = options.atlas_width;
  out.atlas_height = options.atlas_height;
  out.max_texture_size = options.max_texture_size;
  out.diffuse_format = static_cast<std::int32_t>(options.diffuse_format);
  out.normal_format = static_cast<std::int32_t>(options.normal_format);
  out.specular_format = static_cast<std::int32_t>(options.specular_format);
  out.default_alpha_threshold = options.default_alpha_threshold;
  out.use_source_alpha_threshold = options.use_source_alpha_threshold ? 1 : 0;
  out.no_tangents = options.no_tangents ? 1 : 0;
  out.no_vertex_colors = options.no_vertex_colors ? 1 : 0;
  out.use_backlight_power = options.use_backlight_power ? 1 : 0;
  out.uv_range = options.uv_range;
  out.brightness = options.brightness;
  return out;
}

}  // namespace

radicle_status radicle_lod_options_defaults(radicle_lod_options* out_options) {
  clear_error();
  if (out_options == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out options are required");
  return guard_exceptions("lod options defaults failed", [&]() -> radicle_status {
    out_options[0] = options_to_c(fo4::lod::ObjectLodOptions{});
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_lod_set_options(radicle_lod* lod, const radicle_lod_options* options) {
  clear_error();
  if (lod == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "lod session is required");
  if (options == nullptr) {
    lod->options = fo4::lod::ObjectLodOptions{};
    return RADICLE_STATUS_OK;
  }
  return guard_exceptions("lod set options failed", [&]() -> radicle_status {
    const auto parsed = options_from_c(*options);
    const auto refusal = fo4::lod::validate_object_options(parsed);
    if (!refusal.empty()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, refusal.c_str());
    lod->options = parsed;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_lod_worlds_json(const radicle_lod* lod, uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  if (out_bytes == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out bytes and size are required");
  }
  out_bytes[0] = nullptr;
  out_size[0] = 0;
  if (lod == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "lod session is required");
  return guard_exceptions("lod worlds failed", [&]() -> radicle_status {
    const auto worlds = fo4::lod::list_lod_worlds(*lod->environment, *lod->assets);
    std::string json{"["};
    for (std::size_t index = 0; index < worlds.size(); ++index) {
      const auto& world = worlds[index];
      if (index != 0) json.push_back(',');
      json += "{\"name\":" + json_quote(world.name);
      json += ",\"southwestX\":" + std::to_string(world.settings.southwest_x);
      json += ",\"southwestY\":" + std::to_string(world.settings.southwest_y);
      json += ",\"stride\":" + std::to_string(world.settings.stride);
      json += ",\"levelMin\":" + std::to_string(world.settings.level_min);
      json += ",\"levelMax\":" + std::to_string(world.settings.level_max);
      json += "}";
    }
    json += "]";
    return copy_out(to_payload(json), out_bytes, out_size, k_payload_messages);
  });
}

radicle_status radicle_lod_plan_json(const radicle_lod* lod, const char* ledger_text, uint8_t** out_plan,
                                     size_t* out_plan_size, uint8_t** out_ledger, size_t* out_ledger_size,
                                     uint8_t** out_commit, size_t* out_commit_size) {
  clear_error();
  if (out_plan == nullptr || out_plan_size == nullptr || out_ledger == nullptr || out_ledger_size == nullptr ||
      out_commit == nullptr || out_commit_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plan, ledger and commit outputs are required");
  }
  out_plan[0] = nullptr;
  out_plan_size[0] = 0;
  out_ledger[0] = nullptr;
  out_ledger_size[0] = 0;
  out_commit[0] = nullptr;
  out_commit_size[0] = 0;
  if (lod == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "lod session is required");
  return guard_exceptions("lod plan failed", [&]() -> radicle_status {
    const auto ledger =
        fo4::lod::parse_lod_ledger(ledger_text == nullptr ? std::string_view{} : std::string_view{ledger_text});
    std::string json{"["};
    bool first = true;
    fo4::lod::LodLedger commit_ledger;
    // Constraint: plan only needs tile origins, so an empty LAND set keeps each level from decoding the world's LAND.
    const auto no_land = std::make_shared<const fo4::lod::LandGrids>();
    fo4::lod::ObjectLooseMeshCache loose_meshes;
    for (const auto& world : fo4::lod::list_lod_worlds(*lod->environment, *lod->assets)) {
      // Constraint: plan object tiles too and collect land as presence-only so generate and plan match.
      const auto terrain =
          fo4::lod::collect_world_terrain(*lod->environment, world.key, fo4::lod::LandDetail::presence);
      auto tiles = terrain_tiles(world, terrain);
      for_each_object_level(world.settings, [&](std::int32_t level) {
        const auto candidates = fo4::lod::collect_object_lod_candidates(*lod->environment, world.key, level, no_land);
        auto origins = object_tiles(world, level, candidates);
        tiles.insert(tiles.end(), origins.begin(), origins.end());
      });
      const auto shared = tile_inputs(*lod, world);
      const auto extras = loose_inputs_by_tile(*lod, world, fo4::lod::k_lod_level_min, fo4::lod::k_lod_level_max,
                                               loose_meshes);
      std::vector<std::vector<fo4::lod::LodInput>> inputs;
      inputs.reserve(tiles.size());
      const auto object_shared = object_inputs_of(shared, lod->options);
      for (const auto& tile : tiles) {
        const auto& base = tile.kind == fo4::lod::LodTileKind::object ? object_shared : shared;
        inputs.push_back(tile_input_list(base, extras, fo4::lod::lod_ledger_key(tile)));
      }
      const auto plans = fo4::lod::plan_lod_rebakes(tiles, inputs, ledger);
      for (const auto& plan : plans) {
        if (plan.rebuild) fo4::lod::commit_lod_rebake(commit_ledger, plan);
        if (!first) json.push_back(',');
        first = false;
        json += "{\"world\":" + json_quote(plan.tile.worldspace);
        json += ",\"kind\":";
        json += json_quote(fo4::lod::lod_tile_kind_name(plan.tile.kind));
        json += ",\"level\":" + std::to_string(plan.tile.level);
        json += ",\"x\":" + std::to_string(plan.tile.x);
        json += ",\"y\":" + std::to_string(plan.tile.y);
        json += ",\"inputs\":" + std::to_string(plan.inputs);
        json += ",\"rebuild\":";
        json += plan.rebuild ? "true" : "false";
        json += "}";
      }
    }
    json += "]";
    const auto plan_payload = to_payload(json);
    const auto ledger_payload = to_payload(fo4::lod::format_lod_ledger(ledger));
    const auto commit_payload = to_payload(fo4::lod::format_lod_ledger(commit_ledger));
    const auto status = copy_out(plan_payload, out_plan, out_plan_size, k_payload_messages);
    if (status != RADICLE_STATUS_OK) return status;
    const auto ledger_status = copy_out(ledger_payload, out_ledger, out_ledger_size, k_payload_messages);
    if (ledger_status != RADICLE_STATUS_OK) {
      release_payload(out_plan[0]);
      out_plan[0] = nullptr;
      out_plan_size[0] = 0;
      return ledger_status;
    }
    const auto commit_status = copy_out(commit_payload, out_commit, out_commit_size, k_payload_messages);
    if (commit_status != RADICLE_STATUS_OK) {
      release_payload(out_plan[0]);
      out_plan[0] = nullptr;
      out_plan_size[0] = 0;
      release_payload(out_ledger[0]);
      out_ledger[0] = nullptr;
      out_ledger_size[0] = 0;
    }
    return commit_status;
  });
}

radicle_status radicle_lod_commit_json(const char* ledger_text, const char* commit_text, uint8_t** out_ledger,
                                       size_t* out_ledger_size) {
  clear_error();
  if (out_ledger == nullptr || out_ledger_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out ledger and size are required");
  }
  out_ledger[0] = nullptr;
  out_ledger_size[0] = 0;
  return guard_exceptions("lod commit failed", [&]() -> radicle_status {
    auto ledger =
        fo4::lod::parse_lod_ledger(ledger_text == nullptr ? std::string_view{} : std::string_view{ledger_text});
    const auto commits =
        fo4::lod::parse_lod_ledger(commit_text == nullptr ? std::string_view{} : std::string_view{commit_text});
    for (const auto& [key, value] : commits.hashes) ledger.hashes[key] = value;
    return copy_out(to_payload(fo4::lod::format_lod_ledger(ledger)), out_ledger, out_ledger_size, k_payload_messages);
  });
}

radicle_status radicle_lod_preview_nif(const radicle_lod* lod, const char* world, int32_t level, int32_t x, int32_t y,
                                       uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  if (out_bytes == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out bytes and size are required");
  }
  out_bytes[0] = nullptr;
  out_size[0] = 0;
  if (lod == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "lod session is required");
  if (world == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "world name is required");
  return guard_exceptions("lod preview failed", [&]() -> radicle_status {
    for (const auto& candidate : fo4::lod::list_lod_worlds(*lod->environment, *lod->assets)) {
      if (!fo4::text::equals_folded(candidate.name, world)) continue;
      const auto bytes = fo4::lod::preview_terrain_tile(*lod->environment, candidate, level, x, y);
      const std::vector<std::uint8_t> payload(reinterpret_cast<const std::uint8_t*>(bytes.data()),
                                              reinterpret_cast<const std::uint8_t*>(bytes.data()) + bytes.size());
      return copy_out(payload, out_bytes, out_size, k_payload_messages);
    }
    return fail(RADICLE_STATUS_NOT_FOUND, "LOD settings for that world are not loaded");
  });
}

radicle_status radicle_lod_preview_object_nif(const radicle_lod* lod, const char* world, int32_t level, int32_t x,
                                              int32_t y, uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  if (out_bytes == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out bytes and size are required");
  }
  out_bytes[0] = nullptr;
  out_size[0] = 0;
  if (lod == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "lod session is required");
  if (world == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "world name is required");
  return guard_exceptions("lod object preview failed", [&]() -> radicle_status {
    for (const auto& candidate : fo4::lod::list_lod_worlds(*lod->environment, *lod->assets)) {
      if (!fo4::text::equals_folded(candidate.name, world)) continue;
      const auto built =
          fo4::lod::preview_object_tile(*lod->environment, *lod->assets, candidate, level, x, y, lod->options);
      // Constraint: an absent tile is a miss, so the panel can say why instead of previewing empty geometry.
      if (!built.has_value()) {
        return fail(RADICLE_STATUS_NOT_FOUND, "the object tile holds no shape at that level and cell");
      }
      const std::vector<std::uint8_t> payload(reinterpret_cast<const std::uint8_t*>(built->data()),
                                              reinterpret_cast<const std::uint8_t*>(built->data()) + built->size());
      return copy_out(payload, out_bytes, out_size, k_payload_messages);
    }
    return fail(RADICLE_STATUS_NOT_FOUND, "LOD settings for that world are not loaded");
  });
}

radicle_status radicle_lod_candidates_json(const radicle_lod* lod, const char* world, int32_t level,
                                           uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  if (out_bytes == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out bytes and size are required");
  }
  out_bytes[0] = nullptr;
  out_size[0] = 0;
  if (lod == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "lod session is required");
  if (world == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "world name is required");
  return guard_exceptions("lod candidates failed", [&]() -> radicle_status {
    for (const auto& candidate : fo4::lod::list_lod_worlds(*lod->environment, *lod->assets)) {
      if (!fo4::text::equals_folded(candidate.name, world)) continue;
      // Constraint: the candidate listing never culls, so an empty LAND set skips decoding the world's LAND.
      const auto collection = fo4::lod::collect_object_lod_candidates(
          *lod->environment, candidate.key, level, std::make_shared<const fo4::lod::LandGrids>());
      std::string json{"{\"world\":" + json_quote(candidate.name)};
      json += ",\"level\":" + std::to_string(level);
      json += ",\"tiles\":" +
              std::to_string(fo4::lod::object_tile_origins(candidate.settings, level, collection).size());
      json += ",\"counts\":{\"referencesSeen\":" + std::to_string(collection.counts.references_seen);
      json += ",\"included\":" + std::to_string(collection.counts.included);
      json += ",\"skipped\":{";
      for (std::size_t index = 0; index < collection.counts.skipped.size(); ++index) {
        if (index != 0) json.push_back(',');
        const auto reason = static_cast<fo4::lod::LodCandidateSkip>(index);
        json += json_quote(fo4::lod::lod_candidate_skip_name(reason));
        json += ':' + std::to_string(collection.counts.skipped[index]);
      }
      json += "}},\"candidates\":[";
      for (std::size_t index = 0; index < collection.candidates.size(); ++index) {
        const auto& entry = collection.candidates[index];
        if (index != 0) json.push_back(',');
        json += "{\"reference\":" + json_form_key(entry.reference);
        json += ",\"base\":" + json_form_key(entry.base);
        json += ",\"position\":[" + json_numbers(entry.position) + "]";
        json += ",\"rotation\":[" + json_numbers(entry.rotation) + "]";
        json += ",\"scale\":" + json_number(entry.scale);
        json += ",\"mesh\":" + json_quote(entry.mesh);
        json += ",\"cellX\":" + std::to_string(entry.cell_x);
        json += ",\"cellY\":" + std::to_string(entry.cell_y);
        json += ",\"class\":" + json_quote(fo4::lod::lod_candidate_class_name(entry.class_tag));
        json += '}';
      }
      json += "]}";
      return copy_out(to_payload(json), out_bytes, out_size, k_payload_messages);
    }
    return fail(RADICLE_STATUS_NOT_FOUND, "LOD settings for that world are not loaded");
  });
}

radicle_status radicle_lod_generate_world_json(const radicle_lod* lod, const char* world, const char* ledger_text,
                                               int32_t apply, uint8_t** out_report, size_t* out_report_size,
                                               uint8_t** out_ledger, size_t* out_ledger_size) {
  if (world == nullptr || *world == '\0') {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "world name is required");
  }
  return radicle_lod_detail::generate_report(
      {lod, world, ledger_text, apply, nullptr, {out_report, out_report_size, out_ledger, out_ledger_size}});
}

radicle_status radicle_lod_generate_scoped_json(const radicle_lod* lod, const char* ledger_text, int32_t apply,
                                                const char* world, const radicle_lod_scope* scope,
                                                uint8_t** out_report, size_t* out_report_size, uint8_t** out_ledger,
                                                size_t* out_ledger_size) {
  if (world != nullptr && *world == '\0') {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "world name is required");
  }
  return radicle_lod_detail::generate_report(
      {lod, world, ledger_text, apply, scope, {out_report, out_report_size, out_ledger, out_ledger_size}});
}
