#include <fo4ide/assets/DataAssetIndex.hpp>

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

#include <fo4/archive/assets.hpp>
#include <fo4/io/atomic_write.hpp>
#include <fo4/io/path_text.hpp>

#include <fo4ide/core/PayloadLimits.hpp>

namespace fo4ide::assets {

namespace {

std::string lowered(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return out;
}

std::string normalizedFolder(std::string_view folder) {
    auto text = lowered(folder);
    std::replace(text.begin(), text.end(), '\\', '/');
    while (!text.empty() && (text.front() == '/' || std::isspace(static_cast<unsigned char>(text.front())))) {
        text.erase(text.begin());
    }
    while (!text.empty() && (text.back() == '/' || std::isspace(static_cast<unsigned char>(text.back())))) {
        text.pop_back();
    }
    if (text == "data") return {};
    if (text.starts_with("data/")) text.erase(0, 5);
    return text;
}

std::vector<std::string> searchWords(std::string_view text) {
    auto folded = lowered(text);
    std::replace(folded.begin(), folded.end(), '\\', '/');
    std::vector<std::string> words;
    std::istringstream stream(folded);
    for (std::string word; stream >> word;) words.push_back(std::move(word));
    return words;
}

std::string providerName(const std::filesystem::path& root) {
    auto name = root.filename();
    if (name.empty()) name = root.parent_path().filename();
    return fo4::io::utf8(name);
}

bool hasPrefix(const std::filesystem::path::string_type& text, const std::filesystem::path::string_type& prefix) {
    return !prefix.empty() && text.size() > prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

struct ProviderTable {
    std::vector<std::string> names;
    std::unordered_map<std::string, std::uint32_t> ids;

    std::uint32_t intern(const std::string& name) {
        const auto found = ids.find(name);
        if (found != ids.end()) return found->second;
        const auto id = static_cast<std::uint32_t>(names.size());
        names.push_back(name);
        ids.emplace(name, id);
        return id;
    }
};

std::vector<std::string> foldedExtensions(const std::vector<std::string>& extensions) {
    std::vector<std::string> out;
    out.reserve(extensions.size());
    for (const auto& extension : extensions) {
        auto folded = lowered(extension);
        if (!folded.empty() && folded.front() != '.') folded.insert(folded.begin(), '.');
        if (!folded.empty()) out.push_back(std::move(folded));
    }
    return out;
}

std::optional<std::uint32_t> providerFilterFor(const DataAssetSnapshot& snapshot, const std::string& provider) {
    if (provider.empty()) return std::nullopt;
    const auto found = std::find(snapshot.providers.begin(), snapshot.providers.end(), provider);
    // Constraint: an unknown mod name filters to an id no entry carries, so the page comes back empty.
    return static_cast<std::uint32_t>(found - snapshot.providers.begin());
}

auto folderRange(const DataAssetSnapshot& snapshot, const std::string& folder) {
    if (folder.empty()) return std::pair{snapshot.entries.cbegin(), snapshot.entries.cend()};
    const auto before = [](const DataAssetEntry& entry, const std::string& key) { return entry.path < key; };
    const auto first = std::lower_bound(snapshot.entries.cbegin(), snapshot.entries.cend(), folder + "/", before);
    return std::pair{first, std::lower_bound(first, snapshot.entries.cend(), folder + "0", before)};
}

std::vector<DataAssetProviderCount> rankedProviders(const DataAssetSnapshot& snapshot, const std::vector<std::size_t>& counts) {
    std::vector<DataAssetProviderCount> out;
    for (std::size_t index = 0; index < counts.size(); ++index) {
        if (counts[index] > 0) out.push_back(DataAssetProviderCount{snapshot.providers[index], counts[index]});
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return a.count != b.count ? a.count > b.count : a.name < b.name;
    });
    return out;
}

}  // namespace

const DataAssetEntry* DataAssetSnapshot::find(std::string_view path) const {
    const auto it = std::lower_bound(entries.begin(), entries.end(), path, [](const DataAssetEntry& entry, std::string_view key) {
        return entry.path < key;
    });
    if (it == entries.end() || it->path != path) return nullptr;
    return &*it;
}

std::vector<std::string> parseExtensionList(std::string_view list) {
    std::vector<std::string> out;
    std::string current;
    const auto flush = [&] {
        while (!current.empty() && (current.front() == '*' || std::isspace(static_cast<unsigned char>(current.front())))) {
            current.erase(current.begin());
        }
        while (!current.empty() && std::isspace(static_cast<unsigned char>(current.back()))) current.pop_back();
        if (!current.empty()) {
            if (current.front() != '.') current.insert(current.begin(), '.');
            out.push_back(lowered(current));
        }
        current.clear();
    };
    for (const char ch : list) {
        if (ch == ',' || ch == ';' || ch == '|') {
            flush();
        } else {
            current.push_back(ch);
        }
    }
    flush();
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

std::shared_ptr<const DataAssetSnapshot> DataAssetIndex::build(std::shared_ptr<const fo4::archive::AssetResolver> resolver,
                                                              std::uint64_t generation) {
    const auto started = std::chrono::steady_clock::now();
    auto snapshot = std::make_shared<DataAssetSnapshot>();
    snapshot->generation = generation;
    snapshot->resolver = resolver;
    if (!resolver) return snapshot;

    const auto& roots = resolver->roots();
    std::vector<std::filesystem::path::string_type> rootKeys;
    rootKeys.reserve(roots.size());
    for (const auto& root : roots) {
        auto key = root.native();
        if (!key.empty() && key.back() != std::filesystem::path::preferred_separator) key.push_back(std::filesystem::path::preferred_separator);
        rootKeys.push_back(std::move(key));
    }
    const auto ownerRoot = [&](const std::filesystem::path& file) -> std::optional<std::size_t> {
        const auto& text = file.native();
        for (std::size_t index = 0; index < rootKeys.size(); ++index) {
            if (hasPrefix(text, rootKeys[index])) return index;
        }
        return std::nullopt;
    };

    ProviderTable providers;
    std::vector<std::uint32_t> archiveProvider;
    const auto& archives = resolver->archives();
    archiveProvider.reserve(archives.size());
    snapshot->archiveNames.reserve(archives.size());
    for (const auto& archive : archives) {
        const auto owner = ownerRoot(archive.path());
        const auto name = owner ? providerName(roots[*owner]) : providerName(archive.path().parent_path());
        archiveProvider.push_back(providers.intern(name));
        snapshot->archiveNames.push_back(fo4::io::utf8(archive.path().filename()));
    }

    auto report = resolver->list_report("", "", false);
    for (const auto index : report.nameless_archives) {
        if (index < snapshot->archiveNames.size()) snapshot->namelessArchives.push_back(snapshot->archiveNames[index]);
    }

    std::unordered_map<std::filesystem::path::string_type, std::uint32_t> folderOwner;
    snapshot->entries.reserve(report.entries.size());
    for (auto& listing : report.entries) {
        // Constraint: a root's top level holds archives, plugins and mod-manager files, never loose game assets.
        if (listing.path.find('/') == std::string::npos) continue;
        DataAssetEntry entry;
        entry.path = std::move(listing.path);
        entry.size = listing.size;
        if (listing.location.origin == fo4::archive::AssetOrigin::archive) {
            entry.archived = true;
            entry.archive = static_cast<std::uint32_t>(listing.location.archive);
            entry.entry = static_cast<std::uint32_t>(listing.location.entry);
            entry.provider = listing.location.archive < archiveProvider.size() ? archiveProvider[listing.location.archive] : 0;
        } else {
            const auto parent = listing.location.loose_path.parent_path().native();
            const auto cached = folderOwner.find(parent);
            if (cached != folderOwner.end()) {
                entry.provider = cached->second;
            } else {
                const auto owner = ownerRoot(listing.location.loose_path);
                const auto name = owner ? providerName(roots[*owner]) : providerName(listing.location.loose_path.parent_path());
                entry.provider = providers.intern(name);
                folderOwner.emplace(parent, entry.provider);
            }
        }
        snapshot->entries.push_back(std::move(entry));
    }
    snapshot->providers = std::move(providers.names);
    snapshot->buildTime = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started);
    return snapshot;
}

DataAssetPage queryDataAssets(const DataAssetSnapshot& snapshot, const DataAssetQuery& query) {
    DataAssetPage page;
    const auto extensions = foldedExtensions(query.extensions);
    const auto folder = normalizedFolder(query.folder);
    const auto words = searchWords(query.text);
    const auto limit = std::min<std::size_t>(query.limit, core::kMaxPageLimit);
    const auto providerFilter = providerFilterFor(snapshot, query.provider);
    page.offset = query.offset;

    const auto typeMatches = [&](const std::string& path) {
        return extensions.empty() || std::any_of(extensions.begin(), extensions.end(), [&](const std::string& extension) {
            return path.size() > extension.size() && path.ends_with(extension);
        });
    };
    const auto textMatches = [&](const std::string& path) {
        return std::all_of(words.begin(), words.end(), [&](const std::string& word) {
            return path.find(word) != std::string::npos;
        });
    };
    page.total = static_cast<std::size_t>(std::count_if(snapshot.entries.begin(), snapshot.entries.end(),
                                                        [&](const DataAssetEntry& entry) { return typeMatches(entry.path); }));

    const std::string prefix = folder.empty() ? std::string{} : folder + "/";
    const auto [first, last] = folderRange(snapshot, folder);
    std::map<std::string, std::size_t> children;
    std::vector<std::size_t> providerCounts(snapshot.providers.size(), 0);
    for (auto it = first; it != last; ++it) {
        const auto& entry = *it;
        if (!typeMatches(entry.path) || !textMatches(entry.path)) continue;
        if (entry.provider < providerCounts.size()) ++providerCounts[entry.provider];
        if (providerFilter && entry.provider != *providerFilter) continue;
        const std::string_view rest = std::string_view(entry.path).substr(prefix.size());
        const auto slash = rest.find('/');
        if (slash == std::string_view::npos) ++page.directFiles;
        else ++children[std::string(rest.substr(0, slash))];
        if (page.matched >= query.offset && page.items.size() < limit) page.items.push_back(&entry);
        ++page.matched;
    }

    page.folders.reserve(children.size());
    for (auto& [name, count] : children) page.folders.push_back(DataAssetFolder{prefix + name, name, count});
    page.providers = rankedProviders(snapshot, providerCounts);
    return page;
}

MaterializedDataAsset materializeDataAsset(const DataAssetSnapshot& snapshot, std::string_view path,
                                           const std::filesystem::path& cacheDir) {
    const auto key = fo4::archive::normalize_asset_path(path);
    const auto* entry = snapshot.find(key);
    if (entry == nullptr || !snapshot.resolver) {
        throw std::runtime_error(std::string(path) + " is not in the loaded Data folder or MO2 profile");
    }
    MaterializedDataAsset out;
    out.path = key;
    out.archived = entry->archived;
    out.provider = entry->provider < snapshot.providers.size() ? snapshot.providers[entry->provider] : std::string{};
    if (!entry->archived) {
        const auto loose = snapshot.resolver->locate_loose(key);
        if (!loose) throw std::runtime_error(key + " is no longer on disk; refresh the data list");
        out.diskPath = *loose;
        return out;
    }

    const auto& archives = snapshot.resolver->archives();
    if (entry->archive >= archives.size()) throw std::runtime_error(key + " points at an archive that is no longer open");
    const auto& archive = archives[entry->archive];
    out.archive = entry->archive < snapshot.archiveNames.size() ? snapshot.archiveNames[entry->archive] : std::string{};

    std::ostringstream tag;
    tag << std::hex << std::setw(16) << std::setfill('0')
        << std::hash<std::string>{}(fo4::io::utf8(archive.path()) + "|" + key + "|" + std::to_string(entry->size));
    const auto fileName = fo4::io::from_utf8(key.substr(key.find_last_of('/') == std::string::npos ? 0 : key.find_last_of('/') + 1));
    const auto base = cacheDir.empty() ? std::filesystem::temp_directory_path() / "fo4ide" : cacheDir;
    const auto target = base / "data-assets" / tag.str() / fileName;

    std::error_code code;
    if (std::filesystem::is_regular_file(target, code) && std::filesystem::file_size(target, code) == entry->size && !code) {
        out.diskPath = target;
        return out;
    }
    const fo4::archive::AssetLocation location{fo4::archive::AssetOrigin::archive, {}, entry->archive, entry->entry};
    const auto bytes = snapshot.resolver->read(location);
    std::filesystem::create_directories(target.parent_path());
    fo4::io::write_file_atomic(target, bytes);
    out.diskPath = target;
    return out;
}

DataAssetIndex::DataAssetIndex(ResolverSource resolver, GenerationSource generation)
    : resolver_(std::move(resolver)), generation_(std::move(generation)) {}

std::shared_ptr<const DataAssetSnapshot> DataAssetIndex::current() const {
    std::lock_guard guard(stateMutex_);
    return snapshot_;
}

std::shared_ptr<const DataAssetSnapshot> DataAssetIndex::snapshot(bool refresh) {
    const auto wanted = generation_ ? generation_() : 0;
    const auto seen = current();
    if (!refresh && seen && seen->generation == wanted) return seen;

    std::lock_guard build(buildMutex_);
    const auto again = current();
    if (again && again != seen && again->generation == (generation_ ? generation_() : 0)) return again;
    const auto generation = generation_ ? generation_() : 0;
    auto resolver = resolver_ ? resolver_() : nullptr;
    auto fresh = DataAssetIndex::build(std::move(resolver), generation);
    std::lock_guard guard(stateMutex_);
    snapshot_ = fresh;
    return fresh;
}

}  // namespace fo4ide::assets
