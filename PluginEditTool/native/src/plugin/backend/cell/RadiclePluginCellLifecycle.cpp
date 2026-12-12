#include "../../common/RadiclePluginSupport.hpp"

#include <exception>
#include <set>
#include <string>
#include <utility>

#include <fo4/forms/cell_edit.hpp>
#include <fo4/plugin/mutation.hpp>

namespace fo4ide::plugin {

Result<nlohmann::json> RadiclePluginBackend::createWorldspace(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    const auto editorId = support::stringArgument(arguments, 1);
    if (pluginName.empty() || editorId.empty()) {
        return std::unexpected(Error{
            "WorldspaceArgumentsMissing",
            "CreateWorldspace requires plugin and editor_id"
        });
    }

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    }
    if (auto guard = writeGuard(*loaded); guard.has_value()) return std::unexpected(*guard);

    try {
        auto mutated = loaded->plugin;
        const auto created = fo4::forms::create_worldspace(mutated, editorId);
        stagePluginMutationLocked(*loaded, std::move(mutated));
        return nlohmann::json(nlohmann::json{
            {"ok", true},
            {"plugin", pluginName},
            {"worldspace", created.worldspace.to_string()},
            {"persistentCell", created.persistent_cell.to_string()}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"WorldspaceCreateFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::deleteCell(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    const auto cellText = support::stringArgument(arguments, 1);
    if (pluginName.empty() || cellText.empty()) {
        return std::unexpected(Error{"CellArgumentsMissing", "DeleteCell requires plugin and cell"});
    }
    fo4::FormKey cell;
    try {
        cell = fo4::FormKey::parse(cellText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    }
    if (auto guard = writeGuard(*loaded); guard.has_value()) return std::unexpected(*guard);
    if (cell.owner() != loaded->plugin.key) {
        return std::unexpected(Error{
            "CellNotLocal",
            "Only a cell that " + pluginName + " created can be deleted: " + cellText
        });
    }

    try {
        if (const auto error = requireReferenceCoverage(cell, "cell delete")) {
            return std::unexpected(*error);
        }
        const auto removedKeys = fo4::records_removed_by_delete(loaded->plugin, cell);
        const std::set<fo4::FormKey> removed(removedKeys.begin(), removedKeys.end());
        for (const auto& key : removedKeys) {
            for (const auto& version : (*graph_).versions(key)) {
                if (version.plugin == loaded->plugin.key) continue;
                return std::unexpected(Error{
                    "CellHasExternalVersions",
                    "Cannot delete " + cellText + ": " + std::string(version.plugin.filename()) +
                        " overrides " + key.to_string() + " in it"
                });
            }
            for (const auto& hit : (*graph_).referenced_by(key)) {
                if (hit.plugin == loaded->plugin.key || removed.contains(hit.source)) continue;
                return std::unexpected(Error{
                    "CellReferenced",
                    "Cannot delete " + cellText + ": " + hit.source.to_string() + " in " +
                        std::string(hit.plugin.filename()) + " refers to " + key.to_string()
                });
            }
        }

        auto mutated = loaded->plugin;
        const auto result = fo4::forms::delete_plugin_cell(mutated, cell);
        stagePluginMutationLocked(*loaded, std::move(mutated));
        return nlohmann::json(nlohmann::json{
            {"ok", true},
            {"plugin", pluginName},
            {"formKey", cellText},
            {"references", result.references},
            {"navmeshes", result.navmeshes}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellDeleteFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
