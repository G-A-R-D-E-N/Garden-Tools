#include "fo4/plugin/innr_merge.hpp"

#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/scalar.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <bit>
#include <cstring>
#include <exception>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace fo4 {
namespace {

constexpr Signature sig_innr = Signature::from_string("INNR");
constexpr Signature sig_edid_ = Signature::from_string("EDID");
constexpr Signature sig_unam_ = Signature::from_string("UNAM");
constexpr Signature sig_vnam_ = Signature::from_string("VNAM");
constexpr Signature sig_wnam_ = Signature::from_string("WNAM");
constexpr Signature sig_ksiz_ = Signature::from_string("KSIZ");
constexpr Signature sig_kwda_ = Signature::from_string("KWDA");
constexpr Signature sig_xnam_ = Signature::from_string("XNAM");
constexpr Signature sig_ynam_ = Signature::from_string("YNAM");

constexpr std::size_t k_xnam_size = 6;

const schema::ScalarFieldDescriptor& text_field() {
  static const auto field = schema::scalar_field_descriptor(sig_innr, "INNR\\NameText");
  if (!field) throw std::runtime_error("INNR\\NameText is not in the schema");
  return *field;
}

std::uint32_t read_u32(const Subrecord& sub, std::size_t offset) {
  std::uint32_t value = 0;
  std::memcpy(&value, sub.data.data() + offset, sizeof(value));
  return value;
}

std::string stored_text(const Subrecord& sub) {
  std::string text;
  for (const auto byte : sub.data) {
    if (byte == std::byte{0}) break;
    text.push_back(static_cast<char>(byte));
  }
  return text;
}

Subrecord make_sub(Signature signature, const void* bytes, std::size_t size) {
  Subrecord sub;
  sub.signature = signature;
  sub.data.resize(size);
  if (size != 0) std::memcpy(sub.data.data(), bytes, size);
  return sub;
}

Subrecord u32_sub(Signature signature, std::uint32_t value) {
  return make_sub(signature, &value, sizeof(value));
}

Subrecord text_sub(Signature signature, const std::string& stored) {
  Subrecord sub;
  sub.signature = signature;
  sub.data.reserve(stored.size() + 1);
  for (const char ch : stored) sub.data.push_back(static_cast<std::byte>(ch));
  sub.data.push_back(std::byte{0});
  return sub;
}

std::string stored_from_utf8(const std::string& utf8) {
  const auto stored = utf8_to_scalar_text(text_field(), utf8);
  if (!stored) throw std::runtime_error("rule text is not " + std::string(scalar_text_rule(text_field())));
  return *stored;
}

using RuleIdentity = std::tuple<std::vector<FormKey>, bool, std::uint32_t, std::uint8_t, std::uint8_t>;

RuleIdentity identity_of(const InnrRule& rule) {
  auto keywords = rule.keywords;
  std::sort(keywords.begin(), keywords.end());
  return {std::move(keywords), rule.has_property,
          rule.has_property ? std::bit_cast<std::uint32_t>(rule.property_value) : 0U,
          rule.has_property ? rule.property_target : std::uint8_t{0},
          rule.has_property ? rule.property_operator : std::uint8_t{0}};
}

bool same_rule(const InnrRule& a, const InnrRule& b) {
  return a.text == b.text && a.keywords == b.keywords && a.has_property == b.has_property &&
         (!a.has_property || (std::bit_cast<std::uint32_t>(a.property_value) ==
                                  std::bit_cast<std::uint32_t>(b.property_value) &&
                              a.property_target == b.property_target &&
                              a.property_operator == b.property_operator)) &&
         a.has_name_index == b.has_name_index && (!a.has_name_index || a.name_index == b.name_index);
}

std::size_t rule_count(const InnrRecord& record) {
  std::size_t total = 0;
  for (const auto& set : record.rulesets) total += set.rules.size();
  return total;
}

void ensure_keyword_masters(Plugin& plugin, const InnrRecord& record, const InnrHost& host) {
  std::set<PluginKey> owners;
  for (const auto& set : record.rulesets) {
    for (const auto& rule : set.rules) {
      for (const auto& keyword : rule.keywords) {
        if (!keyword.owner().empty()) owners.insert(keyword.owner());
      }
    }
  }
  for (const auto& owner : owners) {
    if (owner == plugin.key) continue;
    if (!host.ensure_master) throw std::runtime_error("no master ensure callback was given");
    host.ensure_master(plugin, owner);
    const auto& masters = plugin.header.masters;
    if (std::none_of(masters.begin(), masters.end(), [&](const auto& m) { return m.key == owner; })) {
      throw std::runtime_error("keyword owner " + std::string(owner.filename()) + " is not a master of the patch");
    }
  }
}

bool replace_record_subrecords(Plugin& plugin, const FormKey& key, std::vector<Subrecord> subrecords) {
  bool found = false;
  visit_records(plugin, [&](Record& record) {
    if (found || record.header.signature != sig_innr || record.form_key != key) return;
    record.subrecords = SubrecordList(std::move(subrecords));
    record.raw_compressed.reset();
    record.original_range.clear();
    record.header.data_size = 0;
    record.uncompressed_size = 0;
    found = true;
  });
  if (found) plugin.original_range.clear();
  return found;
}

// Constraint: origin supplies the record header; when origin is the plugin itself the record is only rewritten.
bool write_override(Plugin& plugin, const Plugin& origin, const InnrRecord& merged, const InnrHost& host) {
  ensure_keyword_masters(plugin, merged, host);
  if (&origin != &plugin) {
    const auto status = copy_record_as_override(plugin, origin, merged.key, true);
    if (status == RecordCopyStatus::source_missing ||
        status == RecordCopyStatus::source_containment_unsupported) {
      return false;
    }
  }
  return replace_record_subrecords(plugin, merged.key,
                                   write_innr_subrecords(merged, plugin_form_id_context(plugin)));
}

// Invariant: a failed write leaves work untouched; the reason says why the record was skipped.
bool try_write_override(Plugin& work, const Plugin& origin, const InnrRecord& merged, const InnrHost& host,
                        std::string& reason) {
  try {
    auto trial = work;
    if (!write_override(trial, &origin == &work ? trial : origin, merged, host)) {
      reason = "the record could not be copied into the patch";
      return false;
    }
    work = std::move(trial);
    return true;
  } catch (const std::exception& error) {
    reason = std::string("the record could not be written: ") + error.what();
    return false;
  }
}

nlohmann::json rule_json(const InnrRule& rule) {
  nlohmann::json out = {{"text", rule.text}, {"keywords", nlohmann::json::array()}};
  for (const auto& keyword : rule.keywords) out["keywords"].push_back(keyword.to_string());
  if (rule.has_property) {
    out["property"] = {{"value", rule.property_value},
                       {"target", rule.property_target},
                       {"operator", rule.property_operator}};
  }
  if (rule.has_name_index) out["nameIndex"] = rule.name_index;
  return out;
}

nlohmann::json record_json(const InnrRecord& record) {
  nlohmann::json out = {{"key", record.key.to_string()}, {"editorId", record.editor_id}};
  if (record.has_target) out["target"] = record.target;
  out["rulesets"] = nlohmann::json::array();
  for (const auto& set : record.rulesets) {
    nlohmann::json rules = nlohmann::json::array();
    for (const auto& rule : set.rules) rules.push_back(rule_json(rule));
    nlohmann::json ruleset = nlohmann::json::object();
    ruleset["rules"] = std::move(rules);
    out["rulesets"].push_back(std::move(ruleset));
  }
  return out;
}

std::uint32_t json_uint(const nlohmann::json& value, std::uint32_t maximum, const char* name) {
  if (!value.is_number_integer() || value.get<long long>() < 0 || value.get<long long>() > maximum) {
    throw std::runtime_error(std::string(name) + " must be an integer from 0 to " + std::to_string(maximum));
  }
  return static_cast<std::uint32_t>(value.get<long long>());
}

InnrRule rule_from_json(const nlohmann::json& in) {
  if (!in.is_object()) throw std::runtime_error("a rule must be an object");
  if (!in.contains("text") || !in["text"].is_string()) {
    throw std::runtime_error("a rule needs a text string (string IDs are not importable)");
  }
  InnrRule rule;
  rule.text = in["text"].get<std::string>();
  stored_from_utf8(rule.text);
  if (in.contains("keywords")) {
    if (!in["keywords"].is_array()) throw std::runtime_error("keywords must be an array");
    for (const auto& item : in["keywords"]) {
      if (!item.is_string()) throw std::runtime_error("a keyword must be a FormKey string");
      rule.keywords.push_back(FormKey::parse(item.get<std::string>()));
    }
  }
  rule.has_keyword_size = !rule.keywords.empty();
  if (in.contains("property")) {
    const auto& property = in["property"];
    if (!property.is_object() || !property.contains("value") || !property["value"].is_number() ||
        !property.contains("target") || !property.contains("operator")) {
      throw std::runtime_error("property needs value, target and operator");
    }
    rule.has_property = true;
    rule.property_value = property["value"].get<float>();
    rule.property_target = static_cast<std::uint8_t>(json_uint(property["target"], 255, "property target"));
    rule.property_operator = static_cast<std::uint8_t>(json_uint(property["operator"], 255, "property operator"));
  }
  if (in.contains("nameIndex")) {
    rule.has_name_index = true;
    rule.name_index = static_cast<std::uint16_t>(json_uint(in["nameIndex"], 65535, "nameIndex"));
  }
  return rule;
}

InnrRecord record_from_json(const nlohmann::json& in) {
  if (!in.is_object() || !in.contains("key") || !in["key"].is_string()) {
    throw std::runtime_error("a record needs a key string");
  }
  InnrRecord record;
  record.key = FormKey::parse(in["key"].get<std::string>());
  if (in.contains("editorId")) {
    if (!in["editorId"].is_string()) throw std::runtime_error("editorId must be a string");
    record.editor_id = in["editorId"].get<std::string>();
  }
  if (in.contains("target")) {
    record.has_target = true;
    record.target = json_uint(in["target"], 0xFFFFFFFFU, "target");
  }
  if (!in.contains("rulesets") || !in["rulesets"].is_array()) throw std::runtime_error("a record needs rulesets");
  for (const auto& set : in["rulesets"]) {
    if (!set.is_object() || !set.contains("rules") || !set["rules"].is_array()) {
      throw std::runtime_error("a ruleset needs a rules array");
    }
    InnrRuleset ruleset;
    for (const auto& rule : set["rules"]) ruleset.rules.push_back(rule_from_json(rule));
    record.rulesets.push_back(std::move(ruleset));
  }
  return record;
}

using Versions = std::vector<std::pair<const Plugin*, const Record*>>;

std::map<FormKey, Versions> collect_innr_versions(std::span<const Plugin* const> plugins) {
  std::map<FormKey, Versions> out;
  for (const auto* plugin : plugins) {
    if (plugin == nullptr) continue;
    for (const auto* record : collect_records(*plugin)) {
      if (record->header.signature != sig_innr || record->header.flags.is_deleted()) continue;
      auto& versions = out[record->form_key];
      if (!versions.empty() && versions.back().first == plugin) continue;
      versions.emplace_back(plugin, record);
    }
  }
  return out;
}

bool read_all(const Versions& versions, std::vector<InnrRecord>& out, std::vector<InnrSkip>& skipped) {
  for (const auto& [plugin, record] : versions) {
    auto parsed = read_innr_record(*plugin, *record);
    if (!parsed) {
      skipped.push_back({record->form_key, plugin->key, parsed.error()});
      return false;
    }
    out.push_back(std::move(*parsed));
  }
  return true;
}

const Record* live_innr(const Plugin& plugin, const FormKey& key) {
  const auto* record = find_record(plugin, key);
  if (record == nullptr || record->header.signature != sig_innr || record->header.flags.is_deleted()) return nullptr;
  return record;
}

std::pair<const Plugin*, const Record*> load_order_winner(const Plugin& work, std::span<const Plugin* const> load_order,
                                                          const FormKey& key, const Plugin& owner,
                                                          const Record& owner_record) {
  std::pair<const Plugin*, const Record*> winner{&owner, &owner_record};
  bool work_listed = false;
  for (const auto* candidate : load_order) {
    if (candidate == nullptr) continue;
    const bool is_work = candidate->key == work.key;
    work_listed = work_listed || is_work;
    const auto& plugin = is_work ? work : *candidate;
    if (const auto* record = live_innr(plugin, key)) winner = {&plugin, record};
  }
  if (!work_listed) {
    if (const auto* record = live_innr(work, key)) winner = {&work, record};
  }
  return winner;
}

}  // namespace

