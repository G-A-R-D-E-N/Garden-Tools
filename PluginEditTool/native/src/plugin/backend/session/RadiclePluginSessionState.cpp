#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "../../common/RadiclePluginSupport.hpp"
#include "../../journal/RadiclePluginJournalProfile.hpp"
#include "../../journal/RadiclePluginJournalSession.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

#include <fo4/environment/environment.hpp>
#include <fo4/environment/strings.hpp>
#include <fo4/io/path_text.hpp>
#include <fo4/io/sha256.hpp>
#include <fo4/localization/strings.hpp>
#include <fo4/text/encoding.hpp>
#include <fo4ide/plugin/RadiclePluginStringLanguages.hpp>

namespace fo4ide::plugin {

using namespace support;

#ifdef FO4IDE_TEST_HOOKS
namespace {
std::atomic<LegacyStringResolverHook> legacyStringResolverHook{nullptr};
std::atomic<LegacyStringResolverHook> stringTableReadHook{nullptr};
}

void setLegacyStringResolverHook(LegacyStringResolverHook hook) { legacyStringResolverHook.store(hook); }
void setStringTableReadHook(LegacyStringResolverHook hook) { stringTableReadHook.store(hook); }
#endif

namespace {

std::vector<std::byte> readFileBytes(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) throw std::runtime_error("failed to read " + path.string());
    const auto size = stream.tellg();
    if (size < 0) throw std::runtime_error("failed to size " + path.string());
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    stream.seekg(0);
    if (!bytes.empty()) {
        stream.read(reinterpret_cast<char*>(bytes.data()),
                    static_cast<std::streamsize>(bytes.size()));
        if (!stream) throw std::runtime_error("failed to read " + path.string());
    }
    return bytes;
}

fo4::localization::StringTableKind tableKind(fo4::env::StringSource source) {
    if (source == fo4::env::StringSource::dl) return fo4::localization::StringTableKind::dlstrings;
    if (source == fo4::env::StringSource::il) return fo4::localization::StringTableKind::ilstrings;
    return fo4::localization::StringTableKind::strings;
}

}

RadiclePluginBackend::LoadedPlugin* RadiclePluginBackend::findPlugin(std::string_view name) {
    const auto key = fo4::PluginKey::from_filename(name);
    const auto it = std::find_if(plugins_.begin(), plugins_.end(),
                                 [&key, name](const LoadedPlugin& plugin) {
                                     return plugin.name == name || plugin.plugin.key == key;
                                 });
    return it == plugins_.end() ? nullptr : &*it;
}

const RadiclePluginBackend::LoadedPlugin* RadiclePluginBackend::findPlugin(std::string_view name) const {
    const auto key = fo4::PluginKey::from_filename(name);
    const auto it = std::find_if(plugins_.begin(), plugins_.end(),
                                 [&key, name](const LoadedPlugin& plugin) {
                                     return plugin.name == name || plugin.plugin.key == key;
                                 });
    return it == plugins_.end() ? nullptr : &*it;
}

bool RadiclePluginBackend::isEditable(const LoadedPlugin& loaded) const {
    if (allowDirectSaves_) return !officialPluginName(loaded.name);
    if (asciiLower(loaded.source) == "data") return false;
    if (!dataDirectory_.empty()) {
        std::error_code dataEc;
        std::error_code pluginEc;
        const auto dataDir = std::filesystem::weakly_canonical(dataDirectory_, dataEc);
        const auto pluginPath = std::filesystem::weakly_canonical(loaded.path, pluginEc);
        if (dataEc || pluginEc || dataDir.empty() || pluginPath.empty()) {
            return false;
        }
        const auto [dataEnd, nothing] = std::mismatch(
            dataDir.begin(), dataDir.end(), pluginPath.begin(), pluginPath.end());
        if (dataEnd == dataDir.end()) return false;
    }
    return !officialPluginName(loaded.name);
}

std::vector<std::string> RadiclePluginBackend::archivePluginNamesLocked() const {
    std::vector<std::string> names;
    names.reserve(plugins_.size());
    for (const auto& loaded : plugins_) names.push_back(loaded.name);
    return names;
}

void RadiclePluginBackend::markGraphDirtyLocked() const {
    std::scoped_lock lock(graphMutex_);
    graphDirty_ = true;
}

