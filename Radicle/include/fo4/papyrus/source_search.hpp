#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace fo4::papyrus {

struct SourceSearchHit {
    std::filesystem::path path;
    std::string script;
    std::size_t line{0};
    std::string text;
};

struct SourceSearchResult {
    std::vector<SourceSearchHit> hits;
    bool truncated{false};
    bool cancelled{false};
    std::size_t files_scanned{0};
};

// Constraint: roots are listed highest priority first; a relative path already seen in an earlier root is skipped.
SourceSearchResult search_papyrus_sources(std::span<const std::filesystem::path> roots,
                                          const std::string& text,
                                          std::size_t limit,
                                          const std::function<bool()>& cancelled = {});

}
