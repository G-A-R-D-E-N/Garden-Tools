#include "fo4/lod/generate_support.hpp"
#include "fo4/io/path_text.hpp"
#include <algorithm>
#include <atomic>
#include <exception>
#include <fstream>
#include <mutex>
#include <set>
#include <stdexcept>
#include <system_error>
#include <utility>
#include "fo4/lod/mesh_geometry.hpp"
#include "fo4/lod/object_atlas.hpp"
#include "fo4/material/material_file.hpp"
#include "fo4/nif/shader.hpp"
#include <cctype>
#include <cstdio>
#include <memory>

#ifdef _WIN32
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#endif

namespace fo4::lod {

void append_count(std::string& json, std::string_view name, std::size_t value) {
  if (value == 0) return;
  json += ",\"";
  json.append(name);
  json += "\":" + std::to_string(value);
}

std::string json_quote(std::string_view text) {
  std::string out{"\""};
  for (const char raw : text) {
    const auto ch = static_cast<unsigned char>(raw);
    if (ch == '"' || ch == '\\') {
      out.push_back('\\');
      out.push_back(static_cast<char>(ch));
    } else if (ch < 0x20) {
      const char* const hex = "0123456789abcdef";
      out += "\\u00";
      out.push_back(hex[(ch >> 4) & 0xF]);
      out.push_back(hex[ch & 0xF]);
    } else {
      out.push_back(static_cast<char>(ch));
    }
  }
  out.push_back('"');
  return out;
}

bool lod_level_in_scope(const LodGenerateWorld& context, std::int32_t level) noexcept {
  return level >= context.level_min && level <= context.level_max;
}

bool lod_level_scope_is_partial(const LodSettings& settings, std::int32_t level_min, std::int32_t level_max) noexcept {
  // Constraint: a world grid may start below k_lod_level_min, so its own range must be clamped before comparing.
  const auto world_min = std::max(settings.level_min, k_lod_level_min);
  const auto world_max = std::min(settings.level_max, k_lod_level_max);
  return level_min > world_min || level_max < world_max;
}

bool lod_run_cancelled(const LodGenerateWorld& context) noexcept {
  if (context.progress == nullptr || context.progress->cancel == nullptr) return false;
  // Constraint: the flag is written by the caller's thread, so it must be read atomically, never through a plain load.
  return std::atomic_ref<std::int32_t>(*context.progress->cancel).load(std::memory_order_relaxed) != 0;
}

void lod_report_progress(const LodGenerateWorld& context, const LodTile& tile) {
  if (context.progress == nullptr) return;
  auto* sink = context.progress;
  ++sink->done;
  if (sink->report == nullptr) return;
  // Constraint: the kind must outlive the call, so it is copied into a local the callee may read.
  const std::string kind{lod_tile_kind_name(tile.kind)};
  sink->report(sink->user, context.world.name.c_str(), kind.c_str(), tile.level, tile.x, tile.y, sink->done,
               sink->total);
}

bool write_payload_at(const std::filesystem::path& target, std::span<const std::byte> payload, std::size_t& bytes,
                      std::string& error) {
  try {
    std::error_code status;
    std::filesystem::create_directories(target.parent_path(), status);
    // Invariant: tiles of one world share a folder, so a folder another worker just made is success, not failure.
    if (status && !std::filesystem::is_directory(target.parent_path())) {
      error = "creating the tile folder failed: " + status.message();
      return false;
    }
    auto temporary = target;
    temporary += ".tmp";
    {
      std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
      out.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
      out.flush();
      if (!out) {
        out.close();
        std::error_code cleanup;
        std::filesystem::remove(temporary, cleanup);
        error = "writing the temporary tile failed";
        return false;
      }
    }
    std::filesystem::rename(temporary, target, status);
    if (status) {
      std::error_code cleanup;
      std::filesystem::remove(temporary, cleanup);
      error = "replacing the tile failed: " + status.message();
      return false;
    }
    const auto written = std::filesystem::file_size(target, status);
    if (status || written != payload.size()) {
      error = "the written tile does not match the payload size";
      return false;
    }
    bytes = payload.size();
    return true;
  } catch (const std::exception& failure) {
    error = failure.what();
    return false;
  }
}

bool tile_on_disk(const std::filesystem::path& data_dir, const LodTile& tile) {
  std::error_code status;
  const auto size = std::filesystem::file_size(lod_tile_local_path(data_dir, tile), status);
  return !status && size >= k_min_tile_bytes;
}

TileFileState tile_file_state(const std::filesystem::path& data_dir, const LodTile& tile, std::string& error) {
  error.clear();
  if (data_dir.empty()) return TileFileState::absent;
  std::error_code status;
  const auto info = std::filesystem::status(lod_tile_local_path(data_dir, tile), status);
  if (status) {
    if (status == std::errc::no_such_file_or_directory || status == std::errc::not_a_directory) {
      return TileFileState::absent;
    }
    error = "checking tile file failed: " + status.message();
    return TileFileState::error;
  }
  return std::filesystem::is_regular_file(info) ? TileFileState::exists : TileFileState::absent;
}

bool tile_file_exists(const std::filesystem::path& data_dir, const LodTile& tile) {
  std::string ignored;
  return tile_file_state(data_dir, tile, ignored) == TileFileState::exists;
}

namespace {

bool parse_tile_coord(std::string_view text, std::int32_t& out) noexcept {
  if (text.empty()) return false;
  std::size_t index = 0;
  bool negative = false;
  if (text[0] == '-') {
    negative = true;
    index = 1;
  }
  if (index >= text.size()) return false;
  std::int64_t value = 0;
  for (; index < text.size(); ++index) {
    const char ch = text[index];
    if (ch < '0' || ch > '9') return false;
    value = value * 10 + (ch - '0');
    if (value > 2147483648LL) return false;
  }
  if (negative) value = -value;
  if (value < -2147483648LL || value > 2147483647LL) return false;
  out = static_cast<std::int32_t>(value);
  return true;
}

bool equals_ignore_case(std::string_view left, std::string_view right) noexcept {
  if (left.size() != right.size()) return false;
  for (std::size_t index = 0; index < left.size(); ++index) {
    if (std::tolower(static_cast<unsigned char>(left[index])) !=
        std::tolower(static_cast<unsigned char>(right[index]))) {
      return false;
    }
  }
  return true;
}

bool collect_case_insensitive_dirs(const std::filesystem::path& root, std::span<const std::string_view> segments,
                                   std::vector<std::filesystem::path>& out, std::string& error) {
  out.clear();
  std::error_code status;
  if (!std::filesystem::exists(root, status)) {
    if (status) {
      error = "scanning existing object BTOs failed: " + status.message();
      return false;
    }
    return true;
  }
  if (!std::filesystem::is_directory(root, status)) {
    if (status) {
      error = "scanning existing object BTOs failed: " + status.message();
      return false;
    }
    return true;
  }
  std::vector<std::filesystem::path> current{root};
  for (const auto segment : segments) {
    std::vector<std::filesystem::path> next;
    const auto wanted = fo4::io::utf8(std::filesystem::path(std::string(segment)));
    for (const auto& dir : current) {
      std::filesystem::directory_iterator it(dir, status);
      if (status) {
        error = "scanning existing object BTOs failed: " + status.message();
        return false;
      }
      for (; it != std::filesystem::directory_iterator{}; it.increment(status)) {
        if (status) break;
        if (!equals_ignore_case(fo4::io::utf8(it->path().filename()), wanted)) continue;
        std::error_code entry_status;
        if (!it->is_directory(entry_status)) {
          if (entry_status) {
            error = "scanning existing object BTOs failed: " + entry_status.message();
            return false;
          }
          continue;
        }
        next.push_back(it->path());
      }
      if (status) {
        error = "scanning existing object BTOs failed: " + status.message();
        return false;
      }
    }
    if (next.empty()) return true;
    std::sort(next.begin(), next.end());
    current = std::move(next);
  }
  out = std::move(current);
  return true;
}

bool parse_existing_object_bto_filename(std::string_view filename, std::string_view expected_prefix, std::int32_t& x,
                                        std::int32_t& y) {
  if (filename.size() <= expected_prefix.size() + 4) return false;
  if (!equals_ignore_case(filename.substr(0, expected_prefix.size()), expected_prefix)) return false;
  if (!equals_ignore_case(filename.substr(filename.size() - 4), ".bto")) return false;
  const auto coords = filename.substr(expected_prefix.size(), filename.size() - expected_prefix.size() - 4);
  const auto dot = coords.find('.');
  if (dot == std::string_view::npos || coords.find('.', dot + 1) != std::string_view::npos) return false;
  return parse_tile_coord(coords.substr(0, dot), x) && parse_tile_coord(coords.substr(dot + 1), y);
}

bool scan_existing_object_folder(const std::filesystem::path& folder, std::string_view worldspace, std::int32_t level,
                                 std::string_view expected_prefix, std::vector<ExistingObjectTile>& out,
                                 std::string& error) {
  std::error_code status;
  std::filesystem::directory_iterator it(folder, status);
  if (status) {
    error = "scanning existing object BTOs failed: " + status.message();
    return false;
  }
  for (; it != std::filesystem::directory_iterator{}; it.increment(status)) {
    if (status) break;
    const auto filename = fo4::io::utf8(it->path().filename());
    std::int32_t x = 0;
    std::int32_t y = 0;
    if (!parse_existing_object_bto_filename(filename, expected_prefix, x, y)) continue;
    std::error_code entry_status;
    const bool regular = it->is_regular_file(entry_status);
    if (entry_status) {
      error = "scanning existing object BTOs failed: " + entry_status.message();
      return false;
    }
    if (!regular) continue;
    out.push_back(ExistingObjectTile{LodTile{std::string{worldspace}, level, x, y, LodTileKind::object}, it->path()});
  }
  if (status) {
    error = "scanning existing object BTOs failed: " + status.message();
    return false;
  }
  return true;
}

}  // namespace

bool existing_object_tiles_on_disk(const std::filesystem::path& data_dir, std::string_view worldspace,
                                   std::int32_t level, std::vector<ExistingObjectTile>& out, std::string& error) {
  out.clear();
  error.clear();
  if (data_dir.empty() || !lod_worldspace_name_is_safe(worldspace) || level <= 0) return true;
  const std::array<std::string_view, 4> segments{"Meshes", "Terrain", worldspace, "Objects"};
  std::vector<std::filesystem::path> folders;
  if (!collect_case_insensitive_dirs(data_dir, segments, folders, error)) return false;
  if (folders.empty()) return true;
  const std::string expected_prefix = fo4::io::utf8(std::filesystem::path(std::string{worldspace})) + "." + std::to_string(level) + ".";
  for (const auto& folder : folders) {
    if (!scan_existing_object_folder(folder, worldspace, level, expected_prefix, out, error)) {
      out.clear();
      return false;
    }
  }
  return true;
}

namespace {

bool& active_stage_lock_flag() {
  thread_local bool active = false;
  return active;
}

}  // namespace

ScopedObjectStageLock::ScopedObjectStageLock(const std::filesystem::path& data_dir, std::string_view worldspace,
                                             bool active) {
  (void)worldspace;
  if (!active || data_dir.empty()) return;
  if (active_stage_lock_flag()) {
    throw std::runtime_error("nested LOD apply on the same thread is not allowed");
  }
  // Invariant: a non-blocking global lock prevents overlapping applies from blocking across user progress callbacks.
  static std::mutex global_stage_mutex;
  lock_ = std::unique_lock<std::mutex>(global_stage_mutex, std::try_to_lock);
  if (!lock_.owns_lock()) {
    throw std::runtime_error("concurrent LOD apply is already in progress");
  }
#ifdef _WIN32
  // Invariant: the executable and the DLL each hold a copy of this lock, so a named mutex covers the whole process.
  const std::string lock_name =
      "Local\\RadicleLodStageLock_" + std::to_string(static_cast<unsigned long>(GetCurrentProcessId()));
  const HANDLE handle = CreateMutexA(nullptr, FALSE, lock_name.c_str());
  if (handle == nullptr) {
    throw std::runtime_error("failed to create LOD stage lock mutex");
  }
  const DWORD wait_rc = WaitForSingleObject(handle, 0);
  if (wait_rc != WAIT_OBJECT_0 && wait_rc != WAIT_ABANDONED) {
    CloseHandle(handle);
    throw std::runtime_error("concurrent LOD apply is already in progress");
  }
  os_lock_ = handle;
#endif
  active_stage_lock_flag() = true;
}

ScopedObjectStageLock::~ScopedObjectStageLock() {
#ifdef _WIN32
  if (os_lock_ != nullptr) {
    const HANDLE handle = static_cast<HANDLE>(os_lock_);
    ReleaseMutex(handle);
    CloseHandle(handle);
    os_lock_ = nullptr;
  }
#endif
  if (lock_.owns_lock()) {
    active_stage_lock_flag() = false;
  }
}

void invalidate_world_ledger_entries(LodLedger& ledger, std::string_view worldspace, std::int32_t level_min,
                                     std::int32_t level_max, bool include_objects) {
  if (include_objects) {
    ledger.hashes.erase(object_atlas_content_ledger_key(worldspace));
    ledger.hashes.erase(object_atlas_layout_ledger_key(worldspace));
    for (std::size_t index = 0; index < k_object_atlas_maps; ++index) {
      ledger.hashes.erase(object_atlas_ledger_key(worldspace, static_cast<ObjectAtlasMap>(index)));
    }
  }
  for (auto it = ledger.hashes.begin(); it != ledger.hashes.end();) {
    std::string_view key_view{it->first};
    constexpr std::string_view k_empty_prefix = "empty:";
    if (key_view.starts_with(k_empty_prefix)) key_view.remove_prefix(k_empty_prefix.size());
    const auto parsed = parse_lod_ledger_key(key_view);
    const bool in_world = parsed.has_value() && equals_ignore_case(parsed->worldspace, worldspace);
    const bool in_scope = in_world && parsed->level >= level_min && parsed->level <= level_max &&
                          (include_objects || parsed->kind != LodTileKind::object);
    if (in_scope) {
      it = ledger.hashes.erase(it);
    } else {
      ++it;
    }
  }
}

bool publish_staged_with_backup(const std::filesystem::path& staged_path, const std::filesystem::path& target_path,
                                std::vector<PublishedBackup>& published, std::string& error) {
  std::error_code status;
  const bool existed = std::filesystem::exists(target_path, status);
  auto target_copy = target_path;
  std::filesystem::path backup_path;
  if (existed) {
    backup_path = target_path;
    backup_path += ".backup";
  }
  published.reserve(published.size() + 1);
  if (existed) {
    std::filesystem::rename(target_path, backup_path, status);
    if (status) {
      error = "backing up the tile failed: " + status.message();
      return false;
    }
  }
  std::filesystem::rename(staged_path, target_path, status);
  if (status) {
    error = "replacing the tile failed: " + status.message();
    if (existed) {
      std::error_code restore;
      std::filesystem::rename(backup_path, target_path, restore);
      if (restore) error += "; rollback failed for " + fo4::io::utf8(target_path.filename()) + ": " + restore.message();
    }
    return false;
  }
  published.push_back(PublishedBackup{std::move(target_copy), std::move(backup_path), existed});
  return true;
}

bool rollback_published_files(const std::vector<PublishedBackup>& published, std::string& error) noexcept {
  bool all_restored = true;
  bool append_error = true;
  for (auto it = published.rbegin(); it != published.rend(); ++it) {
    std::error_code status;
    if (it->had_backup) {
      std::filesystem::rename(it->backup_path, it->target_path, status);
    } else {
      std::filesystem::remove(it->target_path, status);
    }
    if (status) {
      all_restored = false;
      if (append_error) {
        try {
          error += "; rollback failed for " + fo4::io::utf8(it->target_path.filename()) + ": " + status.message();
        } catch (...) {
          append_error = false;
          std::fputs("lod object rollback failed: diagnostic message truncated\n", stderr);
        }
      }
    }
  }
  return all_restored;
}

void remove_backup_files(const std::vector<PublishedBackup>& published) noexcept {
  std::error_code status;
  for (const auto& entry : published) {
    if (entry.had_backup) std::filesystem::remove(entry.backup_path, status);
  }
}

bool remove_target_with_backup(const std::filesystem::path& target_path, std::vector<PublishedBackup>& published,
                               std::string& error) {
  std::error_code status;
  if (!std::filesystem::exists(target_path, status)) {
    if (status) {
      error = "checking obsolete tile failed: " + status.message();
      return false;
    }
    return true;
  }
  auto target_copy = target_path;
  auto backup_path = target_path;
  backup_path += ".backup";
  published.reserve(published.size() + 1);
  std::filesystem::rename(target_path, backup_path, status);
  if (status) {
    error = "removing obsolete tile failed: " + status.message();
    return false;
  }
  published.push_back(PublishedBackup{std::move(target_copy), std::move(backup_path), true});
  return true;
}

void remove_obsolete_tile_variants(const std::map<std::string, std::vector<std::filesystem::path>>& discovered,
                                   const std::string& key, const std::filesystem::path& target) noexcept {
  const auto found = discovered.find(key);
  if (found == discovered.end()) return;
  for (const auto& variant : found->second) {
    std::error_code ec;
    if (variant != target && !std::filesystem::equivalent(variant, target, ec)) {
      std::filesystem::remove(variant, ec);
    }
  }
}

bool backup_remove_obsolete_tile_variants(const std::map<std::string, std::vector<std::filesystem::path>>& discovered,
                                          const std::string& key, const std::filesystem::path& target,
                                          std::vector<PublishedBackup>& published, std::string& error) {
  const auto found = discovered.find(key);
  if (found == discovered.end()) return true;
  for (const auto& variant : found->second) {
    std::error_code ec;
    if (variant != target && !std::filesystem::equivalent(variant, target, ec) &&
        !remove_target_with_backup(variant, published, error)) {
      return false;
    }
  }
  return true;
}

void add_dry_run_file(LodPathList& list, const std::filesystem::path& data_dir, const std::filesystem::path& file) {
  if (list.paths.size() >= k_lod_dry_run_path_cap) {
    list.truncated = true;
    return;
  }
  list.paths.push_back(fo4::io::generic_utf8(file.lexically_relative(data_dir)));
}

void add_dry_run_path(LodPathList& list, const std::filesystem::path& data_dir, const LodTile& tile) {
  add_dry_run_file(list, data_dir, lod_tile_local_path(data_dir, tile));
}

void append_path_list(std::string& json, std::string_view name, const LodPathList& list) {
  if (list.paths.empty()) return;
  json += ",\"";
  json.append(name);
  json += "\":[";
  for (std::size_t index = 0; index < list.paths.size(); ++index) {
    if (index != 0) json.push_back(',');
    json += json_quote(list.paths.at(index));
  }
  json.push_back(']');
  if (list.truncated) {
    json += ",\"";
    json.append(name);
    json += "Truncated\":true";
  }
}

std::string tile_row(const LodTile& tile, std::string_view state, std::size_t bytes, const std::string& error) {
  std::string row{"{\"world\":" + json_quote(tile.worldspace)};
  row += ",\"kind\":" + json_quote(lod_tile_kind_name(tile.kind));
  row += ",\"level\":" + std::to_string(tile.level);
  row += ",\"x\":" + std::to_string(tile.x);
  row += ",\"y\":" + std::to_string(tile.y);
  row += ",\"status\":" + json_quote(state);
  row += ",\"bytes\":" + std::to_string(bytes);
  if (!error.empty()) row += ",\"error\":" + json_quote(error);
  row += '}';
  return row;
}

bool object_level_supported(std::int32_t level) {
  return level == 4 || level == 8 || level == 16 || level == 32;
}

std::vector<LodTile> object_tiles(const LodWorld& world, std::int32_t level,
                                  const LodCandidateCollection& candidates) {
  auto tiles = object_tile_origins(world.settings, level, candidates);
  for (auto& tile : tiles) tile.worldspace = world.name;
  return tiles;
}

namespace {

bool terrain_tile_has_content(const WorldTerrain& terrain, std::int32_t level, std::int32_t x, std::int32_t y) {
  for (std::int32_t cy = 0; cy < level; ++cy) {
    for (std::int32_t cx = 0; cx < level; ++cx) {
      const std::pair<std::int32_t, std::int32_t> key{x + cx, y + cy};
      if (terrain.land.has_land(key)) return true;
      if (terrain.water_heights.count(key) != 0) return true;
    }
  }
  return false;
}

}  // namespace

std::vector<LodTile> terrain_tiles(const LodWorld& world, const WorldTerrain& terrain) {
  std::vector<LodTile> tiles;
  const auto& settings = world.settings;
  for (std::int32_t level = settings.level_min; level <= settings.level_max;) {
    if (level <= 0) break;
    const auto steps = settings.stride / level;
    for (std::int32_t grid_y = 0; grid_y < steps; ++grid_y) {
      for (std::int32_t grid_x = 0; grid_x < steps; ++grid_x) {
        const auto x = static_cast<std::int32_t>(settings.southwest_x) + grid_x * level;
        const auto y = static_cast<std::int32_t>(settings.southwest_y) + grid_y * level;
        if (!terrain_tile_has_content(terrain, level, x, y)) continue;
        LodTile tile{world.name, level, x, y, LodTileKind::terrain};
        if (check_lod_tile_placement(settings, tile) != LodTilePlacement::ok) continue;
        tiles.push_back(std::move(tile));
      }
    }
    if (level > settings.level_max / 2) break;
    level *= 2;
  }
  return tiles;
}

}  // namespace fo4::lod


