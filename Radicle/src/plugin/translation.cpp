#include "fo4/localization/translation.hpp"

#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/text/encoding.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace fo4::translation {
namespace {

constexpr std::string_view k_format = "fo4-translation";
constexpr std::uint32_t k_format_version = 1;

std::string utf8_of(std::span<const std::byte> bytes) {
  return text::bytes_to_utf8(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
}

std::vector<std::byte> to_bytes(std::string_view text) {
  std::vector<std::byte> out(text.size());
  if (!text.empty()) std::memcpy(out.data(), text.data(), text.size());
  return out;
}

std::optional<std::span<const std::byte>> inline_payload(const std::vector<std::byte>& data) {
  if (data.empty() || data.back() != std::byte{0}) return std::nullopt;
  if (std::find(data.begin(), data.end() - 1, std::byte{0}) != data.end() - 1) return std::nullopt;
  return std::span<const std::byte>(data.data(), data.size() - 1);
}

struct Candidate {
  std::size_t sub{0};
  std::uint32_t ordinal{0};
};

bool translatable_record(const Record& record) {
  return record.header.signature != sig_tes4 && !record.undecodable && !record.form_key.owner().empty();
}

std::vector<Candidate> candidates(const Record& record) {
  const auto& subs = record.subrecords;
  std::vector<std::size_t> found;
  for (std::size_t index = 0; index < subs.size(); ++index) {
    if (schema::is_localized_field(record.header.signature, subs[index].signature)) found.push_back(index);
  }
  for (const auto& field : schema::scalar_fields(record.header.signature)) {
    if (!field.scalar.localized || field.scalar.storage != schema::ScalarStorage::zstring) continue;
    const auto resolved =
        schema::resolve_field_slots(record, schema::scalar_field_shape(field.scalar), field.scalar.address);
    for (const auto& slot : resolved.slots) {
      if (slot.valid && slot.subrecord < subs.size()) found.push_back(slot.subrecord);
    }
  }
  std::sort(found.begin(), found.end());
  found.erase(std::unique(found.begin(), found.end()), found.end());
  std::vector<Candidate> out;
  out.reserve(found.size());
  for (const auto index : found) {
    std::uint32_t ordinal = 0;
    for (std::size_t before = 0; before < index; ++before) {
      if (subs[before].signature == subs[index].signature) ++ordinal;
    }
    out.push_back(Candidate{index, ordinal});
  }
  return out;
}

std::string editor_id_of(const Record& record) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature != sig_edid) continue;
    const auto text = inline_payload(sub.data);
    return text ? utf8_of(*text) : std::string{};
  }
  return {};
}

struct Prepared {
  RowStatus status{RowStatus::applied};
  std::string bytes;
};

Prepared prepare_text(const TranslationRow& row, std::string_view current, std::string_view language) {
  if (row.target.empty()) return {RowStatus::empty_target, {}};
  if (!row.source.empty() && row.source != current) return {RowStatus::stale, {}};
  auto encoded = localization::encode_string_text(language, row.target);
  if (!encoded) return {RowStatus::not_encodable, {}};
  return {RowStatus::applied, std::move(*encoded)};
}

template <class Key>
struct Planner {
  struct Plan {
    std::size_t row{0};
    std::string bytes;
  };
  std::map<Key, Plan> planned;
  std::set<Key> conflicted;

  void add(const Key& key, std::size_t row, const std::string& bytes, std::vector<RowStatus>& outcomes) {
    if (conflicted.contains(key)) {
      outcomes[row] = RowStatus::conflict;
      return;
    }
    const auto [it, inserted] = planned.try_emplace(key, Plan{row, bytes});
    if (inserted) return;
    if (it->second.bytes == bytes) {
      outcomes[row] = RowStatus::unchanged;
      return;
    }
    outcomes[it->second.row] = RowStatus::conflict;
    outcomes[row] = RowStatus::conflict;
    planned.erase(it);
    conflicted.insert(key);
  }
};

std::string string_member(const nlohmann::json& object, const char* name, bool required) {
  const auto it = object.find(name);
  if (it == object.end() || it->is_null()) {
    if (required) throw std::invalid_argument(std::string("translation row needs a ") + name);
    return {};
  }
  if (!it->is_string()) throw std::invalid_argument(std::string(name) + " must be a string");
  return it->get<std::string>();
}

