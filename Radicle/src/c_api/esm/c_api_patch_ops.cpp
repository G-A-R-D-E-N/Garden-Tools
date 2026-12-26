#include "fo4/c_api_patch.h"
#include "fo4/c_api_plugin_ops.h"

#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_json_reply.hpp"

#include "fo4/environment/strings.hpp"
#include "fo4/patch/list_merge.hpp"
#include "fo4/patch/override_patch.hpp"
#include "fo4/plugin/copy_localization.hpp"
#include "fo4/plugin/maintenance.hpp"
#include "fo4/plugin/merge.hpp"
#include "fo4/plugin/writer.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using nlohmann::json;

constexpr const char* k_needs_args = "env, patch, out_text and out_size are required";

radicle_status guarded_patch(const char* what, auto&& body) {
  return guard_exceptions(what, [&]() -> radicle_status {
    try {
      const fo4::CopiedTextRequired text_required;
      return body();
    } catch (const fo4::patch::OverridePatchError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::patch::ListMergeError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::CopyLocalizationTablesMissing& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::CopyLocalizationError& error) {
      return fail_exception(RADICLE_STATUS_NOT_FOUND, error);
    }
  });
}

std::shared_ptr<const fo4::CopyStringTables> read_copy_strings(const radicle_env& env, std::string_view language,
                                                              const fo4::archive::AssetResolver& assets) {
  auto out = std::make_shared<fo4::CopyStringTables>();
  for (std::size_t index = 0; index < env.value.plugins().size(); ++index) {
    const auto& plugin = env.value.plugin(index);
    if (!plugin.header.tes4_flags.is_localized()) continue;
    std::vector<std::filesystem::path> dirs;
    for (const auto& root : assets.roots()) dirs.push_back(root / "Strings");
    dirs.push_back(env.data_dirs[index] / "Strings");
    try {
      auto found = fo4::env::load_plugin_string_tables(dirs, plugin, language, &assets);
      if (found.empty()) continue;
      auto& tables = out->tables[plugin.key];
      for (auto& entry : found) fo4::localization::table_for(tables, entry.table.kind) = std::move(entry.table);
    } catch (const std::exception& error) {
      // Left without tables, so only a copy that needs this plugin's text is refused.
      out->unreadable[plugin.key] =
          std::string(plugin.key.filename()) + " string tables could not be read: " + error.what();
    }
  }
  return out;
}

json failures_json(const std::vector<std::string>& failures) {
  json out = json::array();
  for (const auto& failure : failures) out.push_back(failure);
  return out;
}

std::string_view merge_status_name(fo4::PluginMergeStatus status) {
  switch (status) {
    case fo4::PluginMergeStatus::merged: return "merged";
    case fo4::PluginMergeStatus::refused: return "refused";
    case fo4::PluginMergeStatus::invalid_input: return "invalid_input";
    case fo4::PluginMergeStatus::master_limit_exceeded: return "master_limit_exceeded";
    case fo4::PluginMergeStatus::id_space_exhausted: return "id_space_exhausted";
    case fo4::PluginMergeStatus::failed: return "failed";
  }
  return "failed";
}

json renumber_json(const std::vector<fo4::PluginMergeRenumber>& rows) {
  json out = json::array();
  for (const auto& row : rows) {
    out.push_back({{"from", row.from.to_string()}, {"to", row.to.to_string()},
                   {"signature", row.signature.to_string()}});
  }
  return out;
}

json keys_json(const std::vector<fo4::PluginKey>& keys) {
  json out = json::array();
  for (const auto& key : keys) out.push_back(std::string(key.filename()));
  return out;
}

