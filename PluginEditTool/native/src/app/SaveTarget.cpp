#include <fo4ide/app/SaveTarget.hpp>

#include "ServiceTargetSupport.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <fo4ide/tools/GameWriteGuard.hpp>

#include <fo4/save/papyrus_section.hpp>
#include <fo4/save/save_cleaner.hpp>
#include <fo4/save/save_file.hpp>
#include <fo4/text/encoding.hpp>

namespace fo4ide::app {

namespace {

constexpr std::size_t kMaxChangeFormsReturned = 4000U;

std::string asciiLowerText(std::string value) {
    std::ranges::transform(value, value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

bool hasFosExtension(const std::filesystem::path& path) {
    return asciiLowerText(path.extension().string()) == ".fos";
}

bool gameProcessRunning(const std::vector<std::string>& processes) {
    return std::ranges::any_of(processes, [](const std::string& name) {
        return asciiLowerText(name) == "fallout4.exe";
    });
}

std::string formatFormIdHex(std::uint32_t formId) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08X", static_cast<unsigned int>(formId));
    return std::string(buf);
}

std::string f4seStatusString(fo4::save::F4seCosaveStatus status) {
    switch (status) {
        case fo4::save::F4seCosaveStatus::Valid:
            return "valid";
        case fo4::save::F4seCosaveStatus::Corrupt:
            return "corrupt";
        case fo4::save::F4seCosaveStatus::Missing:
            break;
    }
    return "missing";
}

bool readFileBytes(const std::filesystem::path& path,
                   std::vector<std::byte>& out,
                   std::string& error) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input.is_open()) {
        error = "Failed to open save file: " + path.string();
        return false;
    }
    const auto endPos = input.tellg();
    if (endPos < 0) {
        error = "Failed to determine save file size: " + path.string();
        return false;
    }
    const auto size = static_cast<std::size_t>(endPos);
    std::vector<std::byte> buffer(size);
    input.seekg(0, std::ios::beg);
    if (size > 0U &&
        !input.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(size))) {
        error = "Failed to read save file bytes: " + path.string();
        return false;
    }
    out = std::move(buffer);
    return true;
}

struct RemovedPluginIndices {
    std::unordered_set<std::uint8_t> full;
    std::unordered_set<std::uint16_t> light;
    std::unordered_set<std::string> missingFullFolded;
    std::unordered_set<std::string> missingLightFolded;
};

RemovedPluginIndices buildRemovedPluginIndices(const fo4::save::SaveHeader& header,
                                               const std::vector<std::string>& activeLoadOrder) {
    RemovedPluginIndices out;
    if (activeLoadOrder.empty()) {
        return out;
    }
    std::unordered_set<std::string> activeFolded;
    activeFolded.reserve(activeLoadOrder.size());
    for (const auto& name : activeLoadOrder) {
        activeFolded.insert(fo4::text::fold(name));
    }
    for (std::size_t i = 0; i < header.plugins.size(); ++i) {
        const auto folded = fo4::text::fold(header.plugins[i]);
        if (activeFolded.find(folded) == activeFolded.end()) {
            out.missingFullFolded.insert(folded);
            if (i < 254U) {
                out.full.insert(static_cast<std::uint8_t>(i));
            }
        }
    }
    for (std::size_t i = 0; i < header.light_plugins.size(); ++i) {
        const auto folded = fo4::text::fold(header.light_plugins[i]);
        if (activeFolded.find(folded) == activeFolded.end()) {
            out.missingLightFolded.insert(folded);
            if (i <= 0x0FFFU) {
                out.light.insert(static_cast<std::uint16_t>(i));
            }
        }
    }
    return out;
}

bool isOrphanChangeForm(const fo4::save::ChangeFormHeader& form,
                        std::span<const std::uint32_t> formIdArray,
                        const RemovedPluginIndices& removed,
                        std::uint32_t& resolvedFormIdOut) {
    const auto refType = form.ref_id_type();
    resolvedFormIdOut = fo4::save::resolve_ref_id(form.ref_id, formIdArray);
    if (refType == 3U) {
        return true;
    }
    if (refType == 0U && resolvedFormIdOut == 0U) {
        return true;
    }
    if (resolvedFormIdOut == 0U) {
        return false;
    }
    const auto topByte = static_cast<std::uint8_t>((resolvedFormIdOut >> 24) & 0xFFU);
    if (topByte == 0xFFU) {
        return false;
    }
    if (topByte == 0xFEU) {
        const auto lightIndex = static_cast<std::uint16_t>((resolvedFormIdOut >> 12) & 0x0FFFU);
        return removed.light.find(lightIndex) != removed.light.end();
    }
    return removed.full.find(topByte) != removed.full.end();
}