using OrderedJson = nlohmann::ordered_json;

std::string pointer_token(std::string_view key) {
  std::string out;
  for (const char ch : key) {
    if (ch == '~') out += "~0";
    else if (ch == '/') out += "~1";
    else out += ch;
  }
  return out;
}

bool is_mcm_text_key(std::string_view key) {
  return key == "modName" || key == "displayName" || key == "pageDisplayName" || key == "text" || key == "help" ||
         key == "formatString";
}

void add_mcm_text(const std::string& pointer, const std::string& text, std::vector<McmText>& out) {
  if (text.empty() || text.front() == '$') return;
  out.push_back(McmText{pointer, text});
}

void walk_mcm(const OrderedJson& node, const std::string& pointer, std::string_view role,
              std::vector<McmText>& out) {
  if (node.is_object()) {
    for (auto it = node.begin(); it != node.end(); ++it) {
      const std::string child = pointer + "/" + pointer_token(it.key());
      const auto& value = it.value();
      if (value.is_string()) {
        if (is_mcm_text_key(it.key())) add_mcm_text(child, value.get<std::string>(), out);
        continue;
      }
      std::string_view child_role;
      if (it.key() == "valueOptions") child_role = "valueOptions";
      else if (role == "valueOptions" && (it.key() == "options" || it.key() == "shortNames")) child_role = "options";
      walk_mcm(value, child, child_role, out);
    }
  } else if (node.is_array()) {
    for (std::size_t index = 0; index < node.size(); ++index) {
      const std::string child = pointer + "/" + std::to_string(index);
      if (node[index].is_string()) {
        if (role == "options") add_mcm_text(child, node[index].get<std::string>(), out);
        continue;
      }
      walk_mcm(node[index], child, {}, out);
    }
  }
}

OrderedJson parse_mcm(std::string_view json_text) {
  try {
    return OrderedJson::parse(json_text);
  } catch (const nlohmann::json::exception& error) {
    throw std::invalid_argument(std::string("MCM config is not valid JSON: ") + error.what());
  }
}

void csv_field(std::string& out, std::string_view value) {
  if (value.find_first_of(",\"\r\n") == std::string_view::npos) {
    out += value;
    return;
  }
  out += '"';
  for (const char ch : value) {
    if (ch == '"') out += "\"\"";
    else out += ch;
  }
  out += '"';
}

std::vector<std::vector<std::string>> parse_csv(std::string_view text) {
  std::vector<std::vector<std::string>> rows;
  std::vector<std::string> row;
  std::string field;
  bool in_quotes = false;
  bool started = false;
  const auto end_field = [&] {
    row.push_back(std::move(field));
    field.clear();
    started = false;
  };
  const auto end_row = [&] {
    end_field();
    if (!(row.size() == 1 && row.front().empty())) rows.push_back(std::move(row));
    row.clear();
  };
  std::size_t index = 0;
  if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF") index = 3;
  for (; index < text.size(); ++index) {
    const char ch = text[index];
    if (in_quotes) {
      if (ch != '"') {
        field += ch;
      } else if (index + 1 < text.size() && text[index + 1] == '"') {
        field += '"';
        ++index;
      } else {
        in_quotes = false;
      }
    } else if (ch == '"' && !started) {
      in_quotes = true;
      started = true;
    } else if (ch == ',') {
      end_field();
    } else if (ch == '\r') {
      if (index + 1 < text.size() && text[index + 1] == '\n') ++index;
      end_row();
    } else if (ch == '\n') {
      end_row();
    } else {
      field += ch;
      started = true;
    }
  }
  if (in_quotes) throw std::invalid_argument("translation CSV has an unterminated quoted field");
  if (started || !row.empty()) end_row();
  return rows;
}

}  // namespace

std::string_view text_state_name(TextState state) noexcept {
  switch (state) {
    case TextState::ok: return "ok";
    case TextState::empty: return "empty";
    case TextState::unresolved_id: return "unresolved_id";
    case TextState::raw_payload: return "raw_payload";
    case TextState::unreadable: return "unreadable";
  }
  return "unreadable";
}