std::shared_ptr<const fo4::ConflictGraph> RadiclePluginBackend::conflictGraph() const {
    std::scoped_lock lock(graphMutex_);
    graphLastUse_ = std::chrono::steady_clock::now();
    if (!graphDirty_ && graphStorage_) return graphStorage_;
    std::vector<const fo4::Plugin*> loadOrder;
    loadOrder.reserve(plugins_.size());
    for (const auto& loaded : plugins_) loadOrder.push_back(&loaded.plugin);
    graphStorage_.reset();
    graphStorage_ = std::make_shared<const fo4::ConflictGraph>(fo4::ConflictGraph::build(loadOrder));
    graphDirty_ = false;
    return graphStorage_;
}

std::shared_ptr<const fo4::env::Environment> RadiclePluginBackend::borrowedEnvironment() const {
    std::scoped_lock lock(environmentMutex_);
    if (borrowedEnvironment_ && borrowedEnvironmentEpoch_ == mutationEpoch_) return borrowedEnvironment_;
    borrowedEnvironment_.reset();
    std::vector<const fo4::Plugin*> loadOrder;
    loadOrder.reserve(plugins_.size());
    for (const auto& loaded : plugins_) loadOrder.push_back(&loaded.plugin);
    borrowedEnvironment_ = std::make_shared<const fo4::env::Environment>(
        fo4::env::Environment::borrow(loadOrder));
    borrowedEnvironmentEpoch_ = mutationEpoch_;
    return borrowedEnvironment_;
}

void RadiclePluginBackend::dropBorrowedEnvironmentOnlyLocked() {
    std::scoped_lock lock(environmentMutex_);
    ++mutationEpoch_;
    borrowedEnvironment_.reset();
}

void RadiclePluginBackend::dropBorrowedEnvironmentLocked() {
    dropBorrowedEnvironmentOnlyLocked();
    ++baseMutationEpoch_;
    cellEditHistories_.clear();
}

void RadiclePluginBackend::dropSearchNames(const std::filesystem::path* path) {
    {
        std::scoped_lock lock(searchNamesMutex_);
        if (path == nullptr) searchNames_.clear();
        else searchNames_.erase(*path);
    }
    if (path == nullptr) {
        std::scoped_lock lock(stringAssetsMutex_);
        stringAssetsCache_.clear();
    }
}

void RadiclePluginBackend::discardStagedStringTables(std::string_view plugin) {
    std::scoped_lock staged(stagedStringsMutex_);
    std::erase_if(stagedStrings_, [plugin](const auto& entry) {
        return std::get<0>(entry.first) == plugin;
    });
}

bool RadiclePluginBackend::hasStagedStringTables(std::string_view plugin) const {
    std::scoped_lock staged(stagedStringsMutex_);
    return std::any_of(stagedStrings_.begin(), stagedStrings_.end(), [plugin](const auto& entry) {
        return std::get<0>(entry.first) == plugin;
    });
}

std::optional<RadiclePluginBackend::StagedStringTable> RadiclePluginBackend::stagedStringTable(
    std::string_view plugin,
    std::string_view language,
    fo4::env::StringSource source,
    const std::filesystem::path& path) const {
    std::error_code ec;
    const auto canonical = std::filesystem::weakly_canonical(path, ec);
    if (ec) return std::nullopt;
    std::scoped_lock staged(stagedStringsMutex_);
    const StagedStringTable* found = nullptr;
    for (const auto& [key, value] : stagedStrings_) {
        if (std::get<0>(key) != plugin || std::get<1>(key) != language || std::get<2>(key) != source ||
            !support::sameLocalizedPath(std::get<3>(key), canonical)) continue;
        if (found) throw std::runtime_error("ambiguous staged localized destination");
        found = &value;
    }
    return found ? std::optional<StagedStringTable>{*found} : std::nullopt;
}

bool RadiclePluginBackend::stringTablePending(std::string_view plugin,
                                              std::string_view language,
                                              fo4::env::StringSource source) const {
    std::scoped_lock staged(stagedStringsMutex_);
    return std::any_of(stagedStrings_.begin(), stagedStrings_.end(),
        [plugin, language, source](const auto& entry) {
            return std::get<0>(entry.first) == plugin && std::get<1>(entry.first) == language &&
                   std::get<2>(entry.first) == source;
        });
}

