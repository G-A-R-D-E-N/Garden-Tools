#include "fo4/c_api_save.h"
#include "fo4/c_api_actor_state.h"
#include "fo4/c_api_loadorder.h"

#include "c_api_env_internal.hpp"

#include "fo4/save/save_file.hpp"
#include "fo4/actor_state/actor_state.hpp"
#include "fo4/core/ini.hpp"
#include "fo4/environment/strings.hpp"

#include <iterator>

// --- c_api_save_cleaner.cpp ---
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
  if (active_plugin_count == 0U) return true;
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
  if (c_opts == nullptr) return true;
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

  if (!read_active_plugins(c_opts->active_plugins, c_opts->active_plugin_count, out.active_load_order, error)) return false;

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

radicle_status apply_clean_file(const char* fos_path, std::optional<std::span<const std::byte>> checked_bytes,
    const char* output_path, const radicle_save_clean_options* options, radicle_save_clean_report* out_report) {
  if (out_report != nullptr) *out_report = {};
  if (fos_path == nullptr || *fos_path == '\0' ||
      output_path == nullptr || *output_path == '\0' ||
      out_report == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "non-empty fos_path, output_path, and out_report are required");
  }
  return guard_io_exceptions("unknown exception while cleaning save file", [&] {
    fo4::save::SaveCleanOptions cpp_opts;
    std::string error;
    if (!build_cpp_options(options, false, cpp_opts, error)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, error.c_str());
    const bool create_backup = (options == nullptr) || (options->create_backup != 0);
    fo4::save::SaveCleanResult result;
    if (!fo4::save::clean_save_file(utf8_path(fos_path), utf8_path(output_path),
                                    cpp_opts, create_backup, result, error, checked_bytes)) {
      return fail(RADICLE_STATUS_IO_ERROR, error.c_str());
    }
    fill_c_report(result, *out_report);
    return RADICLE_STATUS_OK;
  });
}

}  // namespace

