#include <fo4ide/app/DoctorService.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string_view>
#include <system_error>
#include <utility>

#include <fo4/c_api.h>
#include <fo4/io/path_text.hpp>
#include <fo4ide/mo2/Mo2Profile.hpp>
#include <fo4ide/tools/ToolLocator.hpp>

namespace fo4ide::app {
namespace {

std::string asciiLower(std::string_view text) {
    std::string out(text);
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

std::string canonicalProtectedProcessName(std::string_view name) {
    const auto lower = asciiLower(name);
    if (lower == "fallout4.exe") return "Fallout4.exe";
    if (lower == "creationkit.exe") return "CreationKit.exe";
    return {};
}

std::vector<std::string> filterProtectedProcesses(const std::vector<std::string>& raw) {
    std::vector<std::string> matched;
    for (const auto& entry : raw) {
        const auto canonical = canonicalProtectedProcessName(entry);
        if (canonical.empty()) continue;
        if (std::find(matched.begin(), matched.end(), canonical) == matched.end()) {
            matched.push_back(canonical);
        }
    }
    std::sort(matched.begin(), matched.end());
    return matched;
}

std::string joinNames(const std::vector<std::string>& names) {
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i != 0) out += ", ";
        out += names[i];
    }
    return out;
}

bool probeDirectoryWritable(const std::filesystem::path& directory, std::string& errorDetail) {
    std::error_code ec;
    if (!std::filesystem::is_directory(directory, ec)) {
        errorDetail = "Directory does not exist: " + fo4::io::utf8(directory);
        return false;
    }
    const auto stamp = static_cast<std::uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const auto probe = directory / (".fo4ide_doctor_probe_" + std::to_string(stamp) + ".tmp");
    {
        std::ofstream out(probe, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            errorDetail = "Cannot create probe file in " + fo4::io::utf8(directory);
            return false;
        }
        out << "ok";
        out.flush();
        if (!out.good()) {
            errorDetail = "Failed writing probe file in " + fo4::io::utf8(directory);
            out.close();
            std::filesystem::remove(probe, ec);
            return false;
        }
    }
    std::filesystem::remove(probe, ec);
    return true;
}

void addCheck(DoctorReport& report, DoctorCheckItem item) {
    if (item.status == "error") {
        ++report.errors;
        report.healthy = false;
    } else if (item.status == "warning") {
        ++report.warnings;
    }
    report.checks.push_back(std::move(item));
}

}  // namespace

nlohmann::json DoctorReport::toJson() const {
    nlohmann::json items = nlohmann::json::array();
    for (const auto& check : checks) {
        items.push_back({
            {"name", check.name},
            {"status", check.status},
            {"detail", check.detail},
            {"metadata", check.metadata},
        });
    }
    return {
        {"healthy", healthy},
        {"errors", errors},
        {"warnings", warnings},
        {"checks", std::move(items)},
    };
}

std::string DoctorReport::formatText() const {
    std::ostringstream out;
    out << "FO4IDE Doctor: " << (healthy ? "HEALTHY" : "ISSUES FOUND")
        << " (" << errors << " error(s), " << warnings << " warning(s))\n";
    for (const auto& check : checks) {
        out << "  [" << check.status << "] " << check.name << ": " << check.detail << "\n";
    }
    return out.str();
}