const nlohmann::json* resolveOptionsObject(const nlohmann::json& args) {
    if (support::rpcArgsAreNamed(args)) {
        const auto& row = support::rpcNamedRow(args);
        if (const auto it = row.find("options"); it != row.end() && it->is_object()) {
            return &*it;
        }
        return &row;
    }
    if (const auto* arg1 = support::argument(args, 1); arg1 != nullptr && arg1->is_object()) {
        return arg1;
    }
    return nullptr;
}

bool jsonBoolOption(const nlohmann::json* obj, std::string_view key, bool fallback) {
    if (obj == nullptr || !obj->is_object()) return fallback;
    const auto it = obj->find(std::string(key));
    if (it == obj->end() || !it->is_boolean()) return fallback;
    return it->get<bool>();
}

Result<fo4::save::SaveCleanOptions> parseCleanOptions(
    const nlohmann::json* optionsObj,
    bool dryRun,
    std::vector<std::string> activeLoadOrder) {
    fo4::save::SaveCleanOptions options;
    options.dry_run = dryRun;
    options.purge_unattached_instances = jsonBoolOption(optionsObj, "purgeUnattachedInstances", true);
    options.purge_undefined_elements = jsonBoolOption(optionsObj, "purgeUndefinedElements", true);
    options.purge_orphan_change_forms = jsonBoolOption(optionsObj, "purgeOrphanChangeForms", false);
    options.active_load_order = std::move(activeLoadOrder);

    if (optionsObj != nullptr && optionsObj->is_object()) {
        if (const auto it = optionsObj->find("terminateThreadIds"); it != optionsObj->end()) {
            if (!it->is_array()) {
                return std::unexpected(Error{"InvalidArgument", "terminateThreadIds must be an array"});
            }
            for (const auto& entry : *it) {
                if (!entry.is_number_integer() && !entry.is_number_unsigned()) {
                    return std::unexpected(Error{"InvalidArgument", "terminateThreadIds entries must be integers"});
                }
                const auto val = entry.get<std::int64_t>();
                if (val < 0 || val > static_cast<std::int64_t>(std::numeric_limits<std::uint32_t>::max())) {
                    return std::unexpected(Error{"InvalidArgument", "terminateThreadIds entry out of uint32 range"});
                }
                options.terminate_thread_ids.push_back(static_cast<std::uint32_t>(val));
            }
        }

        if (const auto it = optionsObj->find("globalEdits"); it != optionsObj->end()) {
            if (!it->is_array()) {
                return std::unexpected(Error{"InvalidArgument", "globalEdits must be an array"});
            }
            for (const auto& entry : *it) {
                if (!entry.is_object()) {
                    return std::unexpected(Error{"InvalidArgument", "globalEdits entries must be objects"});
                }
                const auto formIt = entry.find("formId");
                const auto valIt = entry.find("value");
                if (formIt == entry.end() || (!formIt->is_number_integer() && !formIt->is_number_unsigned()) ||
                    valIt == entry.end() || !valIt->is_number()) {
                    return std::unexpected(Error{
                        "InvalidArgument",
                        "Each globalEdits entry requires integer formId and numeric value"
                    });
                }
                const auto rawFormId = formIt->get<std::int64_t>();
                if (rawFormId < 0 ||
                    rawFormId > static_cast<std::int64_t>(std::numeric_limits<std::uint32_t>::max())) {
                    return std::unexpected(Error{"InvalidArgument", "globalEdits formId out of uint32 range"});
                }
                const double numericValue = valIt->get<double>();
                if (!std::isfinite(numericValue)) {
                    return std::unexpected(Error{"InvalidArgument", "globalEdits value must be finite"});
                }
                fo4::save::GlobalVariableEdit edit;
                edit.form_id = static_cast<std::uint32_t>(rawFormId);
                edit.value = static_cast<float>(numericValue);
                options.global_edits.push_back(edit);
            }
        }
    }

    return options;
}