void RadiclePluginBackend::overlayStagedStringTables(const LoadedPlugin& loaded,
                                                     std::string_view language,
                                                     std::vector<fo4::env::PluginStringTable>& tables) const {
    std::scoped_lock staged(stagedStringsMutex_);
    for (const auto& [key, value] : stagedStrings_) {
        const auto& [name, lang, source, path] = key;
        if (name != loaded.name || lang != language) continue;
        const auto wanted = source;
        const auto defaultPath = loaded.path.parent_path() / "Strings" /
            fo4::localization::string_table_path(loaded.name, tableKind(wanted), language).filename();
        std::error_code ec;
        const auto canonicalDefault = std::filesystem::weakly_canonical(defaultPath, ec);
        if (ec || !support::sameLocalizedPath(canonicalDefault, path)) continue;
        const auto found = std::find_if(tables.begin(), tables.end(),
                                        [wanted](const fo4::env::PluginStringTable& candidate) {
                                            return candidate.source == wanted;
                                        });
        if (found != tables.end()) {
            found->table = value.table;
        } else {
            tables.push_back({
                wanted,
                defaultPath,
                {},
                value.table
            });
        }
    }
    std::sort(tables.begin(), tables.end(), [](const auto& lhs, const auto& rhs) {
        return lhs.source < rhs.source;
    });
}

RadiclePluginBackend::StringArchiveCandidates RadiclePluginBackend::stringArchiveCandidates(
    const LoadedPlugin& loaded) const {
    std::vector<std::string> names;
    names.reserve(plugins_.size());
    for (const auto& plugin : plugins_) names.push_back(plugin.name);
    const std::vector<std::string> own{loaded.name};
    const auto dataArchives = fo4::archive::archive_load_order(dataDirectory_, {}, names);
    std::vector<std::filesystem::path> folderArchives;
    if (std::error_code ec; !std::filesystem::equivalent(loaded.path.parent_path(), dataDirectory_, ec)) {
        folderArchives = fo4::archive::archive_load_order(loaded.path.parent_path(), {}, own);
    }
    StringArchiveCandidates out;
    for (const auto& path : dataArchives) {
        const auto shadowed = std::any_of(folderArchives.begin(), folderArchives.end(),
                                          [&path](const std::filesystem::path& other) {
                                              return fo4::text::equals_folded(fo4::io::utf8(other.filename()),
                                                                              fo4::io::utf8(path.filename()));
                                          });
        if (!shadowed) out.archives.push_back(path);
    }
    out.archives.insert(out.archives.end(), folderArchives.begin(), folderArchives.end());
    out.hasFolderArchives = !folderArchives.empty();

    out.stamps.reserve(out.archives.size());
    for (const auto& path : out.archives) {
        std::error_code ec;
        out.stamps.emplace_back(path, std::filesystem::file_size(path, ec), std::filesystem::last_write_time(path, ec));
    }
    return out;
}

std::shared_ptr<const fo4::archive::AssetResolver> RadiclePluginBackend::stringAssets(
    const LoadedPlugin& loaded, std::vector<SkippedStringArchive>* skipped) const {
#ifdef FO4IDE_TEST_HOOKS
    if (const auto hook = legacyStringResolverHook.load()) hook();
#endif
    auto candidates = stringArchiveCandidates(loaded);
    const auto cacheKey = candidates.hasFolderArchives ? loaded.path : std::filesystem::path{};
    std::scoped_lock lock(stringAssetsMutex_);
    const auto found = stringAssetsCache_.find(cacheKey);
    if (found != stringAssetsCache_.end() && found->second.resolver && found->second.stamps == candidates.stamps) {
        if (skipped != nullptr) *skipped = found->second.skipped;
        return found->second.resolver;
    }

    std::vector<std::filesystem::path> roots;
    if (!dataDirectory_.empty()) roots.push_back(dataDirectory_);
    auto opened = fo4::archive::AssetResolver::open_roots(
        roots, candidates.archives, fo4::archive::ArchiveFailurePolicy::skip);
    std::vector<SkippedStringArchive> unreadable;
    unreadable.reserve(opened.failures.size());
    for (const auto& failure : opened.failures) {
        unreadable.push_back({fo4::io::utf8(failure.path), failure.message});
    }
    auto resolver = std::make_shared<fo4::archive::AssetResolver>(std::move(opened.resolver));
    if (skipped != nullptr) *skipped = unreadable;
    stringAssetsCache_.insert_or_assign(
        cacheKey,
        StringAssetsCacheEntry{std::move(candidates.stamps), resolver, std::move(unreadable)});
    return resolver;
}

