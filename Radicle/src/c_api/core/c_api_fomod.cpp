#include "fo4/c_api_fomod.h"
#include "fo4/c_api_seq.h"
#include "fo4/c_api_save.h"
#include "fo4/c_api_loose_plugins.h"

#include "c_api_env_internal.hpp"

#include "fo4/fomod/fomod.hpp"
#include "fo4/seq/seq.hpp"
#include "fo4/save/save_file.hpp"
#include "fo4/plugin/maintenance.hpp"

#include <system_error>
#include <nlohmann/json.hpp>
#include <fstream>
#include <iterator>

// --- c_api_fomod.cpp ---
namespace {

namespace fs = std::filesystem;
using nlohmann::json;
using namespace radicle_c_detail;

radicle_status copy_c_string(const std::string& text, char** out) {
  auto* buffer = static_cast<char*>(std::malloc(text.size() + 1u));
  if (buffer == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate FOMOD JSON string");
  std::memcpy(buffer, text.data(), text.size());
  buffer[text.size()] = '\0';
  *out = buffer;
  return RADICLE_STATUS_OK;
}

radicle_status map_fomod_error(const fo4::fomod::FomodError& error) {
  if (error.code == "NotFound" || error.code == "NotADirectory") return fail(RADICLE_STATUS_NOT_FOUND, error.message.c_str());
  if (error.code == "InvalidArgument" || error.code == "InvalidDocument" || error.code == "NothingToWrite") {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, error.message.c_str());
  }
  if (error.code == "XmlError" || error.code == "BadEncoding" || error.code == "XmlTooLarge") {
    return fail(RADICLE_STATUS_PARSE_ERROR, error.message.c_str());
  }
  return fail(RADICLE_STATUS_IO_ERROR, error.message.c_str());
}

json findings_json(const std::vector<fo4::fomod::Finding>& findings) {
  json out = json::array();
  for (const auto& finding : findings) out.push_back(fo4::fomod::to_json(finding));
  return out;
}

json counts_json(const std::vector<fo4::fomod::Finding>& findings) {
  const auto errors =
      std::ranges::count_if(findings, [](const fo4::fomod::Finding& f) { return f.severity == "error"; });
  return json{{"errors", errors}, {"warnings", static_cast<std::ptrdiff_t>(findings.size()) - errors}};
}

}  // namespace

extern "C" {

void radicle_fomod_string_free(char* text) { std::free(text); }

radicle_status radicle_fomod_read_folder_json(const char* mod_folder, char** out_json) {
  clear_error();
  if (!radicle_c_detail::all_present(mod_folder, out_json))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "mod_folder and out_json are required");
  *out_json = nullptr;
  return guard_io_exceptions("unknown exception while reading FOMOD folder", [&] {
    const auto folder = utf8_path(mod_folder);
    auto outcome = fo4::fomod::read_fomod_folder(folder);
    if (!outcome) return map_fomod_error(outcome.error());
    std::error_code ec;
    const json payload{{"folder", fo4::fomod::utf8_text(folder)},
                       {"infoPath", fo4::fomod::utf8_text(outcome->files.info_file)},
                       {"modulePath", fo4::fomod::utf8_text(outcome->files.module_file)},
                       {"infoExists", fs::is_regular_file(outcome->files.info_file, ec)},
                       {"moduleExists", fs::is_regular_file(outcome->files.module_file, ec)},
                       {"document", fo4::fomod::to_json(outcome->document)},
                       {"errors", outcome->errors},
                       {"notes", outcome->notes}};
    return copy_c_string(payload.dump(), out_json);
  });
}

radicle_status radicle_fomod_validate_json(const char* mod_folder, const char* document_json, char** out_json) {
  clear_error();
  if (!radicle_c_detail::all_present(mod_folder, out_json))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "mod_folder and out_json are required");
  *out_json = nullptr;
  return guard_io_exceptions("unknown exception while validating FOMOD", [&] {
    const auto folder = utf8_path(mod_folder);
    fo4::fomod::FomodDocument document;
    std::vector<std::string> errors;
    if (document_json != nullptr && document_json[0] != '\0') {
      auto parsed = fo4::fomod::document_from_json(json(std::string(document_json)));
      if (!parsed) return map_fomod_error(parsed.error());
      document = std::move(*parsed);
    } else {
      auto outcome = fo4::fomod::read_fomod_folder(folder);
      if (!outcome) return map_fomod_error(outcome.error());
      document = std::move(outcome->document);
      errors = std::move(outcome->errors);
    }
    const auto findings = fo4::fomod::validate_fomod(document, folder);
    const json payload{{"findings", findings_json(findings)},
                       {"counts", counts_json(findings)},
                       {"errors", errors}};
    return copy_c_string(payload.dump(), out_json);
  });
}

