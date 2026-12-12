#include "fo4/c_api_save.h"

#include "c_api_internal.hpp"
#include "fo4/save/save_cleaner.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace {

using namespace radicle_c_detail;

radicle_f4se_cosave_status to_c_cosave_status(fo4::save::F4seCosaveStatus status) noexcept {
  switch (status) {
    case fo4::save::F4seCosaveStatus::Valid:
      return RADICLE_F4SE_COSAVE_VALID;
    case fo4::save::F4seCosaveStatus::Corrupt:
      return RADICLE_F4SE_COSAVE_CORRUPT;
    case fo4::save::F4seCosaveStatus::Missing:
      return RADICLE_F4SE_COSAVE_MISSING;
  }
  return RADICLE_F4SE_COSAVE_MISSING;
}

void fill_c_health(const fo4::save::SaveHealthReport& src, radicle_save_health& dst) noexcept {
  dst = {};
  dst.save_version = src.save_version;
  dst.save_number = src.save_number;
  dst.player_level = src.player_level;
  dst.string_table_count = src.string_table_count;
  dst.string_table_cap = src.string_table_cap;
  dst.string_table_usage_ratio = src.string_table_usage_ratio;
  dst.string_table_bloated = src.string_table_bloated ? 1 : 0;
  dst.plugin_count = src.plugin_count;
  dst.light_plugin_count = src.light_plugin_count;
  dst.missing_plugin_count = static_cast<uint32_t>(src.missing_plugins.size());
  dst.missing_light_plugin_count = static_cast<uint32_t>(src.missing_light_plugins.size());
  dst.script_def_count = src.script_def_count;
  dst.script_instance_count = src.script_instance_count;
  dst.unattached_instance_count = src.unattached_instance_count;
  dst.undefined_element_count = src.undefined_element_count;
  dst.active_thread_count = src.active_thread_count;
  dst.change_form_count = src.change_form_count;
  dst.orphan_change_form_count = src.orphan_change_form_count;
  dst.global_variable_count = src.global_variable_count;
  dst.f4se_status = to_c_cosave_status(src.f4se_status);
  dst.f4se_version = src.f4se_version;
  dst.f4se_runtime_version = src.f4se_runtime_version;
  dst.f4se_plugin_count = src.f4se_plugin_count;
  dst.f4se_chunk_count = src.f4se_chunk_count;
}

void fill_c_report(const fo4::save::SaveCleanResult& src, radicle_save_clean_report& dst) noexcept {
  dst = {};
  dst.dry_run = src.dry_run ? 1 : 0;
  dst.removed_unattached_instances = src.removed_unattached_instances;
  dst.removed_undefined_elements = src.removed_undefined_elements;
  dst.terminated_threads = src.terminated_threads;
  dst.removed_orphan_change_forms = src.removed_orphan_change_forms;
  dst.edited_globals = src.edited_globals;
  dst.original_size = src.original_size;
  dst.cleaned_size = src.cleaned_size;
}

bool read_active_plugins(const char* const* active_plugins,
                         size_t active_plugin_count,
                         std::vector<std::string>& out,
                         std::string& error) {
  if (active_plugin_count == 0U) {
    return true;
  }
  if (active_plugins == nullptr) {
    error = "active_plugins is required when active_plugin_count is non-zero";
    return false;
  }
  out.reserve(active_plugin_count);
  for (size_t i = 0; i < active_plugin_count; ++i) {
    if (active_plugins[i] == nullptr) {
      error = "active_plugins contains a null entry";
      return false;
    }
    out.emplace_back(active_plugins[i]);
  }
  return true;
}

bool build_cpp_options(const radicle_save_clean_options* c_opts,
                       bool dry_run,
                       fo4::save::SaveCleanOptions& out,
                       std::string& error) {
  out = {};
  out.dry_run = dry_run;
  if (c_opts == nullptr) {
    return true;
  }
  out.purge_unattached_instances = (c_opts->purge_unattached_instances != 0);
  out.purge_undefined_elements = (c_opts->purge_undefined_elements != 0);
  out.purge_orphan_change_forms = (c_opts->purge_orphan_change_forms != 0);

  if (c_opts->terminate_thread_count > 0U) {
    if (c_opts->terminate_thread_ids == nullptr) {
      error = "terminate_thread_ids is required when terminate_thread_count is non-zero";
      return false;
    }
    out.terminate_thread_ids.assign(c_opts->terminate_thread_ids,
                                    c_opts->terminate_thread_ids + c_opts->terminate_thread_count);
  }

  if (!read_active_plugins(c_opts->active_plugins, c_opts->active_plugin_count, out.active_load_order, error)) {
    return false;
  }

  if (c_opts->global_edit_count > 0U) {
    if (c_opts->global_edits == nullptr) {
      error = "global_edits is required when global_edit_count is non-zero";
      return false;
    }
    out.global_edits.reserve(c_opts->global_edit_count);
    for (size_t i = 0; i < c_opts->global_edit_count; ++i) {
      fo4::save::GlobalVariableEdit edit;
      edit.form_id = c_opts->global_edits[i].form_id;
      edit.value = c_opts->global_edits[i].value;
      out.global_edits.push_back(edit);
    }
  }
  return true;
}

}  // namespace

