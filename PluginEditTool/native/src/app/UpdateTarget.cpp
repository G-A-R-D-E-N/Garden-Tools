#include <fo4ide/app/UpdateTarget.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "ServiceTargetSupport.hpp"

namespace fo4ide::app {
namespace {

std::optional<nlohmann::json> parsePluginRows(const nlohmann::json& raw) {
    if (raw.is_array()) return raw;
    if (!raw.is_string()) return std::nullopt;
    try {
        auto parsed = nlohmann::json::parse(raw.get<std::string>());
        if (parsed.is_array()) return parsed;
    } catch (const std::exception&) {
        return std::nullopt;
    }
    return std::nullopt;
}

}  // namespace

UpdateTarget::UpdateTarget(UpdateService& service, plugin::IPluginBackend* plugins)
    : service_(service), plugins_(plugins) {}

Result<void> UpdateTarget::checkPendingPluginEdits(bool force) const {
    if (force || plugins_ == nullptr || !plugins_->capabilities().available) return {};
    auto raw = plugins_->invoke("appInterop.GetPlugins", nlohmann::json::array());
    if (!raw) return std::unexpected(raw.error());
    auto rows = parsePluginRows(*raw);
    if (!rows) return {};

    std::string pendingList;
    for (const auto& row : *rows) {
        if (!row.is_object() || !row.value("Pending", false)) continue;
        auto name = row.value("Key", std::string{});
        if (name.empty()) name = row.value("Name", std::string{});
        if (name.empty()) continue;
        if (!pendingList.empty()) pendingList += ", ";
        pendingList += name;
    }
    if (pendingList.empty()) return {};
    return std::unexpected(Error{
        "PluginHasPendingChanges",
        "Unsaved plugin edits would be lost on restart; save them first or confirm to continue: " + pendingList
    });
}

Result<nlohmann::json> UpdateTarget::invoke(std::string_view method, const nlohmann::json& args) {
    if (method == "GetInstalledInfo") {
        const auto info = service_.installedBuildInfo();
        return nlohmann::json{
            {"currentVersion", info.version},
            {"currentCommit", info.commit},
            {"radicleAbi", info.radicleAbi},
        }.dump();
    }
    if (method == "CheckForUpdates") {
        const auto repoOverride = support::stringField(args, 0, "repository");
        auto result = service_.checkForUpdates(repoOverride);
        if (!result) return std::unexpected(result.error());
        return result->toJson().dump();
    }
    if (method == "DownloadAndVerifyUpdate") {
        const auto assetUrl = support::stringField(args, 0, "assetUrl");
        const auto metadataUrl = support::stringField(args, 1, "metadataUrl");
        auto result = service_.downloadAndVerifyUpdate(assetUrl, metadataUrl);
        if (!result) return std::unexpected(result.error());
        return result->toJson().dump();
    }
    if (method == "ApplyUpdateAndRestart") {
        const auto stagedZipPath = support::stringField(args, 0, "stagedZipPath");
        const bool force = support::boolField(args, 1, "force", false);
        if (auto clean = checkPendingPluginEdits(force); !clean) return std::unexpected(clean.error());
        auto result = service_.applyUpdateAndRestart(std::filesystem::path(stagedZipPath));
        if (!result) return std::unexpected(result.error());
        return result->toJson().dump();
    }
    return std::unexpected(Error{"UnknownMethod", "Unknown updater RPC method: " + std::string(method)});
}

}  // namespace fo4ide::app
