#include "fo4/audio/dialogue_export.hpp"

#include "fo4/audio/voice_library.hpp"
#include "fo4/audio/voice_path.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/forms/dialogue.hpp"
#include "fo4/plugin/info_responses.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/schema/ctda.hpp"
#include "fo4/text/encoding.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <map>
#include <variant>

namespace fo4::forms {

namespace {

constexpr auto k_edid = Signature::from_string("EDID");
constexpr auto k_anam = Signature::from_string("ANAM");
constexpr auto k_vtck = Signature::from_string("VTCK");
constexpr auto k_rnam = Signature::from_string("RNAM");
constexpr auto k_nam1 = Signature::from_string("NAM1");
constexpr auto k_nam2 = Signature::from_string("NAM2");
constexpr auto k_qust = Signature::from_string("QUST");
constexpr auto k_info = Signature::from_string("INFO");

constexpr std::uint16_t k_func_get_is_id = 72;
constexpr std::uint16_t k_func_get_is_voice_type = 426;

constexpr std::array<std::string_view, k_dialogue_export_columns> k_header{
    "LINE ID",    "SPEAKER",        "NPCID",         "GetIsID",   "RACE",        "VOICE TYPE",
    "QUEST",      "BRANCH",         "CATEGORY",      "TYPE",      "SUBTYPE",     "TOPIC",
    "TOPICINFO",  "RESPONSE INDEX", "FILENAME",      "FULL PATH", "FILE FOUND",  "MODIFIED SINCE FILE CREATION",
    "TOPIC TEXT", "PROMPT",         "RESPONSE TEXT", "EMOTION",   "POSTPROCESS", "SCRIPT NOTES"};

constexpr std::array<std::string_view, 8> k_category_names{"Player", "Command",   "Scene",   "Combat",
                                                           "Favor",  "Detection", "Service", "Miscellaneous"};

std::string hex8(std::uint32_t value) {
  char buffer[16];
  std::snprintf(buffer, sizeof(buffer), "%08X", value);
  return buffer;
}

std::string record_text(const Plugin& plugin, const Subrecord* subrecord) {
  if (subrecord == nullptr)
    return {};
  if (plugin.header.tes4_flags.is_localized() && subrecord->data.size() == 4) {
    std::uint32_t id = 0;
    std::memcpy(&id, subrecord->data.data(), sizeof(id));
    return "string table #" + std::to_string(id);
  }
  return text::windows1252_to_utf8(zstring_lossy(subrecord->data));
}

std::string editor_id_text(const Record& record) {
  const auto* edid = find_subrecord(record, k_edid);
  return edid == nullptr ? std::string{} : text::windows1252_to_utf8(zstring_lossy(edid->data));
}

const env::RecordRef* resolve_ref(const env::Environment& environment, const Plugin& plugin, std::uint32_t raw) {
  if (raw == 0 || raw == 0xFFFFFFFFu)
    return nullptr;
  try {
    return environment.winner(resolve_plugin_link(RawFormId{raw}, plugin_form_id_context(plugin)));
  } catch (const std::exception&) {
    return nullptr;
  }
}

std::string link_editor_id(const env::Environment& environment, const Plugin& plugin, std::uint32_t raw) {
  const auto* ref = resolve_ref(environment, plugin, raw);
  return ref == nullptr ? std::string{} : editor_id_text(*ref->record);
}

std::uint32_t first_u32(const Record& record, Signature signature) {
  const auto* subrecord = find_subrecord(record, signature);
  std::uint32_t value = 0;
  if (subrecord != nullptr && subrecord->data.size() >= sizeof(value)) {
    std::memcpy(&value, subrecord->data.data(), sizeof(value));
  }
  return value;
}

struct SpeakerInfo {
  std::string speaker;
  std::string get_is_id;
  std::string race;
  std::string voice_type;
};

SpeakerInfo resolve_speaker(const env::Environment& environment, const Plugin& plugin, const Record& info) {
  SpeakerInfo out;
  const auto npc_raw = first_u32(info, k_anam);
  if (const auto* npc = resolve_ref(environment, plugin, npc_raw)) {
    out.speaker = editor_id_text(*npc->record);
    const auto& owner = environment.plugin(npc->plugin);
    out.race = link_editor_id(environment, owner, first_u32(*npc->record, k_rnam));
    out.voice_type = link_editor_id(environment, owner, first_u32(*npc->record, k_vtck));
  }
  std::vector<CtdaCondition> conditions;
  try {
    conditions = read_ctda_conditions(info);
  } catch (const std::exception&) {
    return out;
  }
  for (const auto& condition : conditions) {
    if (condition.function == k_func_get_is_id && out.speaker.empty()) {
      out.speaker = link_editor_id(environment, plugin, static_cast<std::uint32_t>(condition.param1));
      out.get_is_id = "GetIsID == " + std::to_string(static_cast<long long>(condition.comparison_float()));
    } else if (condition.function == k_func_get_is_voice_type && out.voice_type.empty()) {
      out.voice_type = link_editor_id(environment, plugin, static_cast<std::uint32_t>(condition.param1));
    }
  }
  return out;
}

bool exists(const DialogueExportOptions& options, const std::string& path) {
  return options.file_exists && !path.empty() && options.file_exists(path);
}

void fill_voice(DialogueExportRow& row, const std::string& plugin_file, const std::string& voice_type,
                std::uint32_t local, const DialogueExportOptions& options) {
  row.filename = hex8(local) + "_" + std::to_string(row.response_number);
  if (voice_type.empty()) {
    row.file_found = "Voice type unknown";
    return;
  }
  try {
    row.fuz_path =
        audio::format_voice_path(plugin_file, voice_type, local, row.response_number, options.language, {}, "fuz");
    const auto stem = row.fuz_path.substr(0, row.fuz_path.size() - 3);
    row.wav_path = stem + "wav";
    row.lip_path = stem + "lip";
  } catch (const std::invalid_argument&) {
    row.fuz_path.clear();
    row.wav_path.clear();
    row.lip_path.clear();
    row.file_found = "Voice path invalid";
    return;
  }
  row.fuz_found = exists(options, row.fuz_path);
  row.wav_found = exists(options, row.wav_path);
  row.lip_found = exists(options, row.lip_path);
  row.full_path = "Data\\" + row.fuz_path;
  row.file_found = (row.fuz_found || row.wav_found) ? "File Found" : "File Not Found";
}

void collect_topic(const env::Environment& environment, const Plugin& plugin, const Record& quest,
                   const DialogueTopicRead& topic, const DialogueExportOptions& options,
                   std::vector<DialogueExportRow>& out) {
  const auto context = plugin_form_id_context(plugin);
  const auto plugin_file = std::string(plugin.key.filename());
  const auto quest_name = editor_id_text(quest);
  const auto topic_name = editor_id_text(*topic.record);
  const auto branch = link_editor_id(environment, plugin, topic.branch);
  const auto topic_text = record_text(plugin, topic.name);
  const auto type = topic.category < k_category_names.size() ? std::string(k_category_names[topic.category])
                                                             : std::to_string(topic.category);
  std::string subtype = topic.subtype_name != nullptr ? zstring_lossy(topic.subtype_name->data) : std::string{};
  if (subtype.empty())
    subtype = std::to_string(topic.subtype);
  for (const auto& info_read : topic.infos) {
    const auto& info = *info_read.record;
    const auto speaker = resolve_speaker(environment, plugin, info);
    const auto prompt = record_text(plugin, find_subrecord(info, k_rnam));
    const auto raw = encode_plugin_form_id(info.form_key, context).value();
    for (const auto& response : read_info_responses(info)) {
      if (response.malformed)
        continue;
      DialogueExportRow row;
      row.speaker = speaker.speaker;
      row.npc_id = speaker.speaker;
      row.get_is_id = speaker.get_is_id;
      row.race = speaker.race;
      row.voice_type = speaker.voice_type;
      row.quest = quest_name;
      row.branch = branch;
      row.category = topic.category == 2 ? "Scene" : "Topic";
      row.type = type;
      row.subtype = subtype;
      row.topic = topic_name;
      row.topic_info = "FormID " + hex8(raw);
      row.info = info.form_key;
      row.response_number = response.number;
      row.response_index = std::to_string(response.number);
      row.topic_text = topic_text;
      row.prompt = prompt;
      row.response_text = record_text(plugin, info_response_subrecord(info, response, k_nam1));
      row.script_notes = record_text(plugin, info_response_subrecord(info, response, k_nam2));
      row.emotion = link_editor_id(environment, plugin, response.emotion);
      fill_voice(row, plugin_file, speaker.voice_type, info.form_key.local().value(), options);
      out.push_back(std::move(row));
    }
  }
}

const std::array<const std::string DialogueExportRow::*, k_dialogue_export_columns> k_columns{
    &DialogueExportRow::line_id,    &DialogueExportRow::speaker,        &DialogueExportRow::npc_id,
    &DialogueExportRow::get_is_id,  &DialogueExportRow::race,           &DialogueExportRow::voice_type,
    &DialogueExportRow::quest,      &DialogueExportRow::branch,         &DialogueExportRow::category,
    &DialogueExportRow::type,       &DialogueExportRow::subtype,        &DialogueExportRow::topic,
    &DialogueExportRow::topic_info, &DialogueExportRow::response_index, &DialogueExportRow::filename,
    &DialogueExportRow::full_path,  &DialogueExportRow::file_found,     &DialogueExportRow::modified_since,
    &DialogueExportRow::topic_text, &DialogueExportRow::prompt,         &DialogueExportRow::response_text,
    &DialogueExportRow::emotion,    &DialogueExportRow::postprocess,    &DialogueExportRow::script_notes};

void append_cell(std::string& out, const std::string& cell) {
  if (cell.find_first_of("\t\r\n\"") == std::string::npos) {
    out += cell;
    return;
  }
  out += '"';
  for (const char c : cell) {
    if (c == '"')
      out += '"';
    out += c;
  }
  out += '"';
}

struct ParsedRecord {
  std::size_t line{0};
  std::vector<std::string> cells;
};

std::vector<ParsedRecord> split_records(std::string_view text) {
  std::vector<ParsedRecord> records;
  if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF")
    text.remove_prefix(3);
  ParsedRecord current;
  current.line = 1;
  std::string cell;
  bool quoted = false;
  bool cell_started = false;
  std::size_t line = 1;
  const auto end_cell = [&] {
    current.cells.push_back(std::move(cell));
    cell.clear();
    cell_started = false;
  };
  const auto end_record = [&](std::size_t next_line) {
    end_cell();
    const bool blank = current.cells.size() == 1 && current.cells[0].empty();
    if (!blank)
      records.push_back(std::move(current));
    current = ParsedRecord{};
    current.line = next_line;
  };
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (quoted) {
      if (c == '"' && i + 1 < text.size() && text[i + 1] == '"') {
        cell += '"';
        ++i;
      } else if (c == '"') {
        quoted = false;
      } else {
        if (c == '\n')
          ++line;
        cell += c;
      }
    } else if (c == '"' && !cell_started) {
      quoted = true;
      cell_started = true;
    } else if (c == '\t') {
      end_cell();
    } else if (c == '\r') {
      continue;
    } else if (c == '\n') {
      ++line;
      end_record(line);
    } else {
      cell += c;
      cell_started = true;
    }
  }
  if (cell_started || !current.cells.empty())
    end_record(line);
  return records;
}

std::string upper(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return out;
}

std::string trimmed(std::string text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string::npos)
    return {};
  const auto last = text.find_last_not_of(" \t\r\n");
  return text.substr(first, last - first + 1);
}

