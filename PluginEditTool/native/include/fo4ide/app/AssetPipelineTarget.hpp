#pragma once

#include <fo4ide/archive/ArchiveService.hpp>
#include <fo4ide/assets/TextureResolver.hpp>
#include <fo4ide/plugin/IPluginBackend.hpp>
#include <fo4ide/rpc/RpcDispatcher.hpp>

namespace fo4ide::app {

class AssetPipelineTarget final : public rpc::Target {
public:
    AssetPipelineTarget(archive::ArchiveService& archives,
                        assets::TextureResolver& textures,
                        plugin::IPluginBackend& plugins);

    Result<nlohmann::json> invoke(std::string_view method,
                                  const nlohmann::json& args) override;

private:
    Result<nlohmann::json> collectPlugin(const nlohmann::json& args);
    Result<nlohmann::json> optimizeFolder(const nlohmann::json& args) const;

    archive::ArchiveService& archives_;
    assets::TextureResolver& textures_;
    plugin::IPluginBackend& plugins_;
};

}
