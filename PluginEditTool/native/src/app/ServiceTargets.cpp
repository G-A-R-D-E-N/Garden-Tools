#include <fo4ide/app/ServiceTargets.hpp>
#include <fo4ide/app/DoctorService.hpp>
#include <fo4/archive/assets.hpp>
#include <fo4/archive/ba2_reader.hpp>
#include <fo4/io/path_text.hpp>
#include <fo4/nif/havok/havok_names.hpp>

#include <fo4ide/assets/NifGltfService.hpp>
#include <fo4ide/assets/NifRender.hpp>
#include <fo4ide/assets/NifSkinBinding.hpp>
#include <fo4ide/assets/VertexColorSurface.hpp>

#include <fo4ide/assets/MaterialJson.hpp>
#include <fo4ide/core/StageTimer.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <fo4ide/core/PayloadLimits.hpp>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <span>
#include <fo4ide/core/JsonInt.hpp>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>

#include <fo4ide/assets/NifMaterialLink.hpp>
#include <fo4ide/mo2/Mo2Profile.hpp>

#include "NifUvOps.hpp"
#include "ServiceTargetSupport.hpp"

namespace fo4ide::app {

using namespace support;

namespace {

void updateString(const nlohmann::json& payload, const char* key, std::string& target) {
    const auto it = payload.find(key);
    if (it != payload.end() && it->is_string()) target = it->get<std::string>();
}

void updatePath(const nlohmann::json& payload, const char* key, std::filesystem::path& target) {
    const auto it = payload.find(key);
    if (it != payload.end() && it->is_string()) target = trim(it->get<std::string>());
}

void updateBool(const nlohmann::json& payload, const char* key, bool& target) {
    const auto it = payload.find(key);
    if (it != payload.end() && it->is_boolean()) target = it->get<bool>();
}

void updateSecret(const nlohmann::json& payload, const char* key, std::string& target) {
    const auto it = payload.find(key);
    if (it == payload.end() || !it->is_string()) return;
    auto value = trim(it->get<std::string>());
    if (!value.empty()) target = std::move(value);
}

std::string fullPathFolderError(const nlohmann::json& payload, const char* key) {
    const auto it = payload.find(key);
    if (it == payload.end() || !it->is_string()) return {};
    const auto value = trim(it->get<std::string>());
    if (value.empty() || std::filesystem::path(value).is_absolute()) return {};
    return std::string("Invalid ") + key + ": must be a full path or blank: " + value;
}

std::string updateRepositoryError(const nlohmann::json& payload) {
    const auto it = payload.find("UpdateRepository");
    if (it == payload.end() || !it->is_string()) return {};
    const auto value = trim(it->get<std::string>());
    if (value.empty()) return {};
    const auto slash = value.find('/');
    if (slash == std::string::npos || slash == 0 || slash + 1 >= value.size() ||
        value.find('/', slash + 1) != std::string::npos ||
        value.find("..") != std::string::npos) {
        return "Invalid UpdateRepository: must be owner/repo or blank: " + value;
    }
    for (const char ch : value) {
        const auto uch = static_cast<unsigned char>(ch);
        if (ch != '/' && ch != '-' && ch != '_' && ch != '.' && !std::isalnum(uch)) {
            return "Invalid UpdateRepository: must be owner/repo or blank: " + value;
        }
    }
    return {};
}

nlohmann::json redactedSettings(const settings::Settings& current) {
    nlohmann::json value = current;
    if (current.ffmpegPath.empty()) {
        if (const auto bundled = settings::effectiveFfmpegPath(current); !bundled.empty()) {
            value["FfmpegPath"] = bundled.string();
        }
    }
    value.erase("AnthropicApiKey");
    value.erase("GeminiApiKey");
    value["hasAnthropicApiKey"] = !current.anthropicApiKey.empty();
    value["hasGeminiApiKey"] = !current.geminiApiKey.empty();
    return value;
}

bool resolvesOnPath(const std::filesystem::path& command) {
    const auto resolved = tools::resolveCommand(command);
    std::error_code ec;
    return resolved != command && std::filesystem::is_regular_file(resolved, ec);
}

struct ToolPathRule {
    const char* key;
    std::vector<std::string> fileNames;
    bool allowCommand;
};

std::string toolPathError(const nlohmann::json& payload) {
    const ToolPathRule rules[] = {
        {"PapyrusCompilerPath", {"PapyrusCompiler.exe"}, false},
        {"XwmaEncodePath", {"xWMAEncode.exe"}, false},
        {"Archive2Path", {"Archive2.exe"}, false},
        {"ClaudeCodePath", {}, true},
        {"FfmpegPath", {}, false},
    };
    for (const auto& rule : rules) {
        const auto it = payload.find(rule.key);
        if (it == payload.end() || !it->is_string()) continue;
        const auto value = trim(it->get<std::string>());
        if (value.empty()) continue;
        const std::filesystem::path path(value);
        std::error_code ec;
        const bool exists = (rule.allowCommand && path.parent_path().empty())
                                ? resolvesOnPath(path)
                                : std::filesystem::is_regular_file(path, ec);
        if (!exists) {
            return std::string("Invalid ") + rule.key + ": not an existing file" +
                   (rule.allowCommand ? " or a command on PATH" : "") + ": " + value;
        }
        if (rule.fileNames.empty()) continue;
        const auto name = toLower(path.filename().string());
        const bool named = std::any_of(rule.fileNames.begin(), rule.fileNames.end(),
                                       [&](const std::string& expected) { return toLower(expected) == name; });
        if (named) continue;
        std::string expected;
        for (const auto& candidate : rule.fileNames) expected += (expected.empty() ? "" : " or ") + candidate;
        return std::string("Invalid ") + rule.key + ": expected " + expected;
    }
    return {};
}

nlohmann::json locationEntry(const std::filesystem::path& configured,
                             const std::filesystem::path& detected,
                             const std::filesystem::path& effective,
                             const std::filesystem::path& environment,
                             const char* fallback) {
    std::error_code ec;
    const bool exists = !effective.empty() && std::filesystem::exists(effective, ec);
    const char* source = effective.empty() ? "missing"
                         : effective == configured ? "custom"
                         : !environment.empty() && effective == environment ? "env"
                         : fallback;
    return {{"configured", fo4::io::utf8(configured)},
            {"detected", fo4::io::utf8(detected)},
            {"effective", fo4::io::utf8(effective)},
            {"exists", exists},
            {"source", source}};
}

std::filesystem::path detectMo2Instance(const std::filesystem::path& localAppData) {
    if (localAppData.empty()) return {};
    std::vector<std::filesystem::path> instances;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(localAppData / "ModOrganizer", ec), end; !ec && it != end;
         it.increment(ec)) {
        std::error_code fileError;
        if (std::filesystem::is_regular_file(it->path() / "ModOrganizer.ini", fileError)) {
            instances.push_back(it->path());
        }
    }
    if (instances.empty()) return {};
    std::sort(instances.begin(), instances.end());
    const auto named = std::find_if(instances.begin(), instances.end(),
                                    [](const std::filesystem::path& path) { return path.filename() == "Fallout 4"; });
    return named != instances.end() ? *named : instances.front();
}

}

