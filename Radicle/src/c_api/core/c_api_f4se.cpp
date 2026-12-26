#include "fo4/c_api_f4se.h"
#include "fo4/c_api_patch.h"
#include "fo4/c_api_plugin_ops.h"
#include "fo4/c_api_archive_ops.h"

#include "c_api_env_internal.hpp"

#include "fo4/forms/leveled_list.hpp"
#include "fo4/patch/list_merge.hpp"
#include "fo4/plugin/copy_localization.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/forms/definition_records.hpp"
#include "fo4/plugin/plugin_delta.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include "fo4/io/path_text.hpp"

// --- c_api_f4se.cpp ---
#if defined(RADICLE_HAS_F4SE)
#include "fo4/f4se/type_map.hpp"
#endif

namespace {

using namespace radicle_c_detail;

#if defined(RADICLE_HAS_F4SE)
constexpr CopyMessages k_copy_messages{"out_bytes and out_size are required", "failed to allocate F4SE emit text"};
#endif

radicle_status run(const char* plugin_json,
                   [[maybe_unused]] const char* existing_json,
                   [[maybe_unused]] int emit_despite_errors,
                   [[maybe_unused]] bool round_trip,
                   uint8_t** out_text,
                   size_t* out_size) {
  clear_error();
  if (!out_text || !out_size) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_text and out_size are required");
  radicle_c_detail::zero_outs(out_text, out_size);
  if (!plugin_json) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin_json is required");

#if defined(RADICLE_HAS_F4SE)
  return guard_exceptions("unknown exception while emitting the F4SE plugin", [&] {
    auto parsed = fo4::f4se::bindingJson::parsePlugin(plugin_json);
    if (!parsed.plugin) return fail(RADICLE_STATUS_PARSE_ERROR, parsed.error.c_str());

    fo4::f4se::F4SEEmitOptions options;
    options.emitDespiteErrors = emit_despite_errors != 0;
    if (existing_json != nullptr && existing_json[0] != '\0') {
      auto existing = fo4::f4se::bindingJson::parseExisting(existing_json);
      if (!existing.ok) return fail(RADICLE_STATUS_PARSE_ERROR, existing.error.c_str());
      options.existing = std::move(existing.files);
    }

    const fo4::f4se::F4SEEmitter emitter;
    const auto result = emitter.emit(*parsed.plugin, &options);
    if (!round_trip) {
      return radicle_c_detail::copy_out_bytes(fo4::f4se::bindingJson::serializeEmit(result), out_text, out_size, k_copy_messages);
    }
    const auto check = fo4::f4se::F4SEEmitter::roundTrip(*parsed.plugin, result);
    return copy_out(fo4::f4se::bindingJson::serializeEmit(result, &check), out_text, out_size, k_copy_messages);
  });
#else
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "F4SE support is disabled in this build");
#endif
}

}  // namespace

extern "C" {

radicle_status radicle_f4se_emit(const char* plugin_json,  const char* existing_json,  int emit_despite_errors, 
    uint8_t** out_text,  size_t* out_size) {
  return run(plugin_json, existing_json, emit_despite_errors, false, out_text, out_size);
}

radicle_status radicle_f4se_round_trip(const char* plugin_json,  const char* existing_json,  int emit_despite_errors, 
    uint8_t** out_text,  size_t* out_size) {
  return run(plugin_json, existing_json, emit_despite_errors, true, out_text, out_size);
}

}  // extern "C"

// --- c_api_patch.cpp ---
using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

