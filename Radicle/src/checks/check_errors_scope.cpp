#include "check_errors_internal.hpp"

#include "fo4/core/constants.hpp"
#include "fo4/localization/strings.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/record_constraints.hpp"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <array>
#include <string_view>
#include <unordered_map>

// --- merged from src/checks/check_errors_scope.cpp ---
namespace fo4 {
namespace {

using InfoTopics = std::map<FormKey, std::optional<FormKey>>;
constexpr Signature k_smqn = Signature::from_string("SMQN");

struct PluginInfoTopics {
  InfoTopics first;
  InfoTopics last;
};

void add_info_topics(const Group& group,
                     const PluginFormIdContext& context,
                     PluginInfoTopics& out) {
  std::optional<FormKey> first_topic;
  std::optional<FormKey> last_topic;
  if (group.header.group_type == static_cast<std::int32_t>(GroupType::topic_children)) {
    const RawFormId raw{group.header.label_as_u32()};
    first_topic = resolved_or_empty(raw, context);
    if (!raw.is_null() && !raw.is_created()) last_topic = first_topic;
  }
  for (const auto& child : group.children) {
    if (const auto* record = std::get_if<Record>(&child)) {
      if (record->header.signature == sig_info) {
        out.first.try_emplace(record->form_key, first_topic);
        out.last.insert_or_assign(record->form_key, last_topic);
      }
    } else {
      add_info_topics(std::get<Group>(child), context, out);
    }
  }
}

PluginInfoTopics collect_info_topics(const Plugin& plugin) {
  const auto context = plugin_form_id_context(plugin);
  PluginInfoTopics out;
  for (const auto& group : plugin.groups) add_info_topics(group, context, out);
  return out;
}

ScopeFilter make_scope_filter(const CheckOptions& options) {
  ScopeFilter scope;
  scope.plugins.insert(options.plugins.begin(), options.plugins.end());
  scope.records.insert(options.records.begin(), options.records.end());
  scope.signatures.insert(options.signatures.begin(), options.signatures.end());
  return scope;
}

void check_localized_strings(const Plugin& plugin,
                             std::span<const Record* const> records,
                             const localization::LocalizationTables& tables,
                             FindingSink& sink) {
  if (!plugin.header.tes4_flags.is_localized()) return;
  for (const auto* record : records) {
    for (const auto& sub : record->subrecords) {
      if (!schema::is_localized_field(record->header.signature, sub.signature)) continue;
      if (sub.data.size() != sizeof(std::uint32_t)) continue;
      std::uint32_t id = 0;
      std::memcpy(&id, sub.data.data(), sizeof(id));
      if (id == 0) continue;
      const auto kind = localization::string_table_kind(record->header.signature, sub.signature);
      if (localization::find_string(localization::table_for(tables, kind), id) != nullptr) continue;
      CheckFinding finding;
      finding.code = CheckCode::unresolved_string_id;
      finding.severity = CheckSeverity::error;
      finding.plugin = plugin.key;
      finding.record = record->form_key;
      finding.subrecord = sub.signature;
      finding.message = sub.signature.to_string() + " string ID " + std::to_string(id) +
                        " is not in the " +
                        std::string{localization::string_table_extension(kind)} + " table";
      sink.add(std::move(finding));
    }
  }
}

void check_unexpected_subrecords(const Plugin& plugin,
                                 std::span<const Record* const> records,
                                 const std::set<Signature>& authored,
                                 FindingSink& sink) {
  for (const auto* record : records) {
    const auto constraint = schema::record_authoring_constraint(record->header.signature);
    if (!constraint.has_value()) continue;
    const auto rules = schema::authoring_subrecords(*constraint);
    for (const auto& sub : record->subrecords) {
      const bool listed = std::any_of(rules.begin(), rules.end(),
                                      [&](const schema::SubrecordAuthoringConstraint& rule) {
                                        return rule.signature == sub.signature;
                                      });
      if (listed || authored.contains(sub.signature)) continue;
      CheckFinding finding;
      finding.code = CheckCode::unexpected_subrecord;
      finding.severity = CheckSeverity::warning;
      finding.plugin = plugin.key;
      finding.record = record->form_key;
      finding.subrecord = sub.signature;
      finding.message = sub.signature.to_string() + " is not in the authoring list for " +
                        record->header.signature.to_string();
      sink.add(std::move(finding));
    }
  }
}

bool is_dialogue_sig(Signature sig) noexcept {
  return sig == sig_dial || sig == sig_dlbr || sig == sig_info || sig == sig_scen;
}

struct SelectedPlugin {
  const Plugin* plugin{nullptr};
  std::vector<const Record*> records;
  std::vector<const Record*> first_records;
  bool has_dialogue{false};
  bool has_quest{false};
  bool has_npc{false};
};

struct SelectionSummary {
  std::vector<SelectedPlugin> plugins;
  bool any_leveled{false};
  bool any_dialogue{false};
  bool any_quest{false};
  std::size_t localized_selected{0};
};

bool record_matches_scope(const Record& record,
                          const ScopeFilter& scope,
                          const WinnerMap& winners) {
  if (scope.records.contains(record.form_key)) return true;
  if (scope.signatures.empty()) return false;
  if (scope.signatures.contains(record.header.signature)) return true;
  const auto found = winners.find(record.form_key);
  return found != winners.end() && scope.signatures.contains(found->second.signature);
}

SelectionSummary select_plugins_for_check(std::span<const Plugin* const> load_order,
                                          const ScopeFilter& scope,
                                          const WinnerMap& winners,
                                          bool filtered) {
  SelectionSummary result;
  for (const auto* plugin : load_order) {
    if (plugin == nullptr || !scope.plugin_selected(plugin->key)) continue;
    if (plugin->header.tes4_flags.is_localized()) ++result.localized_selected;
    SelectedPlugin entry;
    entry.plugin = plugin;
    if (!filtered) {
      entry.records = collect_records(*plugin);
      entry.first_records = collect_first_records(*plugin);
    } else {
      for (const auto* record : collect_records(*plugin)) {
        if (record_matches_scope(*record, scope, winners)) entry.records.push_back(record);
      }
      for (const auto* record : collect_first_records(*plugin)) {
        if (record_matches_scope(*record, scope, winners)) entry.first_records.push_back(record);
      }
    }
    for (const auto* record : entry.records) {
      const auto sig = record->header.signature;
      if (is_leveled(sig)) result.any_leveled = true;
      if (is_dialogue_sig(sig)) {
        entry.has_dialogue = true;
        result.any_dialogue = true;
      }
      if (sig == sig_qust) {
        entry.has_quest = true;
        result.any_quest = true;
      }
      if (sig == sig_npc_) entry.has_npc = true;
    }
    if (!entry.records.empty()) result.plugins.push_back(std::move(entry));
  }
  return result;
}

bool can_emit_leveled_cycle(std::span<const Plugin* const> load_order,
                            const SelectionSummary& selection,
                            const ScopeFilter& scope,
                            const WinnerMap& winners) {
  if (selection.any_leveled) return true;
  if (selection.plugins.empty()) return false;
  std::set<FormKey> eligible_keys;
  for (const auto& entry : selection.plugins) {
    for (const auto* record : entry.records) {
      const auto it = winners.find(record->form_key);
      if (it == winners.end() || !scope.plugin_selected(it->second.plugin)) continue;
      if (!scope.matches_key(record->form_key, winners)) continue;
      eligible_keys.insert(record->form_key);
    }
  }
  if (eligible_keys.empty()) return false;
  for (const auto* plugin : load_order) {
    if (plugin == nullptr) continue;
    for (const auto* record : collect_records(*plugin)) {
      if (is_leveled(record->header.signature) && eligible_keys.contains(record->form_key)) {
        return true;
      }
    }
  }
  return false;
}

void report_leveled_list_cycles(std::span<const Plugin* const> load_order,
                                const ScopeFilter& scope,
                                const WinnerMap& winners,
                                FindingSink& sink) {
  for (const auto& cycle : find_leveled_list_cycles(load_order)) {
    const auto member = std::find_if(cycle.begin(), cycle.end(), [&](const FormKey& key) {
      const auto it = winners.find(key);
      return it != winners.end() && scope.plugin_selected(it->second.plugin);
    });
    if (member == cycle.end()) continue;
    std::string chain;
    for (const auto& key : cycle) {
      if (!chain.empty()) chain += " -> ";
      chain += key.to_string();
    }
    CheckFinding finding;
    finding.code = CheckCode::circular_leveled_list;
    finding.severity = CheckSeverity::error;
    finding.plugin = winners.at(*member).plugin;
    finding.record = *member;
    finding.message = "leveled list cycle: " + chain;
    sink.add(std::move(finding));
  }
}

FormLinkCollection collect_scoped_form_links(const Plugin& plugin,
                                             std::span<const Record* const> records) {
  FormLinkCollection detailed;
  const auto id_context = plugin_form_id_context(plugin);
  const auto type_lookup = plugin_type_lookup(plugin);
  for (const auto* record : records) {
    std::optional<Record> scratch;
    const Record& view = transient_view(*record, scratch);
    auto part = collect_record_form_links(view, id_context, type_lookup);
    detailed.links.insert(detailed.links.end(), std::make_move_iterator(part.links.begin()),
                          std::make_move_iterator(part.links.end()));
    detailed.records_with_incomplete_vmad += part.records_with_incomplete_vmad;
    detailed.unsupported_vmad_records.insert(detailed.unsupported_vmad_records.end(),
                                             part.unsupported_vmad_records.begin(),
                                             part.unsupported_vmad_records.end());
    detailed.unclaimed_link_payloads.insert(detailed.unclaimed_link_payloads.end(),
                                            part.unclaimed_link_payloads.begin(),
                                            part.unclaimed_link_payloads.end());
  }
  return detailed;
}

struct PerPluginCheckContext {
  const CheckOptions& options;
  const WinnerMap& winners;
  const PluginKey& game_master;
  const std::set<Signature>& authored;
  const std::optional<DialogueCheckContext>& dialogue;
  const std::set<FormKey>& story_quests;
  const std::set<PluginKey>* loaded_ptr{nullptr};
  bool filtered{false};
  bool check_localized{false};
};

void check_selected_plugin(const SelectedPlugin& entry,
                           const PerPluginCheckContext& ctx,
                           FindingSink& sink) {
  const auto* plugin = entry.plugin;
  std::map<FormKey, const Record*> records;
  for (const auto* record : entry.records) {
    records.try_emplace(record->form_key, record);
  }
  const auto detailed = ctx.filtered ? collect_scoped_form_links(*plugin, entry.records)
                                     : collect_form_links_detailed(*plugin);
  check_links(*plugin, detailed, records, ctx.winners, ctx.game_master, sink, ctx.loaded_ptr);
  if (entry.has_dialogue) {
    const auto topics = collect_info_topics(*plugin);
    check_dialogue_links(*plugin, entry.first_records, topics.first, ctx.winners, sink);
    for (const auto& cycle : ctx.dialogue->info_cycles) {
      if (cycle.plugin != plugin->key) continue;
      CheckFinding finding;
      finding.code = CheckCode::dialogue_previous_info_cycle;
      finding.severity = CheckSeverity::error;
      finding.plugin = plugin->key;
      finding.record = cycle.record;
      finding.subrecord = sig_pnam;
      finding.message = "INFO previous-info cycle: " + cycle.chain;
      sink.add(std::move(finding));
    }
    for (auto& finding : check_dialogue_records(*plugin, entry.first_records, topics.last, *ctx.dialogue)) {
      sink.add(std::move(finding));
    }
  }
  check_preflight(*plugin, entry.records, sink);
  for (auto& finding : check_record_levels(*plugin, entry.records)) sink.add(std::move(finding));
  check_conditions(*plugin, entry.records, &ctx.winners, ctx.loaded_ptr, sink);
  if (entry.has_quest) check_quest_semantics(*plugin, entry.records, ctx.story_quests, sink);
  if (entry.has_npc) check_race_indexes(*plugin, entry.records, ctx.winners, ctx.loaded_ptr, sink);
  if (ctx.check_localized) {
    check_localized_strings(*plugin, entry.records, *ctx.options.localization_tables, sink);
  }
  if (ctx.options.unexpected_subrecords) {
    check_unexpected_subrecords(*plugin, entry.records, ctx.authored, sink);
  }
}

std::set<FormKey> collect_story_quests(const WinnerMap& winners) {
  std::set<FormKey> story_quests;
  for (const auto& [key, winner] : winners) {
    if (winner.signature != k_smqn || winner.deleted) continue;
    story_quests.insert(winner.members.begin(), winner.members.end());
  }
  return story_quests;
}

}  // namespace

std::vector<std::vector<FormKey>> find_leveled_list_cycles(
    std::span<const Plugin* const> load_order) {
  std::map<FormKey, std::vector<FormKey>> edges;
  for (const auto* plugin : load_order) {
    if (plugin == nullptr) continue;
    std::map<FormKey, bool> first_is_leveled;
    std::optional<PluginFormIdContext> id_context;
    FormLinkTypeLookup type_lookup;
    for (const auto* record : collect_records(*plugin)) {
      const bool leveled = is_leveled(record->header.signature);
      const auto [it, inserted] = first_is_leveled.try_emplace(record->form_key, leveled);
      if (!it->second) continue;
      if (!id_context) {
        id_context = plugin_form_id_context(*plugin);
        type_lookup = plugin_type_lookup(*plugin);
      }
      auto& targets = edges[record->form_key];
      if (inserted) targets.clear();
      std::optional<Record> scratch;
      const Record& view = transient_view(*record, scratch);
      for (const auto& link : collect_record_form_links(view, *id_context, type_lookup).links) {
        targets.push_back(link.key);
      }
    }
  }

  std::map<FormKey, int> state;
  std::set<std::vector<FormKey>> reported;
  std::vector<std::vector<FormKey>> cycles;
  for (const auto& entry : edges) {
    const auto& root = entry.first;
    if (state[root] != 0) continue;
    std::vector<FormKey> path{root};
    std::vector<std::pair<FormKey, std::size_t>> stack{{root, 0}};
    state[root] = 1;
    while (!stack.empty()) {
      auto& frame = stack.back();
      const auto node = frame.first;
      const auto& children = edges.at(node);
      if (frame.second >= children.size()) {
        state[node] = 2;
        stack.pop_back();
        path.pop_back();
        continue;
      }
      const auto child = children[frame.second++];
      if (!edges.contains(child)) continue;
      if (state[child] == 1) {
        const auto start = std::find(path.begin(), path.end(), child);
        std::vector<FormKey> cycle(start, path.end());
        cycle.push_back(child);
        auto identity = cycle;
        identity.pop_back();
        std::rotate(identity.begin(),
                    std::min_element(identity.begin(), identity.end()),
                    identity.end());
        if (reported.insert(identity).second) cycles.push_back(std::move(cycle));
      } else if (state[child] == 0) {
        state[child] = 1;
        path.push_back(child);
        stack.emplace_back(child, 0);
      }
    }
  }
  return cycles;
}

std::vector<CheckFinding> check_load_order(std::span<const Plugin* const> load_order,
                                           const CheckOptions& options,
                                           CheckRunSummary* summary) {
  const auto winners = winning_records(load_order);
  const auto scope = make_scope_filter(options);
  const bool filtered = scope.has_record_filter();
  FindingSink sink{options.limit, {}, false, {}, {}};
  if (filtered) {
    sink.keep = [&](const CheckFinding& finding) {
      return scope.matches_key(finding.record, winners);
    };
  }

  const auto selection = select_plugins_for_check(load_order, scope, winners, filtered);
  const auto game_master = PluginKey::from_filename(k_game_master);
  std::set<Signature> authored;
  if (options.unexpected_subrecords) {
    for (const auto& rule : schema::generated_subrecord_authoring_constraints()) {
      authored.insert(rule.signature);
    }
  }

  // Requires: leveled-list cycles report before per-record findings so a limit cannot starve them.
  if (can_emit_leveled_cycle(load_order, selection, scope, winners)) {
    report_leveled_list_cycles(load_order, scope, winners, sink);
  }

  if (std::any_of(selection.plugins.begin(), selection.plugins.end(),
                  [](const SelectedPlugin& entry) { return entry.has_npc; })) {
    report_face_npc_cycles(scope, winners, sink);
  }

  std::optional<DialogueCheckContext> dialogue;
  if (selection.any_dialogue) dialogue = make_dialogue_check_context(load_order);

  std::set<PluginKey> loaded_plugins;
  for (const auto* plugin : load_order) {
    if (plugin != nullptr) loaded_plugins.insert(plugin->key);
  }
  const auto story_quests = selection.any_quest ? collect_story_quests(winners) : std::set<FormKey>{};

  const PerPluginCheckContext plugin_ctx{
      options,
      winners,
      game_master,
      authored,
      dialogue,
      story_quests,
      options.suppress_unloaded_master_links ? &loaded_plugins : nullptr,
      filtered,
      options.localization_tables != nullptr && selection.localized_selected <= 1,
  };
  for (const auto& entry : selection.plugins) {
    check_selected_plugin(entry, plugin_ctx, sink);
  }

  check_injected_records(load_order, scope, winners, sink);

  if (sink.truncated) {
    CheckFinding finding;
    finding.code = CheckCode::results_truncated;
    finding.severity = CheckSeverity::warning;
    finding.plugin = sink.truncated_plugin;
    finding.message =
        "finding limit " + std::to_string(options.limit) + " reached; results truncated";
    sink.findings.push_back(std::move(finding));
  }
  if (summary != nullptr) summary->truncated = sink.truncated;

  return std::move(sink.findings);
}

}  // namespace fo4