std::string_view row_status_name(RowStatus status) noexcept {
  switch (status) {
    case RowStatus::applied: return "applied";
    case RowStatus::unchanged: return "unchanged";
    case RowStatus::stale: return "stale";
    case RowStatus::unknown_key: return "unknown_key";
    case RowStatus::not_translatable: return "not_translatable";
    case RowStatus::empty_target: return "empty_target";
    case RowStatus::not_encodable: return "not_encodable";
    case RowStatus::conflict: return "conflict";
  }
  return "unknown_key";
}

std::string make_key(const FormKey& form_key, Signature record, Signature subrecord, std::uint32_t index) {
  return form_key.to_string() + '|' + record.to_string() + '|' + subrecord.to_string() + '|' +
         std::to_string(index);
}

std::vector<TextEntry> collect_translatable(const Plugin& plugin, const localization::LocalizationTables* tables) {
  const bool localized = plugin.header.tes4_flags.is_localized();
  std::vector<TextEntry> out;
  visit_records(plugin, [&](const Record& record) {
    if (!translatable_record(record)) return;
    for (const auto& candidate : candidates(record)) {
      const auto& sub = record.subrecords[candidate.sub];
      TextEntry entry;
      entry.key = make_key(record.form_key, record.header.signature, sub.signature, candidate.ordinal);
      entry.form_key = record.form_key;
      entry.record = record.header.signature;
      entry.subrecord = sub.signature;
      entry.index = candidate.ordinal;
      entry.editor_id = editor_id_of(record);
      entry.kind = localization::string_table_kind(record.header.signature, sub.signature);
      if (localized) {
        if (sub.data.size() != 4) {
          entry.state = TextState::raw_payload;
        } else {
          std::uint32_t id = 0;
          std::memcpy(&id, sub.data.data(), sizeof(id));
          entry.string_id = id;
          if (id == 0) {
            entry.state = TextState::empty;
          } else {
            const auto* found = tables == nullptr ? nullptr : localization::find_string(localization::table_for(*tables, entry.kind), id);
            if (found == nullptr) {
              entry.state = TextState::unresolved_id;
            } else {
              entry.text = utf8_of(found->text);
              if (entry.text.empty()) entry.state = TextState::empty;
            }
          }
        }
      } else {
        const auto payload = inline_payload(sub.data);
        if (!payload) {
          entry.state = TextState::unreadable;
        } else {
          entry.text = utf8_of(*payload);
          if (entry.text.empty()) entry.state = TextState::empty;
        }
      }
      out.push_back(std::move(entry));
    }
  });
  return out;
}

InlineApplyResult apply_inline(Plugin& plugin, std::span<const TranslationRow> rows, std::string_view language) {
  if (plugin.header.tes4_flags.is_localized()) {
    throw std::invalid_argument("plugin is localized; apply translations to string tables instead");
  }
  struct Slot {
    Record* record{nullptr};
    std::size_t sub{0};
  };
  std::map<std::string, Slot> slots;
  visit_records(plugin, [&](Record& record) {
    const Record& view = record;
    if (!translatable_record(view)) return;
    for (const auto& candidate : candidates(view)) {
      slots.emplace(make_key(view.form_key, view.header.signature, view.subrecords[candidate.sub].signature,
                             candidate.ordinal),
                    Slot{&record, candidate.sub});
    }
  });

  InlineApplyResult result;
  result.outcomes.assign(rows.size(), RowStatus::unknown_key);
  Planner<std::string> planner;
  for (std::size_t index = 0; index < rows.size(); ++index) {
    const auto found = slots.find(rows[index].key);
    if (found == slots.end()) continue;
    const Record& view = *found->second.record;
    const auto current = inline_payload(view.subrecords[found->second.sub].data);
    if (!current) {
      result.outcomes[index] = RowStatus::not_translatable;
      continue;
    }
    auto prepared = prepare_text(rows[index], utf8_of(*current), language);
    if (prepared.status != RowStatus::applied) {
      result.outcomes[index] = prepared.status;
      continue;
    }
    planner.add(rows[index].key, index, prepared.bytes, result.outcomes);
  }

  for (const auto& [key, plan] : planner.planned) {
    const auto& slot = slots.at(key);
    const Record& view = *slot.record;
    const auto current = inline_payload(view.subrecords[slot.sub].data);
    const auto wanted = to_bytes(plan.bytes);
    if (current && std::equal(current->begin(), current->end(), wanted.begin(), wanted.end())) {
      result.outcomes[plan.row] = RowStatus::unchanged;
      continue;
    }
    auto& data = slot.record->subrecords[slot.sub].data;
    data = wanted;
    data.push_back(std::byte{0});
    detail::mark_record_modified(plugin, *slot.record);
    result.outcomes[plan.row] = RowStatus::applied;
    ++result.applied;
  }
  return result;
}

