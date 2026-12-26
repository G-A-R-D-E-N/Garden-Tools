#include "c_api_lod_internal.hpp"

#include "fo4/lod/object_atlas_verify.hpp"
#include "fo4/lod/object_candidates.hpp"
#include "fo4/lod/object_generate.hpp"
#include "fo4/lod/terrain_generate.hpp"
#include "fo4/lod/terrain_heightfield.hpp"
#include "fo4/lod/terrain_texture.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <atomic>
#include <exception>
#include <set>
#include <span>
#include <system_error>
#include <utility>

namespace {

using namespace radicle_c_detail;
using namespace radicle_lod_detail;
using namespace fo4::lod;

// Constraint: the cancel flag is written by the caller's thread, so it is read atomically, not through a plain load.
bool scope_cancelled(const radicle_lod_scope* scope) noexcept {
  if (scope == nullptr || scope->cancel == nullptr) return false;
  return std::atomic_ref<std::int32_t>(*scope->cancel).load(std::memory_order_relaxed) != 0;
}

struct DerivedSettingsResult {
  std::string rows;
  std::size_t written{0};
  std::map<std::string, std::shared_ptr<const fo4::lod::WorldTerrain>> terrain_by_world;
};

struct GenerateSummary {
  const fo4::lod::LodGenerateTotals* totals{nullptr};
  std::size_t unreadable{0};
  const DerivedSettingsResult* derived{nullptr};
  const radicle_lod_scope* scope{nullptr};
  std::int32_t level_min{fo4::lod::k_lod_level_min};
  std::int32_t level_max{fo4::lod::k_lod_level_max};
};

radicle_status resolve_level_scope(const radicle_lod_scope* scope, std::int32_t& level_min, std::int32_t& level_max) {
  level_min = fo4::lod::k_lod_level_min;
  level_max = fo4::lod::k_lod_level_max;
  if (scope == nullptr) return RADICLE_STATUS_OK;
  const auto bad_bound = [](std::int32_t level) {
    return level != 0 && (level < fo4::lod::k_lod_level_min || level > fo4::lod::k_lod_level_max);
  };
  // Constraint: an out-of-range bound or an inverted range is a caller error, so it is refused, not clamped.
  if (bad_bound(scope->level_min) || bad_bound(scope->level_max)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a level bound must be 0 or 4 to 32");
  }
  if (scope->level_min > 0) level_min = scope->level_min;
  if (scope->level_max > 0) level_max = scope->level_max;
  if (level_min > level_max) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the level minimum is above the level maximum");
  }
  return RADICLE_STATUS_OK;
}

