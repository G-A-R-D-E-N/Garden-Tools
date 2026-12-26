#pragma once

#include "fo4/archive/ba2_reader.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fo4::archive {

class AssetPathError : public std::invalid_argument {
public:
  using std::invalid_argument::invalid_argument;
};

std::vector<std::filesystem::path> archive_load_order(const std::filesystem::path& data_dir,
                                                      std::span<const std::string> ini_archives,
                                                      std::span<const std::string> plugins);

struct ArchiveLoadOrderReport {
  std::vector<std::filesystem::path> archives;
  std::vector<std::string> missing;
  bool directory_readable{true};
};

ArchiveLoadOrderReport report_archive_load_order(const std::filesystem::path& data_dir,
                                                 std::span<const std::string> ini_archives,
                                                 std::span<const std::string> plugins);

/* roots are ordered high to low priority: a file name found in an earlier root wins. */
ArchiveLoadOrderReport report_archive_load_order_roots(std::span<const std::filesystem::path> roots,
                                                       std::span<const std::string> ini_archives,
                                                       std::span<const std::string> plugins);

std::string normalize_asset_path(std::string_view path);

enum class AssetOrigin : std::uint8_t {
  loose,
  archive,
};

struct AssetLocation {
  AssetOrigin origin{AssetOrigin::loose};
  std::filesystem::path loose_path;
  std::size_t archive{0};
  std::size_t entry{0};
};

struct AssetListing {
  std::string path;
  AssetLocation location;
  std::uint64_t size{0};
  bool shadowed{false};
};

struct AssetListResult {
  std::vector<AssetListing> entries;
  std::vector<std::size_t> nameless_archives;
  [[nodiscard]] bool incomplete() const noexcept { return !nameless_archives.empty(); }
};

enum class ArchiveFailurePolicy : std::uint8_t {
  fail,
  skip,
};

struct ArchiveFailure {
  std::size_t index{0};  // invariant: the position in the archive list the caller passed
  std::filesystem::path path;
  std::string message;
};

struct AssetOpenResult;

// Invariant: answers are kept for the cache's lifetime, so use one per run and never share it across threads.
struct LooseLookupCache {
  std::unordered_map<std::filesystem::path::string_type, bool> files;
  std::unordered_map<std::filesystem::path::string_type, bool> directories;
  std::unordered_map<std::filesystem::path::string_type, std::vector<std::filesystem::path>> listings;
  std::unordered_map<std::filesystem::path::string_type, bool> usable_roots;
};

// Immutable after open; const members are thread-safe.
class AssetResolver {
public:
  static AssetResolver open(const std::filesystem::path& data_dir,
                            std::span<const std::filesystem::path> archives);
  static AssetResolver open_roots(std::span<const std::filesystem::path> roots,
                                  std::span<const std::filesystem::path> archives);

  // Invariant: under ArchiveFailurePolicy::skip an archive that cannot be read is dropped and reported, and the readable archives keep their relative order.
  // Invariant: under ArchiveFailurePolicy::fail the first unreadable archive throws, as open_roots does.
  static AssetOpenResult open_roots(std::span<const std::filesystem::path> roots,
                                    std::span<const std::filesystem::path> archives,
                                    ArchiveFailurePolicy policy);

  const std::vector<std::filesystem::path>& roots() const noexcept { return roots_; }
  const std::vector<Ba2Reader>& archives() const noexcept { return archives_; }

  std::optional<AssetLocation> locate(std::string_view data_relative_path) const;
  std::optional<AssetLocation> locate(std::string_view data_relative_path, LooseLookupCache& cache) const;
  // Invariant: a loose lookup never falls through to an archive, so an input stays a disk file.
  std::optional<std::filesystem::path> locate_loose(std::string_view data_relative_path) const;
  // Invariant: an archive that is ambiguous for a path ends the archive search, so a lower archive never supplies a different file.
  std::optional<AssetLocation> locate_in_archives(std::string_view data_relative_path) const;
  // Invariant: returns the archive that ended locate_in_archives for this path as ambiguous, else nullopt.
  std::optional<std::size_t> ambiguous_archive(std::string_view data_relative_path) const;
  std::vector<std::byte> read(const AssetLocation& location) const;
  std::vector<AssetListing> list(std::string_view prefix, std::string_view extension, bool include_shadowed) const;
  AssetListResult list_report(std::string_view prefix, std::string_view extension, bool include_shadowed) const;

private:
  std::vector<std::filesystem::path> roots_;
  std::vector<Ba2Reader> archives_;
};

struct AssetOpenResult {
  AssetResolver resolver;
  std::vector<ArchiveFailure> failures;
};

}  // namespace fo4::archive
