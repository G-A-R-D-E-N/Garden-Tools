#include "fo4/c_api_pet_write.h"
#include "fo4/c_api_search.h"
#include "fo4/c_api_conflict.h"
#include "fo4/c_api_duplicate_formid.h"

#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_json_reply.hpp"

#include "fo4/localization/strings.hpp"
#include "fo4/patch/override_patch.hpp"
#include "fo4/plugin/copy_localization.hpp"
#include "fo4/plugin/maintenance.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/checks/plugin_validation.hpp"
#include "fo4/graph/record_search.hpp"
#include "fo4/checks/conflict_kind.hpp"

#include "fo4/plugin_core/reader.hpp"
#include "fo4/io/path_text.hpp"

#include <algorithm>
#include <new>
#include <cctype>
#include <cstdio>
#include <regex>

// --- c_api_pet_maintenance.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

radicle_status fail_first(const std::string& message, const fo4::FormKey& key) {
  return fail(RADICLE_STATUS_INVALID_ARGUMENT,
              (key.owner().empty() ? message : message + key.to_string()).c_str());
}

template <class Fn>
radicle_status checked(const char* what, Fn&& fn) {
  return guarded(what, [&] {
    try {
      return fn();
    } catch (const std::invalid_argument& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_compact_to_esl(radicle_plugin* plugin, size_t* out_remapped, uint32_t* out_next_id) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, out_remapped, out_next_id))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, out_remapped and out_next_id are required");
  radicle_c_detail::zero_outs(out_remapped, out_next_id);
  return checked("unknown exception while compacting into the light range", [&] {
    const auto result = fo4::compact_to_esl(plugin->value);
    switch (result.status) {
      case fo4::EslCompactionStatus::compacted:
      case fo4::EslCompactionStatus::already_compatible:
        *out_remapped = result.remapped;
        *out_next_id = result.next_form_id;
        return RADICLE_STATUS_OK;
      case fo4::EslCompactionStatus::capacity_exceeded:
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin has more native records than the light range holds");
      case fo4::EslCompactionStatus::blocked_nested_records:
        return fail_first("records nested in cell groups block the compaction, first is ",
                          result.blockers.empty() ? fo4::FormKey{} : result.blockers.front().key);
      case fo4::EslCompactionStatus::rekey_failed:
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a record could not be rekeyed into the light range");
    }
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown ESL compaction status");
  });
}

radicle_status radicle_plugin_set_light_flag(radicle_plugin* plugin, int32_t light) {
  clear_error();
  if (plugin == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin is required");
  return checked("unknown exception while setting the light flag", [&] {
    plugin->value = fo4::set_plugin_light_flag(plugin->value, light != 0);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_clean_deleted(radicle_plugin* plugin, size_t* out_undeleted, size_t* out_skipped) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, out_undeleted, out_skipped))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, out_undeleted and out_skipped are required");
  radicle_c_detail::zero_outs(out_undeleted, out_skipped);
  return checked("unknown exception while cleaning deleted records", [&] {
    const auto result = fo4::clean_deleted_records(plugin->value);
    *out_undeleted = result.undeleted;
    *out_skipped = result.skipped + result.not_reference;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_remove_record(radicle_plugin* plugin, radicle_form_key key) {
  clear_error();
  const auto form_key = to_form_key(key);
  if (plugin == nullptr || !form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and a valid record key are required");
  return checked("unknown exception while removing a record", [&] {
    fo4::assign_record_form_keys(plugin->value);
    if (fo4::remove_records(plugin->value, std::span<const fo4::FormKey>(&*form_key, 1)) == 0) {
      return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_renumber_form_id(radicle_plugin* plugin,  radicle_form_key key,  uint32_t new_local_id, 
    int32_t repoint_links,  radicle_form_key* out_key) {
  clear_error();
  const auto form_key = to_form_key(key);
  if (plugin == nullptr || !form_key || out_key == nullptr || new_local_id > fo4::k_full_local_mask) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key, a 24-bit new id and out_key are required");
  }
  *out_key = {nullptr, 0};
  return checked("unknown exception while renumbering a record", [&] {
    fo4::assign_record_form_keys(plugin->value);
    switch (fo4::renumber_local_record(plugin->value, *form_key, fo4::LocalFormId{new_local_id},
                                       repoint_links != 0)) {
      case fo4::RecordRenumberStatus::record_missing:
        return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
      case fo4::RecordRenumberStatus::not_local:
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "only records the plugin owns can be renumbered");
      case fo4::RecordRenumberStatus::target_exists:
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "another record already holds the new id");
      case fo4::RecordRenumberStatus::renumbered:
        *out_key = {plugin->value.key.filename().data(), new_local_id};
        return RADICLE_STATUS_OK;
      case fo4::RecordRenumberStatus::unchanged:
        *out_key = {plugin->value.key.filename().data(), form_key->local().value()};
        return RADICLE_STATUS_OK;
    }
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown renumber status");
  });
}

radicle_status radicle_plugin_renumber_all(radicle_plugin* plugin, uint32_t start_local_id, size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, out_count)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and out_count are required");
  *out_count = 0;
  return checked("unknown exception while renumbering the plugin", [&] {
    const auto result = fo4::renumber_all_local_records(plugin->value, start_local_id);
    switch (result.status) {
      case fo4::RenumberAllStatus::renumbered:
        *out_count = result.renumbered;
        return RADICLE_STATUS_OK;
      case fo4::RenumberAllStatus::unchanged:
      case fo4::RenumberAllStatus::no_records:
        return RADICLE_STATUS_OK;
      case fo4::RenumberAllStatus::blocked_nested_records:
        return fail_first("records nested in cell groups block the renumbering, first is ",
                          result.blockers.empty() ? fo4::FormKey{} : result.blockers.front());
      case fo4::RenumberAllStatus::out_of_range:
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the renumbered ids would leave the plugin's local id range");
      case fo4::RenumberAllStatus::rekey_failed:
        return fail_first("a record could not be renumbered, first is ",
                          result.blockers.empty() ? fo4::FormKey{} : result.blockers.front());
    }
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown renumber-all status");
  });
}

radicle_status radicle_plugin_copy_record_version(radicle_plugin* plugin,  const radicle_env* env, 
    const radicle_record* version,  int32_t overwrite,  radicle_record_copy_status* out_status) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, env, version, out_status))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, env, version and out_status are required");
  if (!belongs_to_env(env, to_ref(version))) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record does not belong to this environment");
  const auto& ref = *to_ref(version);
  return checked("unknown exception while copying a record version", [&] {
    auto next = plugin->value;
    radicle_record_copy_status copied = RADICLE_RECORD_COPY_INSERTED;
    const auto lookup = fo4::patch::environment_type_lookup(env->value, plugin->value);
    fo4::patch::validate_copy_owner_types(env->value, next, env->value.plugin(ref.plugin), ref.record->form_key);
    const auto& from = env->value.plugin(ref.plugin);
    const fo4::CopiedTextRequired text_required;
    std::optional<fo4::localization::LocalizationTables> tables;
    const auto copy = [&] {
      next = plugin->value;
      return fo4::copy_record_as_override(
          next, from, ref.record->form_key, overwrite != 0, lookup, tables ? &*tables : nullptr);
    };
    fo4::RecordCopyStatus status{};
    try {
      status = copy();
    } catch (const fo4::CopyLocalizationTablesMissing&) {
      tables = fo4::load_copy_source_tables(from);
      if (!tables) throw;
      status = copy();
    }
    switch (status) {
      case fo4::RecordCopyStatus::inserted: copied = RADICLE_RECORD_COPY_INSERTED; break;
      case fo4::RecordCopyStatus::replaced: copied = RADICLE_RECORD_COPY_REPLACED; break;
      case fo4::RecordCopyStatus::already_exists: copied = RADICLE_RECORD_COPY_ALREADY_EXISTS; break;
      case fo4::RecordCopyStatus::source_missing:
        return fail(RADICLE_STATUS_NOT_FOUND, "source record is not in its plugin");
      case fo4::RecordCopyStatus::source_containment_unsupported:
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "source record's containment cannot be reproduced");
    }
    plugin->value = std::move(next);
    *out_status = copied;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_retarget_links(radicle_plugin* plugin,  radicle_form_key record, 
    radicle_form_key from_key,  radicle_form_key to_key,  size_t* out_changed) {
  clear_error();
  const auto record_key = to_form_key(record);
  const auto from = to_form_key(from_key);
  const auto to = to_form_key(to_key);
  if (plugin == nullptr || !record_key || !from || !to || out_changed == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a record, from, to and out_changed are required");
  }
  *out_changed = 0;
  return checked("unknown exception while retargeting links", [&] {
    fo4::assign_record_form_keys(plugin->value);
    if (fo4::find_record(plugin->value, *record_key) == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
    *out_changed = fo4::rekey_record_form_links(plugin->value, *record_key, *from, *to);
    return RADICLE_STATUS_OK;
  });
}

}

// --- c_api_search.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

constexpr size_t k_default_search_limit = 500;
constexpr uint32_t k_all_category_bits = 127;

const fo4::ConflictGraph& env_graph(const radicle_env& env) {
  std::call_once(env.graph_once, [&] {
    std::vector<const fo4::Plugin*> plugins;
    for (size_t i = 0; i < env.value.plugins().size(); ++i) plugins.push_back(&env.value.plugin(i));
    env.graph = fo4::ConflictGraph::build(plugins);
  });
  return *env.graph;
}

std::string text_or_empty(const char* text) {
  return text == nullptr ? std::string{} : std::string(text);
}

std::vector<fo4::ConflictCategory> categories_from_mask(uint32_t mask) {
  if ((mask & ~k_all_category_bits) != 0) throw std::invalid_argument("conflict_category_mask has unknown bits");
  constexpr std::array<std::pair<uint32_t, fo4::ConflictCategory>, 7> table{{
      {RADICLE_CONFLICT_BIT_UNKNOWN, fo4::ConflictCategory::unknown},
      {RADICLE_CONFLICT_BIT_ONLY_ONE, fo4::ConflictCategory::only_one},
      {RADICLE_CONFLICT_BIT_NO_CONFLICT, fo4::ConflictCategory::no_conflict},
      {RADICLE_CONFLICT_BIT_BENIGN, fo4::ConflictCategory::benign},
      {RADICLE_CONFLICT_BIT_OVERRIDE, fo4::ConflictCategory::override_},
      {RADICLE_CONFLICT_BIT_CONFLICT, fo4::ConflictCategory::conflict},
      {RADICLE_CONFLICT_BIT_CRITICAL, fo4::ConflictCategory::critical},
  }};
  std::vector<fo4::ConflictCategory> out;
  for (const auto& [bit, category] : table) {
    if ((mask & bit) != 0) out.push_back(category);
  }
  return out;
}

std::vector<fo4::Signature> signatures_from(const radicle_record_search& query) {
  std::vector<fo4::Signature> out;
  if (query.signature_count == 0) return out;
  if (query.signatures == nullptr) throw std::invalid_argument("signatures is NULL");
  for (size_t i = 0; i < query.signature_count; ++i) {
    const auto signature = to_signature(query.signatures[i]);
    if (!signature) throw std::invalid_argument("signature must be four characters");
    out.push_back(*signature);
  }
  return out;
}

fo4::RecordSearchQuery search_query_from(const radicle_record_search& query) {
  fo4::RecordSearchQuery search;
  search.text = text_or_empty(query.text);
  search.form_id = text_or_empty(query.form_id);
  search.signatures = signatures_from(query);
  search.editor_id = text_or_empty(query.editor_id);
  search.editor_id_pattern = text_or_empty(query.editor_id_pattern);
  search.display_name = text_or_empty(query.display_name);
  search.field_value = text_or_empty(query.field_value);
  search.conflict_categories = categories_from_mask(query.conflict_category_mask);
  search.limit = query.limit == 0 ? k_default_search_limit : query.limit;
  return search;
}

std::vector<std::string> names_from(const char* const* names, size_t count) {
  if (count == 0) return {};
  if (names == nullptr) throw std::invalid_argument("name list is NULL");
  std::vector<std::string> out;
  for (size_t i = 0; i < count; ++i) out.push_back(text_or_empty(names[i]));
  return out;
}

fo4::ConflictRole role_named(const std::string& name) {
  for (int value = 0; value <= static_cast<int>(fo4::ConflictRole::loses); ++value) {
    const auto role = static_cast<fo4::ConflictRole>(value);
    if (fo4::conflict_role_name(role) == name) return role;
  }
  throw std::invalid_argument("unknown conflict role: " + name);
}

fo4::RecordSearchQuery filter_query_from(const radicle_record_filter& filter) {
  auto search = search_query_from(filter.search);
  for (const auto& name : names_from(filter.conflict_roles, filter.conflict_role_count)) {
    search.conflict_roles.push_back(role_named(name));
  }
  for (const auto& name : names_from(filter.base_signatures, filter.base_signature_count)) {
    const auto signature = to_signature(name.c_str());
    if (!signature) throw std::invalid_argument("base signature must be four characters");
    search.base_signatures.push_back(*signature);
  }
  search.plugins = names_from(filter.plugins, filter.plugin_count);
  search.offset = filter.offset;
  search.text_is_regex = filter.text_is_regex != 0;
  search.deleted = filter.deleted != 0;
  search.itm = filter.itm != 0;
  search.persistent = filter.persistent != 0;
  search.initially_disabled = filter.initially_disabled != 0;
  search.visible_when_distant = filter.visible_when_distant != 0;
  search.injected = filter.injected != 0;
  return search;
}

std::string_view change_name(fo4::RecordChange change) {
  switch (change) {
    case fo4::RecordChange::added:
      return "added";
    case fo4::RecordChange::removed:
      return "removed";
    case fo4::RecordChange::changed:
      return "changed";
  }
  return "changed";
}

std::string diff_row(const fo4::RecordDiff& diff) {
  std::string row = diff.key.to_string();
  row += '\t';
  row += change_name(diff.change);
  row += '\t';
  row += diff.signature.to_string();
  row += '\t';
  row += diff.header_changed ? "1" : "0";
  row += '\t';
  row += diff.placement_changed ? "1" : "0";
  row += '\t';
  for (std::size_t index = 0; index < diff.changed_subrecords.size(); ++index) {
    if (index != 0) row += ',';
    row += diff.changed_subrecords[index].to_string();
  }
  return row;
}

bool is_keyless_tes4(const fo4::RecordDiff& diff) {
  return diff.signature == fo4::Signature::from_string("TES4") && diff.key.to_string().empty();
}

nlohmann::json subrecord_rows(const fo4::Record* record) {
  if (record == nullptr) return nullptr;
  auto rows = nlohmann::json::array();
  for (const auto& sub : record->subrecords) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string hex;
    const auto shown = std::min<std::size_t>(sub.data.size(), 64);
    for (std::size_t i = 0; i < shown; ++i) {
      const auto byte = std::to_integer<unsigned>(sub.data[i]);
      if (i != 0) hex += ' ';
      hex += digits[byte >> 4];
      hex += digits[byte & 0xF];
    }
    if (sub.data.size() > shown) hex += " ...";
    std::string text;
    const bool terminated = !sub.data.empty() && sub.data.back() == std::byte{0};
    const bool printable = terminated && std::all_of(sub.data.begin(), sub.data.end() - 1, [](std::byte b) {
      const auto c = std::to_integer<unsigned char>(b);
      return c >= 0x20 && c < 0x7F;
    });
    if (printable) text.assign(reinterpret_cast<const char*>(sub.data.data()), sub.data.size() - 1);
    rows.push_back({{"Signature", sub.signature.to_string()}, {"Size", sub.data.size()},
                    {"Hex", std::move(hex)}, {"Text", std::move(text)}});
  }
  return rows;
}

nlohmann::json record_sides(const fo4::FormKey& key, const fo4::Record* before, const fo4::Record* after) {
  const auto count = std::max(before ? before->subrecords.size() : 0, after ? after->subrecords.size() : 0);
  auto differs = nlohmann::json::array();
  for (std::size_t i = 0; i < count; ++i) {
    const auto* a = before && i < before->subrecords.size() ? &before->subrecords[i] : nullptr;
    const auto* b = after && i < after->subrecords.size() ? &after->subrecords[i] : nullptr;
    differs.push_back(!a || !b || a->signature != b->signature || a->data != b->data);
  }
  return {{"FormKey", key.to_string()}, {"Before", subrecord_rows(before)},
          {"After", subrecord_rows(after)}, {"Differs", std::move(differs)}};
}

template <typename Query>
radicle_status run_search(const radicle_env* env,
                          const Query* query,
                          fo4::RecordSearchQuery (*build)(const Query&),
                          const radicle_strings* strings,
                          char*** out_strings,
                          size_t* out_count,
                          int32_t* out_truncated) {
  clear_error();
  if (env == nullptr || query == nullptr || out_strings == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, query, out_strings and out_count are required");
  }
  radicle_c_detail::zero_outs(out_strings, out_count);
  if (out_truncated != nullptr) *out_truncated = 0;
  if (strings != nullptr && !strings_belong_to(strings, env)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "strings do not belong to this environment");
  }
  return guarded("unknown exception while searching records", [&] {
    try {
      const auto search = build(*query);
      std::vector<const fo4::Plugin*> load_order;
      for (size_t i = 0; i < env->value.plugins().size(); ++i) load_order.push_back(&env->value.plugin(i));
      const bool needs_graph = !search.conflict_categories.empty() || !search.conflict_roles.empty() || search.itm;
      const fo4::ConflictGraph* graph = needs_graph ? &env_graph(*env) : nullptr;
      fo4::LocalizedNameResolver resolve_name;
      if (strings != nullptr) {
        resolve_name = [strings](std::size_t plugin_index, std::uint32_t string_id) {
          return strings_display_name(strings, plugin_index, string_id);
        };
      }
      const auto result = fo4::search_records(load_order, search, graph, {}, resolve_name);

      std::vector<std::string> rows;
      rows.reserve(result.hits.size());
      for (const auto& hit : result.hits) {
        std::string row = hit.key.to_string();
        row += '\t';
        row += hit.signature.to_string();
        row += '\t';
        row += std::to_string(hit.plugin_index);
        row += '\t';
        row += hit.editor_id;
        rows.push_back(std::move(row));
      }
      if (out_truncated != nullptr) *out_truncated = result.truncated ? 1 : 0;
      return copy_strings(rows, out_strings, out_count);
    } catch (const std::invalid_argument& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const std::regex_error& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

}  // namespace

extern "C" {

radicle_status radicle_env_search_records(const radicle_env* env,  const radicle_record_search* query, 
    char*** out_strings,  size_t* out_count,  int32_t* out_truncated) {
  return run_search(env, query, &search_query_from, nullptr, out_strings, out_count, out_truncated);
}

radicle_status radicle_env_search_records_with_strings(const radicle_env* env,  const radicle_record_search* query, 
    const radicle_strings* strings,  char*** out_strings,  size_t* out_count,  int32_t* out_truncated) {
  return run_search(env, query, &search_query_from, strings, out_strings, out_count, out_truncated);
}

radicle_status radicle_env_filter_records(const radicle_env* env,  const radicle_record_filter* filter, 
    const radicle_strings* strings,  char*** out_strings,  size_t* out_count,  int32_t* out_truncated) {
  return run_search(env, filter, &filter_query_from, strings, out_strings, out_count, out_truncated);
}

radicle_status radicle_env_diff_plugins(const radicle_env* env,  const char* before_plugin,  const char* after_plugin, 
    char*** out_strings,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, before_plugin, after_plugin, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, before_plugin, after_plugin, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while diffing plugins", [&] {
    const auto before = env->value.find_plugin(before_plugin);
    const auto after = env->value.find_plugin(after_plugin);
    if (!before || !after) return fail(RADICLE_STATUS_NOT_FOUND, "plugin is not loaded in this environment");
    std::vector<std::string> rows;
    for (const auto& diff : fo4::diff_plugins(env->value.plugin(*before), env->value.plugin(*after))) {
      if (is_keyless_tes4(diff)) continue;
      rows.push_back(diff_row(diff));
    }
    return copy_strings(rows, out_strings, out_count);
  });
}

radicle_status radicle_env_compare_record(const radicle_env* env,  const char* before_plugin,  const char* after_plugin,
    const char* form_key,  uint8_t** out_json,  size_t* out_size) {
  clear_error();
  if (!radicle_c_detail::all_present(env, before_plugin, after_plugin, form_key, out_json, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, before_plugin, after_plugin, form_key, out_json and out_size are required");
  radicle_c_detail::zero_outs(out_json, out_size);
  return checked("unknown exception while comparing a record", [&] {
    const auto before = env->value.find_plugin(before_plugin);
    const auto after = env->value.find_plugin(after_plugin);
    if (!before || !after) return fail(RADICLE_STATUS_NOT_FOUND, "plugin is not loaded in this environment");
    const auto key = fo4::FormKey::parse(form_key);
    return copy_json(record_sides(key, fo4::find_record(env->value.plugin(*before), key),
                                  fo4::find_record(env->value.plugin(*after), key)),
                     out_json, out_size);
  });
}

radicle_status radicle_env_diff_plugin_file(const radicle_env* env,  const char* loaded_plugin,  const char* path, 
    char*** out_strings,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, loaded_plugin, path, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, loaded_plugin, path, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while diffing a plugin file", [&] {
    const auto file = utf8_path(path);
    auto extension = fo4::io::utf8(file.extension());
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (extension != ".esp" && extension != ".esm" && extension != ".esl")
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path must be a .esp, .esm or .esl file");
    const auto loaded = env->value.find_plugin(loaded_plugin);
    if (!loaded) return fail(RADICLE_STATUS_NOT_FOUND, "plugin is not loaded in this environment");
    std::optional<fo4::Plugin> before;
    try {
      before = fo4::read_plugin_file(file);
    } catch (const std::bad_alloc&) {
      throw;
    } catch (const std::exception& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
    std::vector<std::string> rows;
    for (const auto& diff : fo4::diff_plugins(*before, env->value.plugin(*loaded))) {
      if (is_keyless_tes4(diff)) continue;
      rows.push_back(diff_row(diff));
    }
    return copy_strings(rows, out_strings, out_count);
  });
}

}  // extern "C"

// --- c_api_conflict.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

std::string conflict_row(std::string_view record,
                         std::string_view level,
                         std::string_view path,
                         fo4::ConflictCategory category,
                         const std::vector<fo4::ConflictRole>& roles,
                         const std::string* owner = nullptr) {
  std::string row{record};
  row += '\t';
  row += level;
  row += '\t';
  row += path;
  row += '\t';
  row += fo4::conflict_category_name(category);
  row += '\t';
  for (std::size_t index = 0; index < roles.size(); ++index) {
    if (index != 0) row += ',';
    row += fo4::conflict_role_name(roles[index]);
  }
  if (owner != nullptr) {
    row += '\t';
    row += *owner;
  }
  return row;
}

std::vector<fo4::ModGroupModule> mod_group_modules(const radicle_env& env) {
  std::vector<fo4::ModGroupModule> modules;
  for (std::size_t i = 0; i < env.value.plugins().size(); ++i) {
    const auto& plugin = env.value.plugin(i);
    modules.push_back({plugin.key, i, fo4::file_crc32(plugin.path)});
  }
  return modules;
}

radicle_status classify_rows(const radicle_env& env,
                             std::span<const fo4::ModGroupHide> hides,
                             char*** out_strings,
                             size_t* out_count,
                             bool with_owner = false) {
  std::vector<const fo4::Plugin*> load_order;
  for (std::size_t i = 0; i < env.value.plugins().size(); ++i) {
    load_order.push_back(&env.value.plugin(i));
  }
  const auto graph = fo4::ConflictGraph::build(load_order);

  std::vector<std::string> rows;
  for (const auto& record : fo4::classify_conflicts(graph, load_order, {}, hides)) {
    const auto key = record.key.to_string();
    const std::string owner{record.key.owner().filename()};
    const auto* owner_column = with_owner ? &owner : nullptr;
    rows.push_back(conflict_row(key, "record", {}, record.category, record.roles, owner_column));
    for (const auto& subrecord : record.subrecords) {
      rows.push_back(conflict_row(key, "subrecord", subrecord.signature.to_string(),
                                  subrecord.category, subrecord.roles, owner_column));
    }
    for (const auto& field : record.fields) {
      rows.push_back(conflict_row(key, "field", field.path, field.category, field.roles, owner_column));
    }
  }
  return copy_strings(rows, out_strings, out_count);
}

}  // namespace

extern "C" {

radicle_status radicle_env_classify_conflicts(const radicle_env* env, char*** out_strings, size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while classifying conflicts",
                 [&] { return classify_rows(*env, {}, out_strings, out_count); });
}

radicle_status radicle_env_classify_conflicts_with_mod_groups(const radicle_env* env,  const char* mod_groups, 
    char*** out_strings,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, mod_groups, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, mod_groups, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while classifying conflicts", [&] {
    const auto groups = fo4::parse_mod_groups(mod_groups);
    const auto hides = fo4::active_mod_group_hides(groups, mod_group_modules(*env));
    return classify_rows(*env, hides, out_strings, out_count);
  });
}

radicle_status radicle_env_classify_conflicts_with_owner(const radicle_env* env,  const char* mod_groups, 
    char*** out_strings,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while classifying conflicts", [&] {
    const auto groups = fo4::parse_mod_groups(mod_groups != nullptr ? mod_groups : "");
    if (groups.empty()) return classify_rows(*env, {}, out_strings, out_count, true);
    const auto hides = fo4::active_mod_group_hides(groups, mod_group_modules(*env));
    return classify_rows(*env, hides, out_strings, out_count, true);
  });
}

