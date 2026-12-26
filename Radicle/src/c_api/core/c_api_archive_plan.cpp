#include "fo4/c_api_archive_ops.h"

#include "c_api_env_internal.hpp"

#include "fo4/archive/asset_category.hpp"
#include "fo4/archive/ba2_mod_export.hpp"
#include "fo4/asset_pipeline/asset_collect.hpp"
#include "fo4/asset_pipeline/pbr_upgrade.hpp"
#include "fo4/io/path_text.hpp"

#include <nlohmann/json.hpp>

#include <cctype>
#include <filesystem>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// --- c_api_archive_plan.cpp ---
namespace {

using namespace radicle_c_detail;
using nlohmann::json;
namespace archive = fo4::archive;

constexpr CopyMessages k_copy_messages{"out_utf8 and out_size are required", "failed to allocate the archive result"};

std::string trimmed(std::string value) {
  while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) value.erase(value.begin());
  while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) value.pop_back();
  return value;
}

radicle_status fail_op(const archive::Ba2OpError& error) {
  radicle_status status = RADICLE_STATUS_INVALID_ARGUMENT;
  if (error.code == "SourceMissing" || error.code == "ModSourceMissing") {
    status = RADICLE_STATUS_NOT_FOUND;
  } else if (error.code == "ModExportFailed" || error.code == "SourceReadFailed") {
    status = RADICLE_STATUS_IO_ERROR;
  }
  return fail(status, (error.code + ": " + error.message).c_str());
}

radicle_status copy_json(const json& value, uint8_t** out_json, size_t* out_size) {
  const auto text = value.dump();
  return copy_out_bytes(std::string_view{text}, out_json, out_size, k_copy_messages);
}

std::string text_of(const json& object, const char* key) {
  return object.value(key, std::string{});
}

std::int64_t whole_number_of(const json& request, const std::string& key, std::int64_t max) {
  if (!request.contains(key)) return 0;
  const auto& value = request.at(key);
  if (!value.is_number_integer()) throw std::invalid_argument(key + " must be an integer");
  const auto number = value.get<std::int64_t>();
  if (number < 0 || number > max) throw std::invalid_argument(key + " is out of range");
  return number;
}

json rows_of(const json& request, const std::string& key) {
  if (!request.contains(key)) return json::array();
  const auto& rows = request.at(key);
  if (!rows.is_array()) throw std::invalid_argument(key + " must be an array");
  return rows;
}

archive::Ba2PackSettings settings_of(const json& request) {
  archive::Ba2PackSettings settings;
  settings.version = static_cast<std::uint32_t>(whole_number_of(request, "version", 0xFFFFFFFFll));
  settings.compression = request.value("compressionMode", std::string{"perType"});
  settings.compress = request.value("compress", true);
  settings.share_data = request.value("shareData", false);
  settings.split_mb = static_cast<std::uint64_t>(
      whole_number_of(request, "splitMb", std::numeric_limits<std::int64_t>::max()));
  return settings;
}

// Requires request to be a JSON object; throws json::exception on a wrongly typed field and std::invalid_argument on a bad format.
archive::ModExportRequest export_request_of(const json& request) {
  if (!request.is_object()) throw std::invalid_argument("the mod export request must be a JSON object");
  archive::ModExportRequest out;
  out.mod_name = trimmed(text_of(request, "modName"));
  const auto format = trimmed(text_of(request, "format"));
  std::string lowered = format;
  for (auto& ch : lowered) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  if (!lowered.empty() && lowered != "ba2" && lowered != "loose") {
    throw std::invalid_argument("format must be ba2 or loose, got " + format);
  }
  out.loose = lowered == "loose";
  out.overwrite = request.value("overwrite", false);
  out.output_dir = fo4::io::from_utf8(text_of(request, "outputDir"));
  out.settings = settings_of(request);
  for (const auto& row : rows_of(request, "plugins")) {
    out.plugins.push_back({trimmed(text_of(row, "name")), fo4::io::from_utf8(text_of(row, "sourcePath"))});
  }
  for (const auto& row : rows_of(request, "assets")) {
    out.assets.push_back({fo4::io::from_utf8(text_of(row, "sourcePath")), text_of(row, "relativePath")});
  }
  return out;
}

