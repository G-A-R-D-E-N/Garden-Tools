#include "fo4/c_api_plugin_ops.h"
#include "fo4/c_api_policy.h"

#include "c_api_env_internal.hpp"

#include "fo4/plugin/writer.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/loadorder/load_order_files.hpp"
#include "fo4/plugin/plugin_delta.hpp"
#include "fo4/plugin/maintenance.hpp"
#include "fo4/plugin/merge.hpp"
#include "fo4/plugin/copy_localization.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/forms/record_flags.hpp"
#include "fo4/policy/official.hpp"

// --- c_api.cpp ---
namespace radicle_c_detail {

thread_local std::string g_last_error;

void clear_error() {
  g_last_error.clear();
}

radicle_status fail(radicle_status status, const char* message) {
  try {
    g_last_error = message ? message : "Unknown Radicle error";
  } catch (...) {
    // Constraint: never let an exception escape extern "C"; status code still reports failure.
  }
  return status;
}

radicle_status fail_exception(radicle_status status, const std::exception& error) {
  try {
    g_last_error = error.what();
  } catch (const std::bad_alloc&) {
    // Constraint: never throw through the C boundary on OOM; status code remains authoritative.
  } catch (...) {
    // Constraint: std::string::clear() is noexcept; never throw through the C boundary.
    g_last_error.clear();
  }
  return status;
}

std::filesystem::path utf8_path(std::string_view value) {
  std::u8string utf8;
  utf8.reserve(value.size());
  for (const unsigned char ch : value) {
    utf8.push_back(static_cast<char8_t>(ch));
  }
  return std::filesystem::path(utf8);
}

radicle_status copy_strings(const std::vector<std::string>& values,
                            char*** out_strings,
                            size_t* out_count) {
  radicle_c_detail::zero_outs(out_strings, out_count);

  if (values.empty()) return RADICLE_STATUS_OK;

  auto** result = static_cast<char**>(std::calloc(values.size(), sizeof(char*)));
  if (!result) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate string array");

  for (size_t i = 0; i < values.size(); ++i) {
    result[i] = static_cast<char*>(std::malloc(values[i].size() + 1));
    if (!result[i]) {
      radicle_free_string_array(result, i);
      return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate string");
    }
    std::memcpy(result[i], values[i].c_str(), values[i].size() + 1);
  }

  *out_strings = result;
  *out_count = values.size();
  return RADICLE_STATUS_OK;
}

}  // namespace radicle_c_detail

