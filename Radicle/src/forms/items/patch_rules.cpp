#include "fo4/forms/patch_rules.hpp"

#include "fo4/forms/leveled_list.hpp"
#include "fo4/plugin/batch_patch.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/semantic_fields.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <map>
#include <nlohmann/json.hpp>
#include <regex>
#include <set>
#include <stdexcept>
#include <utility>

namespace fo4 {
namespace {

using Json = nlohmann::json;

std::string lower(std::string_view value) {
  std::string out(value);
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return out;
}

std::string upper(std::string_view value) {
  std::string out(value);
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
  return out;
}

std::string trim(std::string_view value) {
  std::size_t begin = 0;
  while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin]))) ++begin;
  std::size_t end = value.size();
  while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) --end;
  return std::string(value.substr(begin, end - begin));
}

std::unexpected<PatchRuleError> fail(std::string code, std::string message) {
  return std::unexpected(PatchRuleError{std::move(code), std::move(message)});
}

constexpr std::pair<PatchCompare, const char*> k_compare_names[] = {
    {PatchCompare::eq, "=="}, {PatchCompare::ne, "!="}, {PatchCompare::lt, "<"},
    {PatchCompare::le, "<="}, {PatchCompare::gt, ">"},  {PatchCompare::ge, ">="},
    {PatchCompare::contains, "contains"},
};

constexpr std::pair<PatchActionKind, const char*> k_action_names[] = {
    {PatchActionKind::multiply, "multiply"},
    {PatchActionKind::set, "set"},
    {PatchActionKind::add_keyword, "add_keyword"},
    {PatchActionKind::remove_keyword, "remove_keyword"},
    {PatchActionKind::add_leveled_entry, "add_leveled_entry"},
    {PatchActionKind::rename, "rename"},
};

const char* compare_name(PatchCompare op) {
  for (const auto& [value, name] : k_compare_names) {
    if (value == op) return name;
  }
  return "==";
}

const char* action_name(PatchActionKind kind) {
  for (const auto& [value, name] : k_action_names) {
    if (value == kind) return name;
  }
  return "set";
}

std::string text_of(const Json& object, const char* key) {
  const auto found = object.find(key);
  if (found == object.end() || found->is_null()) return {};
  if (found->is_string()) return found->get<std::string>();
  if (found->is_number()) return found->dump();
  throw std::runtime_error(std::string(key) + " must be a string");
}

std::vector<std::string> texts_of(const Json& object, const char* key) {
  std::vector<std::string> out;
  const auto found = object.find(key);
  if (found == object.end() || found->is_null()) return out;
  if (!found->is_array()) throw std::runtime_error(std::string(key) + " must be an array of strings");
  for (const auto& item : *found) {
    if (!item.is_string()) throw std::runtime_error(std::string(key) + " must be an array of strings");
    const auto text = trim(item.get<std::string>());
    if (!text.empty()) out.push_back(text);
  }
  return out;
}

std::uint16_t small_of(const Json& object, const char* key, std::uint16_t fallback) {
  const auto found = object.find(key);
  if (found == object.end() || found->is_null()) return fallback;
  if (!found->is_number_integer()) throw std::runtime_error(std::string(key) + " must be an integer");
  const auto value = found->get<long long>();
  if (value < 0 || value > 65535) throw std::runtime_error(std::string(key) + " must be 0 to 65535");
  return static_cast<std::uint16_t>(value);
}

std::optional<double> parse_number(std::string_view text) {
  const auto value = trim(text);
  if (value.empty()) return std::nullopt;
  char* end = nullptr;
  const double parsed = std::strtod(value.c_str(), &end);
  if (end == value.c_str() || *end != '\0' || !std::isfinite(parsed)) return std::nullopt;
  return parsed;
}

std::string format_number(double value, bool integer) {
  if (integer) return std::to_string(static_cast<long long>(std::llround(value)));
  char buffer[400];
  if (std::fabs(value) < 1e15) {
    std::snprintf(buffer, sizeof(buffer), "%.9f", value);
    std::string text = buffer;
    if (text.find('.') != std::string::npos) {
      while (text.back() == '0') text.pop_back();
      if (text.back() == '.') text.pop_back();
    }
    return text.empty() || text == "-0" ? "0" : text;
  }
  std::snprintf(buffer, sizeof(buffer), "%.7g", value);
  return buffer;
}