radicle_ba2_compression c_compression(archive::Ba2Compression compression) {
  if (compression == archive::Ba2Compression::deflate) return RADICLE_BA2_COMPRESS_DEFLATE;
  return compression == archive::Ba2Compression::stored ? RADICLE_BA2_COMPRESS_STORED : RADICLE_BA2_COMPRESS_AUTO;
}

json options_json(const archive::Ba2PackPolicy& policy) {
  const auto compression = c_compression(policy.file_compression);
  return json{{"version", policy.options.version},
              {"compress", policy.options.compress},
              {"shareData", policy.options.share_data},
              {"splitBytes", policy.options.split_bytes},
              {"fileCompression", compression == RADICLE_BA2_COMPRESS_DEFLATE  ? "deflate"
                                  : compression == RADICLE_BA2_COMPRESS_STORED ? "stored"
                                                                               : "auto"}};
}

json plan_json(const archive::ModExportPlan& plan) {
  json copies = json::array();
  for (const auto& copy : plan.copies) {
    copies.push_back({{"source", fo4::io::utf8(copy.source)}, {"dest", fo4::io::utf8(copy.dest)}, {"kind", copy.kind}});
  }
  json archives = json::array();
  for (const auto& entry : plan.archives) {
    json files = json::array();
    for (const auto& file : entry.files) {
      files.push_back({{"sourcePath", fo4::io::utf8(file.source_path)}, {"relativePath", file.relative_path}});
    }
    archives.push_back({{"kind", entry.kind},
                        {"textures", entry.textures},
                        {"path", fo4::io::utf8(entry.path)},
                        {"fileCount", entry.files.size()},
                        {"files", std::move(files)}});
  }
  return json{{"ok", true},
              {"modName", plan.mod_name},
              {"format", plan.loose ? "loose" : "ba2"},
              {"outputDir", fo4::io::utf8(plan.output_dir)},
              {"pluginCount", plan.plugin_count},
              {"copies", std::move(copies)},
              {"archives", std::move(archives)},
              {"options", options_json(plan.policy)}};
}

json result_json(const archive::ModExportResult& result) {
  json written = json::array();
  for (const auto& row : result.written) {
    written.push_back({{"path", fo4::io::utf8(row.path)},
                       {"kind", row.kind},
                       {"bytes", row.bytes},
                       {"entries", row.entries},
                       {"sharedChunks", row.shared_chunks},
                       {"sharedBytes", row.shared_bytes}});
  }
  auto out = plan_json(result.plan);
  out["looseFileCount"] = result.loose_file_count;
  out["totalBytes"] = result.total_bytes;
  out["sharedBytes"] = result.shared_bytes;
  out["writtenFiles"] = std::move(written);
  return out;
}

