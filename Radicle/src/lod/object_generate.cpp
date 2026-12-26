#include "fo4/lod/object_generate.hpp"
#include "fo4/io/path_text.hpp"
#include <fo4/text/encoding.hpp>

#include "fo4/lod/object_atlas.hpp"
#include "fo4/lod/object_candidates.hpp"
#include "fo4/lod/object_tile.hpp"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <map>
#include <memory>
#include <new>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace fo4::lod {

namespace {

struct ObjectLevel {
  std::int32_t level{0};
  LodCandidateCollection candidates;
  std::vector<LodTile> origins;
};

// Invariant: the write loop reads only these of a built tile, so pass one frees the geometry once the atlas plan has it.
struct ObjectTileFacts {
  bool shapeless{false};
  std::size_t missing_meshes{0};
};

struct StagedTileWrite {
  LodTilePlan plan;
  std::filesystem::path staged_path;
  std::filesystem::path target_path;
  std::size_t bytes{0};
};

struct PendingEmptyTile {
  LodTilePlan plan;
  bool record_empty{false};
};

struct StagedAtlasWrite {
  ObjectAtlasMap map{ObjectAtlasMap::diffuse};
  std::string key;
  std::uint64_t hash{0};
  std::filesystem::path staged_path;
  std::filesystem::path target_path;
  std::size_t bytes{0};
  bool staged{false};
  std::string state_name;
  std::string error;
};

struct ObjectStageState {
  explicit ObjectStageState(const ObjectLodOptions& options) : atlas_plan(options) {}

