#include <fo4ide/app/DataFilesTarget.hpp>

#include <cstddef>
#include <exception>
#include <string>
#include <utility>
#include <vector>

#include <fo4/archive/assets.hpp>
#include <fo4/io/path_text.hpp>

#include "ServiceTargetSupport.hpp"

namespace fo4ide::app {

namespace {

std::string jsonText(const nlohmann::json& document) {
    return document.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::vector<std::string> extensionsArgument(const nlohmann::json* value) {
    if (value == nullptr || value->is_null()) return {};
    if (value->is_string()) return assets::parseExtensionList(value->get<std::string>());
    std::string joined;
    if (value->is_array()) {
        for (const auto& item : *value) {
            if (!item.is_string()) continue;
            if (!joined.empty()) joined.push_back(',');
            joined += item.get<std::string>();
        }
    }
    return assets::parseExtensionList(joined);
}

std::size_t countField(const nlohmann::json& row, const char* key, std::size_t fallback) {
    const auto found = row.find(key);
    if (found == row.end() || !found->is_number_integer()) return fallback;
    const auto value = found->get<long long>();
    return value < 0 ? fallback : static_cast<std::size_t>(value);
}

std::string textField(const nlohmann::json& row, const char* key) {
    const auto found = row.find(key);
    return found != row.end() && found->is_string() ? found->get<std::string>() : std::string{};
}

nlohmann::json snapshotFacts(const assets::DataAssetSnapshot& snapshot) {
    const auto roots = snapshot.resolver ? snapshot.resolver->roots().size() : 0;
    const auto archives = snapshot.resolver ? snapshot.resolver->archives().size() : 0;
    return {{"generation", snapshot.generation},
            {"entries", snapshot.entries.size()},
            {"roots", roots},
            {"archives", archives},
            {"noData", roots == 0 && archives == 0},
            {"buildMs", snapshot.buildTime.count()},
            {"namelessArchives", snapshot.namelessArchives}};
}

}  // namespace

DataFilesTarget::DataFilesTarget(std::shared_ptr<assets::DataAssetIndex> index, CacheDirSource cacheDir)
    : index_(std::move(index)), cacheDir_(std::move(cacheDir)) {}

Result<nlohmann::json> DataFilesTarget::invoke(std::string_view method, const nlohmann::json& args) {
    if (method == "Query") return query(args);
    if (method == "Materialize") return materialize(args);
    if (method == "Status") return status(false);
    if (method == "Refresh") return status(true);
    return std::unexpected(Error{"UnknownMethod", "Unknown dataFiles method: " + std::string(method)});
}

Result<nlohmann::json> DataFilesTarget::status(bool refresh) {
    try {
        const auto snapshot = index_->snapshot(refresh);
        return nlohmann::json(jsonText(snapshotFacts(*snapshot)));
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"DataIndexFailed", ex.what()});
    }
}

Result<nlohmann::json> DataFilesTarget::query(const nlohmann::json& args) {
    const nlohmann::json* rowPointer = support::argument(args, 0);
    if (args.is_object()) rowPointer = &args;
    if (rowPointer == nullptr || !rowPointer->is_object()) {
        return std::unexpected(Error{"QueryInvalid", "Query takes one object: {extensions, folder, text, provider, offset, limit}"});
    }
    const auto& row = *rowPointer;
    assets::DataAssetQuery request;
    const auto extensions = row.find("extensions");
    request.extensions = extensionsArgument(extensions == row.end() ? nullptr : &*extensions);
    request.folder = textField(row, "folder");
    request.text = textField(row, "text");
    request.provider = textField(row, "provider");
    request.offset = countField(row, "offset", 0);
    request.limit = countField(row, "limit", core::kDefaultPageLimit);
    const auto refresh = row.find("refresh");
    const bool wantRefresh = refresh != row.end() && refresh->is_boolean() && refresh->get<bool>();
    try {
        const auto snapshot = index_->snapshot(wantRefresh);
        const auto page = assets::queryDataAssets(*snapshot, request);
        auto reply = snapshotFacts(*snapshot);
        reply["total"] = page.total;
        reply["matched"] = page.matched;
        reply["offset"] = page.offset;
        reply["directFiles"] = page.directFiles;
        nlohmann::json folders = nlohmann::json::array();
        for (const auto& folder : page.folders) {
            folders.push_back({{"path", folder.path}, {"name", folder.name}, {"count", folder.count}});
        }
        reply["folders"] = std::move(folders);
        nlohmann::json providers = nlohmann::json::array();
        for (const auto& provider : page.providers) providers.push_back({{"name", provider.name}, {"count", provider.count}});
        reply["providers"] = std::move(providers);
        nlohmann::json items = nlohmann::json::array();
        for (const auto* entry : page.items) {
            const auto provider = entry->provider < snapshot->providers.size() ? snapshot->providers[entry->provider] : std::string{};
            const auto archive = entry->archived && entry->archive < snapshot->archiveNames.size() ? snapshot->archiveNames[entry->archive] : std::string{};
            items.push_back({{"path", entry->path}, {"provider", provider}, {"archive", archive}, {"size", entry->size}});
        }
        reply["items"] = std::move(items);
        return nlohmann::json(jsonText(reply));
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"DataIndexFailed", ex.what()});
    }
}

Result<nlohmann::json> DataFilesTarget::materialize(const nlohmann::json& args) {
    const auto path = support::stringArgument(args, 0);
    if (support::trim(path).empty()) {
        return std::unexpected(Error{"AssetPathMissing", "Give a data-relative path, for example meshes/clutter/rock01.nif"});
    }
    try {
        const auto snapshot = index_->snapshot(false);
        const auto opened = assets::materializeDataAsset(*snapshot, path, cacheDir_ ? cacheDir_() : std::filesystem::path{});
        return nlohmann::json(jsonText({{"path", opened.path},
                                        {"diskPath", fo4::io::utf8(opened.diskPath)},
                                        {"archived", opened.archived},
                                        {"provider", opened.provider},
                                        {"archive", opened.archive}}));
    } catch (const fo4::archive::AssetPathError& ex) {
        return std::unexpected(Error{"AssetPathInvalid", ex.what()});
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"AssetOpenFailed", ex.what()});
    }
}

}  // namespace fo4ide::app
