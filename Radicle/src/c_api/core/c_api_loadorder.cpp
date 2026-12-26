#include "fo4/c_api_loadorder.h"

#include "c_api_internal.hpp"
#include "fo4/core/exe_settings.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/loadorder/load_order_files.hpp"
#include "fo4/loadorder/mo2_profile.hpp"

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace {

using namespace radicle_c_detail;
using fo4::loadorder::AssembledLoadOrder;
using fo4::loadorder::OfficialTable;
using fo4::loadorder::PluginList;

bool known_table(const radicle_official_table& table) {
  const int bits = radicle_c_detail::enum_bits(table);
  return bits == RADICLE_OFFICIAL_TABLE_OG_NG || bits == RADICLE_OFFICIAL_TABLE_AE;
}

OfficialTable to_table(radicle_official_table table) {
  return table == RADICLE_OFFICIAL_TABLE_AE ? OfficialTable::ae : OfficialTable::og_ng;
}

std::string flag_text(bool value) {
  return value ? "1" : "0";
}

template <class Fn>
radicle_status guarded_io(const char* what, Fn&& fn) {
  try {
    return fn();
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_IO_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, what);
  }
}

void free_partial(char** strings, std::size_t count) {
  if (strings == nullptr) return;
  for (std::size_t i = 0; i < count; ++i) std::free(strings[i]);
  std::free(strings);
}

std::string profile_name(const fo4::loadorder::Mo2Instance& instance, const char* profile) {
  return profile == nullptr ? instance.selected_profile : std::string{profile};
}

}  // namespace

struct radicle_exe_settings {
  fo4::core::ExeSettings value;
};

extern "C" {

radicle_status radicle_exe_settings_load(const char* exe_path, radicle_exe_settings** out) {
  clear_error();
  if (out != nullptr) *out = nullptr;
  if (exe_path == nullptr || *exe_path == '\0' || out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "non-empty exe_path and out are required");
  }
  return guard_io_exceptions("unknown exception while reading the executable settings", [&] {
    auto parsed = fo4::core::ExeSettings::parse(fo4::io::read_binary_file(utf8_path(exe_path)));
    if (!parsed) return fail(RADICLE_STATUS_NOT_FOUND, "no engine settings in this file");
    *out = std::make_unique<radicle_exe_settings>(radicle_exe_settings{std::move(*parsed)}).release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_exe_settings_get(const radicle_exe_settings* settings,
                                        const char* name,
                                        radicle_exe_setting_type* out_type,
                                        double* out_number,
                                        const char** out_string) {
  clear_error();
  if (!all_present(settings, name, out_type, out_number, out_string)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "settings, name and all out pointers are required");
  }
  return guard_io_exceptions("unknown exception while looking up an engine setting", [&] {
    const auto* found = settings->value.find(name);
    if (found == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "engine setting not found");
    *out_type = static_cast<radicle_exe_setting_type>(found->type);
    *out_number = found->number;
    *out_string = found->text.c_str();
    return RADICLE_STATUS_OK;
  });
}

void radicle_exe_settings_free(radicle_exe_settings* settings) {
  delete settings;
}

radicle_status radicle_plugin_list_read(const char* path, char*** out_rows, size_t* out_count) {
  clear_error();
  if (path == nullptr || out_rows == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path, out_rows and out_count are required");
  }
  *out_rows = nullptr;
  *out_count = 0;
  return guarded_io("unknown exception while reading the plugin list", [&] {
    const auto list = fo4::loadorder::read_plugin_list(utf8_path(path));
    std::vector<std::string> rows;
    for (const auto& entry : list.entries) {
      rows.push_back(entry.name + '\t' + flag_text(entry.active) + '\t' + std::to_string(entry.line));
    }
    return copy_strings(rows, out_rows, out_count);
  });
}

radicle_status radicle_ccc_read(const char* path, char*** out_names, size_t* out_count) {
  clear_error();
  if (path == nullptr || out_names == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path, out_names and out_count are required");
  }
  *out_names = nullptr;
  *out_count = 0;
  return guarded_io("unknown exception while reading Fallout4.ccc", [&] {
    return copy_strings(fo4::loadorder::read_ccc(utf8_path(path)), out_names, out_count);
  });
}

radicle_status radicle_mo2_active_plugin_paths(const char* instance_dir,
                                               const char* profile,
                                               radicle_official_table table,
                                               char*** out_paths,
                                               size_t* out_count) {
  clear_error();
  if (instance_dir == nullptr || out_paths == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "instance_dir, out_paths and out_count are required");
  }
  *out_paths = nullptr;
  *out_count = 0;
  if (profile != nullptr && profile[0] == '\0') {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "profile must not be empty");
  }
  if (!known_table(table)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown official table");
  }
  return guard_io_exceptions("unknown exception while resolving active MO2 plugin paths", [&] {
    const auto instance = fo4::loadorder::read_mo2_instance(utf8_path(instance_dir));
    const auto loaded = fo4::loadorder::read_mo2_profile(instance, profile_name(instance, profile));
    std::vector<std::string> paths;
    for (const auto& file : fo4::loadorder::mo2_active_plugin_paths(instance, loaded, to_table(table))) {
      paths.push_back(fo4::io::utf8(file));
    }
    return copy_strings(paths, out_paths, out_count);
  });
}