SettingsTarget::SettingsTarget(settings::Store& store,
                               settings::SharedSettings& current,
                               platform::Services& platform,
                               process::Runner& runner,
                               std::filesystem::path executablePath)
    : store_(store), shared_(current), platform_(platform), runner_(runner),
      executablePath_(std::move(executablePath)) {}

Result<nlohmann::json> SettingsTarget::invoke(std::string_view method,
                                               const nlohmann::json& args) {
    if (method == "GetSettings") return getSettings();
    if (method == "SaveSettings") return saveSettings(args);
    if (method == "BrowseFolder") return browseFolder(args);
    if (method == "BrowseFile") return browseFile(args);
    if (method == "TestClaude") return testClaude(args);
    if (method == "DetectToolLocations") return detectToolLocations();
    if (method == "RunDoctor") return runDoctor();
    if (method == "CheckWriteGuard") return checkWriteGuard(args);
    return std::unexpected(Error{"UnknownMethod", "Unknown settings RPC method: " + std::string(method)});
}

Result<nlohmann::json> SettingsTarget::getSettings() const {
    return redactedSettings(shared_.snapshot()).dump();
}

Result<nlohmann::json> SettingsTarget::saveSettings(const nlohmann::json& args) {
    const auto* raw = argument(args, 0);
    if (!raw || !raw->is_string()) return nlohmann::json("Invalid settings payload.");

    try {
        const auto payload = nlohmann::json::parse(raw->get<std::string>());
        if (!payload.is_object()) return nlohmann::json("Invalid settings payload.");
        if (auto error = toolPathError(payload); !error.empty()) return nlohmann::json(error);
        if (auto error = fullPathFolderError(payload, "NewPluginFolder"); !error.empty()) return nlohmann::json(error);
        if (auto error = fullPathFolderError(payload, "PrevisOutputFolder"); !error.empty()) return nlohmann::json(error);
        if (auto error = updateRepositoryError(payload); !error.empty()) return nlohmann::json(error);

        return shared_.update([&](settings::Settings& current) {
            updateString(payload, "AiProvider", current.aiProvider);
            updateSecret(payload, "AnthropicApiKey", current.anthropicApiKey);
            updateString(payload, "Model", current.model);
            updateSecret(payload, "GeminiApiKey", current.geminiApiKey);
            updateString(payload, "GeminiModel", current.geminiModel);
            updatePath(payload, "ClaudeCodePath", current.claudeCodePath);
            updateString(payload, "OllamaUrl", current.ollamaUrl);
            updateString(payload, "OllamaModel", current.ollamaModel);
            updatePath(payload, "OutputFolder", current.outputFolder);
            updatePath(payload, "Fallout4Path", current.fallout4Path);
            updatePath(payload, "DataFolder", current.dataFolder);
            updatePath(payload, "Mo2InstancePath", current.mo2InstancePath);
            updatePath(payload, "NewPluginFolder", current.newPluginFolder);
            updatePath(payload, "PrevisOutputFolder", current.previsOutputFolder);
            updatePath(payload, "CkWikiPath", current.ckWikiPath);
            updatePath(payload, "PapyrusCompilerPath", current.papyrusCompilerPath);
            updatePath(payload, "PapyrusBaseImports", current.papyrusBaseImports);
            updatePath(payload, "FfmpegPath", current.ffmpegPath);
            updatePath(payload, "XwmaEncodePath", current.xwmaEncodePath);
            updatePath(payload, "Archive2Path", current.archive2Path);
            updateBool(payload, "ReadLargePluginsIntoMemory", current.readLargePluginsIntoMemory);
            updateBool(payload, "AutoCheckUpdates", current.autoCheckUpdates);
            if (const auto it = payload.find("UpdateRepository"); it != payload.end() && it->is_string()) {
                current.updateRepository = trim(it->get<std::string>());
            }

            auto saved = store_.save(current);
            if (!saved) return nlohmann::json("Save failed: " + saved.error().message);
            return nlohmann::json("Settings saved.");
        });
    } catch (const std::exception& ex) {
        return nlohmann::json("Save failed: " + std::string(ex.what()));
    }
}

