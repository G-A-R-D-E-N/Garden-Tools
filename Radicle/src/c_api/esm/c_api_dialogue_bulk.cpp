#include "../core/c_api_env_internal.hpp"
#include "c_api_forms_internal.hpp"
#include "fo4/audio/dialogue_export.hpp"
#include "fo4/audio/voice_path.hpp"
#include "fo4/c_api_dialogue.h"
#include "fo4/c_api_dialogue_ext.h"
#include "fo4/forms/dialogue.hpp"
#include "fo4/plugin/info_responses.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <system_error>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using namespace radicle_c_forms_detail;
using nlohmann::json;
using fo4::forms::DialogueAuthorStatus;

constexpr std::size_t k_default_max_chars = 160;

std::string dump(const json& value) {
  return value.dump(-1, ' ', false, json::error_handler_t::replace);
}

radicle_status authoring_failure(DialogueAuthorStatus status, const std::string& message) {
  switch (status) {
    case DialogueAuthorStatus::ok:
      return RADICLE_STATUS_OK;
    case DialogueAuthorStatus::quest_missing:
    case DialogueAuthorStatus::branch_missing:
    case DialogueAuthorStatus::topic_missing:
    case DialogueAuthorStatus::info_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, message.c_str());
    case DialogueAuthorStatus::undecodable:
    case DialogueAuthorStatus::structure_invalid:
      return fail(RADICLE_STATUS_PARSE_ERROR, message.c_str());
    case DialogueAuthorStatus::not_local:
    case DialogueAuthorStatus::invalid_argument:
    case DialogueAuthorStatus::localized_unsupported:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, message.c_str());
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown dialogue authoring status");
}

bool optional_form_key(int32_t present, radicle_form_key key, std::optional<fo4::FormKey>& out) {
  if (present == 0) return true;
  out = to_form_key(key);
  return out.has_value();
}

radicle_status read_bulk_lines(const char* lines_json, std::vector<std::string>& lines) {
  const auto parsed = json::parse(lines_json, nullptr, false);
  if (!parsed.is_array() || !std::all_of(parsed.begin(), parsed.end(), [](const json& line) { return line.is_string(); }))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "lines_json must be a JSON array of UTF-8 strings");
  lines = parsed.get<std::vector<std::string>>();
  return RADICLE_STATUS_OK;
}

radicle_status read_topic_spec(const radicle_dialogue_topic_spec& spec, fo4::forms::DialogueTopicSpec& topic) {
  if (!texts_representable({spec.editor_id, spec.name})) return bad_text();
  if (spec.subtype_name != nullptr) {
    auto subtype_name = fo4::text::utf8_to_windows1252(spec.subtype_name);
    if (!subtype_name) return bad_text();
    topic.subtype_name = std::move(*subtype_name);
  }
  topic.editor_id = spec.editor_id == nullptr ? std::string{} : std::string(spec.editor_id);
  topic.name = spec.name == nullptr ? std::string{} : std::string(spec.name);
  topic.priority = spec.priority;
  topic.topic_flags = spec.topic_flags;
  topic.category = spec.category;
  topic.subtype = spec.subtype;
  if (!optional_form_key(spec.has_branch, spec.branch, topic.branch) ||
      !optional_form_key(spec.has_keyword, spec.keyword, topic.keyword)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "topic branch or keyword is not a valid form key");
  }
  return RADICLE_STATUS_OK;
}

std::string bulk_receipt(const fo4::forms::DialogueBulkResult& result) {
  json infos = json::array();
  for (std::size_t index = 0; index < result.infos.size(); ++index) {
    infos.push_back({{"formKey", result.infos[index].to_string()}, {"responses", result.responses[index]}});
  }
  return dump({{"formKey", result.topic.to_string()}, {"infos", std::move(infos)}});
}