TableApplyResult apply_to_tables(const Plugin& plugin, const localization::LocalizationTables& source,
                                 const localization::LocalizationTables& target,
                                 std::span<const TranslationRow> rows, std::string_view language,
                                 bool fill_untranslated) {
  if (!plugin.header.tes4_flags.is_localized()) {
    throw std::invalid_argument("plugin is not localized; apply translations inline instead");
  }
  TableApplyResult result;
  result.tables = target;
  result.outcomes.assign(rows.size(), RowStatus::unknown_key);

  const auto entries = collect_translatable(plugin, &source);
  std::map<std::string, const TextEntry*> by_key;
  for (const auto& entry : entries) by_key.emplace(entry.key, &entry);

  using Slot = std::pair<int, std::uint32_t>;
  Planner<Slot> planner;
  for (std::size_t index = 0; index < rows.size(); ++index) {
    const auto found = by_key.find(rows[index].key);
    if (found == by_key.end()) continue;
    const auto& entry = *found->second;
    if (entry.state != TextState::ok || !entry.string_id.has_value()) {
      result.outcomes[index] = RowStatus::not_translatable;
      continue;
    }
    auto prepared = prepare_text(rows[index], entry.text, language);
    if (prepared.status != RowStatus::applied) {
      result.outcomes[index] = prepared.status;
      continue;
    }
    planner.add(Slot{static_cast<int>(entry.kind), *entry.string_id}, index, prepared.bytes, result.outcomes);
  }

  std::array<std::unordered_map<std::uint32_t, std::size_t>, 3> positions;
  for (std::size_t kind = 0; kind < 3; ++kind) {
    auto& table = localization::table_for(result.tables, static_cast<localization::StringTableKind>(kind));
    for (std::size_t at = 0; at < table.entries.size(); ++at) positions[kind].emplace(table.entries[at].id, at);
  }

  for (const auto& [slot, plan] : planner.planned) {
    const auto kind = static_cast<std::size_t>(slot.first);
    auto& table = localization::table_for(result.tables, static_cast<localization::StringTableKind>(slot.first));
    const auto wanted = to_bytes(plan.bytes);
    const auto at = positions[kind].find(slot.second);
    if (at == positions[kind].end()) {
      table.entries.push_back(localization::LocalizedStringEntry{slot.second, wanted});
      positions[kind].emplace(slot.second, table.entries.size() - 1);
    } else if (table.entries[at->second].text == wanted) {
      result.outcomes[plan.row] = RowStatus::unchanged;
      continue;
    } else {
      table.entries[at->second].text = wanted;
    }
    result.outcomes[plan.row] = RowStatus::applied;
    result.changed[kind] = true;
    ++result.applied;
  }

  if (fill_untranslated) {
    for (const auto& entry : entries) {
      if (entry.state != TextState::ok || !entry.string_id.has_value()) continue;
      const auto kind = static_cast<std::size_t>(entry.kind);
      if (positions[kind].contains(*entry.string_id)) continue;
      const auto* original = localization::find_string(localization::table_for(source, entry.kind), *entry.string_id);
      if (original == nullptr) continue;
      auto& table = localization::table_for(result.tables, entry.kind);
      table.entries.push_back(localization::LocalizedStringEntry{*entry.string_id, original->text});
      positions[kind].emplace(*entry.string_id, table.entries.size() - 1);
      result.changed[kind] = true;
      ++result.filled;
    }
  }

  for (std::size_t kind = 0; kind < 3; ++kind) {
    if (!result.changed[kind]) continue;
    auto& table = localization::table_for(result.tables, static_cast<localization::StringTableKind>(kind));
    std::sort(table.entries.begin(), table.entries.end(),
              [](const auto& lhs, const auto& rhs) { return lhs.id < rhs.id; });
  }
  return result;
}

