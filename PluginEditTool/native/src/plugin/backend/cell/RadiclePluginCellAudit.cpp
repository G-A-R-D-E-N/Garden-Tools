#include "../../common/RadiclePluginSupport.hpp"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <optional>
#include <string>
#include <utility>

#include <fo4/environment/cell_view.hpp>
#include <fo4/forms/cell_audit.hpp>
#include <fo4/previs/impact.hpp>

namespace fo4ide::plugin {

namespace {

constexpr std::size_t kDefaultRows = 500;
constexpr std::size_t kMaxRows = 5000;

std::size_t rowLimit(const nlohmann::json& arguments, std::size_t index) {
    if (!arguments.is_array() || arguments.size() <= index || !arguments[index].is_number_unsigned()) {
        return kDefaultRows;
    }
    const auto value = arguments[index].get<std::size_t>();
    return value == 0 ? kDefaultRows : std::min(value, kMaxRows);
}

Result<std::optional<fo4::FormKey>> optionalCell(const fo4::env::Environment& env, const std::string& text) {
    if (text.empty()) return std::optional<fo4::FormKey>{};
    const auto cell = fo4::env::resolve_cell_id(env, text);
    if (!cell) return std::unexpected(Error{"CellNotFound", "Cell not found: " + text});
    return std::optional<fo4::FormKey>(*cell);
}

std::string duplicateReason(fo4::forms::CleanupReason reason) {
    return reason == fo4::forms::CleanupReason::duplicate ? "duplicate" : "duplicateOfSpecial";
}

nlohmann::json auditJson(const fo4::forms::CellAudit& audit, const std::string& plugin, bool apply,
                         std::size_t limit) {
    nlohmann::json cells = nlohmann::json::array();
    std::size_t duplicateTotal = 0;
    std::size_t shown = 0;
    for (const auto& plan : audit.duplicates) {
        nlohmann::json entries = nlohmann::json::array();
        for (const auto& entry : plan.entries) {
            ++duplicateTotal;
            if (shown >= limit) continue;
            ++shown;
            entries.push_back({{"formKey", entry.reference.to_string()},
                               {"keptFormKey", entry.kept.to_string()},
                               {"reason", duplicateReason(entry.reason)}});
        }
        if (!entries.empty()) cells.push_back({{"cell", plan.cell.to_string()}, {"entries", std::move(entries)}});
    }
    nlohmann::json identical = nlohmann::json::array();
    for (const auto& item : audit.identical) {
        if (identical.size() >= limit) break;
        identical.push_back({{"formKey", item.key.to_string()},
                             {"type", item.signature.to_string()},
                             {"previousPlugin", std::string(item.previous.filename())}});
    }
    return {
        {"plugin", plugin},
        {"apply", apply},
        {"counts", {{"duplicates", duplicateTotal},
                    {"identicalOverrides", audit.identical.size()},
                    {"deletedReferences", audit.deleted_references}}},
        {"duplicates", std::move(cells)},
        {"identicalOverrides", std::move(identical)},
        {"truncated", duplicateTotal > limit || audit.identical.size() > limit},
        {"notes", nlohmann::json::array({
            "Duplicates share base, cell, position (whole units) and rotation (0.01 rad); only the plugin's own references are listed, and a reference with a script, enable parent, link or EditorID is kept.",
            "Identical overrides match their previous version byte for byte.",
            "Deleted references are counted only; this tool does not undelete them.",
            "Nothing is written to disk: apply stages one cell edit, and save_plugin backs the old file up before it overwrites it."})},
    };
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::previsImpact(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    if (pluginName.empty()) return std::unexpected(Error{"PrevisImpactArgs", "previs_impact requires a plugin"});
    const auto cellText = support::stringArgument(arguments, 1);
    const auto limit = rowLimit(arguments, 2);

    OpLock lock(*this, OpLock::Mode::Read);
    if (findPlugin(pluginName) == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    }
    try {
        const auto env = borrowedEnvironment();
        if (env == nullptr) return std::unexpected(Error{"NoEnvironment", "Load a plugin list before checking previs."});
        const auto index = env->find_plugin(pluginName);
        if (!index) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not in the load order: " + pluginName});
        const auto cell = optionalCell(*env, cellText);
        if (!cell) return std::unexpected(cell.error());
        const auto impact = fo4::previs::previs_impact(*env, *index, *cell);

        nlohmann::json rows = nlohmann::json::array();
        std::size_t loses = 0;
        std::size_t may = 0;
        std::size_t neighbours = 0;
        for (const auto& entry : impact) {
            const bool neighbour = entry.edited == 0;
            if (neighbour) ++neighbours;
            if (entry.certainty == fo4::previs::ImpactCertainty::loses) {
                ++loses;
            } else {
                ++may;
            }
            if (rows.size() >= limit) continue;
            rows.push_back({{"cell", entry.cell.to_string()},
                            {"certainty", std::string(fo4::previs::to_string(entry.certainty))},
                            {"edited", entry.edited},
                            {"neighbour", neighbour},
                            {"reasons", entry.reasons}});
        }
        return nlohmann::json{
            {"plugin", pluginName},
            {"cell", *cell ? nlohmann::json((*cell)->to_string()) : nlohmann::json(nullptr)},
            {"summary", {{"cells", impact.size()}, {"loses", loses}, {"may", may}, {"neighbours", neighbours}}},
            {"cells", std::move(rows)},
            {"truncated", impact.size() > limit},
            {"notes", nlohmann::json::array({
                "loses: an existing previs rule already flags the cell with this plugin's edits included.",
                "may: not proven; unsaved edits carry no date stamp, so the stamp rules cannot see them. Cluster neighbours share one tome with the edited cell; the engine effect is UNVERIFIED."})},
        };
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PrevisImpactFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::cleanupPlacedReferences(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    if (pluginName.empty()) return std::unexpected(Error{"CellCleanupArgumentsMissing", "cell_cleanup requires a plugin"});
    const auto cellText = support::stringArgument(arguments, 1);
    const bool apply = support::boolArgument(arguments, 2);
    const bool byModel = support::boolArgument(arguments, 3);
    const auto limit = rowLimit(arguments, 4);

    OpLock lock(*this, apply ? OpLock::Mode::Write : OpLock::Mode::Read,
                apply ? std::vector<std::string_view>{pluginName} : std::vector<std::string_view>{});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    if (apply) {
        if (auto guard = writeGuard(*loaded); guard.has_value()) return std::unexpected(*guard);
    }
    try {
        std::optional<CommitScope> commit;
        if (apply) commit.emplace();
        const auto env = borrowedEnvironment();
        if (env == nullptr) return std::unexpected(Error{"NoEnvironment", "Load a plugin list before cleaning cells."});
        const auto index = env->find_plugin(loaded->name);
        if (!index) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not in the load order: " + pluginName});
        const auto cell = optionalCell(*env, cellText);
        if (!cell) return std::unexpected(cell.error());
        const auto audit = fo4::forms::audit_plugin_cells(*env, *index, byModel, *cell);
        auto response = auditJson(audit, pluginName, apply, limit);
        if (!apply) return response;

        auto mutated = loaded->plugin;
        const auto result = fo4::forms::apply_cell_audit(mutated, *env, audit);
        if (result.status != fo4::forms::CleanupApplyStatus::applied) {
            return std::unexpected(Error{"CellCleanupRefused",
                                         "Cell cleanup was refused; a duplicate could not be removed and nothing changed"});
        }
        if (result.duplicates + result.identical != 0) stageCellEditLocked(*loaded, std::move(mutated));
        response["removed"] = {{"duplicates", result.duplicates}, {"identicalOverrides", result.identical}};
        return response;
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellCleanupFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