  std::vector<LodInput> shared;
  std::vector<ObjectLevel> object_levels;
  std::vector<LodTilePlan> object_plans;
  bool object_work{false};
  bool atlas_expected{false};
  std::vector<ObjectTileFacts> facts;
  ObjectAtlasPlan atlas_plan;
  ObjectAtlas atlas;
  std::string atlas_error;
  std::string inventory_error;
  std::map<std::string, std::vector<std::filesystem::path>> discovered_tile_paths;
  std::string content_key;
  std::string layout_key;
  bool atlas_changed{false};
  bool atlas_layout_changed{false};
  bool stage_relaid{false};
  std::vector<char> needs_geometry;
  bool atlas_write_failed{false};
  std::vector<StagedTileWrite> staged_tiles;
  std::vector<PendingEmptyTile> pending_empty_tiles;
  std::vector<StagedAtlasWrite> staged_atlas_maps;
};

void cleanup_staged_files(ObjectStageState& state) noexcept {
  std::error_code removal;
  for (const auto& entry : state.staged_tiles) {
    if (!entry.staged_path.empty()) std::filesystem::remove(entry.staged_path, removal);
  }
  for (const auto& entry : state.staged_atlas_maps) {
    if (!entry.staged_path.empty()) std::filesystem::remove(entry.staged_path, removal);
  }
  state.staged_tiles.clear();
  state.pending_empty_tiles.clear();
  state.staged_atlas_maps.clear();
}

struct StagedCleanupGuard {
  ObjectStageState& state;
  ~StagedCleanupGuard() { cleanup_staged_files(state); }
};

void append_texture_row(const LodGenerateWorld& context, const ObjectStageState& state, ObjectAtlasMap map,
                        const std::string& state_name, std::size_t bytes, const std::string& error,
                        LodGenerateTotals& totals) {
  if (!totals.textures.empty()) totals.textures.push_back(',');
  totals.textures += "{\"world\":" + json_quote(context.world.name);
  totals.textures += ",\"kind\":\"texture\",\"map\":" + json_quote(object_atlas_map_name(map));
  if (state.atlas.side > 0) {
    totals.textures += ",\"side\":" + std::to_string(state.atlas.side);
    totals.textures += ",\"width\":" + std::to_string(state.atlas.width);
    totals.textures += ",\"height\":" + std::to_string(state.atlas.height);
  }
  totals.textures += ",\"status\":" + json_quote(state_name);
  totals.textures += ",\"bytes\":" + std::to_string(bytes);
  if (!error.empty()) totals.textures += ",\"error\":" + json_quote(error);
  totals.textures += '}';
}

// Constraint: a dry run applies the writer's own rule, so only a tile that builds no shape and lost no mesh is deleted.
void note_existing_object_tile(const LodGenerateWorld& context, const ObjectLevel& entry, const LodTile& tile,
                               LodGenerateTotals& totals) {
  bool shapeless = false;
  bool lost_meshes = false;
  try {
    const auto built = build_object_tile(context.assets, context.world.settings, tile.level, tile.x, tile.y,
                                         entry.candidates, context.object_options);
    shapeless = built.shapes.empty();
    lost_meshes = built.missing_meshes != 0;
  } catch (const std::bad_alloc&) {
    throw;
  } catch (const std::exception&) {
    // Constraint: a tile that cannot be built is listed as overwritten, the conservative side for the user.
  }
  if (shapeless && lost_meshes) return;
  add_dry_run_path(shapeless ? totals.would_delete : totals.would_overwrite, context.data_dir, tile);
}

// Invariant: a tile recorded as empty for these inputs is not rebuilt each run.
bool known_empty_plan(const LodLedger& merged, const LodTilePlan& plan) {
  const auto empty_record = merged.hashes.find(object_tile_empty_ledger_key(plan.tile));
  return empty_record != merged.hashes.end() && empty_record->second == plan.inputs;
}

// Invariant: a tile the ledger calls current is still rewritten when its file is gone.
bool plan_wants_write(const LodLedger& merged, const std::filesystem::path& data_dir, const LodTilePlan& plan) {
  if (known_empty_plan(merged, plan)) return !data_dir.empty() && tile_file_exists(data_dir, plan.tile);
  return plan.rebuild || (!data_dir.empty() && !tile_on_disk(data_dir, plan.tile));
}

bool atlas_map_current(const LodGenerateWorld& context, const LodLedger& merged, std::span<const LodInput> shared,
                       ObjectAtlasMap map) {
  std::error_code status;
  const auto size = std::filesystem::file_size(object_atlas_local_path(context.data_dir, context.world.name, map), status);
  const auto recorded = merged.hashes.find(object_atlas_ledger_key(context.world.name, map));
  return !status && size >= k_min_texture_bytes && recorded != merged.hashes.end() &&
         recorded->second == object_atlas_inputs_hash(context.world.name, map, shared);
}

void collect_object_levels(const LodGenerateWorld& context, const std::shared_ptr<const WorldTerrain>& terrain,
                           LodLedger& merged, LodGenerateTotals& totals, ObjectStageState& state) {
  const std::shared_ptr<const LandGrids> land(terrain, &terrain->land);
  for_each_object_level(context.world.settings, [&](std::int32_t level) {
    // Invariant: a scoped run collects only its own levels, so a level outside the range is never planned.
    if (!lod_level_in_scope(context, level)) return;
    ObjectLevel entry;
    entry.level = level;
    entry.candidates = collect_object_lod_candidates(context.environment, context.world.key, level, land);
    totals.unsupported +=
        entry.candidates.counts.skipped[static_cast<std::size_t>(LodCandidateSkip::unsupported_base)] +
        entry.candidates.counts.skipped[static_cast<std::size_t>(LodCandidateSkip::malformed)];
    for (std::size_t reason = 0; reason < totals.object_drops.size(); ++reason) {
      totals.object_drops.at(reason) += entry.candidates.counts.skipped.at(reason);
    }
    entry.origins = object_tiles(context.world, level, entry.candidates);
    std::vector<ExistingObjectTile> discovered;
    std::string inv_error;
    if (!existing_object_tiles_on_disk(context.data_dir, context.world.name, level, discovered, inv_error)) {
      if (state.inventory_error.empty()) state.inventory_error = std::move(inv_error);
    }
    for (auto& existing : discovered) {
      state.discovered_tile_paths[lod_ledger_key(existing.tile)].push_back(std::move(existing.path));
      const auto dup = std::find_if(entry.origins.begin(), entry.origins.end(),
                                    [&](const LodTile& t) { return t.x == existing.tile.x && t.y == existing.tile.y; });
      if (dup == entry.origins.end()) entry.origins.push_back(std::move(existing.tile));
    }
    // Invariant: a tile's inputs are the shared files plus the loose files that tile itself reads.
    std::vector<std::vector<LodInput>> object_inputs;
    object_inputs.reserve(entry.origins.size());
    for (const auto& origin : entry.origins) {
      std::vector<LodInput> list(state.shared.begin(), state.shared.end());
      if (context.extra_inputs != nullptr) {
        const auto found = context.extra_inputs->find(lod_ledger_key(origin));
        if (found != context.extra_inputs->end()) list.insert(list.end(), found->second.begin(), found->second.end());
      }
      object_inputs.push_back(std::move(list));
    }
    for (auto& plan : plan_lod_rebakes(entry.origins, object_inputs, merged)) {
      state.object_plans.push_back(std::move(plan));
    }
    state.object_levels.push_back(std::move(entry));
  });
  if (context.progress != nullptr) context.progress->total += state.object_plans.size();
}

void check_object_stage_work(const LodGenerateWorld& context, const LodLedger& merged, LodGenerateTotals& totals,
                             ObjectStageState& state) {
  if (context.apply) {
    for (const auto& plan : state.object_plans) {
      state.object_work = state.object_work || plan_wants_write(merged, context.data_dir, plan);
      state.atlas_expected = state.atlas_expected || !known_empty_plan(merged, plan);
    }
    for (std::size_t index = 0; state.atlas_expected && index < k_object_atlas_maps; ++index) {
      state.object_work =
          state.object_work || !atlas_map_current(context, merged, state.shared, static_cast<ObjectAtlasMap>(index));
    }
    return;
  }
  if (context.data_dir.empty()) return;
  bool tile_work = false;
  bool expected = false;
  for (const auto& plan : state.object_plans) {
    tile_work = tile_work || plan_wants_write(merged, context.data_dir, plan);
    expected = expected || !known_empty_plan(merged, plan);
  }
  for (std::size_t index = 0; expected && index < k_object_atlas_maps; ++index) {
    const auto map = static_cast<ObjectAtlasMap>(index);
    const auto target = object_atlas_local_path(context.data_dir, context.world.name, map);
    std::error_code status;
    if (!std::filesystem::is_regular_file(target, status)) continue;
    if (tile_work || !atlas_map_current(context, merged, state.shared, map)) {
      add_dry_run_file(totals.would_overwrite_atlases, context.data_dir, target);
    }
  }
}

void collect_object_stage_atlas_inputs(const LodGenerateWorld& context, LodGenerateTotals& totals,
                                       ObjectStageState& state) {
  for (const auto& entry : state.object_levels) {
    if (entry.origins.empty()) continue;
    // Invariant: one level's geometry is alive at a time; it is freed before the next level is built.
    const auto built = build_object_tiles(context.assets, context.world.settings, entry.level, entry.origins,
                                          entry.candidates, context.object_options);
    for (const auto& tile : built) {
      state.facts.push_back(ObjectTileFacts{tile.shapes.empty(), tile.missing_meshes});
      totals.object_missing_meshes += tile.missing_meshes;
      totals.object_dropped_triangles += tile.dropped_triangles;
      state.atlas_plan.add(tile);
    }
  }
  // Invariant: plans and tile facts stay index-aligned, one of each per origin.
  if (state.facts.size() != state.object_plans.size()) throw std::runtime_error("object tile plan and build disagree");
}

void finalize_baked_atlas_state(const LodGenerateWorld& context, const LodLedger& merged, LodGenerateTotals& totals,
                                ObjectStageState& state) {
  // Invariant: a changed atlas digest rewrites every tile and map together, so no tile keeps UVs into an older layout.
  if (state.atlas.side > 0) {
    const auto recorded_content = merged.hashes.find(state.content_key);
    state.atlas_changed =
        recorded_content == merged.hashes.end() || recorded_content->second != state.atlas.content_hash;
    const auto recorded_layout = merged.hashes.find(state.layout_key);
    state.atlas_layout_changed =
        recorded_layout == merged.hashes.end() || recorded_layout->second != state.atlas.layout_hash;
  }
  if (!state.inventory_error.empty() && state.atlas_changed && state.atlas_error.empty()) {
    state.atlas_error = state.inventory_error;
  }
  // Invariant: a bake failure is its own failed row, so a run that only had the atlas to restore cannot read clean.
  if (!state.atlas_error.empty()) {
    ++totals.failed;
    if (!totals.textures.empty()) totals.textures.push_back(',');
    totals.textures += "{\"world\":" + json_quote(context.world.name);
    totals.textures += ",\"kind\":\"texture\",\"map\":\"atlas\",\"status\":\"failed\",\"bytes\":0";
    totals.textures += ",\"error\":" + json_quote(state.atlas_error) + '}';
    return;
  }
  // Invariant: a tile is rebuilt for the write only when it will be written, so a current tile costs no second build.
  state.stage_relaid = context.apply && state.atlas_changed && state.atlas_error.empty();
  for (std::size_t index = 0; index < state.object_plans.size(); ++index) {
    state.needs_geometry[index] =
        !state.facts.at(index).shapeless && (plan_wants_write(merged, context.data_dir, state.object_plans[index]) ||
                                             state.atlas_changed);
  }
}

void build_and_bake_atlas(const LodGenerateWorld& context, const LodLedger& merged, LodGenerateTotals& totals,
                          ObjectStageState& state) {
  state.content_key = object_atlas_content_ledger_key(context.world.name);
  state.layout_key = object_atlas_layout_ledger_key(context.world.name);
  state.needs_geometry.assign(state.object_plans.size(), 0);
  if (!state.object_work) return;
  collect_object_stage_atlas_inputs(context, totals, state);
  try {
    state.atlas = state.atlas_plan.bake(context.assets);
  } catch (const std::bad_alloc&) {
    throw;
  } catch (const std::exception& failure) {
    state.atlas_error = failure.what();
  }
  totals.atlas_entries += state.atlas.entries;
  totals.atlas_missing_textures += state.atlas.missing_textures;
  totals.atlas_clamped_shapes += state.atlas.clamped_shapes;
  finalize_baked_atlas_state(context, merged, totals, state);
}

struct ResidentTileCache {
  std::vector<std::size_t> level_of;
  std::vector<std::size_t> level_first;
  std::size_t resident_level{0};
  std::map<std::size_t, ObjectTile> resident;
  std::map<std::size_t, std::string> refused;
  std::string resident_error;