namespace {

using namespace radicle_c_detail;

fo4::PluginKind to_plugin_kind(const radicle_plugin_kind& kind) {
  switch (radicle_c_detail::enum_bits(kind)) {
  case RADICLE_PLUGIN_FULL:
    return fo4::PluginKind::full;
  case RADICLE_PLUGIN_LIGHT:
    return fo4::PluginKind::light;
  }
  throw std::invalid_argument("invalid Radicle plugin kind");
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_read_file(const char* path, radicle_plugin** out_plugin) {
  clear_error();
  if (!radicle_c_detail::all_present(path, out_plugin)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path and out_plugin are required");

  *out_plugin = nullptr;
  try {
    auto plugin = fo4::read_plugin_file(utf8_path(path));
    *out_plugin = new radicle_plugin{std::move(plugin)};
    return RADICLE_STATUS_OK;
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while reading plugin");
  }
}

void radicle_plugin_destroy(radicle_plugin* plugin) {
  clear_error();
  delete plugin;
}

radicle_status radicle_plugin_write_file(const radicle_plugin* plugin, const char* path) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, path)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and path are required");

  try {
    fo4::write_plugin_file(plugin->value, utf8_path(path));
    return RADICLE_STATUS_OK;
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const fo4::FormIdError& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const std::length_error& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_IO_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while writing plugin");
  }
}

radicle_status radicle_plugin_write_bytes(const radicle_plugin* plugin, uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, out_bytes, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, out_bytes, and out_size are required");

  radicle_c_detail::zero_outs(out_bytes, out_size);
  try {
    const auto bytes = fo4::write_plugin(plugin->value);
    if (bytes.empty()) return RADICLE_STATUS_OK;

    auto* result = static_cast<uint8_t*>(std::malloc(bytes.size()));
    if (!result) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate plugin bytes");
    std::memcpy(result, bytes.data(), bytes.size());
    *out_bytes = result;
    *out_size = bytes.size();
    return RADICLE_STATUS_OK;
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const fo4::FormIdError& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const std::length_error& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_INTERNAL_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while serializing plugin");
  }
}

void radicle_free_bytes(uint8_t* bytes) {
  clear_error();
  std::free(bytes);
}

uint8_t* radicle_alloc_bytes(size_t size) {
  return size == 0 ? nullptr : static_cast<uint8_t*>(std::malloc(size));
}

radicle_status radicle_plugin_stamp_master_kinds(radicle_plugin* plugin,  const char* const* master_paths, 
    size_t master_count) {
  clear_error();
  if (!plugin || (master_count != 0 && !master_paths)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and master paths are required");

  try {
    std::vector<fo4::Plugin> masters;
    masters.reserve(master_count);
    for (size_t i = 0; i < master_count; ++i) {
      if (!master_paths[i]) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "master path cannot be null");
      masters.push_back(fo4::read_plugin_file(utf8_path(master_paths[i])));
    }
    fo4::stamp_master_kinds(plugin->value, masters);
    return RADICLE_STATUS_OK;
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while stamping masters");
  }
}

radicle_status radicle_plugin_remap_masters(radicle_plugin* plugin,  const radicle_master_descriptor* masters, 
    size_t master_count) {
  clear_error();
  if (!plugin || (master_count != 0 && !masters)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and master descriptors are required");
  }

  try {
    std::vector<fo4::MasterDescriptor> descriptors;
    descriptors.reserve(master_count);
    for (size_t i = 0; i < master_count; ++i) {
      if (!masters[i].filename) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "master filename cannot be null");
      descriptors.push_back({fo4::PluginKey::from_filename(masters[i].filename),
                             to_plugin_kind(masters[i].kind)});
    }
    auto remapped = fo4::remap_plugin_masters(plugin->value, std::move(descriptors));
    plugin->value = std::move(remapped);
    return RADICLE_STATUS_OK;
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const fo4::FormIdError& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const std::invalid_argument& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_INTERNAL_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while remapping masters");
  }
}

radicle_status radicle_plugin_add_master(radicle_plugin* plugin, const char* filename, radicle_plugin_kind kind) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, filename))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and master filename are required");

  try {
    auto added = fo4::PluginKey::from_filename(filename);
    if (added.empty()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "master filename cannot be empty");
    std::vector<fo4::MasterDescriptor> descriptors;
    descriptors.reserve(plugin->value.header.masters.size() + 1);
    bool present = false;
    for (const auto& master : plugin->value.header.masters) {
      descriptors.push_back({master.key, master.kind});
      if (master.key == added) present = true;
    }
    // Constraint: an existing master keeps its ordinal, because every record and link encodes that ordinal.
    if (present) return RADICLE_STATUS_OK;
    descriptors.push_back({std::move(added), to_plugin_kind(kind)});
    plugin->value = fo4::remap_plugin_masters(plugin->value, std::move(descriptors));
    return RADICLE_STATUS_OK;
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const fo4::FormIdError& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const std::invalid_argument& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_INTERNAL_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while adding a master");
  }
}

radicle_status radicle_plugin_masters(const radicle_plugin* plugin, char*** out_strings, size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, out_strings and out_count are required");

  try {
    std::vector<std::string> values;
    values.reserve(plugin->value.header.masters.size());
    for (const auto& master : plugin->value.header.masters) {
      values.emplace_back(master.key.filename());
    }
    return copy_strings(values, out_strings, out_count);
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_INTERNAL_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while listing masters");
  }
}