std::expected<InnrRecord, std::string> read_innr_record(const Plugin& plugin, const Record& record) {
  if (record.header.signature != sig_innr) return std::unexpected("record is not an INNR");
  if (plugin.header.tes4_flags.is_localized()) {
    return std::unexpected("plugin is localized; its rule text is a string ID that a plain patch cannot hold");
  }
  if (record.undecodable) return std::unexpected("record is undecodable");
  try {
    const auto context = plugin_form_id_context(plugin);
    InnrRecord out;
    out.key = record.form_key;
    std::optional<std::uint32_t> declared_keywords;
    const auto require_rule = [&](const char* name) -> InnrRule& {
      if (out.rulesets.empty() || out.rulesets.back().rules.empty()) {
        throw std::runtime_error(std::string(name) + " appears before WNAM");
      }
      return out.rulesets.back().rules.back();
    };
    const auto settle_keywords = [&] {
      if (declared_keywords && !out.rulesets.empty() && !out.rulesets.back().rules.empty() &&
          *declared_keywords != out.rulesets.back().rules.back().keywords.size()) {
        throw std::runtime_error("KSIZ disagrees with KWDA");
      }
      declared_keywords.reset();
    };
    for (const auto& sub : record.subrecords) {
      if (sub.signature == sig_edid_) {
        out.editor_id = stored_text(sub);
      } else if (sub.signature == sig_unam_) {
        if (sub.data.size() != 4) throw std::runtime_error("UNAM must be 4 bytes");
        out.has_target = true;
        out.target = read_u32(sub, 0);
      } else if (sub.signature == sig_vnam_) {
        if (sub.data.size() != 4) throw std::runtime_error("VNAM must be 4 bytes");
        settle_keywords();
        out.rulesets.emplace_back();
      } else if (sub.signature == sig_wnam_) {
        if (out.rulesets.empty()) throw std::runtime_error("WNAM appears before VNAM");
        settle_keywords();
        InnrRule rule;
        rule.text = scalar_text_to_utf8(text_field(), stored_text(sub));
        out.rulesets.back().rules.push_back(std::move(rule));
      } else if (sub.signature == sig_ksiz_) {
        auto& rule = require_rule("KSIZ");
        if (sub.data.size() != 4) throw std::runtime_error("KSIZ must be 4 bytes");
        rule.has_keyword_size = true;
        declared_keywords = read_u32(sub, 0);
      } else if (sub.signature == sig_kwda_) {
        auto& rule = require_rule("KWDA");
        if (sub.data.size() % 4 != 0) throw std::runtime_error("KWDA must be a multiple of 4 bytes");
        for (std::size_t offset = 0; offset < sub.data.size(); offset += 4) {
          const auto key = resolve_plugin_link(RawFormId{read_u32(sub, offset)}, context);
          if (key.owner().empty()) throw std::runtime_error("a keyword link is null");
          rule.keywords.push_back(key);
        }
      } else if (sub.signature == sig_xnam_) {
        auto& rule = require_rule("XNAM");
        if (sub.data.size() != k_xnam_size) throw std::runtime_error("XNAM must be 6 bytes");
        rule.has_property = true;
        std::memcpy(&rule.property_value, sub.data.data(), sizeof(float));
        rule.property_target = std::to_integer<std::uint8_t>(sub.data[4]);
        rule.property_operator = std::to_integer<std::uint8_t>(sub.data[5]);
      } else if (sub.signature == sig_ynam_) {
        auto& rule = require_rule("YNAM");
        if (sub.data.size() != 2) throw std::runtime_error("YNAM must be 2 bytes");
        rule.has_name_index = true;
        std::uint16_t index = 0;
        std::memcpy(&index, sub.data.data(), sizeof(index));
        rule.name_index = index;
      } else {
        throw std::runtime_error("unsupported subrecord " + sub.signature.to_string());
      }
    }
    settle_keywords();
    return out;
  } catch (const std::exception& error) {
    return std::unexpected(std::string(error.what()));
  }
}

