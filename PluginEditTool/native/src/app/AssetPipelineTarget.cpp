#include <fo4ide/app/AssetPipelineTarget.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fo4/asset_pipeline/asset_collect.hpp>
#include <fo4/asset_pipeline/asset_optimize.hpp>
#include <fo4/asset_pipeline/script_assets.hpp>
#include <fo4/io/path_text.hpp>

#include "AssetResolverSupport.hpp"
#include "ServiceTargetSupport.hpp"

namespace fo4ide::app {

using namespace support;

namespace {

constexpr int k_default_rows = 200;
constexpr int k_max_rows = 5000;
constexpr std::size_t k_records_per_row = 5;

std::filesystem::path pathFromText(const std::string& text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

bool isTexture(const std::string& dataPath) {
    return toLower(dataPath).ends_with(".dds");
}

struct CappedRows {
    explicit CappedRows(std::size_t cap) : limit(cap) {}

    nlohmann::json rows = nlohmann::json::array();
    std::size_t total{0};
    std::size_t limit;

    void add(nlohmann::json row) {
        ++total;
        if (rows.size() < limit) rows.push_back(std::move(row));
    }
    bool truncated() const { return total > rows.size(); }
};

}

AssetPipelineTarget::AssetPipelineTarget(archive::ArchiveService& archives,
                                         assets::TextureResolver& textures,
                                         plugin::IPluginBackend& plugins)
    : archives_(archives), textures_(textures), plugins_(plugins) {}

Result<nlohmann::json> AssetPipelineTarget::invoke(std::string_view method, const nlohmann::json& args) {
    if (method == "CollectPlugin") return collectPlugin(args);
    if (method == "OptimizeFolder") return optimizeFolder(args);
    return std::unexpected(Error{"UnknownMethod", "Unknown assetPipeline method: " + std::string(method)});
}

Result<nlohmann::json> AssetPipelineTarget::collectPlugin(const nlohmann::json& args) {
    const auto pluginName = stringField(args, 0, "plugin");
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    const auto outputDir = stringField(args, 1, "output_dir");
    const auto modNameArgument = stringField(args, 2, "mod_name");
    const bool apply = boolField(args, 3, "apply");
    const bool includeOtherRoots = boolField(args, 4, "include_other_roots");
    const auto limit = static_cast<std::size_t>(std::clamp(intField(args, 5, "limit", k_default_rows), 1, k_max_rows));
    if (apply && outputDir.empty()) {
        return std::unexpected(Error{"OutputMissing", "Choose an output folder before packing"});
    }

    auto collected = plugins_.invokeBackend("CollectAssetReferences", nlohmann::json::array({pluginName, true}));
    if (!collected) return std::unexpected(collected.error());

    try {
        const auto folder = pathFromText(collected->at("pluginDirectory").get<std::string>());
        if (folder.empty() && !includeOtherRoots) {
            return std::unexpected(Error{"PluginFolderUnknown",
                                         "The plugin has no folder on disk, so its own files cannot be told apart; "
                                         "set include_other_roots to pack every loose file that resolves"});
        }
        const auto resolvedName = collected->at("plugin").get<std::string>();
        const auto base = textures_.assetResolver();
        const bool noDataRoots = base->roots().empty() && base->archives().empty();
        const auto extended = extendResolverWithPlugin(base, folder, resolvedName, true);

        std::vector<std::string> paths;
        std::unordered_map<std::string, const nlohmann::json*> records;
        for (const auto& asset : collected->at("assets")) {
            const auto& path = paths.emplace_back(asset.at("path").get<std::string>());
            records.emplace(path, &asset.at("records"));
        }
        fo4::archive::AssetCollectOptions options;
        if (!includeOtherRoots) options.scope_root = folder;
        options.folders.push_back(fo4::archive::plugin_voice_folder(resolvedName));
        const auto collection = fo4::archive::collect_assets(paths, *extended.resolver, options);

        CappedRows missing{limit};
        CappedRows unpackable{limit};
        CappedRows unusable{limit};
        CappedRows outside{limit};
        std::array<std::size_t, 5> perFate{};
        std::size_t discovered = 0;
        std::size_t scripts = 0;
        std::size_t voiceFiles = 0;
        const auto voicePrefix = options.folders.front() + "/";
        std::size_t mainEntries = 0;
        std::size_t textureEntries = 0;
        std::vector<archive::ModExportAsset> toPack;
        for (const auto& asset : collection.assets) {
            ++perFate[static_cast<std::size_t>(asset.fate)];
            if (asset.discovered) ++discovered;
            if (asset.data_path.ends_with(".pex")) ++scripts;
            if (asset.data_path.starts_with(voicePrefix)) ++voiceFiles;
            if (asset.packable()) {
                (isTexture(asset.data_path) ? textureEntries : mainEntries) += 1;
                toPack.push_back({asset.location.loose_path, asset.data_path});
                continue;
            }
            using fo4::archive::AssetFate;
            if (asset.fate == AssetFate::missing) {
                nlohmann::json shown = nlohmann::json::array();
                std::size_t count = 0;
                if (const auto found = records.find(asset.path); found != records.end()) {
                    count = found->second->size();
                    for (std::size_t index = 0; index < count && index < k_records_per_row; ++index) {
                        shown.push_back((*found->second)[index]);
                    }
                }
                missing.add({{"path", asset.data_path}, {"records", std::move(shown)}, {"recordCount", count},
                             {"discovered", asset.discovered}});
            } else if (asset.fate == AssetFate::unpackable) {
                unpackable.add({{"path", asset.data_path}, {"reason", asset.detail}});
            } else if (asset.fate == AssetFate::unusable) {
                unusable.add(asset.path);
            } else if (asset.fate == AssetFate::loose) {
                outside.add({{"path", asset.data_path}, {"source", fo4::io::utf8(asset.location.loose_path)}});
            }
        }

        auto warnings = collection.warnings;
        for (const auto& warning : collected->value("scriptWarnings", nlohmann::json::array())) {
            warnings.push_back(warning.get<std::string>());
        }
        auto modName = modNameArgument;
        if (modName.empty()) modName = fo4::io::utf8(pathFromText(resolvedName).stem());
        const auto count = [&](fo4::archive::AssetFate fate) { return perFate[static_cast<std::size_t>(fate)]; };
        nlohmann::json report{
            {"plugin", resolvedName},
            {"nativeRecords", collected->at("nativeRecords")},
            {"referenced", paths.size()},
            {"total", collection.assets.size()},
            {"discovered", discovered},
            {"scripts", scripts},
            {"voiceFiles", voiceFiles},
            {"packable", toPack.size()},
            {"loose", count(fo4::archive::AssetFate::loose)},
            {"archive", count(fo4::archive::AssetFate::archive)},
            {"missing", missing.total},
            {"unpackable", unpackable.total},
            {"unusable", unusable.total},
            {"outsidePluginFolder", outside.total},
            {"truncated", missing.truncated() || unpackable.truncated() || unusable.truncated() || outside.truncated()},
            {"missingAssets", std::move(missing.rows)},
            {"unpackableAssets", std::move(unpackable.rows)},
            {"unusablePaths", std::move(unusable.rows)},
            {"outsideAssets", std::move(outside.rows)},
            {"warnings", warnings},
            {"skippedArchives", extended.skippedArchives},
            {"modName", modName},
            {"mainArchive", {{"name", modName + " - Main.ba2"}, {"entries", mainEntries}}},
            {"textureArchive", {{"name", modName + " - Textures.ba2"}, {"entries", textureEntries}}},
            {"applied", apply}};
        if (noDataRoots) {
            report["note"] = "No data roots are known; only the plugin's own folder was searched, so assets served by "
                             "the game or other mods are listed as missing. Load a modlist or set a Data folder.";
        }
        if (!apply) return report;

        if (toPack.empty()) {
            report["exported"] = false;
            report["exportSkipped"] = "No loose asset inside the plugin folder can be packed";
            return report;
        }
        archive::ModExportRequest request;
        request.modName = modName;
        request.outputDir = pathFromText(outputDir);
        request.assets = std::move(toPack);
        auto exported = archives_.exportMod(request);
        if (!exported) return std::unexpected(exported.error());
        report["exported"] = true;
        report["export"] = std::move(*exported);
        return report;
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"AssetCollectFailed", ex.what()});
    }
}

