#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include <fo4ide/plugin/IPluginBackend.hpp>

namespace fo4ide::script {

struct RunOptions {
    std::string source;
    std::string chunkName{"script"};
    std::string targetPlugin;
    std::string sourcePlugin;
    std::vector<std::string> formKeys;
    std::vector<std::string> signatures;
    bool dryRun{false};
    bool save{false};
    std::size_t maxWrites{10000};
    std::chrono::milliseconds timeLimit{std::chrono::minutes(10)};
    std::size_t memoryLimit{256u * 1024u * 1024u};
};

enum class RunStatus { completed, stopped, failed, timedOut, writeCapReached, outOfMemory };

std::string_view statusName(RunStatus status) noexcept;

struct RunSummary {
    RunStatus status{RunStatus::completed};
    std::string error;
    std::size_t processed{0};
    std::size_t writes{0};
    std::size_t wouldChange{0};
    bool dryRun{false};
    std::vector<std::string> saved;

    nlohmann::json toJson() const;
};

struct RunHooks {
    std::function<void(std::string_view)> log;
    std::function<void(std::size_t done, std::size_t total, std::string_view text)> progress;
    const std::atomic<bool>* stop{nullptr};
};

std::string sanitizeUtf8(std::string_view text);

// Requires: backend outlives the call; a run saves only when it completed and options.save is set.
RunSummary runScript(plugin::IPluginBackend& backend, const RunOptions& options, const RunHooks& hooks);

}
