#include "fo4/c_api_maintenance.h"
#include "fo4/c_api_itpo.h"

#include "../core/c_api_env_internal.hpp"

#include "fo4/forms/record_flags.hpp"
#include "fo4/patch/override_patch.hpp"
#include "fo4/plugin/maintenance.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/archive/asset_scan.hpp"
#include "fo4/checks/plugin_validation.hpp"

// --- c_api_maintenance.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

radicle_status find_index(const radicle_env* env, const char* plugin, std::size_t& index) {
  if (radicle_env_find_plugin(env, plugin, &index) != RADICLE_STATUS_OK) {
    return fail(RADICLE_STATUS_NOT_FOUND, (std::string("plugin is not loaded: ") + plugin).c_str());
  }
  return RADICLE_STATUS_OK;
}

}  // namespace

extern "C" {

radicle_status radicle_env_identical_to_master(const radicle_env* env,  const char* plugin,  size_t limit, 
    char*** out_strings,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, plugin, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, plugin, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while finding identical-to-master records", [&] {
    std::size_t index = 0;
    if (const auto status = find_index(env, plugin, index); status != RADICLE_STATUS_OK) return status;
    std::vector<const fo4::Plugin*> load_order;
    for (std::size_t i = 0; i <= index; ++i) load_order.push_back(&env->value.plugin(i));
    std::vector<std::string> rows;
    for (const auto& item : fo4::find_identical_to_master(load_order, index, limit)) {
      rows.push_back(item.key.to_string() + '\t' + item.signature.to_string() + '\t' +
                     std::string(item.previous.filename()));
    }
    return copy_strings(rows, out_strings, out_count);
  });
}

radicle_status radicle_env_deleted_counts(const radicle_env* env,  const char* plugin,  size_t* out_records, 
    size_t* out_references,  size_t* out_navmeshes) {
  clear_error();
  if (!radicle_c_detail::all_present(env, plugin, out_records, out_references, out_navmeshes))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, plugin and the three count outputs are required");
  *out_records = *out_references = *out_navmeshes = 0;
  return guarded("unknown exception while counting deleted records", [&] {
    std::size_t index = 0;
    if (const auto status = find_index(env, plugin, index); status != RADICLE_STATUS_OK) return status;
    const auto counts = fo4::count_deleted_records(env->value.plugin(index));
    *out_records = counts.records;
    *out_references = counts.references;
    *out_navmeshes = counts.navmeshes;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_env_unused_masters(const radicle_env* env,  const char* plugin,  char*** out_strings, 
    size_t* out_count,  int32_t* out_complete) {
  clear_error();
  if (!radicle_c_detail::all_present(env, plugin, out_strings, out_count, out_complete))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, plugin, out_strings, out_count and out_complete are required");
  radicle_c_detail::zero_outs(out_strings, out_count, out_complete);
  return guarded("unknown exception while scanning master usage", [&] {
    std::size_t index = 0;
    if (const auto status = find_index(env, plugin, index); status != RADICLE_STATUS_OK) return status;
    const auto& target = env->value.plugin(index);
    const auto usage = fo4::scan_master_usage(target, fo4::patch::environment_type_lookup(env->value, target));
    const auto kept = fo4::used_masters(target, usage);
    std::vector<std::string> unused;
    for (const auto& master : target.header.masters) {
      const bool used = std::any_of(kept.begin(), kept.end(),
                                    [&](const auto& item) { return item.key == master.key; });
      if (!used) unused.emplace_back(master.key.filename());
    }
    *out_complete = usage.complete() ? 1 : 0;
    return copy_strings(unused, out_strings, out_count);
  });
}

radicle_status radicle_env_esl_eligibility(const radicle_env* env,  const char* plugin,  size_t* out_native_records, 
    size_t* out_out_of_range,  size_t* out_capacity) {
  clear_error();
  if (!radicle_c_detail::all_present(env, plugin, out_native_records, out_out_of_range, out_capacity))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, plugin and the three outputs are required");
  *out_native_records = *out_out_of_range = *out_capacity = 0;
  return guarded("unknown exception while checking ESL eligibility", [&] {
    std::size_t index = 0;
    if (const auto status = find_index(env, plugin, index); status != RADICLE_STATUS_OK) return status;
    const auto esl = fo4::esl_eligibility(env->value.plugin(index));
    *out_native_records = esl.native_records;
    *out_out_of_range = esl.out_of_range;
    *out_capacity = esl.capacity;
    return RADICLE_STATUS_OK;
  });
}

}  // extern "C"

// --- c_api_check.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

}  // namespace

extern "C" {

radicle_status radicle_env_check_errors(const radicle_env* env,  const char* plugin,  size_t limit, 
    char*** out_strings,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while checking for errors", [&] {
    std::vector<const fo4::Plugin*> load_order;
    for (std::size_t i = 0; i < env->value.plugins().size(); ++i) {
      load_order.push_back(&env->value.plugin(i));
    }
    fo4::CheckOptions options;
    options.limit = limit;
    if (plugin != nullptr) {
      std::size_t index = 0;
      if (radicle_env_find_plugin(env, plugin, &index) != RADICLE_STATUS_OK) {
        return fail(RADICLE_STATUS_NOT_FOUND, (std::string("plugin is not loaded: ") + plugin).c_str());
      }
      options.plugins.push_back(load_order[index]->key);
    }

    std::vector<std::string> rows;
    for (const auto& finding : fo4::check_load_order(load_order, options)) {
      std::string row;
      row += fo4::check_code_name(finding.code);
      row += '\t';
      row += fo4::check_severity_name(finding.severity);
      row += '\t';
      row += finding.plugin.filename();
      row += '\t';
      row += finding.record.to_string();
      row += '\t';
      if (finding.subrecord != fo4::Signature{}) row += finding.subrecord.to_string();
      row += '\t';
      row += std::to_string(finding.offset);
      row += '\t';
      row += finding.target.to_string();
      row += '\t';
      row += finding.message;
      if (!finding.detail.empty()) row += " (" + finding.detail + ")";
      rows.push_back(std::move(row));
    }
    return copy_strings(rows, out_strings, out_count);
  });
}

