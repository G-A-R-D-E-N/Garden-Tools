#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace fo4ide::tools {

struct WriteGuardOptions {
    std::filesystem::path gameDataDirectory;
    bool allowOverride{false};
    std::function<std::vector<std::string>()> runningProcesses;
};

struct WriteGuardVerdict {
    bool allowed{true};
    bool overridden{false};
    bool targetsGameData{false};
    std::vector<std::string> blockingProcesses;
    std::string code;
    std::string message;

    nlohmann::json toJson() const;
};

std::vector<std::string> detectRunningGameProcesses();

bool isPathInsideDirectory(const std::filesystem::path& targetPath,
                           const std::filesystem::path& directory);

WriteGuardVerdict evaluateGameDataWriteGuard(const std::filesystem::path& targetPath,
                                             const WriteGuardOptions& options);

}  // namespace fo4ide::tools
