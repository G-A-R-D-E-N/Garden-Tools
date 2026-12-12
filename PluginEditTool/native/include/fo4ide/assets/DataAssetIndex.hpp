#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::archive {
class AssetResolver;
}

namespace fo4ide::assets {

struct DataAssetEntry {
    std::string path;
    std::uint32_t provider{0};
    bool archived{false};
    std::uint64_t size{0};
    std::uint32_t archive{0};
    std::uint32_t entry{0};
};

// Invariant: entries hold only the winning copy of each path, sorted by path, so a lookup is a binary search.
struct DataAssetSnapshot {
    std::uint64_t generation{0};
    std::shared_ptr<const fo4::archive::AssetResolver> resolver;
    std::vector<std::string> providers;
    std::vector<std::string> archiveNames;
    std::vector<DataAssetEntry> entries;
    std::vector<std::string> namelessArchives;
    std::chrono::milliseconds buildTime{0};

    const DataAssetEntry* find(std::string_view path) const;
};

struct DataAssetQuery {
    std::vector<std::string> extensions;
    std::string folder;
    std::string text;
    std::string provider;
    std::size_t offset{0};
    std::size_t limit{200};
};

struct DataAssetFolder {
    std::string path;
    std::string name;
    std::size_t count{0};
};

struct DataAssetProviderCount {
    std::string name;
    std::size_t count{0};
};

struct DataAssetPage {
    std::size_t total{0};
    std::size_t matched{0};
    std::size_t offset{0};
    std::size_t directFiles{0};
    std::vector<DataAssetFolder> folders;
    std::vector<DataAssetProviderCount> providers;
    std::vector<const DataAssetEntry*> items;
};

// Constraint: folder is a data-relative prefix, extensions match the file suffix, and every whitespace-separated word of text must appear in the path.
DataAssetPage queryDataAssets(const DataAssetSnapshot& snapshot, const DataAssetQuery& query);

std::vector<std::string> parseExtensionList(std::string_view list);

struct MaterializedDataAsset {
    std::string path;
    std::filesystem::path diskPath;
    bool archived{false};
    std::string provider;
    std::string archive;
};

// Constraint: an archived entry is extracted under cacheDir and reused while its size matches; a loose winner answers its own file.
MaterializedDataAsset materializeDataAsset(const DataAssetSnapshot& snapshot, std::string_view path,
                                           const std::filesystem::path& cacheDir);

// Thread-safe: one build runs at a time and later callers reuse its snapshot until the generation changes or a refresh is asked for.
class DataAssetIndex {
public:
    using ResolverSource = std::function<std::shared_ptr<const fo4::archive::AssetResolver>()>;
    using GenerationSource = std::function<std::uint64_t()>;

    DataAssetIndex(ResolverSource resolver, GenerationSource generation);

    std::shared_ptr<const DataAssetSnapshot> snapshot(bool refresh = false);
    std::shared_ptr<const DataAssetSnapshot> current() const;

    static std::shared_ptr<const DataAssetSnapshot> build(std::shared_ptr<const fo4::archive::AssetResolver> resolver,
                                                          std::uint64_t generation);

private:
    ResolverSource resolver_;
    GenerationSource generation_;
    std::mutex buildMutex_;
    mutable std::mutex stateMutex_;
    std::shared_ptr<const DataAssetSnapshot> snapshot_;
};

}  // namespace fo4ide::assets