bool numeric_scalar(const schema::ScalarDescriptor& scalar) {
  switch (scalar.storage) {
    case schema::ScalarStorage::u8:
    case schema::ScalarStorage::u16:
    case schema::ScalarStorage::u32:
    case schema::ScalarStorage::i32:
    case schema::ScalarStorage::f32:
    case schema::ScalarStorage::i8:
    case schema::ScalarStorage::i16:
      break;
    default:
      return false;
  }
  return scalar.presentation == schema::ScalarPresentation::identity ||
         scalar.presentation == schema::ScalarPresentation::percent_0_100;
}

bool bounded(const schema::ScalarDescriptor& scalar) { return scalar.maximum > scalar.minimum; }

bool same_number(double a, double b, bool integer) {
  return integer ? std::llround(a) == std::llround(b) : static_cast<float>(a) == static_cast<float>(b);
}

struct ScalarRef {
  schema::ScalarFieldDescriptor desc;
  std::size_t index{0};
};

std::optional<ScalarRef> resolve_scalar(std::string_view field) {
  const auto address = semantic_field_address(field);
  const auto path = address ? address->path : field;
  const auto desc = schema::scalar_field_descriptor(path);
  if (!desc) return std::nullopt;
  return ScalarRef{*desc, address ? address->index : 0};
}

std::optional<schema::FormLinkListDescriptor> keyword_list(Signature signature) {
  auto list = schema::formlink_list_descriptor(signature, "Keywords");
  if (!list) list = schema::formlink_list_descriptor_by_field(signature, "Keywords");
  return list;
}

bool contains_folded(std::string_view haystack, std::string_view needle) {
  return lower(haystack).find(lower(needle)) != std::string::npos;
}

bool compare_values(const std::string& actual, PatchCompare op, const std::string& expected) {
  if (op == PatchCompare::contains) return contains_folded(actual, expected);
  const auto a = parse_number(actual);
  const auto b = parse_number(expected);
  if (a && b) {
    switch (op) {
      case PatchCompare::eq: return *a == *b;
      case PatchCompare::ne: return *a != *b;
      case PatchCompare::lt: return *a < *b;
      case PatchCompare::le: return *a <= *b;
      case PatchCompare::gt: return *a > *b;
      case PatchCompare::ge: return *a >= *b;
      case PatchCompare::contains: break;
    }
  }
  if (op == PatchCompare::eq) return lower(actual) == lower(expected);
  if (op == PatchCompare::ne) return lower(actual) != lower(expected);
  return false;
}

struct CompiledCondition {
  ScalarRef scalar;
  PatchCompare op{PatchCompare::eq};
  std::string value;
};

struct CompiledAction {
  const PatchAction* action{nullptr};
  std::optional<ScalarRef> scalar;
  double number{0.0};
  FormKey target{};
  std::optional<std::regex> find;
};

struct CompiledRule {
  const PatchRule* rule{nullptr};
  std::vector<Signature> types;
  std::vector<std::string> plugins;
  std::optional<std::regex> editor_id;
  std::vector<FormKey> has;
  std::vector<FormKey> lacks;
  std::vector<CompiledCondition> conditions;
  std::vector<CompiledAction> actions;
};

bool has_type(const std::vector<Signature>& types, Signature signature) {
  return std::find(types.begin(), types.end(), signature) != types.end();
}

std::expected<FormKey, PatchRuleError> resolve_keyword(const std::string& text, const PatchRuleHost& host,
                                                       const std::string& rule) {
  const auto key = host.resolve_value(text);
  if (!key) return fail("PatchRuleInvalid", "rule '" + rule + "': '" + text + "' is not a FormKey or a loaded EditorID");
  const auto signature = host.winner_signature(*key);
  if (!signature || *signature != Signature::from_string("KYWD")) {
    return fail("PatchRuleInvalid", "rule '" + rule + "': '" + text + "' is not a keyword");
  }
  return *key;
}