void derive_missing_lod_settings(const radicle_lod& lod, const char* world, std::vector<fo4::lod::LodWorld>& worlds,
                                 DerivedSettingsResult& out) {
  for (const auto& candidate : fo4::lod::list_lod_worlds_without_settings(*lod.environment, *lod.assets)) {
    // Constraint: a scoped run leaves every other world's settings alone, because its cells were never read.
    if (world != nullptr && !fo4::text::equals_folded(candidate.name, world)) continue;
    auto terrain = fo4::lod::collect_world_terrain(*lod.environment, candidate.key);
    if (terrain.land.grids.empty()) continue;
    std::int32_t minimum_x = 0;
    std::int32_t minimum_y = 0;
    std::int32_t maximum_x = 0;
    std::int32_t maximum_y = 0;
    bool first = true;
    for (const auto& grid : terrain.land.grids) {
      const auto cell_x = grid.first.first;
      const auto cell_y = grid.first.second;
      minimum_x = first ? cell_x : std::min(minimum_x, cell_x);
      minimum_y = first ? cell_y : std::min(minimum_y, cell_y);
      maximum_x = first ? cell_x : std::max(maximum_x, cell_x);
      maximum_y = first ? cell_y : std::max(maximum_y, cell_y);
      first = false;
    }
    const auto derived = fo4::lod::derive_lod_settings(minimum_x, minimum_y, maximum_x, maximum_y);
    std::string error;
    std::string state{"failed"};
    std::size_t bytes = 0;
    if (!derived.has_value()) {
      error = "the world's cell bounds are not a grid this generator can use";
    } else {
      try {
        const auto payload = fo4::lod::serialize_lod_settings(*derived);
        const auto target = lod.data_dir / "LODSettings" / (candidate.name + ".lod");
        if (fo4::lod::write_payload_at(target, payload, bytes, error)) state = "written";
      } catch (const std::exception& failure) {
        error = failure.what();
      }
    }
    if (!out.rows.empty()) out.rows.push_back(',');
    out.rows += "{\"world\":" + json_quote(candidate.name);
    if (derived.has_value()) {
      out.rows += ",\"southwestX\":" + std::to_string(derived->southwest_x);
      out.rows += ",\"southwestY\":" + std::to_string(derived->southwest_y);
      out.rows += ",\"stride\":" + std::to_string(derived->stride);
      out.rows += ",\"levelMin\":" + std::to_string(derived->level_min);
      out.rows += ",\"levelMax\":" + std::to_string(derived->level_max);
    }
    out.rows += ",\"status\":" + json_quote(state);
    out.rows += ",\"bytes\":" + std::to_string(bytes);
    if (!error.empty()) out.rows += ",\"error\":" + json_quote(error);
    out.rows += '}';
    if (state != "written") continue;
    ++out.written;
    // Invariant: the derived grid must bake in this same run, so the user never gets a file and no tiles.
    worlds.push_back(fo4::lod::LodWorld{candidate.key, candidate.name, *derived});
    out.terrain_by_world.emplace(candidate.name, std::make_shared<const fo4::lod::WorldTerrain>(std::move(terrain)));
  }
}

std::string format_generate_report_json(bool apply, const char* world, const std::vector<fo4::lod::LodWorld>& worlds,
                                        const GenerateSummary& summary) {
  const auto& totals = *summary.totals;
  const auto& derived = *summary.derived;
  std::string json{"{\"apply\":"};
  json += apply ? "true" : "false";
  // Invariant: a scoped report must name the world it baked, so a partial bake is never read as the whole folder.
  if (world != nullptr) json += ",\"world\":" + json_quote(worlds.front().name);
  append_count(json, "written", totals.written);
  append_count(json, "wouldWrite", totals.would_write);
  append_path_list(json, "wouldOverwrite", totals.would_overwrite);
  append_path_list(json, "wouldDelete", totals.would_delete);
  append_path_list(json, "wouldOverwriteAtlases", totals.would_overwrite_atlases);
  append_count(json, "unsupportedCandidates", totals.unsupported);
  append_count(json, "empty", totals.empty);
  // Invariant: a partial level scope bakes no object tile, so the report names why instead of a zero count.
  if (!totals.objects_skipped.empty()) json += ",\"objectsSkipped\":" + json_quote(totals.objects_skipped);
  append_count(json, "texturesWritten", totals.textures_written);
  append_count(json, "texturesSkipped", totals.textures_skipped);
  append_count(json, "terrainTexturesWritten", totals.terrain_textures_written);
  append_count(json, "terrainTexturesSkipped", totals.terrain_textures_skipped);
  append_count(json, "terrainTexturesEmpty", totals.terrain_textures_empty);
  // Invariant: lost inputs are counted, so a run that wrote tiles with holes never reads as a clean run.
  append_count(json, "objectMissingMeshes", totals.object_missing_meshes);
  append_count(json, "objectDroppedTriangles", totals.object_dropped_triangles);
  append_count(json, "atlasEntries", totals.atlas_entries);
  append_count(json, "atlasMissingTextures", totals.atlas_missing_textures);
  append_count(json, "atlasClampedShapes", totals.atlas_clamped_shapes);
  append_count(json, "failed", totals.failed);
  append_count(json, "unreadableWorlds", summary.unreadable);
  // Invariant: a written lodsettings carries its own count and rows, so a world that gained a grid is never silent.
  append_count(json, "lodSettingsWritten", derived.written);
  if (!derived.rows.empty()) json += ",\"lodSettings\":[" + derived.rows + "]";
  // Invariant: a cancelled run says so, and only when a stage saw the flag, so a late set still reads finished.
  if (totals.cancelled) json += ",\"cancelled\":true";
  // Invariant: a scoped report echoes its level range, so a partial bake is never mistaken for every level.
  if (summary.scope != nullptr) {
    json += ",\"scope\":{\"levelMin\":" + std::to_string(summary.level_min);
    json += ",\"levelMax\":" + std::to_string(summary.level_max) + '}';
  }
  // Constraint: a reason nobody dropped for is omitted, so the breakdown only lists counts that happened.
  std::string drops;
  for (std::size_t reason = 0; reason < totals.object_drops.size(); ++reason) {
    if (totals.object_drops.at(reason) == 0) continue;
    if (!drops.empty()) drops.push_back(',');
    drops += json_quote(fo4::lod::lod_candidate_skip_name(static_cast<fo4::lod::LodCandidateSkip>(reason)));
    drops += ':' + std::to_string(totals.object_drops.at(reason));
  }
  if (!drops.empty()) json += ",\"objectDrops\":{" + drops + '}';
  if (!totals.terrain_loss.empty()) json += ",\"terrainLoss\":{" + totals.terrain_loss + '}';
  json += ",\"tiles\":[" + totals.tiles + "]";
  json += ",\"textures\":[" + totals.textures + "]}";
  return json;
}

