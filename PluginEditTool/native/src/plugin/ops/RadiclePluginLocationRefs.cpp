#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include <exception>
#include <string>
#include <utility>
#include <vector>

#include "../common/RadiclePluginSupport.hpp"

#include <fo4/environment/environment.hpp>
#include <fo4/patch/location_refs.hpp>

namespace fo4ide::plugin {

Result<nlohmann::json> RadiclePluginBackend::rebuildLocationRefs(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    if (const auto guard = writeGuard(*loaded)) return std::unexpected(*guard);

    std::vector<const fo4::Plugin*> order;
    for (const auto& master : loaded->plugin.header.masters) {
        bool found = false;
        for (const auto& candidate : plugins_) {
            if (candidate.plugin.key == master.key) found = true;
        }
        if (!found) {
            return std::unexpected(Error{"MasterNotLoaded",
                "Load " + std::string(master.key.filename()) + " before rebuilding the location data of " + pluginName});
        }
    }
    for (const auto& candidate : plugins_) {
        if (&candidate == loaded) continue;
        for (const auto& master : loaded->plugin.header.masters) {
            if (candidate.plugin.key == master.key) order.push_back(&candidate.plugin);
        }
    }
    order.push_back(&loaded->plugin);

    auto mutated = loaded->plugin;
    fo4::patch::LocationRefsResult result;
    try {
        const auto environment = fo4::env::Environment::borrow(order);
        result = fo4::patch::rebuild_location_refs(environment, mutated);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"LocationRefsRebuildFailed", error.what()});
    }
    if (result.counts.locations_written != 0) stagePluginMutationLocked(*loaded, std::move(mutated));

    nlohmann::json locations = nlohmann::json::array();
    for (const auto& key : result.locations) locations.push_back(key.to_string());
    return nlohmann::json{
        {"locations", std::move(locations)},
        {"overridesCreated", result.counts.overrides_created},
        {"persistent", result.counts.persistent},
        {"special", result.counts.special},
        {"unique", result.counts.unique},
        {"removed", result.counts.removed},
        {"cells", result.counts.cells}};
}

}  // namespace fo4ide::plugin
