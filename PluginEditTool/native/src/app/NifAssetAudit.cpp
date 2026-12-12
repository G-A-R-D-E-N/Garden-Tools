#include <fo4ide/app/ServiceTargets.hpp>
#include <fo4ide/assets/TextureResolver.hpp>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <fo4/archive/asset_scan.hpp>
#include <fo4/archive/assets.hpp>
#include <fo4/nif/lint/load_order_health.hpp>

#include "AssetResolverSupport.hpp"
#include "ServiceTargetSupport.hpp"

namespace fo4ide::app {

using namespace support;

namespace {

constexpr int k_default_missing_rows = 200;
constexpr int k_max_missing_rows = 5000;
constexpr std::size_t k_records_per_row = 5;

}

Result<nlohmann::json> NifTarget::auditAssetUsage(const nlohmann::json& args) {
    const auto pluginName = stringArgument(args, 0);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    const auto limit = static_cast<std::size_t>(
        std::clamp(intNumberArgument(args, 1, k_default_missing_rows), 1, k_max_missing_rows));

    auto collected = plugins_.invokeBackend("CollectAssetReferences", nlohmann::json::array({pluginName}));
    if (!collected) return std::unexpected(collected.error());

    try {
        const auto base = textures_.assetResolver();
        const auto folderText = collected->at("pluginDirectory").get<std::string>();
        const std::filesystem::path pluginDirectory(std::u8string(folderText.begin(), folderText.end()));
        const auto extended = extendResolverWithPlugin(base, pluginDirectory, collected->at("plugin").get<std::string>(), false);
        const auto& resolver = extended.resolver;
        const auto skippedArchives = extended.skippedArchives;

        std::size_t resolved = 0;
        std::size_t missing = 0;
        std::size_t unusable = 0;
        nlohmann::json missingRows = nlohmann::json::array();
        nlohmann::json unusableRows = nlohmann::json::array();
        for (const auto& asset : collected->at("assets")) {
            const auto path = asset.at("path").get<std::string>();
            std::vector<std::string> candidates;
            try {
                candidates = fo4::archive::asset_path_candidates(path);
            } catch (const fo4::archive::AssetPathError&) {
                ++unusable;
                if (unusableRows.size() < limit) unusableRows.push_back(path);
                continue;
            }
            const bool found = std::any_of(candidates.begin(), candidates.end(), [&](const std::string& candidate) {
                return resolver->locate(candidate).has_value();
            });
            if (found) {
                ++resolved;
                continue;
            }
            ++missing;
            if (missingRows.size() >= limit) continue;
            const auto& records = asset.at("records");
            nlohmann::json shown = nlohmann::json::array();
            for (std::size_t index = 0; index < records.size() && index < k_records_per_row; ++index) {
                shown.push_back(records[index]);
            }
            missingRows.push_back({{"path", candidates.back()}, {"records", std::move(shown)},
                                   {"recordCount", records.size()}});
        }

        nlohmann::json report{{"plugin", collected->at("plugin")},
                              {"nativeRecords", collected->at("nativeRecords")},
                              {"referenced", collected->at("assets").size()},
                              {"resolved", resolved},
                              {"missing", missing},
                              {"unusable", unusable},
                              {"truncated", missing > missingRows.size() || unusable > unusableRows.size()},
                              {"missingAssets", std::move(missingRows)},
                              {"unusablePaths", std::move(unusableRows)},
                              {"skippedArchives", skippedArchives}};
        if (base->roots().empty() && base->archives().empty()) {
            report["note"] = "No data roots are known; only the plugin's own folder was searched, so assets served by "
                             "the game or other mods are listed as missing. Load a modlist or set a Data folder.";
        }
        return report;
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"AssetAuditFailed", ex.what()});
    }
}