struct GenerateRunParams {
  int32_t apply{0};
  const radicle_lod_scope* scope{nullptr};
  std::int32_t level_min{fo4::lod::k_lod_level_min};
  std::int32_t level_max{fo4::lod::k_lod_level_max};
};

radicle_status validate_generate_args(const radicle_lod* lod, int32_t apply, const GenerateOutputs& out) {
  if (out.report == nullptr || out.report_size == nullptr || out.ledger == nullptr || out.ledger_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "report and ledger outputs are required");
  }
  out.report[0] = nullptr;
  out.report_size[0] = 0;
  out.ledger[0] = nullptr;
  out.ledger_size[0] = 0;
  if (lod == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "lod session is required");
  // Constraint: only a write needs a data folder; a dry run reports the plan without one.
  if (apply != 0 && lod->data_dir.empty()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a data folder is required to write LOD tiles");
  }
  return RADICLE_STATUS_OK;
}

void generate_world_stages(const radicle_lod& lod, const std::vector<fo4::lod::LodWorld>& worlds,
                           const GenerateRunParams& run, const DerivedSettingsResult& derived,
                           fo4::lod::LodLedger& merged, fo4::lod::LodGenerateTotals& totals) {
  fo4::lod::LodGenerateProgress progress;
  if (run.scope != nullptr) {
    progress.report = run.scope->progress;
    progress.user = run.scope->user;
    progress.cancel = run.scope->cancel;
  }
  // Invariant: one call parses each loose mesh once, not once per level and world.
  fo4::lod::ObjectLooseMeshCache loose_meshes;
  for (const auto& candidate : worlds) {
    // Invariant: a cancel stops the world loop, so a later world is never opened for a run that already stopped.
    if (scope_cancelled(run.scope)) {
      totals.cancelled = true;
      break;
    }
    const auto collected = derived.terrain_by_world.find(candidate.name);
    const auto terrain = collected != derived.terrain_by_world.end()
                             ? collected->second
                             : std::make_shared<const fo4::lod::WorldTerrain>(
                                   fo4::lod::collect_world_terrain(*lod.environment, candidate.key));
    const auto shared = tile_inputs(lod, candidate);
    const auto extras = loose_inputs_by_tile(lod, candidate, run.level_min, run.level_max, loose_meshes);
    fo4::lod::LodGenerateWorld context{*lod.environment, *lod.assets, lod.data_dir,
                                       candidate,        shared,      run.apply != 0, &extras};
    context.object_options = lod.options;
    context.level_min = run.level_min;
    context.level_max = run.level_max;
    context.progress = run.scope == nullptr ? nullptr : &progress;
    context.stage_lock_held = run.apply != 0;
    fo4::lod::generate_terrain_stage(context, *terrain, merged, totals);
    fo4::lod::generate_object_stage(context, terrain, merged, totals);
  }
}

