#include "../../common/RadiclePluginSupport.hpp"
#include "../../journal/RadiclePluginHeldLocalization.hpp"
#include "RadiclePluginStringsInternal.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include <fo4/environment/strings.hpp>
#include <fo4/io/path_text.hpp>
#include <fo4/io/sha256.hpp>
#include <fo4/localization/strings.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/schema/localized_fields.hpp>

namespace fo4ide::plugin {

namespace {

using StringSource = fo4::env::StringSource;
using StringTable = fo4::localization::LocalizedStringTable;
using stringsinternal::effectiveTable;
using stringsinternal::encodeStringText;
using stringsinternal::pendingLocalizationError;
using stringsinternal::readExistingFile;
using stringsinternal::tableKind;

#ifdef FO4IDE_TEST_HOOKS
LocalizedStringBatchAfterInsertHook localizedStringBatchAfterInsertHook = nullptr;
LocalizedAllocationAfterReadHook localizedAllocationAfterReadHook = nullptr;
#endif

std::set<std::uint32_t> referencedIds(const fo4::Plugin& plugin, StringSource source) {
    std::set<std::uint32_t> ids;
    if (!plugin.header.tes4_flags.is_localized()) return ids;
    for (const auto* record : fo4::collect_records(plugin)) {
        for (const auto& row : record->subrecords) {
            if (row.data.size() != sizeof(std::uint32_t) ||
                !fo4::schema::is_localized_field(record->header.signature, row.signature) ||
                fo4::env::string_source(record->header.signature, row.signature) != source) continue;
            std::uint32_t id = 0;
            std::memcpy(&id, row.data.data(), sizeof(id));
            ids.insert(id);
        }
    }
    return ids;
}

}

#ifdef FO4IDE_TEST_HOOKS
void setLocalizedStringBatchAfterInsertHook(LocalizedStringBatchAfterInsertHook hook) {
    localizedStringBatchAfterInsertHook = hook;
}
void setLocalizedAllocationAfterReadHook(LocalizedAllocationAfterReadHook hook) {
    localizedAllocationAfterReadHook = hook;
}
#endif

Result<void> RadiclePluginBackend::validateStringIdsRetained(
    const LoadedPlugin& loaded, std::string_view language, StringSource source,
    const fo4::localization::LocalizedStringTable& table, const std::set<std::uint32_t>& removed) const {
    const auto directory = loaded.path.parent_path() / "Strings";
    const auto filename = fo4::io::utf8(fo4::localization::string_table_path(loaded.name, tableKind(source), language).filename());
    const auto kind = source == StringSource::normal ? "strings" : source == StringSource::dl ? "dlstrings" : "ilstrings";
    const auto destination = localizationFile(directory, filename, kind, language, {}, false);
    if (!destination) return std::unexpected(Error{"StringSavePathNotAllowed", "string table destination is outside an approved writable root"});
    const auto referenced = referencedIds(loaded.plugin, source);
    const auto stagedForOtherTable = [&](std::uint32_t id) {
        bool other = false;
        for (const auto& [key, ids] : loaded.stagedPluginStringIds) {
            const auto& [lang, entryKind, path] = key;
            if (lang != language || entryKind != source || !ids.contains(id)) continue;
            if (support::sameLocalizedPath(path, destination->path)) return false;
            other = true;
        }
        return other;
    };
    for (const auto id : removed) {
        if (referenced.contains(id) && !stagedForOtherTable(id))
            return std::unexpected(Error{"LocalizedStringInUse",
                                         "a plugin record still references string ID " + std::to_string(id)});
    }
    for (const auto& [key, ids] : loaded.stagedPluginStringIds) {
        const auto& [lang, entryKind, path] = key;
        if (lang != language || entryKind != source || !support::sameLocalizedPath(path, destination->path)) continue;
        for (const auto id : ids) {
            if (referenced.contains(id) && fo4::localization::find_string(table, id) == nullptr)
                return std::unexpected(Error{"LocalizedStringInUse", "a staged plugin record references this string ID"});
        }
    }
    return {};
}

LocalizedReferences RadiclePluginBackend::questStringReferences(
    const LoadedPlugin& loaded, const fo4::Plugin& mutated, std::string_view language, StringSource source,
    const std::filesystem::path& destination) const {
    auto result = loaded.stagedPluginStringIds;
    const auto before = referencedIds(loaded.plugin, source);
    for (const auto id : referencedIds(mutated, source))
        if (!before.contains(id)) result[{std::string(language), source, destination}].insert(id);
    return result;
}

Result<std::uint32_t> RadiclePluginBackend::nextLocalizedStringId(
    const LoadedPlugin& loaded, LocalizedStringAllocation* allocation) const {
    std::uint32_t maximum = 0;
    if (loaded.stagedAllocation) {
        auto valid = validateLocalizedAllocation(loaded, *loaded.stagedAllocation);
        if (!valid) return std::unexpected(valid.error());
        for (const auto& source : loaded.stagedAllocation->additionalSources)
            maximum = std::max(maximum, source.maximum);
        if (allocation) allocation->additionalSources = loaded.stagedAllocation->additionalSources;
    }
    if (allocation) {
        auto exists = localStringDirectoryExists(loaded);
        if (!exists) return std::unexpected(exists.error());
        allocation->defaultDirectoryExists = *exists;
    }
    auto languages = localizationLanguages(loaded);
    if (!languages) return std::unexpected(languages.error());
    if (allocation && !allocation->language.empty()) languages->insert(allocation->language);
    for (const auto& language : *languages) {
        auto tables = readStringTables(loaded, language, nullptr, allocation ? &allocation->allocationSources[language] : nullptr);
        if (!tables) return std::unexpected(tables.error());
        for (const auto& found : *tables)
            for (const auto& entry : found.table.entries) maximum = std::max(maximum, entry.id);
    }
    {
        std::scoped_lock staged(stagedStringsMutex_);
        for (const auto& [key, value] : stagedStrings_) {
            if (std::get<0>(key) != loaded.name) continue;
            for (const auto& entry : value.table.entries) maximum = std::max(maximum, entry.id);
        }
    }
    if (loaded.plugin.header.tes4_flags.is_localized()) {
        for (const auto* record : fo4::collect_records(loaded.plugin)) {
            for (const auto& row : record->subrecords) {
                if (row.data.size() != sizeof(std::uint32_t) ||
                    !fo4::schema::is_localized_field(record->header.signature, row.signature)) continue;
                std::uint32_t id = 0;
                std::memcpy(&id, row.data.data(), sizeof(id));
                maximum = std::max(maximum, id);
            }
        }
    }
    if (maximum == std::numeric_limits<std::uint32_t>::max())
        return std::unexpected(Error{"LocalizedStringTableFull", "localized string-table ID space is exhausted"});
    return maximum + 1;
}

Result<std::uint32_t> RadiclePluginBackend::includeLocalizedDirectory(
    const LoadedPlugin& loaded, LocalizedStringAllocation& allocation,
    const std::filesystem::path& directory, std::uint32_t next) const {
    if (support::sameLocalizedPath(directory, loaded.path.parent_path() / "Strings")) return next;
    auto captured = captureLocalizedDirectory(loaded, directory);
    if (!captured) return std::unexpected(captured.error());
    if (captured->maximum == std::numeric_limits<std::uint32_t>::max())
        return std::unexpected(Error{"LocalizedStringTableFull", "localized string-table ID space is exhausted"});
    next = std::max(next, captured->maximum + 1);
    auto previous = std::find_if(allocation.additionalSources.begin(), allocation.additionalSources.end(),
        [&](const auto& source) { return support::sameLocalizedPath(source.directory, captured->directory); });
    if (previous == allocation.additionalSources.end()) allocation.additionalSources.push_back(std::move(*captured));
    else *previous = std::move(*captured);
    return next;
}

Result<RadiclePluginBackend::StagedStringTable> RadiclePluginBackend::prepareStringTable(
    std::string_view plugin,
    std::string_view language,
    StringSource source,
    StringTable table,
    const std::filesystem::path& directory,
    const StagedLocalizationFile* baseline, bool heldVerified) {
    const auto* loaded = findPlugin(plugin);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + std::string(plugin)});
    const auto folder = directory.empty() ? loaded->path.parent_path() / "Strings" : directory;
    const auto tablePath = fo4::localization::string_table_path(loaded->name, tableKind(source), language);
    const auto filename = fo4::io::utf8(tablePath.filename());
    const auto kind = source == StringSource::normal ? "strings" : source == StringSource::dl ? "dlstrings" : "ilstrings";
    const auto destination = localizationFile(folder, filename, kind, language, {}, false);
    if (!destination) {
        return std::unexpected(Error{"StringSavePathNotAllowed", "string table destination is outside an approved writable root"});
    }
    stringsinternal::ExistingFile original;
    if (baseline != nullptr) {
        if (!support::sameLocalizedPath(baseline->path, destination->path) || baseline->kind != kind || baseline->language != language) {
            return std::unexpected(Error{"StringTableDestinationConflict", "string table destination changed"});
        }
        if (!heldVerified) {
            auto current = readExistingFile(destination->path);
            if (!current) return std::unexpected(current.error());
            const auto hash = current->exists ? fo4::io::sha256_hex(current->bytes) : std::string{};
            if (current->exists != baseline->originalExists || current->bytes.size() != baseline->originalSize ||
                hash != baseline->originalHash) {
                return std::unexpected(Error{"LocalizedSidecarChangedOnDisk", "localized sibling table changed after it was read; reload before writing"});
            }
        }
    } else {
        auto tables = readStringTables(*loaded, language);
        if (!tables) return std::unexpected(tables.error());
        for (const auto& candidate : *tables) {
            if (candidate.source != source || !candidate.archive.empty()) continue;
            std::error_code ec;
            const auto resolved = std::filesystem::weakly_canonical(candidate.path, ec);
            if (ec) return std::unexpected(Error{"StringTableDestinationConflict", "string table source cannot be resolved"});
            if (support::sameLocalizedPath(resolved.parent_path(), destination->path.parent_path()) && !support::sameLocalizedPath(resolved, destination->path))
                return std::unexpected(Error{"StringTableDestinationConflict", "string table filename casing differs from the destination"});
        }
        auto current = readExistingFile(destination->path);
        if (!current) return std::unexpected(current.error());
        original = std::move(*current);
    }
    std::scoped_lock staged(stagedStringsMutex_);
    StagedLocalizationFile file;
    if (baseline != nullptr) {
        file = *baseline;
    } else {
        const auto snapshot = localizationFile(folder, filename, kind, language,
                                               original.bytes, original.exists);
        if (!snapshot) {
            return std::unexpected(Error{"StringSavePathNotAllowed", "string table destination is outside an approved writable root"});
        }
        file = *snapshot;
    }
    const StagedStringTable* existing = nullptr;
    for (const auto& [otherKey, value] : stagedStrings_) {
        if (std::get<0>(otherKey) != loaded->name || std::get<1>(otherKey) != language || std::get<2>(otherKey) != source ||
            !support::sameLocalizedPath(std::get<3>(otherKey), destination->path)) continue;
        if (existing) return std::unexpected(Error{"StringTableDestinationConflict", "staged localized destination is ambiguous"});
        existing = &value;
    }
    if (existing) file = existing->file;
    file.finalBytes = fo4::localization::write_string_table(table);
    file.verifyOnly = false;
    return StagedStringTable{std::move(table), std::move(file)};
}