  explicit ResidentTileCache(const std::vector<ObjectLevel>& object_levels) : resident_level(object_levels.size()) {
    for (std::size_t at = 0; at < object_levels.size(); ++at) {
      level_first.push_back(level_of.size());
      level_of.insert(level_of.end(), object_levels[at].origins.size(), at);
    }
  }

  void load_level(const LodGenerateWorld& context, ObjectStageState& state, std::size_t at) {
    resident.clear();
    refused.clear();
    resident_error.clear();
    resident_level = at;
    const auto& entry = state.object_levels.at(at);
    std::vector<LodTile> wanted;
    std::vector<std::size_t> wanted_index;
    for (std::size_t position = 0; position < entry.origins.size(); ++position) {
      if (state.needs_geometry.at(level_first.at(at) + position) == 0) continue;
      wanted.push_back(entry.origins[position]);
      wanted_index.push_back(level_first.at(at) + position);
    }
    try {
      auto rebuilt = build_object_tiles(context.assets, context.world.settings, entry.level, wanted, entry.candidates,
                                        context.object_options);
      for (std::size_t slot = 0; slot < rebuilt.size() && slot < wanted_index.size(); ++slot) {
        // Constraint: a rebuilt tile that is empty or holds a shape the plan never saw must not be written.
        if (rebuilt[slot].shapes.empty() || !state.atlas_plan.remap(rebuilt[slot])) {
          refused.emplace(wanted_index[slot], "object tile changed while the atlas was built");
        } else {
          resident.emplace(wanted_index[slot], std::move(rebuilt[slot]));
        }
      }
    } catch (const std::bad_alloc&) {
      throw;
    } catch (const std::exception& failure) {
      resident_error = failure.what();
      if (resident_error.empty()) resident_error = "object tile rebuild failed";
    }
  }