Result<nlohmann::json> NifTarget::loadOrderReport(const nlohmann::json& args) {
    fo4::nif::HealthOptions options;
    for (std::size_t index = 0; index < 5; ++index) {
        if (intNumberArgument(args, index, 0) < 0) {
            return std::unexpected(Error{"InvalidLimit", "Limits must be zero (no limit set) or more"});
        }
    }
    const auto limit = [&](std::size_t index, std::size_t fallback) {
        const auto value = intNumberArgument(args, index, static_cast<int>(fallback));
        return static_cast<std::size_t>(std::max(value, 0));
    };
    options.limits.full_plugins = limit(0, options.limits.full_plugins);
    options.limits.light_plugins = limit(1, options.limits.light_plugins);
    options.limits.ba2_archives = limit(2, options.limits.ba2_archives);
    options.max_nifs_per_plugin = limit(3, options.max_nifs_per_plugin);
    options.max_dds_per_plugin = limit(4, options.max_dds_per_plugin);
    reportDone_.store(0, std::memory_order_relaxed);
    reportTotal_.store(0, std::memory_order_relaxed);
    options.progress = [this](std::size_t done, std::size_t total) {
        reportTotal_.store(total, std::memory_order_relaxed);
        reportDone_.store(done, std::memory_order_relaxed);
    };

    auto collected = plugins_.invokeBackend("CollectLoadOrderReportInputs", nlohmann::json::array());
    if (!collected) return std::unexpected(collected.error());
    if (!collected->contains("plugins") || collected->at("plugins").empty()) {
        return std::unexpected(Error{"NoPluginsLoaded", "Load a load order before running the load order report"});
    }

    try {
        std::vector<fo4::nif::HealthPluginInput> inputs;
        std::vector<std::pair<std::filesystem::path, std::vector<std::string>>> folders;
        for (const auto& row : collected->at("plugins")) {
            fo4::nif::HealthPluginInput input;
            input.name = row.at("name").get<std::string>();
            input.light = row.at("light").get<bool>();
            input.masters = row.at("masters").get<std::vector<std::string>>();
            input.asset_paths = row.at("assets").get<std::vector<std::string>>();
            const auto folderText = row.at("pluginDirectory").get<std::string>();
            if (!folderText.empty()) {
                const std::filesystem::path folder(std::u8string(folderText.begin(), folderText.end()));
                auto slot = std::find_if(folders.begin(), folders.end(), [&](const auto& entry) { return entry.first == folder; });
                if (slot == folders.end()) slot = folders.insert(folders.end(), {folder, {}});
                slot->second.push_back(input.name);
            }
            inputs.push_back(std::move(input));
        }

        const auto base = textures_.assetResolver();
        std::shared_ptr<const fo4::archive::AssetResolver> resolver = base;
        std::vector<fo4::archive::ArchiveFailure> failures;
        auto roots = base->roots();
        std::vector<std::filesystem::path> archives;
        for (const auto& archive : base->archives()) archives.push_back(archive.path());
        const bool baseHasData = !base->roots().empty() || !base->archives().empty();
        bool extended = false;
        for (const auto& [folder, names] : folders) {
            if (!baseHasData) break;
            if (isRoot(base->roots(), folder)) continue;
            extended = true;
            roots.push_back(folder);
            for (auto& archive : fo4::archive::archive_load_order(folder, {}, names)) archives.push_back(std::move(archive));
        }
        if (extended) {
            auto opened = fo4::archive::AssetResolver::open_roots(roots, archives, fo4::archive::ArchiveFailurePolicy::skip);
            failures = std::move(opened.failures);
            resolver = std::make_shared<const fo4::archive::AssetResolver>(std::move(opened.resolver));
        }

        const auto report = fo4::nif::build_load_order_report(inputs, *resolver, options);
        nlohmann::json rows = nlohmann::json::array();
        for (const auto& row : report.rows) {
            rows.push_back({{"severity", std::string(fo4::nif::health_severity_name(row.severity))},
                            {"code", row.code},
                            {"plugin", row.plugin},
                            {"message", row.message},
                            {"count", row.count},
                            {"examples", row.examples}});
        }
        return nlohmann::json(nlohmann::json{{"counts",
                               {{"fullPlugins", report.counts.full_plugins},
                                {"lightPlugins", report.counts.light_plugins},
                                {"ba2Archives", report.counts.ba2_archives}}},
                              {"limits",
                               {{"fullPlugins", report.limits.full_plugins},
                                {"lightPlugins", report.limits.light_plugins},
                                {"ba2Archives", report.limits.ba2_archives}}},
                              {"checksPerPlugin",
                               {{"models", options.max_nifs_per_plugin}, {"textures", options.max_dds_per_plugin}}},
                              {"errors", report.errors},
                              {"warnings", report.warnings},
                              {"infos", report.infos},
                              {"skippedArchives", failures.size()},
                              {"rows", std::move(rows)}}.dump());
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"LoadOrderReportFailed", ex.what()});
    }
}

}