Result<RadiclePluginBackend::StagedStringTable> RadiclePluginBackend::prepareAllocatedStringTable(
    std::string_view plugin, LocalizedStringAllocation& allocation, StringSource source) {
    const auto* loaded = findPlugin(plugin);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded"});
    const auto directory = loaded->path.parent_path() / "Strings";
    const auto filename = fo4::io::utf8(fo4::localization::string_table_path(
        loaded->name, tableKind(source), allocation.language).filename());
    const auto kind = source == StringSource::normal ? "strings" : source == StringSource::dl ? "dlstrings" : "ilstrings";
    const auto destination = localizationFile(directory, filename, kind, allocation.language, {}, false);
    if (!destination) return std::unexpected(Error{"StringSavePathNotAllowed", "string table destination is outside an approved writable root"});
    const auto found = std::find_if(allocation.sourceSnapshots.begin(), allocation.sourceSnapshots.end(),
        [source](const auto& snapshot) { return snapshot.resolved.source == source; });
    std::error_code ec;
    if (found != allocation.sourceSnapshots.end() && !found->resolved.archive.empty()) {
        return std::unexpected(Error{"LocalizedAllocationSnapshotUnsupported", "localized allocation requires a verified loose destination snapshot"});
    }
    if (found == allocation.sourceSnapshots.end()) {
        if (!allocation.heldGeneration)
            return std::unexpected(Error{"LocalizedAllocationSnapshotUnsupported", "localized allocation requires a verified loose destination snapshot"});
    } else {
        const auto resolved = std::filesystem::weakly_canonical(found->resolved.path, ec);
        if (ec || !support::sameLocalizedPath(resolved, destination->path)) return std::unexpected(Error{"StringTableDestinationConflict", "string table source differs from the approved destination"});
    }
    const auto baseline = found == allocation.sourceSnapshots.end()
        ? localizationFile(directory, filename, kind, allocation.language, {}, false)
        : localizationFile(directory, filename, kind, allocation.language, found->bytes, true);
    if (!baseline) return std::unexpected(Error{"StringSavePathNotAllowed", "string table destination is outside an approved writable root"});
    bool heldVerified = false;
    if (allocation.heldGeneration) {
        try { allocation.heldGeneration->verify(); }
        catch (const std::exception& error) { return std::unexpected(Error{"LocalizedSidecarChangedOnDisk", error.what()}); }
        try { testReserveHeldWriter(*allocation.heldGeneration, allocation.tables.at(source)); heldVerified = true; }
        catch (const std::exception& error) { return std::unexpected(Error{"LocalizedSourcesUnavailable", error.what()}); }
    }
    return prepareStringTable(plugin, allocation.language, source, std::move(allocation.tables.at(source)), directory, &*baseline, heldVerified);
}

