#include "../../common/RadiclePluginSupport.hpp"
#include "../../journal/RadiclePluginHeldLocalization.hpp"
#include "../../journal/RadiclePluginJournalSession.hpp"

#include <algorithm>
#include <exception>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <fo4/environment/strings.hpp>
#include <fo4ide/plugin/RadiclePluginStringLanguages.hpp>
#include <fo4ide/tools/GameWriteGuard.hpp>

namespace fo4ide::plugin {

using namespace support;

#ifdef FO4IDE_TEST_HOOKS
namespace {
WriteOpLockedHook writeOpLockedHook = nullptr;
WriteOpLockedHook writeOpPendingHook = nullptr;
WriteOpLockedHook lifecycleOpLockedHook = nullptr;
}

void setWriteOpLockedHook(WriteOpLockedHook hook) {
    writeOpLockedHook = hook;
}

void setWriteOpPendingHook(WriteOpLockedHook hook) {
    writeOpPendingHook = hook;
}

void setLifecycleOpLockedHook(WriteOpLockedHook hook) {
    lifecycleOpLockedHook = hook;
}

void RadiclePluginBackend::testSetJournalRoot(std::filesystem::path root) {
    OpLock lock(*this, OpLock::Mode::Lifecycle);
    testJournalRoot_ = std::move(root);
}
#endif

thread_local RadiclePluginBackend::OpLock* RadiclePluginBackend::OpLock::current = nullptr;

RadiclePluginBackend::OpLock::OpLock(const RadiclePluginBackend& backend, Mode mode,
                                     const std::vector<std::string_view>& names)
    : backend(backend), mode(mode), previous(current) {
#ifdef FO4IDE_TEST_HOOKS
    if (mode == Mode::Write && writeOpPendingHook != nullptr) writeOpPendingHook();
#endif
    if (mode == Mode::Lifecycle) {
        backend.lifecycleMutex_.lock();
        state = StateHold::Exclusive;
        current = this;
#ifdef FO4IDE_TEST_HOOKS
        if (lifecycleOpLockedHook != nullptr) lifecycleOpLockedHook();
#endif
        return;
    }
    backend.lifecycleMutex_.lock_shared();
    try {
        if (mode == Mode::Write) {
            std::vector<std::mutex*> ordered;
            {
                std::shared_lock resolve(backend.stateMutex_);
                std::vector<const LoadedPlugin*> targets;
                for (const auto name : names) {
                    if (const auto* loaded = backend.findPlugin(name)) targets.push_back(loaded);
                }
                std::sort(targets.begin(), targets.end(),
                          [](const LoadedPlugin* a, const LoadedPlugin* b) {
                              if (a->plugin.key < b->plugin.key) return true;
                              if (b->plugin.key < a->plugin.key) return false;
                              return std::less<const LoadedPlugin*>{}(a, b);
                          });
                targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
                for (const auto* loaded : targets) ordered.push_back(loaded->writeMutex.get());
            }
            for (auto* owner : ordered) owners.emplace_back(*owner);
        }
        backend.stateMutex_.lock_shared();
    } catch (...) {
        owners.clear();
        backend.lifecycleMutex_.unlock_shared();
        throw;
    }
    state = StateHold::Shared;
    current = this;
#ifdef FO4IDE_TEST_HOOKS
    if (mode == Mode::Write && writeOpLockedHook != nullptr) writeOpLockedHook();
#endif
}

RadiclePluginBackend::OpLock::~OpLock() {
    current = previous;
    if (mode == Mode::Lifecycle) {
        backend.lifecycleMutex_.unlock();
        return;
    }
    if (state == StateHold::Shared) backend.stateMutex_.unlock_shared();
    if (state == StateHold::Exclusive) backend.stateMutex_.unlock();
    owners.clear();
    backend.lifecycleMutex_.unlock_shared();
}

RadiclePluginBackend::CommitScope::CommitScope()
    : op_(OpLock::current),
      restore_(op_ != nullptr ? op_->state : StateHold::None) {
    if (op_ == nullptr || restore_ == StateHold::Exclusive) return;
    if (restore_ == StateHold::Shared) op_->backend.stateMutex_.unlock_shared();
    op_->backend.stateMutex_.lock();
    op_->state = StateHold::Exclusive;
}

RadiclePluginBackend::CommitScope::~CommitScope() {
    if (op_ == nullptr || restore_ == StateHold::Exclusive) return;
    op_->backend.stateMutex_.unlock();
    if (restore_ == StateHold::Shared) op_->backend.stateMutex_.lock_shared();
    op_->state = restore_;
}

RadiclePluginBackend::StateReleased::StateReleased()
    : op_(OpLock::current),
      restore_(op_ != nullptr ? op_->state : StateHold::None) {
    if (op_ == nullptr || restore_ != StateHold::Shared) return;
    op_->backend.stateMutex_.unlock_shared();
    op_->state = StateHold::None;
}

RadiclePluginBackend::StateReleased::~StateReleased() {
    if (op_ == nullptr || restore_ != StateHold::Shared) return;
    op_->backend.stateMutex_.lock_shared();
    op_->state = StateHold::Shared;
}

std::optional<Error> RadiclePluginBackend::writeGuard(const LoadedPlugin& loaded) const {
    if (!recoveryPlugin_.empty() && fo4::PluginKey::from_filename(recoveryPlugin_) == loaded.plugin.key)
        return Error{"JournalRecoveryRequired", "Plugin journal recovery is required"};
    if (!isEditable(loaded)) {
        return Error{
            "PluginReadOnly",
            "Refusing to write protected or game-Data plugin: " + loaded.name
        };
    }
    if (!dataDirectory_.empty()) {
        const auto guard = fo4ide::tools::evaluateGameDataWriteGuard(
            loaded.path, fo4ide::tools::WriteGuardOptions{dataDirectory_, false, {}});
        if (!guard.allowed) {
            return Error{guard.code, guard.message};
        }
    }
    if (!fileUnchangedSinceLoad(loaded)) {
        return Error{
            "PluginChangedOnDisk",
            "Plugin was modified on disk after it was loaded; reload it before writing: " +
                loaded.path.string()
        };
    }
    return std::nullopt;
}

std::vector<std::string> RadiclePluginBackend::archivePluginNames() const {
    OpLock lock(*this, OpLock::Mode::Read);
    return archivePluginNamesLocked();
}

void RadiclePluginBackend::setDataDirectory(std::filesystem::path dataDirectory) {
    OpLock lock(*this, OpLock::Mode::Lifecycle);
    testDataReadRoot_.reset();
    dataReadRootError_.clear();
    if (!dataDirectory.empty()) {
        try {
            const auto root = std::filesystem::absolute(dataDirectory).lexically_normal();
            testDataReadRoot_ = std::make_shared<detail::Ba2ReadRoot>(detail::Ba2ReadRoot::authorize(root));
        } catch (const std::exception& error) {
            dataReadRootError_ = error.what();
        }
    }
    dataDirectory_ = std::move(dataDirectory);
    dropSearchNames();
    ++mutationEpoch_;
    ++baseMutationEpoch_;
}

void RadiclePluginBackend::setAllowDirectSaves(bool allow) {
    OpLock lock(*this, OpLock::Mode::Lifecycle);
    allowDirectSaves_ = allow;
}

void RadiclePluginBackend::setPrevisOutputRoot(std::filesystem::path root) {
    OpLock lock(*this, OpLock::Mode::Lifecycle);
    previsOutputRoot_ = std::move(root);
}

std::filesystem::path RadiclePluginBackend::previsOutputRoot() const {
    OpLock lock(*this, OpLock::Mode::Read);
    return previsOutputRoot_;
}

#if defined(FO4IDE_TEST_HOOKS) && defined(__linux__)
bool RadiclePluginBackend::testHasReadAuthority(const std::filesystem::path& root) const {
    OpLock lock(*this, OpLock::Mode::Read);
    const auto found = testReadRoots_.find(std::filesystem::absolute(root).lexically_normal());
    if (found == testReadRoots_.end()) return false;
    static_cast<void>(found->second->list({}, 4096));
    return true;
}
#endif

std::optional<Error> RadiclePluginBackend::testRecoveryGate(std::string_view operation,
                                                           const nlohmann::json& arguments) const {
    OpLock lock(*this, OpLock::Mode::Read);
    if (recoveryPlugin_.empty() || operation == "environment.LoadMo2") return std::nullopt;
    if (operation == "appInterop.GetPlugins" || operation == "appInterop.GetChildren" ||
        operation == "appInterop.OpenRecord" || operation == "appInterop.ScanConflicts" ||
        operation == "appInterop.ScanBrokenRefs") return std::nullopt;
    const bool grid = operation == "GetRecordsGrid" || operation == "backend.GetRecordsGrid";
    if (grid) {
        const auto name = support::stringArgument(arguments, 0);
        if (!name.empty() && fo4::PluginKey::from_filename(name) != fo4::PluginKey::from_filename(recoveryPlugin_))
            return std::nullopt;
    }
    return Error{"JournalRecoveryRequired", "Plugin journal recovery is required: " + recoveryPlugin_};
}

Result<LocalizedDirectorySnapshot> RadiclePluginBackend::captureLocalizedDirectory(
    const LoadedPlugin& loaded, const std::filesystem::path& directory) const {
    try {
        const auto approved = allowedLocalizationDirectory(directory);
        if (!approved) return std::unexpected(Error{"LocalizedSourcesUnavailable", "localized source directory is not approved"});
        std::vector<std::string> stagedLanguages;
        {
            std::scoped_lock staged(stagedStringsMutex_);
            for (const auto& [key, value] : stagedStrings_) {
                if (std::get<0>(key) == loaded.name && support::sameLocalizedPath(value.file.path.parent_path(), *approved))
                    stagedLanguages.push_back(std::get<1>(key));
            }
        }
        std::vector<std::string_view> views;
        for (const auto& language : stagedLanguages) views.push_back(language);
        const std::vector<std::filesystem::path> directories{*approved};
        const auto languages = discoverPluginStringLanguages(loaded.name, directories, nullptr, views);
        if (!languages) return std::unexpected(languages.error());
        LocalizedDirectorySnapshot result; result.directory = *approved;
        for (const auto& language : *languages) {
            auto snapshots = fo4::env::load_plugin_string_table_snapshots(directories, loaded.plugin, language);
            for (const auto& snapshot : snapshots) {
                auto table = snapshot.resolved.table;
                if (const auto staged = stagedStringTable(loaded.name, language, snapshot.resolved.source, snapshot.resolved.path))
                    table = staged->table;
                for (const auto& row : table.entries) result.maximum = std::max(result.maximum, row.id);
            }
            result.languages.emplace(language, std::move(snapshots));
        }
        {
            std::scoped_lock staged(stagedStringsMutex_);
            for (const auto& [key, value] : stagedStrings_) {
                if (std::get<0>(key) != loaded.name || !support::sameLocalizedPath(value.file.path.parent_path(), *approved)) continue;
                for (const auto& row : value.table.entries) result.maximum = std::max(result.maximum, row.id);
            }
        }
        return result;
    } catch (const std::exception&) {
        return std::unexpected(Error{"LocalizedSourcesUnavailable", "could not capture localized source directory"});
    }
}

Result<void> RadiclePluginBackend::validateLocalizedAllocation(
    const LoadedPlugin& loaded, const LocalizedStringAllocation& allocation) const {
    if (allocation.heldGeneration) {
        try { allocation.heldGeneration->verify(); return {}; }
        catch (const std::exception& error) { return std::unexpected(Error{"LocalizedSidecarChangedOnDisk", error.what()}); }
    }
    const auto changed = [] {
        return std::unexpected(Error{"LocalizedSidecarChangedOnDisk", "localized allocation sources changed; reload before writing"});
    };
    const auto equal = [](const auto& left, const auto& right) {
        if (left.size() != right.size()) return false;
        for (std::size_t i = 0; i < left.size(); ++i) {
            if (left[i].resolved.source != right[i].resolved.source ||
                !support::sameLocalizedPath(left[i].resolved.path, right[i].resolved.path) ||
                left[i].resolved.archive != right[i].resolved.archive || left[i].bytes != right[i].bytes) return false;
        }
        return true;
    };
    auto languages = localizationLanguages(loaded);
    if (!languages) return std::unexpected(languages.error());
    if (!allocation.language.empty()) languages->insert(allocation.language);
    const auto directoryExists = localStringDirectoryExists(loaded);
    if (!directoryExists) return std::unexpected(directoryExists.error());
    if (*directoryExists != allocation.defaultDirectoryExists) return changed();
    if (languages->size() != allocation.allocationSources.size()) return changed();
    for (const auto& language : *languages) {
        const auto original = allocation.allocationSources.find(language);
        if (original == allocation.allocationSources.end()) return changed();
        std::vector<fo4::env::PluginStringTableSnapshot> current;
        auto tables = readStringTables(loaded, language, nullptr, &current);
        if (!tables) return std::unexpected(tables.error());
        if (!equal(original->second, current)) return changed();
        if (language == allocation.language && !equal(allocation.sourceSnapshots, original->second)) return changed();
    }
    for (const auto& original : allocation.additionalSources) {
        const auto current = captureLocalizedDirectory(loaded, original.directory);
        if (!current) return std::unexpected(current.error());
        if (current->languages.size() != original.languages.size()) return changed();
        for (const auto& [language, snapshots] : original.languages) {
            const auto found = current->languages.find(language);
            if (found == current->languages.end() || !equal(snapshots, found->second)) return changed();
        }
    }
    return {};
}

}
