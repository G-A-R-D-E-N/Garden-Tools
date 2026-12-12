#pragma once

#include <string_view>

#include <fo4ide/app/UpdateService.hpp>
#include <fo4ide/plugin/IPluginBackend.hpp>
#include <fo4ide/rpc/RpcDispatcher.hpp>

namespace fo4ide::app {

class UpdateTarget final : public rpc::Target {
public:
    UpdateTarget(UpdateService& service, plugin::IPluginBackend* plugins = nullptr);

    Result<nlohmann::json> invoke(std::string_view method,
                                  const nlohmann::json& args) override;

private:
    Result<void> checkPendingPluginEdits(bool force) const;

    UpdateService& service_;
    plugin::IPluginBackend* plugins_{nullptr};
};

}  // namespace fo4ide::app