Result<void> RadiclePluginBackend::stageStringTable(
    std::string_view plugin,
    std::string_view language,
    StringSource source,
    StringTable table,
    const std::filesystem::path& directory,
    const StagedLocalizationFile* baseline,
    const std::vector<fo4::env::PluginStringTableSnapshot>* snapshots) {
    Result<StagedStringTable> prepared = std::unexpected(Error{"StringEditFailed", "string table was not prepared"});
    if (snapshots != nullptr) {
        LocalizedStringAllocation allocation; allocation.language = language; allocation.sourceSnapshots = *snapshots;
        allocation.tables.emplace(source, std::move(table));
        prepared = prepareAllocatedStringTable(plugin, allocation, source);
    } else {
        prepared = prepareStringTable(plugin, language, source, std::move(table), directory, baseline);
    }
    if (!prepared) return std::unexpected(prepared.error());
    const auto* loaded = findPlugin(plugin);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + std::string(plugin)});
    CommitScope commit;
    std::scoped_lock staged(stagedStringsMutex_);
    const StagedStringKey key{loaded->name, std::string(language), source, prepared->file.path};
    stagedStrings_.insert_or_assign(key, std::move(*prepared));
    ++mutationEpoch_;
    ++baseMutationEpoch_;
    return {};
}