radicle_status copy_generate_outputs(const std::string& report_json, const fo4::lod::LodLedger& merged,
                                     const GenerateOutputs& out) {
  const auto report_payload = to_payload(report_json);
  const auto ledger_payload = to_payload(fo4::lod::format_lod_ledger(merged));
  const auto status = copy_out(report_payload, out.report, out.report_size, k_payload_messages);
  if (status != RADICLE_STATUS_OK) return status;
  const auto ledger_status = copy_out(ledger_payload, out.ledger, out.ledger_size, k_payload_messages);
  if (ledger_status != RADICLE_STATUS_OK) {
    release_payload(out.report[0]);
    out.report[0] = nullptr;
    out.report_size[0] = 0;
  }
  return ledger_status;
}

radicle_status generate_report_impl(const GenerateReportRequest& request) {
  const auto* lod = request.lod;
  const auto* world = request.world;
  const auto* ledger_text = request.ledger_text;
  const auto apply = request.apply;
  const auto* scope = request.scope;
  const auto& out = request.out;
  clear_error();
  if (const auto valid = validate_generate_args(lod, apply, out); valid != RADICLE_STATUS_OK) return valid;
  return guard_exceptions("lod generate failed", [&]() -> radicle_status {
    auto merged =
        fo4::lod::parse_lod_ledger(ledger_text == nullptr ? std::string_view{} : std::string_view{ledger_text});
    fo4::lod::LodGenerateTotals totals;
    std::size_t unreadable = 0;
    auto worlds = fo4::lod::list_lod_worlds(*lod->environment, *lod->assets, &unreadable);
    // Invariant: a scoped run bakes one world, so every other world's tiles are left as they are.
    if (world != nullptr) {
      std::erase_if(worlds, [&](const fo4::lod::LodWorld& listed) {
        return !fo4::text::equals_folded(listed.name, world);
      });
    }
    GenerateRunParams run{apply, scope, fo4::lod::k_lod_level_min, fo4::lod::k_lod_level_max};
    const auto scope_status = resolve_level_scope(scope, run.level_min, run.level_max);
    if (scope_status != RADICLE_STATUS_OK) return scope_status;
    // Invariant: acquire the non-blocking stage lock before deriving LODSettings or writing any output so a busy apply
    // fails fast with zero disk writes.
    fo4::lod::ScopedObjectStageLock apply_lock{lod->data_dir, {}, apply != 0};
    // Invariant: an applied run must write the lodsettings a landed mod world has no file for, or it is never baked.
    DerivedSettingsResult derived;
    // Invariant: a cancelled run derives no settings, because that world's cells were never read.
    const bool derive_settings = apply != 0 && !scope_cancelled(scope);
    if (apply != 0 && !derive_settings) totals.cancelled = true;
    if (derive_settings) derive_missing_lod_settings(*lod, world, worlds, derived);
    generate_world_stages(*lod, worlds, run, derived, merged, totals);
    if (world != nullptr && worlds.empty()) {
      return fail(RADICLE_STATUS_NOT_FOUND, "no LOD settings for that worldspace");
    }
    const GenerateSummary summary{&totals, unreadable, &derived, scope, run.level_min, run.level_max};
    return copy_generate_outputs(format_generate_report_json(apply != 0, world, worlds, summary), merged, out);
  });
}

struct VerifyWorldData {
  std::map<std::string, fo4::lod::LodTile> tiles;
  std::map<std::string, bool> archived;
  std::map<std::string, std::uintmax_t> on_disk;
  // Invariant: inputs are recomputed the same way generate commits them, so "current" means current.
  std::map<std::string, std::vector<fo4::lod::LodInput>> inputs_by_world;
  std::map<std::string, std::vector<fo4::lod::LodInput>> world_inputs;
  std::map<std::string, std::vector<fo4::lod::LodInput>> object_world_inputs;
  std::map<std::string, std::vector<fo4::lod::LodTile>> terrain_by_world;
  std::set<std::string> object_worlds;
};