template <typename T> std::optional<T> parse_number(std::string_view text, int base) {
  T value{};
  const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value, base);
  if (text.empty() || ec != std::errc{} || end != text.data() + text.size())
    return std::nullopt;
  return value;
}

std::optional<std::uint32_t> parse_info_id(std::string text) {
  text = trimmed(std::move(text));
  if (text.size() >= 6 && upper(text.substr(0, 6)) == "FORMID")
    text = trimmed(text.substr(6));
  if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
    text.erase(0, 2);
  return parse_number<std::uint32_t>(text, 16);
}

Subrecord* response_subrecord(Record& record, const InfoResponse& response, Signature signature) {
  return const_cast<Subrecord*>(info_response_subrecord(record, response, signature));
}

}  // namespace

std::span<const std::string_view> dialogue_export_header() {
  return k_header;
}

std::vector<DialogueExportRow> collect_dialogue_export(const env::Environment& environment, std::size_t plugin_index,
                                                       const std::optional<FormKey>& quest,
                                                       const DialogueExportOptions& options) {
  const auto& plugin = environment.plugin(plugin_index);
  std::vector<DialogueExportRow> rows;
  for (const auto& top : plugin.groups) {
    if (top.header.top_label() != k_qust)
      continue;
    for (const auto& child : top.children) {
      const auto* record = std::get_if<Record>(&child);
      if (record == nullptr || record->header.signature != k_qust)
        continue;
      if (quest.has_value() && record->form_key != *quest)
        continue;
      const auto dialogue = read_quest_dialogue(plugin, *record);
      for (const auto& topic : dialogue.topics)
        collect_topic(environment, plugin, *record, topic, options, rows);
    }
  }
  return rows;
}