std::expected<std::regex, PatchRuleError> compile_regex(const std::string& pattern, bool ignore_case,
                                                        const std::string& rule) {
  try {
    auto flags = std::regex::ECMAScript;
    if (ignore_case) flags |= std::regex::icase;
    return std::regex(pattern, flags);
  } catch (const std::regex_error& error) {
    return fail("PatchRuleInvalid", "rule '" + rule + "': bad regex '" + pattern + "': " + error.what());
  }
}

std::expected<CompiledRule, PatchRuleError> compile_rule(const PatchRule& rule, const PatchRuleHost& host,
                                                         bool patch_localized) {
  CompiledRule out;
  out.rule = &rule;
  const auto& name = rule.name;
  const auto bad = [&](const std::string& message) { return fail("PatchRuleInvalid", "rule '" + name + "': " + message); };

  for (const auto& type : rule.filter.types) {
    if (type.size() != 4) return bad("record type must be four letters: " + type);
    out.types.push_back(Signature::from_string(upper(type)));
  }
  if (out.types.empty()) return bad("choose at least one record type");
  if (rule.actions.empty()) return bad("add at least one action");
  for (const auto& plugin : rule.filter.plugins) out.plugins.push_back(lower(plugin));

  if (!rule.filter.editor_id_regex.empty()) {
    auto compiled = compile_regex(rule.filter.editor_id_regex, true, name);
    if (!compiled) return std::unexpected(compiled.error());
    out.editor_id = std::move(*compiled);
  }
  for (const auto& text : rule.filter.has_keywords) {
    const auto key = resolve_keyword(text, host, name);
    if (!key) return std::unexpected(key.error());
    out.has.push_back(*key);
  }
  for (const auto& text : rule.filter.lacks_keywords) {
    const auto key = resolve_keyword(text, host, name);
    if (!key) return std::unexpected(key.error());
    out.lacks.push_back(*key);
  }
  for (const auto& condition : rule.filter.conditions) {
    const auto scalar = resolve_scalar(condition.field);
    if (!scalar) return bad("condition field is not a schema scalar: " + condition.field);
    if (!has_type(out.types, scalar->desc.record)) {
      return bad("condition field " + condition.field + " does not apply to the chosen record types");
    }
    out.conditions.push_back({*scalar, condition.op, condition.value});
  }

  for (const auto& action : rule.actions) {
    CompiledAction compiled;
    compiled.action = &action;
    switch (action.kind) {
      case PatchActionKind::multiply:
      case PatchActionKind::set: {
        const auto scalar = resolve_scalar(action.field);
        if (!scalar) return bad("field is not a schema scalar: " + action.field);
        if (!has_type(out.types, scalar->desc.record)) {
          return bad("field " + action.field + " does not apply to the chosen record types");
        }
        if (!numeric_scalar(scalar->desc.scalar)) return bad("field " + action.field + " is not a plain numeric field");
        const auto number = parse_number(action.value);
        if (!number) return bad(std::string(action_name(action.kind)) + " needs a number, got '" + action.value + "'");
        if (action.kind == PatchActionKind::set) {
          const auto& scalar_desc = scalar->desc.scalar;
          if (bounded(scalar_desc) && (*number < scalar_desc.minimum || *number > scalar_desc.maximum)) {
            return bad("value " + action.value + " is outside the range of " + action.field);
          }
          if (scalar_desc.storage != schema::ScalarStorage::f32 && *number != std::floor(*number)) {
            return bad("value " + action.value + " must be a whole number for " + action.field);
          }
        }
        compiled.scalar = scalar;
        compiled.number = *number;
        break;
      }
      case PatchActionKind::add_keyword:
      case PatchActionKind::remove_keyword: {
        const auto key = resolve_keyword(action.value, host, name);
        if (!key) return std::unexpected(key.error());
        for (const auto type : out.types) {
          if (!keyword_list(type)) return bad(type.to_string() + " records have no Keywords list");
        }
        compiled.target = *key;
        break;
      }
      case PatchActionKind::add_leveled_entry: {
        for (const auto type : out.types) {
          if (type != Signature::from_string("LVLI") && type != Signature::from_string("LVLN")) {
            return bad("leveled entries can be added to LVLI and LVLN only, not " + type.to_string());
          }
        }
        const auto key = host.resolve_value(action.value);
        if (!key || !host.winner_signature(*key)) {
          return bad("'" + action.value + "' is not a FormKey or a loaded EditorID");
        }
        if (action.level == 0 || action.count == 0) return bad("level and count must be at least 1");
        compiled.target = *key;
        break;
      }
      case PatchActionKind::rename: {
        if (action.target != "editor_id" && action.target != "name") return bad("rename target must be editor_id or name");
        if (action.pattern.empty()) return bad("rename needs a pattern");
        if (action.target == "name" && patch_localized) {
          return fail("PatchNameNeedsInlinePlugin",
                      "rule '" + name + "': renaming display names needs a patch plugin that is not localized");
        }
        if (!action.find.empty()) {
          auto compiled_find = compile_regex(action.find, false, name);
          if (!compiled_find) return std::unexpected(compiled_find.error());
          compiled.find = std::move(*compiled_find);
        }
        break;
      }
    }
    out.actions.push_back(std::move(compiled));
  }
  return out;
}

