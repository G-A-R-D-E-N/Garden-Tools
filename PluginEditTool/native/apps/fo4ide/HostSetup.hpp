#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "McpAttachCounter.hpp"
#include "McpPathPolicy.hpp"

#include <fo4ide/app/AppInteropTarget.hpp>
#include <fo4ide/app/ServiceTargets.hpp>
#include <fo4ide/archive/ArchiveService.hpp>
#include <fo4ide/assets/TextureResolver.hpp>
#include <fo4ide/logging/Logger.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>
#include <fo4ide/rpc/RpcDispatcher.hpp>
#include <fo4ide/settings/Settings.hpp>
#include <fo4ide/tools/ToolLocator.hpp>

std::filesystem::path configDirectory();

std::filesystem::path webRootFromArgs(int argc, char** argv);

std::vector<std::filesystem::path> textureRootsForSettings(
    const fo4ide::settings::Settings& settings);

fo4ide::app::AutoRootResolver autoRootResolver(const fo4ide::tools::Locator& locator,
                                               std::shared_ptr<fo4ide::app::AppInteropTarget> mo2);

class AppTarget final : public fo4ide::rpc::Target {
public:
    AppTarget(fo4ide::plugin::IPluginBackend& plugins,
              fo4ide::archive::ArchiveService& archives);

    fo4ide::Result<nlohmann::json> invoke(std::string_view method,
                                           const nlohmann::json&) override;

private:
    fo4ide::plugin::IPluginBackend& plugins_;
    fo4ide::archive::ArchiveService& archives_;
    McpAttachCounter attaches_;
};

class RefreshingSettingsTarget final : public fo4ide::rpc::Target {
public:
    RefreshingSettingsTarget(fo4ide::settings::Store& store,
                             fo4ide::settings::SharedSettings& settings,
                             fo4ide::platform::Services& platform,
                             fo4ide::process::Runner& runner,
                             fo4ide::assets::TextureResolver& textures,
                             fo4ide::plugin::RadiclePluginBackend& plugins,
                             std::filesystem::path executablePath);

    fo4ide::Result<nlohmann::json> invoke(std::string_view method,
                                          const nlohmann::json& args) override;

private:
    fo4ide::app::SettingsTarget inner_;
    fo4ide::settings::SharedSettings& settings_;
    fo4ide::assets::TextureResolver& textures_;
    fo4ide::plugin::RadiclePluginBackend& plugins_;
};

class RefreshingAppInteropTarget final : public fo4ide::rpc::Target {
public:
    RefreshingAppInteropTarget(std::shared_ptr<fo4ide::app::AppInteropTarget> inner,
                               fo4ide::settings::SharedSettings& settings,
                               fo4ide::assets::TextureResolver& textures);

    fo4ide::Result<nlohmann::json> invoke(std::string_view method,
                                          const nlohmann::json& args) override;

private:
    std::shared_ptr<fo4ide::app::AppInteropTarget> inner_;
    fo4ide::settings::SharedSettings& settings_;
    fo4ide::assets::TextureResolver& textures_;
};

bool registerTarget(fo4ide::rpc::Dispatcher& rpc,
                    std::string name,
                    std::shared_ptr<fo4ide::rpc::Target> target,
                    const std::shared_ptr<spdlog::logger>& log);

#if defined(FO4IDE_HAS_HTTP)
std::string newAccessToken();
#endif
