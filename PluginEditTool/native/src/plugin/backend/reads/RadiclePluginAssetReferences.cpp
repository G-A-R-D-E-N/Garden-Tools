#include "../../common/RadiclePluginSupport.hpp"

#include <cstddef>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <fo4/archive/asset_scan.hpp>
#include <fo4/asset_pipeline/script_assets.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/plugin_core/visit.hpp>
#include <fo4/core/formid.hpp>
#include <fo4/core/signature.hpp>

namespace fo4ide::plugin {

namespace {

std::string utf8String(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

}

Result<nlohmann::json> RadiclePluginBackend::collectAssetReferences(
    const nlohmann::json& arguments) const {
    const auto name = support::stringArgument(arguments, 0);
    if (name.empty()) {
        return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    }

    OpLock lock(*this, OpLock::Mode::Read);
    const auto* loaded = findPlugin(name);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + name});
    }

    constexpr auto k_tes4 = fo4::Signature::from_string("TES4");
    std::size_t nativeRecords = 0;
    for (const auto* record : fo4::collect_records(loaded->plugin)) {
        if (record->header.signature == k_tes4 || record->form_key.owner() != loaded->plugin.key) continue;
        ++nativeRecords;
    }

    std::map<std::string, std::vector<std::string>> byPath;
    for (const auto& reference : fo4::archive::collect_asset_references(loaded->plugin)) {
        byPath[reference.path].push_back(reference.record.to_string());
    }
    nlohmann::json scriptWarnings = nlohmann::json::array();
    if (support::boolArgument(arguments, 1, false)) {
        auto scan = fo4::archive::collect_script_references(loaded->plugin);
        for (const auto& reference : scan.references) {
            byPath[reference.path].push_back(reference.record.to_string());
        }
        for (auto& warning : scan.warnings) scriptWarnings.push_back(std::move(warning));
    }
    nlohmann::json assets = nlohmann::json::array();
    for (auto& [path, records] : byPath) {
        assets.push_back({{"path", path}, {"records", std::move(records)}});
    }
    return nlohmann::json{{"plugin", std::string(loaded->plugin.key.filename())},
                          {"pluginDirectory", utf8String(loaded->path.parent_path())},
                          {"nativeRecords", nativeRecords},
                          {"assets", std::move(assets)},
                          {"scriptWarnings", std::move(scriptWarnings)}};
}

Result<nlohmann::json> RadiclePluginBackend::collectLoadOrderReportInputs() const {
    OpLock lock(*this, OpLock::Mode::Read);
    nlohmann::json rows = nlohmann::json::array();
    for (const auto& loaded : plugins_) {
        nlohmann::json masters = nlohmann::json::array();
        for (const auto& master : loaded.plugin.header.masters) masters.push_back(std::string(master.key.filename()));
        std::set<std::string> paths;
        for (const auto& reference : fo4::archive::collect_asset_references(loaded.plugin)) {
            paths.insert(reference.path);
        }
        rows.push_back({{"name", std::string(loaded.plugin.key.filename())},
                        {"light", fo4::classify_plugin_kind(loaded.plugin.header.tes4_flags, loaded.plugin.key) ==
                                      fo4::PluginKind::light},
                        {"masters", std::move(masters)},
                        {"pluginDirectory", utf8String(loaded.path.parent_path())},
                        {"assets", std::vector<std::string>(paths.begin(), paths.end())}});
    }
    return nlohmann::json{{"plugins", std::move(rows)}};
}

}
