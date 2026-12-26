#include "fo4/patch/override_patch.hpp"

#include "fo4/forms/components.hpp"
#include "fo4/plugin/batch_patch.hpp"
#include "fo4/plugin/copy_localization.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <exception>
#include <unordered_set>

namespace fo4::patch {
namespace {

std::string copy_status_text(RecordCopyStatus status) {
  switch (status) {
    case RecordCopyStatus::source_missing: return "record not present in the source plugin";
    case RecordCopyStatus::source_containment_unsupported: return "record has an unsupported nested containment";
    case RecordCopyStatus::already_exists: return "already present in the patch";
    case RecordCopyStatus::inserted:
    case RecordCopyStatus::replaced: return "ok";
  }
  return "unknown copy status";
}

// Constraint: unloaded tables are a setup error and fail the whole patch; a bad string costs only its record.
void apply_copy(const env::Environment& env, Plugin& patch, std::size_t source, const FormKey& key, bool overwrite,
                const FormLinkTypeLookup& lookup, OverridePatchApplied& applied) {
  validate_copy_owner_types(env, patch, env.plugin(source), key);
  try {
    const auto status = copy_record_as_override(patch, env.plugin(source), key, overwrite, lookup);
    if (status == RecordCopyStatus::inserted || status == RecordCopyStatus::replaced) {
      ++applied.forwarded;
    } else {
      applied.failures.push_back(key.to_string() + ": " + copy_status_text(status));
    }
  } catch (const CopyLocalizationTablesMissing&) {
    throw;
  } catch (const CopyLocalizationError& error) {
    applied.failures.push_back(key.to_string() + ": " + error.what());
  }
}

std::vector<bool> selected_flags(const env::Environment& env, std::span<const std::string> selected,
                                 std::string_view patch_name) {
  const auto count = env.plugins().size();
  std::vector<bool> flags(count, false);
  if (selected.empty()) {
    std::ranges::fill(flags, true);
  } else {
    for (const auto& name : selected) {
      const auto index = env.find_plugin(name);
      if (!index) throw OverridePatchError("source plugin is not loaded: " + name);
      flags[*index] = true;
    }
  }
  if (const auto index = env.find_plugin(patch_name)) flags[*index] = false;
  return flags;
}

std::string text_of(std::string_view value) { return std::string(value); }

bool uses_component(const Plugin& plugin, const FormKey& key, Signature signature, const FormKey& component) {
  if (!forms::record_supports_components(signature)) return false;
  try {
    return std::ranges::any_of(forms::decode_components(plugin, key),
                               [&](const auto& entry) { return entry.component == component; });
  } catch (const std::exception&) {
    return false;
  }
}

const env::RecordRef* effective_winner(std::span<const env::RecordRef> versions) noexcept {
  if (versions.empty()) return nullptr;
  for (auto it = versions.rbegin(); it + 1 != versions.rend(); ++it) {
    if (!is_partial_form(*it->record)) return &*it;
  }
  return &versions.front();
}

}  // namespace

MergedPatchPlan plan_merged_patch(const env::Environment& env, std::span<const std::string> selected,
                                  std::string_view patch_name) {
  const auto flags = selected_flags(env, selected, patch_name);
  MergedPatchPlan plan;
  plan.source_count = static_cast<std::size_t>(std::ranges::count(flags, true));
  if (plan.source_count < 2) {
    throw OverridePatchError("a merged patch needs at least two source plugins; matched " +
                             std::to_string(plan.source_count));
  }
  std::unordered_set<FormKey> seen;
  for (std::size_t index = 0; index < flags.size(); ++index) {
    if (!flags[index]) continue;
    for (const auto* ref : env.plugin_records(index)) {
      const auto key = ref->record->form_key;
      if (!seen.insert(key).second) continue;
      std::size_t selected_versions = 0;
      const env::RecordRef* first_selected = nullptr;
      const env::RecordRef* last_full_selected = nullptr;
      for (const auto& version : env.versions(key)) {
        if (!flags[version.plugin]) continue;
        ++selected_versions;
        if (first_selected == nullptr) first_selected = &version;
        if (!is_partial_form(*version.record)) last_full_selected = &version;
      }
      const env::RecordRef* winning = last_full_selected != nullptr ? last_full_selected : first_selected;
      if (selected_versions >= 2 && winning != nullptr) {
        plan.contested.push_back({key, winning->record->header.signature, winning->plugin});
      }
    }
  }
  return plan;
}

FormLinkTypeLookup environment_type_lookup(const env::Environment& env, const Plugin& own) {
  return [&env, &own](const FormKey& key) -> std::optional<Signature> {
    if (const auto* record = find_record(own, key)) return record->header.signature;
    if (const auto* winner = env.winner(key); winner != nullptr && winner->record != nullptr) {
      return winner->record->header.signature;
    }
    return std::nullopt;
  };
}

void validate_copy_owner_types(const env::Environment& env,
                               const Plugin& destination,
                               const Plugin& source,
                               const FormKey& record_key) {
  const auto* source_record = find_record(source, record_key);
  if (source_record == nullptr) return;
  std::optional<Record> scratch;
  const Record& viewed = transient_view(*source_record, scratch);
  const auto source_lookup = environment_type_lookup(env, source);
  const auto dest_lookup = environment_type_lookup(env, destination);
  const auto check_lookup = [&](const FormKey& owner_key) -> std::optional<Signature> {
    const auto src_type = source_lookup(owner_key);
    const auto dst_type = dest_lookup(owner_key);
    if (src_type && dst_type && *src_type != *dst_type) {
      throw FormIdError("cannot safely copy COED union: source owner type " + src_type->to_string() +
                        " disagrees with destination owner type " + dst_type->to_string() + " for " +
                        owner_key.to_string());
    }
    return src_type ? src_type : dst_type;
  };
  (void)collect_record_form_links(viewed, plugin_form_id_context(source), check_lookup);
}

OverridePatchApplied apply_merged_patch(const env::Environment& env, const MergedPatchPlan& plan, Plugin& patch) {
  OverridePatchApplied applied;
  const auto lookup = environment_type_lookup(env, patch);
  for (const auto& contest : plan.contested) {
    apply_copy(env, patch, contest.winner, contest.key, false, lookup, applied);
  }
  return applied;
}

RevertPlan plan_revert_overrides(const env::Environment& env, std::string_view bad_plugin,
                                 const RevertFilter& filter) {
  const auto bad = env.find_plugin(bad_plugin);
  if (!bad) throw OverridePatchError("plugin is not loaded: " + text_of(bad_plugin));
  RevertPlan plan;
  for (const auto* ref : env.plugin_records(*bad)) {
    const auto key = ref->record->form_key;
    const auto versions = env.versions(key);
    if (versions.size() < 2) continue;
    std::size_t position = versions.size();
    for (std::size_t i = 0; i < versions.size(); ++i) {
      if (versions[i].plugin == *bad) {
        position = i;
        break;
      }
    }
    if (position == versions.size() || position == 0) continue;
    const auto signature = versions[position].record->header.signature;
    if (!filter.signature.empty() && !text::equals_folded(signature.to_string(), filter.signature)) continue;
    ++plan.overrides_found;
    const auto* winner = effective_winner(versions);
    if (winner == nullptr || winner->plugin != *bad) {
      ++plan.skipped;
      continue;
    }
    if (filter.component && !uses_component(env.plugin(*bad), key, signature, *filter.component)) {
      ++plan.skipped;
      continue;
    }
    const auto* prior = effective_winner(versions.subspan(0, position));
    if (prior == nullptr) {
      ++plan.skipped;
      continue;
    }
    plan.reverts.push_back({key, signature, prior->plugin, record_editor_id(*versions[position].record)});
  }
  return plan;
}

OverridePatchApplied apply_revert_overrides(const env::Environment& env, const RevertPlan& plan, Plugin& patch) {
  OverridePatchApplied applied;
  const auto lookup = environment_type_lookup(env, patch);
  for (const auto& revert : plan.reverts) {
    apply_copy(env, patch, revert.prior, revert.key, true, lookup, applied);
  }
  return applied;
}

}  // namespace fo4::patch