radicle_status radicle_plugin_header_subrecord_count(const radicle_plugin* plugin, size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, out_count)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and out_count are required");
  *out_count = plugin->value.tes4.subrecords.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_plugin_header_copy_subrecord(const radicle_plugin* plugin,  size_t index, 
    uint8_t* out_signature,  uint8_t** out_bytes,  size_t* out_size,  int32_t* out_extended_size) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, out_signature, out_bytes, out_size, out_extended_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and outputs are required");
  radicle_c_detail::zero_outs(out_bytes, out_size);
  return guard_exceptions("unknown exception while copying a header subrecord", [&]() -> radicle_status {
    const auto& subs = plugin->value.tes4.subrecords;
    if (index >= subs.size()) return fail(RADICLE_STATUS_NOT_FOUND, "header subrecord index is out of range");
    const auto& sub = subs[index];
    if (!sub.data.empty()) {
      auto* copy = static_cast<uint8_t*>(std::malloc(sub.data.size()));
      if (copy == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to copy subrecord bytes");
      std::memcpy(copy, sub.data.data(), sub.data.size());
      *out_bytes = copy;
    }
    std::memcpy(out_signature, sub.signature.bytes().data(), 4);
    *out_size = sub.data.size();
    *out_extended_size = sub.extended_size ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_set_author(radicle_plugin* plugin, const char* author) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, author)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and author are required");

  return guard_exceptions("unknown exception while setting author", [&]() -> radicle_status {
    plugin->value = fo4::set_plugin_author(plugin->value, author);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_set_description(radicle_plugin* plugin, const char* description) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, description))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and description are required");

  return guard_exceptions("unknown exception while setting description", [&]() -> radicle_status {
    plugin->value = fo4::set_plugin_description(plugin->value, description);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_set_master_flag(radicle_plugin* plugin, int32_t master) {
  clear_error();
  if (!plugin) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin is required");

  return guard_exceptions("unknown exception while setting the master flag", [&]() -> radicle_status {
    plugin->value = fo4::set_plugin_master_flag(plugin->value, master != 0);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_set_localized_flag(radicle_plugin* plugin, int32_t localized) {
  clear_error();
  if (!plugin) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin is required");

  return guard_exceptions("unknown exception while setting the localized flag", [&]() -> radicle_status {
    const bool wanted = localized != 0;
    if (wanted != plugin->value.header.tes4_flags.is_localized()) {
      const auto check = fo4::check_localized_flag_change(plugin->value, wanted);
      if (check.conflict != fo4::LocalizedFlagConflict::none) {
        const char* holds = check.conflict == fo4::LocalizedFlagConflict::inline_text ? "holds inline text"
                            : check.conflict == fo4::LocalizedFlagConflict::string_id ? "holds a string ID"
                                                                                      : "cannot be decoded";
        const auto message = "Cannot change the Localized flag: record " + check.record->to_string() + " " + holds +
                             "; nothing was changed";
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, message.c_str());
      }
    }
    plugin->value = fo4::set_plugin_localized_flag(plugin->value, wanted);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_collect_form_keys(const radicle_plugin* plugin, char*** out_strings, size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, out_strings, and out_count are required");

  return guard_exceptions("unknown exception while collecting FormKeys", [&]() -> radicle_status {
    std::vector<std::string> values;
    for (const auto* record : fo4::collect_records(plugin->value)) {
      if (!record->form_key.owner().empty()) values.push_back(record->form_key.to_string());
    }
    return copy_strings(values, out_strings, out_count);
  });
}

radicle_status radicle_plugin_collect_form_links(const radicle_plugin* plugin, char*** out_strings, size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, out_strings, and out_count are required");

  try {
    std::vector<std::string> values;
    for (const auto& hit : fo4::collect_form_links(plugin->value)) {
      values.push_back(hit.key.to_string());
    }
    return copy_strings(values, out_strings, out_count);
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_INTERNAL_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while collecting FormLinks");
  }
}

void radicle_free_string_array(char** strings, size_t count) {
  clear_error();
  if (!strings) return;
  for (size_t i = 0; i < count; ++i) {
    std::free(strings[i]);
  }
  std::free(strings);
}

const char* radicle_last_error(void) {
  return g_last_error.c_str();
}

}  // extern "C"

// --- c_api_plugin_ops.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

template <class Fn>
radicle_status guarded_mutation(const char* what, Fn&& fn) {
  try {
    return fn();
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const fo4::FormIdError& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const fo4::forms::PlacedReferenceError& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const fo4::CopyLocalizationTablesMissing& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const fo4::CopyLocalizationError& error) {
    return fail_exception(RADICLE_STATUS_NOT_FOUND, error);
  } catch (const std::invalid_argument& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_INTERNAL_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, what);
  }
}

template <class To, class From>
To mirror(From value) {
  return static_cast<To>(static_cast<int>(value));
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_set_hedr_next_form_id(radicle_plugin* plugin, uint32_t next_form_id) {
  clear_error();
  if (plugin == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin is required");
  return guarded_mutation("unknown exception while setting the HEDR next object ID", [&] {
    auto next = plugin->value;
    fo4::set_hedr_next_form_id(next, next_form_id);
    plugin->value = std::move(next);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_compact_to_esl_detailed(radicle_plugin* plugin, 
    radicle_esl_compaction_status* out_status,  size_t* out_remapped,  uint32_t* out_next_form_id, 
    char*** out_blockers,  size_t* out_blocker_count) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, out_status, out_remapped, out_next_form_id, out_blockers, out_blocker_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and all compaction outputs are required");
  *out_status = RADICLE_ESL_ALREADY_COMPATIBLE;
  radicle_c_detail::zero_outs(out_remapped, out_next_form_id, out_blockers, out_blocker_count);
  return guarded_mutation("unknown exception while compacting to ESL", [&] {
    auto next = plugin->value;
    const auto result = fo4::compact_to_esl(next);
    std::vector<std::string> blockers;
    for (const auto& blocker : result.blockers) {
      blockers.push_back(blocker.key.to_string() + '\t' + blocker.signature.to_string() + '\t' +
                         (blocker.nested ? "1" : "0"));
    }
    if (const auto status = copy_strings(blockers, out_blockers, out_blocker_count);
        status != RADICLE_STATUS_OK) {
      return status;
    }
    plugin->value = std::move(next);
    *out_status = mirror<radicle_esl_compaction_status>(result.status);
    *out_remapped = result.remapped;
    *out_next_form_id = result.next_form_id;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_set_record_flags(radicle_plugin* plugin,  radicle_form_key record,  uint32_t flags, 
    radicle_record_flag_status* out_status) {
  clear_error();
  const auto key = to_form_key(record);
  if (plugin == nullptr || out_status == nullptr || !key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record and out_status are required");
  }
  *out_status = RADICLE_RECORD_FLAGS_UNCHANGED;
  return guarded_mutation("unknown exception while setting record flags", [&] {
    auto next = plugin->value;
    *out_status = mirror<radicle_record_flag_status>(fo4::set_record_flags(next, *key, flags));
    plugin->value = std::move(next);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_mark_override_deleted(radicle_plugin* plugin,  radicle_form_key record, 
    radicle_mark_deleted_status* out_status) {
  clear_error();
  const auto key = to_form_key(record);
  if (plugin == nullptr || out_status == nullptr || !key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record and out_status are required");
  }
  *out_status = RADICLE_MARK_DELETED_RECORD_MISSING;
  return guarded_mutation("unknown exception while marking the override deleted", [&] {
    auto next = plugin->value;
    *out_status = mirror<radicle_mark_deleted_status>(fo4::mark_override_deleted(next, *key));
    plugin->value = std::move(next);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_delete_local_record(radicle_plugin* plugin,  radicle_form_key record, 
    radicle_record_delete_status* out_status) {
  clear_error();
  const auto key = to_form_key(record);
  if (plugin == nullptr || out_status == nullptr || !key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record and out_status are required");
  }
  *out_status = RADICLE_RECORD_DELETE_RECORD_MISSING;
  return guarded_mutation("unknown exception while deleting the record", [&] {
    auto next = plugin->value;
    *out_status = mirror<radicle_record_delete_status>(fo4::delete_local_record(next, *key));
    plugin->value = std::move(next);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_undelete_and_disable_reference(radicle_plugin* plugin,  const radicle_env* env, 
    radicle_form_key record,  radicle_undelete_status* out_status) {
  clear_error();
  const auto key = to_form_key(record);
  if (plugin == nullptr || env == nullptr || out_status == nullptr || !key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "plugin, environment, a valid record and out_status are required");
  }
  *out_status = RADICLE_UNDELETE_RECORD_MISSING;
  return guarded_mutation("unknown exception while undeleting the reference", [&] {
    auto next = plugin->value;
    *out_status = mirror<radicle_undelete_status>(
        fo4::undelete_and_disable_reference(next, env->value, *key));
    plugin->value = std::move(next);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_add_master_detailed(radicle_plugin* plugin,  const char* filename, 
    radicle_plugin_kind kind,  radicle_master_add_status* out_status) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, filename, out_status))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, filename and out_status are required");
  *out_status = RADICLE_MASTER_ALREADY_PRESENT;
  return guarded_mutation("unknown exception while adding a master", [&] {
    const auto key = fo4::PluginKey::from_filename(filename);
    if (key.empty()) throw std::invalid_argument("master filename is empty");
    if (key == plugin->value.key) throw std::invalid_argument("a plugin cannot declare itself as a master");
    const auto present = std::any_of(
        plugin->value.header.masters.begin(), plugin->value.header.masters.end(),
        [&](const fo4::MasterReference& master) { return master.key == key; });
    if (present) return RADICLE_STATUS_OK;
    std::vector<fo4::MasterDescriptor> masters;
    for (const auto& master : plugin->value.header.masters) {
      masters.push_back({master.key, master.kind});
    }
    masters.push_back({key, to_plugin_kind(kind)});
    plugin->value = fo4::remap_plugin_masters(plugin->value, std::move(masters));
    *out_status = RADICLE_MASTER_ADDED;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_clean_unused_masters(radicle_plugin* plugin,  radicle_clean_masters_status* out_status, 
    char*** out_removed,  size_t* out_removed_count) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, out_status, out_removed, out_removed_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, out_status and removed outputs are required");
  *out_status = RADICLE_CLEAN_MASTERS_NOTHING_UNUSED;
  radicle_c_detail::zero_outs(out_removed, out_removed_count);
  return guarded_mutation("unknown exception while cleaning unused masters", [&] {
    const auto usage = fo4::scan_master_usage(plugin->value);
    if (!usage.complete()) {
      *out_status = RADICLE_CLEAN_MASTERS_INCOMPLETE_USAGE;
      return RADICLE_STATUS_OK;
    }
    const auto kept = fo4::used_masters(plugin->value, usage);
    std::vector<std::string> removed;
    for (const auto& master : plugin->value.header.masters) {
      const bool keep = std::any_of(kept.begin(), kept.end(),
                                    [&](const fo4::MasterDescriptor& item) { return item.key == master.key; });
      if (!keep) removed.emplace_back(master.key.filename());
    }
    if (removed.empty()) return RADICLE_STATUS_OK;
    auto next = fo4::remap_plugin_masters(plugin->value, kept);
    if (const auto status = copy_strings(removed, out_removed, out_removed_count);
        status != RADICLE_STATUS_OK) {
      return status;
    }
    plugin->value = std::move(next);
    *out_status = RADICLE_CLEAN_MASTERS_CLEANED;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_list_write(const char* path,  const char* const* names,  const int32_t* active, 
    size_t count) {
  clear_error();
  if (path == nullptr || (count != 0 && (names == nullptr || active == nullptr))) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path, names and active are required");
  }
  try {
    fo4::loadorder::PluginList list;
    for (size_t i = 0; i < count; ++i) {
      if (names[i] == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin name cannot be null");
      list.entries.push_back({names[i], active[i] != 0, i + 1});
    }
    fo4::loadorder::write_plugin_list(utf8_path(path), list);
    return RADICLE_STATUS_OK;
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const std::invalid_argument& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_IO_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while writing the plugin list");
  }
}

radicle_status radicle_plugin_create_delta_patch(const radicle_plugin* older,  const radicle_plugin* newer, 
    radicle_plugin** out_patch,  size_t* out_removed_identical,  size_t* out_deleted_added, 
    size_t* out_skipped_nested_deleted) {
  clear_error();
  if (!radicle_c_detail::all_present(older, newer, out_patch, out_removed_identical, out_deleted_added, out_skipped_nested_deleted))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "older, newer and every output are required");
  radicle_c_detail::zero_outs(out_patch, out_removed_identical, out_deleted_added, out_skipped_nested_deleted);
  return guarded_mutation("unknown exception while creating a delta patch", [&] {
    auto result = fo4::create_plugin_delta(older->value, newer->value);
    *out_removed_identical = result.removed_identical;
    *out_deleted_added = result.deleted_added;
    *out_skipped_nested_deleted = result.skipped_nested_deleted;
    *out_patch = new radicle_plugin{std::move(result.plugin)};
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_parse_reference_remap_list(const char* text, char*** out_rows, size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(text, out_rows, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "text, out_rows and out_count are required");
  radicle_c_detail::zero_outs(out_rows, out_count);
  return guarded_mutation("unknown exception while parsing a reference remap list", [&] {
    const auto list = fo4::parse_reference_remap_list(text);
    std::vector<std::string> rows;
    for (const auto& entry : list.entries) {
      rows.push_back("entry\t" + std::to_string(entry.line) + "\t" + entry.from + "\t" + entry.to + "\t" +
                     entry.signature + "\t" + entry.old_editor_id + "\t" + entry.new_editor_id);
    }
    for (const auto& message : list.messages) rows.push_back("message\t" + message);
    return copy_strings(rows, out_rows, out_count);
  });
}

}  // extern "C"

// --- c_api_policy.cpp ---
namespace {

using namespace radicle_c_detail;
using fo4::policy::OfficialEdition;

OfficialEdition to_edition(int32_t include_ae) {
  return include_ae != 0 ? OfficialEdition::ae : OfficialEdition::og_ng;
}

}  // namespace

extern "C" {

int32_t radicle_policy_is_official_plugin_name(const char* name) {
  if (name == nullptr) return 0;
  try {
    return fo4::policy::is_official_plugin_name(name) ? 1 : 0;
  } catch (...) {
    return 0;
  }
}

int32_t radicle_policy_is_official_master_plugin_name(const char* name) {
  if (name == nullptr) return 0;
  try {
    return fo4::policy::is_official_master_plugin_name(name) ? 1 : 0;
  } catch (...) {
    return 0;
  }
}

int32_t radicle_policy_is_creation_club_plugin_name(const char* name) {
  if (name == nullptr) return 0;
  try {
    return fo4::policy::is_creation_club_plugin_name(name) ? 1 : 0;
  } catch (...) {
    return 0;
  }
}

int32_t radicle_policy_is_official_archive_name(const char* name) {
  if (name == nullptr) return 0;
  try {
    return fo4::policy::is_official_archive_name(name) ? 1 : 0;
  } catch (...) {
    return 0;
  }
}

int32_t radicle_policy_is_creation_club_archive_name(const char* name) {
  if (name == nullptr) return 0;
  try {
    return fo4::policy::is_creation_club_archive_name(name) ? 1 : 0;
  } catch (...) {
    return 0;
  }
}

radicle_status radicle_policy_official_master_plugins(int32_t include_ae, char*** out_names, size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(out_names, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_names and out_count are required");
  radicle_c_detail::zero_outs(out_names, out_count);
  return guard_exceptions("unknown exception while listing official master plugins", [&] {
    const auto span = fo4::policy::official_master_plugins(to_edition(include_ae));
    std::vector<std::string> names;
    names.reserve(span.size());
    for (const auto name : span) names.emplace_back(name);
    return copy_strings(names, out_names, out_count);
  });
}

radicle_status radicle_policy_official_archive_stems(int32_t include_ae, char*** out_stems, size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(out_stems, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_stems and out_count are required");
  radicle_c_detail::zero_outs(out_stems, out_count);
  return guard_exceptions("unknown exception while listing official archive stems", [&] {
    const auto span = fo4::policy::official_archive_stems(to_edition(include_ae));
    std::vector<std::string> stems;
    stems.reserve(span.size());
    for (const auto stem : span) stems.emplace_back(stem);
    return copy_strings(stems, out_stems, out_count);
  });
}

}  // extern "C"