template <typename Fn>
radicle_status with_export_request(const char* request_json, uint8_t** out_json, size_t* out_size, const char* what,
                                   Fn&& run) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!all_present(request_json, out_json, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "request_json, out_json and out_size are required");
  }
  return guard_exceptions(what, [&]() -> radicle_status {
    try {
      return run(export_request_of(json::parse(request_json)));
    } catch (const json::exception& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

}  // namespace

extern "C" {

radicle_status radicle_ba2_resolve_pack_options(const radicle_ba2_pack_settings* settings,
                                                radicle_ba2_pack_options* out_options,
                                                radicle_ba2_compression* out_file_compression) {
  clear_error();
  if (out_options != nullptr) *out_options = {};
  if (out_file_compression != nullptr) *out_file_compression = RADICLE_BA2_COMPRESS_AUTO;
  if (!all_present(settings, out_options, out_file_compression) ||
      (settings->kind != RADICLE_BA2_GENERAL && settings->kind != RADICLE_BA2_TEXTURE)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a known kind, settings, out_options and out_file_compression are required");
  }
  return guard_exceptions("unknown exception while resolving BA2 pack options", [&]() -> radicle_status {
    archive::Ba2PackSettings pack;
    pack.version = settings->version;
    pack.compression = settings->compression_mode != nullptr ? settings->compression_mode : "";
    pack.compress = settings->compress != 0;
    pack.share_data = settings->share_data != 0;
    pack.split_mb = settings->split_mb;
    const auto policy = archive::resolve_ba2_pack_policy(
        settings->kind == RADICLE_BA2_TEXTURE ? archive::Ba2Kind::texture : archive::Ba2Kind::general, pack);
    if (!policy) return fail_op(policy.error());
    *out_options = {settings->kind, policy->options.version, policy->options.compress ? 1 : 0,
                    policy->options.share_data ? 1 : 0, policy->options.split_bytes};
    *out_file_compression = c_compression(policy->file_compression);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ba2_split_path(const char* base_path, size_t part_index, uint8_t** out_utf8, size_t* out_size) {
  clear_error();
  zero_outs(out_utf8, out_size);
  if (!all_present(base_path, out_utf8, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "base_path, out_utf8 and out_size are required");
  }
  return guard_exceptions("unknown exception while naming a BA2 part", [&] {
    const auto part = archive::ba2_split_path(fo4::io::from_utf8(base_path), part_index);
    return copy_out_bytes(std::string_view{fo4::io::utf8(part)}, out_utf8, out_size, k_copy_messages);
  });
}

radicle_status radicle_ba2_path_matches(const char* path, const char* filter, const char* mode, int32_t* out_matches) {
  clear_error();
  if (out_matches != nullptr) *out_matches = 0;
  if (!all_present(path, out_matches)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path and out_matches are required");
  return guard_exceptions("unknown exception while matching an archive path", [&] {
    *out_matches = archive::ba2_path_matches(path, filter != nullptr ? filter : "", mode != nullptr ? mode : "") ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ba2_filter_entries(const radicle_ba2* ba2, const char* filter, const char* mode, size_t limit,
                                          uint8_t** out_json, size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!all_present(ba2, out_json, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ba2, out_json and out_size are required");
  }
  return guard_exceptions("unknown exception while filtering BA2 entries", [&] {
    const auto& reader = *reinterpret_cast<const archive::Ba2Reader*>(ba2);
    const archive::Ba2PathMatcher matcher(filter != nullptr ? filter : "", mode != nullptr ? mode : "");
    json indices = json::array();
    size_t total = 0;
    const auto& entries = reader.entries();
    for (size_t index = 0; index < entries.size(); ++index) {
      if (!matcher.matches(entries[index].path)) continue;
      if (indices.size() < limit) indices.push_back(index);
      ++total;
    }
    return copy_json(json{{"total", total}, {"indices", std::move(indices)}}, out_json, out_size);
  });
}

radicle_status radicle_ba2_collect_pack_sources(const char* sources_json, const char* root, uint8_t** out_json,
                                                size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!all_present(sources_json, out_json, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "sources_json, out_json and out_size are required");
  }
  return guard_exceptions("unknown exception while collecting pack sources", [&]() -> radicle_status {
    try {
      const auto parsed = json::parse(sources_json);
      if (!parsed.is_array()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "sources_json must be an array of paths");
      std::vector<std::filesystem::path> sources;
      for (const auto& row : parsed) sources.push_back(fo4::io::from_utf8(row.get<std::string>()));
      const auto files = archive::collect_ba2_pack_sources(
          sources, root != nullptr ? fo4::io::from_utf8(root) : std::filesystem::path{});
      if (!files) return fail_op(files.error());
      json rows = json::array();
      for (const auto& file : *files) {
        rows.push_back({{"sourcePath", fo4::io::utf8(file.source_path)}, {"relativePath", file.relative_path}});
      }
      return copy_json(rows, out_json, out_size);
    } catch (const json::exception& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

radicle_status radicle_ba2_plan_mod_export(const char* request_json, uint8_t** out_json, size_t* out_size) {
  return with_export_request(request_json, out_json, out_size, "unknown exception while planning a mod export",
                             [&](const archive::ModExportRequest& request) {
                               const auto plan = archive::plan_mod_export(request);
                               if (!plan) return fail_op(plan.error());
                               return copy_json(plan_json(*plan), out_json, out_size);
                             });
}

radicle_status radicle_ba2_run_mod_export(const char* request_json, uint8_t** out_json, size_t* out_size) {
  return with_export_request(request_json, out_json, out_size, "unknown exception while running a mod export",
                             [&](const archive::ModExportRequest& request) {
                               const auto result = archive::run_mod_export(request);
                               if (!result) return fail_op(result.error());
                               radicle_status status = RADICLE_STATUS_OK;
                               try {
                                 status = copy_json(result_json(*result), out_json, out_size);
                               } catch (...) {
                                 archive::discard_mod_export(*result);
                                 throw;
                               }
                               if (status != RADICLE_STATUS_OK) archive::discard_mod_export(*result);
                               return status;
                             });
}

radicle_status radicle_asset_categories(uint8_t** out_json, size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!all_present(out_json, out_size)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_json and out_size are required");
  return guard_exceptions("unknown exception while listing asset categories", [&] {
    json rows = json::array();
    for (const auto category : archive::asset_categories()) rows.push_back(std::string(category));
    return copy_json(rows, out_json, out_size);
  });
}

radicle_status radicle_asset_classify_path(const char* relative_path, const char** out_category) {
  clear_error();
  if (out_category != nullptr) *out_category = nullptr;
  if (!all_present(relative_path, out_category)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "relative_path and out_category are required");
  }
  return guard_exceptions("unknown exception while classifying an asset path", [&] {
    *out_category = archive::classify_asset_path(relative_path).data();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_asset_optimize_folder(const char* request_json, uint8_t** out_json, size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!all_present(request_json, out_json, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "request_json, out_json and out_size are required");
  }
  return guard_exceptions("unknown exception while optimizing a folder", [&]() -> radicle_status {
    try {
      const auto request = json::parse(request_json);
      archive::OptimizeOptions options;
      options.nif = request.value("nif", true);
      options.dds = request.value("dds", true);
      options.compress_textures = request.value("compressTextures", false);
      options.apply = request.value("apply", false);
      const auto report = archive::optimize_folder(fo4::io::from_utf8(text_of(request, "inputDir")),
                                                   fo4::io::from_utf8(text_of(request, "outputDir")), options);
      json items = json::array();
      for (const auto& item : report.items) {
        items.push_back({{"path", item.path},
                         {"kind", item.kind},
                         {"action", std::string(archive::optimize_action_name(item.action))},
                         {"detail", item.detail},
                         {"checks", item.checks},
                         {"written", item.written}});
      }
      const json reply{{"nifFiles", report.nif_files}, {"ddsFiles", report.dds_files},
                       {"changed", report.changed},    {"written", report.written},
                       {"failed", report.failed},      {"warnings", report.warnings},
                       {"items", std::move(items)}};
      // Invariant: warnings carry system messages in the ANSI code page; a strict dump would throw after files were written.
      const auto text = reply.dump(-1, ' ', false, json::error_handler_t::replace);
      return copy_out_bytes(std::string_view{text}, out_json, out_size, k_copy_messages);
    } catch (const json::exception& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

radicle_status radicle_asset_pbr_upgrade(const char* request_json, uint8_t** out_json, size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!all_present(request_json, out_json, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "request_json, out_json and out_size are required");
  }
  return guard_exceptions("unknown exception while upgrading assets to PBR", [&]() -> radicle_status {
    try {
      const auto request = json::parse(request_json);
      archive::PbrUpgradeRequest options;
      for (const auto& path : request.at("inputs")) {
        options.inputs.push_back(fo4::io::from_utf8(path.get<std::string>()));
      }
      for (const auto& path : request.value("dataFolders", json::array())) {
        options.data_folders.push_back(fo4::io::from_utf8(path.get<std::string>()));
      }
      options.output = fo4::io::from_utf8(text_of(request, "output"));
      options.dry_run = request.value("dryRun", true);
      options.overwrite = request.value("overwrite", false);
      const auto report = archive::upgrade_to_pbr(options);
      std::map<std::string_view, std::size_t> counts;
      json items = json::array();
      for (const auto& item : report.items) {
        const auto status = archive::pbr_status_name(item.status);
        ++counts[status];
        items.push_back({{"source", item.source},
                         {"status", std::string(status)},
                         {"detail", item.detail},
                         {"outputs", item.outputs}});
      }
      const json reply{{"dryRun", options.dry_run},    {"found", report.items.size()},
                       {"ready", counts["ready"]},     {"upgraded", counts["upgraded"]},
                       {"skipped", counts["skipped"]}, {"failed", counts["failed"]},
                       {"warnings", report.warnings},  {"items", std::move(items)}};
      // Invariant: details carry system messages in the ANSI code page; a strict dump would throw after files were written.
      const auto text = reply.dump(-1, ' ', false, json::error_handler_t::replace);
      return copy_out_bytes(std::string_view{text}, out_json, out_size, k_copy_messages);
    } catch (const json::exception& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

}