Result<void> RadiclePluginBackend::stageAllocatedStringTable(
    std::string_view plugin, LocalizedStringAllocation allocation, StringSource source) {
    auto* loaded = findPlugin(plugin);
    if (!loaded) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded"});
    if (loaded->stagedAllocation) {
        auto valid = validateLocalizedAllocation(*loaded, *loaded->stagedAllocation);
        if (!valid) return std::unexpected(valid.error());
    }
    auto valid = validateLocalizedAllocation(*loaded, allocation);
    if (!valid) return std::unexpected(valid.error());
    auto prepared = prepareAllocatedStringTable(plugin, allocation, source);
    if (!prepared) return std::unexpected(prepared.error());
    StagedStringKey key{loaded->name, allocation.language, source, prepared->file.path};
    auto retained = std::make_unique<LocalizedStringAllocation>(std::move(allocation));
    CommitScope commit;
    std::scoped_lock lock(stagedStringsMutex_);
    auto replacement = stagedStrings_;
    replacement.insert_or_assign(std::move(key), std::move(*prepared));
    static_assert(std::is_nothrow_swappable_v<decltype(loaded->stagedAllocation)>);
    loaded->stagedAllocation.swap(retained);
    stagedStrings_.swap(replacement);
    ++mutationEpoch_;
    ++baseMutationEpoch_;
    return {};
}