std::string buildCleanSummary(const fo4::save::SaveCleanResult& result, bool backupCreated) {
    std::ostringstream oss;
    oss << (result.dry_run ? "Dry-run preview: " : "Save cleaned: ");
    std::vector<std::string> parts;
    if (result.removed_unattached_instances > 0U) {
        parts.push_back(std::to_string(result.removed_unattached_instances) + " unattached script instance(s)");
    }
    if (result.removed_undefined_elements > 0U) {
        parts.push_back(std::to_string(result.removed_undefined_elements) + " undefined element(s)");
    }
    if (result.terminated_threads > 0U) {
        parts.push_back(std::to_string(result.terminated_threads) + " active thread(s) terminated");
    }
    if (result.removed_orphan_change_forms > 0U) {
        parts.push_back(std::to_string(result.removed_orphan_change_forms) + " orphan ChangeForm(s)");
    }
    if (result.edited_globals > 0U) {
        parts.push_back(std::to_string(result.edited_globals) + " global variable(s) updated");
    }
    if (parts.empty()) {
        oss << "no changes required.";
    } else {
        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (i > 0U) oss << ", ";
            oss << parts[i];
        }
        oss << ".";
    }
    if (!result.dry_run && backupCreated) {
        oss << " Backup (.bak) created.";
    }
    return oss.str();
}

nlohmann::json serializeCleanResult(const fo4::save::SaveCleanResult& result,
                                    bool backupCreated,
                                    const std::filesystem::path& outputPath) {
    const std::int64_t bytesSaved = static_cast<std::int64_t>(result.original_size) -
                                    static_cast<std::int64_t>(result.cleaned_size);
    return nlohmann::json{
        {"dryRun", result.dry_run},
        {"removedUnattachedInstances", result.removed_unattached_instances},
        {"removedUndefinedElements", result.removed_undefined_elements},
        {"terminatedThreads", result.terminated_threads},
        {"removedOrphanChangeForms", result.removed_orphan_change_forms},
        {"editedGlobals", result.edited_globals},
        {"originalSize", result.original_size},
        {"cleanedSize", result.cleaned_size},
        {"bytesSaved", bytesSaved},
        {"backupCreated", backupCreated},
        {"outputPath", outputPath.string()},
        {"summary", buildCleanSummary(result, backupCreated)}
    };
}

}  // namespace

SaveTarget::SaveTarget(platform::Services& platform,
                       LoadOrderProvider loadOrderProvider,
                       RunningProcessProbe runningProcesses)
    : platform_(platform),
      loadOrderProvider_(std::move(loadOrderProvider)),
      runningProcesses_(std::move(runningProcesses)) {}

Result<nlohmann::json> SaveTarget::invoke(std::string_view method, const nlohmann::json& args) {
    if (method == "BrowseForSave") return browseForSave(args);
    if (method == "AnalyzeSave") return analyzeSave(args);
    if (method == "PreviewClean") return previewClean(args);
    if (method == "ApplyClean") return applyClean(args);
    return std::unexpected(Error{"UnknownMethod", "Unknown save RPC method"});
}

std::vector<std::string> SaveTarget::resolveActiveLoadOrder(const nlohmann::json* overrideArray) const {
    if (overrideArray != nullptr && overrideArray->is_array()) {
        std::vector<std::string> result;
        result.reserve(overrideArray->size());
        for (const auto& item : *overrideArray) {
            if (item.is_string()) {
                auto name = support::trim(item.get<std::string>());
                if (!name.empty()) result.push_back(std::move(name));
            }
        }
        return result;
    }
    if (loadOrderProvider_) {
        return loadOrderProvider_();
    }
    return {};
}