// --- merged from src/checks/check_errors_injected.cpp ---
namespace fo4 {
namespace {

constexpr std::array<std::string_view, 46> k_check_code_names = {
    "invalid_master_index",
    "unresolved_link",
    "wrong_target_type",
    "deleted_target",
    "circular_leveled_list",
    "schema_preflight",
    "branch_starting_topic_not_dial",
    "topic_children_not_dial",
    "deleted_record_content",
    "partial_form_content",
    "light_object_id_overflow",
    "internal_form_id_mismatch",
    "invalid_condition",
    "injected_record",
    "unsupported_vmad_property",
    "results_truncated",
    "dialogue_info_count_mismatch",
    "dialogue_previous_info_cycle",
    "dialogue_previous_info_topic_mismatch",
    "dialogue_branch_quest_mismatch",
    "dialogue_branch_category_invalid",
    "scene_parent_quest_missing",
    "scene_action_topic_not_dial",
    "scene_action_phase_out_of_range",
    "scene_action_alias_unknown",
    "scene_action_index_order",
    "unresolved_string_id",
    "unexpected_subrecord",
    "duplicate_form_id",
    "null_reference",
    "none_reference",
    "required_subrecord_missing",
    "non_persistent_target",
    "flst_invalid_entry",
    "quest_owned_package",
    "not_a_door_reference",
    "alias_forced_none",
    "quest_not_in_story_manager",
    "condition_stage_invalid",
    "perk_rank_exceeds",
    "morph_index_not_found",
    "face_morph_index_not_found",
    "tint_layer_index_not_found",
    "race_unresolved_for_index",
    "event_enum_invalid",
    "face_npc_cycle",
};

static_assert(k_check_code_names.size() ==
              static_cast<std::size_t>(CheckCode::face_npc_cycle) + 1);

using OwnerPluginsMap = std::map<PluginKey, std::vector<const Plugin*>>;

class PluginKeyIndex {
 public:
  bool contains(const Plugin& plugin, const FormKey& key) {
    auto& keys = cache_[&plugin];
    if (keys.empty()) {
      const auto records = collect_records(plugin);
      keys.reserve(records.size());
      for (const auto* record : records) keys.push_back(record->form_key);
      std::sort(keys.begin(), keys.end());
      keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    }
    return std::binary_search(keys.begin(), keys.end(), key);
  }