struct VerifyTileTotals {
  std::size_t missing{0};
  std::size_t partial{0};
  std::size_t ok{0};
  std::size_t stale{0};
  std::size_t unverified{0};
  std::size_t empty_tiles{0};
  std::string rows;
};

void collect_verify_world_data(const radicle_lod& lod, const std::vector<fo4::lod::LodWorld>& worlds,
                               const fo4::lod::LodLedger& ledger, VerifyWorldData& data) {
  // Constraint: verify only needs tile origins, so an empty LAND set keeps each level from decoding the world's LAND.
  const auto no_land = std::make_shared<const fo4::lod::LandGrids>();
  fo4::lod::ObjectLooseMeshCache loose_meshes;
  for (const auto& world : worlds) {
    // Invariant: verify only lists tiles from the terrain, so land is collected as presence and no height grid is kept.
    const auto terrain =
        fo4::lod::collect_world_terrain(*lod.environment, world.key, fo4::lod::LandDetail::presence);
    const auto shared = tile_inputs(lod, world);
    const auto extras =
        loose_inputs_by_tile(lod, world, fo4::lod::k_lod_level_min, fo4::lod::k_lod_level_max, loose_meshes);
    const auto object_shared = object_inputs_of(shared, lod.options);
    data.world_inputs[world.name] = shared;
    data.object_world_inputs[world.name] = object_shared;
    std::vector<fo4::lod::LodTile> listed = terrain_tiles(world, terrain);
    // Constraint: atlas rows must use the writer's land_cells rule, so verify asks only for a written DDS.
    const auto cells = fo4::lod::build_terrain_cell_index(*lod.environment, world.key);
    std::vector<fo4::lod::LodTile> with_land;
    for (const auto& tile : listed) {
      if (fo4::lod::terrain_tile_has_land(cells, *lod.environment, tile.level, tile.x, tile.y)) {
        with_land.push_back(tile);
      }
    }
    data.terrain_by_world[world.name] = std::move(with_land);
    // Invariant: written object tiles carry ledger rows, so verify must plan them to judge currency.
    for_each_object_level(world.settings, [&](std::int32_t level) {
      const auto candidates = fo4::lod::collect_object_lod_candidates(*lod.environment, world.key, level, no_land);
      auto origins = object_tiles(world, level, candidates);
      // Constraint: a world whose object tiles are all recorded empty has no atlas to judge.
      for (const auto& origin : origins) {
        const auto empty_record = ledger.hashes.find(fo4::lod::object_tile_empty_ledger_key(origin));
        const auto origin_inputs = tile_input_list(object_shared, extras, fo4::lod::lod_ledger_key(origin));
        if (empty_record == ledger.hashes.end() ||
            empty_record->second != fo4::lod::lod_tile_inputs_hash(origin, origin_inputs)) {
          data.object_worlds.insert(world.name);
          break;
        }
      }
      listed.insert(listed.end(), origins.begin(), origins.end());
    });
    const auto existing = archive_tiles(lod, world.name, data.on_disk);
    // Constraint: only a file found in the data folder or an archive counts as inArchive.
    for (const auto& tile : existing) data.archived[fo4::lod::lod_ledger_key(tile)] = true;
    listed.insert(listed.end(), existing.begin(), existing.end());
    for (auto tile : listed) {
      const auto key = fo4::lod::lod_ledger_key(tile);
      const auto& base = tile.kind == fo4::lod::LodTileKind::object ? object_shared : shared;
      data.inputs_by_world.emplace(key, tile_input_list(base, extras, key));
      data.tiles.emplace(key, std::move(tile));
    }
  }
  for (const auto& entry : ledger.hashes) {
    if (data.tiles.count(entry.first) != 0) continue;
    auto tile = fo4::lod::parse_lod_ledger_key(entry.first);
    if (tile.has_value()) data.tiles.emplace(entry.first, std::move(*tile));
  }
}