  const ObjectTile& geometry_of(const LodGenerateWorld& context, ObjectStageState& state, std::size_t index) {
    const auto at = level_of.at(index);
    if (at != resident_level) load_level(context, state, at);
    if (!resident_error.empty()) throw std::runtime_error(resident_error);
    const auto refusal = refused.find(index);
    if (refusal != refused.end()) throw std::runtime_error(refusal->second);
    const auto found = resident.find(index);
    if (found == resident.end()) throw std::runtime_error("object tile geometry was not rebuilt");
    return found->second;
  }
};

TileFileState tile_or_discovered_file_state(const LodGenerateWorld& context, const ObjectStageState& state,
                                            const LodTile& tile, std::string& error) {
  const auto canonical = tile_file_state(context.data_dir, tile, error);
  if (canonical != TileFileState::absent) return canonical;
  const auto found = state.discovered_tile_paths.find(lod_ledger_key(tile));
  if (found == state.discovered_tile_paths.end()) return TileFileState::absent;
  for (const auto& path : found->second) {
    std::error_code status;
    const auto info = std::filesystem::status(path, status);
    if (status) {
      if (status == std::errc::no_such_file_or_directory || status == std::errc::not_a_directory) continue;
      error = "checking tile file failed: " + status.message();
      return TileFileState::error;
    }
    if (std::filesystem::is_regular_file(info)) return TileFileState::exists;
  }
  return TileFileState::absent;
}

void write_applied_object_tile(const LodGenerateWorld& context, std::size_t index, ObjectStageState& state,
                               ResidentTileCache& cache, LodLedger& merged, LodGenerateTotals& totals) {
  const auto& plan = state.object_plans[index];
  std::string state_name;
  std::size_t bytes = 0;
  std::string error;
  try {
    const auto& fact = state.facts.at(index);
    // Constraint: a BTO needs at least one shape group, so an empty tile is reported, not written.
    if (fact.shapeless) {
      if (state.stage_relaid) {
        std::string stat_error;
        const auto file_state = (state.atlas_layout_changed && fact.missing_meshes > 0)
                                    ? tile_or_discovered_file_state(context, state, plan.tile, stat_error)
                                    : TileFileState::absent;
        if (file_state != TileFileState::absent) {
          // Constraint: a retained BTO still uses the old atlas layout, so relayout cannot publish new maps.
          state_name = "failed";
          error = file_state == TileFileState::error
                      ? stat_error
                      : "object tile has missing meshes and must retain its previous BTO during relayout";
          ++totals.failed;
          state.atlas_write_failed = true;
        } else {
          state.pending_empty_tiles.push_back(PendingEmptyTile{plan, fact.missing_meshes == 0});
          return;
        }
      } else {
        // Constraint: only a tile that read every mesh is recorded as empty; one that lost a mesh is retried.
        if (fact.missing_meshes == 0) {
          merged.hashes[object_tile_empty_ledger_key(plan.tile)] = plan.inputs;
          // Invariant: a tile that turned empty takes its obsolete file and ledger row with it.
          merged.hashes.erase(lod_ledger_key(plan.tile));
          std::error_code removal;
          const auto found_path = state.discovered_tile_paths.find(lod_ledger_key(plan.tile));
          if (found_path != state.discovered_tile_paths.end() && !found_path->second.empty()) {
            for (const auto& obsolete : found_path->second) std::filesystem::remove(obsolete, removal);
          } else {
            std::filesystem::remove(lod_tile_local_path(context.data_dir, plan.tile), removal);
          }
        }
        state_name = "empty";
        ++totals.empty;
      }
    } else {
      const auto payload =
          write_object_bto(cache.geometry_of(context, state, index), context.world.name, context.object_options);
      cache.resident.erase(index);
      const auto target = lod_tile_local_path(context.data_dir, plan.tile);
      if (state.stage_relaid) {
        auto staged = target;
        staged += ".staged";
        if (write_payload_at(staged, payload, bytes, error)) {
          state.staged_tiles.push_back(StagedTileWrite{plan, std::move(staged), target, bytes});
          return;
        }
        state_name = "failed";
        ++totals.failed;
        state.atlas_write_failed = true;
      } else if (write_payload_at(target, payload, bytes, error)) {
        remove_obsolete_tile_variants(state.discovered_tile_paths, lod_ledger_key(plan.tile), target);
        merged.hashes.erase(object_tile_empty_ledger_key(plan.tile));
        commit_lod_rebake(merged, plan);
        state_name = "written";
        ++totals.written;
      } else {
        state_name = "failed";
        ++totals.failed;
        state.atlas_write_failed = true;
      }
    }
  } catch (const std::bad_alloc&) {
    throw;
  } catch (const std::exception& failure) {
    // Invariant: a tile that throws is one failed row, so the world's other tiles still reach the ledger.
    state_name = "failed";
    error = failure.what();
    ++totals.failed;
    state.atlas_write_failed = true;
  }
  if (!totals.tiles.empty()) totals.tiles.push_back(',');
  totals.tiles += tile_row(plan.tile, state_name, bytes, error);
}

void write_object_tiles(const LodGenerateWorld& context, ObjectStageState& state, LodLedger& merged,
                        LodGenerateTotals& totals) {
  ResidentTileCache cache(state.object_levels);
  for (std::size_t index = 0; index < state.object_plans.size(); ++index) {
    // Invariant: a cancelled run stops before the next write, so only finished tiles are recorded.
    if (lod_run_cancelled(context)) {
      totals.cancelled = true;
      break;
    }
    const auto& plan = state.object_plans[index];
    bool relaid = false;
    if (state.atlas_changed && index < state.facts.size()) {
      const auto& fact = state.facts[index];
      std::string stat_error;
      const bool retained_missing =
          state.atlas_layout_changed && fact.shapeless && fact.missing_meshes > 0 &&
          tile_or_discovered_file_state(context, state, plan.tile, stat_error) != TileFileState::absent;
      relaid = !fact.shapeless || retained_missing;
    }
    if (!plan_wants_write(merged, context.data_dir, plan) && !relaid) {
      lod_report_progress(context, plan.tile);
      continue;
    }
    if (!context.apply) {
      ++totals.would_write;
      if (tile_file_exists(context.data_dir, plan.tile)) {
        const auto entry = std::find_if(state.object_levels.begin(), state.object_levels.end(),
                                        [&](const ObjectLevel& level) { return level.level == plan.tile.level; });
        if (entry != state.object_levels.end()) note_existing_object_tile(context, *entry, plan.tile, totals);
      }
      if (!totals.tiles.empty()) totals.tiles.push_back(',');
      totals.tiles += tile_row(plan.tile, "would-write", 0, {});
    } else if (!state.atlas_error.empty()) {
      // Constraint: a tile whose UVs were never packed must not reach disk, it would sample the wrong texels.
      ++totals.failed;
      if (!totals.tiles.empty()) totals.tiles.push_back(',');
      totals.tiles += tile_row(plan.tile, "failed", 0, state.atlas_error);
    } else {
      write_applied_object_tile(context, index, state, cache, merged, totals);
    }
    lod_report_progress(context, plan.tile);
  }
}

struct PublishRollbackGuard {
  std::vector<PublishedBackup>& published;
  ObjectStageState& state;
  bool active{true};
  ~PublishRollbackGuard() {
    if (!active) return;
    std::string rollback_error;
    if (!rollback_published_files(published, rollback_error)) {
      std::fputs(rollback_error.empty() ? "lod object rollback failed during unwind\n" : rollback_error.c_str(), stderr);
      std::fputc('\n', stderr);
    }
    cleanup_staged_files(state);
  }
};

void commit_published_object_stage(const LodGenerateWorld& context, ObjectStageState& state, LodLedger& merged,
                                   LodGenerateTotals& totals) {
  for (const auto& entry : state.staged_atlas_maps) {
    if (!entry.staged) {
      append_texture_row(context, state, entry.map, entry.state_name, entry.bytes, entry.error, totals);
      continue;
    }
    merged.hashes[entry.key] = entry.hash;
    ++totals.textures_written;
    append_texture_row(context, state, entry.map, "written", entry.bytes, {}, totals);
  }
  for (const auto& entry : state.staged_tiles) {
    merged.hashes.erase(object_tile_empty_ledger_key(entry.plan.tile));
    commit_lod_rebake(merged, entry.plan);
    ++totals.written;
    if (!totals.tiles.empty()) totals.tiles.push_back(',');
    totals.tiles += tile_row(entry.plan.tile, "written", entry.bytes, {});
  }
  for (const auto& entry : state.pending_empty_tiles) {
    if (entry.record_empty) {
      merged.hashes[object_tile_empty_ledger_key(entry.plan.tile)] = entry.plan.inputs;
      merged.hashes.erase(lod_ledger_key(entry.plan.tile));
    }
    ++totals.empty;
    if (!totals.tiles.empty()) totals.tiles.push_back(',');
    totals.tiles += tile_row(entry.plan.tile, "empty", 0, {});
  }
  state.staged_tiles.clear();
  state.pending_empty_tiles.clear();
  state.staged_atlas_maps.clear();
  // Constraint: the digest is recorded only once every tile and map reached disk, so a failed run relays again.
  if (state.atlas.side > 0 && !state.atlas_write_failed) {
    merged.hashes[state.content_key] = state.atlas.content_hash;
    merged.hashes[state.layout_key] = state.atlas.layout_hash;
  }
}

bool has_unshadowed_archived_bto(const LodGenerateWorld& context, const ObjectStageState& state) {
  if (!state.atlas_layout_changed) return false;
  std::map<std::string, bool> staged_rel;
  for (const auto& entry : state.staged_tiles) {
    const auto rel = fo4::io::generic_utf8(entry.target_path.lexically_relative(context.data_dir));
    staged_rel[archive::normalize_asset_path(rel)] = true;
  }
  for (const auto& entry : state.pending_empty_tiles) {
    const auto rel = fo4::io::generic_utf8(lod_tile_local_path(context.data_dir, entry.plan.tile).lexically_relative(context.data_dir));
    if (context.assets.locate_in_archives(rel).has_value() || context.assets.ambiguous_archive(rel).has_value()) {
      return true;
    }
  }
  const auto prefix = "Meshes/Terrain/" + fo4::text::bytes_to_utf8(context.world.name) + "/Objects";
  const auto listed = context.assets.list_report(prefix, ".bto", true);
  if (listed.incomplete()) return true;
  for (const auto& item : listed.entries) {
    if (item.location.origin != archive::AssetOrigin::archive) continue;
    if (staged_rel.count(archive::normalize_asset_path(item.path)) == 0) return true;
  }
  return false;
}

void publish_relaid_object_stage(const LodGenerateWorld& context, ObjectStageState& state, LodLedger& merged,
                                 LodGenerateTotals& totals) {
  std::vector<PublishedBackup> published;
  PublishRollbackGuard rollback_guard{published, state};
  std::string publish_error;
  const auto abort_publish = [&]() {
    rollback_guard.active = false;
    rollback_published_files(published, publish_error);
    cleanup_staged_files(state);
    ++totals.failed;
    state.atlas_write_failed = true;
  };
  bool blocked = true;
  try {
    blocked = has_unshadowed_archived_bto(context, state);
    if (blocked)
      publish_error = "changing the world atlas layout would leave an archived BTO with an older atlas layout";
  } catch (const std::bad_alloc&) {
    throw;
  } catch (const std::exception& failure) {
    // Invariant: terrain is already on disk here, so a listing that fails must not discard the report and ledger.
    publish_error = failure.what();
  }
  if (blocked) {
    abort_publish();
    append_texture_row(context, state, ObjectAtlasMap::diffuse, "failed", 0, publish_error, totals);
    return;
  }
  for (auto& entry : state.staged_atlas_maps) {
    if (!entry.staged) continue;
    if (!publish_staged_with_backup(entry.staged_path, entry.target_path, published, publish_error)) {
      const auto failed_map = entry.map;
      abort_publish();
      append_texture_row(context, state, failed_map, "failed", 0, publish_error, totals);
      return;
    }
    entry.staged_path.clear();
  }
  for (auto& entry : state.staged_tiles) {
    bool ok = publish_staged_with_backup(entry.staged_path, entry.target_path, published, publish_error);
    if (ok) {
      entry.staged_path.clear();
      ok = backup_remove_obsolete_tile_variants(state.discovered_tile_paths, lod_ledger_key(entry.plan.tile),
                                                entry.target_path, published, publish_error);
    }
    if (!ok) {
      const auto failed_tile = entry.plan.tile;
      abort_publish();
      if (!totals.tiles.empty()) totals.tiles.push_back(',');
      totals.tiles += tile_row(failed_tile, "failed", 0, publish_error);
      return;
    }
  }
  for (const auto& entry : state.pending_empty_tiles) {
    if (!entry.record_empty) continue;
    const auto local_path = lod_tile_local_path(context.data_dir, entry.plan.tile);
    const auto found_path = state.discovered_tile_paths.find(lod_ledger_key(entry.plan.tile));
    bool removed_all = true;
    if (found_path != state.discovered_tile_paths.end() && !found_path->second.empty()) {
      for (const auto& obsolete_path : found_path->second) {
        if (!remove_target_with_backup(obsolete_path, published, publish_error)) {
          removed_all = false;
          break;
        }
      }
    } else {
      removed_all = remove_target_with_backup(local_path, published, publish_error);
    }
    if (removed_all) continue;
    const auto failed_tile = entry.plan.tile;
    abort_publish();
    if (!totals.tiles.empty()) totals.tiles.push_back(',');
    totals.tiles += tile_row(failed_tile, "failed", 0, publish_error);
    return;
  }
  rollback_guard.active = false;
  remove_backup_files(published);
  commit_published_object_stage(context, state, merged, totals);
}

void write_staged_object_atlas_maps(const LodGenerateWorld& context, bool atlas_idle, ObjectStageState& state,
                                    LodLedger& merged, LodGenerateTotals& totals) {
  for (std::size_t index = 0; index < k_object_atlas_maps; ++index) {
    const auto map = static_cast<ObjectAtlasMap>(index);
    const auto key = object_atlas_ledger_key(context.world.name, map);
    const auto hash = object_atlas_inputs_hash(context.world.name, map, state.shared);
    const auto target = object_atlas_local_path(context.data_dir, context.world.name, map);
    if (atlas_idle || (!state.atlas_changed && atlas_map_current(context, merged, state.shared, map))) {
      ++totals.textures_skipped;
      state.staged_atlas_maps.push_back(StagedAtlasWrite{map, key, hash, {}, target, 0, false, "skipped", {}});
      continue;
    }
    auto staged = target;
    staged += ".staged";
    std::size_t bytes = 0;
    std::string error;
    try {
      const auto payload = write_object_atlas_dds(state.atlas, map);
      if (write_payload_at(staged, payload, bytes, error)) {
        state.staged_atlas_maps.push_back(
            StagedAtlasWrite{map, key, hash, std::move(staged), target, bytes, true, {}, {}});
      } else {
        ++totals.failed;
        state.atlas_write_failed = true;
        state.staged_atlas_maps.push_back(StagedAtlasWrite{map, key, hash, {}, target, 0, false, "failed", error});
      }
    } catch (const std::bad_alloc&) {
      throw;
    } catch (const std::exception& failure) {
      ++totals.failed;
      state.atlas_write_failed = true;
      state.staged_atlas_maps.push_back(
          StagedAtlasWrite{map, key, hash, {}, target, 0, false, "failed", failure.what()});
    }
  }
  if (lod_run_cancelled(context)) {
    totals.cancelled = true;
    cleanup_staged_files(state);
    return;
  }
  if (state.atlas_write_failed) {
    for (const auto& entry : state.staged_atlas_maps) {
      if (!entry.staged) {
        append_texture_row(context, state, entry.map, entry.state_name, entry.bytes, entry.error, totals);
      }
    }
    cleanup_staged_files(state);
    return;
  }
  publish_relaid_object_stage(context, state, merged, totals);
}

void write_object_atlas_maps(const LodGenerateWorld& context, ObjectStageState& state, LodLedger& merged,
                             LodGenerateTotals& totals) {
  // Invariant: the atlas is one per world, so every level's object tiles resolve to the same three maps.
  const bool atlas_idle = state.atlas_expected && !state.object_work;
  if (!atlas_idle && state.atlas.side <= 0) return;
  if (state.stage_relaid) {
    write_staged_object_atlas_maps(context, atlas_idle, state, merged, totals);
    return;
  }
  for (std::size_t index = 0; index < k_object_atlas_maps; ++index) {
    const auto map = static_cast<ObjectAtlasMap>(index);
    const auto key = object_atlas_ledger_key(context.world.name, map);
    const auto hash = object_atlas_inputs_hash(context.world.name, map, state.shared);
    const auto target = object_atlas_local_path(context.data_dir, context.world.name, map);
    std::string state_name;
    std::size_t bytes = 0;
    std::string error;
    if (atlas_idle || (!state.atlas_changed && atlas_map_current(context, merged, state.shared, map))) {
      state_name = "skipped";
      ++totals.textures_skipped;
    } else {
      try {
        const auto payload = write_object_atlas_dds(state.atlas, map);
        if (write_payload_at(target, payload, bytes, error)) {
          merged.hashes[key] = hash;
          state_name = "written";
          ++totals.textures_written;
        } else {
          state_name = "failed";
          ++totals.failed;
          state.atlas_write_failed = true;
        }
      } catch (const std::bad_alloc&) {
        throw;
      } catch (const std::exception& failure) {
        error = failure.what();
        state_name = "failed";
        ++totals.failed;
        state.atlas_write_failed = true;
      }
    }
    append_texture_row(context, state, map, state_name, bytes, error, totals);
  }
  // Constraint: the digest is recorded only once every tile and map reached disk, so a failed run relays again.
  if (state.atlas.side > 0 && !state.atlas_write_failed) {
    merged.hashes[state.content_key] = state.atlas.content_hash;
    merged.hashes[state.layout_key] = state.atlas.layout_hash;
  }
}

}  // namespace