std::string voice_line_texts_json(const env::Environment& environment, std::size_t plugin_index) {
  const auto plugin_name = environment.plugins()[plugin_index].key.filename();
  auto texts = nlohmann::json::object();
  for (const auto& row : collect_dialogue_export(environment, plugin_index, std::nullopt, {})) {
    if (row.response_text.empty())
      continue;
    texts[audio::voice_line_key(plugin_name, row.info.local().value(), row.response_number)] = row.response_text;
  }
  return texts.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::string format_dialogue_export(std::span<const DialogueExportRow> rows) {
  std::string out;
  for (std::size_t column = 0; column < k_header.size(); ++column) {
    if (column != 0)
      out += '\t';
    out += k_header[column];
  }
  out += '\n';
  for (const auto& row : rows) {
    for (std::size_t column = 0; column < k_columns.size(); ++column) {
      if (column != 0)
        out += '\t';
      append_cell(out, row.*k_columns[column]);
    }
    out += '\n';
  }
  return out;
}

DialogueImportTable parse_dialogue_export(std::string_view text) {
  DialogueImportTable table;
  const auto records = split_records(text);
  if (records.empty()) {
    table.errors.push_back("the file is empty");
    return table;
  }
  const auto find_column = [&](std::string_view name) -> std::optional<std::size_t> {
    const auto wanted = upper(name);
    for (std::size_t i = 0; i < records[0].cells.size(); ++i) {
      if (upper(trimmed(records[0].cells[i])) == wanted)
        return i;
    }
    return std::nullopt;
  };
  const auto info_column = find_column("TOPICINFO");
  const auto index_column = find_column("RESPONSE INDEX");
  if (!info_column || !index_column) {
    table.errors.push_back("the header row must contain TOPICINFO and RESPONSE INDEX columns");
    return table;
  }
  const auto text_column = find_column("RESPONSE TEXT");
  const auto notes_column = find_column("SCRIPT NOTES");
  const auto prompt_column = find_column("PROMPT");
  for (std::size_t i = 1; i < records.size(); ++i) {
    const auto& cells = records[i].cells;
    const auto cell = [&](const std::optional<std::size_t>& column) -> std::optional<std::string> {
      if (!column || *column >= cells.size())
        return std::nullopt;
      return cells[*column];
    };
    if (std::max(*info_column, *index_column) >= cells.size()) {
      table.errors.push_back("line " + std::to_string(records[i].line) + ": the row has too few columns");
      continue;
    }
    DialogueImportRow row;
    row.line = records[i].line;
    row.topic_info = cells[*info_column];
    row.response_index = cells[*index_column];
    row.response_text = cell(text_column);
    row.script_notes = cell(notes_column);
    row.prompt = cell(prompt_column);
    table.rows.push_back(std::move(row));
  }
  return table;
}

DialogueImportReport apply_dialogue_import(Plugin& plugin, const DialogueImportTable& table, bool apply) {
  DialogueImportReport report;
  if (plugin.header.tes4_flags.is_localized()) {
    for (const auto& row : table.rows) {
      report.issues.push_back({row.line, "text of a localized plugin lives in string tables; edit it there"});
    }
    return report;
  }
  auto next = plugin;
  assign_record_form_keys(next);
  const auto context = plugin_form_id_context(next);
  struct PromptChoice {
    std::vector<std::byte> original;
    std::vector<std::byte> chosen;
    std::size_t line = 0;
  };
  std::map<const Record*, PromptChoice> prompts;
  for (const auto& row : table.rows) {
    const auto raw = parse_info_id(row.topic_info);
    const auto number = parse_number<std::uint8_t>(trimmed(row.response_index), 10);
    if (!raw || !number) {
      report.issues.push_back({row.line, "TOPICINFO or RESPONSE INDEX is not readable"});
      continue;
    }
    FormKey key;
    try {
      key = resolve_plugin_link(RawFormId{*raw}, context);
    } catch (const std::exception&) {
      report.issues.push_back({row.line, "TOPICINFO " + row.topic_info + " does not resolve in this plugin"});
      continue;
    }
    if (key.owner() != next.key) {
      report.issues.push_back({row.line, "INFO " + row.topic_info + " belongs to another plugin"});
      continue;
    }
    auto location = detail::find_mutable_location(next, key);
    if (!location || location->record().header.signature != k_info) {
      report.issues.push_back({row.line, "INFO " + row.topic_info + " is not in this plugin"});
      continue;
    }
    auto& record = location->record();
    if (record.undecodable) {
      report.issues.push_back({row.line, "INFO " + row.topic_info + " is undecodable and cannot be edited"});
      continue;
    }
    std::optional<InfoResponse> target;
    for (const auto& response : read_info_responses(record)) {
      if (!response.malformed && response.number == *number) {
        target = response;
        break;
      }
    }
    if (!target) {
      report.issues.push_back({row.line, "INFO " + row.topic_info + " has no response " + std::to_string(*number)});
      continue;
    }
    bool refused = false;
    std::vector<std::pair<Subrecord*, std::vector<std::byte>>> pending;
    const auto stage = [&](const std::optional<std::string>& value, Subrecord* subrecord, const char* label) {
      if (!value)
        return;
      const auto stored = text::utf8_to_windows1252(*value);
      if (!stored || value->find('\0') != std::string::npos) {
        report.issues.push_back({row.line, std::string(label) + " has characters Windows-1252 cannot hold"});
        refused = true;
        return;
      }
      if (subrecord == nullptr) {
        if (!stored->empty()) {
          report.issues.push_back({row.line, std::string("the INFO has no ") + label + " field to fill"});
          refused = true;
        }
        return;
      }
      pending.emplace_back(subrecord, encode_zstring(*stored));
    };
    stage(row.response_text, response_subrecord(record, *target, k_nam1), "RESPONSE TEXT");
    stage(row.script_notes, response_subrecord(record, *target, k_nam2), "SCRIPT NOTES");
    auto prompt = row.prompt;
    auto* prompt_field = find_subrecord(record, k_rnam);
    PromptChoice* prompt_choice = nullptr;
    std::vector<std::byte> prompt_data;
    if (prompt && prompt_field != nullptr) {
      auto& choice = prompts.try_emplace(&record, PromptChoice{prompt_field->data, {}, 0}).first->second;
      const auto stored = text::utf8_to_windows1252(*prompt);
      if (stored && prompt->find('\0') == std::string::npos) {
        prompt_data = encode_zstring(*stored);
        if (prompt_data == choice.original) {
          prompt.reset();
        } else if (choice.line != 0 && choice.chosen != prompt_data) {
          report.issues.push_back(
              {row.line, "PROMPT differs from line " + std::to_string(choice.line) + " for the same INFO"});
          continue;
        } else {
          prompt_choice = &choice;
        }
      }
    }
    stage(prompt, prompt_field, "PROMPT");
    if (refused)
      continue;
    if (prompt_choice != nullptr && prompt_choice->line == 0) {
      prompt_choice->chosen = std::move(prompt_data);
      prompt_choice->line = row.line;
    }
    bool changed = false;
    for (auto& [subrecord, data] : pending) {
      if (subrecord->data == data)
        continue;
      subrecord->data = std::move(data);
      changed = true;
    }
    if (changed) {
      detail::mark_record_modified(next, record);
      ++report.applied;
    } else {
      ++report.unchanged;
    }
  }
  if (apply && report.applied != 0) {
    next.original_range.clear();
    next.original_structure_fingerprint = 0;
    plugin = std::move(next);
  }
  return report;
}

}  // namespace fo4::forms