 private:
  std::unordered_map<const Plugin*, std::vector<FormKey>> cache_;
};

OwnerPluginsMap index_owner_plugins(std::span<const Plugin* const> load_order) {
  OwnerPluginsMap by_key;
  for (const auto* plugin : load_order) {
    if (plugin != nullptr) by_key[plugin->key].push_back(plugin);
  }
  return by_key;
}

bool owner_absent_or_contains(const OwnerPluginsMap& by_key,
                              const FormKey& key,
                              PluginKeyIndex& index) {
  const auto owner = by_key.find(key.owner());
  if (owner == by_key.end()) return true;
  for (const auto* owner_plugin : owner->second) {
    if (index.contains(*owner_plugin, key)) return true;
  }
  return false;
}

void emit_injected_record(const Plugin& plugin, const FormKey& key, FindingSink& sink) {
  CheckFinding finding;
  finding.code = CheckCode::injected_record;
  finding.severity = CheckSeverity::warning;
  finding.plugin = plugin.key;
  finding.record = key;
  finding.message = key.to_string() + " sits in " + std::string{plugin.key.filename()} +
                    " but its form ID belongs to " +
                    std::string{key.owner().filename()} + ", which has no such record";
  sink.add(std::move(finding));
}

bool claimed_in_earlier_plugin(std::span<const Plugin* const> earlier,
                               const FormKey& key,
                               PluginKeyIndex& index) {
  for (const auto* prior : earlier) {
    if (prior != nullptr && index.contains(*prior, key)) return true;
  }
  return false;
}

struct ScopedInjectedContext {
  const OwnerPluginsMap& by_key;
  const ScopeFilter& scope;
  const WinnerMap& winners;
  PluginKeyIndex& index;
  std::set<FormKey>& seen_injected;
  FindingSink& sink;
};

void check_injected_plugin_scoped(const Plugin& plugin,
                                  std::span<const Plugin* const> earlier,
                                  ScopedInjectedContext& ctx) {
  for (const auto* record : collect_records(plugin)) {
    const auto& key = record->form_key;
    if (key.owner() == plugin.key) continue;
    if (!ctx.scope.matches_key(key, ctx.winners)) continue;
    if (!ctx.seen_injected.insert(key).second) continue;
    if (owner_absent_or_contains(ctx.by_key, key, ctx.index)) continue;
    if (claimed_in_earlier_plugin(earlier, key, ctx.index)) continue;
    emit_injected_record(plugin, key, ctx.sink);
  }
}

void check_injected_records_scoped(std::span<const Plugin* const> load_order,
                                   const ScopeFilter& scope,
                                   const WinnerMap& winners,
                                   FindingSink& sink) {
  const auto by_key = index_owner_plugins(load_order);
  PluginKeyIndex index;
  std::set<FormKey> seen_injected;
  ScopedInjectedContext ctx{by_key, scope, winners, index, seen_injected, sink};
  for (std::size_t i = 0; i < load_order.size(); ++i) {
    const auto* plugin = load_order[i];
    if (plugin == nullptr || !scope.plugin_selected(plugin->key)) continue;
    check_injected_plugin_scoped(*plugin, load_order.first(i), ctx);
  }
}

void check_injected_records_full(std::span<const Plugin* const> load_order,
                                 const ScopeFilter& scope,
                                 FindingSink& sink) {
  const auto by_key = index_owner_plugins(load_order);
  PluginKeyIndex index;
  std::set<FormKey> claimed;
  for (const auto* plugin : load_order) {
    if (plugin == nullptr) continue;
    for (const auto* record : collect_records(*plugin)) {
      const auto& key = record->form_key;
      const bool first = claimed.insert(key).second;
      if (!first || key.owner() == plugin->key) continue;
      if (owner_absent_or_contains(by_key, key, index)) continue;
      if (!scope.plugin_selected(plugin->key)) continue;
      emit_injected_record(*plugin, key, sink);
    }
  }
}

}  // namespace

std::string_view check_code_name(CheckCode code) noexcept {
  const auto index = static_cast<std::size_t>(code);
  return index < k_check_code_names.size() ? k_check_code_names[index] : "unknown";
}

std::string_view check_severity_name(CheckSeverity severity) noexcept {
  return severity == CheckSeverity::error ? "error" : "warning";
}

void check_injected_records(std::span<const Plugin* const> load_order,
                            const ScopeFilter& scope,
                            const WinnerMap& winners,
                            FindingSink& sink) {
  if (scope.has_any_filter()) {
    check_injected_records_scoped(load_order, scope, winners, sink);
  } else {
    check_injected_records_full(load_order, scope, sink);
  }
}

}  // namespace fo4