radicle_status radicle_data_plugin_files(const char* data_dir, char*** out_names, size_t* out_count) {
  clear_error();
  if (data_dir == nullptr || out_names == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "data_dir, out_names and out_count are required");
  }
  *out_names = nullptr;
  *out_count = 0;
  return guard_io_exceptions("unknown exception while listing the plugin files", [&] {
    return copy_strings(fo4::loadorder::list_plugin_files(utf8_path(data_dir)), out_names, out_count);
  });
}

radicle_status radicle_official_plugins(radicle_official_table table, char*** out_names, size_t* out_count) {
  clear_error();
  if (out_names == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_names and out_count are required");
  }
  *out_names = nullptr;
  *out_count = 0;
  if (!known_table(table)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown official table");
  }
  return guarded_io("unknown exception while listing the official plugins", [&] {
    return copy_strings(fo4::loadorder::official_plugin_names(to_table(table)), out_names, out_count);
  });
}

radicle_status radicle_load_order_assemble(const char* data_dir,
                                           const char* plugin_list_path,
                                           const char* ccc_path,
                                           radicle_official_table table,
                                           char*** out_rows,
                                           size_t* out_row_count,
                                           char*** out_findings,
                                           size_t* out_finding_count,
                                           int32_t* out_failed) {
  clear_error();
  if (data_dir == nullptr || out_rows == nullptr || out_row_count == nullptr || out_findings == nullptr ||
      out_finding_count == nullptr || out_failed == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "data_dir and all outputs are required");
  }
  *out_rows = nullptr;
  *out_row_count = 0;
  *out_findings = nullptr;
  *out_finding_count = 0;
  *out_failed = 0;
  if (!known_table(table)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown official table");
  }
  return guarded_io("unknown exception while assembling the load order", [&] {
    const auto dir = utf8_path(data_dir);
    if (!std::filesystem::is_directory(dir)) {
      return fail(RADICLE_STATUS_IO_ERROR, "data_dir is not a directory");
    }
    const PluginList list = plugin_list_path == nullptr
                                ? PluginList{}
                                : fo4::loadorder::read_plugin_list(utf8_path(plugin_list_path));
    const auto ccc = ccc_path == nullptr ? std::vector<std::string>{} : fo4::loadorder::read_ccc(utf8_path(ccc_path));
    const AssembledLoadOrder assembled = fo4::loadorder::assemble_load_order(dir, list, ccc, to_table(table));

    std::vector<std::string> rows;
    for (const auto& entry : assembled.entries) {
      rows.push_back(entry.name + '\t' + flag_text(entry.checked) + '\t' + flag_text(entry.master_flag) + '\t' +
                     flag_text(entry.light));
    }
    std::vector<std::string> findings;
    for (const auto& finding : assembled.findings) {
      findings.push_back(finding.code + '\t' + finding.plugin + '\t' + finding.detail);
    }

    auto status = copy_strings(rows, out_rows, out_row_count);
    if (status == RADICLE_STATUS_OK) status = copy_strings(findings, out_findings, out_finding_count);
    if (status != RADICLE_STATUS_OK) {
      free_partial(*out_rows, *out_row_count);
      *out_rows = nullptr;
      *out_row_count = 0;
      return status;
    }
    *out_failed = assembled.failed ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_archive_list(const char* instance_dir, const char* profile, char*** out_names,
                                        size_t* out_count) {
  clear_error();
  if (out_names == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_names and out_count are required");
  }
  *out_names = nullptr;
  *out_count = 0;
  if (profile != nullptr && profile[0] == '\0') {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "profile must not be empty");
  }
  return guard_io_exceptions("unknown exception while reading the INI archive lists", [&] {
    const auto names = fo4::loadorder::read_ini_archive_list(
        instance_dir == nullptr ? std::filesystem::path{} : utf8_path(instance_dir),
        profile == nullptr ? std::string_view{} : std::string_view{profile}, fo4::loadorder::my_games_config_dir());
    return copy_strings(names, out_names, out_count);
  });
}

radicle_status radicle_mo2_instance_read(const char* instance_dir, char*** out_fields, size_t* out_count) {
  clear_error();
  if (instance_dir == nullptr || out_fields == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "instance_dir, out_fields and out_count are required");
  }
  *out_fields = nullptr;
  *out_count = 0;
  return guarded_io("unknown exception while reading the MO2 instance", [&] {
    const auto instance = fo4::loadorder::read_mo2_instance(utf8_path(instance_dir));
    const std::vector<std::string> fields{instance.selected_profile,
                                          fo4::io::utf8(instance.game_path),
                                          fo4::io::utf8(instance.data_dir),
                                          fo4::io::utf8(instance.base_dir),
                                          fo4::io::utf8(instance.mods_dir),
                                          fo4::io::utf8(instance.overwrite_dir),
                                          fo4::io::utf8(instance.profiles_dir)};
    return copy_strings(fields, out_fields, out_count);
  });
}

