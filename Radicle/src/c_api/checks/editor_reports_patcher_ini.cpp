#include "editor_reports.hpp"

#include "fo4/patchers/patcher_ini.hpp"

#include <cstdint>
#include <fstream>
#include <iterator>
#include <optional>
#include <system_error>
#include <vector>

namespace radicle_editor_reports {

namespace {

namespace patchers = fo4::patchers;

constexpr std::uintmax_t k_max_ini_bytes = 4 * 1024 * 1024;

struct IniInput {
  patchers::Format format;
  std::string text;
};

std::expected<std::string, Failure> read_ini(const std::string& path_text) {
  const auto path = radicle_c_detail::utf8_path(path_text);
  std::error_code ec;
  const auto size = std::filesystem::file_size(path, ec);
  if (ec) return refuse("PatcherIniReadFailed", "Cannot read " + path_text + ": " + ec.message());
  if (size > k_max_ini_bytes) return refuse("PatcherIniTooLarge", path_text + " is larger than 4 MiB.");
  std::ifstream stream(path, std::ios::binary);
  if (!stream) return refuse("PatcherIniReadFailed", "Cannot open " + path_text);
  return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

std::expected<IniInput, Failure> ini_input(const Call& call) {
  const auto path = call.text(2);
  auto format = patchers::parse_format_name(call.text(0));
  if (!format && !path.empty()) format = patchers::format_from_filename(path);
  if (!format)
    return refuse("PatcherIniFormatMissing",
                  "format must be robco, spid or bos (or a path ending in _DISTR.ini or _SWAP.ini).");
  if (call.arg(1).is_string()) return IniInput{*format, call.text(1)};
  if (path.empty()) return refuse("PatcherIniInputMissing", "Give the INI text or a path to read.");
  auto bytes = read_ini(path);
  if (!bytes) return std::unexpected(bytes.error());
  return IniInput{*format, std::move(*bytes)};
}

const char* severity_name(patchers::Severity severity) {
  switch (severity) {
    case patchers::Severity::error: return "error";
    case patchers::Severity::warning: return "warning";
    case patchers::Severity::info: return "info";
  }
  return "info";
}

// The UI parses these replies itself, so each is JSON text inside the result.
Reply as_text(const nlohmann::json& document) {
  return nlohmann::json(document.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
}

nlohmann::json preview_entry_json(const auto& entry) {
  nlohmann::json targets = nlohmann::json::array();
  for (const auto& target : entry.targets) {
    targets.push_back({{"Role", target.role},
                       {"FormKey", target.form_key},
                       {"Plugin", target.plugin},
                       {"EditorID", target.editor_id},
                       {"Name", target.name},
                       {"Type", target.signature}});
  }
  return {{"Line", entry.line},
          {"Summary", entry.summary},
          {"TotalTargets", entry.total_targets},
          {"Truncated", entry.truncated},
          {"Notes", entry.notes},
          {"Targets", std::move(targets)}};
}

}  // namespace

Reply patcher_ini_validate(const Call& call) {
  const auto input = ini_input(call);
  if (!input) return std::unexpected(input.error());
  const auto document = patchers::Document::parse(input->format, input->text);
  const bool loaded = call.has_plugins();
  std::size_t errors = 0;
  std::size_t warnings = 0;
  std::size_t infos = 0;
  nlohmann::json rows = nlohmann::json::array();
  for (const auto& diagnostic : patchers::validate(document, loaded ? &call.env->value : nullptr)) {
    if (diagnostic.severity == patchers::Severity::error)
      ++errors;
    else if (diagnostic.severity == patchers::Severity::warning)
      ++warnings;
    else
      ++infos;
    rows.push_back({{"Line", diagnostic.line},
                    {"Start", diagnostic.span.begin},
                    {"End", diagnostic.span.end},
                    {"Severity", severity_name(diagnostic.severity)},
                    {"Code", diagnostic.code},
                    {"Message", diagnostic.message}});
  }
  return as_text({{"Format", patchers::format_name(input->format)},
                  {"EnvironmentLoaded", loaded},
                  {"Lines", document.lines().size()},
                  {"Errors", errors},
                  {"Warnings", warnings},
                  {"Infos", infos},
                  {"Diagnostics", std::move(rows)}});
}

Reply patcher_ini_preview(const Call& call) {
  const auto input = ini_input(call);
  if (!input) return std::unexpected(input.error());
  const auto document = patchers::Document::parse(input->format, input->text);
  if (!call.has_plugins())
    return refuse("NoPluginsLoaded", "Load plugins before previewing which records an INI targets.");
  const auto preview = patchers::preview(document, call.env->value);
  nlohmann::json entries = nlohmann::json::array();
  for (const auto& entry : preview.entries) entries.push_back(preview_entry_json(entry));
  return as_text({{"Format", patchers::format_name(input->format)},
                  {"TotalEntries", preview.total_entries},
                  {"Truncated", preview.truncated},
                  {"Entries", std::move(entries)}});
}

Reply patcher_ini_add_entry(const Call& call) {
  const auto format = patchers::parse_format_name(call.text(0));
  if (!format) return refuse("PatcherIniFormatMissing", "format must be robco, spid or bos.");
  if (!call.arg(2).is_array())
    return refuse("PatcherIniFieldsInvalid", "fields must be an array of [name, value] pairs.");
  patchers::FieldList fields;
  for (const auto& pair : call.arg(2)) {
    if (!pair.is_array() || pair.size() != 2 || !pair[0].is_string() || !pair[1].is_string())
      return refuse("PatcherIniFieldsInvalid", "fields must be an array of [name, value] string pairs.");
    fields.emplace_back(pair[0].get<std::string>(), pair[1].get<std::string>());
  }
  auto document = patchers::Document::parse(*format, call.text(1));
  std::vector<std::string> before;
  for (const auto& line : document.lines()) before.push_back(line.text);
  const auto added = patchers::add_entry(document, fields);
  if (!added.ok()) return refuse("PatcherIniEntryInvalid", added.error);

  const auto& after = document.lines();
  std::size_t prefix = 0;
  while (prefix < before.size() && prefix < after.size() && after[prefix].text == before[prefix]) ++prefix;
  std::size_t suffix = 0;
  while (suffix < before.size() - prefix &&
         after[after.size() - 1 - suffix].text == before[before.size() - 1 - suffix])
    ++suffix;
  return as_text({{"Text", document.serialize()}, {"Line", added.line}, {"LineNumber", after.size() - suffix}});
}

}  // namespace radicle_editor_reports