Result<nlohmann::json> SettingsTarget::browseFolder(const nlohmann::json& args) {
    const auto title = stringArgument(args, 0);
    const auto current = stringArgument(args, 1);
    platform::FileDialogOptions options;
    options.title = title.empty() ? "Choose a folder" : title;
    if (!current.empty() && std::filesystem::is_directory(current)) options.initialPath = current;
    return pathResult(platform_.pickFolder(options));
}

Result<nlohmann::json> SettingsTarget::browseFile(const nlohmann::json& args) {
    platform::FileDialogOptions options;
    options.title = stringArgument(args, 0);
    options.filter = stringArgument(args, 1);
    const auto current = stringArgument(args, 2);
    if (!current.empty() && std::filesystem::is_regular_file(current)) options.initialPath = current;
    return pathResult(platform_.pickFile(options));
}

Result<nlohmann::json> SettingsTarget::testClaude(const nlohmann::json& args) {
    auto path = trim(stringArgument(args, 0));
    if (path.empty()) path = "claude";

    process::Request request;
#if defined(_WIN32)
    const auto executable = tools::resolveCommand(path);
    const auto text = executable.string();
    if (const auto extension = toLower(executable.extension().string()); extension == ".cmd" || extension == ".bat") {
        if (text.find_first_of("\"&|<>^%") != std::string::npos) {
            return nlohmann::json("Refused: a .cmd or .bat path cannot contain \" & | < > ^ % because cmd.exe would interpret them. Point ClaudeCodePath at claude.exe instead.");
        }
        request.executable = "cmd.exe";
        request.arguments = {"/d", "/s", "/c", "\"" + text + "\" --version"};
    } else {
        request.executable = executable;
        request.arguments = {"--version"};
    }
#else
    request.executable = path;
    request.arguments = {"--version"};
#endif
    request.timeout = std::chrono::seconds(30);
    auto run = runner_.run(request);
    if (!run) return nlohmann::json("Not found: " + run.error().message);
    if (run->timedOut) return nlohmann::json("claude --version timed out after 30s.");
    if (run->exitCode != 0) return nlohmann::json("claude ran but returned an error.");
    return nlohmann::json("Found: " + trim(run->stdOut));
}

