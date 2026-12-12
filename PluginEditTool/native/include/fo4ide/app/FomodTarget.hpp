#pragma once

#include <string_view>

#include <fo4ide/platform/PlatformServices.hpp>
#include <fo4ide/rpc/RpcDispatcher.hpp>

namespace fo4ide::app {

class FomodTarget final : public rpc::Target {
public:
    explicit FomodTarget(platform::Services& platform);

    Result<nlohmann::json> invoke(std::string_view method, const nlohmann::json& args) override;

private:
    platform::Services& platform_;
};

}