Result<nlohmann::json> SaveTarget::browseForSave(const nlohmann::json& args) const {
    const auto initialDir = support::trim(support::stringField(args, 0, "initialPath"));
    platform::FileDialogOptions options;
    options.title = "Open Fallout 4 Save (.fos)";
    options.filter = "Fallout 4 Saves (*.fos)|*.fos|All Files (*.*)|*.*";
    if (!initialDir.empty()) {
        options.initialPath = std::filesystem::path(initialDir);
    }
    return support::pathResult(platform_.pickFile(options));
}

Result<nlohmann::json> SaveTarget::analyzeSave(const nlohmann::json& args) const {
    const auto pathText = support::trim(support::stringField(args, 0, "path"));
    if (pathText.empty()) {
        return std::unexpected(Error{"InvalidArgument", "Save file path is required"});
    }
    const std::filesystem::path fosPath(pathText);
    std::error_code ec;
    if (!std::filesystem::exists(fosPath, ec) || !std::filesystem::is_regular_file(fosPath, ec)) {
        return std::unexpected(Error{"FileNotFound", "Save file not found: " + fosPath.string()});
    }

    const nlohmann::json* loadOrderOverride = support::fieldArgument(args, 1, "activeLoadOrder");
    const auto activeLoadOrder = resolveActiveLoadOrder(loadOrderOverride);

    fo4::save::SaveHealthReport health;
    std::string error;
    if (!fo4::save::analyze_save_health_file(fosPath, activeLoadOrder, health, error)) {
        return std::unexpected(Error{"SaveAnalyzeFailed", error});
    }

    std::vector<std::byte> fosBytes;
    if (!readFileBytes(fosPath, fosBytes, error)) {
        return std::unexpected(Error{"SaveReadFailed", error});
    }

    fo4::save::SaveFile save;
    if (!fo4::save::parse_save_file(fosBytes, save, error)) {
        return std::unexpected(Error{"SaveParseFailed", error});
    }

    const auto removed = buildRemovedPluginIndices(save.header, activeLoadOrder);

    nlohmann::json pluginsJson = nlohmann::json::array();
    for (std::size_t i = 0; i < save.header.plugins.size(); ++i) {
        const auto& name = save.header.plugins[i];
        const bool isMissing = removed.missingFullFolded.find(fo4::text::fold(name)) !=
                               removed.missingFullFolded.end();
        pluginsJson.push_back({
            {"name", name},
            {"isLight", false},
            {"index", static_cast<std::uint32_t>(i)},
            {"missing", isMissing}
        });
    }
    for (std::size_t i = 0; i < save.header.light_plugins.size(); ++i) {
        const auto& name = save.header.light_plugins[i];
        const bool isMissing = removed.missingLightFolded.find(fo4::text::fold(name)) !=
                               removed.missingLightFolded.end();
        pluginsJson.push_back({
            {"name", name},
            {"isLight", true},
            {"index", static_cast<std::uint32_t>(i)},
            {"missing", isMissing}
        });
    }

    nlohmann::json scriptsJson = nlohmann::json::array();
    if (save.papyrus.has_value()) {
        const auto& papyrus = *save.papyrus;
        std::unordered_map<std::string, std::uint32_t> instanceCounts;
        std::unordered_map<std::string, std::uint32_t> unattachedCounts;
        for (const auto& inst : papyrus.instances) {
            const auto key = fo4::text::fold(inst.script_name);
            ++instanceCounts[key];
            if (fo4::save::is_unattached_instance(inst, save.form_id_array)) {
                ++unattachedCounts[key];
            }
        }
        std::unordered_set<std::string> seenFolded;
        for (const auto& def : papyrus.scripts) {
            const auto key = fo4::text::fold(def.name);
            seenFolded.insert(key);
            scriptsJson.push_back({
                {"name", def.name},
                {"type", def.type},
                {"memberCount", def.member_count},
                {"instanceCount", instanceCounts[key]},
                {"unattachedCount", unattachedCounts[key]},
                {"undefined", fo4::save::is_undefined_script_name(def.name)}
            });
        }
        for (const auto& inst : papyrus.instances) {
            const auto key = fo4::text::fold(inst.script_name);
            if (seenFolded.insert(key).second) {
                scriptsJson.push_back({
                    {"name", inst.script_name},
                    {"type", ""},
                    {"memberCount", 0U},
                    {"instanceCount", instanceCounts[key]},
                    {"unattachedCount", unattachedCounts[key]},
                    {"undefined", true}
                });
            }
        }
    }

    nlohmann::json threadsJson = nlohmann::json::array();
    for (const auto& thread : health.active_threads) {
        nlohmann::json framesJson = nlohmann::json::array();
        for (const auto& frame : thread.frames) {
            framesJson.push_back({
                {"scriptName", frame.script_name},
                {"baseName", frame.base_name},
                {"stateName", frame.state_name},
                {"instructionPointer", frame.instruction_pointer},
                {"ownerInstanceId", frame.owner_instance_id},
                {"variableCount", frame.variable_count}
            });
        }
        threadsJson.push_back({
            {"threadId", thread.thread_id},
            {"hasStack", thread.has_stack != 0U},
            {"stackFlags", thread.stack_flags},
            {"frameCount", static_cast<std::uint32_t>(thread.frames.size())},
            {"frames", std::move(framesJson)}
        });
    }

    nlohmann::json globalsJson = nlohmann::json::array();
    if (const auto* globalsEntry = save.find_global_data(fo4::save::k_global_data_type_globals)) {
        const auto payload = fo4::save::SaveFile::global_data_bytes(fosBytes, *globalsEntry);
        std::vector<fo4::save::GlobalVariableEntry> globals;
        std::string ignoredErr;
        if (fo4::save::parse_global_variables(payload, save.form_id_array, globals, ignoredErr)) {
            for (const auto& entry : globals) {
                globalsJson.push_back({
                    {"formId", entry.form_id},
                    {"formIdHex", formatFormIdHex(entry.form_id)},
                    {"value", entry.value}
                });
            }
        }
    }

    nlohmann::json changeFormsJson = nlohmann::json::array();
    const std::size_t changeFormLimit = std::min(save.change_forms.size(), kMaxChangeFormsReturned);
    for (std::size_t i = 0; i < changeFormLimit; ++i) {
        const auto& form = save.change_forms[i];
        std::uint32_t resolvedFormId = 0U;
        const bool orphan = isOrphanChangeForm(form, save.form_id_array, removed, resolvedFormId);
        changeFormsJson.push_back({
            {"index", static_cast<std::uint32_t>(i)},
            {"formId", resolvedFormId},
            {"formIdHex", formatFormIdHex(resolvedFormId)},
            {"formType", form.form_type},
            {"changeFlags", form.change_flags},
            {"version", form.version},
            {"storedLength", form.stored_length},
            {"uncompressedLength", form.uncompressed_length},
            {"compressed", form.is_compressed()},
            {"orphan", orphan}
        });
    }

    return nlohmann::json{
        {"path", fosPath.string()},
        {"fileSize", fosBytes.size()},
        {"activeLoadOrderCount", activeLoadOrder.size()},
        {"header", {
            {"saveVersion", save.header.version},
            {"saveNumber", save.header.save_number},
            {"playerName", save.header.player_name},
            {"playerLevel", save.header.level},
            {"location", save.header.location},
            {"playtime", save.header.playtime},
            {"race", save.header.race},
            {"sex", save.header.sex},
            {"currentXp", save.header.current_xp},
            {"requiredXp", save.header.required_xp},
            {"gameVersion", save.header.game_version},
            {"formVersion", save.header.form_version}
        }},
        {"health", {
            {"stringTableCount", health.string_table_count},
            {"stringTableCap", health.string_table_cap},
            {"stringTableUsageRatio", health.string_table_usage_ratio},
            {"stringTableBloated", health.string_table_bloated},
            {"pluginCount", health.plugin_count},
            {"lightPluginCount", health.light_plugin_count},
            {"missingPlugins", health.missing_plugins},
            {"missingLightPlugins", health.missing_light_plugins},
            {"scriptDefCount", health.script_def_count},
            {"scriptInstanceCount", health.script_instance_count},
            {"unattachedInstanceCount", health.unattached_instance_count},
            {"unattachedInstanceIds", health.unattached_instance_ids},
            {"undefinedElementCount", health.undefined_element_count},
            {"activeThreadCount", health.active_thread_count},
            {"changeFormCount", health.change_form_count},
            {"orphanChangeFormCount", health.orphan_change_form_count},
            {"globalVariableCount", health.global_variable_count}
        }},
        {"f4se", {
            {"status", f4seStatusString(health.f4se_status)},
            {"version", health.f4se_version},
            {"runtimeVersion", health.f4se_runtime_version},
            {"pluginCount", health.f4se_plugin_count},
            {"chunkCount", health.f4se_chunk_count}
        }},
        {"plugins", std::move(pluginsJson)},
        {"scripts", std::move(scriptsJson)},
        {"activeThreads", std::move(threadsJson)},
        {"globals", std::move(globalsJson)},
        {"changeForms", std::move(changeFormsJson)},
        {"changeFormsTruncated", save.change_forms.size() > changeFormLimit}
    };
}