std::vector<Subrecord> write_innr_subrecords(const InnrRecord& record, const PluginFormIdContext& destination) {
  std::vector<Subrecord> out;
  out.push_back(text_sub(sig_edid_, record.editor_id));
  if (record.has_target) out.push_back(u32_sub(sig_unam_, record.target));
  for (const auto& set : record.rulesets) {
    out.push_back(u32_sub(sig_vnam_, static_cast<std::uint32_t>(set.rules.size())));
    for (const auto& rule : set.rules) {
      out.push_back(text_sub(sig_wnam_, stored_from_utf8(rule.text)));
      if (rule.has_keyword_size || !rule.keywords.empty()) {
        out.push_back(u32_sub(sig_ksiz_, static_cast<std::uint32_t>(rule.keywords.size())));
      }
      if (!rule.keywords.empty()) {
        Subrecord kwda;
        kwda.signature = sig_kwda_;
        kwda.data.resize(rule.keywords.size() * 4);
        for (std::size_t i = 0; i < rule.keywords.size(); ++i) {
          const auto raw = encode_plugin_form_id(rule.keywords[i], destination).value();
          std::memcpy(kwda.data.data() + i * 4, &raw, sizeof(raw));
        }
        out.push_back(std::move(kwda));
      }
      if (rule.has_property) {
        std::byte bytes[k_xnam_size];
        std::memcpy(bytes, &rule.property_value, sizeof(float));
        bytes[4] = static_cast<std::byte>(rule.property_target);
        bytes[5] = static_cast<std::byte>(rule.property_operator);
        out.push_back(make_sub(sig_xnam_, bytes, k_xnam_size));
      }
      if (rule.has_name_index) {
        out.push_back(make_sub(sig_ynam_, &rule.name_index, sizeof(rule.name_index)));
      }
    }
  }
  return out;
}