radicle_status radicle_fomod_write_folder_json(const char* mod_folder,  const char* document_json,  int32_t dry_run, 
    char** out_json) {
  clear_error();
  if (!radicle_c_detail::all_present(mod_folder, document_json, out_json))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "mod_folder, document_json and out_json are required");
  *out_json = nullptr;
  return guard_io_exceptions("unknown exception while writing FOMOD folder", [&] {
    const auto folder = utf8_path(mod_folder);
    auto document = fo4::fomod::document_from_json(json(std::string(document_json)));
    if (!document) return map_fomod_error(document.error());
    const bool dry = dry_run != 0;
    auto outcome = fo4::fomod::write_fomod_folder(folder, *document, dry);
    if (!outcome) return map_fomod_error(outcome.error());
    const auto findings = fo4::fomod::validate_fomod(*document, folder);
    json written = json::array();
    for (const auto& path : outcome->written) written.push_back(fo4::fomod::utf8_text(path));
    json backups = json::array();
    for (const auto& path : outcome->backups) backups.push_back(fo4::fomod::utf8_text(path));
    json payload{{"dryRun", dry},
                 {"written", std::move(written)},
                 {"backups", std::move(backups)},
                 {"findings", findings_json(findings)},
                 {"counts", counts_json(findings)}};
    if (dry) {
      payload["infoXml"] = outcome->info_xml;
      payload["moduleXml"] = outcome->module_xml;
    }
    return copy_c_string(payload.dump(), out_json);
  });
}

radicle_status radicle_fomod_list_directory_json(const char* mod_folder, const char* relative_path, char** out_json) {
  clear_error();
  if (!radicle_c_detail::all_present(mod_folder, out_json))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "mod_folder and out_json are required");
  *out_json = nullptr;
  return guard_io_exceptions("unknown exception while listing FOMOD directory", [&] {
    const auto folder = utf8_path(mod_folder);
    const std::string_view relative = relative_path != nullptr ? std::string_view(relative_path) : std::string_view{};
    auto listing = fo4::fomod::list_directory(folder, relative);
    if (!listing) return map_fomod_error(listing.error());
    json entries = json::array();
    for (const auto& row : listing->entries) {
      entries.push_back({{"name", row.name}, {"isDirectory", row.is_directory}, {"size", row.size}});
    }
    const json payload{{"relative", listing->relative},
                       {"entries", std::move(entries)},
                       {"truncated", listing->truncated}};
    return copy_c_string(payload.dump(), out_json);
  });
}

}  // extern "C"

// --- c_api_seq.cpp ---
struct radicle_seq {
  fo4::seq::SeqFile value;
};

namespace {

using namespace radicle_c_detail;

constexpr CopyMessages k_serialized_messages{"seq, out_bytes and out_size are required",
                                             "failed to allocate serialized bytes"};

}

