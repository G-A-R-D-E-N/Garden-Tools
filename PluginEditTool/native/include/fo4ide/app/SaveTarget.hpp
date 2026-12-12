#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <fo4ide/platform/PlatformServices.hpp>
#include <fo4ide/rpc/RpcDispatcher.hpp>

namespace fo4ide::app {

using LoadOrderProvider = std::function<std::vector<std::string>()>;
using RunningProcessProbe = std::function<std::vector<std::string>()>;

class SaveTarget final : public rpc::Target {
public:
    SaveTarget(platform::Services& platform,
               LoadOrderProvider loadOrderProvider,
               RunningProcessProbe runningProcesses = {});

    Result<nlohmann::json> invoke(std::string_view method,
                                  const nlohmann::json& args) override;

private:
    Result<nlohmann::json> browseForSave(const nlohmann::json& args) const;
    Result<nlohmann::json> analyzeSave(const nlohmann::json& args) const;
    Result<nlohmann::json> previewClean(const nlohmann::json& args) const;
    Result<nlohmann::json> applyClean(const nlohmann::json& args) const;

    std::vector<std::string> resolveActiveLoadOrder(const nlohmann::json* overrideArray) const;

    platform::Services& platform_;
    LoadOrderProvider loadOrderProvider_;
    RunningProcessProbe runningProcesses_;
};

}  // namespace fo4ide::app
