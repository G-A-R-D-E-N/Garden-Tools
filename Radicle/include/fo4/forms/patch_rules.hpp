#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/core/plugin_key.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/schema/scalar.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4 {

enum class PatchCompare { eq, ne, lt, le, gt, ge, contains };

enum class PatchActionKind { multiply, set, add_keyword, remove_keyword, add_leveled_entry, rename };

struct PatchCondition {
  std::string field;
  PatchCompare op{PatchCompare::eq};
  std::string value;
};

struct PatchFilter {
  std::vector<std::string> types;
  std::vector<std::string> plugins;
  std::string editor_id_regex;
  std::vector<std::string> has_keywords;
  std::vector<std::string> lacks_keywords;
  std::vector<PatchCondition> conditions;
};

struct PatchAction {
  PatchActionKind kind{PatchActionKind::multiply};
  std::string field;
  std::string value;
  std::uint16_t level{1};
  std::uint16_t count{1};
  std::string target{"editor_id"};
  std::string pattern;
  std::string find;
};

struct PatchRule {
  std::string name;
  PatchFilter filter;
  std::vector<PatchAction> actions;
};

struct PatchRuleSet {
  std::string name;
  std::vector<PatchRule> rules;
};

struct PatchRuleError {
  std::string code;
  std::string message;
};

std::expected<PatchRuleSet, PatchRuleError> parse_patch_rule_set(std::string_view json_text);
std::string patch_rule_set_to_json(const PatchRuleSet& rules);

// Constraint: display_name is optional; without it a name is readable only when the plugin stores it inline.
struct PatchRuleHost {
  std::function<std::optional<FormKey>(std::string_view)> resolve_value;
  std::function<std::optional<Signature>(const FormKey&)> winner_signature;
  std::function<void(Plugin&, const PluginKey&)> ensure_master;
  std::function<std::optional<std::string>(const Plugin&, const Record&)> display_name;
};

struct PatchChange {
  const Plugin* source{nullptr};
  FormKey key{};
  Signature signature{};
  std::string editor_id;
  std::string rule;
  std::string plugin;
  PatchActionKind kind{PatchActionKind::set};
  std::string field;
  std::string old_value;
  std::string new_value;
  std::optional<schema::ScalarFieldDescriptor> scalar;
  std::size_t index{0};
  std::optional<schema::FormLinkListDescriptor> list;
  FormKey target{};
  std::uint16_t level{1};
  std::uint16_t count{1};
  bool rename_name{false};
};

struct PatchSkip {
  FormKey key{};
  std::string editor_id;
  std::string rule;
  std::string reason;
};

struct PatchPlan {
  std::vector<PatchChange> changes;
  std::vector<PatchSkip> skipped;
  std::size_t records_matched{0};
  std::size_t unchanged{0};
};

// Invariant: load_order must not contain the patch plugin, so old values always come from the winner under it.
std::expected<PatchPlan, PatchRuleError> plan_patch_rules(std::span<const Plugin* const> load_order,
                                                          const PatchRuleSet& rules,
                                                          const PatchRuleHost& host,
                                                          bool patch_localized);

struct PatchApplyResult {
  std::size_t records{0};
  std::size_t applied{0};
  std::size_t inserted{0};
  std::size_t failed{0};
  bool changed{false};
  std::vector<std::string> errors;
  std::optional<Plugin> plugin;
};

PatchApplyResult apply_patch_plan(const Plugin& base, const PatchPlan& plan, const PatchRuleHost& host);

}  // namespace fo4
