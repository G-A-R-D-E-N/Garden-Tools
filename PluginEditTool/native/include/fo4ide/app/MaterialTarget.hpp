#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <fo4ide/material/MaterialService.hpp>
#include <fo4ide/platform/PlatformServices.hpp>
#include <fo4ide/rpc/RpcDispatcher.hpp>
#include <fo4ide/tools/ToolLocator.hpp>

namespace fo4ide::app {

class MaterialTarget final : public rpc::Target {
public:
    MaterialTarget(material::MaterialService& service, platform::Services& platform, const tools::Locator& tools);

    void setRunningProcessProbe(std::function<std::vector<std::string>()> probe);

    Result<nlohmann::json> invoke(std::string_view method,
                                  const nlohmann::json& args) override;

private:
    Result<nlohmann::json> stageDroppedFile(const nlohmann::json& args) const;
    std::optional<Error> guardWrite(const std::filesystem::path& target) const;
    std::optional<Error> guardFolderWrite(const std::filesystem::path& folder) const;

    material::MaterialService& service_;
    platform::Services& platform_;
    const tools::Locator& tools_;
    std::function<std::vector<std::string>()> runningProcesses_;
};

}