Result<std::vector<fo4::env::PluginStringTable>> RadiclePluginBackend::readStringTables(
    const LoadedPlugin& loaded, std::string_view language,
    std::vector<SkippedStringArchive>* skipped,
    std::vector<fo4::env::PluginStringTableSnapshot>* snapshots) const {
#ifdef FO4IDE_TEST_HOOKS
    if (const auto hook = stringTableReadHook.load()) hook();
#endif
    try {
        std::vector<std::filesystem::path> directories{loaded.path.parent_path() / "Strings"};
        if (!dataDirectory_.empty()) directories.push_back(dataDirectory_ / "Strings");
        auto captured = fo4::env::load_plugin_string_table_snapshots(directories, loaded.plugin, language);
        if (captured.size() != 3 && loaded.plugin.header.tes4_flags.is_localized()) {
            const auto assets = stringAssets(loaded, skipped);
            captured = fo4::env::load_plugin_string_table_snapshots(directories, loaded.plugin, language, assets.get());
        }
        std::vector<fo4::env::PluginStringTable> tables;
        tables.reserve(captured.size());
        for (const auto& snapshot : captured) tables.push_back(snapshot.resolved);
        if (snapshots != nullptr) *snapshots = std::move(captured);
        overlayStagedStringTables(loaded, language, tables);
        return tables;
    } catch (const std::exception& error) {
        return std::unexpected(Error{
            "StringTableInvalid",
            std::string("could not read string tables: ") + error.what()
        });
    }
}

Result<std::set<std::string>> RadiclePluginBackend::localizationLanguages(const LoadedPlugin& loaded) const {
    try {
        std::vector<std::filesystem::path> directories{loaded.path.parent_path() / "Strings"};
        if (!dataDirectory_.empty()) directories.push_back(dataDirectory_ / "Strings");
        std::vector<std::string> stagedLanguages;
        {
            std::scoped_lock staged(stagedStringsMutex_);
            for (const auto& entry : stagedStrings_)
                if (std::get<0>(entry.first) == loaded.name) stagedLanguages.push_back(std::get<1>(entry.first));
        }
        std::vector<std::string_view> stagedViews;
        for (const auto& language : stagedLanguages) stagedViews.push_back(language);
        std::vector<SkippedStringArchive> skipped;
        const auto assets = stringAssets(loaded, &skipped);
        if (!skipped.empty()) return std::unexpected(Error{"LocalizedSourcesUnavailable", "an applicable string archive is unreadable"});
        return discoverPluginStringLanguages(loaded.name, directories, assets.get(), stagedViews);
    } catch (const std::exception&) {
        return std::unexpected(Error{"LocalizedSourcesUnavailable", "could not inspect localized source providers"});
    }
}

Result<bool> RadiclePluginBackend::localStringDirectoryExists(const LoadedPlugin& loaded) const {
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(loaded.path.parent_path() / "Strings", ec);
    if (ec == std::errc::no_such_file_or_directory || (!ec && !std::filesystem::exists(status))) return false;
    if (ec || std::filesystem::is_symlink(status) || !std::filesystem::is_directory(status))
        return std::unexpected(Error{"LocalizedSourcesUnavailable", "localized source directory is unsafe or unavailable"});
    return true;
}

