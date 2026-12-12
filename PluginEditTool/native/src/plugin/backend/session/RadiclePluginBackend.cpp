#include "../../common/RadiclePluginSupport.hpp"
#include "../../journal/RadiclePluginJournalSession.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <exception>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <fo4/io/path_text.hpp>

namespace fo4ide::plugin {

using namespace support;

#ifdef FO4IDE_TEST_HOOKS
namespace {
LoadMo2AfterPendingCheckHook loadMo2AfterPendingCheckHook = nullptr;
LoadReadWindowHook loadReadWindowHook = nullptr;
}

void setLoadMo2AfterPendingCheckHook(LoadMo2AfterPendingCheckHook hook) {
    loadMo2AfterPendingCheckHook = hook;
}

void setLoadReadWindowHook(LoadReadWindowHook hook) {
    loadReadWindowHook = hook;
}

#endif

namespace {

std::filesystem::path utf8Path(std::string_view value) {
    std::u8string utf8;
    utf8.reserve(value.size());
    for (const unsigned char ch : value) {
        utf8.push_back(static_cast<char8_t>(ch));
    }
    return std::filesystem::path(utf8);
}

const char* malformedEnvironmentField(const nlohmann::json& entry) {
    for (const char* key : std::array<const char*, 3>{"name", "path", "source"}) {
        const auto field = entry.find(key);
        if (field != entry.end() && !field->is_string()) return key;
    }
    const auto resolved = entry.find("resolved");
    if (resolved != entry.end() && !resolved->is_boolean()) return "resolved";
    return nullptr;
}

}

Result<nlohmann::json> RadiclePluginBackend::loadEnvironment(const nlohmann::json& arguments) {
    if (!arguments.is_object() || !arguments.contains("plugins") || !arguments["plugins"].is_array()) {
        return std::unexpected(Error{"InvalidEnvironment", "MO2 environment is missing its plugin list"});
    }
    for (const auto& entry : arguments["plugins"]) {
        if (!entry.is_object()) continue;
        if (const char* field = malformedEnvironmentField(entry)) {
            return std::unexpected(Error{
                "InvalidEnvironment",
                std::string("MO2 environment plugin field has the wrong JSON type: ") + field
            });
        }
    }
    const bool discardPending = arguments.contains("discardPending") &&
                                arguments["discardPending"].is_boolean() &&
                                arguments["discardPending"].get<bool>();
    std::uint64_t consentEpoch = 0;
    {
        OpLock lock(*this, OpLock::Mode::Read);
        consentEpoch = mutationEpoch_;
        if (!discardPending) {
            const auto pendingList = dirtyPluginListLocked();
            if (!pendingList.empty()) {
                return std::unexpected(Error{
                    "PluginHasPendingChanges",
                    "Pending plugin edits would be discarded by reloading the MO2 profile; "
                    "save or discard them first: " + pendingList
                });
            }
        }
    }
#ifdef FO4IDE_TEST_HOOKS
    if (loadMo2AfterPendingCheckHook) loadMo2AfterPendingCheckHook();
#endif
    std::unique_ptr<OpLock> recoveryState;
    std::unique_ptr<fo4::journal::Session> recoverySession;
    std::filesystem::path configuredJournalRoot;
    nlohmann::json warnings = nlohmann::json::array();
    bool recoveryFailed = false;
    std::string priorRecoveryPlugin;
    const auto gateRecovery = [&](const std::string& owner) {
        if (!recoveryFailed) recoveryPlugin_ = owner;
        recoveryFailed = true;
    };
    // Invariant: recoveryPlugin_ is only written while recoveryState holds the lifecycle lock, so this restore runs under it.
    const auto abortIfCancelled = [&]() -> std::optional<Error> {
        if (!loadCancel_.exchange(false)) return std::nullopt;
        if (recoveryState) recoveryPlugin_ = priorRecoveryPlugin;
        return Error{"Cancelled", "Environment load was cancelled"};
    };
    TestReadRoots candidateReadRoots;
    try {
        { OpLock lock(*this, OpLock::Mode::Read); configuredJournalRoot = testJournalRoot_; }
        auto recoveryRoot = configuredJournalRoot;
        if (!configuredJournalRoot.empty()) {
            recoveryState = std::make_unique<OpLock>(*this, OpLock::Mode::Lifecycle);
            priorRecoveryPlugin = recoveryPlugin_;
            if (testJournalRoot_ != configuredJournalRoot) throw std::runtime_error("journal root changed");
            recoveryRoot = detail::journalRecoveryRoot(configuredJournalRoot);
            if (!detail::journalHasRecoveryFiles(recoveryRoot)) recoveryState.reset();
        }
        if (!configuredJournalRoot.empty()) {
            for (const auto& entry : arguments["plugins"]) {
                if (!entry.is_object()) continue;
                const auto name = entry.value("name", std::string{});
                try {
                    testAuthorizeProfileReadRoots(nlohmann::json{{"plugins", nlohmann::json::array({entry})}}, candidateReadRoots);
                } catch (const std::exception& error) {
                    if (recoveryState) gateRecovery(name);
                    warnings.push_back(nlohmann::json{{"plugin", name}, {"warning", error.what()}});
                }
            }
        }
        if (recoveryState) {
            const auto pending = dirtyPluginListLocked();
            if (mutationEpoch_ != consentEpoch || (!discardPending && !pending.empty()))
                return std::unexpected(Error{"PluginHasPendingChanges", "Pending changes prevent journal recovery: " + pending});
            recoverySession = std::make_unique<fo4::journal::Session>(recoveryRoot);
            std::vector<fo4::journal::JournalRoots> approved;
            std::vector<detail::JournalApprovedRoot> directories;
            for (const auto& entry : arguments["plugins"]) {
                if (!entry.is_object() || !entry.value("resolved", false)) continue;
                try {
                    LoadedPlugin candidate;
                    candidate.name = entry.value("name", std::string{});
                    candidate.source = entry.value("source", std::string{});
                    const auto path = entry.value("path", std::string{});
                    if (candidate.name.empty() || path.empty()) continue;
                    candidate.path = utf8Path(path);
                    if (!isEditable(candidate)) continue;
                    std::error_code ec;
                    const auto canonical = std::filesystem::absolute(candidate.path, ec).lexically_normal();
                    if (ec || canonical.empty() || asciiLower(canonical.filename().string()) != asciiLower(candidate.name))
                        throw std::runtime_error("cannot authorize journal plugin identity");
                    const auto status = std::filesystem::symlink_status(canonical, ec);
                    if (ec || !std::filesystem::is_regular_file(status)) throw std::runtime_error("unsafe journal plugin");
                    auto identity = detail::JournalDestination::captureRoot(canonical.parent_path());
                    const auto root = canonical.parent_path();
                    if (std::none_of(directories.begin(), directories.end(), [&](const auto& item) { return item.path == root; }))
                        directories.push_back({root, identity});
                    fo4::journal::JournalRoots item;
                    item.plugin = canonical; item.pluginDirectoryIdentity = std::move(identity);
                    approved.push_back(std::move(item));
                } catch (const std::exception& error) {
                    gateRecovery(entry.value("name", std::string{}));
                    warnings.push_back(nlohmann::json{{"plugin", entry.value("name", std::string{})}, {"warning", error.what()}});
                }
            }
            for (auto& item : approved) item.approvedRoots = directories;
            bool recovered = false;
            for (const auto& item : approved) {
                const std::vector<fo4::journal::JournalRoots> owner{item};
                const auto name = fo4::io::utf8(item.plugin.filename());
                try {
                    if (testRecoverJournal(*recoverySession, owner, arguments, candidateReadRoots)) recovered = true;
                } catch (const std::exception& error) {
                    gateRecovery(name);
                    warnings.push_back(nlohmann::json{{"plugin", name}, {"warning", error.what()}});
                }
            }
            if (!recovered) recoverySession.reset();
        }
    } catch (const std::exception& error) {
        recoverySession.reset();
        if (recoveryState) gateRecovery(fo4::io::utf8(configuredJournalRoot));
        warnings.push_back(nlohmann::json{{"warning", error.what()}});
    }
    std::vector<LoadedPlugin> loaded;
    nlohmann::json errors = nlohmann::json::array();
    for (const auto& entry : arguments["plugins"]) {
        if (!entry.is_object() || !entry.value("resolved", false)) continue;
        const auto name = entry.value("name", std::string{});
        const auto path = entry.value("path", std::string{});
        if (name.empty() || path.empty()) continue;
        if (const auto cancelled = abortIfCancelled()) return std::unexpected(*cancelled);

        try {
            const auto filePath = utf8Path(path);
            std::error_code statEc;
            const auto readTime = std::filesystem::last_write_time(filePath, statEc);
            auto plugin = fo4::read_plugin_file(filePath);
#ifdef FO4IDE_TEST_HOOKS
            if (loadReadWindowHook != nullptr) loadReadWindowHook();
#endif
            if (const auto stable = requirePluginUnchangedSince(filePath, readTime); !stable) {
                errors.push_back({{"plugin", name}, {"path", path}, {"error", stable.error().message}});
                continue;
            }
            loaded.push_back({
                .name = name,
                .path = filePath,
                .source = entry.value("source", std::string{}),
                .loadedTime = readTime,
                .trusted = true,
                .plugin = std::move(plugin),
                .dirty = false,
                .stagedLocalization = std::nullopt,
                .stagedAllocation = nullptr,
                .stagedPluginLanguages = {},
                .stagedPluginStringIds = {},
                .stagedQuestFragments = std::nullopt,
            });
        } catch (const std::exception& error) {
            errors.push_back({{"plugin", name}, {"path", path}, {"error", error.what()}});
        }
    }

    if (const auto cancelled = abortIfCancelled()) return std::unexpected(*cancelled);
    recoveryState.reset();
#if defined(FO4IDE_TEST_HOOKS) && defined(__linux__)
    if (!configuredJournalRoot.empty() && !errors.empty()) return std::unexpected(Error{"JournalRecoveryProfileInvalid", "a profile plugin could not be loaded: " + errors.front().at("plugin").get<std::string>()});
    try { if (!configuredJournalRoot.empty()) candidateReadRoots = testFilterReadRoots(candidateReadRoots, loaded); }
    catch (const std::exception& error) { return std::unexpected(Error{"JournalRecoveryProfileInvalid", error.what()}); }
#endif
    std::vector<fo4::MasterDescriptor> knownKinds;
    knownKinds.reserve(loaded.size());
    for (const auto& item : loaded) {
        knownKinds.push_back({
            item.plugin.key,
            fo4::classify_plugin_kind(item.plugin.header.tes4_flags, item.plugin.key),
        });
    }
    for (auto& item : loaded) {
        fo4::apply_master_kinds(item.plugin, knownKinds);
    }
    const auto loadedCount = loaded.size();
    {
        OpLock lock(*this, OpLock::Mode::Lifecycle);
        std::set<std::filesystem::path> uniqueRoots;
        std::vector<std::filesystem::path> roots;
        for (const auto& item : loaded) {
            if (!item.trusted || !isEditable(item)) continue;
            std::error_code rootEc;
            const auto root =
                std::filesystem::weakly_canonical(item.path.parent_path(), rootEc);
            if (rootEc || root.empty()) continue;
            if (uniqueRoots.insert(root).second) roots.push_back(root);
        }
        const bool consentStale = mutationEpoch_ != consentEpoch;
        const auto pendingList = dirtyPluginListLocked();
        if (consentStale || (!discardPending && !pendingList.empty())) {
            return std::unexpected(Error{
                "PluginHasPendingChanges",
                pendingList.empty()
                    ? "A plugin was edited after reload consent; save or discard those edits first"
                    : "Pending plugin edits would be discarded by reloading the MO2 profile; "
                      "save or discard them first: " + pendingList
            });
        }
        plugins_ = std::move(loaded);
        ++mutationEpoch_;
        dropBorrowedEnvironmentLocked();
        testReadRoots_ = std::move(candidateReadRoots);
        if (!recoveryFailed) recoveryPlugin_.clear();
        {
            std::scoped_lock staged(stagedStringsMutex_);
            stagedStrings_.clear();
        }
        {
            std::scoped_lock names(searchNamesMutex_);
            searchNames_.clear();
        }
        {
            std::scoped_lock assets(stringAssetsMutex_);
            stringAssetsCache_.clear();
        }
        trustedSaveRoots_ = std::move(roots);
        assetRootsLowToHigh_.clear();
        if (arguments.contains("assetRootsLowToHigh") && arguments["assetRootsLowToHigh"].is_array()) {
            for (const auto& item : arguments["assetRootsLowToHigh"]) {
                if (!item.is_string()) continue;
                assetRootsLowToHigh_.push_back(utf8Path(item.get<std::string>()));
            }
        }
        markGraphDirtyLocked();
    }
    return nlohmann::json{
        {"ok", true},
        {"loadedPlugins", loadedCount},
        {"failedPlugins", errors.size()},
        {"errors", std::move(errors)},
        {"warnings", std::move(warnings)}
    };
}

Result<nlohmann::json> RadiclePluginBackend::openPlugin(const nlohmann::json& arguments) {
    const auto path = stringArgument(arguments, 0);
    if (path.empty()) return std::unexpected(Error{"PluginPathMissing", "Plugin path is empty"});

    static constexpr std::array<std::string_view, 3> k_pluginExtensions{".esp", ".esm", ".esl"};
    const auto lowerPath = asciiLower(path);
    const bool knownExtension =
        std::any_of(k_pluginExtensions.begin(), k_pluginExtensions.end(),
                    [&](const std::string_view extension) {
                        return lowerPath.ends_with(extension);
                    });
    if (!knownExtension) {
        return std::unexpected(Error{
            "InvalidPluginExtension",
            "Only .esp, .esm, and .esl files can be opened: " + path
        });
    }

    try {
        const auto filePath = utf8Path(path);
        std::error_code statEc;
        const auto readTime = std::filesystem::last_write_time(filePath, statEc);
        auto plugin = fo4::read_plugin_file(filePath);
#ifdef FO4IDE_TEST_HOOKS
        if (loadReadWindowHook != nullptr) loadReadWindowHook();
#endif
        if (const auto stable = requirePluginUnchangedSince(filePath, readTime); !stable) {
            return std::unexpected(stable.error());
        }
        std::string name = plugin.key.filename().empty()
            ? filePath.filename().string()
            : std::string(plugin.key.filename());

        std::error_code newEc;
        const auto newCanonical = std::filesystem::weakly_canonical(filePath, newEc);
        OpLock lock(*this, OpLock::Mode::Lifecycle);
        auto* existing = findPlugin(name);
        if (existing != nullptr) {
            std::error_code existingEc;
            const auto existingCanonical =
                std::filesystem::weakly_canonical(existing->path, existingEc);
            if (newEc || existingEc || newCanonical.empty() ||
                existingCanonical.empty() || newCanonical != existingCanonical) {
                return std::unexpected(Error{
                    "PluginAlreadyLoaded",
                    "A plugin with this name/key is already loaded from another "
                    "location; close it first: " +
                        (existing == nullptr ? name : existing->path.string())
                });
            }
            if (existing->dirty || hasStagedStringTables(existing->name)) {
                return std::unexpected(Error{
                    "PluginHasPendingChanges",
                    "Plugin has pending changes; save or discard them before reopening: " + name
                });
            }
        }

        if (existing != nullptr) {
            dropSearchNames(&existing->path);
            existing->loadedTime = readTime;
            existing->plugin = std::move(plugin); existing->diskBaseline = existing->plugin.original_data;
            existing->stagedLocalization.reset(); existing->stagedAllocation.reset(); existing->stagedPluginLanguages.clear(); existing->stagedPluginStringIds.clear();
            existing->stagedQuestFragments.reset();
            existing->dirty = false;
        } else {
            dropSearchNames(&filePath);
            plugins_.push_back({
                .name = name,
                .path = filePath,
                .source = {},
                .loadedTime = readTime,
                .trusted = false,
                .plugin = std::move(plugin),
                .dirty = false,
                .stagedLocalization = std::nullopt,
                .stagedAllocation = nullptr,
                .stagedPluginLanguages = {},
                .stagedPluginStringIds = {},
                .stagedQuestFragments = std::nullopt,
            });
        }
        dropBorrowedEnvironmentLocked();

        std::vector<fo4::MasterDescriptor> knownKinds;
        knownKinds.reserve(plugins_.size());
        for (const auto& item : plugins_) {
            knownKinds.push_back({
                item.plugin.key,
                fo4::classify_plugin_kind(item.plugin.header.tes4_flags, item.plugin.key),
            });
        }
        for (auto& item : plugins_) fo4::apply_master_kinds(item.plugin, knownKinds);
        markGraphDirtyLocked();
        return nlohmann::json{{"ok", true}, {"plugin", name}}.dump();
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PluginReadFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::savePlugin(const nlohmann::json& arguments) {
    const auto name = stringArgument(arguments, 0);
    const auto requestedPath = stringArgument(arguments, 1);
    if (name.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    bool overwrite = false;
    if (arguments.is_array() && arguments.size() > 2 && !arguments[2].is_null()) {
        if (!arguments[2].is_boolean()) {
            return std::unexpected(Error{"InvalidOverwriteFlag", "Overwrite flag must be boolean"});
        }
        overwrite = arguments[2].get<bool>();
    }

    OpLock lock(*this, OpLock::Mode::Write, {name});
    auto* loaded = findPlugin(name);
    if (!loaded) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + name});
    if (const auto error = writeGuard(*loaded)) return std::unexpected(*error);
    auto output = requestedPath.empty() ? loaded->path : utf8Path(requestedPath);
    if (!requestedPath.empty()) {
        static constexpr std::array<std::string_view, 3> k_pluginExtensions{".esp", ".esm", ".esl"};
        const auto lowerOutput = asciiLower(output.string());
        const bool pluginExtension =
            std::any_of(k_pluginExtensions.begin(), k_pluginExtensions.end(),
                        [&](const std::string_view extension) {
                            return lowerOutput.ends_with(extension);
                        });
        const auto allowedOutput = pluginExtension ? allowedSavePath(output)
                                                   : std::nullopt;
        if (!allowedOutput) {
            return std::unexpected(Error{
                "SavePathNotAllowed",
                "Refusing to save: target must be a .esp/.esm/.esl inside a directory "
                "hosting a trusted, editable loaded plugin: " +
                output.string()
            });
        }
        output = *allowedOutput;
    }
    std::error_code sameEc;
    const bool inPlace = requestedPath.empty() ||
        (!sameEc && std::filesystem::equivalent(loaded->path, output, sameEc));
    if (!inPlace) {
        if (const auto copied = persistPluginLocked(*loaded, output, true, overwrite); !copied) {
            return std::unexpected(copied.error());
        }
        return nlohmann::json{{"ok", true}, {"plugin", name}, {"path", loaded->path.string()},
                              {"savedAs", output.string()}}.dump();
    }
    if (const auto persisted = persistPluginLocked(*loaded, output); !persisted) {
        return std::unexpected(persisted.error());
    }
    return nlohmann::json{{"ok", true}, {"plugin", name}, {"path", loaded->path.string()}}.dump();
}

Result<nlohmann::json> RadiclePluginBackend::discardPlugin(const nlohmann::json& arguments) {
    const auto name = stringArgument(arguments, 0);
    if (name.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});

    OpLock lock(*this, OpLock::Mode::Write, {name});
    auto* loaded = findPlugin(name);
    if (!loaded) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + name});
    if (!loaded->dirty) {
        if (hasStagedStringTables(loaded->name)) {
            CommitScope commit;
            discardStagedStringTables(loaded->name);
        }
        return nlohmann::json{{"ok", true}, {"plugin", name}, {"pending", false}}.dump();
    }
    if (const auto error = writeGuard(*loaded)) return std::unexpected(*error);
    if (!diskMatchesBaseline(*loaded)) return std::unexpected(Error{"PluginChangedOnDisk", "Plugin bytes changed after loading: " + loaded->name});
    try {
        std::error_code statEc;
        const auto readTime = std::filesystem::last_write_time(loaded->path, statEc);
        auto reloaded = fo4::read_plugin_file(loaded->path);
        if (!reloaded.original_data || *reloaded.original_data != *loaded->diskBaseline)
            return std::unexpected(Error{"PluginChangedOnDisk", "Plugin bytes changed while reloading: " + loaded->name});
#ifdef FO4IDE_TEST_HOOKS
        if (loadReadWindowHook != nullptr) loadReadWindowHook();
#endif
        if (const auto stable = requirePluginUnchangedSince(loaded->path, readTime); !stable) {
            return std::unexpected(stable.error());
        }
        std::vector<fo4::MasterDescriptor> knownKinds;
        knownKinds.reserve(plugins_.size());
        for (const auto& item : plugins_) {
            knownKinds.push_back({
                item.plugin.key,
                fo4::classify_plugin_kind(item.plugin.header.tes4_flags, item.plugin.key),
            });
        }
        fo4::apply_master_kinds(reloaded, knownKinds);
        CommitScope commit;
        loaded->plugin = std::move(reloaded); loaded->diskBaseline = loaded->plugin.original_data;
        dropBorrowedEnvironmentOnlyLocked();
        ++baseMutationEpoch_;
        cellEditHistories_.erase(loaded->name);
        loaded->loadedTime = readTime;
        loaded->stagedLocalization.reset(); loaded->stagedAllocation.reset(); loaded->stagedPluginLanguages.clear(); loaded->stagedPluginStringIds.clear();
        loaded->stagedQuestFragments.reset();
        discardStagedStringTables(loaded->name);
        dropSearchNames(&loaded->path);
        loaded->dirty = false;
        markGraphDirtyLocked();
        return nlohmann::json{{"ok", true}, {"plugin", name}, {"pending", false}}.dump();
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PluginReloadFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::markPluginModified(const nlohmann::json& arguments) {
    const auto name = stringArgument(arguments, 0);
    if (name.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});

    OpLock lock(*this, OpLock::Mode::Write, {name});
    auto* loaded = findPlugin(name);
    if (!loaded) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + name});
    if (const auto error = writeGuard(*loaded)) return std::unexpected(*error);
    CommitScope commit;
    loaded->dirty = true;
    ++mutationEpoch_;
    return nlohmann::json{{"ok", true}, {"plugin", loaded->name}, {"pending", true}}.dump();
}