Dictionary::Dictionary(std::vector<DictionaryEntry> pairs) {
  std::sort(pairs.begin(), pairs.end(), [](const DictionaryEntry& lhs, const DictionaryEntry& rhs) {
    if (lhs.source != rhs.source) return lhs.source < rhs.source;
    return lhs.target < rhs.target;
  });
  std::vector<DictionaryEntry> merged;
  for (auto& pair : pairs) {
    if (!merged.empty() && merged.back().source == pair.source && merged.back().target == pair.target) {
      merged.back().count += pair.count;
    } else {
      merged.push_back(std::move(pair));
    }
  }
  pairs = std::move(merged);
  std::sort(pairs.begin(), pairs.end(), [](const DictionaryEntry& lhs, const DictionaryEntry& rhs) {
    if (lhs.source != rhs.source) return lhs.source < rhs.source;
    if (lhs.count != rhs.count) return lhs.count > rhs.count;
    return lhs.target < rhs.target;
  });
  for (std::size_t first = 0; first < pairs.size();) {
    std::size_t last = first;
    while (last < pairs.size() && pairs[last].source == pairs[first].source) ++last;
    DictionaryEntry best = pairs[first];
    best.variants = static_cast<std::uint32_t>(last - first);
    entries_.push_back(std::move(best));
    first = last;
  }
  for (std::size_t index = 0; index < entries_.size(); ++index) {
    exact_.emplace(entries_[index].source, index);
    folded_.emplace(text::fold(entries_[index].source), index);
  }
}

const DictionaryEntry* Dictionary::find(std::string_view source) const {
  if (const auto exact = exact_.find(std::string(source)); exact != exact_.end()) return &entries_[exact->second];
  if (const auto folded = folded_.find(text::fold(source)); folded != folded_.end()) return &entries_[folded->second];
  return nullptr;
}

std::vector<DictionaryEntry> dictionary_pairs(std::span<const TextEntry> source, std::span<const TextEntry> target) {
  std::map<std::string, const TextEntry*> by_key;
  for (const auto& entry : target) {
    if (entry.state == TextState::ok) by_key.emplace(entry.key, &entry);
  }
  std::map<std::pair<std::string, std::string>, std::uint32_t> counts;
  for (const auto& entry : source) {
    if (entry.state != TextState::ok) continue;
    const auto found = by_key.find(entry.key);
    if (found == by_key.end() || found->second->text == entry.text) continue;
    ++counts[{entry.text, found->second->text}];
  }
  std::vector<DictionaryEntry> pairs;
  pairs.reserve(counts.size());
  for (const auto& [pair, count] : counts) pairs.push_back(DictionaryEntry{pair.first, pair.second, count, 1});
  return pairs;
}

Dictionary build_dictionary(std::span<const TextEntry> source, std::span<const TextEntry> target) {
  return Dictionary(dictionary_pairs(source, target));
}

std::string document_to_json(const Document& document) {
  nlohmann::json rows = nlohmann::json::array();
  for (const auto& row : document.rows) {
    rows.push_back({{"key", row.key}, {"source", row.source}, {"target", row.target}, {"status", row.status}});
  }
  const nlohmann::json out{{"format", std::string(k_format)},
                           {"version", k_format_version},
                           {"plugin", document.plugin},
                           {"sourceLanguage", document.source_language},
                           {"targetLanguage", document.target_language},
                           {"rows", rows}};
  return out.dump(2, ' ', false, nlohmann::json::error_handler_t::replace);
}

namespace {

nlohmann::json parse_document_json(std::string_view text) {
  try {
    return nlohmann::json::parse(text);
  } catch (const nlohmann::json::exception& error) {
    throw std::invalid_argument(std::string("translation file is not valid JSON: ") + error.what());
  }
}

Document document_from_value(const nlohmann::json& parsed) {
  if (!parsed.is_object()) throw std::invalid_argument("translation file must be a JSON object");
  const auto rows = parsed.find("rows");
  if (rows == parsed.end() || !rows->is_array()) throw std::invalid_argument("translation file needs a rows array");
  if (const auto format = parsed.find("format"); format != parsed.end() &&
      (!format->is_string() || format->get<std::string>() != k_format)) {
    throw std::invalid_argument("translation file format is not fo4-translation");
  }
  Document document;
  document.plugin = string_member(parsed, "plugin", false);
  document.source_language = string_member(parsed, "sourceLanguage", false);
  document.target_language = string_member(parsed, "targetLanguage", false);
  for (const auto& row : *rows) {
    if (!row.is_object()) throw std::invalid_argument("each translation row must be an object");
    TranslationRow out;
    out.key = string_member(row, "key", true);
    out.source = string_member(row, "source", false);
    out.target = string_member(row, "target", false);
    out.status = string_member(row, "status", false);
    document.rows.push_back(std::move(out));
  }
  return document;
}

}  // namespace