std::optional<RadiclePluginBackend::StagedLocalizationFile> RadiclePluginBackend::localizationFile(
    const std::filesystem::path& directory,
    std::string_view filename,
    std::string_view kind,
    std::string_view language,
    std::span<const std::byte> originalBytes,
    bool originalExists) const {
    std::error_code directoryEc;
    const auto canonicalDirectory = std::filesystem::weakly_canonical(directory, directoryEc);
    if (directoryEc || canonicalDirectory.empty()) return std::nullopt;
    std::filesystem::path selectedRoot;
    std::filesystem::path selectedRelative;
    std::size_t selectedDepth = 0;
    bool ambiguous = false;
    for (const auto& root : trustedSaveRoots_) {
        std::error_code relativeEc;
        const auto relative = std::filesystem::relative(canonicalDirectory, root, relativeEc);
        if (relativeEc || relative.is_absolute()) continue;
        bool within = true;
        for (const auto& part : relative) {
            if (part == "..") { within = false; break; }
        }
        if (!within) continue;
        const auto depth = static_cast<std::size_t>(std::distance(root.begin(), root.end()));
        if (selectedRoot.empty() || depth > selectedDepth) {
            selectedRoot = root;
            selectedRelative = relative;
            selectedDepth = depth;
            ambiguous = false;
        } else if (depth == selectedDepth && root != selectedRoot) {
            ambiguous = true;
        }
    }
    if (selectedRoot.empty() || ambiguous) return std::nullopt;
    StagedLocalizationFile file;
    file.path = canonicalDirectory / fo4::io::from_utf8(filename);
    file.rootSelector = selectedRoot;
    file.filename = std::string(filename);
    file.kind = std::string(kind);
    file.language = std::string(language);
    file.originalExists = originalExists;
    file.originalSize = originalBytes.size();
    if (originalExists) file.originalHash = fo4::io::sha256_hex(originalBytes);
    for (const auto& part : selectedRelative) {
        if (part == ".") continue;
        if (part == ".." || part.empty()) return std::nullopt;
        file.directories.push_back(fo4::io::utf8(part));
    }
    return file;
}

std::string RadiclePluginBackend::dirtyPluginListLocked() const {
    std::string pendingList;
    for (const auto& item : plugins_) {
        if (!item.dirty && !hasStagedStringTables(item.name)) continue;
        if (!pendingList.empty()) pendingList += ", ";
        pendingList += item.name;
    }
    return pendingList;
}

bool RadiclePluginBackend::diskMatchesBaseline(const LoadedPlugin& loaded) const {
    try {
        std::error_code error;
        const auto size = std::filesystem::file_size(loaded.path, error);
        return loaded.diskBaseline && !error && size == loaded.diskBaseline->size() &&
               readFileBytes(loaded.path) == *loaded.diskBaseline;
    } catch (const std::exception&) {
        return false;
    }
}

Result<void> requirePluginUnchangedSince(const std::filesystem::path& path,
                                         std::filesystem::file_time_type loadedTime) {
    std::error_code ec;
    const auto current = std::filesystem::last_write_time(path, ec);
    if (ec || current != loadedTime) {
        return std::unexpected(Error{
            "PluginChangedOnDisk",
            path.string() + " changed while it was being loaded; try again"
        });
    }
    return {};
}

bool RadiclePluginBackend::fileUnchangedSinceLoad(const LoadedPlugin& loaded) const {
    std::error_code ec;
    const auto current = std::filesystem::last_write_time(loaded.path, ec);
    return !ec && current == loaded.loadedTime;
}

std::optional<std::filesystem::path> RadiclePluginBackend::allowedSavePath(
    const std::filesystem::path& path) const {
    std::error_code targetEc;
    const auto target = std::filesystem::weakly_canonical(path, targetEc);
    if (targetEc || target.empty()) return std::nullopt;

    const auto canonicalExtension = asciiLower(target.extension().string());
    if (canonicalExtension != ".esp" && canonicalExtension != ".esm" &&
        canonicalExtension != ".esl") {
        return std::nullopt;
    }

    if (!dataDirectory_.empty()) {
        std::error_code dataEc;
        const auto dataDir = std::filesystem::weakly_canonical(dataDirectory_, dataEc);
        if (dataEc || dataDir.empty()) return std::nullopt;
        const auto dataEnd = std::mismatch(
            dataDir.begin(), dataDir.end(), target.begin(), target.end()).first;
        if (dataEnd == dataDir.end()) return std::nullopt;
    }

    for (const auto& root : trustedSaveRoots_) {
        const auto rootEnd =
            std::mismatch(root.begin(), root.end(), target.begin(), target.end()).first;
        if (rootEnd == root.end()) {
            return target;
        }
    }
    return std::nullopt;
}