radicle_status radicle_env_check_mod_groups(const radicle_env* env,  const char* mod_groups,  char*** out_strings, 
    size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, mod_groups, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, mod_groups, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while checking mod groups", [&] {
    const auto modules = mod_group_modules(*env);
    std::vector<std::string> rows;
    for (const auto& group : fo4::parse_mod_groups(mod_groups)) {
      const auto status = fo4::check_mod_group(group, modules);
      rows.push_back("group\t" + group.name + "\t" + (status.valid ? "1" : "0") + "\t" +
                     std::to_string(status.present));
      for (const auto& message : status.messages) {
        rows.push_back("message\t" + group.name + "\t" + std::string(fo4::mod_group_level_name(message.level)) +
                       "\t" + message.text);
      }
    }
    return copy_strings(rows, out_strings, out_count);
  });
}

}  // extern "C"

// --- c_api_duplicate_formid.cpp ---
struct radicle_duplicate_formid_scanner {
  fo4::DuplicateFormIdCache cache;
};

namespace {

using namespace radicle_c_detail;

radicle_status marshal_result(const fo4::DuplicateFormIdScanResult& result,
                              char*** out_rows,
                              size_t* out_count) {
  if (result.error.has_value()) {
    const auto status = result.is_io_error ? RADICLE_STATUS_IO_ERROR : RADICLE_STATUS_PARSE_ERROR;
    return fail(status, result.error->c_str());
  }
  std::vector<std::string> rows;
  rows.reserve(result.duplicates.size());
  for (const auto& entry : result.duplicates) {
    char hex_buf[16]{};
    std::snprintf(hex_buf, sizeof(hex_buf), "%08X", entry.raw_form_id);
    std::string row = std::string(hex_buf) + '\t' + std::to_string(entry.count) + '\t';
    for (std::size_t i = 0; i < entry.record_types.size(); ++i) {
      if (i > 0) row.push_back(',');
      row += entry.record_types[i];
    }
    rows.push_back(std::move(row));
  }
  return copy_strings(rows, out_rows, out_count);
}

}  // namespace

