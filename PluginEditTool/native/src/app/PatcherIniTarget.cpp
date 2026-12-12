#include <fo4ide/app/PatcherIniTarget.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <exception>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <system_error>
#include <utility>

#include <fo4/io/atomic_write.hpp>
#include <fo4/patchers/patcher_ini.hpp>
#include <fo4/text/encoding.hpp>

#include <fo4ide/tools/GameWriteGuard.hpp>

#include "ServiceTargetSupport.hpp"

namespace fo4ide::app {
namespace fs = std::filesystem;
namespace {

constexpr std::uintmax_t maxIniBytes = 4u * 1024u * 1024u;

fs::path utf8Path(const std::string& text) {
    return fs::path(std::u8string(text.begin(), text.end()));
}

std::string utf8String(const fs::path& path) {
    const auto text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}

bool hasIniExtension(const fs::path& path) {
    auto extension = utf8String(path.extension());
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return extension == ".ini";
}

Result<nlohmann::json> pathResult(Result<fs::path> picked) {
    if (!picked) return nlohmann::json(std::string{});
    return nlohmann::json(utf8String(*picked));
}

}

PatcherIniTarget::PatcherIniTarget(platform::Services& platform, DataDirectoryProvider dataDirectory)
    : platform_(platform), dataDirectory_(std::move(dataDirectory)) {}

Result<nlohmann::json> PatcherIniTarget::invoke(std::string_view method, const nlohmann::json& args) {
    if (method == "BrowseForOpen") {
        return pathResult(platform_.pickFile({"Open patcher INI", "INI files (*.ini)|*.ini|All files (*.*)|*.*", {}}));
    }
    if (method == "BrowseForSave") {
        return pathResult(platform_.pickSavePath(
            {"Save patcher INI", "INI files (*.ini)|*.ini", utf8Path(support::stringArgument(args, 0))}));
    }
    if (method == "Read") {
        const auto pathText = support::stringArgument(args, 0);
        const auto path = utf8Path(pathText);
        std::error_code ec;
        const auto size = fs::file_size(path, ec);
        if (ec) return std::unexpected(Error{"PatcherIniReadFailed", "Cannot read " + pathText + ": " + ec.message()});
        if (size > maxIniBytes) return std::unexpected(Error{"PatcherIniTooLarge", pathText + " is larger than 4 MiB."});
        std::ifstream stream(path, std::ios::binary);
        if (!stream) return std::unexpected(Error{"PatcherIniReadFailed", "Cannot open " + pathText});
        const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        if (!fo4::text::is_valid_utf8(text)) {
            return std::unexpected(Error{"PatcherIniNotUtf8",
                                         pathText + " is not UTF-8 text; save it as UTF-8 (with or without BOM) and open it again."});
        }
        const auto format = fo4::patchers::format_from_filename(pathText);
        return nlohmann::json(nlohmann::json{{"Path", pathText},
                                             {"Text", text},
                                             {"Format", format ? std::string(fo4::patchers::format_name(*format)) : std::string{}}}
                                  .dump());
    }
    if (method == "Write") {
        const auto pathText = support::stringArgument(args, 0);
        const auto text = support::stringArgument(args, 1);
        if (pathText.empty()) return std::unexpected(Error{"PatcherIniPathMissing", "Choose where to save the INI."});
        const auto path = utf8Path(pathText);
        if (!hasIniExtension(path)) {
            return std::unexpected(Error{"PatcherIniBadExtension", "Patcher configs must be saved as .ini files."});
        }
        if (text.size() > maxIniBytes) return std::unexpected(Error{"PatcherIniTooLarge", "The INI is larger than 4 MiB."});
        const auto dataDirectory = dataDirectory_ ? dataDirectory_() : fs::path{};
        if (dataDirectory.empty()) {
            return std::unexpected(Error{"PatcherIniGameRootUnknown",
                                         "Cannot verify the save location: set Fallout4Path or DataFolder in settings first."});
        }
        if (tools::isPathInsideDirectory(path, dataDirectory)) {
            return std::unexpected(Error{"PatcherIniGameData",
                                         "Save into the mod's own folder, not the game Data folder; your mod manager deploys it."});
        }
        try {
            fo4::io::write_file_atomic(path, std::as_bytes(std::span(text)));
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"PatcherIniWriteFailed", "Cannot write " + pathText + ": " + ex.what()});
        }
        return nlohmann::json(pathText);
    }
    return std::unexpected(Error{"UnknownMethod", "Unknown patcher INI RPC method: " + std::string(method)});
}

}