Result<nlohmann::json> RadiclePluginBackend::closePlugin(const nlohmann::json& arguments) {
    const auto name = stringArgument(arguments, 0);
    if (name.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    bool discard = false;
    if (arguments.is_array() && arguments.size() > 1 && !arguments[1].is_null()) {
        if (!arguments[1].is_boolean()) {
            return std::unexpected(Error{"InvalidDiscardFlag", "Discard flag must be boolean"});
        }
        discard = arguments[1].get<bool>();
    }

    OpLock lock(*this, OpLock::Mode::Lifecycle);
    auto* loaded = findPlugin(name);
    if (!loaded) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + name});

    const auto closedName = loaded->name;
    const auto closedPath = loaded->path;
    const auto lowerName = asciiLower(closedName);
    std::string dependents;
    for (const auto& other : plugins_) {
        if (&other == loaded) continue;
        const bool listsIt = std::any_of(
            other.plugin.header.masters.begin(), other.plugin.header.masters.end(),
            [&](const fo4::MasterReference& master) {
                return asciiLower(std::string(master.key.filename())) == lowerName;
            });
        if (!listsIt) continue;
        if (!dependents.empty()) dependents += ", ";
        dependents += other.name;
    }
    if (!dependents.empty()) {
        return std::unexpected(Error{
            "PluginHasDependents",
            "Cannot close " + closedName + ": these loaded plugins list it as a master: " + dependents
        });
    }
    if (!discard && (loaded->dirty || hasStagedStringTables(closedName))) {
        return std::unexpected(Error{
            "PluginHasPendingChanges",
            "Plugin has pending changes; save or discard them before closing: " + closedName
        });
    }

    CommitScope commit;
    plugins_.erase(plugins_.begin() + (loaded - plugins_.data()));
    ++mutationEpoch_;
    ++baseMutationEpoch_;
    cellEditHistories_.erase(closedName);
    discardStagedStringTables(closedName);
    dropSearchNames(&closedPath);
    dropBorrowedEnvironmentOnlyLocked();
    markGraphDirtyLocked();
    return nlohmann::json{{"ok", true}, {"plugin", closedName}}.dump();
}

}
