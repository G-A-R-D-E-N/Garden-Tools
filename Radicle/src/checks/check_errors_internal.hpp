#pragma once

#include "fo4/checks/plugin_validation.hpp"
#include "fo4/schema/condition_functions.hpp"
#include "fo4/schema/form_links.hpp"

#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include <cstdint>
#include <functional>
#include <set>
#include <utility>

namespace fo4 {

struct DialogueCheckContext {
  struct Winner {
    Signature signature{};
    PluginKey plugin;
  };

  struct InfoCycle {
    FormKey record;
    PluginKey plugin;
    std::string chain;
  };

  std::map<FormKey, Winner> winners;
  std::map<FormKey, std::optional<FormKey>> topics;
  std::map<FormKey, std::size_t> info_counts;
  std::map<FormKey, FormKey> branch_quests;
  std::vector<InfoCycle> info_cycles;
};

using DialogueTopics = std::map<FormKey, std::optional<FormKey>>;

DialogueCheckContext make_dialogue_check_context(std::span<const Plugin* const> load_order);

std::vector<CheckFinding> check_dialogue(const Plugin& plugin,
                                         const DialogueCheckContext& context);

std::vector<CheckFinding> check_dialogue_records(const Plugin& plugin,
                                                 std::span<const Record* const> records,
                                                 const DialogueTopics& topics,
                                                 const DialogueCheckContext& context);

std::optional<FormKey> first_link_target(const Record& record, Signature subrecord,
                                         const PluginFormIdContext& context);

bool scene_parent_is(const Record& record, const FormKey& quest,
                     const PluginFormIdContext& context);

std::vector<CheckFinding> check_record_levels(const Plugin& plugin);
std::vector<CheckFinding> check_record_levels(const Plugin& plugin,
                                              std::span<const Record* const> records);

struct WinnerInfo {
  Signature signature{};
  bool deleted{false};
  PluginKey plugin;
  bool persistent{false};
  const Record* record{nullptr};
  const Plugin* source{nullptr};
  std::vector<FormKey> members;
  std::vector<std::int32_t> stages;
};

// Requires: record is the winning record of its form key and plugin holds it; both must outlive the returned info.
// Invariant: members holds the resolved FLST LNAM entries or the SMQN NNAM quests, and stays empty for other records.
WinnerInfo make_winner_info(const Record& record, const Plugin& plugin);

using WinnerMap = std::map<FormKey, WinnerInfo>;

bool is_leveled(Signature signature) noexcept;

WinnerMap winning_records(std::span<const Plugin* const> load_order);

std::optional<FormKey> resolved_or_empty(RawFormId raw, const PluginFormIdContext& context);

// Requires: sub is a 4-byte FormID subrecord of the plugin that context describes; null, None and unresolvable links give nullopt.
std::optional<FormKey> stored_form_key(const Subrecord& sub, const PluginFormIdContext& context);

struct FindingSink {
  std::size_t limit{0};
  std::vector<CheckFinding> findings;
  bool truncated{false};
  PluginKey truncated_plugin;
  std::function<bool(const CheckFinding&)> keep;

  [[nodiscard]] bool full() const noexcept { return limit != 0 && findings.size() >= limit; }
  void add(CheckFinding finding) {
    if (keep && !keep(finding)) return;
    if (full()) {
      truncated = true;
      if (truncated_plugin.filename().empty()) truncated_plugin = finding.plugin;
      return;
    }
    findings.push_back(std::move(finding));
  }
};

void check_links(const Plugin& plugin,
                 const FormLinkCollection& detailed,
                 const std::map<FormKey, const Record*>& records,
                 const WinnerMap& winners,
                 const PluginKey& game_master,
                 FindingSink& sink,
                 const std::set<PluginKey>* loaded_plugins = nullptr);

void check_dialogue_links(const Plugin& plugin,
                          std::span<const Record* const> records,
                          const DialogueTopics& topics,
                          const WinnerMap& winners,
                          FindingSink& sink);

// Requires: winners, when given, covers the whole load order; null skips the quest stage check.
void check_conditions(const Plugin& plugin,
                      std::span<const Record* const> records,
                      const WinnerMap* winners,
                      const std::set<PluginKey>* loaded_plugins,
                      FindingSink& sink);

// Requires: record is a decoded view; deleted, partial-form and undecodable records are skipped.
void check_required_subrecords(const Plugin& plugin, const Record& record, FindingSink& sink);

// Requires: records are the plugin's records; story_quests is the set of quests listed by winning SMQN nodes (empty skips that check).
void check_quest_semantics(const Plugin& plugin, std::span<const Record* const> records,
                           const std::set<FormKey>& story_quests, FindingSink& sink);

// Requires: function is the descriptor of the CTDA in sub; only functions whose first parameter is the event type are checked.
void check_condition_event(const Plugin& plugin, const Record& record, const Subrecord& sub,
                           const schema::ConditionFunction& function, FindingSink& sink);

// Requires: winners covers the whole load order; loaded_plugins, when given, skips races of masters that are not loaded.
void check_race_indexes(const Plugin& plugin, std::span<const Record* const> records,
                        const WinnerMap& winners, const std::set<PluginKey>* loaded_plugins,
                        FindingSink& sink);

void check_preflight(const Plugin& plugin,
                     std::span<const Record* const> records,
                     FindingSink& sink);

struct ScopeFilter {
  std::set<PluginKey> plugins;
  std::set<FormKey> records;
  std::set<Signature> signatures;

  [[nodiscard]] bool has_record_filter() const noexcept {
    return !records.empty() || !signatures.empty();
  }
  [[nodiscard]] bool has_any_filter() const noexcept {
    return !plugins.empty() || has_record_filter();
  }
  [[nodiscard]] bool plugin_selected(const PluginKey& key) const {
    return plugins.empty() || plugins.contains(key);
  }
  [[nodiscard]] bool matches_key(const FormKey& key, const WinnerMap& winners) const {
    if (!has_record_filter()) return true;
    if (records.contains(key)) return true;
    if (signatures.empty()) return false;
    const auto found = winners.find(key);
    return found != winners.end() && signatures.contains(found->second.signature);
  }
};

// Requires: winners covers the whole load order; reports each cycle of winning NPC_ Traits-template links once.
void report_face_npc_cycles(const ScopeFilter& scope, const WinnerMap& winners, FindingSink& sink);

void check_injected_records(std::span<const Plugin* const> load_order,
                            const ScopeFilter& scope,
                            const WinnerMap& winners,
                            FindingSink& sink);

}  // namespace fo4