extern "C" {

radicle_status radicle_duplicate_formid_scanner_create(radicle_duplicate_formid_scanner** out_scanner) {
  clear_error();
  if (!out_scanner) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_scanner is required");
  *out_scanner = nullptr;
  return guard_exceptions("unknown exception while creating duplicate formid scanner", [&] {
    auto scanner = std::make_unique<radicle_duplicate_formid_scanner>();
    *out_scanner = scanner.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_duplicate_formid_scanner_destroy(radicle_duplicate_formid_scanner* scanner) {
  delete scanner;
}

radicle_status radicle_duplicate_formid_scanner_invalidate(radicle_duplicate_formid_scanner* scanner,  const char* path
    ) {
  clear_error();
  if (!radicle_c_detail::all_present(scanner, path)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "scanner and path are required");
  return guard_io_exceptions("unknown exception while invalidating duplicate formid scanner", [&] {
    scanner->cache.invalidate(utf8_path(path));
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_duplicate_formid_scanner_scan(radicle_duplicate_formid_scanner* scanner,  const char* path, 
    char*** out_rows,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(scanner, path, out_rows, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "scanner, path, out_rows and out_count are required");
  radicle_c_detail::zero_outs(out_rows, out_count);
  return guard_io_exceptions("unknown exception while scanning duplicate formids", [&] {
    const auto result = scanner->cache.scan(utf8_path(path));
    return marshal_result(result, out_rows, out_count);
  });
}

radicle_status radicle_duplicate_formid_scan_file(const char* path, char*** out_rows, size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(path, out_rows, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path, out_rows and out_count are required");
  radicle_c_detail::zero_outs(out_rows, out_count);
  return guard_io_exceptions("unknown exception while scanning duplicate formids", [&] {
    const auto result = fo4::scan_duplicate_form_ids_file(utf8_path(path));
    return marshal_result(result, out_rows, out_count);
  });
}

radicle_status radicle_duplicate_formid_scan_bytes(const uint8_t* bytes,  size_t size,  char*** out_rows, 
    size_t* out_count) {
  clear_error();
  if ((!bytes && size > 0) || !out_rows || !out_count) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, out_rows and out_count are required");
  }
  radicle_c_detail::zero_outs(out_rows, out_count);
  return guard_exceptions("unknown exception while scanning duplicate formid bytes", [&] {
    const std::span<const std::byte> span(
        reinterpret_cast<const std::byte*>(bytes), size);
    const auto result = fo4::scan_duplicate_form_ids(span);
    return marshal_result(result, out_rows, out_count);
  });
}

}  // extern "C"
