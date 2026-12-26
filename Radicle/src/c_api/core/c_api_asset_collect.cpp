#include "fo4/c_api_archive_ops.h"

#include "c_api_env_internal.hpp"

#include "fo4/asset_pipeline/asset_collect.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

// --- c_api_asset_collect.cpp ---
namespace {

using namespace radicle_c_detail;
using nlohmann::json;
namespace archive = fo4::archive;
namespace fs = std::filesystem;

constexpr std::size_t k_records_per_row = 5;

using RecordsByPath = std::map<std::string, std::vector<std::string>>;

struct CappedRows {
  std::size_t limit{0};
  std::size_t total{0};
  json rows = json::array();

  void add(json row) {
    ++total;
    if (rows.size() < limit) rows.push_back(std::move(row));
  }
  bool truncated() const { return total > rows.size(); }
};

std::vector<fs::path> paths_of(const json& request, const char* key) {
  std::vector<fs::path> out;
  for (const auto& row : request.value(key, json::array())) out.push_back(fo4::io::from_utf8(row.get<std::string>()));
  return out;
}

// Invariant: a plugin folder that is not already a root is searched first, with the archives the plugin loads from it last.
archive::AssetOpenResult open_collect_resolver(const json& request, const fs::path& folder, const std::string& plugin) {
  auto roots = paths_of(request, "roots");
  auto archives = paths_of(request, "archives");
  std::error_code ec;
  const bool known = folder.empty() || std::any_of(roots.begin(), roots.end(), [&](const fs::path& root) {
    return fs::equivalent(root, folder, ec);
  });
  if (!known) {
    roots.insert(roots.begin(), folder);
    const std::vector<std::string> own{plugin};
    for (auto& path : archive::archive_load_order(folder, {}, own)) archives.push_back(std::move(path));
  }
  return archive::AssetResolver::open_roots(roots, archives, archive::ArchiveFailurePolicy::skip);
}

RecordsByPath referenced_assets(const fo4::Plugin& plugin, std::vector<std::string>& warnings) {
  RecordsByPath by_path;
  for (const auto& reference : archive::collect_asset_references(plugin)) {
    by_path[reference.path].push_back(reference.record.to_string());
  }
  auto scan = archive::collect_script_references(plugin);
  for (const auto& reference : scan.references) by_path[reference.path].push_back(reference.record.to_string());
  warnings = std::move(scan.warnings);
  return by_path;
}

std::size_t native_record_count(const fo4::Plugin& plugin) {
  const auto tes4 = fo4::Signature::from_string("TES4");
  std::size_t count = 0;
  for (const auto* record : fo4::collect_records(plugin)) {
    if (record->header.signature != tes4 && record->form_key.owner() == plugin.key) ++count;
  }
  return count;
}

json missing_row(const archive::CollectedAsset& asset, const RecordsByPath& by_path) {
  json shown = json::array();
  std::size_t count = 0;
  if (const auto found = by_path.find(asset.path); found != by_path.end()) {
    count = found->second.size();
    for (std::size_t index = 0; index < std::min(count, k_records_per_row); ++index) shown.push_back(found->second[index]);
  }
  return {{"path", asset.data_path}, {"records", std::move(shown)}, {"recordCount", count},
          {"discovered", asset.discovered}};
}

json collect_report(const archive::AssetCollection& collection, const RecordsByPath& by_path,
                    const std::string& voice_prefix, std::size_t limit) {
  CappedRows missing{limit};
  CappedRows unpackable{limit};
  CappedRows unusable{limit};
  CappedRows outside{limit};
  std::array<std::size_t, 5> per_fate{};
  std::size_t discovered = 0;
  std::size_t scripts = 0;
  std::size_t voice_files = 0;
  std::size_t texture_entries = 0;
  json pack = json::array();
  for (const auto& asset : collection.assets) {
    ++per_fate[static_cast<std::size_t>(asset.fate)];
    if (asset.discovered) ++discovered;
    if (asset.data_path.ends_with(".pex")) ++scripts;
    if (asset.data_path.starts_with(voice_prefix)) ++voice_files;
    if (asset.packable()) {
      if (asset.data_path.ends_with(".dds")) ++texture_entries;
      pack.push_back({{"sourcePath", fo4::io::utf8(asset.location.loose_path)}, {"relativePath", asset.data_path}});
    } else if (asset.fate == archive::AssetFate::missing) {
      missing.add(missing_row(asset, by_path));
    } else if (asset.fate == archive::AssetFate::unpackable) {
      unpackable.add({{"path", asset.data_path}, {"reason", asset.detail}});
    } else if (asset.fate == archive::AssetFate::unusable) {
      unusable.add(asset.path);
    } else if (asset.fate == archive::AssetFate::loose) {
      outside.add({{"path", asset.data_path}, {"source", fo4::io::utf8(asset.location.loose_path)}});
    }
  }
  const auto count = [&](archive::AssetFate fate) { return per_fate[static_cast<std::size_t>(fate)]; };
  const auto main_entries = pack.size() - texture_entries;
  return json{{"total", collection.assets.size()},
              {"discovered", discovered},
              {"scripts", scripts},
              {"voiceFiles", voice_files},
              {"packable", pack.size()},
              {"loose", count(archive::AssetFate::loose)},
              {"archive", count(archive::AssetFate::archive)},
              {"missing", missing.total},
              {"unpackable", unpackable.total},
              {"unusable", unusable.total},
              {"outsidePluginFolder", outside.total},
              {"truncated", missing.truncated() || unpackable.truncated() || unusable.truncated() || outside.truncated()},
              {"missingAssets", std::move(missing.rows)},
              {"unpackableAssets", std::move(unpackable.rows)},
              {"unusablePaths", std::move(unusable.rows)},
              {"outsideAssets", std::move(outside.rows)},
              {"mainArchive", {{"entries", main_entries}}},
              {"textureArchive", {{"entries", texture_entries}}},
              {"pack", std::move(pack)}};
}

radicle_status collect_plugin(const fo4::Plugin& plugin, const json& request, uint8_t** out_json, size_t* out_size) {
  const std::string name{plugin.key.filename()};
  const auto folder = fo4::io::from_utf8(request.value("pluginFolder", std::string{}));
  const bool include_other_roots = request.value("includeOtherRoots", false);
  if (folder.empty() && !include_other_roots) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "PluginFolderUnknown: without the plugin's folder its own files cannot be told apart");
  }
  const auto opened = open_collect_resolver(request, folder, name);

  std::vector<std::string> script_warnings;
  const auto by_path = referenced_assets(plugin, script_warnings);
  std::vector<std::string> paths;
  for (const auto& entry : by_path) paths.push_back(entry.first);

  archive::AssetCollectOptions options;
  if (!include_other_roots) options.scope_root = folder;
  options.folders.push_back(archive::plugin_voice_folder(name));
  const auto collection = archive::collect_assets(paths, opened.resolver, options);

  const auto limit = request.value("limit", std::size_t{200});
  auto report = collect_report(collection, by_path, options.folders.front() + "/", limit);
  auto warnings = collection.warnings;
  warnings.insert(warnings.end(), script_warnings.begin(), script_warnings.end());
  auto mod_name = request.value("modName", std::string{});
  if (mod_name.empty()) mod_name = fo4::io::utf8(fo4::io::from_utf8(name).stem());
  report["plugin"] = name;
  report["nativeRecords"] = native_record_count(plugin);
  report["referenced"] = paths.size();
  report["warnings"] = warnings;
  report["skippedArchives"] = opened.failures.size();
  report["modName"] = mod_name;
  report["mainArchive"]["name"] = mod_name + " - Main.ba2";
  report["textureArchive"]["name"] = mod_name + " - Textures.ba2";
  if (request.value("roots", json::array()).empty() && request.value("archives", json::array()).empty()) {
    report["note"] = "No data roots are known; only the plugin's own folder was searched, so assets served by "
                     "the game or other mods are listed as missing. Load a modlist or set a Data folder.";
  }
  const auto text = report.dump();
  return copy_out_bytes(std::string_view{text}, out_json, out_size,
                        {"out_json and out_size are required", "failed to allocate the collect report"});
}

}  // namespace

extern "C" {

radicle_status radicle_asset_collect_plugin(const radicle_plugin* plugin,
                                            const char* request_json,
                                            uint8_t** out_json,
                                            size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!all_present(plugin, request_json, out_json, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, request_json, out_json and out_size are required");
  }
  return guard_exceptions("unknown exception while collecting plugin assets", [&]() -> radicle_status {
    try {
      return collect_plugin(plugin->value, json::parse(request_json), out_json, out_size);
    } catch (const json::exception& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

}  // extern "C"