struct TileDiskCheck {
  bool check_disk{false};
  bool present{false};
  bool current{false};
  bool known_empty{false};
  bool archived{false};
  bool loose{false};
  bool has_recorded{false};
  std::uintmax_t size{0};
};

std::string classify_verify_tile(const TileDiskCheck& check, VerifyTileTotals& out, std::string& local) {
  if (!check.check_disk) {
    local = "no-data-dir";
    ++out.unverified;
    return check.current ? "ok" : (check.known_empty ? "empty" : "stale");
  }
  if (!check.present && check.known_empty) {
    ++out.empty_tiles;
    return "empty";
  }
  if (!check.present) {
    ++out.missing;
    return "missing";
  }
  if (check.size < k_min_tile_bytes) {
    ++out.partial;
    return "partial";
  }
  if (check.current) {
    ++out.ok;
    return "ok";
  }
  // Invariant: a tile only the archives carry and no ledger row names was never written here, so it is shipped.
  if (!check.has_recorded && check.archived && !check.loose) {
    ++out.ok;
    return "shipped";
  }
  ++out.stale;
  return "stale";
}

void evaluate_verify_tiles(const radicle_lod& lod, const fo4::lod::LodLedger& ledger, const VerifyWorldData& data,
                           VerifyTileTotals& out) {
  const bool check_disk = !lod.data_dir.empty();
  for (const auto& entry : data.tiles) {
    const auto& tile = entry.second;
    const auto recorded = ledger.hashes.find(entry.first);
    const auto found_inputs = data.inputs_by_world.find(entry.first);
    std::span<const fo4::lod::LodInput> inputs{};
    if (found_inputs != data.inputs_by_world.end()) inputs = found_inputs->second;
    TileDiskCheck check;
    check.check_disk = check_disk;
    check.has_recorded = recorded != ledger.hashes.end();
    check.current = check.has_recorded && recorded->second == fo4::lod::lod_tile_inputs_hash(tile, inputs);
    check.archived = data.archived.count(entry.first) != 0;
    if (check_disk) {
      std::error_code status;
      const auto listed = data.on_disk.find(entry.first);
      if (listed != data.on_disk.end()) {
        check.size = listed->second;
        check.present = true;
      } else {
        check.size = std::filesystem::file_size(fo4::lod::lod_tile_local_path(lod.data_dir, tile), status);
        check.present = !status;
      }
      // Constraint: a tile is archive-only only when no loose file of that name exists in the data folder.
      check.loose = std::filesystem::exists(fo4::lod::lod_tile_local_path(lod.data_dir, tile));
    }
    // Invariant: generate records a tile that built no shape, so its absent file is expected, not missing.
    if (tile.kind == fo4::lod::LodTileKind::object && found_inputs != data.inputs_by_world.end()) {
      const auto empty_record = ledger.hashes.find(fo4::lod::object_tile_empty_ledger_key(tile));
      check.known_empty = empty_record != ledger.hashes.end() &&
                          empty_record->second == fo4::lod::lod_tile_inputs_hash(tile, inputs);
    }
    std::string local = !check.present ? "unknown" : (check.size < k_min_tile_bytes ? "partial" : "present");
    const auto state = classify_verify_tile(check, out, local);
    if (!out.rows.empty()) out.rows.push_back(',');
    out.rows += "{\"world\":" + json_quote(tile.worldspace);
    out.rows += ",\"kind\":" + json_quote(fo4::lod::lod_tile_kind_name(tile.kind));
    out.rows += ",\"level\":" + std::to_string(tile.level);
    out.rows += ",\"x\":" + std::to_string(tile.x);
    out.rows += ",\"y\":" + std::to_string(tile.y);
    out.rows += ",\"state\":" + json_quote(state);
    out.rows += ",\"local\":" + json_quote(local);
    out.rows += ",\"ledger\":" + json_quote(check.current ? "current" : "stale");
    out.rows += ",\"bytes\":" + std::to_string(check.present ? check.size : 0);
    out.rows += ",\"inArchive\":" + std::string{check.archived ? "true" : "false"};
    out.rows += '}';
  }
}