json export_lines(const std::vector<fo4::forms::DialogueExportRow>& rows) {
  json lines = json::array();
  for (const auto& row : rows) {
    lines.push_back({{"infoFormKey", row.info.to_string()},
                     {"response", row.response_number},
                     {"topic", row.topic},
                     {"speaker", row.speaker},
                     {"voiceType", row.voice_type},
                     {"text", row.response_text},
                     {"fuzPath", row.fuz_path},
                     {"wavPath", row.wav_path},
                     {"fuzFound", row.fuz_found},
                     {"wavFound", row.wav_found},
                     {"lipFound", row.lip_found},
                     {"lipPath", row.lip_path},
                     {"filename", row.filename}});
  }
  return lines;
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_create_dialogue_topic_bulk(radicle_plugin* plugin,
                                                         radicle_form_key quest,
                                                         const radicle_dialogue_topic_spec* spec,
                                                         const char* lines_json,
                                                         size_t max_chars,
                                                         uint8_t** out_bytes,
                                                         size_t* out_size) {
  clear_error();
  zero_outs(out_bytes, out_size);
  if (!all_present(plugin, spec, lines_json, out_bytes, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, spec, lines_json, out_bytes and out_size are required");
  }
  return guarded("unknown exception while creating a bulk dialogue topic", [&]() -> radicle_status {
    const auto quest_key = to_form_key(quest);
    if (!quest_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "quest is not a valid form key");
    fo4::forms::DialogueBulkSpec bulk;
    bulk.max_chars = max_chars == 0 ? k_default_max_chars : max_chars;
    if (const auto status = read_bulk_lines(lines_json, bulk.lines); status != RADICLE_STATUS_OK) return status;
    if (const auto status = read_topic_spec(*spec, bulk.topic); status != RADICLE_STATUS_OK) return status;
    fo4::Plugin staged = plugin->value;
    const auto result = fo4::forms::stage_dialogue_topic_bulk(staged, *quest_key, bulk);
    if (result.status != DialogueAuthorStatus::ok) return authoring_failure(result.status, result.message);
    const auto status = copy_out_bytes(bulk_receipt(result), out_bytes, out_size);
    if (status == RADICLE_STATUS_OK) plugin->value = std::move(staged);
    return status;
  });
}

radicle_status radicle_env_export_dialogue(const radicle_env* env,
                                           size_t plugin_index,
                                           const radicle_form_key* quest,
                                           const radicle_assets* assets,
                                           const char* language,
                                           uint8_t** out_bytes,
                                           size_t* out_size) {
  clear_error();
  zero_outs(out_bytes, out_size);
  if (!all_present(env, out_bytes, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_bytes and out_size are required");
  }
  if (plugin_index >= env->value.plugins().size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin_index is out of range");
  }
  return guarded("unknown exception while exporting dialogue", [&]() -> radicle_status {
    std::optional<fo4::FormKey> quest_key;
    if (quest != nullptr) {
      quest_key = to_form_key(*quest);
      if (!quest_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "quest is not a valid form key");
    }
    const auto folder = env->value.plugins()[plugin_index].path.parent_path();
    fo4::forms::DialogueExportOptions options;
    options.language = language == nullptr ? std::string{} : std::string(language);
    options.file_exists = [assets, folder](std::string_view path) {
      if (assets != nullptr && assets->value.locate(path).has_value()) return true;
      std::string relative(path);
      std::replace(relative.begin(), relative.end(), '\\', '/');
      std::error_code ec;
      return std::filesystem::exists(folder / relative, ec);
    };
    const auto rows = fo4::forms::collect_dialogue_export(env->value, plugin_index, quest_key, options);
    const auto missing = std::count_if(rows.begin(), rows.end(),
                                       [](const auto& row) { return !row.fuz_found && !row.wav_found; });
    return copy_out_bytes(dump({{"plugin", std::string(env->value.plugins()[plugin_index].key.filename())},
                                {"text", fo4::forms::format_dialogue_export(rows)},
                                {"rows", rows.size()},
                                {"missingVoice", missing},
                                {"lines", export_lines(rows)}}),
                          out_bytes, out_size);
  });
}

radicle_status radicle_env_voice_line_texts(const radicle_env* env,
                                            size_t plugin_index,
                                            uint8_t** out_bytes,
                                            size_t* out_size) {
  clear_error();
  zero_outs(out_bytes, out_size);
  if (!all_present(env, out_bytes, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_bytes and out_size are required");
  }
  if (plugin_index >= env->value.plugins().size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin_index is out of range");
  }
  return guarded("unknown exception while reading subtitles", [&]() -> radicle_status {
    return copy_out_bytes(fo4::forms::voice_line_texts_json(env->value, plugin_index), out_bytes, out_size);
  });
}

radicle_status radicle_plugin_import_dialogue(radicle_plugin* plugin,
                                              const char* text,
                                              int32_t apply,
                                              uint8_t** out_bytes,
                                              size_t* out_size) {
  clear_error();
  zero_outs(out_bytes, out_size);
  if (!all_present(plugin, text, out_bytes, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, text, out_bytes and out_size are required");
  }
  if (*text == '\0') return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the import text is empty");
  return guarded("unknown exception while importing dialogue", [&]() -> radicle_status {
    const auto table = fo4::forms::parse_dialogue_export(text);
    fo4::Plugin staged = plugin->value;
    const auto report = fo4::forms::apply_dialogue_import(staged, table, apply != 0);
    json issues = json::array();
    for (const auto& issue : report.issues) issues.push_back({{"line", issue.line}, {"message", issue.message}});
    const auto status = copy_out_bytes(dump({{"applied", report.applied},
                                             {"unchanged", report.unchanged},
                                             {"issues", std::move(issues)},
                                             {"errors", table.errors},
                                             {"staged", apply != 0 && report.applied != 0}}),
                                       out_bytes, out_size);
    if (status == RADICLE_STATUS_OK && apply != 0) plugin->value = std::move(staged);
    return status;
  });
}

radicle_status radicle_plugin_info_voice_paths(const radicle_plugin* plugin,
                                               radicle_form_key info,
                                               const char* voice_type,
                                               const char* language,
                                               const char* extension,
                                               uint8_t** out_bytes,
                                               size_t* out_size) {
  clear_error();
  zero_outs(out_bytes, out_size);
  if (!all_present(plugin, voice_type, out_bytes, out_size) || *voice_type == '\0') {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, voice_type, out_bytes and out_size are required");
  }
  const std::string_view ext = (extension != nullptr && *extension != '\0') ? extension : "fuz";
  if (ext != "fuz" && ext != "hkx") return fail(RADICLE_STATUS_INVALID_ARGUMENT, "extension must be fuz or hkx");
  return guarded("unknown exception while listing voice paths", [&]() -> radicle_status {
    const auto key = to_form_key(info);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "info is not a valid form key");
    const auto* record = fo4::find_record(plugin->value, *key);
    if (record == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "the INFO is not in this plugin");
    if (record->header.signature != fo4::Signature::from_string("INFO")) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "voice paths need an INFO record");
    }
    const auto file = std::string(plugin->value.key.filename());
    json paths = json::array();
    for (const auto& response : fo4::read_info_responses(*record)) {
      if (response.malformed) continue;
      paths.push_back(fo4::audio::format_voice_path(file, voice_type, key->local().value(), response.number,
                                                    language == nullptr ? "" : language, {}, ext));
    }
    return copy_out_bytes(dump({{"plugin", file},
                                {"voicetype", voice_type},
                                {"infoFormKey", key->to_string()},
                                {"paths", std::move(paths)}}),
                          out_bytes, out_size);
  });
}

}  // extern "C"