std::optional<std::filesystem::path> RadiclePluginBackend::allowedLocalizationDirectory(
    const std::filesystem::path& path, bool allowAbsent) const {
    std::error_code targetEc;
    const auto target = std::filesystem::weakly_canonical(path, targetEc);
    if (targetEc || target.empty()) return std::nullopt;
    std::error_code statusEc;
    const bool absent = allowAbsent &&
        std::filesystem::status(target, statusEc).type() == std::filesystem::file_type::not_found;
    if (!absent && !std::filesystem::is_directory(target)) {
        return std::nullopt;
    }

    if (!dataDirectory_.empty()) {
        std::error_code dataEc;
        const auto dataDir = std::filesystem::weakly_canonical(dataDirectory_, dataEc);
        if (dataEc || dataDir.empty()) return std::nullopt;
        const auto dataEnd = std::mismatch(
            dataDir.begin(), dataDir.end(), target.begin(), target.end()).first;
        if (dataEnd == dataDir.end()) return std::nullopt;
    }

    for (const auto& root : trustedSaveRoots_) {
        const auto rootEnd =
            std::mismatch(root.begin(), root.end(), target.begin(), target.end()).first;
        if (rootEnd == root.end()) return target;
    }
    return std::nullopt;
}

void RadiclePluginBackend::testAuthorizeProfileReadRoots(const nlohmann::json& arguments, TestReadRoots& readRoots) {
    for (const auto& entry : arguments.at("plugins")) {
        if (!entry.is_object() || !entry.value("resolved", false)) continue;
        const auto name = entry.value("name", std::string{}), path = entry.value("path", std::string{});
        if (name.empty() || path.empty()) continue;
        std::filesystem::path parent;
        try { parent = std::filesystem::absolute(fo4::io::from_utf8(path)).lexically_normal().parent_path(); }
        catch (const std::exception&) { throw detail::JournalRecoveryProfileInvalid("invalid profile plugin path: " + name); }
        if (!readRoots.contains(parent)) {
            if (readRoots.size() == 4096) throw detail::JournalRecoveryProfileInvalid("too many profile read roots");
            try { readRoots.emplace(parent, std::make_shared<detail::Ba2ReadRoot>(detail::Ba2ReadRoot::authorize(parent))); }
            catch (const std::exception&) { throw detail::JournalRecoveryProfileInvalid("unavailable profile plugin: " + name); }
        }
    }
}

bool RadiclePluginBackend::testRecoverJournal(fo4::journal::Session& session,
                                               const std::vector<fo4::journal::JournalRoots>& approved,
                                               const nlohmann::json& arguments, TestReadRoots& readRoots) const {
    return session.recover(approved, [&](const auto& manifest, const auto& finalPlugin, auto& config) {
        detail::prepareJournalProfile(arguments, dataDirectory_, testDataReadRoot_, readRoots, manifest, finalPlugin, config);
    });
}

RadiclePluginBackend::TestReadRoots RadiclePluginBackend::testFilterReadRoots(
    const TestReadRoots& roots, const std::vector<LoadedPlugin>& loaded) {
    TestReadRoots result;
    for (const auto& plugin : loaded) {
        const auto path = std::filesystem::absolute(plugin.path).lexically_normal();
        const auto found = roots.find(path.parent_path());
        if (found == roots.end() || !found->second || !plugin.diskBaseline) throw std::runtime_error("profile read root is unavailable");
        auto source = found->second->open(path.filename(), detail::kJournalMaxFileBytes);
        if (source->size() != plugin.diskBaseline->size()) throw std::runtime_error("profile plugin changed during load");
        std::array<std::byte, 65536> buffer{};
        for (std::size_t offset = 0; offset < plugin.diskBaseline->size();) {
            const auto count = std::min(buffer.size(), plugin.diskBaseline->size() - offset);
            source->read(offset, std::span(buffer).first(count));
            if (!std::equal(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(count), plugin.diskBaseline->begin() + static_cast<std::ptrdiff_t>(offset)))
                throw std::runtime_error("profile plugin changed during load");
            offset += count;
        }
        result.emplace(found->first, found->second);
    }
    return result;
}

std::filesystem::path RadiclePluginBackend::defaultJournalRoot() {
#if defined(FO4IDE_TEST_HOOKS)
    return {};
#else
    return fo4::journal::defaultJournalRoot();
#endif
}

}