void generate_object_stage(const LodGenerateWorld& context, const std::shared_ptr<const WorldTerrain>& terrain,
                           LodLedger& merged, LodGenerateTotals& totals) {
  // Constraint: a scope narrower than the world's baked range must not repack the atlas, so it bakes no object tile.
  if (lod_level_scope_is_partial(context.world.settings, context.level_min, context.level_max)) {
    totals.objects_skipped = "level scope";
    return;
  }
  ScopedObjectStageLock publish_lock{context.data_dir, context.world.name, context.apply && !context.stage_lock_held};
  ObjectStageState state{context.object_options};
  StagedCleanupGuard cleanup{state};
  // Invariant: the options are one more shared input of every object tile and atlas map, and of nothing terrain.
  state.shared.assign(context.shared.begin(), context.shared.end());
  state.shared.push_back(object_options_input(context.object_options));

  collect_object_levels(context, terrain, merged, totals, state);
  // Invariant: a run cancelled before its first object tile writes none, so no atlas is baked for a partial set.
  if (lod_run_cancelled(context)) {
    totals.cancelled = true;
    return;
  }
  check_object_stage_work(context, merged, totals, state);
  build_and_bake_atlas(context, merged, totals, state);
  write_object_tiles(context, state, merged, totals);
  // Invariant: a cancelled or failed relaid run leaves live BTOs and atlas untouched, publishing them as one update.
  if (lod_run_cancelled(context)) {
    totals.cancelled = true;
    return;
  }
  if (state.stage_relaid && state.atlas_write_failed) return;
  write_object_atlas_maps(context, state, merged, totals);
}

}  // namespace fo4::lod