radicle_status radicle_env_missing_assets(const radicle_env* env,  const radicle_assets* assets,  const char* plugin, 
    char*** out_strings,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, assets, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, assets, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while scanning for missing assets", [&] {
    std::size_t only = env->value.plugins().size();
    if (plugin != nullptr) {
      if (radicle_env_find_plugin(env, plugin, &only) != RADICLE_STATUS_OK) {
        return fail(RADICLE_STATUS_NOT_FOUND, (std::string("plugin is not loaded: ") + plugin).c_str());
      }
    }
    std::vector<std::string> rows;
    for (std::size_t i = 0; i < env->value.plugins().size(); ++i) {
      if (plugin != nullptr && i != only) continue;
      const auto& loaded = env->value.plugin(i);
      for (auto& missing : fo4::archive::find_missing_assets(loaded, assets->value)) {
        std::string row;
        row += loaded.key.filename();
        row += '\t';
        row += missing.record.to_string();
        row += '\t';
        row += missing.path;
        rows.push_back(std::move(row));
      }
    }
    return copy_strings(rows, out_strings, out_count);
  });
}

}  // extern "C"

// --- c_api_itpo.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

}

extern "C" {

radicle_status radicle_env_identical_to_previous_override(const radicle_env* env,  const char* plugin,  size_t limit, 
    char*** out_strings,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, plugin, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, plugin, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while finding identical-to-previous-override records", [&] {
    std::size_t index = 0;
    if (const auto status = find_index(env, plugin, index); status != RADICLE_STATUS_OK) return status;
    std::vector<const fo4::Plugin*> load_order;
    for (std::size_t i = 0; i <= index; ++i) load_order.push_back(&env->value.plugin(i));
    std::vector<std::string> rows;
    for (const auto& item : fo4::find_identical_to_previous_override(load_order, index, limit)) {
      rows.push_back(item.key.to_string() + '\t' + item.signature.to_string() + '\t' +
                     std::string(item.previous.filename()));
    }
    return copy_strings(rows, out_strings, out_count);
  });
}

