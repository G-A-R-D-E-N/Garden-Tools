#pragma once

#include <filesystem>
#include <functional>

#include <fo4ide/platform/PlatformServices.hpp>
#include <fo4ide/rpc/RpcDispatcher.hpp>

namespace fo4ide::app {

class PatcherIniTarget final : public rpc::Target {
public:
    using DataDirectoryProvider = std::function<std::filesystem::path()>;

    PatcherIniTarget(platform::Services& platform, DataDirectoryProvider dataDirectory);

    Result<nlohmann::json> invoke(std::string_view method,
                                  const nlohmann::json& args) override;

private:
    platform::Services& platform_;
    DataDirectoryProvider dataDirectory_;
};

}