json merge_report_json(const fo4::PluginMergeReport& report, bool applied) {
  json refused = json::array();
  for (const auto& item : report.refused) {
    refused.push_back({{"source", std::string(item.source.filename())},
                       {"record", item.record == fo4::FormKey{} ? std::string{} : item.record.to_string()},
                       {"signature", item.signature.to_string()},
                       {"reason", item.reason}});
  }
  json replaced = json::array();
  for (const auto& key : report.target_replaced) replaced.push_back(key.to_string());
  return {{"status", merge_status_name(report.status)},
          {"message", report.message},
          {"applied", applied},
          {"native_records_copied", report.native_records_copied},
          {"override_records_copied", report.override_records_copied},
          {"overrides_replaced", report.overrides_replaced},
          {"target_replaced", std::move(replaced)},
          {"renumbered", renumber_json(report.renumbered)},
          {"moved", renumber_json(report.moved)},
          {"refused", std::move(refused)},
          {"masters_added", keys_json(report.masters_added)},
          {"masters", keys_json(report.masters)},
          {"form_id_map", fo4::format_merge_form_id_map(report)}};
}

std::vector<const fo4::Plugin*> sources_in_load_order(const radicle_env* env, const std::vector<std::string>& names,
                                                      std::string_view target_name) {
  std::set<std::size_t> indexes;
  for (const auto& name : names) {
    const auto index = env->value.find_plugin(name);
    if (!index) throw std::invalid_argument("source plugin is not loaded: " + name);
    if (fo4::text::equals_folded(name, target_name)) {
      throw std::invalid_argument("the target plugin cannot also be a source: " + name);
    }
    indexes.insert(*index);
  }
  std::vector<const fo4::Plugin*> out;
  for (const auto index : indexes) out.push_back(&env->value.plugin(index));
  return out;
}

struct MergeClosure {
  std::vector<const fo4::Plugin*> order;
  std::vector<fo4::PluginKey> required_sources;
  std::size_t source_total;
};

MergeClosure full_merge_closure(const fo4::env::Environment& loaded, const std::vector<std::string>& names,
                                std::string_view patch_name) {
  std::vector<bool> needed(loaded.plugins().size(), names.empty());
  for (const auto& name : names) {
    const auto index = loaded.find_plugin(name);
    if (!index) throw std::invalid_argument("source plugin is not loaded: " + name);
    needed[*index] = true;
  }
  const auto self = loaded.find_plugin(patch_name);
  if (self) needed[*self] = false;
  MergeClosure out{{}, {}, static_cast<std::size_t>(std::ranges::count(needed, true))};
  if (out.source_total < 2) {
    throw std::invalid_argument("a full merged patch needs at least two source plugins; matched " +
                                std::to_string(out.source_total));
  }
  if (!names.empty()) {
    for (std::size_t index = 0; index < needed.size(); ++index) {
      if (needed[index]) out.required_sources.push_back(loaded.plugins()[index].key);
    }
  }
  for (std::size_t index = needed.size(); index-- > 0;) {
    if (!needed[index]) continue;
    for (const auto& master : loaded.plugins()[index].masters) {
      if (const auto found = loaded.find_plugin(master.filename())) needed[*found] = true;
    }
  }
  if (self) needed[*self] = false;
  for (std::size_t index = 0; index < needed.size(); ++index) {
    if (needed[index]) out.order.push_back(&loaded.plugin(index));
  }
  return out;
}

std::size_t drop_unused_masters(const fo4::env::Environment& env, fo4::Plugin& working, bool apply, json& report) {
  const fo4::Plugin snapshot = working;
  const auto lookup = fo4::patch::environment_type_lookup(env, snapshot);
  const auto usage = fo4::scan_master_usage(working, lookup);
  const auto kept = fo4::used_masters(working, usage);
  const auto removable = working.header.masters.size() - kept.size();
  report["masters_removable"] = removable;
  report["masters_scan_complete"] = usage.complete();
  if (apply && removable != 0) working = fo4::remap_plugin_masters(std::move(working), kept, lookup);
  return removable;
}

}  // namespace

