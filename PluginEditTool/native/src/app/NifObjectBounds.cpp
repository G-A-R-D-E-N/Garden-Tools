#include <fo4ide/app/ServiceTargets.hpp>
#include <fo4ide/assets/TextureResolver.hpp>

#include <cstddef>
#include <exception>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <fo4/archive/asset_scan.hpp>
#include <fo4/archive/assets.hpp>
#include <fo4/forms/object_bounds.hpp>
#include <fo4/nif/model_bounds.hpp>
#include <fo4/nif/nif.hpp>

#include "AssetResolverSupport.hpp"
#include "ServiceTargetSupport.hpp"

namespace fo4ide::app {

using namespace support;

namespace {

constexpr std::size_t k_max_rows = 2000;

struct ModelBounds {
    std::optional<fo4::forms::ObjectBounds> bounds;
    std::string path;
    std::string problem;
};

nlohmann::json boundsJson(const fo4::forms::ObjectBounds& bounds) {
    return nlohmann::json::array({bounds.min_x, bounds.min_y, bounds.min_z, bounds.max_x, bounds.max_y, bounds.max_z});
}

ModelBounds measure(const fo4::archive::AssetResolver& resolver, const std::string& model) {
    std::vector<std::string> candidates;
    try {
        candidates = fo4::archive::asset_path_candidates(model);
    } catch (const std::exception&) {
        return {std::nullopt, model, "The model path is not a usable Data path"};
    }
    for (auto at = candidates.rbegin(); at != candidates.rend(); ++at) {
        const auto location = resolver.locate(*at);
        if (!location) continue;
        try {
            const auto bytes = resolver.read(*location);
            const auto nif = fo4::nif::read_nif(bytes);
            const auto bounds = fo4::nif::model_object_bounds(nif);
            if (!bounds) return {std::nullopt, *at, "The model has no geometry"};
            return {bounds, *at, {}};
        } catch (const std::exception& error) {
            return {std::nullopt, *at, std::string("The model could not be read: ") + error.what()};
        }
    }
    return {std::nullopt, candidates.back(), "The model was not found in the loose files or archives"};
}

bool sameBounds(const nlohmann::json& stored, const fo4::forms::ObjectBounds& computed) {
    return stored.is_array() && stored == boundsJson(computed);
}

}  // namespace

Result<nlohmann::json> NifTarget::recalculateObjectBounds(const nlohmann::json& args) {
    const auto pluginName = stringArgument(args, 0);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    const auto* keyArgument = argument(args, 1);
    const nlohmann::json keys = keyArgument != nullptr ? *keyArgument : nlohmann::json::array();
    const bool apply = boolArgument(args, 2);

    auto targets = plugins_.invokeBackend("GetObjectBoundsTargets", nlohmann::json::array({pluginName, keys}));
    if (!targets) return std::unexpected(targets.error());

    try {
        const auto folderText = targets->at("pluginDirectory").get<std::string>();
        const std::filesystem::path pluginDirectory(std::u8string(folderText.begin(), folderText.end()));
        const auto base = textures_.assetResolver();
        const auto assets = extendResolverWithPlugin(base, pluginDirectory, targets->at("plugin").get<std::string>(), false);

        std::map<std::string, ModelBounds> measured;
        nlohmann::json changed = nlohmann::json::array();
        nlohmann::json skipped = targets->at("skipped");
        nlohmann::json writes = nlohmann::json::array();
        std::size_t unchanged = 0;
        std::size_t changedCount = 0;
        std::size_t skippedCount = skipped.size();
        for (const auto& target : targets->at("targets")) {
            const auto model = target.at("model").get<std::string>();
            auto found = measured.find(model);
            if (found == measured.end()) found = measured.emplace(model, measure(*assets.resolver, model)).first;
            const auto& result = found->second;
            if (!result.bounds) {
                ++skippedCount;
                if (skipped.size() < k_max_rows) {
                    skipped.push_back({{"formKey", target.at("formKey")}, {"editorId", target.at("editorId")},
                                       {"model", result.path}, {"reason", result.problem}});
                }
                continue;
            }
            if (sameBounds(target.at("bounds"), *result.bounds)) {
                ++unchanged;
                continue;
            }
            ++changedCount;
            writes.push_back({{"formKey", target.at("formKey")}, {"bounds", boundsJson(*result.bounds)}});
            if (changed.size() < k_max_rows) {
                changed.push_back({{"formKey", target.at("formKey")}, {"editorId", target.at("editorId")},
                                   {"signature", target.at("signature")}, {"model", result.path},
                                   {"before", target.at("bounds")}, {"after", boundsJson(*result.bounds)}});
            }
        }

        nlohmann::json report{{"plugin", targets->at("plugin")},
                              {"applied", false},
                              {"changedCount", changedCount},
                              {"unchanged", unchanged},
                              {"skippedCount", skippedCount},
                              {"changed", std::move(changed)},
                              {"skipped", std::move(skipped)},
                              {"truncated", changedCount > k_max_rows || skippedCount > k_max_rows},
                              {"skippedArchives", assets.skippedArchives}};
        if (base->roots().empty() && base->archives().empty()) {
            report["note"] = "No data roots are known; only the plugin's own folder was searched. Load a modlist or set a Data folder.";
        }
        if (apply && !writes.empty()) {
            auto written = plugins_.invokeBackend("SetObjectBounds", nlohmann::json::array({pluginName, std::move(writes)}));
            if (!written) return std::unexpected(written.error());
            report["applied"] = true;
            report["written"] = written->at("written");
        }
        return report;
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"ObjectBoundsFailed", ex.what()});
    }
}

}  // namespace fo4ide::app