Result<nlohmann::json> AssetPipelineTarget::optimizeFolder(const nlohmann::json& args) const {
    const auto input = stringField(args, 0, "input_dir");
    const auto output = stringField(args, 1, "output_dir");
    if (input.empty()) return std::unexpected(Error{"InputMissing", "Choose a folder to optimize"});
    if (output.empty()) return std::unexpected(Error{"OutputMissing", "Choose an output folder; files are never changed in place"});
    fo4::archive::OptimizeOptions options;
    options.nif = boolField(args, 2, "nif", true);
    options.dds = boolField(args, 3, "dds", true);
    options.apply = boolField(args, 4, "apply");
    options.compress_textures = boolField(args, 6, "compress_textures");
    const auto limit = static_cast<std::size_t>(std::clamp(intField(args, 5, "limit", k_default_rows), 1, k_max_rows));
    if (!options.nif && !options.dds) return std::unexpected(Error{"NothingSelected", "Enable nif or dds"});

    try {
        const auto report = fo4::archive::optimize_folder(pathFromText(input), pathFromText(output), options);
        using fo4::archive::OptimizeAction;
        std::array<std::size_t, 6> perAction{};
        CappedRows rows{limit};
        for (const auto& item : report.items) {
            ++perAction[static_cast<std::size_t>(item.action)];
            if (item.action == OptimizeAction::unchanged && item.checks.empty()) continue;
            rows.add({{"path", item.path},
                      {"kind", item.kind},
                      {"action", std::string(fo4::archive::optimize_action_name(item.action))},
                      {"detail", item.detail},
                      {"checks", item.checks},
                      {"written", item.written}});
        }
        const auto count = [&](OptimizeAction action) { return perAction[static_cast<std::size_t>(action)]; };
        return nlohmann::json{{"input", input},
                              {"output", output},
                              {"applied", options.apply},
                              {"nifFiles", report.nif_files},
                              {"ddsFiles", report.dds_files},
                              {"changed", report.changed},
                              {"written", report.written},
                              {"unchanged", count(OptimizeAction::unchanged)},
                              {"fixed", count(OptimizeAction::fixed)},
                              {"generatedMips", count(OptimizeAction::generated_mips)},
                              {"converted", count(OptimizeAction::converted)},
                              {"needsMips", count(OptimizeAction::needs_mips)},
                              {"failed", count(OptimizeAction::failed)},
                              {"truncated", rows.truncated()},
                              {"warnings", report.warnings},
                              {"items", std::move(rows.rows)}};
    } catch (const std::invalid_argument& ex) {
        return std::unexpected(Error{"OptimizeInvalid", ex.what()});
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"OptimizeFailed", ex.what()});
    }
}

}