Result<LocalizedStringAllocation> RadiclePluginBackend::openLocalizedStrings(
    const LoadedPlugin& loaded, std::string_view language) const {
    if (loaded.stagedLocalization.has_value()) return std::unexpected(pendingLocalizationError());
    if (!testJournalRoot_.empty() && (!dataDirectory_.empty() || (loaded.stagedAllocation && loaded.stagedAllocation->heldGeneration))) {
        auto held = testOpenHeldLocalizedStrings(loaded, language);
#ifdef FO4IDE_TEST_HOOKS
        if (held && localizedAllocationAfterReadHook != nullptr) localizedAllocationAfterReadHook();
#endif
        return held;
    }
    LocalizedStringAllocation allocation;
    allocation.language = std::string(language);
    auto tables = readStringTables(loaded, language, nullptr, &allocation.sourceSnapshots);
    if (!tables) return std::unexpected(tables.error());
    auto next = nextLocalizedStringId(loaded, &allocation);
    if (!next) return std::unexpected(next.error());
    allocation.nextId = *next;
    for (const auto source : {StringSource::normal, StringSource::dl, StringSource::il}) {
        allocation.tables.emplace(source, effectiveTable(*tables, source));
    }
#ifdef FO4IDE_TEST_HOOKS
    if (localizedAllocationAfterReadHook != nullptr) localizedAllocationAfterReadHook();
#endif
    return allocation;
}

Result<std::uint32_t> RadiclePluginBackend::allocateLocalizedString(
    LocalizedStringAllocation& allocation, StringSource source, std::string_view text) const {
    if (allocation.heldGeneration) {
        try {
            allocation.heldGeneration->reserveWorkingBytes(256);
            allocation.heldGeneration->reserveWorkingBytes(text.size());
            allocation.heldGeneration->reserveWorkingBytes(text.size());
        }
        catch (const std::exception& error) { return std::unexpected(Error{"LocalizedSourcesUnavailable", error.what()}); }
    }
    const auto encoded = encodeStringText(allocation.language, text);
    if (!encoded) return std::unexpected(encoded.error());
    if (encoded->empty()) return std::unexpected(Error{"StringTextEmpty", "A new string must have text"});
    const auto table = allocation.tables.find(source);
    if (table == allocation.tables.end() || allocation.nextId == std::numeric_limits<std::uint32_t>::max()) {
        return std::unexpected(Error{"LocalizedStringTableFull", "localized string-table ID space is exhausted"});
    }
    const auto id = allocation.nextId++;
    try {
        fo4::localization::insert_string(table->second, id, *encoded);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"StringEditFailed", error.what()});
    }
    allocation.touched.insert(source);
    allocation.allocatedIds[source].insert(id);
    return id;
}