radicle_status radicle_plugin_remove_identical_to_master(radicle_plugin* plugin,  const radicle_env* env, 
    char*** out_strings,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, env, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, env, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  if (plugin->value.header.tes4_flags.is_localized())
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "a localized plugin is not cleaned of identical records: equal string IDs can name different text");
  return guarded("unknown exception while removing identical-to-master records", [&] {
    const std::string name(plugin->value.key.filename());
    std::size_t index = 0;
    if (const auto status = find_index(env, name.c_str(), index); status != RADICLE_STATUS_OK) return status;
    auto next = plugin->value;
    fo4::assign_record_form_keys(next);
    std::vector<const fo4::Plugin*> load_order;
    for (std::size_t i = 0; i < index; ++i) load_order.push_back(&env->value.plugin(i));
    load_order.push_back(&next);
    std::vector<fo4::FormKey> keys;
    std::vector<std::string> rows;
    for (const auto& item : fo4::find_identical_to_master(load_order, index, 0)) {
      keys.push_back(item.key);
      rows.push_back(item.key.to_string() + '\t' + item.signature.to_string() + '\t' +
                     std::string(item.previous.filename()));
    }
    fo4::remove_records(next, keys);
    if (const auto status = copy_strings(rows, out_strings, out_count); status != RADICLE_STATUS_OK) return status;
    plugin->value = std::move(next);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_remove_identical_to_previous_override(radicle_plugin* plugin,  const radicle_env* env, 
    size_t* out_removed) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, env, out_removed))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, env and out_removed are required");
  *out_removed = 0;
  return guarded("unknown exception while removing identical-to-previous-override records", [&] {
    const std::string name(plugin->value.key.filename());
    std::size_t index = 0;
    if (const auto status = find_index(env, name.c_str(), index); status != RADICLE_STATUS_OK) return status;
    std::vector<const fo4::Plugin*> load_order;
    for (std::size_t i = 0; i <= index; ++i) load_order.push_back(&env->value.plugin(i));
    auto next = plugin->value;
    const auto removed = fo4::remove_identical_to_previous_override(next, load_order, index);
    plugin->value = std::move(next);
    *out_removed = removed;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_undelete_and_disable_references(radicle_plugin* plugin,  const radicle_env* env, 
    int32_t skip_if_deleted_navmesh,  radicle_undelete_counts* out_counts) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, env, out_counts))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, env and out_counts are required");
  *out_counts = {};
  return guarded("unknown exception while undeleting references", [&] {
    auto next = plugin->value;
    fo4::assign_record_form_keys(next);
    radicle_undelete_counts counts{};
    counts.navmeshes = fo4::count_deleted_records(next).navmeshes;
    std::vector<fo4::FormKey> deleted;
    fo4::visit_records(next, [&](const fo4::Record& record) {
      if (record.header.signature == fo4::sig_tes4 || !record.header.flags.is_deleted()) return;
      if (record.undecodable) {
        ++counts.undecodable;
      } else if (!fo4::is_placed_reference_signature(record.header.signature)) {
        ++counts.non_reference;
      } else {
        deleted.push_back(record.form_key);
      }
    });
    if (skip_if_deleted_navmesh != 0 && counts.navmeshes != 0) deleted.clear();
    // ponytail: one plugin copy per reference; batch it in record_flags if a large clean is slow.
    for (const auto& key : deleted) {
      try {
        const auto status = fo4::undelete_and_disable_reference(next, env->value, key);
        if (status == fo4::UndeleteStatus::undeleted) {
          ++counts.undeleted;
        } else if (status == fo4::UndeleteStatus::injected_record) {
          ++counts.injected;
        } else {
          ++counts.incomplete;
        }
      } catch (const fo4::CopyLocalizationError&) {
        ++counts.incomplete;
      }
    }
    if (counts.undeleted != 0) plugin->value = std::move(next);
    *out_counts = counts;
    return RADICLE_STATUS_OK;
  });
}

}
