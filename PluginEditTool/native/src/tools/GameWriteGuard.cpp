#include <fo4ide/tools/GameWriteGuard.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <string_view>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace fo4ide::tools {
namespace {

std::string asciiLower(std::string_view text) {
    std::string out(text);
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

std::string pathToUtf8(const std::filesystem::path& path) {
    const auto u8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string stripExtendedPathPrefix(std::string raw) {
    if (raw.size() >= 8) {
        const auto head = asciiLower(std::string_view(raw).substr(0, 8));
        if (head == "\\\\?\\unc\\" || head == "//?/unc/" || head == "\\\\?\\unc/" || head == "//?/unc\\") {
            return "\\\\" + raw.substr(8);
        }
    }
    if (raw.size() >= 4) {
        const auto prefix = std::string_view(raw).substr(0, 4);
        if (prefix == "\\\\?\\" || prefix == "//?/" || prefix == "\\\\.\\" || prefix == "//./") {
            return raw.substr(4);
        }
    }
    return raw;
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

std::filesystem::path normalizeForComparison(const std::filesystem::path& path) {
    if (path.empty()) return {};
    const auto strippedText = stripExtendedPathPrefix(pathToUtf8(path));
    std::filesystem::path strippedPath(
        std::u8string_view(reinterpret_cast<const char8_t*>(strippedText.data()), strippedText.size()));
    std::error_code ec;
    auto normalized = std::filesystem::weakly_canonical(strippedPath, ec);
    if (ec) {
        normalized = std::filesystem::absolute(strippedPath, ec);
        if (ec) normalized = strippedPath;
    }
    const auto finalText = stripExtendedPathPrefix(pathToUtf8(normalized.lexically_normal()));
    return std::filesystem::path(
               std::u8string_view(reinterpret_cast<const char8_t*>(finalText.data()), finalText.size()))
        .lexically_normal();
}

}  // namespace

nlohmann::json WriteGuardVerdict::toJson() const {
    return {
        {"allowed", allowed},
        {"overridden", overridden},
        {"targetsGameData", targetsGameData},
        {"blockingProcesses", blockingProcesses},
        {"code", code},
        {"message", message},
    };
}

std::vector<std::string> detectRunningGameProcesses() {
    std::vector<std::string> found;
#if defined(_WIN32)
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return found;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            std::string ascii;
            for (const wchar_t* ptr = entry.szExeFile; *ptr != L'\0'; ++ptr) {
                const wchar_t ch = *ptr;
                if (ch >= 0x20 && ch <= 0x7E) {
                    ascii.push_back(static_cast<char>(ch));
                } else {
                    ascii.clear();
                    break;
                }
            }
            if (!ascii.empty()) found.push_back(std::move(ascii));
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
#elif defined(__linux__)
    std::error_code ec;
    for (std::filesystem::directory_iterator it("/proc", ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = it->path().filename().string();
        if (name.empty() || !std::all_of(name.begin(), name.end(), [](unsigned char ch) {
                return std::isdigit(ch) != 0;
            })) {
            continue;
        }
        std::ifstream comm(it->path() / "comm");
        if (!comm.is_open()) continue;
        std::string line;
        if (!std::getline(comm, line)) continue;
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        if (!line.empty()) found.push_back(std::move(line));
    }
#endif
    return filterProtectedProcesses(found);
}

bool isPathInsideDirectory(const std::filesystem::path& targetPath,
                           const std::filesystem::path& directory) {
    if (targetPath.empty() || directory.empty()) return false;
    const auto normTarget = normalizeForComparison(targetPath);
    const auto normDir = normalizeForComparison(directory);
    auto targetIt = normTarget.begin();
    auto dirIt = normDir.begin();
    for (; dirIt != normDir.end(); ++dirIt, ++targetIt) {
        if (dirIt->empty() || *dirIt == ".") continue;
        if (targetIt == normTarget.end()) return false;
#if defined(_WIN32)
        if (asciiLower(pathToUtf8(*targetIt)) != asciiLower(pathToUtf8(*dirIt))) {
            return false;
        }
#else
        if (*targetIt != *dirIt) return false;
#endif
    }
    return true;
}

WriteGuardVerdict evaluateGameDataWriteGuard(const std::filesystem::path& targetPath,
                                             const WriteGuardOptions& options) {
    WriteGuardVerdict verdict;
    verdict.targetsGameData = isPathInsideDirectory(targetPath, options.gameDataDirectory);
    if (!verdict.targetsGameData) {
        verdict.allowed = true;
        return verdict;
    }

    const auto rawProcesses = options.runningProcesses ? options.runningProcesses()
                                                       : detectRunningGameProcesses();
    verdict.blockingProcesses = filterProtectedProcesses(rawProcesses);
    if (verdict.blockingProcesses.empty()) {
        verdict.allowed = true;
        return verdict;
    }

    const auto names = joinNames(verdict.blockingProcesses);
    if (options.allowOverride) {
        verdict.allowed = true;
        verdict.overridden = true;
        verdict.code = "GameOrCkRunningOverridden";
        verdict.message = "Override enabled: writing to Fallout 4 Data/ while " + names +
                          " is running (" + pathToUtf8(targetPath) + ").";
        return verdict;
    }

    verdict.allowed = false;
    verdict.code = "GameOrCkRunning";
    verdict.message = "Refusing to write into Fallout 4 Data/ while " + names +
                      " is running (" + pathToUtf8(targetPath) +
                      "). Close the game/editor or pass allowOverride=true to proceed.";
    return verdict;
}

}  // namespace fo4ide::tools
