#pragma once

#include "check_dialogue.hpp"
#include "fo4/checks/check_errors.hpp"
#include "fo4/schema/condition_functions.hpp"
#include "fo4/schema/form_links.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <vector>

namespace fo4 {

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

}  // namespace fo4