DoctorReport runDoctorChecks(const DoctorOptions& options) {
    DoctorReport report;
    settings::SharedSettings shared(options.settings);
    tools::Locator locator(shared, options.executablePath);

    const auto falloutRoot = !options.settings.fallout4Path.empty()
                                 ? options.settings.fallout4Path
                                 : locator.fallout4Root();
    const auto dataDir = !options.settings.dataFolder.empty()
                             ? options.settings.dataFolder
                             : (!falloutRoot.empty() ? falloutRoot / "Data" : std::filesystem::path{});
    std::error_code ec;
    const bool dataExists = !dataDir.empty() && std::filesystem::is_directory(dataDir, ec);
    const bool esmExists = dataExists && std::filesystem::is_regular_file(dataDir / "Fallout4.esm", ec);
    if (esmExists) {
        addCheck(report, DoctorCheckItem{
            "fallout4_install",
            "ok",
            "Fallout 4 Data/ and Fallout4.esm found at " + fo4::io::utf8(dataDir) + " (" +
                tools::describeGameEdition(falloutRoot) + ")",
            {{"root", fo4::io::utf8(falloutRoot)}, {"dataDir", fo4::io::utf8(dataDir)}},
        });
    } else if (dataExists) {
        addCheck(report, DoctorCheckItem{
            "fallout4_install",
            "warning",
            "Data folder exists at " + fo4::io::utf8(dataDir) + " but Fallout4.esm was not found.",
            {{"root", fo4::io::utf8(falloutRoot)}, {"dataDir", fo4::io::utf8(dataDir)}},
        });
    } else {
        addCheck(report, DoctorCheckItem{
            "fallout4_install",
            "error",
            "Fallout 4 installation or Data/ folder not found. Configure Fallout4Path or DataFolder in settings.",
            {{"root", fo4::io::utf8(falloutRoot)}, {"dataDir", fo4::io::utf8(dataDir)}},
        });
    }

    std::filesystem::path mo2Overwrite;
    if (options.settings.mo2InstancePath.empty()) {
        addCheck(report, DoctorCheckItem{
            "mo2_profile",
            "warning",
            "No Mod Organizer 2 instance configured (Mo2InstancePath is empty).",
            {{"configured", false}},
        });
    } else {
        auto profile = mo2::readProfile(options.settings.mo2InstancePath, {}, dataDir);
        if (!profile) {
            addCheck(report, DoctorCheckItem{
                "mo2_profile",
                "error",
                "Failed to read MO2 profile at " + fo4::io::utf8(options.settings.mo2InstancePath) +
                    ": " + profile.error().message,
                {{"instancePath", fo4::io::utf8(options.settings.mo2InstancePath)}},
            });
        } else {
            mo2Overwrite = profile->instance.overwriteFolder;
            const bool hasMissing = !profile->missingPlugins.empty();
            addCheck(report, DoctorCheckItem{
                "mo2_profile",
                hasMissing ? "warning" : "ok",
                "MO2 profile '" + profile->instance.profile + "' loaded (" +
                    std::to_string(profile->plugins.size()) + " plugins, " +
                    std::to_string(profile->missingPlugins.size()) + " missing).",
                {
                    {"instancePath", fo4::io::utf8(profile->instance.instancePath)},
                    {"profile", profile->instance.profile},
                    {"pluginCount", profile->plugins.size()},
                    {"missingPluginCount", profile->missingPlugins.size()},
                },
            });
        }
    }

    const auto runtimeMajor = radicle_abi_major();
    const auto runtimeMinor = radicle_abi_minor();
    const bool abiMatch = (runtimeMajor == RADICLE_ABI_MAJOR) && (runtimeMinor == RADICLE_ABI_MINOR);
    const std::string runtimeAbi = std::to_string(runtimeMajor) + "." + std::to_string(runtimeMinor);
    const std::string headerAbi = std::to_string(RADICLE_ABI_MAJOR) + "." + std::to_string(RADICLE_ABI_MINOR);
    addCheck(report, DoctorCheckItem{
        "radicle_abi",
        abiMatch ? "ok" : "error",
        abiMatch ? ("Radicle ABI " + runtimeAbi + " matches build headers.")
                 : ("Radicle ABI mismatch: runtime is " + runtimeAbi + ", expected " + headerAbi + "."),
        {
            {"runtimeMajor", runtimeMajor},
            {"runtimeMinor", runtimeMinor},
            {"expectedMajor", RADICLE_ABI_MAJOR},
            {"expectedMinor", RADICLE_ABI_MINOR},
        },
    });

    std::filesystem::path writeTarget;
    if (!options.settings.outputFolder.empty()) {
        writeTarget = options.settings.outputFolder;
    } else if (!options.settings.newPluginFolder.empty()) {
        writeTarget = options.settings.newPluginFolder;
    } else if (!mo2Overwrite.empty()) {
        writeTarget = mo2Overwrite;
    } else if (dataExists) {
        writeTarget = dataDir;
    }

    if (writeTarget.empty()) {
        addCheck(report, DoctorCheckItem{
            "write_permissions",
            "warning",
            "No output folder, MO2 overwrite folder, or Data/ folder is configured to test write permissions.",
            {{"target", ""}},
        });
    } else {
        std::string writeError;
        if (probeDirectoryWritable(writeTarget, writeError)) {
            addCheck(report, DoctorCheckItem{
                "write_permissions",
                "ok",
                "Write permissions verified for " + fo4::io::utf8(writeTarget),
                {{"target", fo4::io::utf8(writeTarget)}},
            });
        } else {
            addCheck(report, DoctorCheckItem{
                "write_permissions",
                "error",
                writeError,
                {{"target", fo4::io::utf8(writeTarget)}},
            });
        }
    }

    const auto running = filterProtectedProcesses(
        options.runningProcesses ? options.runningProcesses() : detectRunningGameProcesses());
    if (running.empty()) {
        addCheck(report, DoctorCheckItem{
            "running_processes",
            "ok",
            "Neither Fallout4.exe nor CreationKit.exe is currently running.",
            {{"processes", running}},
        });
    } else {
        addCheck(report, DoctorCheckItem{
            "running_processes",
            "warning",
            "Active game/editor process detected (" + joinNames(running) +
                "); writes to Fallout 4 Data/ will be blocked unless overridden.",
            {{"processes", running}},
        });
    }

    return report;
}

}  // namespace fo4ide::app
