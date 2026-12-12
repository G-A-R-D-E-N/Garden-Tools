#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

#include <nlohmann/json.hpp>

#include <fo4ide/core/Result.hpp>
#include <fo4ide/events/EventBus.hpp>
#include <fo4ide/plugin/IPluginBackend.hpp>
#include <fo4ide/rpc/RpcDispatcher.hpp>
#include <fo4ide/script/ScriptRunner.hpp>

namespace fo4ide::app {

struct ScriptTargetConfig {
    std::filesystem::path bundledDirectory;
    std::filesystem::path userDirectory;
};

class ScriptTarget final : public rpc::Target {
public:
    ScriptTarget(plugin::IPluginBackend& backend, events::EventBus* events, ScriptTargetConfig config);
    ~ScriptTarget() override;
    ScriptTarget(const ScriptTarget&) = delete;
    ScriptTarget& operator=(const ScriptTarget&) = delete;

    Result<nlohmann::json> invoke(std::string_view method, const nlohmann::json& args) override;

private:
    struct Run;

    Result<nlohmann::json> start(const nlohmann::json& args);
    Result<nlohmann::json> runSync(const nlohmann::json& args);
    Result<nlohmann::json> poll(const nlohmann::json& args);
    Result<nlohmann::json> stop(const nlohmann::json& args);
    void execute(const std::shared_ptr<Run>& run, script::RunOptions options);

    plugin::IPluginBackend& backend_;
    events::EventBus* events_;
    ScriptTargetConfig config_;
    std::mutex mutex_;
    std::shared_ptr<Run> run_;
    std::thread worker_;
    std::atomic<bool> busy_{false};
    std::atomic<std::uint64_t> counter_{0};
};

}