struct Version {
  const Plugin* plugin{nullptr};
  const Record* record{nullptr};
};

struct RecordState {
  std::map<std::string, std::string> values;
  std::set<FormKey> added;
  std::set<FormKey> removed;
  std::vector<std::pair<FormKey, std::uint16_t>> leveled;
  std::optional<std::string> editor_id;
  std::optional<std::string> name;
};

std::optional<std::string> current_name(const Plugin& plugin, const Record& record, const PatchRuleHost& host) {
  if (host.display_name) {
    if (auto named = host.display_name(plugin, record)) return named;
  }
  const auto full = record_full_name(plugin, record);
  if (full.state != RecordNameState::present || full.value.localized()) return std::nullopt;
  return text::bytes_to_utf8(full.value.inline_text());
}

std::string expand_pattern(const std::string& pattern, const std::string& edid, const std::string& name, bool escape_dollar) {
  const auto safe = [&](const std::string& value) {
    if (!escape_dollar) return value;
    std::string out;
    for (const char ch : value) {
      if (ch == '$') out += '$';
      out += ch;
    }
    return out;
  };
  std::string out;
  for (std::size_t i = 0; i < pattern.size();) {
    if (pattern.compare(i, 6, "{edid}") == 0) {
      out += safe(edid);
      i += 6;
    } else if (pattern.compare(i, 6, "{name}") == 0) {
      out += safe(name);
      i += 6;
    } else {
      out += pattern[i++];
    }
  }
  return out;
}

bool valid_rename(const std::string& value, bool name) {
  if (value.empty() || value.find('\0') != std::string::npos) return false;
  if (name) return text::is_valid_utf8(value);
  return std::none_of(value.begin(), value.end(), [](unsigned char ch) { return ch <= 0x20 || ch >= 0x7f; });
}

}  // namespace

