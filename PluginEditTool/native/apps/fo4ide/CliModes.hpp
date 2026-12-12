#pragma once

#include <filesystem>
#include <iosfwd>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include <fo4ide/plugin/RadiclePluginBackend.hpp>
#include <fo4ide/settings/Settings.hpp>

namespace fo4ide::app {

struct CliEnvironment {
    std::string data;
    std::string plugins;
    bool allowDirectSaves{false};
    bool tolerateMissingMaster{false};

    bool requested() const { return !data.empty() || !plugins.empty(); }
};

struct CliArgs {
    CliEnvironment env;
    std::string quickAutoClean;
    bool hasQuickAutoClean{false};
    bool check{false};
    bool dryRun{false};
    bool help{false};
    std::string error;
};

struct CliLoadOrderEntry {
    std::string name;
    std::filesystem::path path;
    std::string source;
};

struct CliLoadOrder {
    std::vector<CliLoadOrderEntry> entries;
    std::filesystem::path dataDirectory;
    std::filesystem::path targetPath;
    std::string targetName;
    std::string error;
};

bool parseCliArgs(int argc, char** argv, CliArgs& args);

// Requires: the next argument exists, is not a --switch and is not empty.
bool takeValue(int argc, char** argv, int& index, std::string& target);
std::string cliErrorText(const Error& error);

CliLoadOrder resolveCliLoadOrder(const CliEnvironment& env,
                                 const settings::Settings& settings,
                                 const std::filesystem::path& executable,
                                 const std::string& target);

std::string loadCliLoadOrder(plugin::RadiclePluginBackend& backend, const CliLoadOrder& order);

int runQuickAutoClean(const CliArgs& args,
                      const settings::Settings& settings,
                      const std::filesystem::path& executable,
                      std::ostream& out,
                      std::ostream& err);

bool runCliModeIfRequested(int argc, char** argv, const settings::Settings& settings, int& exitCode);

}
