#include "fo4/patch/list_merge.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/text/encoding.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <unordered_map>
#include <utility>

namespace fo4::patch {
namespace {

constexpr Signature sig_ammo = Signature::from_string("AMMO");
constexpr Signature sig_inrd = Signature::from_string("INRD");
constexpr Signature sig_enit = Signature::from_string("ENIT");

constexpr std::array<std::string_view, 12> k_animation_types{
    "HandToHandMelee", "OneHandSword", "OneHandDagger", "OneHandAxe", "OneHandMace", "TwoHandSword",
    "TwoHandAxe",      "Bow",          "Staff",         "Gun",        "Grenade",     "Mine"};

std::string lower(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

std::uint32_t read_u32(const Subrecord& sub, std::size_t offset) {
  std::uint32_t value = 0;
  if (sub.data.size() >= offset + 4) std::memcpy(&value, sub.data.data() + offset, 4);
  return value;
}

std::uint32_t read_u8(const Subrecord& sub, std::size_t offset) {
  return sub.data.size() > offset ? std::to_integer<std::uint32_t>(sub.data[offset]) : 0u;
}

std::uint32_t read_u16(const Subrecord& sub, std::size_t offset) {
  std::uint16_t value = 0;
  if (sub.data.size() >= offset + 2) std::memcpy(&value, sub.data.data() + offset, 2);
  return value;
}

std::vector<std::string> string_list(const nlohmann::json& object, const char* key,
                                     const std::string& rule) {
  std::vector<std::string> out;
  const auto found = object.find(key);
  if (found == object.end()) return out;
  if (!found->is_array()) throw ItemSorterError("rule " + rule + ": " + key + " must be an array");
  for (const auto& item : *found) {
    if (!item.is_string()) throw ItemSorterError("rule " + rule + ": " + key + " holds a non-string");
    out.push_back(item.get<std::string>());
  }
  return out;
}

std::string icon_of(const SorterRule& rule) {
  if (!rule.icon.empty()) return rule.icon;
  std::string out;
  for (const char c : rule.label) {
    if (std::isalnum(static_cast<unsigned char>(c)) != 0) out.push_back(c);
  }
  return out;
}

bool starts_with_text(std::string_view text, std::string_view prefix) {
  return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
}

bool has_high_bytes(std::string_view text) {
  return std::any_of(text.begin(), text.end(),
                     [](char c) { return static_cast<unsigned char>(c) >= 0x80; });
}

std::optional<std::string> tagged_record_text(std::string_view tag, std::string_view stored) {
  if (!text::is_valid_utf8(tag)) return std::nullopt;
  if (has_high_bytes(stored) && text::is_valid_utf8(stored)) return std::string(tag) + std::string(stored);
  return text::utf8_to_record_text(std::string(tag) + text::bytes_to_utf8(stored));
}

struct Facts {
  std::set<std::string> facts;
  std::vector<std::string> keywords;
  std::string editor_id;
};

bool any_of_set(const std::vector<std::string>& wanted, const std::set<std::string>& facts) {
  return std::any_of(wanted.begin(), wanted.end(),
                     [&](const std::string& name) { return facts.count(name) != 0; });
}

bool rule_matches(const SorterRule& rule, Signature signature, const Facts& facts) {
  if (std::find(rule.types.begin(), rule.types.end(), signature) == rule.types.end()) return false;
  const auto& when = rule.when;
  if (!when.keywords_any.empty() &&
      !std::any_of(when.keywords_any.begin(), when.keywords_any.end(), [&](const std::string& name) {
        return std::find(facts.keywords.begin(), facts.keywords.end(), lower(name)) !=
               facts.keywords.end();
      })) {
    return false;
  }
  if (!when.editor_id_contains_any.empty() &&
      !std::any_of(when.editor_id_contains_any.begin(), when.editor_id_contains_any.end(),
                   [&](const std::string& part) {
                     return facts.editor_id.find(lower(part)) != std::string::npos;
                   })) {
    return false;
  }
  if (!when.facts_all.empty() &&
      !std::all_of(when.facts_all.begin(), when.facts_all.end(),
                   [&](const std::string& name) { return facts.facts.count(name) != 0; })) {
    return false;
  }
  if (!when.facts_any.empty() && !any_of_set(when.facts_any, facts.facts)) return false;
  if (any_of_set(when.facts_none, facts.facts)) return false;
  return true;
}

void add_type_facts(Signature signature, const Record& record, std::set<std::string>& facts) {
  if (signature == sig_alch) {
    if (const auto* enit = find_subrecord(record, sig_enit)) {
      const auto flags = read_u32(*enit, 4);
      if ((flags & (1u << 1)) != 0) facts.insert("flag:food");
      if ((flags & (1u << 16)) != 0) facts.insert("flag:medicine");
      if ((flags & (1u << 17)) != 0) facts.insert("flag:poison");
      if (read_u32(*enit, 8) != 0) facts.insert("has_addiction");
    }
  } else if (signature == sig_ammo) {
    if (const auto* dnam = find_subrecord(record, sig_dnam)) {
      const auto flags = read_u8(*dnam, 4);
      if ((flags & 1u) != 0) facts.insert("flag:ignores_resistance");
      if ((flags & 2u) != 0) facts.insert("flag:non_playable");
    }
  } else if (signature == sig_armo) {
    if (const auto* bod2 = find_subrecord(record, sig_bod2)) {
      const auto slots = read_u32(*bod2, 0);
      for (std::uint32_t bit = 0; bit < 32; ++bit) {
        if ((slots & (1u << bit)) != 0) facts.insert("slot:" + std::to_string(30 + bit));
      }
    }
    if (const auto* fnam = find_subrecord(record, sig_fnam)) {
      if (read_u16(*fnam, 0) > 0) facts.insert("has_rating");
    }
  } else if (signature == sig_book) {
    if (const auto* dnam = find_subrecord(record, sig_dnam)) {
      const auto flags = read_u8(*dnam, 0);
      if ((flags & (1u << 0)) != 0) facts.insert("flag:advance_actor_value");
      if ((flags & (1u << 1)) != 0) facts.insert("flag:cant_be_taken");
      if ((flags & (1u << 2)) != 0) facts.insert("flag:add_spell");
      if ((flags & (1u << 4)) != 0) facts.insert("flag:add_perk");
    }
  } else if (signature == sig_misc) {
    if (const auto* cvpa = find_subrecord(record, sig_cvpa)) {
      if (cvpa->data.size() >= 8) facts.insert("has_components");
    }
  } else if (signature == sig_note) {
    if (const auto* dnam = find_subrecord(record, sig_dnam)) {
      static constexpr std::array<std::string_view, 4> names{"sound", "voice", "program", "terminal"};
      const auto type = read_u8(*dnam, 0);
      if (type < names.size()) facts.insert("note:" + std::string(names[type]));
    }
  } else if (signature == sig_weap) {
    if (const auto* dnam = find_subrecord(record, sig_dnam)) {
      if (dnam->data.size() > 54) {
        const auto flags = read_u32(*dnam, 48);
        if ((flags & (1u << 0)) != 0) facts.insert("flag:player_only");
        if ((flags & (1u << 13)) != 0) facts.insert("flag:bound");
        if ((flags & (1u << 15)) != 0) facts.insert("flag:automatic");
        const auto anim = read_u8(*dnam, 54);
        if (anim < k_animation_types.size()) {
          facts.insert("anim:" + std::string(k_animation_types[anim]));
        }
      }
    }
  }
}

class KeywordNames {
public:
  explicit KeywordNames(const env::Environment& env) : env_(env) {}

  const std::string& of(const FormKey& key) {
    const auto found = cache_.find(key);
    if (found != cache_.end()) return found->second;
    std::string name;
    if (const auto* winner = env_.winner(key); winner != nullptr && winner->record != nullptr) {
      name = lower(editor_id_of(*winner->record).value_or(""));
    }
    return cache_.emplace(key, std::move(name)).first->second;
  }

private:
  const env::Environment& env_;
  std::unordered_map<FormKey, std::string> cache_;
};

Facts collect_facts(const env::Environment& env, const env::RecordRef& ref, KeywordNames& names) {
  Facts out;
  const auto& record = *ref.record;
  out.editor_id = lower(editor_id_of(record).value_or(""));
  if (const auto* kwda = find_subrecord(record, sig_kwda)) {
    for (std::size_t at = 0; at + 4 <= kwda->data.size(); at += 4) {
      std::uint32_t raw = 0;
      std::memcpy(&raw, kwda->data.data() + at, 4);
      const auto key = env.resolve_link(ref, RawFormId{raw});
      if (key.owner().empty()) continue;
      const auto& name = names.of(key);
      if (!name.empty()) out.keywords.push_back(name);
    }
    if (!kwda->data.empty()) out.facts.insert("has_keywords");
  }
  add_type_facts(record.header.signature, record, out.facts);
  return out;
}

struct NameRead {
  SorterRowStatus status{SorterRowStatus::planned};
  std::string reason;
  std::string bytes;
};

NameRead read_name(const Record& record, bool localized_plugin, std::size_t plugin,
                   const LocalizedStringLookup* strings) {
  NameRead out;
  const auto* full = find_subrecord(record, sig_full);
  if (full == nullptr) {
    out.status = SorterRowStatus::no_name;
    return out;
  }
  if (localized_plugin) {
    if (full->data.size() != 4) {
      out.status = SorterRowStatus::undecodable;
      out.reason = "FULL is not a four-byte string ID in a localized plugin";
      return out;
    }
    const auto id = read_u32(*full, 0);
    if (id == 0) {
      out.status = SorterRowStatus::no_name;
      return out;
    }
    const auto text = strings != nullptr
                          ? strings->lookup_field(plugin, record.header.signature, sig_full, id)
                          : std::nullopt;
    if (!text.has_value()) {
      out.status = SorterRowStatus::localized_unresolved;
      out.reason = "FULL string ID not found in the plugin's string tables";
      return out;
    }
    out.bytes = std::string(*text);
  } else {
    out.bytes = zstring_lossy(full->data);
  }
  if (out.bytes.empty()) out.status = SorterRowStatus::no_name;
  return out;
}

std::optional<std::string> inline_localized_text(Record& record, std::size_t plugin,
                                                 const LocalizedStringLookup* strings) {
  const auto signature = record.header.signature;
  for (auto& sub : record.subrecords) {
    if (sub.data.size() != 4 || !schema::is_localized_field(signature, sub.signature)) continue;
    const auto id = read_u32(sub, 0);
    if (id == 0) {
      sub.data = encode_zstring("");
      continue;
    }
    const auto text = strings != nullptr ? strings->lookup_field(plugin, signature, sub.signature, id)
                                         : std::nullopt;
    if (!text.has_value()) return sub.signature.to_string();
    sub.data = encode_zstring(*text);
    sub.extended_size = false;
  }
  return std::nullopt;
}

FormLinkTypeLookup environment_type_lookup(const env::Environment& env) {
  return [&env](const FormKey& key) -> std::optional<Signature> {
    const auto* winner = env.winner(key);
    if (winner == nullptr || winner->record == nullptr) return std::nullopt;
    return winner->record->header.signature;
  };
}

}  // namespace

std::optional<SorterStyle> parse_sorter_style(std::string_view name) noexcept {
  if (name == "bracket") return SorterStyle::bracket;
  if (name == "icon_braces") return SorterStyle::icon_braces;
  if (name == "icon_parens") return SorterStyle::icon_parens;
  return std::nullopt;
}

std::string_view sorter_style_name(SorterStyle style) noexcept {
  switch (style) {
    case SorterStyle::bracket: return "bracket";
    case SorterStyle::icon_braces: return "icon_braces";
    case SorterStyle::icon_parens: return "icon_parens";
  }
  return "bracket";
}

std::string_view sorter_row_status_name(SorterRowStatus status) noexcept {
  switch (status) {
    case SorterRowStatus::planned: return "planned";
    case SorterRowStatus::already_tagged: return "already_tagged";
    case SorterRowStatus::no_name: return "no_name";
    case SorterRowStatus::innr_instance: return "innr_instance";
    case SorterRowStatus::localized_unresolved: return "localized_unresolved";
    case SorterRowStatus::undecodable: return "undecodable";
  }
  return "undecodable";
}

SorterRules parse_sorter_rules(std::string_view json) {
  nlohmann::json document;
  try {
    document = nlohmann::json::parse(json.begin(), json.end());
  } catch (const nlohmann::json::exception& error) {
    throw ItemSorterError(std::string("sorter rules are not valid JSON: ") + error.what());
  }
  if (!document.is_object() || !document.contains("rules") || !document["rules"].is_array()) {
    throw ItemSorterError("sorter rules need a top-level \"rules\" array");
  }

  SorterRules out;
  std::set<std::string> ids;
  try {
    for (const auto& entry : document["rules"]) {
      if (!entry.is_object()) throw ItemSorterError("every sorter rule must be an object");
      SorterRule rule;
      rule.id = entry.value("id", std::string{});
      if (rule.id.empty()) throw ItemSorterError("a sorter rule has no id");
      if (!ids.insert(rule.id).second) throw ItemSorterError("duplicate sorter rule id " + rule.id);
      rule.label = entry.value("label", std::string{});
      if (rule.label.empty()) throw ItemSorterError("rule " + rule.id + " has no label");
      rule.icon = entry.value("icon", std::string{});
      if (!text::utf8_to_record_text(rule.label).has_value() ||
          !text::utf8_to_record_text(rule.icon).has_value()) {
        throw ItemSorterError("rule " + rule.id + ": label or icon cannot be stored as plugin text");
      }
      for (const auto& type : string_list(entry, "types", rule.id)) {
        if (type.size() != 4) throw ItemSorterError("rule " + rule.id + ": bad record type " + type);
        rule.types.push_back(Signature::from_string(type));
      }
      if (rule.types.empty()) throw ItemSorterError("rule " + rule.id + " names no record type");
      if (entry.contains("when")) {
        const auto& when = entry["when"];
        if (!when.is_object()) throw ItemSorterError("rule " + rule.id + ": when must be an object");
        rule.when.keywords_any = string_list(when, "keywords_any", rule.id);
        rule.when.editor_id_contains_any = string_list(when, "editor_id_contains_any", rule.id);
        rule.when.facts_all = string_list(when, "facts_all", rule.id);
        rule.when.facts_any = string_list(when, "facts_any", rule.id);
        rule.when.facts_none = string_list(when, "facts_none", rule.id);
      }
      out.rules.push_back(std::move(rule));
    }
  } catch (const nlohmann::json::exception& error) {
    throw ItemSorterError(std::string("sorter rules have a wrongly typed field: ") + error.what());
  }
  return out;
}

const SorterRules& default_sorter_rules() {
  static const SorterRules rules = parse_sorter_rules(default_sorter_rules_json());
  return rules;
}

std::string format_sorter_tag(const SorterRule& rule, SorterStyle style) {
  switch (style) {
    case SorterStyle::bracket: return "[" + rule.label + "] ";
    case SorterStyle::icon_braces: return "{{{" + icon_of(rule) + "}}} ";
    case SorterStyle::icon_parens: return "(" + icon_of(rule) + ") ";
  }
  return {};
}

std::vector<SorterRow> plan_sorter_rows(const env::Environment& env,
                                        const SorterRules& rules,
                                        const SorterOptions& options) {
  std::vector<Signature> types = options.types;
  if (types.empty()) {
    for (const auto& rule : rules.rules) {
      for (const auto type : rule.types) {
        if (std::find(types.begin(), types.end(), type) == types.end()) types.push_back(type);
      }
    }
  }
  std::set<std::string> scope;
  for (const auto& name : options.plugins) scope.insert(lower(name));
  std::set<std::string> excluded(options.excluded.begin(), options.excluded.end());

  KeywordNames names(env);
  std::vector<SorterRow> rows;
  for (const auto type : types) {
    for (const auto* ref : env.winners_of(type)) {
      if (ref->record == nullptr || ref->record->header.flags.is_deleted()) continue;
      const auto& info = env.plugins()[ref->plugin];
      if (!scope.empty() && scope.count(lower(info.key.filename())) == 0) continue;
      if (excluded.count(ref->record->form_key.to_string()) != 0) continue;

      const auto facts = collect_facts(env, *ref, names);
      const SorterRule* hit = nullptr;
      for (const auto& rule : rules.rules) {
        if (rule_matches(rule, type, facts)) {
          hit = &rule;
          break;
        }
      }
      if (hit == nullptr) continue;

      SorterRow row;
      row.key = ref->record->form_key;
      row.signature = type;
      row.source_plugin = ref->plugin;
      row.editor_id = editor_id_of(*ref->record).value_or("");
      row.rule_id = hit->id;
      row.tag = format_sorter_tag(*hit, options.style);
      if (ref->record->undecodable) {
        row.status = SorterRowStatus::undecodable;
        row.reason = "record cannot be decoded";
        rows.push_back(std::move(row));
        continue;
      }

      const auto name = read_name(*ref->record, info.localized, ref->plugin, options.strings);
      row.status = name.status;
      row.reason = name.reason;
      row.old_name = text::bytes_to_utf8(name.bytes);
      if (name.status == SorterRowStatus::planned) {
        bool tagged = false;
        for (const auto style : {SorterStyle::bracket, SorterStyle::icon_braces, SorterStyle::icon_parens}) {
          tagged = tagged || starts_with_text(row.old_name, format_sorter_tag(*hit, style));
        }
        if (tagged) {
          row.status = SorterRowStatus::already_tagged;
          row.reason = "the name already starts with this rule's tag";
        } else if (find_subrecord(*ref->record, sig_inrd) != nullptr) {
          row.status = SorterRowStatus::innr_instance;
          row.reason = "the item uses instance naming rules, which build its displayed name";
        } else {
          row.new_name = row.tag + row.old_name;
          Record probe = *ref->record;
          if (info.localized) {
            if (const auto missing = inline_localized_text(probe, ref->plugin, options.strings)) {
              row.status = SorterRowStatus::localized_unresolved;
              row.reason = *missing + " string ID not found in the plugin's string tables";
              row.new_name.clear();
            }
          }
        }
      }
      rows.push_back(std::move(row));
    }
  }
  return rows;
}

namespace {

std::vector<const SorterRow*> collect_planned_sorter_rows(
    const env::Environment& env,
    const std::vector<SorterRow>& rows,
    const FormLinkTypeLookup& type_lookup,
    std::map<std::size_t, PluginFormIdContext>& source_contexts,
    std::map<PluginKey, PluginKind>& kinds,
    std::set<PluginKey>& owners) {
  std::vector<const SorterRow*> planned;
  for (const auto& row : rows) {
    if (row.status != SorterRowStatus::planned) continue;
    const auto* ref = env.winner(row.key);
    if (ref == nullptr || ref->record == nullptr) {
      throw ItemSorterError("record " + row.key.to_string() + " is no longer in the load order");
    }
    const auto context = source_contexts.try_emplace(ref->plugin, plugin_form_id_context(env.plugin(ref->plugin)));
    for (const auto& master : env.plugin(ref->plugin).header.masters) kinds.emplace(master.key, master.kind);
    owners.insert(row.key.owner());
    const auto collected = collect_record_form_links(*ref->record, context.first->second, type_lookup);
    for (const auto& link : collected.links) {
      if (!link.key.owner().empty()) owners.insert(link.key.owner());
    }
    planned.push_back(&row);
  }
  return planned;
}

void ensure_sorter_patch_masters(Plugin& patch,
                                 const env::Environment& env,
                                 const std::set<PluginKey>& owners,
                                 const std::map<PluginKey, PluginKind>& kinds,
                                 const FormLinkTypeLookup& type_lookup) {
  std::vector<MasterDescriptor> masters;
  for (const auto& master : patch.header.masters) masters.push_back({master.key, master.kind});
  const auto existing_masters = masters.size();
  for (const auto& owner : owners) {
    if (owner.empty() || owner == patch.key) continue;
    const auto held = std::find_if(masters.begin(), masters.end(),
                                   [&](const MasterDescriptor& master) { return master.key == owner; });
    if (held != masters.end()) continue;
    const auto kind = kinds.find(owner);
    if (kind == kinds.end()) {
      throw ItemSorterError("cannot type the master " + std::string(owner.filename()));
    }
    masters.push_back({owner, kind->second});
  }
  if (masters.size() == existing_masters) return;
  patch = remap_plugin_masters(std::move(patch), std::move(masters), type_lookup);
  std::vector<PluginKey> order;
  for (const auto& info : env.plugins()) order.push_back(info.key);
  for (const auto& master : patch.header.masters) {
    if (std::find(order.begin(), order.end(), master.key) == order.end()) order.push_back(master.key);
  }
  patch = sort_plugin_masters(std::move(patch), order, type_lookup);
}

bool append_sorter_row(Plugin& patch,
                       const env::Environment& env,
                       const SorterRow& row,
                       const std::map<std::size_t, PluginFormIdContext>& source_contexts,
                       const PluginFormIdContext& destination,
                       const FormLinkTypeLookup& type_lookup,
                       const LocalizedStringLookup* strings) {
  if (find_record(patch, row.key) != nullptr) return false;
  const auto* ref = env.winner(row.key);
  Record copy = *ref->record;
  copy.subrecords.own_record_bytes();
  copy.header.form_id = encode_plugin_record_id(row.key, destination);
  remap_record_form_links(copy, source_contexts.at(ref->plugin), destination, type_lookup);
  if (env.plugins()[ref->plugin].localized) {
    if (const auto missing = inline_localized_text(copy, ref->plugin, strings)) {
      throw ItemSorterError("record " + row.key.to_string() + ": " + *missing +
                            " string ID cannot be resolved");
    }
  }
  auto* full = find_subrecord(copy, sig_full);
  if (full == nullptr) {
    throw ItemSorterError("record " + row.key.to_string() + " lost its FULL name");
  }
  const auto tagged = tagged_record_text(row.tag, zstring_lossy(full->data));
  if (!tagged.has_value()) {
    throw ItemSorterError("record " + row.key.to_string() + ": the tagged name cannot be stored as plugin text");
  }
  full->data = encode_zstring(*tagged);
  full->extended_size = false;
  copy.original_range.clear();
  copy.header.data_size = 0;
  copy.uncompressed_size = 0;
  find_or_create_top_group(patch, row.signature)->children.emplace_back(std::move(copy));
  return true;
}

}  // namespace

SorterPatchResult build_sorter_patch(const env::Environment& env,
                                     const std::vector<SorterRow>& rows,
                                     Plugin base,
                                     const LocalizedStringLookup* strings) {
  SorterPatchResult result;
  result.patch = std::move(base);
  const auto type_lookup = environment_type_lookup(env);

  std::map<std::size_t, PluginFormIdContext> source_contexts;
  std::map<PluginKey, PluginKind> kinds;
  for (const auto& info : env.plugins()) kinds.emplace(info.key, info.kind);

  std::set<PluginKey> owners;
  const auto planned = collect_planned_sorter_rows(env, rows, type_lookup, source_contexts, kinds, owners);
  ensure_sorter_patch_masters(result.patch, env, owners, kinds, type_lookup);
  const auto destination = plugin_form_id_context(result.patch);

  for (const auto* row : planned) {
    if (append_sorter_row(result.patch, env, *row, source_contexts, destination, type_lookup, strings)) {
      ++result.written;
    } else {
      ++result.skipped;
    }
  }

  result.patch.original_range.clear();
  result.patch.original_structure_fingerprint = 0;
  repair_hedr_record_count(result.patch);
  return result;
}

}  // namespace fo4::patch


// --- merged from item_sorter_default_rules.cpp ---
namespace fo4::patch {

std::string_view default_sorter_rules_json() {
  static constexpr std::string_view k_rules = R"json({
  "version": 1,
  "rules": [
    {"id": "weap_grenade", "types": ["WEAP"], "when": {"facts_any": ["anim:Grenade"]}, "label": "Grenade"},
    {"id": "weap_mine", "types": ["WEAP"], "when": {"facts_any": ["anim:Mine"]}, "label": "Mine"},
    {"id": "weap_explosive", "types": ["WEAP"], "when": {"keywords_any": ["WeaponTypeExplosive"]}, "label": "Explosive"},
    {"id": "weap_unarmed", "types": ["WEAP"], "when": {"keywords_any": ["WeaponTypeUnarmed"]}, "label": "Unarmed"},
    {"id": "weap_melee", "types": ["WEAP"], "when": {"keywords_any": ["WeaponTypeMelee1H", "WeaponTypeMelee2H"]}, "label": "Melee"},
    {"id": "weap_melee_anim", "types": ["WEAP"], "when": {"facts_any": ["anim:OneHandSword", "anim:OneHandDagger", "anim:OneHandAxe", "anim:OneHandMace", "anim:TwoHandSword", "anim:TwoHandAxe", "anim:HandToHandMelee"]}, "label": "Melee"},
    {"id": "weap_heavy", "types": ["WEAP"], "when": {"keywords_any": ["WeaponTypeHeavyGun"]}, "label": "Heavy"},
    {"id": "weap_energy", "types": ["WEAP"], "when": {"keywords_any": ["WeaponTypeLaser", "WeaponTypePlasma"]}, "label": "Energy"},
    {"id": "weap_rifle", "types": ["WEAP"], "when": {"keywords_any": ["WeaponTypeRifle"]}, "label": "Rifle"},
    {"id": "weap_pistol", "types": ["WEAP"], "when": {"keywords_any": ["WeaponTypePistol"]}, "label": "Pistol"},
    {"id": "weap_gun", "types": ["WEAP"], "when": {"facts_any": ["anim:Gun"]}, "label": "Gun"},
    {"id": "weap_other", "types": ["WEAP"], "when": {}, "label": "Weapon"},

    {"id": "armo_power_armor", "types": ["ARMO"], "when": {"keywords_any": ["ArmorTypePower", "isPowerArmorFrame"]}, "label": "Power Armor", "icon": "PowerArmor"},
    {"id": "armo_hat", "types": ["ARMO"], "when": {"keywords_any": ["ArmorTypeHat"]}, "label": "Hat"},
    {"id": "armo_clothing", "types": ["ARMO"], "when": {"facts_all": ["slot:33"], "facts_none": ["has_rating"]}, "label": "Clothing"},
    {"id": "armo_other", "types": ["ARMO"], "when": {}, "label": "Armor"},

    {"id": "alch_chem", "types": ["ALCH"], "when": {"keywords_any": ["ObjectTypeChem"]}, "label": "Chem"},
    {"id": "alch_alcohol", "types": ["ALCH"], "when": {"keywords_any": ["ObjectTypeAlcohol"]}, "label": "Alcohol"},
    {"id": "alch_soda", "types": ["ALCH"], "when": {"keywords_any": ["ObjectTypeNukaCola"]}, "label": "Soda"},
    {"id": "alch_drink", "types": ["ALCH"], "when": {"keywords_any": ["ObjectTypeDrink", "ObjectTypeWater"]}, "label": "Drink"},
    {"id": "alch_poison", "types": ["ALCH"], "when": {"facts_all": ["flag:poison"]}, "label": "Poison"},
    {"id": "alch_food", "types": ["ALCH"], "when": {"facts_all": ["flag:food"]}, "label": "Food"},
    {"id": "alch_aid", "types": ["ALCH"], "when": {}, "label": "Aid"},

    {"id": "ammo_core", "types": ["AMMO"], "when": {"keywords_any": ["isPowerArmorBattery"]}, "label": "Fusion Core", "icon": "FusionCore"},
    {"id": "ammo_other", "types": ["AMMO"], "when": {}, "label": "Ammo"},

    {"id": "book_magazine", "types": ["BOOK"], "when": {"keywords_any": ["PerkMagKeyword"], "facts_any": ["flag:add_perk"]}, "label": "Magazine"},
    {"id": "book_skill", "types": ["BOOK"], "when": {"facts_all": ["flag:advance_actor_value"]}, "label": "Skill Book", "icon": "SkillBook"},
    {"id": "book_other", "types": ["BOOK"], "when": {}, "label": "Book"},

    {"id": "keym_other", "types": ["KEYM"], "when": {}, "label": "Key"},

    {"id": "misc_bobblehead", "types": ["MISC"], "when": {"keywords_any": ["BobbleheadKeyword"]}, "label": "Bobblehead"},
    {"id": "misc_mod", "types": ["MISC"], "when": {"keywords_any": ["ObjectTypeLooseMod"]}, "label": "Mod"},
    {"id": "misc_junk", "types": ["MISC"], "when": {"facts_all": ["has_components"]}, "label": "Junk"},
    {"id": "misc_other", "types": ["MISC"], "when": {}, "label": "Misc"},

    {"id": "note_holotape", "types": ["NOTE"], "when": {}, "label": "Holotape"}
  ]
}
)json";
  return k_rules;
}

}  // namespace fo4::patch

