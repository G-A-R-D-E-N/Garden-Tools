#include "../common/RadiclePluginSupport.hpp"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <fo4/archive/assets.hpp>
#include <fo4/core/signature.hpp>
#include <fo4/environment/environment.hpp>
#include <fo4/forms/facegen_export.hpp>
#include <fo4/io/atomic_write.hpp>

namespace fo4ide::plugin {
namespace {

namespace fs = std::filesystem;

bool pathInside(const fs::path& root, const fs::path& path) {
    auto rootIt = root.begin();
    auto pathIt = path.begin();
    for (; rootIt != root.end(); ++rootIt, ++pathIt) {
        if (pathIt == path.end() || *rootIt != *pathIt) return false;
    }
    return true;
}

const char* stateName(fo4::forms::FaceGenState state) {
    switch (state) {
        case fo4::forms::FaceGenState::missing: return "missing";
        case fo4::forms::FaceGenState::stale: return "stale";
        case fo4::forms::FaceGenState::current: return "current";
    }
    return "missing";
}

Result<std::vector<std::string>> faceGenKeysFromJson(const nlohmann::json& argument) {
    nlohmann::json parsed = argument;
    if (parsed.is_null()) return std::vector<std::string>{};
    if (parsed.is_string()) {
        const auto text = parsed.get<std::string>();
        if (text.find_first_not_of(" \t\r\n") == std::string::npos) return std::vector<std::string>{};
        parsed = nlohmann::json::parse(text, nullptr, false);
    }
    if (!parsed.is_array()) return std::unexpected(Error{"InvalidFormKeys", "form keys must be a JSON array of strings"});
    std::vector<std::string> keys;
    for (const auto& item : parsed) {
        if (!item.is_string()) return std::unexpected(Error{"InvalidFormKeys", "every form key must be a string"});
        keys.push_back(item.get<std::string>());
    }
    return keys;
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::faceGenRun(const nlohmann::json& arguments, bool write) const {
    const auto pluginName = support::stringArgument(arguments, 0);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "FaceGen needs a plugin name"});
    const auto keys = faceGenKeysFromJson(support::argumentAt(arguments, 1));
    if (!keys) return std::unexpected(keys.error());
    const auto requestedOutput = support::stringArgument(arguments, 2);

    OpLock lock(*this, OpLock::Mode::Read);
    const auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    if (dataDirectory_.empty()) return std::unexpected(Error{"DataDirectoryMissing", "The game Data directory is not set"});

    try {
        const auto env = borrowedEnvironment();
        constexpr auto sigNpc = fo4::Signature::from_string("NPC_");
        std::vector<const fo4::env::RecordRef*> targets;
        nlohmann::json results = nlohmann::json::array();
        if (keys->empty()) {
            for (const auto* ref : env->winners_of(sigNpc)) {
                if (support::asciiLower(std::string(ref->record->form_key.owner().filename())) == support::asciiLower(pluginName)) {
                    targets.push_back(ref);
                }
            }
        } else {
            for (const auto& text : *keys) {
                const auto key = support::formKeyArgument(text);
                if (!key) return std::unexpected(key.error());
                const auto* ref = env->winner(*key);
                if (ref == nullptr || ref->record->header.signature != sigNpc) {
                    results.push_back({{"formKey", text}, {"state", "error"}, {"error", "not an NPC_ record"}});
                    continue;
                }
                targets.push_back(ref);
            }
        }

        std::error_code ec;
        const auto root = fs::weakly_canonical(dataDirectory_, ec);
        if (ec || root.empty()) return std::unexpected(Error{"FaceGenOutputInvalid", "Could not resolve the Data directory"});
        fs::path outputDir = root;
        if (!requestedOutput.empty()) {
            auto requested = fs::path(std::u8string(requestedOutput.begin(), requestedOutput.end()));
            if (requested.is_relative()) requested = root / requested;
            outputDir = fs::weakly_canonical(requested, ec);
            if (ec || outputDir.empty() || !pathInside(root, outputDir)) {
                return std::unexpected(Error{"FaceGenOutputNotAllowed", "FaceGen output must stay inside the Data directory"});
            }
        }

        std::vector<std::string> pluginNames{"Fallout4.esm"};
        for (const auto& name : archivePluginNamesLocked()) {
            if (support::asciiLower(name) != "fallout4.esm") pluginNames.push_back(name);
        }
        const std::vector<fs::path> roots{root};
        const auto archives = fo4::archive::archive_load_order(root, {}, pluginNames);
        const auto opened = fo4::archive::AssetResolver::open_roots(roots, archives, fo4::archive::ArchiveFailurePolicy::skip);

        std::size_t written = 0;
        for (const auto* ref : targets) {
            nlohmann::json item{{"formKey", ref->record->form_key.to_string()}, {"editorId", support::editorId(*ref->record)}};
            nlohmann::json files = nlohmann::json::array();
            try {
                item["state"] = stateName(fo4::forms::npc_facegen_state(*env, *ref, opened.resolver));
                if (write) {
                    const auto exported = fo4::forms::export_npc_facegen(*env, *ref, opened.resolver);
                    for (const auto& file : exported.files) {
                        const auto path = outputDir / fs::path(std::u8string(file.path.begin(), file.path.end()));
                        fs::create_directories(path.parent_path());
                        fo4::io::write_file_atomic(path, file.bytes);
                        files.push_back(file.path);
                        ++written;
                    }
                    item["written"] = files;
                    item["notes"] = exported.notes;
                }
            } catch (const std::exception& error) {
                item["state"] = "error";
                item["error"] = error.what();
                if (!files.empty()) item["written"] = files;
            }
            results.push_back(std::move(item));
        }
        return nlohmann::json(nlohmann::json{{"outputDir", write ? outputDir.string() : std::string()},
                                             {"filesWritten", written},
                                             {"npcs", results}}.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{write ? "FaceGenExportFailed" : "FaceGenStatusFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::exportFaceGen(const nlohmann::json& arguments) const {
    return faceGenRun(arguments, true);
}

Result<nlohmann::json> RadiclePluginBackend::faceGenStatus(const nlohmann::json& arguments) const {
    return faceGenRun(arguments, false);
}

}  // namespace fo4ide::plugin
