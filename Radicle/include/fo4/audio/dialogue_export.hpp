#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/plugin_core/container.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::forms {

inline constexpr std::size_t k_dialogue_export_columns = 24;

struct DialogueExportRow {
  std::string line_id{"FFFFFFFF"};
  std::string speaker;
  std::string npc_id;
  std::string get_is_id;
  std::string race;
  std::string voice_type;
  std::string quest;
  std::string branch;
  std::string category;
  std::string type;
  std::string subtype;
  std::string topic;
  std::string topic_info;
  std::string response_index;
  std::string filename;
  std::string full_path;
  std::string file_found;
  std::string modified_since;
  std::string topic_text;
  std::string prompt;
  std::string response_text;
  std::string emotion;
  std::string postprocess;
  std::string script_notes;

  FormKey info;
  std::uint8_t response_number{0};
  std::string fuz_path;
  std::string wav_path;
  std::string lip_path;
  bool fuz_found{false};
  bool wav_found{false};
  bool lip_found{false};
};

struct DialogueExportOptions {
  // Constraint: called with a Data-relative path using backslashes; an empty function treats every file as missing.
  std::function<bool(std::string_view)> file_exists;
  std::string language;
};

std::span<const std::string_view> dialogue_export_header();

// Invariant: rows are walked quest, topic, info, response in file order; a null quest exports every quest of the plugin.
std::vector<DialogueExportRow> collect_dialogue_export(const env::Environment& environment,
                                                       std::size_t plugin_index,
                                                       const std::optional<FormKey>& quest,
                                                       const DialogueExportOptions& options);

// Invariant: an object mapping audio::voice_line_key to the subtitle of every response of the plugin that has one.
std::string voice_line_texts_json(const env::Environment& environment, std::size_t plugin_index);

// Invariant: a cell holding a tab, line break or double quote is quoted with doubled quotes, so parse_dialogue_export reads it back exactly.
std::string format_dialogue_export(std::span<const DialogueExportRow> rows);

struct DialogueImportRow {
  std::size_t line{0};
  std::string topic_info;
  std::string response_index;
  std::optional<std::string> response_text;
  std::optional<std::string> script_notes;
  std::optional<std::string> prompt;
};

struct DialogueImportTable {
  std::vector<DialogueImportRow> rows;
  std::vector<std::string> errors;
};

// Requires a header row naming TOPICINFO and RESPONSE INDEX; columns are matched by name, case-insensitively, in any order.
DialogueImportTable parse_dialogue_export(std::string_view text);

struct DialogueImportIssue {
  std::size_t line{0};
  std::string message;
};

struct DialogueImportReport {
  std::size_t applied{0};
  std::size_t unchanged{0};
  std::vector<DialogueImportIssue> issues;
};

// Invariant: with apply == false the plugin is never modified; with apply == true it is replaced once, and only if a row changed text.
DialogueImportReport apply_dialogue_import(Plugin& plugin, const DialogueImportTable& table, bool apply);

}  // namespace fo4::forms