Result<void> RadiclePluginBackend::stageLocalizedStringsAndPlugin(
    std::string_view plugin,
    LocalizedStringAllocation allocation,
    fo4::Plugin mutated) {
    auto* loaded = findPlugin(plugin);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + std::string(plugin)});
    if (loaded->stagedAllocation) { auto valid = validateLocalizedAllocation(*loaded, *loaded->stagedAllocation); if (!valid) return std::unexpected(valid.error()); }
    if (!allocation.touched.empty()) { auto valid = validateLocalizedAllocation(*loaded, allocation); if (!valid) return std::unexpected(valid.error()); }
    const bool hasAllocation = !allocation.touched.empty();
    const auto heldGeneration = allocation.heldGeneration;
    auto dependentLanguages = loaded->stagedPluginLanguages; if (!allocation.touched.empty()) dependentLanguages.insert(allocation.language);
    auto dependentIds = loaded->stagedPluginStringIds;
    std::vector<std::pair<StagedStringKey, StagedStringTable>> prepared;
    prepared.reserve(allocation.touched.size());
    for (const auto source : allocation.touched) {
        auto result = prepareAllocatedStringTable(plugin, allocation, source);
        if (!result) return std::unexpected(result.error());
        if (const auto ids = allocation.allocatedIds.find(source); ids != allocation.allocatedIds.end())
            dependentIds[{allocation.language, source, result->file.path}].insert(ids->second.begin(), ids->second.end());
        prepared.emplace_back(
            StagedStringKey{loaded->name, allocation.language, source, result->file.path},
            std::move(*result));
    }
    std::unique_ptr<LocalizedStringAllocation> retained;
    if (hasAllocation) retained = std::make_unique<LocalizedStringAllocation>(std::move(allocation));
    CommitScope commit;
    std::scoped_lock staged(stagedStringsMutex_);
    if (heldGeneration) {
        try { testReserveHeldStagedCopy(*heldGeneration); }
        catch (const std::exception& error) { return std::unexpected(Error{"LocalizedSourcesUnavailable", error.what()}); }
    }
    auto replacement = stagedStrings_;
    std::size_t inserted = 0;
    for (auto& [key, table] : prepared) {
        replacement.insert_or_assign(std::move(key), std::move(table));
        if (++inserted == 1) {
#ifdef FO4IDE_TEST_HOOKS
            if (localizedStringBatchAfterInsertHook != nullptr) localizedStringBatchAfterInsertHook();
#endif
        }
    }
    markGraphDirtyLocked();
    static_assert(std::is_nothrow_swappable_v<fo4::Plugin>);
    static_assert(std::is_nothrow_swappable_v<LocalizedReferences> && std::is_nothrow_swappable_v<std::set<std::string>>);
    using std::swap;
    swap(loaded->plugin, mutated);
    dropBorrowedEnvironmentOnlyLocked();
    cellEditHistories_.erase(loaded->name);
    static_assert(std::is_nothrow_swappable_v<decltype(loaded->stagedAllocation)>); if (hasAllocation) loaded->stagedAllocation.swap(retained);
    loaded->stagedPluginLanguages.swap(dependentLanguages);
    loaded->stagedPluginStringIds.swap(dependentIds);
    stagedStrings_.swap(replacement);
    loaded->dirty = true;
    ++mutationEpoch_;
    ++baseMutationEpoch_;
    return {};
}

Result<void> RadiclePluginBackend::stageLocalizedConversion(
    std::string_view plugin, std::string_view language,
    const std::vector<std::pair<StringSource, StringTable>>& tables, fo4::Plugin mutated) {
    auto* loaded = findPlugin(plugin);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + std::string(plugin)});
    if (loaded->stagedAllocation) {
        auto valid = validateLocalizedAllocation(*loaded, *loaded->stagedAllocation);
        if (!valid) return std::unexpected(valid.error());
    }
    std::vector<std::pair<StagedStringKey, StagedStringTable>> prepared;
    prepared.reserve(tables.size());
    for (const auto& [source, table] : tables) {
        auto result = prepareStringTable(plugin, language, source, table, {}, nullptr, false);
        if (!result) return std::unexpected(result.error());
        prepared.emplace_back(
            StagedStringKey{loaded->name, std::string(language), source, result->file.path},
            std::move(*result));
    }
    auto dependentLanguages = loaded->stagedPluginLanguages;
    dependentLanguages.insert(std::string(language));
    auto dependentIds = loaded->stagedPluginStringIds;
    for (const auto& entry : prepared) {
        auto referenced = questStringReferences(*loaded, mutated, std::get<1>(entry.first),
                                                std::get<2>(entry.first), std::get<3>(entry.first));
        for (auto& [entry_key, ids] : referenced) dependentIds[entry_key].insert(ids.begin(), ids.end());
    }
    CommitScope commit;
    std::scoped_lock staged(stagedStringsMutex_);
    auto replacement = stagedStrings_;
    for (auto& entry : prepared) replacement.insert_or_assign(std::move(entry.first), std::move(entry.second));
    markGraphDirtyLocked();
    static_assert(std::is_nothrow_swappable_v<fo4::Plugin>);
    static_assert(std::is_nothrow_swappable_v<LocalizedReferences> && std::is_nothrow_swappable_v<std::set<std::string>>);
    using std::swap;
    swap(loaded->plugin, mutated);
    dropBorrowedEnvironmentOnlyLocked();
    cellEditHistories_.erase(loaded->name);
    loaded->stagedPluginLanguages.swap(dependentLanguages);
    loaded->stagedPluginStringIds.swap(dependentIds);
    stagedStrings_.swap(replacement);
    loaded->dirty = true;
    ++mutationEpoch_;
    return {};
}