// --- merged from mesh_geometry.cpp ---
namespace fo4::lod {
namespace {

std::string lower_copy(std::string_view text) {
  std::string out{text};
  std::ranges::transform(out, out.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return out;
}

}  // namespace

// Constraint: a STAT model path may omit the folder, so the archive lookup must add the Meshes prefix here.
std::string mesh_asset_path(std::string_view mesh) {
  std::string path{mesh};
  std::ranges::replace(path, '/', '\\');
  if (lower_copy(path).rfind("meshes\\", 0) == 0) return path;
  return "Meshes\\" + path;
}

MeshMaterial shape_material(const fo4::nif::Shape& shape) {
  MeshMaterial out;
  // Invariant: measured vanilla lists diffuse at 0, normal at 1 and specular at 7, never specular at 2.
  if (shape.textures.size() > 0) out.textures[0] = shape.textures[0];
  if (shape.textures.size() > 1) out.textures[1] = shape.textures[1];
  if (shape.textures.size() > 7) out.textures[2] = shape.textures[7];
  return out;
}

// Constraint: a shape's own alpha property and lighting shader give the source values; unreadable blocks give none.
void fill_source_values(const fo4::nif::NifFile& nif, const fo4::nif::Shape& shape, MeshMaterial& out) {
  try {
    const auto& blocks = nif.blocks();
    if (shape.alpha_ref >= 0 && static_cast<std::size_t>(shape.alpha_ref) < blocks.size() &&
        blocks[static_cast<std::size_t>(shape.alpha_ref)].type == "NiAlphaProperty") {
      out.alpha_threshold = fo4::nif::read_alpha(nif, static_cast<std::uint32_t>(shape.alpha_ref)).threshold;
    }
    if (shape.shader_ref >= 0 && static_cast<std::size_t>(shape.shader_ref) < blocks.size() &&
        blocks[static_cast<std::size_t>(shape.shader_ref)].type == "BSLightingShaderProperty") {
      const auto lighting = fo4::nif::read_lighting_shader(nif, static_cast<std::uint32_t>(shape.shader_ref));
      if (lighting.has_backlight) out.backlight_power = lighting.backlight_power;
    }
  } catch (const std::bad_alloc&) {
    throw;
  } catch (const std::exception&) {
    out.alpha_threshold.reset();
    out.backlight_power.reset();
  }
}

std::optional<MeshMaterial> read_material_textures(const archive::AssetResolver& assets, std::string_view path) {
  try {
    const auto location = assets.locate(std::string{path});
    if (!location.has_value()) return std::nullopt;
    const auto file = material::read_material_file(assets.read(*location));
    MeshMaterial out;
    out.alpha_test = material::get_field<bool>(file, "AlphaTest").value_or(false);
    if (out.alpha_test) out.alpha_threshold = material::get_field<std::uint8_t>(file, "AlphaTestRef");
    out.backlight_power = material::get_field<float>(file, "BackLightPower");
    const std::array<std::string_view, 3> names{"DiffuseTexture", "NormalTexture", "SmoothSpecTexture"};
    for (std::size_t index = 0; index < names.size(); ++index) {
      if (const auto value = material::get_field<std::string>(file, names[index])) {
        out.textures[index] = std::string{material::text(*value)};
      }
    }
    return out;
  } catch (const std::bad_alloc&) {
    throw;
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

MeshGeometryReader::MeshGeometryReader(const archive::AssetResolver& assets) : assets_(assets) {}

const fo4::nif::NifFile* MeshGeometryReader::nif(std::string_view mesh) {
  const auto found = nifs_.find(mesh_asset_path(mesh));
  return found == nifs_.end() ? nullptr : found->second.get();
}

std::optional<std::pair<std::string, MeshMaterial>> MeshGeometryReader::swapped_material(
    std::string_view material, const std::vector<std::pair<std::string, std::string>>& swaps) {
  if (swaps.empty() || material.empty()) return std::nullopt;
  const auto name = lower_copy(lod_data_folder_path(material, "Materials"));
  for (const auto& swap : swaps) {
    if (lower_copy(lod_data_folder_path(swap.first, "Materials")) != name) continue;
    const auto path = lod_data_folder_path(swap.second, "Materials");
    const auto key = lower_copy(path);
    auto found = swapped_.find(key);
    if (found == swapped_.end()) {
      found = swapped_.emplace(key, read_material_textures(assets_, path)).first;
    }
    if (!found->second) return std::nullopt;
    return std::make_pair(path, *found->second);
  }
  return std::nullopt;
}

const std::optional<std::vector<ResolvedMeshShape>>& MeshGeometryReader::read(std::string_view mesh) {
  const auto path = mesh_asset_path(mesh);
  const auto found = parsed_.find(path);
  if (found != parsed_.end()) return found->second;
  auto& slot = parsed_[path];
  const auto location = assets_.locate(path);
  if (!location.has_value()) return slot;
  try {
    const auto bytes = assets_.read(*location);
    auto parsed = fo4::nif::read_nif(bytes);
    std::vector<ResolvedMeshShape> shapes;
    for (const auto& shape : fo4::nif::read_shapes(parsed)) {
      ResolvedMeshShape resolved;
      resolved.shape = shape;
      resolved.material.textures = shape_material(shape).textures;
      fill_source_values(parsed, shape, resolved.material);
      // Invariant: a shape's .bgsm textures and alpha test win over the mesh's own, resolved through the Materials folder.
      if (!shape.material.empty() && lower_copy(shape.material).ends_with(".bgsm")) {
        const auto override_material =
            read_material_textures(assets_, lod_data_folder_path(shape.material, "Materials"));
        if (override_material.has_value()) {
          resolved.material.alpha_test = override_material->alpha_test;
          resolved.material.textures = override_material->textures;
          if (override_material->alpha_threshold) resolved.material.alpha_threshold = override_material->alpha_threshold;
          if (override_material->backlight_power) resolved.material.backlight_power = override_material->backlight_power;
        }
      }
      shapes.push_back(std::move(resolved));
    }
    nifs_[path] = std::make_shared<const fo4::nif::NifFile>(std::move(parsed));
    slot = std::move(shapes);
  } catch (const std::bad_alloc&) {
    throw;
  } catch (const std::exception&) {
    slot.reset();
  }
  return slot;
}

}  // namespace fo4::lod

