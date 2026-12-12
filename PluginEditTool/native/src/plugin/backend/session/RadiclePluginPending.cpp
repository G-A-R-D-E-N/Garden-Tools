#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include <exception>
#include <filesystem>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <fo4/io/atomic_write.hpp>
#include <fo4/io/path_text.hpp>
#include <fo4/io/sha256.hpp>
#include <fo4/plugin/writer.hpp>

#include "../../common/RadiclePluginSupport.hpp"

namespace fo4ide::plugin {

#ifdef FO4IDE_TEST_HOOKS
namespace {
WriteOpLockedHook saveIoLockedHook = nullptr;
}

void setSaveIoLockedHook(WriteOpLockedHook hook) {
    saveIoLockedHook = hook;
}
#endif

void RadiclePluginBackend::stagePluginMutationLocked(LoadedPlugin& loaded,
                                                     fo4::Plugin mutated,
                                                     MutationScope scope) {
    CommitScope commit;
    loaded.plugin = std::move(mutated);
    dropBorrowedEnvironmentOnlyLocked();
    cellEditHistories_.erase(loaded.name);
    loaded.dirty = true;
    ++mutationEpoch_;
    if (scope == MutationScope::any) ++baseMutationEpoch_;
    markGraphDirtyLocked();
}

void RadiclePluginBackend::stageLocalizationMutationLocked(
    LoadedPlugin& loaded, StagedLocalization staged) {
    CommitScope commit;
    loaded.stagedLocalization = std::move(staged);
    loaded.dirty = true;
    ++mutationEpoch_;
    ++baseMutationEpoch_;
}

bool RadiclePluginBackend::stageQuestFragmentMutationLocked(
    LoadedPlugin& loaded, fo4::Plugin mutated, StagedQuestFragments fragments) {
    CommitScope commit;
    for (const auto& other : plugins_) {
        if (&other == &loaded || !other.stagedQuestFragments) continue;
        const auto& pending = *other.stagedQuestFragments;
        if (support::asciiLower(pending.sourcePath.generic_string()) ==
                support::asciiLower(fragments.sourcePath.generic_string()) ||
            support::asciiLower(pending.pexPath.generic_string()) ==
                support::asciiLower(fragments.pexPath.generic_string())) return false;
    }
    loaded.plugin = std::move(mutated);
    dropBorrowedEnvironmentOnlyLocked();
    cellEditHistories_.erase(loaded.name);
    loaded.stagedQuestFragments = std::move(fragments);
    loaded.dirty = true;
    ++mutationEpoch_;
    ++baseMutationEpoch_;
    markGraphDirtyLocked();
    return true;
}

namespace {

std::string pluginIdentityKey(const std::filesystem::path& path) {
    std::error_code ec;
    auto identity = std::filesystem::weakly_canonical(path, ec);
    if (ec) identity = path;
    return fo4::io::utf8(identity);
}

}

void RadiclePluginBackend::rememberWrittenLocked(const std::filesystem::path& written, std::span<const std::byte> bytes) {
    lastWrittenSha_[pluginIdentityKey(written)] = fo4::io::sha256_hex(bytes);
}

Result<void> RadiclePluginBackend::backupBeforeOverwriteLocked(const LoadedPlugin& loaded) {
    constexpr int backupRotations = 3;
    if (loaded.source == "New plugins") return {};
    if (!loaded.diskBaseline) {
        return std::unexpected(Error{"PluginBackupFailed",
            "No original bytes are held for " + loaded.name + "; the plugin was not saved."});
    }
    const auto written = lastWrittenSha_.find(pluginIdentityKey(loaded.path));
    if (written != lastWrittenSha_.end() && written->second == fo4::io::sha256_hex(*loaded.diskBaseline)) return {};
    try {
        fo4::io::write_rotating_backup(loaded.path, *loaded.diskBaseline, backupRotations);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PluginBackupFailed",
            "Could not back up " + fo4::io::utf8(loaded.path) + " before saving; the plugin was not saved: " +
                error.what()});
    }
    return {};
}

std::optional<std::vector<std::string>> RadiclePluginBackend::tryPendingPluginNames() const {
    std::shared_lock lifecycle(lifecycleMutex_, std::try_to_lock);
    if (!lifecycle.owns_lock()) return std::nullopt;
    std::shared_lock state(stateMutex_, std::try_to_lock);
    if (!state.owns_lock()) return std::nullopt;
    std::vector<std::string> names;
    for (const auto& item : plugins_) {
        if (item.dirty || hasStagedStringTables(item.name)) names.push_back(item.name);
    }
    return names;
}

Result<void> RadiclePluginBackend::persistPluginLocked(
    LoadedPlugin& loaded, const std::filesystem::path& output, bool copyOnly, bool overwrite) {
    if (!copyOnly && !testJournalRoot_.empty() && (loaded.stagedQuestFragments || loaded.stagedLocalization || hasStagedStringTables(loaded.name)))
        return persistJournalLocked(loaded, output);
    if (loaded.stagedQuestFragments.has_value()) {
        return std::unexpected(Error{"QuestFragmentSaveUnavailable",
            "Quest fragments cannot be saved until recoverable script and plugin publication is available; discard the pending edit."});
    }
    if (loaded.stagedLocalization.has_value() || hasStagedStringTables(loaded.name)) {
        return std::unexpected(Error{"LocalizedSaveUnavailable", "Pending string tables require recoverable publication."});
    }
    try {
        StateReleased released;
        std::unique_lock saveIo(saveIoMutex_);
#ifdef FO4IDE_TEST_HOOKS
        if (saveIoLockedHook != nullptr) saveIoLockedHook();
#endif
        if (!diskMatchesBaseline(loaded)) {
            return std::unexpected(Error{"PluginChangedOnDisk", "Plugin bytes changed after loading: " + loaded.name});
        }
        const auto pluginBytes = std::make_shared<const std::vector<std::byte>>(fo4::write_plugin(loaded.plugin, output));
        if (!copyOnly) {
            if (auto backed = backupBeforeOverwriteLocked(loaded); !backed) return std::unexpected(backed.error());
        }
        if (copyOnly && !overwrite) {
            auto staged = fo4::io::StagedFile::create(output);
            staged.write(*pluginBytes);
            staged.finish();
            if (!std::move(staged).commit_if_absent()) {
                return std::unexpected(Error{"SaveTargetExists",
                    "Refusing to replace an existing plugin without overwrite: " + output.string()});
            }
        } else {
            fo4::io::write_file_atomic(output, *pluginBytes);
        }
        duplicateFormIds_.invalidate(output);
        if (copyOnly) return {};
        rememberWrittenLocked(output, *pluginBytes);
        std::error_code ec;
        const auto writtenTime = std::filesystem::last_write_time(output, ec);
        saveIo.unlock();
        CommitScope commit;
        loaded.path = output;
        loaded.diskBaseline = pluginBytes;
        loaded.loadedTime = writtenTime;
        loaded.stagedLocalization.reset(); loaded.stagedAllocation.reset(); loaded.stagedPluginLanguages.clear(); loaded.stagedPluginStringIds.clear();
        loaded.dirty = false;
        return {};
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PluginWriteFailed", error.what()});
    }
}

}