std::expected<PatchRuleSet, PatchRuleError> parse_patch_rule_set(std::string_view json_text) {
  try {
    const auto root = Json::parse(json_text.begin(), json_text.end());
    if (!root.is_object()) return fail("InvalidRuleSet", "a rule set must be a JSON object");
    PatchRuleSet set;
    set.name = text_of(root, "name");
    const auto rules = root.find("rules");
    if (rules == root.end() || !rules->is_array()) return fail("InvalidRuleSet", "rules must be an array");
    for (const auto& raw : *rules) {
      if (!raw.is_object()) return fail("InvalidRuleSet", "every rule must be an object");
      PatchRule rule;
      rule.name = text_of(raw, "name");
      if (const auto filter = raw.find("filter"); filter != raw.end() && filter->is_object()) {
        rule.filter.types = texts_of(*filter, "types");
        rule.filter.plugins = texts_of(*filter, "plugins");
        rule.filter.editor_id_regex = text_of(*filter, "editorIdRegex");
        rule.filter.has_keywords = texts_of(*filter, "hasKeywords");
        rule.filter.lacks_keywords = texts_of(*filter, "lacksKeywords");
        if (const auto conditions = filter->find("conditions"); conditions != filter->end() && conditions->is_array()) {
          for (const auto& item : *conditions) {
            PatchCondition condition;
            condition.field = trim(text_of(item, "field"));
            condition.value = text_of(item, "value");
            const auto op = text_of(item, "op");
            const auto found = std::find_if(std::begin(k_compare_names), std::end(k_compare_names),
                                            [&](const auto& entry) { return op == entry.second; });
            if (found == std::end(k_compare_names)) return fail("InvalidRuleSet", "unknown condition op: " + op);
            condition.op = found->first;
            rule.filter.conditions.push_back(std::move(condition));
          }
        }
      }
      if (const auto actions = raw.find("actions"); actions != raw.end() && actions->is_array()) {
        for (const auto& item : *actions) {
          PatchAction action;
          const auto kind = text_of(item, "kind");
          const auto found = std::find_if(std::begin(k_action_names), std::end(k_action_names),
                                          [&](const auto& entry) { return kind == entry.second; });
          if (found == std::end(k_action_names)) return fail("InvalidRuleSet", "unknown action kind: " + kind);
          action.kind = found->first;
          action.field = trim(text_of(item, "field"));
          action.value = trim(text_of(item, "value"));
          action.level = small_of(item, "level", 1);
          action.count = small_of(item, "count", 1);
          if (item.contains("target")) action.target = text_of(item, "target");
          action.pattern = text_of(item, "pattern");
          action.find = text_of(item, "find");
          rule.actions.push_back(std::move(action));
        }
      }
      set.rules.push_back(std::move(rule));
    }
    return set;
  } catch (const std::exception& error) {
    return fail("InvalidRuleSet", error.what());
  }
}

std::string patch_rule_set_to_json(const PatchRuleSet& rules) {
  Json root = {{"version", 1}, {"name", rules.name}, {"rules", Json::array()}};
  for (const auto& rule : rules.rules) {
    Json conditions = Json::array();
    for (const auto& condition : rule.filter.conditions) {
      conditions.push_back({{"field", condition.field}, {"op", compare_name(condition.op)}, {"value", condition.value}});
    }
    Json actions = Json::array();
    for (const auto& action : rule.actions) {
      actions.push_back({{"kind", action_name(action.kind)},
                         {"field", action.field},
                         {"value", action.value},
                         {"level", action.level},
                         {"count", action.count},
                         {"target", action.target},
                         {"pattern", action.pattern},
                         {"find", action.find}});
    }
    root["rules"].push_back({{"name", rule.name},
                             {"filter",
                              {{"types", rule.filter.types},
                               {"plugins", rule.filter.plugins},
                               {"editorIdRegex", rule.filter.editor_id_regex},
                               {"hasKeywords", rule.filter.has_keywords},
                               {"lacksKeywords", rule.filter.lacks_keywords},
                               {"conditions", std::move(conditions)}}},
                             {"actions", std::move(actions)}});
  }
  return root.dump(2);
}

