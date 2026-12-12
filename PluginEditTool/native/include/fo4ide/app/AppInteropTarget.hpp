#pragma once

#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include <fo4ide/mo2/Mo2Profile.hpp>
#include <fo4ide/platform/PlatformServices.hpp>
#include <fo4ide/plugin/IPluginBackend.hpp>
#include <fo4ide/rpc/RpcDispatcher.hpp>
#include <fo4ide/settings/Settings.hpp>

namespace fo4ide::app {

class AppInteropTarget final : public rpc::Target {
public:
    AppInteropTarget(settings::Store& store,
                     settings::SharedSettings& settings,
                     platform::Services& platform,
                     plugin::IPluginBackend& plugins);

    Result<nlohmann::json> invoke(std::string_view method,
                                  const nlohmann::json& args) override;

    std::optional<mo2::ProfileSnapshot> snapshot() const;

    using DataFolderResolver = std::function<Result<nlohmann::json>()>;
    void setDataFolderResolver(DataFolderResolver resolver);

private:
    enum class WatchKind { config, loadOrder };
    struct WatchedFile {
        std::filesystem::path path;
        std::filesystem::file_time_type stamp{};
        WatchKind kind{WatchKind::loadOrder};
    };

    Result<nlohmann::json> browseForMo2Folder();
    Result<nlohmann::json> openMo2Profile(const nlohmann::json& args);
    Result<nlohmann::json> loadEnvironment(const nlohmann::json& args);
    Result<nlohmann::json> loadDataFolder(const nlohmann::json& args);
    Result<nlohmann::json> getPlugins() const;
    Result<nlohmann::json> getMo2Status() const;
    Result<nlohmann::json> reloadMo2Profile(const nlohmann::json& args);
    Result<nlohmann::json> cancelLoad();
    Result<void> rejectPendingReloadUnlessDiscarded(bool discardPending) const;
    Result<void> loadProfile(const std::filesystem::path& instancePath, bool discardPending);
    Result<void> restoreLoadedProfile(const std::optional<mo2::ProfileSnapshot>& previous,
                                      const std::filesystem::path& previousRoot);
    Result<nlohmann::json> pluginOperation(std::string_view method,
                                           const nlohmann::json& args) const;

    nlohmann::json backendEnvironment(const mo2::ProfileSnapshot& snapshot,
                                      bool discardPending) const;
    std::filesystem::path newPluginRoot(const mo2::InstanceInfo& instance) const;
    nlohmann::json pendingPluginNames() const;
    std::vector<WatchedFile> captureWatchFiles(const mo2::ProfileSnapshot& snapshot) const;
    bool isSnapshotStale(const std::vector<WatchedFile>& files) const;
    bool isWatchKindStale(const std::vector<WatchedFile>& files, WatchKind kind) const;

    settings::Store& store_;
    settings::SharedSettings& settings_;
    platform::Services& platform_;
    plugin::IPluginBackend& plugins_;
    std::mutex profileLoadMutex_;
    std::atomic<bool> loadActive_{false};
    std::atomic<bool> loadCancelled_{false};
    mutable std::mutex mutex_;
    std::optional<mo2::ProfileSnapshot> snapshot_;
    std::filesystem::path trustedNewPluginRoot_;
    std::vector<WatchedFile> watchedFiles_;
    std::chrono::system_clock::time_point loadedAt_{};
    DataFolderResolver dataFolderResolver_;
};

}