Result<nlohmann::json> SaveTarget::previewClean(const nlohmann::json& args) const {
    const auto pathText = support::trim(support::stringField(args, 0, "path"));
    if (pathText.empty()) {
        return std::unexpected(Error{"InvalidArgument", "Save file path is required"});
    }
    const std::filesystem::path fosPath(pathText);
    const auto* optionsObj = resolveOptionsObject(args);
    const nlohmann::json* loadOrderOverride = nullptr;
    if (optionsObj != nullptr && optionsObj->is_object()) {
        if (const auto it = optionsObj->find("activeLoadOrder"); it != optionsObj->end()) {
            loadOrderOverride = &*it;
        }
    }
    auto options = parseCleanOptions(optionsObj, true, resolveActiveLoadOrder(loadOrderOverride));
    if (!options) {
        return std::unexpected(options.error());
    }

    fo4::save::SaveCleanResult result;
    std::string error;
    if (!fo4::save::clean_save_file(fosPath, fosPath, *options, false, result, error)) {
        return std::unexpected(Error{"SaveCleanPreviewFailed", error});
    }
    return serializeCleanResult(result, false, fosPath);
}

Result<nlohmann::json> SaveTarget::applyClean(const nlohmann::json& args) const {
    const auto pathText = support::trim(support::stringField(args, 0, "path"));
    if (pathText.empty()) {
        return std::unexpected(Error{"InvalidArgument", "Save file path is required"});
    }
    const std::filesystem::path fosPath(pathText);
    const auto* optionsObj = resolveOptionsObject(args);
    const nlohmann::json* loadOrderOverride = nullptr;
    if (optionsObj != nullptr && optionsObj->is_object()) {
        if (const auto it = optionsObj->find("activeLoadOrder"); it != optionsObj->end()) {
            loadOrderOverride = &*it;
        }
    }
    auto options = parseCleanOptions(optionsObj, false, resolveActiveLoadOrder(loadOrderOverride));
    if (!options) {
        return std::unexpected(options.error());
    }

    std::filesystem::path outputPath = fosPath;
    if (optionsObj != nullptr && optionsObj->is_object()) {
        if (const auto it = optionsObj->find("outputPath"); it != optionsObj->end() && it->is_string()) {
            const auto outText = support::trim(it->get<std::string>());
            if (!outText.empty()) {
                outputPath = std::filesystem::path(outText);
            }
        }
    }
    if (!support::rpcArgsAreNamed(args)) {
        if (const auto outText = support::trim(support::stringArgument(args, 2)); !outText.empty()) {
            outputPath = std::filesystem::path(outText);
        }
    }
    const bool createBackup = jsonBoolOption(optionsObj, "createBackup", true);

    if (!hasFosExtension(outputPath)) {
        return std::unexpected(Error{"InvalidArgument",
            "Output path must end in .fos: " + outputPath.string()});
    }
    if (gameProcessRunning(runningProcesses_ ? runningProcesses_() : tools::detectRunningGameProcesses())) {
        return std::unexpected(Error{"GameRunning",
            "Refusing to clean a save while Fallout4.exe is running; close the game and try again"});
    }

    fo4::save::SaveCleanResult result;
    std::string error;
    if (!fo4::save::clean_save_file(fosPath, outputPath, *options, createBackup, result, error)) {
        return std::unexpected(Error{"SaveCleanApplyFailed", error});
    }
    return serializeCleanResult(result, createBackup, outputPath);
}

}  // namespace fo4ide::app