std::expected<PatchPlan, PatchRuleError> plan_patch_rules(std::span<const Plugin* const> load_order,
                                                          const PatchRuleSet& rules,
                                                          const PatchRuleHost& host,
                                                          bool patch_localized) {
  if (!host.resolve_value || !host.winner_signature || !host.ensure_master) {
    return fail("PatchHostIncomplete", "patch rule host callbacks are not all provided");
  }
  if (rules.rules.empty()) return fail("PatchRulesEmpty", "the rule set has no rules");

  std::vector<CompiledRule> compiled;
  std::vector<Signature> wanted;
  for (std::size_t i = 0; i < rules.rules.size(); ++i) {
    auto one = compile_rule(rules.rules[i], host, patch_localized);
    if (!one) return std::unexpected(one.error());
    for (const auto type : one->types) {
      if (!has_type(wanted, type)) wanted.push_back(type);
    }
    compiled.push_back(std::move(*one));
  }

  std::map<FormKey, std::vector<Version>> versions;
  for (const auto* plugin : load_order) {
    for (const auto* record : collect_records(*plugin)) {
      if (has_type(wanted, record->header.signature)) versions[record->form_key].push_back({plugin, record});
    }
  }

  PatchPlan plan;
  for (const auto& entry : versions) {
    const FormKey& key = entry.first;
    const auto& history = entry.second;
    const auto& winner = history.back();
    const auto& record = *winner.record;
    const auto signature = record.header.signature;
    if (record.header.flags.is_deleted() || record.undecodable) continue;
    const auto edid = record_editor_id(record);
    const std::string winner_plugin(winner.plugin->key.filename());
    RecordState state;
    bool matched = false;

    const auto skip = [&](const CompiledRule& rule, std::string reason) {
      plan.skipped.push_back({key, edid, rule.rule->name, std::move(reason)});
    };

    for (const auto& rule : compiled) {
      if (!has_type(rule.types, signature)) continue;
      if (!rule.plugins.empty()) {
        const bool listed = std::any_of(history.begin(), history.end(), [&](const Version& version) {
          const auto file = lower(version.plugin->key.filename());
          return std::find(rule.plugins.begin(), rule.plugins.end(), file) != rule.plugins.end();
        });
        if (!listed) continue;
      }
      if (rule.editor_id && !std::regex_search(edid, *rule.editor_id)) continue;

      if (!rule.has.empty() || !rule.lacks.empty()) {
        const auto list = keyword_list(signature);
        if (!list) continue;
        const auto values = schema::record_formlink_list_values(*winner.plugin, key, *list).value_or(std::vector<FormKey>{});
        const auto holds = [&](const FormKey& wanted_key) {
          return std::find(values.begin(), values.end(), wanted_key) != values.end();
        };
        if (!std::all_of(rule.has.begin(), rule.has.end(), holds)) continue;
        if (std::any_of(rule.lacks.begin(), rule.lacks.end(), holds)) continue;
      }

      bool conditions_hold = true;
      for (const auto& condition : rule.conditions) {
        if (condition.scalar.desc.record != signature) {
          conditions_hold = false;
          break;
        }
        const auto actual = record_scalar_text(*winner.plugin, record, condition.scalar.desc, condition.scalar.index);
        if (!actual || !compare_values(*actual, condition.op, condition.value)) {
          conditions_hold = false;
          break;
        }
      }
      if (!conditions_hold) continue;
      matched = true;

      for (const auto& action : rule.actions) {
        PatchChange change;
        change.source = winner.plugin;
        change.key = key;
        change.signature = signature;
        change.editor_id = edid;
        change.rule = rule.rule->name;
        change.plugin = winner_plugin;
        change.kind = action.action->kind;

        switch (action.action->kind) {
          case PatchActionKind::multiply:
          case PatchActionKind::set: {
            const auto& scalar = *action.scalar;
            if (scalar.desc.record != signature) continue;
            const auto state_key = std::string(scalar.desc.path) + "#" + std::to_string(scalar.index);
            std::optional<std::string> old_text;
            if (const auto pending = state.values.find(state_key); pending != state.values.end()) {
              old_text = pending->second;
            } else {
              old_text = record_scalar_text(*winner.plugin, record, scalar.desc, scalar.index);
            }
            if (!old_text) {
              skip(rule, action.action->field + " is not present on this record");
              continue;
            }
            const auto old_number = parse_number(*old_text);
            if (!old_number) {
              skip(rule, action.action->field + " is not numeric here: " + *old_text);
              continue;
            }
            const bool integer = scalar.desc.scalar.storage != schema::ScalarStorage::f32;
            double next = action.action->kind == PatchActionKind::multiply ? *old_number * action.number : action.number;
            if (integer) next = std::round(next);
            if (bounded(scalar.desc.scalar)) next = std::clamp(next, scalar.desc.scalar.minimum, scalar.desc.scalar.maximum);
            if (same_number(*old_number, next, integer)) {
              ++plan.unchanged;
              continue;
            }
            change.field = action.action->field;
            change.scalar = scalar.desc;
            change.index = scalar.index;
            change.old_value = *old_text;
            change.new_value = format_number(next, integer);
            state.values[state_key] = change.new_value;
            break;
          }
          case PatchActionKind::add_keyword:
          case PatchActionKind::remove_keyword: {
            const auto list = keyword_list(signature);
            if (!list) continue;
            const auto existing = schema::record_formlink_list_values(*winner.plugin, key, *list);
            const auto& values = existing ? *existing : std::vector<FormKey>{};
            const bool present =
                (std::find(values.begin(), values.end(), action.target) != values.end() || state.added.contains(action.target)) &&
                !state.removed.contains(action.target);
            const bool adding = action.action->kind == PatchActionKind::add_keyword;
            if (present == adding) {
              ++plan.unchanged;
              continue;
            }
            if (adding && !existing && !list->can_insert) {
              skip(rule, "record has no Keywords list and one cannot be inserted");
              continue;
            }
            change.field = "Keywords";
            change.list = list;
            change.target = action.target;
            change.old_value = adding ? "(not present) " + action.action->value : action.action->value;
            change.new_value = adding ? "+ " + action.action->value : "(removed)";
            if (adding) {
              state.added.insert(action.target);
              state.removed.erase(action.target);
            } else {
              state.removed.insert(action.target);
              state.added.erase(action.target);
            }
            break;
          }
          case PatchActionKind::add_leveled_entry: {
            std::vector<forms::LeveledListEntry> entries;
            try {
              entries = forms::decode_leveled_list(*winner.plugin, key).entries;
            } catch (const std::exception& error) {
              skip(rule, std::string("leveled list is not readable: ") + error.what());
              continue;
            }
            const auto duplicate = [&](const forms::LeveledListEntry& entry) {
              return entry.item == action.target && entry.level == action.action->level;
            };
            const bool pending = std::any_of(state.leveled.begin(), state.leveled.end(), [&](const auto& added) {
              return added.first == action.target && added.second == action.action->level;
            });
            if (pending || std::any_of(entries.begin(), entries.end(), duplicate)) {
              ++plan.unchanged;
              continue;
            }
            change.field = "Entries";
            change.target = action.target;
            change.level = action.action->level;
            change.count = action.action->count;
            change.old_value = std::to_string(entries.size() + state.leveled.size()) + " entries";
            change.new_value = "+ " + action.action->value + " (level " + std::to_string(change.level) + ", count " +
                               std::to_string(change.count) + ")";
            state.leveled.emplace_back(action.target, action.action->level);
            break;
          }
          case PatchActionKind::rename: {
            const bool name_target = action.action->target == "name";
            const auto base_edid = state.editor_id ? *state.editor_id : edid;
            std::optional<std::string> base_name = state.name ? state.name : current_name(*winner.plugin, record, host);
            const bool wants_name = name_target || action.action->pattern.find("{name}") != std::string::npos;
            if (wants_name && !base_name) {
              skip(rule, "record has no readable name");
              continue;
            }
            const std::string name_text = base_name.value_or("");
            const std::string& current = name_target ? name_text : base_edid;
            std::string next;
            if (action.find) {
              next = std::regex_replace(current, *action.find,
                                        expand_pattern(action.action->pattern, base_edid, name_text, true));
            } else {
              next = expand_pattern(action.action->pattern, base_edid, name_text, false);
            }
            if (!valid_rename(next, name_target)) {
              skip(rule, std::string("the new ") + (name_target ? "name" : "EditorID") + " would be empty or invalid");
              continue;
            }
            if (next == current) {
              ++plan.unchanged;
              continue;
            }
            change.field = name_target ? "Name" : "EditorID";
            change.rename_name = name_target;
            change.old_value = current;
            change.new_value = next;
            (name_target ? state.name : state.editor_id) = next;
            break;
          }
        }
        plan.changes.push_back(std::move(change));
      }
    }
    if (matched) ++plan.records_matched;
  }
  return plan;
}