Result<nlohmann::json> SettingsTarget::detectToolLocations() const {
    const auto current = shared_.snapshot();
    auto defaults = current;
    defaults.ckWikiPath.clear();
    defaults.ffmpegPath.clear();
    defaults.xwmaEncodePath.clear();
    defaults.papyrusCompilerPath.clear();
    defaults.archive2Path.clear();
    const settings::SharedSettings toolDefaults(defaults);
    defaults.fallout4Path.clear();
    const settings::SharedSettings rootDefaults(defaults);
    const tools::Locator locator(shared_, executablePath_);
    const tools::Locator toolDetector(toolDefaults, executablePath_);
    const tools::Locator rootDetector(rootDefaults, executablePath_);

    nlohmann::json result = nlohmann::json::object();
    const auto root = locator.fallout4Root();
    result["fallout4Path"] = locationEntry(current.fallout4Path, rootDetector.fallout4Root(), root,
                                           locator.environmentPath("FALLOUT4_PATH"), "auto");

    const auto detectedMo2 = detectMo2Instance(locator.environmentPath("LOCALAPPDATA"));
    const auto instance = current.mo2InstancePath.empty() ? detectedMo2 : current.mo2InstancePath;
    result["mo2Instance"] = locationEntry(current.mo2InstancePath, detectedMo2, instance, {}, "auto");

    std::filesystem::path gameData;
    std::filesystem::path mods = instance.empty() ? std::filesystem::path{} : instance / "mods";
    if (!instance.empty()) {
        if (const auto info = mo2::readInstanceInfo(instance)) {
            gameData = info->gameDataFolder;
            mods = info->modsFolder;
        }
    }
    const auto detectedData = !gameData.empty() ? gameData
                              : root.empty()    ? std::filesystem::path{}
                                                : root / "Data";
    result["dataFolder"] = locationEntry(current.dataFolder, detectedData,
                                         current.dataFolder.empty() ? detectedData : current.dataFolder, {},
                                         "derived");
    const auto derivedFolder = [&](const char* key, const std::filesystem::path& configured, const char* folder) {
        const auto detected = mods.empty() ? std::filesystem::path{} : mods / folder;
        result[key] = locationEntry(configured, detected, configured.empty() ? detected : configured, {}, "derived");
    };
    derivedFolder("newPluginFolder", current.newPluginFolder, "FO4IDE New Plugins");
    derivedFolder("previsOutputFolder", current.previsOutputFolder, "FO4IDE Previs");

    const struct {
        const char* key;
        tools::Tool tool;
        const char* environment;
        std::filesystem::path configured;
    } toolKeys[] = {
        {"ckWikiPath", tools::Tool::CkWiki, "CK_WIKI_PATH", current.ckWikiPath},
        {"ffmpegPath", tools::Tool::Ffmpeg, "FFMPEG_PATH", current.ffmpegPath},
        {"xwmaEncodePath", tools::Tool::XwmaEncode, "XWMAENCODE_PATH", current.xwmaEncodePath},
        {"papyrusCompilerPath", tools::Tool::PapyrusCompiler, "PAPYRUS_COMPILER_PATH", current.papyrusCompilerPath},
        {"archive2Path", tools::Tool::Archive2, "ARCHIVE2_PATH", current.archive2Path},
    };
    for (const auto& entry : toolKeys) {
        result[entry.key] = locationEntry(entry.configured, toolDetector.resolve(entry.tool),
                                          locator.resolve(entry.tool), locator.environmentPath(entry.environment),
                                          "auto");
    }
    return nlohmann::json(result.dump());
}

Result<nlohmann::json> SettingsTarget::runDoctor() const {
    DoctorOptions options;
    options.settings = shared_.snapshot();
    options.executablePath = executablePath_;
    const auto report = runDoctorChecks(options);
    return nlohmann::json(report.toJson().dump());
}