Result<void> RadiclePluginBackend::stageQuestLocalizationMutationLocked(
    LoadedPlugin& loaded,
    StagedLocalization localization,
    fo4::Plugin mutated,
    StringSource source, StagedStringTable table, LocalizedStringAllocation allocation) {
    if (loaded.stagedAllocation) { auto valid = validateLocalizedAllocation(loaded, *loaded.stagedAllocation); if (!valid) return std::unexpected(valid.error()); }
    if (auto valid = validateLocalizedAllocation(loaded, allocation); !valid) return std::unexpected(valid.error());
    const auto heldGeneration = allocation.heldGeneration;
    if (heldGeneration) { try { testReserveHeldWriter(*heldGeneration, table.table); } catch (const std::exception& error) { return std::unexpected(Error{"LocalizedSourcesUnavailable", error.what()}); } }
    for (const auto& file : localization.participants) {
        auto current = readExistingFile(file.path);
        if (!current) return std::unexpected(current.error());
        const auto hash = current->exists ? fo4::io::sha256_hex(current->bytes) : std::string{};
        if (current->exists != file.originalExists || current->bytes.size() != file.originalSize || hash != file.originalHash)
            return std::unexpected(Error{"LocalizedSidecarChangedOnDisk", "localized sibling table changed after it was read"});
    }
    auto retained = std::make_unique<LocalizedStringAllocation>(std::move(allocation));
    CommitScope commit;
    std::scoped_lock staged(stagedStringsMutex_);
    if (heldGeneration) { try { testReserveHeldStagedCopy(*heldGeneration); } catch (const std::exception& error) { return std::unexpected(Error{"LocalizedSourcesUnavailable", error.what()}); } }
    const StagedStringKey key{loaded.name, table.file.language, source, table.file.path};
    auto dependentLanguages = loaded.stagedPluginLanguages; dependentLanguages.insert(table.file.language);
    auto dependentIds = questStringReferences(loaded, mutated, table.file.language, source, table.file.path);
    auto replacement = stagedStrings_;
    replacement.insert_or_assign(key, std::move(table));
#ifdef FO4IDE_TEST_HOOKS
    if (localizedStringBatchAfterInsertHook != nullptr) localizedStringBatchAfterInsertHook();
#endif
    markGraphDirtyLocked();
    static_assert(std::is_nothrow_swappable_v<fo4::Plugin>);
    static_assert(std::is_nothrow_swappable_v<LocalizedReferences> && std::is_nothrow_swappable_v<std::set<std::string>> && std::is_nothrow_swappable_v<decltype(loaded.stagedAllocation)>);
    using std::swap;
    swap(loaded.plugin, mutated);
    dropBorrowedEnvironmentOnlyLocked();
    cellEditHistories_.erase(loaded.name);
    loaded.stagedAllocation.swap(retained);
    loaded.stagedPluginLanguages.swap(dependentLanguages);
    loaded.stagedPluginStringIds.swap(dependentIds);
    stagedStrings_.swap(replacement);
    static_assert(std::is_nothrow_move_assignable_v<StagedLocalization>);
    loaded.stagedLocalization = std::move(localization);
    loaded.dirty = true;
    ++mutationEpoch_;
    ++baseMutationEpoch_;
    return {};
}

}