radicle_status radicle_mo2_profile_read(const char* instance_dir,
                                        const char* profile,
                                        char*** out_mod_rows,
                                        size_t* out_mod_count,
                                        char*** out_plugin_rows,
                                        size_t* out_plugin_count) {
  clear_error();
  if (instance_dir == nullptr || out_mod_rows == nullptr || out_mod_count == nullptr ||
      out_plugin_rows == nullptr || out_plugin_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "instance_dir and all outputs are required");
  }
  *out_mod_rows = nullptr;
  *out_mod_count = 0;
  *out_plugin_rows = nullptr;
  *out_plugin_count = 0;
  if (profile != nullptr && profile[0] == '\0') {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "profile must not be empty");
  }
  return guarded_io("unknown exception while reading the MO2 profile", [&] {
    const auto instance = fo4::loadorder::read_mo2_instance(utf8_path(instance_dir));
    const auto loaded = fo4::loadorder::read_mo2_profile(instance, profile_name(instance, profile));
    std::vector<std::string> mods;
    for (const auto& mod : loaded.mods_high_to_low) {
      mods.push_back(mod.name + '\t' + flag_text(mod.enabled) + '\t' + flag_text(mod.is_separator));
    }
    std::vector<std::string> plugins;
    for (const auto& entry : loaded.plugins.entries) {
      plugins.push_back(entry.name + '\t' + flag_text(entry.active) + '\t' + std::to_string(entry.line));
    }
    auto status = copy_strings(mods, out_mod_rows, out_mod_count);
    if (status == RADICLE_STATUS_OK) status = copy_strings(plugins, out_plugin_rows, out_plugin_count);
    if (status != RADICLE_STATUS_OK) {
      free_partial(*out_mod_rows, *out_mod_count);
      *out_mod_rows = nullptr;
      *out_mod_count = 0;
    }
    return status;
  });
}

radicle_status radicle_mo2_asset_roots(const char* instance_dir,
                                       const char* profile,
                                       char*** out_roots,
                                       size_t* out_count) {
  clear_error();
  if (instance_dir == nullptr || out_roots == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "instance_dir, out_roots and out_count are required");
  }
  *out_roots = nullptr;
  *out_count = 0;
  if (profile != nullptr && profile[0] == '\0') {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "profile must not be empty");
  }
  return guarded_io("unknown exception while resolving MO2 asset roots", [&] {
    const auto instance = fo4::loadorder::read_mo2_instance(utf8_path(instance_dir));
    const auto name = profile_name(instance, profile);
    const auto modlist = instance.profiles_dir / fo4::io::from_utf8(name) / "modlist.txt";
    std::error_code ec;
    if (!std::filesystem::is_regular_file(modlist, ec)) {
      return fail(RADICLE_STATUS_IO_ERROR, "MO2 profile modlist.txt was not found");
    }
    const auto loaded = fo4::loadorder::read_mo2_mod_list(instance, name);
    std::vector<std::string> roots;
    for (const auto& root : fo4::loadorder::mo2_asset_roots_low_to_high(instance, loaded)) {
      roots.push_back(fo4::io::utf8(root));
    }
    return copy_strings(roots, out_roots, out_count);
  });
}

radicle_status radicle_mo2_plugin_paths(const char* instance_dir,
                                        const char* profile,
                                        char*** out_rows,
                                        size_t* out_count) {
  clear_error();
  if (instance_dir == nullptr || out_rows == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "instance_dir, out_rows and out_count are required");
  }
  *out_rows = nullptr;
  *out_count = 0;
  if (profile != nullptr && profile[0] == '\0') {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "profile must not be empty");
  }
  return guarded_io("unknown exception while resolving MO2 plugin paths", [&] {
    const auto instance = fo4::loadorder::read_mo2_instance(utf8_path(instance_dir));
    const auto loaded = fo4::loadorder::read_mo2_profile(instance, profile_name(instance, profile));
    std::vector<std::string> rows;
    for (const auto& [key, file] : fo4::loadorder::mo2_resolve_plugin_paths(instance, loaded)) {
      rows.push_back(key + '\t' + fo4::io::utf8(file));
    }
    return copy_strings(rows, out_rows, out_count);
  });
}

}  // extern "C"
