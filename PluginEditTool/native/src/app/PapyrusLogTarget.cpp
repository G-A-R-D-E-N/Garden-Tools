#include <fo4ide/app/PapyrusLogTarget.hpp>

#include <exception>
#include <filesystem>
#include <string>
#include <utility>

#include <fo4/papyrus/papyrus_log.hpp>

#include "ServiceTargetSupport.hpp"

namespace fo4ide::app {

PapyrusLogTarget::PapyrusLogTarget(plugin::IPluginBackend& plugins) : plugins_(plugins) {}

Result<nlohmann::json> PapyrusLogTarget::invoke(std::string_view method, const nlohmann::json& args) {
    if (method == "AnalyzeLog") return analyzeLog(args);
    if (method == "ScriptShadows") return plugins_.scriptShadowReport();
    return std::unexpected(Error{"UnknownMethod", "papyrusLog has no method " + std::string(method)});
}

Result<nlohmann::json> PapyrusLogTarget::analyzeLog(const nlohmann::json& args) {
    const auto path = support::stringArgument(args, 0);
    std::string text = support::stringArgument(args, 1);
    bool truncated = false;
    if (text.empty()) {
        if (path.empty()) return std::unexpected(Error{"PapyrusLogMissing", "Give log_path or text"});
        try {
            auto read = fo4::papyrus::log::read_papyrus_log_text(std::filesystem::path(std::u8string(path.begin(), path.end())));
            text = std::move(read.text);
            truncated = read.truncated;
        } catch (const std::exception& error) {
            return std::unexpected(Error{"PapyrusLogUnreadable", error.what()});
        }
    } else if (text.size() > fo4::papyrus::log::k_max_log_bytes) {
        return std::unexpected(Error{"PapyrusLogTooLarge", "Papyrus log text is larger than 32 MiB"});
    }
    auto result = plugins_.analyzePapyrusLog(text);
    if (result) (*result)["truncated"] = truncated;
    return result;
}

}