extern "C" {

radicle_status radicle_env_build_delta_patch(const radicle_env* env,  const char* older_plugin, 
    const char* newer_plugin,  const char* output_path,  radicle_delta_patch_counts* out_counts) {
  clear_error();
  if (out_counts != nullptr) *out_counts = radicle_delta_patch_counts{0, 0};
  if (!radicle_c_detail::all_present(env, older_plugin, newer_plugin, output_path, out_counts))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, both plugin names, the output path and out_counts are required");
  const auto older = fo4::PluginKey::from_filename(older_plugin);
  const auto newer = fo4::PluginKey::from_filename(newer_plugin);
  if (!env->value.find_plugin(older.filename()).has_value()) return fail(RADICLE_STATUS_NOT_FOUND, "the older plugin is not loaded");
  if (!env->value.find_plugin(newer.filename()).has_value()) return fail(RADICLE_STATUS_NOT_FOUND, "the newer plugin is not loaded");
  return guarded("unknown exception while building a delta patch", [&] {
    try {
      auto result = fo4::patch::build_delta_patch(env->value, older, newer);
      fo4::write_plugin_file(result.patch, utf8_path(output_path));
      out_counts->kept = result.counts.kept;
      out_counts->removed = result.counts.removed;
      return RADICLE_STATUS_OK;
    } catch (const fo4::patch::DeltaPatchError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

radicle_status radicle_env_build_list_merge_patch(const radicle_env* env,  const char* signature, 
    const char* patch_name,  const char* output_path,  radicle_list_merge_counts* out_counts) {
  clear_error();
  if (out_counts != nullptr) *out_counts = radicle_list_merge_counts{0, 0};
  if (!radicle_c_detail::all_present(env, patch_name, output_path, out_counts))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, the patch name, the output path and out_counts are required");
  const auto record_signature = to_signature(signature);
  if (!record_signature.has_value()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "signature must be four characters");
  return guarded("unknown exception while merging lists", [&] {
    try {
      const fo4::CopiedTextRequired text_required;
      const fo4::ProvidedCopyStrings strings(env->provided_copy_strings());
      auto result = fo4::patch::build_list_merge_patch(env->value, *record_signature, patch_name);
      out_counts->merged = result.counts.merged;
      out_counts->unchanged = result.counts.unchanged;
      if (result.counts.failed != 0 || result.counts.faulty != 0) {
        const auto message = std::to_string(result.counts.failed) + " failed and " +
                             std::to_string(result.counts.faulty) +
                             " faulty list merge record(s), nothing written; first: " +
                             result.problems.front();
        return fail(RADICLE_STATUS_PARSE_ERROR, message.c_str());
      }
      if (result.counts.merged == 0) return RADICLE_STATUS_OK;
      fo4::write_plugin_file(result.patch, utf8_path(output_path));
      return RADICLE_STATUS_OK;
    } catch (const fo4::patch::ListMergeError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::forms::LeveledListError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::schema::FormLinkListError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

}  // extern "C"

// --- c_api_plugin_core.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

}  // namespace

extern "C" {

radicle_status radicle_plugin_make_empty(const char* filename, radicle_plugin** out_plugin) {
  clear_error();
  if (filename == nullptr || filename[0] == '\0' || out_plugin == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "filename and out_plugin are required");
  }
  *out_plugin = nullptr;
  return guard_exceptions("unknown exception while creating an empty plugin", [&] {
    *out_plugin = new radicle_plugin{fo4::make_empty_plugin(filename)};
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_collect_collision_layers(const radicle_plugin* plugin,  char*** out_rows, 
    size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, out_rows, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, out_rows and out_count are required");
  radicle_c_detail::zero_outs(out_rows, out_count);
  return guard_exceptions("unknown exception while collecting collision layers", [&] {
    const auto layers = fo4::forms::collect_plugin_collision_layers(plugin->value);
    std::vector<std::string> rows;
    rows.reserve(layers.size());
    for (const auto& layer : layers) {
      rows.push_back(std::to_string(layer.index) + '\t' + layer.name);
    }
    return copy_strings(rows, out_rows, out_count);
  });
}

radicle_status radicle_record_changed_subrecord_count(const radicle_plugin* previous_plugin, 
    const radicle_plugin* current_plugin,  radicle_form_key record,  size_t* out_count) {
  clear_error();
  if (out_count == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_count is required");
  *out_count = 0;
  return guard_exceptions("unknown exception while counting changed subrecords", [&] {
    const auto key = to_form_key(record);
    if (!key.has_value()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record FormKey is invalid");
    const fo4::Record* previous =
        previous_plugin == nullptr ? nullptr : fo4::find_record(previous_plugin->value, *key);
    const fo4::Record* current =
        current_plugin == nullptr ? nullptr : fo4::find_record(current_plugin->value, *key);
    *out_count = fo4::count_changed_subrecords(previous, current);
    return RADICLE_STATUS_OK;
  });
}

}  // extern "C"

// --- c_api_archive_ops.cpp ---
namespace {

using namespace radicle_c_detail;

constexpr CopyMessages k_copy_messages_2{"out_utf8 and out_size are required",
                                       "failed to allocate sanitized archive path"};

}  // namespace

extern "C" {

radicle_status radicle_ba2_rewrite_version(const char* source_path,  const char* output_path,  uint32_t version, 
    int32_t overwrite,  uint32_t* out_from_version,  size_t* out_entry_count,  size_t* out_bytes_written) {
  clear_error();
  radicle_c_detail::zero_outs(out_from_version, out_entry_count, out_bytes_written);
  if (!radicle_c_detail::all_present(source_path, output_path))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "source_path and output_path are required");
  return guard_exceptions("unknown exception while rewriting BA2 version", [&] {
    auto rewritten = fo4::archive::rewrite_ba2_version(
        fo4::io::from_utf8(source_path), fo4::io::from_utf8(output_path), version, overwrite != 0);
    if (!rewritten) return fail(RADICLE_STATUS_INVALID_ARGUMENT, rewritten.error().message.c_str());
    for (const auto& diag : rewritten->diagnostics) {
      if (diag.is_error) return fail(RADICLE_STATUS_INVALID_ARGUMENT, diag.message.c_str());
    }
    if (out_from_version) *out_from_version = rewritten->from_version;
    if (out_entry_count) *out_entry_count = rewritten->entries;
    if (out_bytes_written) *out_bytes_written = rewritten->bytes;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ba2_extract_file(const char* archive_path,  const char* inner_path,  const char* output_path, 
    int32_t overwrite) {
  clear_error();
  if (!radicle_c_detail::all_present(archive_path, inner_path, output_path))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "archive_path, inner_path and output_path are required");
  return guard_exceptions("unknown exception while extracting BA2 file", [&] {
    (void)fo4::archive::extract_ba2_file_to_disk(
        fo4::io::from_utf8(archive_path), inner_path, fo4::io::from_utf8(output_path), overwrite != 0);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ba2_sanitize_relative_path(const char* raw_path, uint8_t** out_utf8, size_t* out_size) {
  clear_error();
  radicle_c_detail::zero_outs(out_utf8, out_size);
  if (!radicle_c_detail::all_present(raw_path, out_utf8, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "raw_path, out_utf8 and out_size are required");
  return guard_exceptions("unknown exception while sanitizing archive path", [&] {
    const auto sanitized = fo4::archive::sanitize_relative_archive_path(raw_path);
    return radicle_c_detail::copy_out_bytes(sanitized, out_utf8, out_size, k_copy_messages_2);
  });
}

}