extern "C" {

radicle_status radicle_seq_parse(const uint8_t* bytes, size_t size, radicle_seq** out_seq) {
  clear_error();
  if ((!bytes && size != 0) || !out_seq) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes and out_seq are required");

  *out_seq = nullptr;
  try {
    std::vector<std::uint8_t> input;
    if (size != 0) input.assign(bytes, bytes + size);
    auto handle = std::make_unique<radicle_seq>();
    handle->value = fo4::seq::SeqFile::fromBytes(input);
    *out_seq = handle.release();
    return RADICLE_STATUS_OK;
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while parsing .seq data");
  }
}

radicle_status radicle_seq_read_file(const char* path, radicle_seq** out_seq) {
  clear_error();
  if (!radicle_c_detail::all_present(path, out_seq)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path and out_seq are required");

  *out_seq = nullptr;
  try {
    std::ifstream stream(radicle_c_detail::utf8_path(path), std::ios::binary);
    if (!stream) return fail(RADICLE_STATUS_IO_ERROR, "failed to open the .seq file");

    const std::vector<char> raw((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    if (stream.bad()) return fail(RADICLE_STATUS_IO_ERROR, "failed to read the .seq file");
    const std::vector<std::uint8_t> bytes(raw.begin(), raw.end());
    return radicle_seq_parse(bytes.data(), bytes.size(), out_seq);
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_IO_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while reading .seq data");
  }
}

void radicle_seq_destroy(radicle_seq* seq) {
  radicle_c_detail::clear_error();
  delete seq;
}

radicle_status radicle_seq_write_bytes(const radicle_seq* seq, uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  if (!radicle_c_detail::all_present(seq, out_bytes, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "seq, out_bytes and out_size are required");

  radicle_c_detail::zero_outs(out_bytes, out_size);
  return guard_exceptions("unknown exception while serializing .seq data", [&] {
    return radicle_c_detail::copy_out_bytes(seq->value.toBytes(), out_bytes, out_size, k_serialized_messages);
  });
}

radicle_status radicle_seq_entry_count(const radicle_seq* seq, size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(seq, out_count)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "seq and out_count are required");
  *out_count = seq->value.entries.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_seq_entry_form_id(const radicle_seq* seq, size_t index, uint32_t* out_form_id) {
  clear_error();
  if (!radicle_c_detail::all_present(seq, out_form_id)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "seq and out_form_id are required");
  *out_form_id = 0;
  if (index >= seq->value.entries.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "entry index is out of range");
  *out_form_id = seq->value.entries[index].value();
  return RADICLE_STATUS_OK;
}

}

// --- c_api_save_markers.cpp ---
struct radicle_save_markers {
  std::vector<fo4::save::SavedMapMarker> value;
};

namespace {

using namespace radicle_c_detail;
using radicle_c_env_detail::guarded;

radicle_save_map_marker to_c(const fo4::save::SavedMapMarker& marker) {
  radicle_save_map_marker out{};
  out.form_id = marker.form_id;
  out.flags = marker.flags;
  out.visible = marker.visible() ? 1 : 0;
  out.can_travel_to = marker.can_travel_to() ? 1 : 0;
  out.discovered = marker.discovered() ? 1 : 0;
  return out;
}

}  // namespace

extern "C" {

radicle_status radicle_save_markers_open(const uint8_t* fos_bytes, size_t fos_size, radicle_save_markers** out) {
  clear_error();
  if (out != nullptr) *out = nullptr;
  if ((fos_bytes == nullptr && fos_size != 0) || out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "fos_bytes (unless fos_size is 0) and out are required");
  }
  return guarded("unknown exception while reading the save map markers", [&] {
    const auto bytes = radicle_c_detail::as_bytes(fos_bytes, fos_size);
    fo4::save::SaveFile save;
    std::string error;
    if (!fo4::save::parse_save_file_structure(bytes, save, error)) return fail(RADICLE_STATUS_PARSE_ERROR, error.c_str());
    auto handle = std::make_unique<radicle_save_markers>();
    handle->value = fo4::save::read_saved_map_markers(bytes, save);
    *out = handle.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_save_markers_count(const radicle_save_markers* markers, size_t* out_count) {
  clear_error();
  if (out_count != nullptr) *out_count = 0;
  if (!radicle_c_detail::all_present(markers, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "markers and out_count are required");
  *out_count = markers->value.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_save_markers_at(const radicle_save_markers* markers,  size_t index, 
    radicle_save_map_marker* out_marker) {
  clear_error();
  if (out_marker != nullptr) *out_marker = {};
  if (!radicle_c_detail::all_present(markers, out_marker))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "markers and out_marker are required");
  return guarded("unknown exception while reading a save map marker", [&] {
    if (index >= markers->value.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "marker index is out of range");
    *out_marker = to_c(markers->value[index]);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_save_markers_lookup(const radicle_save_markers* markers,  uint32_t form_id, 
    radicle_save_map_marker* out_marker,  int32_t* out_found) {
  clear_error();
  radicle_c_detail::zero_outs(out_marker, out_found);
  if (!radicle_c_detail::all_present(markers, out_marker, out_found))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "markers, out_marker and out_found are required");
  return guarded("unknown exception while looking up a save map marker", [&] {
    for (const auto& marker : markers->value) {
      if (marker.form_id != form_id) continue;
      *out_marker = to_c(marker);
      *out_found = 1;
      break;
    }
    return RADICLE_STATUS_OK;
  });
}

void radicle_save_markers_free(radicle_save_markers* markers) {
  clear_error();
  delete markers;
}

}  // namespace

// --- c_api_save.cpp ---
struct radicle_save_header {
  fo4::save::SaveHeader value;
  std::vector<std::byte> screenshot;
};

namespace {

using namespace radicle_c_detail;
using radicle_c_env_detail::guarded;

}  // namespace

extern "C" {

radicle_status radicle_save_header_parse(const uint8_t* bytes, size_t size, radicle_save_header** out) {
  clear_error();
  if (out != nullptr) *out = nullptr;
  if ((bytes == nullptr && size != 0) || out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes (unless size is 0) and out are required");
  }
  return guarded("unknown exception while parsing a save header", [&] {
    fo4::save::SaveHeader parsed;
    std::string error;
    const auto* first = reinterpret_cast<const std::byte*>(bytes);
    if (!fo4::save::parse_save_header(std::span<const std::byte>(first, size), parsed, error)) {
      return fail(RADICLE_STATUS_PARSE_ERROR, error.c_str());
    }
    auto handle = std::make_unique<radicle_save_header>();
    handle->screenshot.assign(parsed.screenshot.begin(), parsed.screenshot.end());
    parsed.screenshot = {};
    handle->value = std::move(parsed);
    *out = handle.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_save_header_get_info(const radicle_save_header* header, radicle_save_header_info* out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = {};
  if (header == nullptr || out_info == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "header and out_info are required");
  const auto& value = header->value;
  radicle_save_header_info info{};
  info.version = value.version;
  info.save_number = value.save_number;
  info.player_name = value.player_name.c_str();
  info.level = value.level;
  info.location = value.location.c_str();
  info.playtime = value.playtime.c_str();
  info.race = value.race.c_str();
  info.sex = value.sex;
  info.current_xp = value.current_xp;
  info.required_xp = value.required_xp;
  info.filetime = value.filetime;
  info.screenshot_width = value.screenshot_width;
  info.screenshot_height = value.screenshot_height;
  info.screenshot = header->screenshot.empty() ? nullptr : reinterpret_cast<const uint8_t*>(header->screenshot.data());
  info.screenshot_size = header->screenshot.size();
  info.form_version = value.form_version;
  info.game_version = value.game_version.c_str();
  info.plugin_count = value.plugins.size();
  info.light_plugin_count = value.light_plugins.size();
  *out_info = info;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_save_header_plugin(const radicle_save_header* header, radicle_plugin_kind kind, size_t index,
                                          const char** out_name) {
  clear_error();
  if (out_name != nullptr)
    *out_name = nullptr;
  if (header == nullptr || out_name == nullptr)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "header and out_name are required");
  return guarded("unknown exception while reading a save header plugin", [&] {
    const int plugin_kind = radicle_c_detail::enum_bits(kind);
    if (plugin_kind != RADICLE_PLUGIN_FULL && plugin_kind != RADICLE_PLUGIN_LIGHT) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "kind is not a plugin kind");
    }
    const auto& names = kind == RADICLE_PLUGIN_LIGHT ? header->value.light_plugins : header->value.plugins;
    if (index >= names.size())
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin index is out of range");
    *out_name = names[index].c_str();
    return RADICLE_STATUS_OK;
  });
}

void radicle_save_header_free(radicle_save_header* header) {
  clear_error();
  delete header;
}

}

// --- c_api_loose_plugins.cpp ---
struct radicle_loose_plugins {
  fo4::LoosePlugins value;
};

using namespace radicle_c_detail;

extern "C" {

radicle_status radicle_loose_plugins_create(radicle_loose_plugins** out_plugins) {
  clear_error();
  if (!out_plugins) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_plugins is required");
  *out_plugins = nullptr;
  return guard_exceptions("creating loose plugins failed", [&] {
    *out_plugins = new radicle_loose_plugins{};
    return RADICLE_STATUS_OK;
  });
}

void radicle_loose_plugins_destroy(radicle_loose_plugins* plugins) {
  clear_error();
  delete plugins;
}

radicle_status radicle_loose_plugins_replace(radicle_loose_plugins* plugins, const char* name, radicle_plugin* plugin) {
  clear_error();
  if (!plugins || !name || !*name || !plugin) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugins, name and plugin are required");
  return guard_exceptions("replacing loose plugin failed", [&] {
    plugins->value.replace(name, plugin->owner);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_loose_plugins_release(radicle_loose_plugins* plugins, const char* name) {
  clear_error();
  if (!plugins || !name || !*name) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugins and name are required");
  return guard_exceptions("releasing loose plugin failed", [&] {
    plugins->value.release(name);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_loose_plugins_set_editable(radicle_loose_plugins* plugins, const char* name, radicle_plugin* plugin) {
  clear_error();
  if (!plugins || !name || !*name) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugins and name are required");
  return guard_exceptions("setting editable plugin failed", [&] {
    plugins->value.set_editable(name, plugin ? plugin->owner : nullptr);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_loose_plugins_get(radicle_loose_plugins* plugins, const char* name, radicle_plugin** out_plugin) {
  clear_error();
  if (!plugins || !name || !*name || !out_plugin) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugins, name and out_plugin are required");
  *out_plugin = nullptr;
  return guard_exceptions("getting loose plugin failed", [&] {
    auto plugin = plugins->value.get(name);
    if (!plugin) return RADICLE_STATUS_NOT_FOUND;
    *out_plugin = new radicle_plugin(std::move(plugin));
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_loose_plugins_index(radicle_loose_plugins* plugins, const char* name) {
  clear_error();
  if (!plugins || !name || !*name) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugins and name are required");
  return guard_exceptions("indexing loose plugin failed", [&] {
    return plugins->value.index(name) ? RADICLE_STATUS_OK : RADICLE_STATUS_NOT_FOUND;
  });
}

radicle_status radicle_loose_plugins_has_index(radicle_loose_plugins* plugins, const char* name, int32_t* out_has_index) {
  clear_error();
  if (!plugins || !name || !*name || !out_has_index) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugins, name and out_has_index are required");
  return guard_exceptions("checking loose plugin index failed", [&] {
    *out_has_index = plugins->value.has_index(name) ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

}