InnrRecord merge_innr_records(std::span<const InnrRecord> versions, InnrMergeCounts* counts) {
  InnrMergeCounts local;
  auto& tally = counts != nullptr ? *counts : local;
  tally = {};
  InnrRecord merged = versions.front();
  for (std::size_t v = 1; v < versions.size(); ++v) {
    const auto& later = versions[v];
    if (!later.editor_id.empty()) merged.editor_id = later.editor_id;
    if (later.has_target) {
      merged.has_target = true;
      merged.target = later.target;
    }
    for (std::size_t s = 0; s < later.rulesets.size(); ++s) {
      if (s >= merged.rulesets.size()) {
        tally.added += later.rulesets[s].rules.size();
        merged.rulesets.push_back(later.rulesets[s]);
        continue;
      }
      auto& rules = merged.rulesets[s].rules;
      std::vector<bool> claimed(rules.size(), false);
      std::optional<std::size_t> anchor;
      for (const auto& rule : later.rulesets[s].rules) {
        const auto wanted = identity_of(rule);
        std::size_t found = rules.size();
        for (std::size_t i = 0; i < rules.size(); ++i) {
          if (!claimed[i] && identity_of(rules[i]) == wanted) {
            found = i;
            break;
          }
        }
        if (found < rules.size()) {
          claimed[found] = true;
          if (!same_rule(rules[found], rule)) {
            rules[found] = rule;
            ++tally.replaced;
          }
          anchor = found;
        } else {
          const auto position = anchor ? *anchor + 1 : rules.size();
          rules.insert(rules.begin() + static_cast<std::ptrdiff_t>(position), rule);
          claimed.insert(claimed.begin() + static_cast<std::ptrdiff_t>(position), true);
          ++tally.added;
          anchor = position;
        }
      }
    }
  }
  return merged;
}