PatchApplyResult apply_patch_plan(const Plugin& base, const PatchPlan& plan, const PatchRuleHost& host) {
  PatchApplyResult result;
  if (!host.ensure_master) {
    result.failed = plan.changes.size();
    result.errors.emplace_back("patch rule host is missing ensure_master");
    return result;
  }
  Plugin target = base;
  std::set<FormKey> copied;
  const auto fail_change = [&](const PatchChange& change, const std::string& message) {
    ++result.failed;
    if (result.errors.size() >= k_batch_max_errors) return;
    result.errors.push_back((change.editor_id.empty() ? change.key.to_string() : change.editor_id) + " [" +
                            change.key.to_string() + "] " + change.rule + ": " + message);
  };

  for (const auto& change : plan.changes) {
    try {
      if (change.source == nullptr) {
        fail_change(change, "the plan has no source record");
        continue;
      }
      if (!copied.contains(change.key)) {
        const auto copy = copy_record_as_override(target, *change.source, change.key, false);
        if (copy == RecordCopyStatus::source_missing || copy == RecordCopyStatus::source_containment_unsupported) {
          fail_change(change, "record cannot be copied into the patch");
          continue;
        }
        copied.insert(change.key);
        ++result.records;
        if (copy == RecordCopyStatus::inserted || copy == RecordCopyStatus::replaced) {
          ++result.inserted;
          result.changed = true;
        }
      }

      switch (change.kind) {
        case PatchActionKind::multiply:
        case PatchActionKind::set: {
          const auto status = set_record_scalar(target, change.key, *change.scalar, change.index, change.new_value, true);
          if (status == ScalarMutationStatus::record_missing || status == ScalarMutationStatus::subrecord_missing ||
              status == ScalarMutationStatus::next_alias_id_too_low) {
            fail_change(change, change.field + " cannot be written on this record");
            continue;
          }
          if (status == ScalarMutationStatus::updated) result.changed = true;
          break;
        }
        case PatchActionKind::add_keyword: {
          const auto held = schema::record_formlink_list_values(target, change.key, *change.list);
          if (held && std::find(held->begin(), held->end(), change.target) != held->end()) break;
          const auto size = schema::record_formlink_list_size(target, change.key, *change.list);
          host.ensure_master(target, change.target.owner());
          const auto status =
              schema::insert_record_formlink_list_element(target, change.key, *change.list, size.value_or(0), change.target);
          if (status != schema::FormLinkListMutationStatus::updated) {
            fail_change(change, "the keyword could not be added");
            continue;
          }
          result.changed = true;
          break;
        }
        case PatchActionKind::remove_keyword: {
          if (schema::remove_record_formlink_list_elements_matching(target, change.key, *change.list, change.target) != 0) {
            result.changed = true;
          }
          break;
        }
        case PatchActionKind::add_leveled_entry: {
          const auto current = forms::decode_leveled_list(target, change.key).entries;
          const bool held = std::any_of(current.begin(), current.end(), [&](const forms::LeveledListEntry& entry) {
            return entry.item == change.target && entry.level == change.level;
          });
          if (held) break;
          const auto size = current.size();
          host.ensure_master(target, change.target.owner());
          forms::LeveledListEntry entry;
          entry.level = change.level;
          entry.item = change.target;
          entry.count = change.count;
          if (!forms::insert_leveled_list_entry(target, change.key, size, entry)) {
            fail_change(change, "the leveled list entry could not be added");
            continue;
          }
          result.changed = true;
          break;
        }
        case PatchActionKind::rename: {
          if (change.rename_name) {
            const auto stored = text::utf8_to_record_text(change.new_value);
            if (!stored) {
              fail_change(change, "the name cannot be stored");
              continue;
            }
            schema::LocalizedString name;
            name.text = *stored;
            const auto status = set_record_full_name(target, change.key, name, CarriedStringId::replace);
            if (status == RecordNameStatus::updated) {
              result.changed = true;
            } else if (status != RecordNameStatus::unchanged) {
              fail_change(change, "the name cannot be written on this record");
              continue;
            }
          } else if (set_record_editor_id(target, change.key, change.new_value)) {
            result.changed = true;
          } else {
            fail_change(change, "the EditorID cannot be written on this record");
            continue;
          }
          break;
        }
      }
      ++result.applied;
    } catch (const std::exception& error) {
      fail_change(change, error.what());
    }
  }
  if (result.failed == 0 && result.changed) result.plugin = std::move(target);
  return result;
}

}  // namespace fo4
