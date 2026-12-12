#pragma once

#include <string_view>

#include <nlohmann/json.hpp>

#include <fo4ide/assets/TextureResolver.hpp>
#include <fo4ide/core/Result.hpp>
#include <fo4ide/plugin/IPluginBackend.hpp>
#include <fo4ide/rpc/RpcDispatcher.hpp>

namespace fo4ide::app {

class DiagnosticsTarget final : public rpc::Target {
public:
    DiagnosticsTarget(plugin::IPluginBackend& plugins, assets::TextureResolver& textures);

    Result<nlohmann::json> invoke(std::string_view method, const nlohmann::json& args) override;

private:
    Result<nlohmann::json> analyzeCrashLog(const nlohmann::json& args);

    plugin::IPluginBackend& plugins_;
    assets::TextureResolver& textures_;
};

}