bool same_innr_content(const InnrRecord& a, const InnrRecord& b) {
  if (a.editor_id != b.editor_id || a.has_target != b.has_target || (a.has_target && a.target != b.target) ||
      a.rulesets.size() != b.rulesets.size()) {
    return false;
  }
  for (std::size_t s = 0; s < a.rulesets.size(); ++s) {
    const auto& x = a.rulesets[s].rules;
    const auto& y = b.rulesets[s].rules;
    if (x.size() != y.size()) return false;
    for (std::size_t i = 0; i < x.size(); ++i) {
      if (!same_rule(x[i], y[i])) return false;
    }
  }
  return true;
}

InnrMergeReport merge_innr_into_patch(Plugin& patch, std::span<const Plugin* const> sources, bool apply,
                                      const InnrHost& host) {
  InnrMergeReport report;
  if (sources.size() < 2) {
    report.message = "choose at least two source plugins";
    return report;
  }
  if (patch.header.tes4_flags.is_localized()) {
    report.message = "the patch plugin is localized; INNR rule text is written inline";
    return report;
  }
  try {
    auto work = patch;
    for (const auto& [key, versions] : collect_innr_versions(sources)) {
      if (versions.size() < 2) {
        ++report.single_source;
        continue;
      }
      std::vector<InnrRecord> parsed;
      if (!read_all(versions, parsed, report.skipped)) continue;
      InnrMergeCounts counts;
      auto merged = merge_innr_records(parsed, &counts);
      InnrMergeEntry entry;
      entry.key = key;
      entry.editor_id = merged.editor_id;
      for (const auto& version : versions) entry.contributors.push_back(version.first->key);
      entry.rules_total = rule_count(merged);
      entry.rules_added = counts.added;
      entry.rules_replaced = counts.replaced;
      if (same_innr_content(merged, parsed.back())) {
        entry.winner_complete = true;
        report.entries.push_back(std::move(entry));
        continue;
      }
      entry.replaces_patch_record = find_record(work, key) != nullptr;
      std::string reason;
      if (!try_write_override(work, *versions.back().first, merged, host, reason)) {
        report.skipped.push_back({key, versions.back().first->key, reason});
        continue;
      }
      ++report.written;
      report.entries.push_back(std::move(entry));
    }
    if (apply && report.written != 0) patch = std::move(work);
    report.status = InnrStatus::ok;
  } catch (const std::exception& error) {
    report = {};
    report.status = InnrStatus::failed;
    report.message = error.what();
  }
  return report;
}