std::string format_verify_textures_json(const fo4::lod::ObjectAtlasTextureReport& textures,
                                        const fo4::lod::TerrainAtlasTextureReport& terrain_textures) {
  std::string texture_rows;
  for (const auto& row : textures.rows) {
    if (!texture_rows.empty()) texture_rows.push_back(',');
    texture_rows += "{\"world\":" + json_quote(row.world);
    texture_rows += ",\"kind\":\"texture\",\"map\":" + json_quote(fo4::lod::object_atlas_map_name(row.map));
    texture_rows += ",\"state\":" + json_quote(fo4::lod::object_atlas_texture_state_name(row.state));
    texture_rows += ",\"ledger\":" + json_quote(row.current ? "current" : "stale");
    texture_rows += ",\"bytes\":" + std::to_string(row.bytes);
    texture_rows += '}';
  }
  for (const auto& row : terrain_textures.rows) {
    if (!texture_rows.empty()) texture_rows.push_back(',');
    texture_rows += "{\"world\":" + json_quote(row.world);
    texture_rows += ",\"kind\":\"texture\",\"map\":" + json_quote(fo4::lod::terrain_texture_map_name(row.map));
    texture_rows += ",\"level\":" + std::to_string(row.level);
    texture_rows += ",\"x\":" + std::to_string(row.x);
    texture_rows += ",\"y\":" + std::to_string(row.y);
    texture_rows += ",\"state\":" + json_quote(fo4::lod::object_atlas_texture_state_name(row.state));
    texture_rows += ",\"ledger\":" + json_quote(row.current ? "current" : "stale");
    texture_rows += ",\"bytes\":" + std::to_string(row.bytes);
    texture_rows += '}';
  }
  return texture_rows;
}

