#include "../../common/RadiclePluginSupport.hpp"
#include "../../quest/RadiclePluginQuestInternal.hpp"

#include <fo4ide/core/Base64.hpp>

#include <fo4/archive/assets.hpp>
#include <fo4/audio/lip_encode.hpp>
#include <fo4/audio/dialogue_export.hpp>
#include <fo4/plugin_core/reader.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace fo4ide::plugin {

using namespace questinternal;

namespace {

constexpr double k_charsPerSecond = 14.0;
constexpr double k_minimumEstimatedSeconds = 1.0;

std::optional<fo4::FormKey> optionalQuest(const std::string& text, Error& error, bool& failed) {
    if (text.empty()) return std::nullopt;
    auto key = support::formKeyArgument(text);
    if (!key) {
        error = key.error();
        failed = true;
        return std::nullopt;
    }
    return *key;
}

nlohmann::json issuesJson(const fo4::forms::DialogueImportReport& report) {
    auto issues = nlohmann::json::array();
    for (const auto& issue : report.issues) issues.push_back({{"line", issue.line}, {"message", issue.message}});
    return issues;
}

}

std::vector<fo4::forms::DialogueExportRow> RadiclePluginBackend::dialogueExportRows(
    const LoadedPlugin& loaded, const std::optional<fo4::FormKey>& quest) const {
    const auto environment = borrowedEnvironment();
    const auto index = environment->find_plugin(loaded.name);
    if (!index) return {};
    const auto assets = stringAssets(loaded, nullptr);
    const auto folder = loaded.path.parent_path();
    fo4::forms::DialogueExportOptions options;
    options.file_exists = [assets, folder](std::string_view path) {
        if (assets->locate(path).has_value()) return true;
        std::string relative(path);
        std::replace(relative.begin(), relative.end(), '\\', '/');
        std::error_code ec;
        return std::filesystem::exists(folder / relative, ec);
    };
    return fo4::forms::collect_dialogue_export(*environment, *index, quest, options);
}