InnrExport export_innr_json(std::span<const Plugin* const> plugins) {
  InnrExport out;
  if (plugins.empty()) {
    out.message = "choose at least one plugin";
    return out;
  }
  try {
    nlohmann::json records = nlohmann::json::array();
    for (const auto& [key, versions] : collect_innr_versions(plugins)) {
      std::vector<InnrRecord> parsed;
      if (!read_all(versions, parsed, out.skipped)) continue;
      records.push_back(record_json(merge_innr_records(parsed)));
      ++out.records;
    }
    nlohmann::json document = {{"format", "innr"}, {"version", 1}, {"records", std::move(records)}};
    out.json = document.dump(2);
    out.status = InnrStatus::ok;
  } catch (const std::exception& error) {
    out.status = InnrStatus::failed;
    out.message = error.what();
  }
  return out;
}

InnrImportReport import_innr_json(Plugin& patch, std::span<const Plugin* const> load_order,
                                  std::string_view json_text, bool apply, const InnrHost& host) {
  InnrImportReport report;
  if (patch.header.tes4_flags.is_localized()) {
    report.message = "the patch plugin is localized; INNR rule text is written inline";
    return report;
  }
  nlohmann::json document;
  try {
    document = nlohmann::json::parse(json_text);
  } catch (const std::exception& error) {
    report.message = std::string("the text is not valid JSON: ") + error.what();
    return report;
  }
  if (!document.is_object() || !document.contains("format") || document["format"] != "innr" ||
      !document.contains("version") || document["version"] != 1 || !document.contains("records") ||
      !document["records"].is_array()) {
    report.message = "expected an object with format \"innr\", version 1 and a records array";
    return report;
  }
  try {
    auto work = patch;
    for (const auto& item : document["records"]) {
      InnrRecord record;
      try {
        record = record_from_json(item);
        for (const auto& set : record.rulesets) {
          for (const auto& rule : set.rules) stored_from_utf8(rule.text);
        }
      } catch (const std::exception& error) {
        const auto name = item.is_object() && item.contains("key") && item["key"].is_string()
                              ? item["key"].get<std::string>()
                              : std::string{};
        report.skipped.push_back({{}, {}, (name.empty() ? std::string("record") : name) + ": " + error.what()});
        continue;
      }
      const Plugin* origin = nullptr;
      if (record.key.owner() == work.key) {
        origin = &work;
      } else {
        for (const auto* candidate : load_order) {
          if (candidate != nullptr && candidate->key == record.key.owner()) origin = candidate;
        }
      }
      const auto* existing = origin == nullptr ? nullptr : find_record(*origin, record.key);
      if (existing == nullptr || existing->header.signature != sig_innr) {
        report.skipped.push_back({record.key, {}, "no loaded plugin holds an INNR with this key"});
        continue;
      }
      const auto [winner, winning] = load_order_winner(work, load_order, record.key, *origin, *existing);
      InnrImportEntry entry;
      entry.key = record.key;
      entry.rules_total = rule_count(record);
      const auto current = read_innr_record(*winner, *winning);
      if (current) {
        if (!item.contains("editorId")) record.editor_id = current->editor_id;
        if (!item.contains("target")) {
          record.has_target = current->has_target;
          record.target = current->target;
        }
      }
      if (current && same_innr_content(*current, record)) {
        entry.unchanged = true;
        report.entries.push_back(std::move(entry));
        continue;
      }
      std::string reason;
      if (!try_write_override(work, *origin, record, host, reason)) {
        report.skipped.push_back({record.key, {}, reason});
        continue;
      }
      ++report.written;
      report.entries.push_back(std::move(entry));
    }
    if (apply && report.written != 0) patch = std::move(work);
    report.status = InnrStatus::ok;
  } catch (const std::exception& error) {
    report = {};
    report.status = InnrStatus::failed;
    report.message = error.what();
  }
  return report;
}

}  // namespace fo4
