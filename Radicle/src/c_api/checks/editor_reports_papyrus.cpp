#include "editor_reports.hpp"

#include "fo4/archive/assets.hpp"
#include "fo4/papyrus/code_generator.hpp"
#include "fo4/papyrus/papyrus_log.hpp"
#include "fo4/io/path_text.hpp"

#include <optional>
#include <vector>

namespace radicle_editor_reports {

namespace {

namespace plog = fo4::papyrus::log;

std::vector<std::string> plugin_names(const Call& call) {
  std::vector<std::string> names;
  if (call.env)
    for (const auto& info : call.env->value.plugins()) names.emplace_back(info.key.filename());
  return names;
}

const char* level_name(plog::Level level) {
  switch (level) {
    case plog::Level::error: return "error";
    case plog::Level::warning: return "warning";
    case plog::Level::info: return "info";
  }
  return "info";
}

const char* form_status_name(plog::FormStatus status) {
  switch (status) {
    case plog::FormStatus::resolved: return "resolved";
    case plog::FormStatus::created: return "created";
    case plog::FormStatus::outside_load_order: return "outsideLoadOrder";
    case plog::FormStatus::record_missing: return "recordMissing";
  }
  return "recordMissing";
}

const char* script_status_name(plog::ScriptStatus status) {
  switch (status) {
    case plog::ScriptStatus::loose: return "loose";
    case plog::ScriptStatus::archive: return "archive";
    case plog::ScriptStatus::missing: return "missing";
    case plog::ScriptStatus::invalid: return "invalid";
    case plog::ScriptStatus::unchecked: return "unchecked";
  }
  return "unchecked";
}

nlohmann::json frame_json(const plog::Frame& frame) {
  return {{"descriptor", frame.descriptor},
            {"formId", frame.form_id ? nlohmann::json(*frame.form_id) : nlohmann::json(nullptr)},
            {"script", frame.script},
            {"function", frame.function},
            {"sourceFile", frame.source_file},
            {"line", frame.line}};
}

nlohmann::json group_json(const plog::Group& group) {
  const auto& info = plog::category_info(group.category);
  nlohmann::json stack = nlohmann::json::array();
  for (const auto& frame : group.stack) stack.push_back(frame_json(frame));
  return {{"level", level_name(group.level)},
            {"category", std::string(info.key)},
            {"title", std::string(info.title)},
            {"hint", std::string(info.hint)},
            {"message", group.message},
            {"count", group.count},
            {"firstLine", group.first_line},
            {"lastLine", group.last_line},
            {"firstTime", group.first_time},
            {"lastTime", group.last_time},
            {"stack", std::move(stack)},
            {"scripts", group.scripts},
            {"formIds", group.form_ids}};
}

nlohmann::json analysis_json(const plog::LogAnalysis& analysis) {
  nlohmann::json groups = nlohmann::json::array();
  for (const auto& group : analysis.log.groups) groups.push_back(group_json(group));
  nlohmann::json scripts = nlohmann::json::array();
  for (const auto& script : analysis.scripts) {
    scripts.push_back({{"name", script.name},
                           {"status", script_status_name(script.status)},
                           {"archive", script.archive},
                           {"shadowsArchive", script.shadows_archive}});
  }
  nlohmann::json forms = nlohmann::json::array();
  for (const auto& form : analysis.forms) {
    forms.push_back({{"raw", form.raw},
                         {"status", form_status_name(form.status)},
                         {"formKey", form.form_key},
                         {"signature", form.signature},
                         {"editorId", form.editor_id},
                         {"winnerPlugin", form.winner_plugin},
                         {"deleted", form.deleted},
                         {"overrideCount", form.override_count}});
  }
  return {{"lines", analysis.log.lines},
            {"errors", analysis.log.errors},
            {"warnings", analysis.log.warnings},
            {"info", analysis.log.info},
            {"droppedEvents", analysis.log.dropped_events},
            {"groups", std::move(groups)},
            {"scripts", std::move(scripts)},
            {"forms", std::move(forms)},
            {"scriptsChecked", analysis.scripts_checked},
            {"warningsText", analysis.warnings}};
}

struct LogInput {
  std::string text;
  bool truncated{false};
};

std::expected<LogInput, Failure> log_input(const Call& call) {
  const auto path = call.text(0);
  auto text = call.text(1);
  if (!text.empty()) {
    if (text.size() > plog::k_max_log_bytes)
      return refuse("PapyrusLogTooLarge", "Papyrus log text is larger than 32 MiB");
    return LogInput{std::move(text), false};
  }
  if (path.empty()) return refuse("PapyrusLogMissing", "Give log_path or text");
  try {
    auto read = plog::read_papyrus_log_text(radicle_c_detail::utf8_path(path));
    return LogInput{std::move(read.text), read.truncated};
  } catch (const std::exception& error) {
    return refuse("PapyrusLogUnreadable", error.what());
  }
}

nlohmann::json shadow_json(const fo4::papyrus::ScriptShadow& shadow) {
  nlohmann::json copies = nlohmann::json::array();
  for (const auto& copy : shadow.archive_copies) {
    copies.push_back({{"archive", copy.archive},
                      {"size", copy.size},
                      {"archiveModifiedUnix", copy.archive_modified_unix}});
  }
  return {{"script", shadow.script},
          {"looseFile", shadow.loose_file},
          {"looseSize", shadow.loose_size},
          {"looseModifiedUnix", shadow.loose_modified_unix},
          {"archiveCopies", std::move(copies)},
          {"identical", shadow.identical ? nlohmann::json(*shadow.identical) : nlohmann::json(nullptr)}};
}

}  // namespace

Reply analyze_papyrus_log(const Call& call) {
  const auto input = log_input(call);
  if (!input) return std::unexpected(input.error());
  static const fo4::env::Environment k_nothing_loaded;
  try {
    std::optional<fo4::archive::AssetOpenResult> scripts;
    if (!call.data_dir.empty())
      scripts.emplace(fo4::papyrus::open_script_assets(call.data_dir, plugin_names(call)));
    const auto analysis = plog::analyze_papyrus_log(plog::parse_papyrus_log(input->text),
                                                    call.env ? call.env->value : k_nothing_loaded,
                                                    scripts ? &scripts->resolver : nullptr);
    auto json = analysis_json(analysis);
    json["unreadableArchives"] = nlohmann::json::array();
    if (scripts) {
      for (const auto& failure : scripts->failures)
        json["unreadableArchives"].push_back(fo4::io::utf8(failure.path.filename()));
    }
    json["truncated"] = input->truncated;
    return json;
  } catch (const std::exception& error) {
    return refuse("PapyrusLogAnalysisFailed", error.what());
  }
}

Reply script_shadows(const Call& call) {
  if (call.data_dir.empty()) return refuse("ScriptShadowsFailed", "The game Data directory is not configured");
  try {
    const auto report = fo4::papyrus::find_loose_script_shadows(call.data_dir, plugin_names(call));
    nlohmann::json shadows = nlohmann::json::array();
    for (const auto& shadow : report.shadows) shadows.push_back(shadow_json(shadow));
    return nlohmann::json{{"scriptsFolderFound", report.scripts_folder_found},
                          {"looseScripts", report.loose_scripts},
                          {"archivesChecked", report.archives_checked},
                          {"unreadableArchives", report.unreadable_archives},
                          {"scanError", report.scan_error},
                          {"shadows", std::move(shadows)}};
  } catch (const std::exception& error) {
    return refuse("ScriptShadowsFailed", error.what());
  }
}

}  // namespace radicle_editor_reports
