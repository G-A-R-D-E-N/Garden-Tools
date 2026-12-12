#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include <fo4ide/settings/Settings.hpp>
#include <fo4ide/tools/GameWriteGuard.hpp>

namespace fo4ide::app {

using tools::WriteGuardOptions;
using tools::WriteGuardVerdict;
using tools::detectRunningGameProcesses;
using tools::evaluateGameDataWriteGuard;
using tools::isPathInsideDirectory;

struct DoctorCheckItem {
    std::string name;
    std::string status;
    std::string detail;
    nlohmann::json metadata{nlohmann::json::object()};
};

struct DoctorReport {
    bool healthy{true};
    std::size_t errors{0};
    std::size_t warnings{0};
    std::vector<DoctorCheckItem> checks;

    nlohmann::json toJson() const;
    std::string formatText() const;
};

struct DoctorOptions {
    settings::Settings settings;
    std::filesystem::path executablePath;
    std::function<std::vector<std::string>()> runningProcesses;
};

DoctorReport runDoctorChecks(const DoctorOptions& options);

}  // namespace fo4ide::app