extern "C" {

radicle_status radicle_save_analyze(const uint8_t* fos_bytes,  size_t fos_size,  const char* const* active_plugins, 
    size_t active_plugin_count,  const uint8_t* f4se_bytes,  size_t f4se_size,  radicle_save_health* out_health) {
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
    const auto fos_span = radicle_c_detail::as_bytes(fos_bytes, fos_size);
    std::optional<std::span<const std::byte>> f4se_span;
    if (f4se_bytes != nullptr) f4se_span = radicle_c_detail::as_bytes(f4se_bytes, f4se_size);
    fo4::save::SaveHealthReport report;
    if (!fo4::save::analyze_save_health(fos_span, load_order, f4se_span, report, error)) {
      return fail(RADICLE_STATUS_PARSE_ERROR, error.c_str());
    }
    fill_c_health(report, *out_health);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_save_analyze_file(const char* fos_path,  const char* const* active_plugins, 
    size_t active_plugin_count,  radicle_save_health* out_health) {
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

radicle_status radicle_save_missing_plugins(const uint8_t* fos_bytes, size_t fos_size,
                                            const char* const* active_plugins, size_t active_plugin_count,
                                            int32_t* out_comparable, char*** out_full_names, size_t* out_full_count,
                                            char*** out_light_names, size_t* out_light_count) {
  clear_error();
  if (out_comparable != nullptr)
    *out_comparable = 0;
  if (out_full_names != nullptr)
    *out_full_names = nullptr;
  if (out_full_count != nullptr)
    *out_full_count = 0;
  if (out_light_names != nullptr)
    *out_light_names = nullptr;
  if (out_light_count != nullptr)
    *out_light_count = 0;
  if ((fos_bytes == nullptr && fos_size != 0U) || out_comparable == nullptr || out_full_names == nullptr ||
      out_full_count == nullptr || out_light_names == nullptr || out_light_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "fos_bytes and every output are required");
  }
  return guard_exceptions("unknown exception while checking the save's plugins", [&] {
    std::vector<std::string> load_order;
    std::string error;
    if (!read_active_plugins(active_plugins, active_plugin_count, load_order, error)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, error.c_str());
    }
    fo4::save::SaveHeader header;
    if (!fo4::save::parse_save_header(radicle_c_detail::as_bytes(fos_bytes, fos_size), header, error)) {
      return fail(RADICLE_STATUS_PARSE_ERROR, error.c_str());
    }
    const auto check = fo4::save::check_save_plugins(header, load_order);
    const auto full = copy_strings(check.missing_plugins, out_full_names, out_full_count);
    if (full != RADICLE_STATUS_OK)
      return full;
    const auto light = copy_strings(check.missing_light_plugins, out_light_names, out_light_count);
    if (light != RADICLE_STATUS_OK) {
      free_string_array_keep_error(*out_full_names, *out_full_count);
      *out_full_names = nullptr;
      *out_full_count = 0;
      return light;
    }
    *out_comparable = check.comparable ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_save_preview_clean(const uint8_t* fos_bytes,  size_t fos_size, 
    const radicle_save_clean_options* options,  radicle_save_clean_report* out_report) {
  clear_error();
  if (out_report != nullptr) *out_report = {};
  if ((fos_bytes == nullptr && fos_size != 0U) || out_report == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "fos_bytes and out_report are required");
  }
  return guard_exceptions("unknown exception while previewing save clean", [&] {
    fo4::save::SaveCleanOptions cpp_opts;
    std::string error;
    if (!build_cpp_options(options, true, cpp_opts, error)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, error.c_str());
    const auto fos_span = radicle_c_detail::as_bytes(fos_bytes, fos_size);
    fo4::save::SaveCleanResult result;
    if (!fo4::save::clean_save(fos_span, cpp_opts, result, error)) return fail(RADICLE_STATUS_PARSE_ERROR, error.c_str());
    fill_c_report(result, *out_report);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_save_apply_clean(const uint8_t* fos_bytes,  size_t fos_size, 
    const radicle_save_clean_options* options,  radicle_save_clean_report* out_report,  uint8_t** out_bytes, 
    size_t* out_size) {
  clear_error();
  radicle_c_detail::zero_outs(out_report, out_bytes);
  if (out_size != nullptr) *out_size = 0U;
  if ((fos_bytes == nullptr && fos_size != 0U) || out_report == nullptr ||
      out_bytes == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "fos_bytes, out_report, out_bytes, and out_size are required");
  }
  return guard_exceptions("unknown exception while cleaning save bytes", [&] {
    fo4::save::SaveCleanOptions cpp_opts;
    std::string error;
    if (!build_cpp_options(options, false, cpp_opts, error)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, error.c_str());
    const auto fos_span = radicle_c_detail::as_bytes(fos_bytes, fos_size);
    fo4::save::SaveCleanResult result;
    if (!fo4::save::clean_save(fos_span, cpp_opts, result, error)) return fail(RADICLE_STATUS_PARSE_ERROR, error.c_str());
    if (!result.cleaned_bytes.empty()) {
      uint8_t* buffer = radicle_alloc_bytes(result.cleaned_bytes.size());
      if (buffer == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate cleaned save buffer");
      std::memcpy(buffer, result.cleaned_bytes.data(), result.cleaned_bytes.size());
      *out_bytes = buffer;
      *out_size = result.cleaned_bytes.size();
    }
    fill_c_report(result, *out_report);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_save_apply_clean_file(const char* fos_path,  const char* output_path, 
    const radicle_save_clean_options* options,  radicle_save_clean_report* out_report) {
  clear_error();
  return apply_clean_file(fos_path, std::nullopt, output_path, options, out_report);
}

radicle_status radicle_save_apply_checked_clean_file(const char* fos_path,  const uint8_t* checked_bytes,
    size_t checked_size,  const char* output_path,  const radicle_save_clean_options* options,
    radicle_save_clean_report* out_report) {
  clear_error();
  if (checked_bytes == nullptr || checked_size == 0U) {
    if (out_report != nullptr) *out_report = {};
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "checked_bytes is required");
  }
  return apply_clean_file(fos_path, std::as_bytes(std::span{checked_bytes, checked_size}), output_path, options,
                          out_report);
}

}

// --- c_api_actor_state.cpp ---
namespace as = fo4::actor_state;

static_assert(RADICLE_ACTOR_STATE_FORMAT_VERSION == as::kFormatVersion);
static_assert(RADICLE_ACTOR_STATE_MAX_STRING_BYTES == as::kMaxStringBytes);
static_assert(RADICLE_ACTOR_STATE_MAX_LIST_ENTRIES == as::kMaxListEntries);
static_assert(RADICLE_ACTOR_FLAG_ENABLED == as::kFlagEnabled);
static_assert(RADICLE_ACTOR_FLAG_DELETED == as::kFlagDeleted);
static_assert(RADICLE_ACTOR_FLAG_DEAD == as::kFlagDead);
static_assert(sizeof(radicle_actor_ref_kind) == sizeof(std::int32_t));
static_assert(static_cast<int>(RADICLE_ACTOR_REF_PLUGIN) == static_cast<int>(as::RefKind::PluginReference));
static_assert(static_cast<int>(RADICLE_ACTOR_REF_CREATED) == static_cast<int>(as::RefKind::CreatedReference));

// Invariant: the view points into the record and the vectors below; it is built once after decode and the handle is never moved.
struct radicle_actor_state_decoded {
  as::ActorStateRecord record;
  std::vector<radicle_actor_inventory_delta> inventory;
  std::vector<radicle_actor_value_modifier> actor_values;
  std::vector<radicle_actor_faction_rank> factions;
  radicle_actor_state view{};
};

namespace {

using namespace radicle_c_detail;

std::string text_from(const char* text, size_t size) {
  if (size > as::kMaxStringBytes) throw std::invalid_argument("text is above the string cap");
  if (size == 0) return {};
  if (text == nullptr) throw std::invalid_argument("text is NULL with a non-zero size");
  return std::string(text, size);
}

template <typename T>
void check_list(const T* items, size_t count) {
  if (count > as::kMaxListEntries) throw std::invalid_argument("list is above the entry cap");
  if (count != 0 && items == nullptr) throw std::invalid_argument("list is NULL with a non-zero count");
}

as::FormKey form_from(const radicle_actor_form_key& key) {
  as::FormKey out;
  out.plugin = text_from(key.plugin, key.plugin_size);
  out.local_id = key.local_id;
  return out;
}

// Invariant: ref.kind is read as its int32 bytes; an enum object holding an unlisted value is never compared or converted.
as::RefIdentity ref_from(const radicle_actor_ref& ref) {
  std::int32_t kind = 0;
  std::memcpy(&kind, &ref.kind, sizeof kind);
  if (kind != RADICLE_ACTOR_REF_PLUGIN && kind != RADICLE_ACTOR_REF_CREATED) {
    throw std::invalid_argument("reference kind is not a radicle_actor_ref_kind");
  }
  as::RefIdentity out;
  out.kind = static_cast<as::RefKind>(kind);
  out.form = form_from(ref.form);
  out.created_id = ref.created_id;
  out.base = form_from(ref.base);
  out.spawn_seed = ref.spawn_seed;
  return out;
}

as::ActorStateRecord record_from(const radicle_actor_state& state) {
  as::ActorStateRecord out;
  out.ref = ref_from(state.ref);
  out.flags = state.flags;
  out.cell = form_from(state.cell);
  std::copy(std::begin(state.position), std::end(state.position), out.transform.position.begin());
  std::copy(std::begin(state.rotation), std::end(state.rotation), out.transform.rotation.begin());
  out.transform.scale = state.scale;

  check_list(state.inventory, state.inventory_count);
  out.inventory.reserve(state.inventory_count);
  for (size_t i = 0; i < state.inventory_count; ++i) {
    out.inventory.push_back({form_from(state.inventory[i].item), state.inventory[i].count});
  }
  check_list(state.actor_values, state.actor_value_count);
  out.actor_values.reserve(state.actor_value_count);
  for (size_t i = 0; i < state.actor_value_count; ++i) {
    const radicle_actor_value_modifier& modifier = state.actor_values[i];
    out.actor_values.push_back({text_from(modifier.actor_value, modifier.actor_value_size), modifier.value});
  }
  check_list(state.factions, state.faction_count);
  out.factions.reserve(state.faction_count);
  for (size_t i = 0; i < state.faction_count; ++i) {
    out.factions.push_back({form_from(state.factions[i].faction), state.factions[i].rank});
  }

  out.forced_package = form_from(state.forced_package);
  out.current_package = form_from(state.current_package);
  if (state.has_combat_target != 0 && state.has_combat_target != 1) throw std::invalid_argument("has_combat_target must be 0 or 1");
  if (state.has_combat_target == 1) out.combat_target = ref_from(state.combat_target);
  out.bounty = state.bounty;
  out.spawn_level = state.spawn_level;
  if (state.unknown_tail_size != 0 && state.unknown_tail == nullptr) {
    throw std::invalid_argument("unknown_tail is NULL with a non-zero size");
  }
  if (state.unknown_tail_size != 0) out.unknown_tail.assign(state.unknown_tail, state.unknown_tail + state.unknown_tail_size);
  return out;
}

radicle_actor_form_key form_to(const as::FormKey& key) {
  radicle_actor_form_key out{};
  out.plugin = key.plugin.data();
  out.plugin_size = key.plugin.size();
  out.local_id = key.local_id;
  return out;
}

radicle_actor_ref ref_to(const as::RefIdentity& ref) {
  radicle_actor_ref out{};
  out.kind = static_cast<radicle_actor_ref_kind>(ref.kind);
  out.form = form_to(ref.form);
  out.created_id = ref.created_id;
  out.base = form_to(ref.base);
  out.spawn_seed = ref.spawn_seed;
  return out;
}

void build_view(radicle_actor_state_decoded& decoded) {
  const as::ActorStateRecord& record = decoded.record;
  for (const as::InventoryDelta& delta : record.inventory) {
    decoded.inventory.push_back({form_to(delta.item), delta.count});
  }
  for (const as::ActorValueModifier& modifier : record.actor_values) {
    decoded.actor_values.push_back({modifier.actor_value.data(), modifier.actor_value.size(), modifier.value});
  }
  for (const as::FactionRank& faction : record.factions) {
    decoded.factions.push_back({form_to(faction.faction), faction.rank});
  }

  radicle_actor_state view{};
  view.ref = ref_to(record.ref);
  view.flags = record.flags;
  view.cell = form_to(record.cell);
  std::copy(record.transform.position.begin(), record.transform.position.end(), std::begin(view.position));
  std::copy(record.transform.rotation.begin(), record.transform.rotation.end(), std::begin(view.rotation));
  view.scale = record.transform.scale;
  view.inventory = decoded.inventory.empty() ? nullptr : decoded.inventory.data();
  view.inventory_count = decoded.inventory.size();
  view.actor_values = decoded.actor_values.empty() ? nullptr : decoded.actor_values.data();
  view.actor_value_count = decoded.actor_values.size();
  view.factions = decoded.factions.empty() ? nullptr : decoded.factions.data();
  view.faction_count = decoded.factions.size();
  view.forced_package = form_to(record.forced_package);
  view.current_package = form_to(record.current_package);
  if (record.combat_target.has_value()) {
    view.has_combat_target = 1;
    view.combat_target = ref_to(*record.combat_target);
  }
  view.bounty = record.bounty;
  view.spawn_level = record.spawn_level;
  view.unknown_tail = record.unknown_tail.empty() ? nullptr : record.unknown_tail.data();
  view.unknown_tail_size = record.unknown_tail.size();
  decoded.view = view;
}

}  // namespace

extern "C" {

radicle_status radicle_actor_state_encode(const radicle_actor_state* state, uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  radicle_c_detail::zero_outs(out_bytes, out_size);
  if (!radicle_c_detail::all_present(state, out_bytes, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "state, out_bytes and out_size are required");
  return guard_exceptions("unknown exception while encoding actor state", [&] {
    const std::vector<std::uint8_t> bytes = as::encode(record_from(*state));
    auto* buffer = static_cast<uint8_t*>(std::malloc(bytes.size()));
    if (buffer == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate the actor state blob");
    std::memcpy(buffer, bytes.data(), bytes.size());
    *out_bytes = buffer;
    *out_size = bytes.size();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_actor_state_decode(const uint8_t* data, size_t size, radicle_actor_state_decoded** out) {
  clear_error();
  if (out != nullptr) *out = nullptr;
  if ((data == nullptr && size != 0) || out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "data (unless size is 0) and out are required");
  }
  return guard_exceptions("unknown exception while decoding actor state", [&] {
    auto handle = std::make_unique<radicle_actor_state_decoded>();
    handle->record = as::decode(std::span<const std::uint8_t>(data, size));
    build_view(*handle);
    *out = handle.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_actor_state_view(const radicle_actor_state_decoded* decoded, radicle_actor_state* out_state) {
  clear_error();
  if (out_state != nullptr) *out_state = {};
  if (!radicle_c_detail::all_present(decoded, out_state))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "decoded and out_state are required");
  *out_state = decoded->view;
  return RADICLE_STATUS_OK;
}

void radicle_actor_state_free(radicle_actor_state_decoded* decoded) {
  clear_error();
  delete decoded;
}

}  // extern "C"

// --- c_api_ini.cpp ---
struct radicle_ini {
  fo4::core::IniDocument value;
};

namespace {

using namespace radicle_c_detail;

}  // namespace

extern "C" {

radicle_status radicle_ini_create(radicle_ini** out) {
  clear_error();
  if (out != nullptr) *out = nullptr;
  if (out == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out is required");
  return guard_exceptions("unknown exception while creating an INI document", [&] {
    auto handle = std::make_unique<radicle_ini>();
    *out = handle.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_parse_text(const char* text, size_t size, radicle_ini** out) {
  clear_error();
  if (out != nullptr) *out = nullptr;
  if ((text == nullptr && size != 0) || out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "text (unless size is 0) and out are required");
  }
  return guard_exceptions("unknown exception while parsing INI text", [&] {
    auto handle = std::make_unique<radicle_ini>();
    if (size > 0) handle->value.parse_and_merge(std::string_view(text, size));
    *out = handle.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_merge_text(radicle_ini* ini, const char* text, size_t size) {
  clear_error();
  if (ini == nullptr || (text == nullptr && size != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ini and text (unless size is 0) are required");
  }
  return guard_exceptions("unknown exception while merging INI text", [&] {
    if (size > 0) ini->value.parse_and_merge(std::string_view(text, size));
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_load_file(radicle_ini* ini, const char* path) {
  clear_error();
  if (ini == nullptr || path == nullptr || *path == '\0') {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ini and non-empty path are required");
  }
  return guard_io_exceptions("unknown exception while loading an INI file", [&] {
    std::string error;
    if (!ini->value.load_file(utf8_path(path), error)) return fail(RADICLE_STATUS_IO_ERROR, error.c_str());
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_load_fo4_cascade(const char* config_dir, radicle_ini** out) {
  clear_error();
  if (out != nullptr) *out = nullptr;
  if (config_dir == nullptr || *config_dir == '\0' || out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "non-empty config_dir and out are required");
  }
  return guard_io_exceptions("unknown exception while loading Fallout 4 INI cascade", [&] {
    auto handle = std::make_unique<radicle_ini>();
    std::string error;
    if (!handle->value.load_fo4_cascade(utf8_path(config_dir), error)) return fail(RADICLE_STATUS_IO_ERROR, error.c_str());
    *out = handle.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_get_string(const radicle_ini* ini,  const char* section,  const char* key, 
    const char** out_value) {
  clear_error();
  if (out_value != nullptr) *out_value = nullptr;
  if (!radicle_c_detail::all_present(ini, section, key, out_value))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ini, section, key, and out_value are required");
  return guard_exceptions("unknown exception while reading INI string", [&] {
    const auto found = ini->value.get_string(section, key);
    if (!found.has_value()) return fail(RADICLE_STATUS_NOT_FOUND, "INI key not found");
    *out_value = found->data();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_get_int(const radicle_ini* ini, const char* section, const char* key, int64_t* out_value) {
  clear_error();
  if (out_value != nullptr) *out_value = 0;
  if (!radicle_c_detail::all_present(ini, section, key, out_value))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ini, section, key, and out_value are required");
  return guard_exceptions("unknown exception while reading INI integer", [&] {
    if (!ini->value.has(section, key)) return fail(RADICLE_STATUS_NOT_FOUND, "INI key not found");
    const auto parsed = ini->value.get_int(section, key);
    if (!parsed.has_value()) return fail(RADICLE_STATUS_PARSE_ERROR, "INI value is not a valid integer");
    *out_value = *parsed;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_get_float(const radicle_ini* ini, const char* section, const char* key, double* out_value) {
  clear_error();
  if (out_value != nullptr) *out_value = 0.0;
  if (!radicle_c_detail::all_present(ini, section, key, out_value))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ini, section, key, and out_value are required");
  return guard_exceptions("unknown exception while reading INI float", [&] {
    if (!ini->value.has(section, key)) return fail(RADICLE_STATUS_NOT_FOUND, "INI key not found");
    const auto parsed = ini->value.get_float(section, key);
    if (!parsed.has_value()) return fail(RADICLE_STATUS_PARSE_ERROR, "INI value is not a valid floating-point number");
    *out_value = *parsed;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_get_bool(const radicle_ini* ini, const char* section, const char* key, int32_t* out_value) {
  clear_error();
  if (out_value != nullptr) *out_value = 0;
  if (!radicle_c_detail::all_present(ini, section, key, out_value))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ini, section, key, and out_value are required");
  return guard_exceptions("unknown exception while reading INI boolean", [&] {
    if (!ini->value.has(section, key)) return fail(RADICLE_STATUS_NOT_FOUND, "INI key not found");
    const auto parsed = ini->value.get_bool(section, key);
    if (!parsed.has_value()) return fail(RADICLE_STATUS_PARSE_ERROR, "INI value is not a valid boolean");
    *out_value = *parsed ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_section_count(const radicle_ini* ini, size_t* out_count) {
  clear_error();
  if (out_count != nullptr) *out_count = 0;
  if (!radicle_c_detail::all_present(ini, out_count)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ini and out_count are required");
  *out_count = ini->value.section_count();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_ini_entry_count(const radicle_ini* ini, size_t* out_count) {
  clear_error();
  if (out_count != nullptr) *out_count = 0;
  if (!radicle_c_detail::all_present(ini, out_count)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ini and out_count are required");
  *out_count = ini->value.entry_count();
  return RADICLE_STATUS_OK;
}

void radicle_ini_free(radicle_ini* ini) {
  clear_error();
  delete ini;
}

}

// --- c_api_strings.cpp ---
struct radicle_strings {
  const radicle_env* env{nullptr};
  fo4::env::StringTables value;
  std::vector<std::array<std::string, 3>> paths;
};

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

std::optional<fo4::env::StringSource> to_source(const radicle_string_source& source) {
  switch (radicle_c_detail::enum_bits(source)) {
  case RADICLE_STRING_SOURCE_NORMAL:
    return fo4::env::StringSource::normal;
  case RADICLE_STRING_SOURCE_DL:
    return fo4::env::StringSource::dl;
  case RADICLE_STRING_SOURCE_IL:
    return fo4::env::StringSource::il;
  }
  return std::nullopt;
}

radicle_status found_text(std::optional<std::string_view> text, const char** out_text, size_t* out_size) {
  if (!text) return fail(RADICLE_STATUS_NOT_FOUND, "string not found");
  *out_text = text->data();
  if (out_size != nullptr) *out_size = text->size();
  return RADICLE_STATUS_OK;
}

}  // namespace

namespace radicle_c_env_detail {

bool strings_belong_to(const radicle_strings* strings, const radicle_env* env) noexcept {
  return strings != nullptr && strings->env == env;
}

std::optional<std::string> strings_display_name(const radicle_strings* strings,
                                                std::size_t plugin_index,
                                                std::uint32_t string_id) {
  const auto text = strings->value.lookup(plugin_index, fo4::env::StringSource::normal, string_id);
  if (!text) return std::nullopt;
  return fo4::text::bytes_to_utf8(*text);
}

const fo4::env::StringTables* bound_string_tables(const radicle_strings* strings,
                                                  const radicle_env* env,
                                                  bool& mismatch) {
  mismatch = strings != nullptr && strings->env != env;
  if (strings == nullptr || mismatch) return nullptr;
  return &strings->value;
}

radicle_status load_strings(const radicle_env* env,
                            const char* strings_dir,
                            const char* language,
                            const fo4::archive::AssetResolver* assets,
                            radicle_strings** out_strings) {
  clear_error();
  if (env == nullptr || language == nullptr || out_strings == nullptr || (strings_dir == nullptr && assets == nullptr)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, language and out_strings are required, and strings_dir or assets");
  }
  *out_strings = nullptr;
  return guarded("unknown exception while loading string tables", [&] {
    auto strings = std::make_unique<radicle_strings>();
    strings->env = env;
    strings->value = strings_dir == nullptr
                         ? fo4::env::StringTables::load_from_assets(env->value, language, *assets)
                         : fo4::env::StringTables::load(env->value, utf8_path(strings_dir), language, assets);
    strings->paths.resize(env->value.plugins().size());
    for (std::size_t plugin = 0; plugin < strings->paths.size(); ++plugin) {
      for (const auto source : {fo4::env::StringSource::normal, fo4::env::StringSource::dl,
                                fo4::env::StringSource::il}) {
        if (const auto* path = strings->value.table_path(plugin, source)) {
          const auto utf8 = path->u8string();
          strings->paths[plugin][static_cast<std::size_t>(source)].assign(utf8.begin(), utf8.end());
        }
      }
    }
    *out_strings = strings.release();
    return RADICLE_STATUS_OK;
  });
}

}  // namespace radicle_c_env_detail

extern "C" {

radicle_status radicle_string_source_for(const char* record_signature,  const char* subrecord_signature, 
    radicle_string_source* out_source) {
  clear_error();
  const auto record = to_signature(record_signature);
  const auto subrecord = to_signature(subrecord_signature);
  if (!record || !subrecord || out_source == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "two four-character signatures and out_source are required");
  }
  *out_source = static_cast<radicle_string_source>(fo4::env::string_source(*record, *subrecord));
  return RADICLE_STATUS_OK;
}

void radicle_strings_destroy(radicle_strings* strings) {
  clear_error();
  delete strings;
}

radicle_status radicle_strings_table_path(const radicle_strings* strings,  size_t plugin_index, 
    radicle_string_source source,  const char** out_path) {
  clear_error();
  const auto kind = to_source(source);
  if (strings == nullptr || !kind || out_path == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "strings, a valid source and out_path are required");
  }
  *out_path = nullptr;
  if (plugin_index >= strings->paths.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin index is out of range");
  const auto& path = strings->paths[plugin_index][static_cast<std::size_t>(*kind)];
  if (path.empty()) return fail(RADICLE_STATUS_NOT_FOUND, "no string table for this plugin and source");
  *out_path = path.c_str();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_strings_lookup(const radicle_strings* strings,  size_t plugin_index, 
    radicle_string_source source,  uint32_t string_id,  const char** out_text,  size_t* out_size) {
  clear_error();
  const auto kind = to_source(source);
  if (strings == nullptr || !kind || out_text == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "strings, a valid source and out_text are required");
  }
  *out_text = nullptr;
  if (out_size != nullptr) *out_size = 0;
  if (plugin_index >= strings->paths.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin index is out of range");
  return found_text(strings->value.lookup(plugin_index, *kind, string_id), out_text, out_size);
}

radicle_status radicle_strings_resolve_name(const radicle_strings* strings,  const radicle_record* record, 
    const char** out_text,  size_t* out_size) {
  clear_error();
  if (!radicle_c_detail::all_present(strings, record, out_text))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "strings, record and out_text are required");
  if (!belongs_to_env(strings->env, to_ref(record))) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record does not belong to this environment");
  }
  *out_text = nullptr;
  if (out_size != nullptr) *out_size = 0;
  return guarded("unknown exception while resolving a record name", [&] {
    return found_text(strings->value.resolve_name(strings->env->value, *to_ref(record)), out_text, out_size);
  });
}

}  // extern "C"
