#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string_view>

#include <fo4ide/assets/DataAssetIndex.hpp>
#include <fo4ide/rpc/RpcDispatcher.hpp>

namespace fo4ide::app {

// Constraint: every viewer asks this one index, so a Data folder or MO2 profile is scanned once per change of session roots.
class DataFilesTarget final : public rpc::Target {
public:
    using CacheDirSource = std::function<std::filesystem::path()>;

    DataFilesTarget(std::shared_ptr<assets::DataAssetIndex> index, CacheDirSource cacheDir);

    Result<nlohmann::json> invoke(std::string_view method, const nlohmann::json& args) override;

private:
    Result<nlohmann::json> query(const nlohmann::json& args);
    Result<nlohmann::json> materialize(const nlohmann::json& args);
    Result<nlohmann::json> status(bool refresh);

    std::shared_ptr<assets::DataAssetIndex> index_;
    CacheDirSource cacheDir_;
};

}  // namespace fo4ide::app