Result<nlohmann::json> SettingsTarget::checkWriteGuard(const nlohmann::json& args) const {
    const auto targetPath = trim(stringArgument(args, 0));
    bool allowOverride = false;
    if (const auto* flag = argument(args, 1); flag != nullptr && flag->is_boolean()) {
        allowOverride = flag->get<bool>();
    }
    const auto current = shared_.snapshot();
    const tools::Locator locator(shared_, executablePath_);
    const auto falloutRoot = !current.fallout4Path.empty() ? current.fallout4Path : locator.fallout4Root();
    WriteGuardOptions options;
    options.gameDataDirectory = !current.dataFolder.empty()
                                    ? current.dataFolder
                                    : (!falloutRoot.empty() ? falloutRoot / "Data" : std::filesystem::path{});
    options.allowOverride = allowOverride;
    const auto verdict = evaluateGameDataWriteGuard(std::filesystem::path(targetPath), options);
    return nlohmann::json(verdict.toJson().dump());
}

std::string geometryBatchProgressJson(int done, int total, assets::ArchiveIndexProgress index) {
    const bool indexing = index.phase == assets::ArchiveIndexPhase::indexing;
    return nlohmann::json{
        {"done", done},
        {"total", total},
        {"phase", indexing ? "indexing" : "converting"},
        {"indexDone", index.done},
        {"indexTotal", index.total}}.dump();
}

CellTarget::CellTarget(plugin::IPluginBackend& backend,
                       assets::NifService& nif,
                       assets::TextureResolver& textures)
    : records_(backend, "cell"), nif_(nif), textures_(textures) {}

