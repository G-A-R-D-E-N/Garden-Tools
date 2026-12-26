#pragma once

#include "fo4/archive/ba2_reader.hpp"
#include "fo4/archive/path_filter.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::archive {

inline constexpr std::uint64_t k_ba2_max_split_mb = 1ULL << 20;

struct Ba2PackSettings {
  std::uint32_t version{0};
  std::string compression{"perType"};
  bool compress{true};
  bool share_data{false};
  std::uint64_t split_mb{0};
};

struct Ba2PackPolicy {
  Ba2PackOptions options;
  Ba2Compression file_compression{Ba2Compression::automatic};
};

// Requires: version 0 means the default (1); compression is perType, all or none (any case); split_mb stays at or under k_ba2_max_split_mb.
std::expected<Ba2PackPolicy, Ba2OpError> resolve_ba2_pack_policy(Ba2Kind kind, const Ba2PackSettings& settings);

// Invariant: simple and wildcard modes fold case and treat / and the backslash alike; regex mode sees the path as given; an empty filter matches everything; an unknown mode throws std::invalid_argument; build one matcher per scan because wildcard and regex modes compile a pattern.
class Ba2PathMatcher {
public:
  Ba2PathMatcher(std::string_view filter, std::string_view mode);

  bool matches(std::string_view path) const;

private:
  bool fold_slashes_;
  PathFilter filter_;
};

bool ba2_path_matches(std::string_view path, std::string_view filter, std::string_view mode);

// Invariant: a directory source adds every regular file below it; a file link resolving outside its root (or directory source) is refused; with a root every path is made relative to the root and must lie inside it, without one a directory is its own root and a file keeps its name; later duplicates (case-folded) are dropped.
std::expected<std::vector<Ba2SourceFile>, Ba2OpError> collect_ba2_pack_sources(
    const std::vector<std::filesystem::path>& sources,
    const std::filesystem::path& root);

struct ModExportPlugin {
  std::string name;
  std::filesystem::path source_path;
};

struct ModExportAsset {
  std::filesystem::path source_path;
  std::string relative_path;
};

struct ModExportRequest {
  std::string mod_name;
  bool loose{false};
  bool overwrite{false};
  std::filesystem::path output_dir;
  Ba2PackSettings settings;
  std::vector<ModExportPlugin> plugins;
  std::vector<ModExportAsset> assets;
};

struct ModExportCopy {
  std::filesystem::path source;
  std::filesystem::path dest;
  std::string kind;
};

struct ModExportArchive {
  std::string kind;
  bool textures{false};
  std::filesystem::path path;
  std::vector<Ba2SourceFile> files;
};

struct ModExportPlan {
  std::string mod_name;
  bool loose{false};
  std::filesystem::path output_dir;
  std::vector<ModExportCopy> copies;
  std::size_t plugin_count{0};
  std::vector<ModExportArchive> archives;
  Ba2PackPolicy policy;
};

struct ModExportWritten {
  std::filesystem::path path;
  std::string kind;
  std::uint64_t bytes{0};
  std::size_t entries{0};
  std::size_t shared_chunks{0};
  std::uint64_t shared_bytes{0};
};

struct ModExportResult {
  ModExportPlan plan;
  std::vector<ModExportWritten> written;
  std::uint64_t total_bytes{0};
  std::uint64_t shared_bytes{0};
  std::size_t loose_file_count{0};
  std::vector<Ba2CreatedFile> created;
  std::vector<std::filesystem::path> created_dirs;
};

// Invariant: nothing is written; DDS paths go to the Textures archive and every other path to Main; official and Creation Club archive names are refused, for archives and copied files alike; an existing official or Creation Club plugin is never replaced; a copy never takes a backup's name; a copy never takes the destination of an archive or of one of its numbered parts.
std::expected<ModExportPlan, Ba2OpError> plan_mod_export(const ModExportRequest& request);

// Invariant: a failed run removes the files it created and restores the files it replaced, where they still hold what it wrote, then removes the folders it created that are empty; a backup it cannot restore is left beside the file.
std::expected<ModExportResult, Ba2OpError> run_mod_export(const ModExportRequest& request);

// Invariant: undoes a successful run the same way, for a caller that cannot deliver the result; the backups last as long as the result.
void discard_mod_export(const ModExportResult& result);

}  // namespace fo4::archive
