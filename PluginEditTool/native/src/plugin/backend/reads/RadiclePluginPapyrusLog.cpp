#include "../../common/RadiclePluginSupport.hpp"

#include <exception>
#include <optional>
#include <string>
#include <utility>

#include <fo4/archive/assets.hpp>
#include <fo4/environment/environment.hpp>
#include <fo4/papyrus/papyrus_log.hpp>
#include <fo4/papyrus/papyrus_log_resolve.hpp>
#include <fo4/papyrus/script_shadowing.hpp>

namespace fo4ide::plugin {

namespace {

namespace plog = fo4::papyrus::log;

const char* levelName(plog::Level level) {
    switch (level) {
        case plog::Level::error: return "error";
        case plog::Level::warning: return "warning";
        case plog::Level::info: return "info";
    }
    return "info";
}

const char* formStatusName(plog::FormStatus status) {
    switch (status) {
        case plog::FormStatus::resolved: return "resolved";
        case plog::FormStatus::created: return "created";
        case plog::FormStatus::outside_load_order: return "outsideLoadOrder";
        case plog::FormStatus::record_missing: return "recordMissing";
    }
    return "recordMissing";
}

const char* scriptStatusName(plog::ScriptStatus status) {
    switch (status) {
        case plog::ScriptStatus::loose: return "loose";
        case plog::ScriptStatus::archive: return "archive";
        case plog::ScriptStatus::missing: return "missing";
        case plog::ScriptStatus::invalid: return "invalid";
        case plog::ScriptStatus::unchecked: return "unchecked";
    }
    return "unchecked";
}

nlohmann::json frameJson(const plog::Frame& frame) {
    return {{"descriptor", frame.descriptor},
            {"formId", frame.form_id ? nlohmann::json(*frame.form_id) : nlohmann::json(nullptr)},
            {"script", frame.script},
            {"function", frame.function},
            {"sourceFile", frame.source_file},
            {"line", frame.line}};
}

nlohmann::json groupJson(const plog::Group& group) {
    const auto& info = plog::category_info(group.category);
    nlohmann::json stack = nlohmann::json::array();
    for (const auto& frame : group.stack) stack.push_back(frameJson(frame));
    return {{"level", levelName(group.level)},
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

nlohmann::json analysisJson(const plog::LogAnalysis& analysis) {
    nlohmann::json groups = nlohmann::json::array();
    for (const auto& group : analysis.log.groups) groups.push_back(groupJson(group));
    nlohmann::json scripts = nlohmann::json::array();
    for (const auto& script : analysis.scripts) {
        scripts.push_back({{"name", script.name},
                           {"status", scriptStatusName(script.status)},
                           {"archive", script.archive},
                           {"shadowsArchive", script.shadows_archive}});
    }
    nlohmann::json forms = nlohmann::json::array();
    for (const auto& form : analysis.forms) {
        forms.push_back({{"raw", form.raw},
                         {"status", formStatusName(form.status)},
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

}

Result<nlohmann::json> RadiclePluginBackend::analyzePapyrusLog(const std::string& text) const {
    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        std::optional<fo4::archive::AssetOpenResult> scripts;
        if (!dataDirectory_.empty()) scripts.emplace(fo4::papyrus::open_script_assets(dataDirectory_, archivePluginNamesLocked()));
        const auto analysis = plog::analyze_papyrus_log(plog::parse_papyrus_log(text), *env,
                                                       scripts ? &scripts->resolver : nullptr);
        auto json = analysisJson(analysis);
        json["unreadableArchives"] = nlohmann::json::array();
        if (scripts) {
            for (const auto& failure : scripts->failures) json["unreadableArchives"].push_back(failure.path.filename().string());
        }
        return json;
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PapyrusLogAnalysisFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::scriptShadowReport() const {
    OpLock lock(*this, OpLock::Mode::Read);
    if (dataDirectory_.empty()) {
        return std::unexpected(Error{"ScriptShadowsFailed", "The game Data directory is not configured"});
    }
    try {
        const auto names = archivePluginNamesLocked();
        const auto report = fo4::papyrus::find_loose_script_shadows(dataDirectory_, names);
        nlohmann::json shadows = nlohmann::json::array();
        for (const auto& shadow : report.shadows) {
            nlohmann::json copies = nlohmann::json::array();
            for (const auto& copy : shadow.archive_copies) {
                copies.push_back({{"archive", copy.archive},
                                  {"size", copy.size},
                                  {"archiveModifiedUnix", copy.archive_modified_unix}});
            }
            shadows.push_back({{"script", shadow.script},
                               {"looseFile", shadow.loose_file},
                               {"looseSize", shadow.loose_size},
                               {"looseModifiedUnix", shadow.loose_modified_unix},
                               {"archiveCopies", std::move(copies)},
                               {"identical", shadow.identical ? nlohmann::json(*shadow.identical) : nlohmann::json(nullptr)}});
        }
        return nlohmann::json{{"scriptsFolderFound", report.scripts_folder_found},
                              {"looseScripts", report.loose_scripts},
                              {"archivesChecked", report.archives_checked},
                              {"unreadableArchives", report.unreadable_archives},
                              {"scanError", report.scan_error},
                              {"shadows", std::move(shadows)}};
    } catch (const std::exception& error) {
        return std::unexpected(Error{"ScriptShadowsFailed", error.what()});
    }
}

}