Result<nlohmann::json> CellTarget::invoke(std::string_view method,
                                          const nlohmann::json& args) {
    if (method == "GetGeometryBatch") {
        try {
            const auto parsed = nlohmann::json::parse(stringArgument(args, 0));
            if (!parsed.is_array()) {
                return nlohmann::json(nlohmann::json{
                    {"error", "Error: GetGeometryBatch expects a JSON array of model paths."}}
                                          .dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
            }
            std::vector<std::string> paths;
            for (const auto& entry : parsed) {
                if (entry.is_string()) paths.push_back(entry.get<std::string>());
            }
            return nlohmann::json(geometryBatch(paths));
        } catch (const std::exception& ex) {
            return nlohmann::json(
                nlohmann::json{{"error", "Error: " + std::string(ex.what())}}
                    .dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
        } catch (...) {
            return nlohmann::json(
                nlohmann::json{{"error", "Error: unknown failure resolving geometry"}}.dump());
        }
    }
    if (method == "GetCollisionGeometry") {
        const auto failure = [](const std::string& message) {
            return nlohmann::json(nlohmann::json{{"error", message}}.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
        };
        try {
            const auto model = trim(stringArgument(args, 0));
            if (model.empty()) return failure("Error: GetCollisionGeometry expects a model path.");
            const auto resolved = textures_.resolveNif(model);
            if (!resolved) return failure("Not found (loose or in any indexed archive).");
            auto geometry = collision_.geometry(*resolved);
            if (!geometry) return failure("Error: " + geometry.error().message);
            return nlohmann::json(std::move(*geometry));
        } catch (const std::exception& ex) {
            return failure(std::string("Error: ") + ex.what());
        } catch (...) {
            return failure("Error: unknown failure reading collision");
        }
    }
    if (method == "GetGeometryBatchProgress") {
        return nlohmann::json(geometryBatchProgressJson(
            geoBatchDone_.load(std::memory_order_relaxed),
            geoBatchTotal_.load(std::memory_order_relaxed),
            textures_.archiveIndexProgress()));
    }
    if (method == "GetTexture") {
        try {
            const auto model = stringArgument(args, 0);
            const auto known = trim(model);
            if (known.empty()) {
                return nlohmann::json(textures_.getTexturePngDataUrl("", stringArgument(args, 1), ""));
            }
            std::string nifPath;
            std::error_code ec;
            if (std::filesystem::path(known).is_absolute() && std::filesystem::is_regular_file(known, ec)) {
                nifPath = known;
            } else {
                const auto resolved = textures_.resolveNif(model);
                if (!resolved) return nlohmann::json(std::string{});
                nifPath = resolved->string();
            }
            return nlohmann::json(textures_.getTexturePngDataUrl(nifPath, stringArgument(args, 1), ""));
        } catch (const std::exception&) {
            return nlohmann::json(std::string{});
        } catch (...) {
            return nlohmann::json(std::string{});
        }
    }
    if (method == "GetCellTimings") {
        nlohmann::json batch;
        assets::TextureResolverStats since{};
        {
            std::lock_guard<std::mutex> guard(batchMutex_);
            batch = lastBatch_;
            since = batchEndStats_;
        }
        const auto now = textures_.stats();
        const auto delta = [](std::uint64_t current, std::uint64_t then) {
            return current > then ? current - then : std::uint64_t{0};
        };
        const auto ms = [](std::uint64_t ns) { return static_cast<double>(ns) / 1e6; };
        nlohmann::json textures{
            {"textureCalls", delta(now.textureCalls, since.textureCalls)},
            {"decodeMs", ms(delta(now.decodeNs, since.decodeNs))},
            {"pngWriteMs", ms(delta(now.pngWriteNs, since.pngWriteNs))},
            {"base64Ms", ms(delta(now.base64Ns, since.base64Ns))}};
        return nlohmann::json(nlohmann::json{{"batch", batch}, {"textures", textures}}.dump());
    }
    return records_.invoke(method, args);
}

std::string CellTarget::geometryBatch(const std::vector<std::string>& relModelPaths) {
    std::vector<std::string> unique;
    std::vector<std::pair<std::string, std::size_t>> requested;
    std::vector<std::size_t> uses;
    {
        std::map<std::string, std::size_t> slotOf;
        for (const auto& raw : relModelPaths) {
            auto path = trim(raw);
            if (path.empty()) continue;
            const auto [slot, inserted] = slotOf.try_emplace(toLower(path), unique.size());
            if (inserted) {
                unique.push_back(std::move(path));
                uses.push_back(0);
            }
            ++uses[slot->second];
            requested.emplace_back(raw, slot->second);
        }
    }

    const int total = static_cast<int>(unique.size());
    geoBatchTotal_.store(total, std::memory_order_relaxed);
    geoBatchDone_.store(0, std::memory_order_relaxed);

    const auto batchStart = core::StageClock::now();
    const auto before = textures_.stats();
    const auto currentEpoch = textures_.rootsEpoch();
    std::vector<nlohmann::json> results(unique.size());
    std::vector<std::uint64_t> itemNs(unique.size(), 0);
    std::atomic<std::uint64_t> convertNs{0};
    auto& materials = textures_.bgsmMemo();

    std::vector<std::size_t> misses;
    misses.reserve(unique.size());
    {
        std::lock_guard<std::mutex> guard(geoCacheMutex_);
        if (geoCacheEpoch_ != currentEpoch) {
            geoCache_.clear();
            geoCacheEpoch_ = currentEpoch;
        }
        for (std::size_t i = 0; i < unique.size(); ++i) {
            const auto found = geoCache_.find(toLower(unique[i]));
            if (found != geoCache_.end()) {
                results[i] = found->second;
                geoBatchDone_.fetch_add(1, std::memory_order_relaxed);
            } else {
                misses.push_back(i);
            }
        }
    }

    const auto processOne = [&](std::size_t i) {
        const auto itemStart = core::StageClock::now();
        try {
            const auto resolved = textures_.readNifBytes(unique[i]);
            if (!resolved) {
                results[i] = nlohmann::json{{"error", "Not found (loose or in any indexed archive)."}};
            } else {
                nlohmann::json entry;
                std::string errorText;
                bool ok = false;
                {
                    core::ScopedNs convert(convertNs);
                    auto geo = nif_.geometryJsonFromBytes(resolved->bytes, true, false);
                    if (geo) {
                        entry = std::move(*geo);
                        ok = entry.is_object();
                    } else {
                        errorText = "Error: " + geo.error().message;
                    }
                }
                if (ok) {
                    assets::attachShapeMaterials(entry, resolved->sourcePath, textures_, materials);
                    {
                        std::lock_guard<std::mutex> guard(geoCacheMutex_);
                        if (geoCacheEpoch_ == currentEpoch) {
                            if (geoCache_.size() >= 1024) geoCache_.clear();
                            geoCache_.emplace(toLower(unique[i]), entry);
                        }
                    }
                    results[i] = std::move(entry);
                } else {
                    results[i] = nlohmann::json{{"error", errorText}};
                }
            }
        } catch (const std::exception& ex) {
            results[i] = nlohmann::json{{"error", std::string("Error: ") + ex.what()},
                                        {"type", "GeometryBatchItemFailed"}};
        } catch (...) {
            results[i] = nlohmann::json{{"error", "Error: unknown failure resolving geometry"},
                                        {"type", "GeometryBatchItemFailed"}};
        }
        itemNs[i] = core::elapsedNs(itemStart);
        geoBatchDone_.fetch_add(1, std::memory_order_relaxed);
    };

    unsigned int hardware = std::thread::hardware_concurrency();
    if (hardware == 0) hardware = 1;
    const unsigned int degree = std::min<unsigned int>(
        {hardware, 16u, static_cast<unsigned int>(std::max<std::size_t>(misses.size(), 1))});

    if (degree <= 1) {
        for (const std::size_t i : misses) processOne(i);
    } else {
        std::atomic<std::size_t> next{0};
        std::vector<std::jthread> workers;
        workers.reserve(degree);
        try {
            for (unsigned int w = 0; w < degree; ++w) {
                workers.emplace_back([&] {
                    for (;;) {
                        const std::size_t slot = next.fetch_add(1, std::memory_order_relaxed);
                        if (slot >= misses.size()) break;
                        processOne(misses[slot]);
                    }
                });
            }
        } catch (const std::system_error&) {
        }
    }
    for (const std::size_t i : misses) {
        if (results[i].is_null()) processOne(i);
    }

    const auto wallNs = core::elapsedNs(batchStart);
    std::uint64_t threadSumNs = 0;
    std::uint64_t slowestNs = 0;
    std::size_t slowest = 0;
    std::size_t errors = 0;
    for (std::size_t i = 0; i < unique.size(); ++i) {
        threadSumNs += itemNs[i];
        if (itemNs[i] > slowestNs) {
            slowestNs = itemNs[i];
            slowest = i;
        }
        if (results[i].is_object() && results[i].contains("error")) ++errors;
    }
    const auto after = textures_.stats();
    const auto delta = [](std::uint64_t now, std::uint64_t then) {
        return now > then ? now - then : std::uint64_t{0};
    };
    const auto ms = [](std::uint64_t ns) { return static_cast<double>(ns) / 1e6; };
    const auto indexNs = delta(after.indexNs, before.indexNs);
    const auto extractNs = delta(after.extractNs, before.extractNs);
    const auto nestedNs = indexNs + extractNs;
    const auto resolveNs = delta(after.resolveNs, before.resolveNs);
    const std::string slowestPath = unique.empty() ? std::string{} : unique[slowest];

    nlohmann::json geometryMap = nlohmann::json::object();
    for (const auto& [raw, slot] : requested) {
        geometryMap[raw] = --uses[slot] == 0 ? std::move(results[slot]) : results[slot];
    }
    nlohmann::json payload;
    payload["count"] = total;
    payload["geometry"] = std::move(geometryMap);

    nlohmann::json timings{
        {"meshes", total},
        {"errors", errors},
        {"wallMs", ms(wallNs)},
        {"threadSumMs", ms(threadSumNs)},
        {"slowestMs", ms(slowestNs)},
        {"slowestPath", slowestPath},
        {"indexMs", ms(indexNs)},
        {"resolveMs", ms(resolveNs > nestedNs ? resolveNs - nestedNs : std::uint64_t{0})},
        {"extractMs", ms(extractNs)},
        {"convertMs", ms(convertNs.load(std::memory_order_relaxed))},
        {"resolver", {
            {"lookups", delta(after.lookups, before.lookups)},
            {"memoHits", delta(after.memoHits, before.memoHits)},
            {"memoMisses", delta(after.memoMisses, before.memoMisses)},
            {"archiveOpens", delta(after.archiveOpens, before.archiveOpens)},
            {"extractCount", delta(after.extractCount, before.extractCount)},
            {"extractCacheHits", delta(after.extractCacheHits, before.extractCacheHits)},
            {"pngMemoHits", delta(after.pngMemoHits, before.pngMemoHits)}}}};

    const auto dumpStart = core::StageClock::now();
    std::string text = payload.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    timings["dumpMs"] = ms(core::elapsedNs(dumpStart));
    timings["jsonBytes"] = text.size();
    {
        std::lock_guard<std::mutex> guard(batchMutex_);
        lastBatch_ = timings;
        batchEndStats_ = textures_.stats();
    }
    text.pop_back();
    text += ",\"timings\":" + timings.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + "}";
    return text;
}

}