extern "C" {

radicle_status radicle_env_load_copy_strings(const radicle_env* env, const char* language,
                                             const radicle_assets* assets) {
  clear_error();
  const std::string_view name = language != nullptr ? language : "";
  const bool named = !name.empty() && std::ranges::all_of(name, [](unsigned char c) { return std::isalnum(c) != 0; });
  if (!all_present(env, assets) || !named) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, an alphanumeric language and assets are required");
  }
  return guard_exceptions("unknown exception while loading copy string tables", [&] {
    auto loaded = read_copy_strings(*env, name, assets->value);
    const std::lock_guard lock(env->copy_strings_mutex);
    env->copy_strings = std::move(loaded);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_env_merged_patch(const radicle_env* env, radicle_plugin* patch, const char* const* sources,
                                        size_t source_count, int32_t apply, uint8_t** out_text, size_t* out_size) {
  clear_error();
  if (!all_present(env, patch, out_text, out_size)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, k_needs_args);
  zero_outs(out_text, out_size);
  return guarded_patch("unknown exception while building a merged patch", [&] {
    const fo4::ProvidedCopyStrings strings(env->provided_copy_strings());
    const auto names = string_list(sources, source_count);
    const auto patch_name = std::string(patch->value.key.filename());
    const auto plan = fo4::patch::plan_merged_patch(env->value, names, patch_name);
    std::map<std::string, std::size_t> wins;
    for (const auto& contest : plan.contested) ++wins[std::string(env->value.plugins()[contest.winner].key.filename())];
    json win_rows = json::array();
    for (const auto& [name, count] : wins) win_rows.push_back({{"plugin", name}, {"records", count}});
    json report = {{"applied", false}, {"patch", patch_name}, {"sources", plan.source_count},
                   {"contested", plan.contested.size()}, {"wins", std::move(win_rows)},
                   {"forwarded", 0}, {"failures", json::array()}};
    if (apply != 0 && !plan.contested.empty()) {
      fo4::Plugin working = patch->value;
      const auto applied = fo4::patch::apply_merged_patch(env->value, plan, working);
      report["applied"] = true;
      report["forwarded"] = applied.forwarded;
      report["failures"] = failures_json(applied.failures);
      const auto status = copy_json(report, out_text, out_size);
      if (status == RADICLE_STATUS_OK) patch->value = std::move(working);
      return status;
    }
    return copy_json(report, out_text, out_size);
  });
}

radicle_status radicle_env_full_merged_patch(const radicle_env* env, radicle_plugin* patch, const char* const* sources,
                                             size_t source_count, int32_t apply, uint8_t** out_text,
                                             size_t* out_size) {
  clear_error();
  if (!all_present(env, patch, out_text, out_size)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, k_needs_args);
  zero_outs(out_text, out_size);
  return guarded_patch("unknown exception while building a full merged patch", [&] {
    const fo4::ProvidedCopyStrings strings(env->provided_copy_strings());
    const auto names = string_list(sources, source_count);
    const auto patch_name = std::string(patch->value.key.filename());
    const auto closure = full_merge_closure(env->value, names, patch_name);
    const auto merge_env = fo4::env::Environment::borrow(closure.order);
    fo4::Plugin working = patch->value;
    const auto result = fo4::patch::merge_lists_into(merge_env, fo4::patch::list_merge_signatures(), working,
                                                     closure.required_sources);
    json by_signature = json::object();
    for (const auto& [signature, count] : result.merged_by_signature) by_signature[signature] = count;
    json report = {{"applied", false}, {"patch", patch_name}, {"sources", closure.source_total},
                   {"merged", result.counts.merged}, {"unchanged", result.counts.unchanged},
                   {"faulty", result.counts.faulty}, {"failed", result.counts.failed},
                   {"merged_by_signature", std::move(by_signature)}, {"problems", failures_json(result.problems)}};
    const auto removable = drop_unused_masters(env->value, working, apply != 0, report);
    const bool commit = apply != 0 && (result.counts.merged != 0 || removable != 0);
    report["masters_removed"] = apply != 0 ? removable : 0;
    report["applied"] = commit;
    const auto status = copy_json(report, out_text, out_size);
    if (commit && status == RADICLE_STATUS_OK) patch->value = std::move(working);
    return status;
  });
}

radicle_status radicle_env_revert_overrides(const radicle_env* env, radicle_plugin* patch, const char* bad_plugin,
                                            const radicle_revert_filter* filter, int32_t apply, uint8_t** out_text,
                                            size_t* out_size) {
  clear_error();
  if (!all_present(env, bad_plugin, out_text, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, bad_plugin, out_text and out_size are required");
  }
  zero_outs(out_text, out_size);
  if (apply != 0 && patch == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch is required when applying");
  return guarded_patch("unknown exception while reverting overrides", [&] {
    const fo4::ProvidedCopyStrings strings(env->provided_copy_strings());
    fo4::patch::RevertFilter wanted;
    if (filter != nullptr && filter->signature != nullptr) wanted.signature = filter->signature;
    if (filter != nullptr && filter->component != nullptr) {
      wanted.component = to_form_key(*filter->component);
      if (!wanted.component) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "component FormKey is invalid");
    }
    const auto plan = fo4::patch::plan_revert_overrides(env->value, bad_plugin, wanted);
    json candidates = json::array();
    for (const auto& revert : plan.reverts) {
      candidates.push_back({{"form_key", revert.key.to_string()}, {"signature", revert.signature.to_string()},
                            {"editor_id", revert.editor_id},
                            {"prior", std::string(env->value.plugins()[revert.prior].key.filename())}});
    }
    json report = {{"applied", false}, {"plugin", bad_plugin}, {"overrides_found", plan.overrides_found},
                   {"skipped", plan.skipped}, {"candidates", std::move(candidates)}, {"reverted", 0},
                   {"failures", json::array()}};
    if (apply != 0 && !plan.reverts.empty()) {
      fo4::Plugin working = patch->value;
      const auto applied = fo4::patch::apply_revert_overrides(env->value, plan, working);
      report["applied"] = true;
      report["reverted"] = applied.forwarded;
      report["failures"] = failures_json(applied.failures);
      const auto status = copy_json(report, out_text, out_size);
      if (status == RADICLE_STATUS_OK) patch->value = std::move(working);
      return status;
    }
    return copy_json(report, out_text, out_size);
  });
}

radicle_status radicle_plugin_merge_plugins(radicle_plugin* target, const radicle_env* env,
                                            const char* const* sources, size_t source_count, int32_t apply,
                                            uint8_t** out_text, size_t* out_size) {
  clear_error();
  if (!all_present(target, env, out_text, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "target, env, out_text and out_size are required");
  }
  zero_outs(out_text, out_size);
  if (sources == nullptr || source_count == 0) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "at least one source plugin is required");
  }
  return guarded_patch("unknown exception while merging plugins", [&] {
    const auto order = sources_in_load_order(env, string_list(sources, source_count), target->value.key.filename());
    const fo4::Plugin snapshot = target->value;
    for (const auto* source : order) {
      for (const auto* record : fo4::collect_records(*source)) {
        if (record->form_key.local().value() != 0) {
          fo4::patch::validate_copy_owner_types(env->value, snapshot, *source, record->form_key);
        }
      }
    }
    const auto lookup = fo4::patch::environment_type_lookup(env->value, snapshot);
    fo4::Plugin working = snapshot;
    const auto report = fo4::merge_plugins(working, std::span<const fo4::Plugin* const>(order), lookup);
    const bool commit = report.status == fo4::PluginMergeStatus::merged && apply != 0;
    const auto status = copy_json(merge_report_json(report, commit), out_text, out_size);
    if (commit && status == RADICLE_STATUS_OK) target->value = std::move(working);
    return status;
  });
}

}  // extern "C"
