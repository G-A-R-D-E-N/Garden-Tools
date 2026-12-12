#include "../../common/RadiclePluginSupport.hpp"

#include <exception>
#include <string>
#include <utility>
#include <vector>

#include <fo4/archive/assets.hpp>
#include <fo4/diagnostics/crash_log.hpp>
#include <fo4/diagnostics/crash_log_resolve.hpp>
#include <fo4/environment/environment.hpp>

namespace fo4ide::plugin {

namespace {

namespace diag = fo4::diagnostics;

const char* severityName(diag::Severity severity) {
    switch (severity) {
        case diag::Severity::high: return "high";
        case diag::Severity::medium: return "medium";
        case diag::Severity::low: return "low";
        case diag::Severity::info: return "info";
    }
    return "info";
}

const char* formIdStatusName(diag::FormIdStatus status) {
    switch (status) {
        case diag::FormIdStatus::resolved: return "resolved";
        case diag::FormIdStatus::slot_not_in_log: return "slotNotInLog";
        case diag::FormIdStatus::plugin_not_loaded: return "pluginNotLoaded";
        case diag::FormIdStatus::record_missing: return "recordMissing";
    }
    return "recordMissing";
}

const char* assetStatusName(diag::AssetStatus status) {
    switch (status) {
        case diag::AssetStatus::resolved: return "resolved";
        case diag::AssetStatus::missing: return "missing";
        case diag::AssetStatus::unchecked: return "unchecked";
    }
    return "unchecked";
}

const char* moduleKindName(diag::ModuleKind kind) {
    switch (kind) {
        case diag::ModuleKind::game: return "game";
        case diag::ModuleKind::f4se_plugin: return "f4sePlugin";
        case diag::ModuleKind::system: return "system";
        case diag::ModuleKind::graphics_wrapper: return "graphicsWrapper";
        case diag::ModuleKind::other: return "other";
    }
    return "other";
}

nlohmann::json objectsJson(const nlohmann::json& indexes, const diag::CrashLog& log) {
    nlohmann::json out = nlohmann::json::array();
    for (const auto& index : indexes) {
        const auto at = index.get<std::size_t>();
        if (at >= log.objects.size()) continue;
        const auto& object = log.objects[at];
        out.push_back({{"section", object.section}, {"location", object.location},
                       {"type", object.type_name}, {"name", object.name}, {"file", object.file},
                       {"flags", object.flags}, {"scripts", object.scripts},
                       {"modifiedBy", object.modified_by}, {"line", object.line}});
    }
    return out;
}

nlohmann::json findingsJson(const std::vector<diag::CrashFinding>& list) {
    nlohmann::json out = nlohmann::json::array();
    for (const auto& finding : list) {
        out.push_back({{"heuristic", finding.heuristic}, {"severity", severityName(finding.severity)},
                       {"title", finding.title}, {"explanation", finding.explanation},
                       {"subject", finding.subject}});
    }
    return out;
}

nlohmann::json systemJson(const diag::CrashLogSystem& system) {
    nlohmann::json entries = nlohmann::json::array();
    for (const auto& entry : system.entries) entries.push_back({{"label", entry.label}, {"value", entry.value}});
    return {{"os", system.os}, {"cpu", system.cpu}, {"gpus", system.gpus},
            {"memory", system.memory}, {"entries", std::move(entries)}};
}

nlohmann::json analysisJson(const diag::CrashAnalysis& analysis) {
    const auto& log = analysis.log;
    nlohmann::json plugins = nlohmann::json::array();
    for (const auto& plugin : log.plugins) {
        plugins.push_back({{"slot", plugin.slot}, {"light", plugin.light}, {"name", plugin.name}});
    }
    nlohmann::json dlls = nlohmann::json::array();
    for (const auto& dll : log.f4se_plugins) dlls.push_back({{"name", dll.name}, {"version", dll.version}});
    nlohmann::json stack = nlohmann::json::array();
    for (const auto& frame : log.call_stack) {
        stack.push_back({{"index", frame.index}, {"address", frame.address}, {"module", frame.module},
                         {"offset", frame.offset}, {"text", frame.text}});
    }

    nlohmann::json formIds = nlohmann::json::array();
    for (const auto& id : analysis.form_ids) {
        nlohmann::json objectIndexes = nlohmann::json::array();
        for (const auto index : id.objects) objectIndexes.push_back(index);
        formIds.push_back({{"raw", id.raw}, {"logPlugin", id.log_plugin}, {"local", id.local},
                           {"formKey", id.form_key}, {"status", formIdStatusName(id.status)},
                           {"labelled", id.labelled}, {"signature", id.signature},
                           {"editorId", id.editor_id}, {"winnerPlugin", id.winner_plugin},
                           {"deleted", id.deleted}, {"overrideCount", id.override_count},
                           {"objects", objectsJson(objectIndexes, log)}});
    }
    nlohmann::json assets = nlohmann::json::array();
    for (const auto& asset : analysis.assets) {
        nlohmann::json objectIndexes = nlohmann::json::array();
        for (const auto index : asset.objects) objectIndexes.push_back(index);
        assets.push_back({{"path", asset.path}, {"status", assetStatusName(asset.status)},
                          {"objects", objectsJson(objectIndexes, log)}});
    }
    nlohmann::json modules = nlohmann::json::array();
    for (const auto& suspect : analysis.modules) {
        modules.push_back({{"name", suspect.name}, {"kind", moduleKindName(suspect.kind)},
                           {"crashModule", suspect.crash_module}, {"frames", suspect.frames}});
    }
    nlohmann::json logModules = nlohmann::json::array();
    for (const auto& module : log.modules) {
        logModules.push_back({{"name", module.name}, {"base", module.base}, {"path", module.path}});
    }

    return {{"recognized", log.recognized},
            {"gameVersion", log.game_version},
            {"logger", log.logger},
            {"loggerVersion", log.logger_version},
            {"exception", log.exception},
            {"accessDetail", log.access_detail},
            {"crashAddress", log.crash_address},
            {"crashModule", log.crash_module},
            {"crashOffset", log.crash_offset},
            {"callStack", std::move(stack)},
            {"logPlugins", std::move(plugins)},
            {"f4sePlugins", std::move(dlls)},
            {"formIds", std::move(formIds)},
            {"assets", std::move(assets)},
            {"assetsChecked", analysis.assets_checked},
            {"modules", std::move(modules)},
            {"pluginDiff", {{"missingNow", analysis.plugins.missing_now},
                            {"addedSince", analysis.plugins.added_since},
                            {"reordered", analysis.plugins.reordered}}},
            {"loadOrderLoaded", analysis.load_order_loaded},
            {"findings", findingsJson(analysis.findings)},
            {"signatures", findingsJson(analysis.signatures)},
            {"system", systemJson(log.system)},
            {"logModules", std::move(logModules)},
            {"warnings", log.warnings}};
}

}

Result<nlohmann::json> RadiclePluginBackend::analyzeCrashLog(
    const std::string& text,
    std::shared_ptr<const fo4::archive::AssetResolver> assets) const {
    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        return analysisJson(diag::analyze_crash_log(diag::parse_crash_log(text), *env, assets.get()));
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CrashLogAnalysisFailed", error.what()});
    }
}

}