Result<nlohmann::json> RadiclePluginBackend::exportDialogue(const nlohmann::json& arguments) const {
    const auto pluginName = questStringArg(arguments, 0);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    Error error;
    bool failed = false;
    const auto quest = optionalQuest(questStringArg(arguments, 1), error, failed);
    if (failed) return std::unexpected(error);

    OpLock lock(*this, OpLock::Mode::Read);
    const auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    try {
        const auto rows = dialogueExportRows(*loaded, quest);
        const auto missing = std::count_if(rows.begin(), rows.end(), [](const auto& row) {
            return !row.fuz_found && !row.wav_found;
        });
        return nlohmann::json{{"plugin", pluginName},
                              {"text", fo4::forms::format_dialogue_export(rows)},
                              {"rows", rows.size()},
                              {"missingVoice", missing}};
    } catch (const std::exception& failure) {
        return std::unexpected(Error{"ExportDialogueFailed", failure.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::importDialogue(const nlohmann::json& arguments) {
    const auto pluginName = questStringArg(arguments, 0);
    const auto text = questStringArg(arguments, 1);
    const auto& applyArg = support::argumentAt(arguments, 2);
    const bool apply = applyArg.is_boolean() && applyArg.get<bool>();
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    if (text.empty()) return std::unexpected(Error{"InvalidDialogueArgument", "The import text is empty"});

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    if (apply) {
        if (const auto guard = writeGuard(*loaded)) return std::unexpected(*guard);
    }
    try {
        const auto table = fo4::forms::parse_dialogue_export(text);
        auto mutated = loaded->plugin;
        const auto report = fo4::forms::apply_dialogue_import(mutated, table, apply);
        const bool staged = apply && report.applied != 0;
        if (staged) stagePluginMutationLocked(*loaded, std::move(mutated));
        return nlohmann::json{{"applied", report.applied},
                              {"unchanged", report.unchanged},
                              {"issues", issuesJson(report)},
                              {"errors", table.errors},
                              {"staged", staged}};
    } catch (const std::exception& failure) {
        return std::unexpected(Error{"ImportDialogueFailed", failure.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::getVoiceReport(const nlohmann::json& arguments) const {
    const auto pluginName = questStringArg(arguments, 0);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    Error error;
    bool failed = false;
    const auto quest = optionalQuest(questStringArg(arguments, 1), error, failed);
    if (failed) return std::unexpected(error);

    OpLock lock(*this, OpLock::Mode::Read);
    const auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    try {
        auto lines = nlohmann::json::array();
        for (const auto& row : dialogueExportRows(*loaded, quest)) {
            lines.push_back({{"infoFormKey", row.info.to_string()},
                             {"response", row.response_number},
                             {"topic", row.topic},
                             {"speaker", row.speaker},
                             {"voiceType", row.voice_type},
                             {"text", row.response_text},
                             {"fuzPath", row.fuz_path},
                             {"wavPath", row.wav_path},
                             {"fuzFound", row.fuz_found},
                             {"wavFound", row.wav_found},
                             {"lipFound", row.lip_found}});
        }
        return nlohmann::json{{"plugin", pluginName}, {"lines", std::move(lines)}};
    } catch (const std::exception& failure) {
        return std::unexpected(Error{"GetVoiceReportFailed", failure.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::generateLip(const nlohmann::json& arguments) const {
    const auto pluginName = questStringArg(arguments, 0);
    const auto infoText = questStringArg(arguments, 1);
    const auto& responseArg = support::argumentAt(arguments, 2);
    const auto& secondsArg = support::argumentAt(arguments, 3);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    if (infoText.empty()) return std::unexpected(Error{"RecordMissing", "Record is empty"});
    if (!responseArg.is_number_integer() || responseArg.get<std::int64_t>() < 1 || responseArg.get<std::int64_t>() > 255) {
        return std::unexpected(Error{"InvalidLipArgument", "response must be a response number from 1 to 255"});
    }
    const auto response = responseArg.get<std::uint8_t>();
    const double requestedSeconds = secondsArg.is_number() ? secondsArg.get<double>() : 0.0;
    auto info = support::formKeyArgument(infoText);
    if (!info) return std::unexpected(info.error());

    OpLock lock(*this, OpLock::Mode::Read);
    const auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    try {
        const auto rows = dialogueExportRows(*loaded, std::nullopt);
        const auto found = std::find_if(rows.begin(), rows.end(), [&](const auto& row) {
            return row.info == *info && row.response_number == response;
        });
        if (found == rows.end()) {
            return std::unexpected(Error{"RecordNotFound", "No response " + std::to_string(response) + " on " + infoText});
        }
        double seconds = requestedSeconds;
        std::string source = "requested";
        if (!(seconds > 0.0) && found->wav_found && !found->wav_path.empty()) {
            const auto assets = stringAssets(*loaded, nullptr);
            if (const auto location = assets->locate(found->wav_path)) {
                seconds = fo4::audio::wav_duration_seconds(assets->read(*location));
                source = "wav";
            }
        }
        if (!(seconds > 0.0)) {
            seconds = std::max(k_minimumEstimatedSeconds,
                               static_cast<double>(found->response_text.size()) / k_charsPerSecond);
            source = "estimated";
        }
        const auto lip = fo4::audio::generate_lip(found->response_text, seconds);
        const auto bytes = fo4::audio::encode_lip(lip);
        auto fileName = found->filename + ".lip";
        return nlohmann::json{{"fileName", fileName},
                              {"lipBase64", fo4ide::core::encodeBase64(bytes)},
                              {"frames", lip.frame_count},
                              {"seconds", seconds},
                              {"durationSource", source},
                              {"lipPath", found->lip_path}};
    } catch (const std::exception& failure) {
        return std::unexpected(Error{"GenerateLipFailed", failure.what()});
    }
}

}