extern "C" {

radicle_status radicle_save_analyze(const uint8_t* fos_bytes,
                                    size_t fos_size,
                                    const char* const* active_plugins,
                                    size_t active_plugin_count,
                                    const uint8_t* f4se_bytes,
                                    size_t f4se_size,
                                    radicle_save_health* out_health) {
  clear_error();
  if (out_health != nullptr) *out_health = {};
  if ((fos_bytes == nullptr && fos_size != 0U) ||
      (f4se_bytes == nullptr && f4se_size != 0U) ||
      out_health == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "fos_bytes and out_health are required");
  }
  return guard_exceptions("unknown exception while analyzing save health", [&] {
    std::vector<std::string> load_order;
    std::string error;
    if (!read_active_plugins(active_plugins, active_plugin_count, load_order, error)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, error.c_str());
    }
    const auto fos_span = std::span<const std::byte>(reinterpret_cast<const std::byte*>(fos_bytes), fos_size);
    std::optional<std::span<const std::byte>> f4se_span;
    if (f4se_bytes != nullptr) {
      f4se_span = std::span<const std::byte>(reinterpret_cast<const std::byte*>(f4se_bytes), f4se_size);
    }
    fo4::save::SaveHealthReport report;
    if (!fo4::save::analyze_save_health(fos_span, load_order, f4se_span, report, error)) {
      return fail(RADICLE_STATUS_PARSE_ERROR, error.c_str());
    }
    fill_c_health(report, *out_health);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_save_analyze_file(const char* fos_path,
                                         const char* const* active_plugins,
                                         size_t active_plugin_count,
                                         radicle_save_health* out_health) {
  clear_error();
  if (out_health != nullptr) *out_health = {};
  if (fos_path == nullptr || *fos_path == '\0' || out_health == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "non-empty fos_path and out_health are required");
  }
  return guard_io_exceptions("unknown exception while analyzing save file", [&] {
    std::vector<std::string> load_order;
    std::string error;
    if (!read_active_plugins(active_plugins, active_plugin_count, load_order, error)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, error.c_str());
    }
    fo4::save::SaveHealthReport report;
    if (!fo4::save::analyze_save_health_file(utf8_path(fos_path), load_order, report, error)) {
      return fail(RADICLE_STATUS_IO_ERROR, error.c_str());
    }
    fill_c_health(report, *out_health);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_save_preview_clean(const uint8_t* fos_bytes,
                                          size_t fos_size,
                                          const radicle_save_clean_options* options,
                                          radicle_save_clean_report* out_report) {
  clear_error();
  if (out_report != nullptr) *out_report = {};
  if ((fos_bytes == nullptr && fos_size != 0U) || out_report == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "fos_bytes and out_report are required");
  }
  return guard_exceptions("unknown exception while previewing save clean", [&] {
    fo4::save::SaveCleanOptions cpp_opts;
    std::string error;
    if (!build_cpp_options(options, true, cpp_opts, error)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, error.c_str());
    }
    const auto fos_span = std::span<const std::byte>(reinterpret_cast<const std::byte*>(fos_bytes), fos_size);
    fo4::save::SaveCleanResult result;
    if (!fo4::save::clean_save(fos_span, cpp_opts, result, error)) {
      return fail(RADICLE_STATUS_PARSE_ERROR, error.c_str());
    }
    fill_c_report(result, *out_report);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_save_apply_clean(const uint8_t* fos_bytes,
                                        size_t fos_size,
                                        const radicle_save_clean_options* options,
                                        radicle_save_clean_report* out_report,
                                        uint8_t** out_bytes,
                                        size_t* out_size) {
  clear_error();
  if (out_report != nullptr) *out_report = {};
  if (out_bytes != nullptr) *out_bytes = nullptr;
  if (out_size != nullptr) *out_size = 0U;
  if ((fos_bytes == nullptr && fos_size != 0U) || out_report == nullptr ||
      out_bytes == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "fos_bytes, out_report, out_bytes, and out_size are required");
  }
  return guard_exceptions("unknown exception while cleaning save bytes", [&] {
    fo4::save::SaveCleanOptions cpp_opts;
    std::string error;
    if (!build_cpp_options(options, false, cpp_opts, error)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, error.c_str());
    }
    const auto fos_span = std::span<const std::byte>(reinterpret_cast<const std::byte*>(fos_bytes), fos_size);
    fo4::save::SaveCleanResult result;
    if (!fo4::save::clean_save(fos_span, cpp_opts, result, error)) {
      return fail(RADICLE_STATUS_PARSE_ERROR, error.c_str());
    }
    if (!result.cleaned_bytes.empty()) {
      uint8_t* buffer = radicle_alloc_bytes(result.cleaned_bytes.size());
      if (buffer == nullptr) {
        return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate cleaned save buffer");
      }
      std::memcpy(buffer, result.cleaned_bytes.data(), result.cleaned_bytes.size());
      *out_bytes = buffer;
      *out_size = result.cleaned_bytes.size();
    }
    fill_c_report(result, *out_report);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_save_apply_clean_file(const char* fos_path,
                                             const char* output_path,
                                             const radicle_save_clean_options* options,
                                             radicle_save_clean_report* out_report) {
  clear_error();
  if (out_report != nullptr) *out_report = {};
  if (fos_path == nullptr || *fos_path == '\0' ||
      output_path == nullptr || *output_path == '\0' ||
      out_report == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "non-empty fos_path, output_path, and out_report are required");
  }
  return guard_io_exceptions("unknown exception while cleaning save file", [&] {
    fo4::save::SaveCleanOptions cpp_opts;
    std::string error;
    if (!build_cpp_options(options, false, cpp_opts, error)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, error.c_str());
    }
    const bool create_backup = (options == nullptr) || (options->create_backup != 0);
    fo4::save::SaveCleanResult result;
    if (!fo4::save::clean_save_file(utf8_path(fos_path), utf8_path(output_path),
                                    cpp_opts, create_backup, result, error)) {
      return fail(RADICLE_STATUS_IO_ERROR, error.c_str());
    }
    fill_c_report(result, *out_report);
    return RADICLE_STATUS_OK;
  });
}

}
