#pragma once

#include <string_view>

#include <nlohmann/json.hpp>

#include <fo4ide/core/Result.hpp>
#include <fo4ide/plugin/IPluginBackend.hpp>
#include <fo4ide/rpc/RpcDispatcher.hpp>

namespace fo4ide::app {

class PapyrusLogTarget final : public rpc::Target {
public:
    explicit PapyrusLogTarget(plugin::IPluginBackend& plugins);

    Result<nlohmann::json> invoke(std::string_view method, const nlohmann::json& args) override;

private:
    Result<nlohmann::json> analyzeLog(const nlohmann::json& args);

    plugin::IPluginBackend& plugins_;
};

}
