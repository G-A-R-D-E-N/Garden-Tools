#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/plugin/localized_string_lookup.hpp"
#include "fo4/plugin_core/container.hpp"

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::patch {

class ItemSorterError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

enum class SorterStyle {
  bracket,
  icon_braces,
  icon_parens,
};

std::optional<SorterStyle> parse_sorter_style(std::string_view name) noexcept;
std::string_view sorter_style_name(SorterStyle style) noexcept;

// Every non-empty list must hold for a rule to fire; inside a *_any list one hit is enough.
struct SorterCondition {
  std::vector<std::string> keywords_any;
  std::vector<std::string> editor_id_contains_any;
  std::vector<std::string> facts_all;
  std::vector<std::string> facts_any;
  std::vector<std::string> facts_none;
};

struct SorterRule {
  std::string id;
  std::vector<Signature> types;
  SorterCondition when;
  std::string label;
  std::string icon;
};

struct SorterRules {
  std::vector<SorterRule> rules;
};

SorterRules parse_sorter_rules(std::string_view json);
std::string_view default_sorter_rules_json();
const SorterRules& default_sorter_rules();

std::string format_sorter_tag(const SorterRule& rule, SorterStyle style);

enum class SorterRowStatus {
  planned,
  already_tagged,
  no_name,
  innr_instance,
  localized_unresolved,
  undecodable,
};

std::string_view sorter_row_status_name(SorterRowStatus status) noexcept;

struct SorterRow {
  FormKey key;
  Signature signature{};
  std::size_t source_plugin{0};
  std::string editor_id;
  std::string old_name;
  std::string new_name;
  std::string rule_id;
  std::string tag;
  SorterRowStatus status{SorterRowStatus::planned};
  std::string reason;
};

struct SorterOptions {
  SorterStyle style{SorterStyle::bracket};
  std::vector<std::string> plugins;
  std::vector<Signature> types;
  std::vector<std::string> excluded;
  // Requires strings to read or copy records of localized plugins.
  const LocalizedStringLookup* strings{nullptr};
};

std::vector<SorterRow> plan_sorter_rows(const env::Environment& env,
                                        const SorterRules& rules,
                                        const SorterOptions& options);

struct SorterPatchResult {
  Plugin patch;
  std::size_t written{0};
  std::size_t skipped{0};
};

SorterPatchResult build_sorter_patch(const env::Environment& env,
                                     const std::vector<SorterRow>& rows,
                                     Plugin base,
                                     const LocalizedStringLookup* strings);

}  // namespace fo4::patch