Document document_from_json(std::string_view text) { return document_from_value(parse_document_json(text)); }

std::string rows_to_csv(std::span<const TranslationRow> rows) {
  std::string out = "key,source,target,status\r\n";
  for (const auto& row : rows) {
    csv_field(out, row.key);
    out += ',';
    csv_field(out, row.source);
    out += ',';
    csv_field(out, row.target);
    out += ',';
    csv_field(out, row.status);
    out += "\r\n";
  }
  return out;
}

std::vector<TranslationRow> rows_from_csv(std::string_view text) {
  const auto records = parse_csv(text);
  if (records.empty()) throw std::invalid_argument("translation CSV is empty");
  const auto& header = records.front();
  const auto column = [&](std::string_view name) -> std::optional<std::size_t> {
    const auto it = std::find(header.begin(), header.end(), name);
    if (it == header.end()) return std::nullopt;
    return static_cast<std::size_t>(it - header.begin());
  };
  const auto key = column("key");
  const auto target = column("target");
  if (!key || !target) throw std::invalid_argument("translation CSV header needs key and target columns");
  const auto source = column("source");
  const auto status = column("status");
  const auto cell = [](const std::vector<std::string>& record, std::optional<std::size_t> at) {
    return at && *at < record.size() ? record[*at] : std::string{};
  };
  std::vector<TranslationRow> rows;
  for (std::size_t index = 1; index < records.size(); ++index) {
    TranslationRow row;
    row.key = cell(records[index], key);
    if (row.key.empty()) throw std::invalid_argument("translation CSV row " + std::to_string(index + 1) + " has no key");
    row.source = cell(records[index], source);
    row.target = cell(records[index], target);
    row.status = cell(records[index], status);
    rows.push_back(std::move(row));
  }
  return rows;
}

std::vector<TranslationRow> rows_from_text(std::string_view text) {
  std::size_t at = text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF" ? 3 : 0;
  while (at < text.size() && (text[at] == ' ' || text[at] == '\t' || text[at] == '\r' || text[at] == '\n')) ++at;
  if (at >= text.size() || (text[at] != '{' && text[at] != '[')) return rows_from_csv(text);
  auto parsed = parse_document_json(text.substr(at));
  if (parsed.is_array()) parsed = nlohmann::json{{"rows", std::move(parsed)}};
  return document_from_value(parsed).rows;
}

std::vector<McmText> collect_mcm_texts(std::string_view json_text) {
  std::vector<McmText> out;
  walk_mcm(parse_mcm(json_text), {}, {}, out);
  return out;
}

McmApplyResult apply_mcm_translations(std::string_view json_text, std::span<const TranslationRow> rows) {
  auto document = parse_mcm(json_text);
  std::vector<McmText> texts;
  walk_mcm(document, {}, {}, texts);
  std::map<std::string, std::string> current;
  for (auto& text : texts) current.emplace(std::move(text.pointer), std::move(text.text));

  McmApplyResult result;
  result.outcomes.assign(rows.size(), RowStatus::unknown_key);
  Planner<std::string> planner;
  for (std::size_t index = 0; index < rows.size(); ++index) {
    const auto found = current.find(rows[index].key);
    if (found == current.end()) continue;
    auto prepared = prepare_text(rows[index], found->second, {});
    if (prepared.status != RowStatus::applied) {
      result.outcomes[index] = prepared.status;
      continue;
    }
    planner.add(rows[index].key, index, prepared.bytes, result.outcomes);
  }
  for (const auto& [pointer, plan] : planner.planned) {
    if (current.at(pointer) == plan.bytes) {
      result.outcomes[plan.row] = RowStatus::unchanged;
      continue;
    }
    document.at(OrderedJson::json_pointer(pointer)) = plan.bytes;
    result.outcomes[plan.row] = RowStatus::applied;
    ++result.applied;
  }
  result.json = document.dump(2, ' ', false, OrderedJson::error_handler_t::replace);
  return result;
}

}  // namespace fo4::translation