radicle_status verify_report(const radicle_lod* lod, const char* scope, const char* ledger_text, uint8_t** out_bytes,
                             size_t* out_size) {
  clear_error();
  if (out_bytes == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out bytes and size are required");
  }
  out_bytes[0] = nullptr;
  out_size[0] = 0;
  if (lod == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "lod session is required");
  return guard_exceptions("lod verify failed", [&]() -> radicle_status {
    const auto ledger =
        fo4::lod::parse_lod_ledger(ledger_text == nullptr ? std::string_view{} : std::string_view{ledger_text});
    const bool check_disk = !lod->data_dir.empty();
    auto worlds = fo4::lod::list_lod_worlds(*lod->environment, *lod->assets);
    if (scope != nullptr) {
      const auto match = std::find_if(worlds.begin(), worlds.end(), [&](const fo4::lod::LodWorld& entry) {
        return fo4::text::equals_folded(entry.name, scope);
      });
      if (match == worlds.end()) return fail(RADICLE_STATUS_NOT_FOUND, "no LOD settings for that worldspace");
      const auto keep = *match;
      worlds.assign(1, keep);
    }
    VerifyWorldData data;
    collect_verify_world_data(*lod, worlds, ledger, data);
    VerifyTileTotals tile_totals;
    evaluate_verify_tiles(*lod, ledger, data, tile_totals);
    fo4::lod::ObjectAtlasTextureReport textures;
    for (const auto& world : worlds) {
      if (data.object_worlds.count(world.name) == 0) continue;
      const auto found_world = data.object_world_inputs.find(world.name);
      std::span<const fo4::lod::LodInput> inputs{};
      if (found_world != data.object_world_inputs.end()) inputs = found_world->second;
      // Invariant: rows come from the writer's own helpers, so verify cannot disagree about where an atlas lives.
      textures.merge(
          fo4::lod::verify_object_atlas_textures(world.name, inputs, ledger.hashes, lod->data_dir, check_disk));
    }
    // Invariant: terrain atlases are judged through the writer's own path and key, so their rows must match the bake.
    fo4::lod::TerrainAtlasTextureReport terrain_textures;
    for (const auto& entry : data.terrain_by_world) {
      const auto found_world = data.world_inputs.find(entry.first);
      std::span<const fo4::lod::LodInput> inputs{};
      if (found_world != data.world_inputs.end()) inputs = found_world->second;
      const auto reported = fo4::lod::verify_terrain_atlas_textures(entry.first, inputs, entry.second, ledger.hashes,
                                                                    lod->data_dir, check_disk);
      terrain_textures.ok += reported.ok;
      terrain_textures.missing += reported.missing;
      terrain_textures.stale += reported.stale;
      terrain_textures.unverified += reported.unverified;
      terrain_textures.missing_recorded += reported.missing_recorded;
      terrain_textures.rows.insert(terrain_textures.rows.end(), reported.rows.begin(), reported.rows.end());
    }
    const auto texture_rows = format_verify_textures_json(textures, terrain_textures);
    std::string json{"{"};
    // Invariant: a scoped verify must name the world it judged, so its counts cannot read as the whole folder.
    if (scope != nullptr) json += "\"world\":" + json_quote(worlds.front().name) + ',';
    json += "\"missing\":" + std::to_string(tile_totals.missing);
    json += ",\"partial\":" + std::to_string(tile_totals.partial);
    json += ",\"ok\":" + std::to_string(tile_totals.ok);
    json += ",\"stale\":" + std::to_string(tile_totals.stale);
    json += ",\"unverified\":" + std::to_string(tile_totals.unverified);
    json += ",\"empty\":" + std::to_string(tile_totals.empty_tiles);
    json += ",\"tiles\":[" + tile_totals.rows + "]";
    json += ",\"texturesOk\":" + std::to_string(textures.ok + terrain_textures.ok);
    json += ",\"texturesMissing\":" + std::to_string(textures.missing + terrain_textures.missing);
    json += ",\"texturesMissingRecorded\":" + std::to_string(terrain_textures.missing_recorded);
    json += ",\"texturesStale\":" + std::to_string(textures.stale + terrain_textures.stale);
    json += ",\"texturesUnverified\":" + std::to_string(textures.unverified + terrain_textures.unverified);
    json += ",\"textures\":[" + texture_rows + "]";
    json += "}";
    const auto report_status = copy_out(to_payload(json), out_bytes, out_size, k_payload_messages);
    if (report_status != RADICLE_STATUS_OK) return report_status;
    // Invariant: a texture failure still returns the report, so the caller can name the offending atlas.
    if (!textures.failure.empty()) {
      return fail(textures.failure_missing ? RADICLE_STATUS_NOT_FOUND : RADICLE_STATUS_PARSE_ERROR,
                  textures.failure.c_str());
    }
    return RADICLE_STATUS_OK;
  });
}

}  // namespace

namespace radicle_lod_detail {

radicle_status generate_report(const GenerateReportRequest& request) {
  return generate_report_impl(request);
}

}  // namespace radicle_lod_detail

radicle_status radicle_lod_generate_json(const radicle_lod* lod, const char* ledger_text, int32_t apply,
                                         uint8_t** out_report, size_t* out_report_size, uint8_t** out_ledger,
                                         size_t* out_ledger_size) {
  return radicle_lod_detail::generate_report(
      {lod, nullptr, ledger_text, apply, nullptr, {out_report, out_report_size, out_ledger, out_ledger_size}});
}

radicle_status radicle_lod_verify_json(const radicle_lod* lod, const char* ledger_text, uint8_t** out_bytes,
                                       size_t* out_size) {
  return verify_report(lod, nullptr, ledger_text, out_bytes, out_size);
}

radicle_status radicle_lod_verify_world_json(const radicle_lod* lod, const char* world, const char* ledger_text,
                                             uint8_t** out_bytes, size_t* out_size) {
  if (world == nullptr || *world == '\0') {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "world name is required");
  }
  return verify_report(lod, world, ledger_text, out_bytes, out_size);
}
