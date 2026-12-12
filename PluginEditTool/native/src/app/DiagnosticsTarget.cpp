#include <fo4ide/app/DiagnosticsTarget.hpp>

#include <exception>
#include <filesystem>
#include <string>

#include <fo4/diagnostics/crash_log.hpp>

#include "ServiceTargetSupport.hpp"

namespace fo4ide::app {

DiagnosticsTarget::DiagnosticsTarget(plugin::IPluginBackend& plugins, assets::TextureResolver& textures)
    : plugins_(plugins), textures_(textures) {}

Result<nlohmann::json> DiagnosticsTarget::invoke(std::string_view method, const nlohmann::json& args) {
    if (method == "AnalyzeCrashLog") return analyzeCrashLog(args);
    return std::unexpected(Error{"UnknownMethod", "diagnostics has no method " + std::string(method)});
}

Result<nlohmann::json> DiagnosticsTarget::analyzeCrashLog(const nlohmann::json& args) {
    const auto path = support::stringArgument(args, 0);
    std::string text = support::stringArgument(args, 1);
    if (text.empty()) {
        if (path.empty()) return std::unexpected(Error{"CrashLogMissing", "Give log_path or text"});
        try {
            text = fo4::diagnostics::read_crash_log_text(std::filesystem::path(std::u8string(path.begin(), path.end())));
        } catch (const std::exception& error) {
            return std::unexpected(Error{"CrashLogUnreadable", error.what()});
        }
    } else if (text.size() > 16u * 1024u * 1024u) {
        return std::unexpected(Error{"CrashLogTooLarge", "Crash log text is larger than 16 MiB"});
    }
    return plugins_.analyzeCrashLog(text, textures_.assetResolver());
}

}
