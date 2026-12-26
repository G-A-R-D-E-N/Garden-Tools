#pragma once

#include "fo4/archive/ba2.hpp"
#include "fo4/archive/ba2_texture.hpp"
#include "fo4/io/file_io.hpp"

#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

// --- ba2_compat.hpp ---
namespace fo4::io {
class HeldDirectory;
}

namespace fo4::archive {

inline constexpr std::uint32_t k_ba2_version_v1 = 1u;
inline constexpr std::uint8_t k_ba2_pc_linear_tile_mode = 8u;

enum class Ba2PackTarget {
  pc,
  xbox,
};

struct Ba2PackDiagnostic {
  std::string code;
  std::string entry_path;
  std::string message;
  bool is_error{false};
};

void stamp_ba2_v1_compatibility(Ba2GeneralArchive& archive) noexcept;
void stamp_ba2_v1_compatibility(Ba2TextureArchive& archive) noexcept;

std::vector<std::byte> write_ba2_general_v1(const Ba2GeneralArchive& archive);
std::vector<std::byte> write_ba2_texture_v1(const Ba2TextureArchive& archive);

bool has_pc_linear_tile_mode(const Ba2TextureEntry& entry) noexcept;

std::vector<Ba2PackDiagnostic> validate_ba2_general_for_target(
    const Ba2GeneralArchive& archive,
    Ba2PackTarget target = Ba2PackTarget::pc);

std::vector<Ba2PackDiagnostic> validate_ba2_texture_for_target(
    const Ba2TextureArchive& archive,
    Ba2PackTarget target = Ba2PackTarget::pc);

}  // namespace fo4::archive

// --- ba2_open.hpp ---
namespace fo4::archive {

using AnyBa2Archive = std::variant<Ba2GeneralArchive, Ba2TextureArchive>;

AnyBa2Archive open_ba2(const std::filesystem::path& path);

}

// --- ba2_reader.hpp ---
namespace fo4::archive {

class FileCursor;
struct Ba2FoldedIndex;

class Ba2ByteSource {
public:
  virtual ~Ba2ByteSource() = default;
  virtual std::uint64_t size() const noexcept = 0;
  // Reads must fill the range or throw, always from the same held source.
  virtual void read(std::uint64_t offset, std::span<std::byte> out) const = 0;
};

std::string hash_byte_source(const std::shared_ptr<const Ba2ByteSource>& source);

struct Ba2FileStamp {
  std::uintmax_t size{0};
  std::filesystem::file_time_type modified{};
  bool operator==(const Ba2FileStamp&) const = default;
};

enum class Ba2Kind : std::uint8_t {
  general,
  texture,
};

struct Ba2ChunkLocation {
  std::uint64_t offset{0};
  std::uint32_t packed_size{0};
  std::uint32_t unpacked_size{0};
  std::uint16_t mip_first{0};
  std::uint16_t mip_last{0};
};

struct Ba2EntryInfo {
  std::string path;
  std::uint32_t name_hash{0};
  std::uint32_t extension_hash{0};
  std::uint32_t directory_hash{0};
  std::uint8_t unknown{0};
  Ba2TextureInfo texture;
  std::vector<Ba2ChunkLocation> chunks;

  std::uint64_t unpacked_size() const noexcept;
};

struct Ba2ExtractedPayload {
  std::vector<std::byte> bytes;
  std::uint64_t size{0};
  std::string sha256;
};

struct Ba2IndexLimits {
  std::size_t max_entries{1000000};
  std::uint64_t max_bytes{256ull * 1024 * 1024};
};

class Ba2Snapshot {
public:
  static Ba2Snapshot open(std::shared_ptr<const Ba2ByteSource> source);
  static Ba2Snapshot open(std::shared_ptr<const Ba2ByteSource> source, Ba2IndexLimits limits);

  const std::vector<Ba2EntryInfo>& entries() const noexcept;
  Ba2Kind kind() const noexcept;
  std::uint32_t version() const noexcept;
  bool has_name_table() const noexcept;
  const std::string& archive_sha256() const noexcept;
  std::uint64_t index_bytes() const noexcept;
  std::optional<std::size_t> find(std::string_view path) const;
  Ba2ExtractedPayload extract(std::size_t index, std::uint64_t max_bytes) const;
  std::vector<Ba2ExtractedPayload> extract_many(std::span<const std::size_t> indices,
                                               std::uint64_t max_total_bytes) const;

private:
  Ba2Snapshot() = default;
  struct Impl;
  std::shared_ptr<Impl> impl_;
};

class Ba2Reader {
public:
  static Ba2Reader open(const std::filesystem::path& path);

  const std::filesystem::path& path() const noexcept { return path_; }
  Ba2Kind kind() const noexcept { return kind_; }
  std::uint32_t version() const noexcept { return version_; }
  bool has_name_table() const noexcept { return has_name_table_; }
  const std::vector<Ba2EntryInfo>& entries() const noexcept { return entries_; }

  std::optional<std::size_t> find(std::string_view path) const;
  // Invariant: true only when a nameless archive holds several entries under this path's hash, which find() refuses to choose between.
  bool is_ambiguous(std::string_view path) const;
  std::vector<std::byte> extract(std::size_t index) const;

private:
  friend class Ba2Snapshot;
  static Ba2Reader open_source(const std::shared_ptr<const Ba2ByteSource>& source,
                               const std::filesystem::path& label, Ba2IndexLimits limits,
                               std::uint64_t* index_bytes);
  std::vector<std::byte> extract_with(FileCursor& file, std::size_t index,
                                      std::uint64_t max_input_bytes) const;

  std::filesystem::path path_;
  Ba2FileStamp stamp_;
  Ba2Kind kind_{Ba2Kind::general};
  std::uint32_t version_{0};
  bool has_name_table_{false};
  std::vector<Ba2EntryInfo> entries_;
  std::unordered_map<std::string, std::size_t> by_path_;
  std::unordered_map<std::string, std::size_t> exact_;
  std::unordered_set<std::string> ambiguous_;
  std::shared_ptr<Ba2FoldedIndex> folded_;
};

struct Ba2IntegrityFinding {
  std::filesystem::path path;
  std::string message;
};

// Invariant: header and index scan only, no payload is read; a missing, short, bad-magic or out-of-range archive reports once, in input order.
std::vector<Ba2IntegrityFinding> check_ba2_integrity(std::span<const std::filesystem::path> paths);

}  // namespace fo4::archive

// --- ba2_entry_access.hpp ---
namespace fo4::archive {

inline const Ba2GeneralEntry* find_entry(const Ba2GeneralArchive& archive, std::string_view path) {
  return find_ba2_general_entry(archive, path);
}

inline const Ba2TextureEntry* find_entry(const Ba2TextureArchive& archive, std::string_view path) {
  return find_ba2_texture_entry(archive, path);
}

template <typename Entry>
std::vector<std::byte> extract_entry(const Entry& entry) {
  if constexpr (std::is_same_v<Entry, Ba2GeneralEntry>) {
    return extract_ba2_general_entry(entry);
  } else {
    return extract_ba2_texture_entry(entry);
  }
}

template <typename Entry>
std::uint64_t entry_decompressed_size(const Entry& entry) noexcept {
  std::uint64_t total = 0;
  for (const auto& chunk : entry.chunks) total += chunk.decompressed_size;
  return total;
}

}  // namespace fo4::archive

// --- ba2_pack.hpp ---
namespace fo4::archive {

enum class Ba2Compression : std::uint8_t {
  automatic,
  stored,
  deflate,
};

bool ba2_path_should_compress(std::string_view path);

struct Ba2PackOptions {
  Ba2Kind kind{Ba2Kind::general};
  std::uint32_t version{1};
  bool compress{true};
  bool share_data{true};
  std::uint64_t split_bytes{0};
};

struct Ba2PackPart {
  std::vector<std::byte> bytes;
  std::size_t file_count{0};
  std::size_t shared_chunks{0};
  std::uint64_t shared_bytes{0};
};

std::filesystem::path ba2_split_path(const std::filesystem::path& base, std::size_t part_index);

class Ba2Packer {
public:
  explicit Ba2Packer(Ba2PackOptions options);

  void add(std::string_view path, std::span<const std::byte> data,
           Ba2Compression compression = Ba2Compression::automatic);
  // Requires an entry of the packer's kind with a path; its chunks are kept as they are.
  void add_entry(Ba2GeneralEntry entry);
  void add_entry(Ba2TextureEntry entry);

  std::size_t size() const noexcept;
  std::vector<Ba2PackPart> finish();

private:
  void reserve_name(std::string_view path);

  Ba2PackOptions options_;
  std::set<std::string> names_;
  std::vector<Ba2GeneralEntry> general_;
  std::vector<Ba2TextureEntry> textures_;
};

struct Ba2Edit {
  std::string path;
  std::optional<std::vector<std::byte>> data;
  Ba2Compression compression{Ba2Compression::automatic};
};

std::vector<Ba2PackPart> repack_ba2(const std::filesystem::path& source,
                                    std::span<const Ba2Edit> edits,
                                    Ba2PackOptions options);

struct Ba2Summary {
  Ba2Kind kind{Ba2Kind::general};
  std::uint32_t version{0};
  bool has_name_table{false};
  std::uint64_t file_size{0};
  std::size_t entry_count{0};
  std::size_t chunk_count{0};
  std::size_t compressed_chunks{0};
  std::size_t stored_chunks{0};
  std::size_t shared_chunks{0};
  std::uint64_t shared_bytes{0};
  std::uint64_t packed_bytes{0};
  std::uint64_t unpacked_bytes{0};
};

Ba2Summary summarize_ba2(const Ba2Reader& reader);

struct Ba2IdenticalGroup {
  std::uint64_t size{0};
  std::vector<std::size_t> entries;
};

std::vector<Ba2IdenticalGroup> find_identical_entries(const Ba2Reader& reader);

}  // namespace fo4::archive

// --- ba2_ops.hpp ---
namespace fo4::archive {

struct Ba2OpError {
  std::string code;
  std::string message;
};

struct Ba2ListEntry {
  std::string path;
  std::uint64_t size{0};
};

struct Ba2ListResult {
  std::string archive_name;
  std::size_t total_count{0};
  std::size_t shown_count{0};
  bool truncated{false};
  std::vector<Ba2ListEntry> entries;
};

struct Ba2CompareResult {
  std::string archive_a;
  std::string archive_b;
  std::vector<std::string> added;
  std::vector<std::string> removed;
  std::vector<std::string> changed;
  std::size_t identical_count{0};
};

struct Ba2ExtractBatchResult {
  std::size_t extracted_count{0};
  std::size_t matched_count{0};
  std::size_t limit{0};
};

struct Ba2SourceFile {
  std::filesystem::path source_path;
  std::string relative_path;
};

struct Ba2DiskEdit {
  std::string relative_path;
  std::filesystem::path source_path;
  bool remove{false};
};

struct Ba2WrittenPart {
  std::filesystem::path path;
  std::size_t files{0};
  std::size_t bytes{0};
  std::size_t shared_chunks{0};
  std::uint64_t shared_bytes{0};
};

struct Ba2RewriteResult {
  std::filesystem::path output;
  std::string type;
  std::uint32_t from_version{0};
  std::uint32_t version{0};
  std::size_t entries{0};
  std::size_t bytes{0};
  std::vector<Ba2PackDiagnostic> diagnostics;
};

std::string sanitize_relative_archive_path(std::string_view raw);
bool is_plain_file_name(std::string_view name);
bool is_dds_archive_path(std::string_view path);

bool ba2_entry_matches_disk(const std::filesystem::path& archive_path,
                            const AnyBa2Archive& archive,
                            std::string_view inner_path) noexcept;

Ba2ListResult list_ba2_entries(const std::filesystem::path& archive_path,
                               std::string_view filter,
                               std::string_view filter_mode,
                               int limit);

std::vector<std::byte> extract_ba2_entry_bytes(
    const std::filesystem::path& archive_path,
    std::string_view inner_path,
    std::optional<std::uint64_t> max_entry_bytes = std::nullopt);

Ba2CompareResult compare_ba2_archives(const std::filesystem::path& archive_a,
                                      const std::filesystem::path& archive_b);

std::vector<std::filesystem::path> plugin_scope_texture_roots(const std::filesystem::path& plugin_path);

std::string extract_ba2_file_to_disk(const std::filesystem::path& archive_path,
                                     std::string_view inner_path,
                                     const std::filesystem::path& output_path,
                                     bool overwrite);

Ba2ExtractBatchResult extract_ba2_selected_to_disk(
    const std::filesystem::path& archive_path,
    const std::vector<std::string>& inner_paths,
    const std::filesystem::path& output_directory,
    bool overwrite,
    const std::function<bool(std::string_view)>& is_protected_name = {});

Ba2ExtractBatchResult extract_ba2_all_to_disk(
    const std::filesystem::path& archive_path,
    const std::filesystem::path& output_directory,
    std::string_view filter,
    std::string_view filter_mode,
    int limit,
    bool overwrite,
    const std::function<bool(std::string_view)>& is_protected_name = {});

// Constraint: the last owner removes the backup file, unless keep says it is the only copy left of the original.
struct Ba2Backup {
  std::filesystem::path path;
  bool keep{false};
  ~Ba2Backup() {
    std::error_code ec;
    if (!keep) std::filesystem::remove(path, ec);
  }
};

struct Ba2CreatedFile {
  std::filesystem::path path;
  std::uintmax_t size{0};
  std::string sha256;
  io::FileIdentity identity;
  std::shared_ptr<Ba2Backup> replaced{};
};

// Invariant: a file is recorded in created before it is published, with a backup of any file it replaces; a refused write records nothing.
bool write_ba2_output(const std::filesystem::path& output,
                      std::span<const std::byte> bytes,
                      bool overwrite,
                      std::vector<Ba2CreatedFile>* created);

bool write_ba2_output(const io::HeldDirectory& directory,
                      const std::filesystem::path& filename,
                      std::span<const std::byte> bytes,
                      bool overwrite,
                      std::vector<Ba2CreatedFile>* created);

std::expected<std::vector<Ba2WrittenPart>, Ba2OpError> write_ba2_parts(
    const std::vector<Ba2PackPart>& parts,
    const std::filesystem::path& output_ba2,
    bool overwrite,
    bool prune_stale,
    const std::function<bool(const std::filesystem::path&)>& is_protected_archive = {},
    std::vector<Ba2CreatedFile>* created = nullptr);

std::expected<std::vector<Ba2WrittenPart>, Ba2OpError> pack_ba2_files_to_disk(
    const std::vector<Ba2SourceFile>& files,
    const std::filesystem::path& output_ba2,
    const Ba2PackOptions& options,
    Ba2Compression mode,
    bool overwrite,
    bool prune_stale,
    const std::function<bool(const std::filesystem::path&)>& is_protected_archive = {},
    std::vector<Ba2CreatedFile>* created = nullptr);

std::expected<std::vector<Ba2WrittenPart>, Ba2OpError> edit_ba2_file_to_disk(
    const std::filesystem::path& archive_path,
    const std::vector<Ba2DiskEdit>& edits,
    const std::filesystem::path& output_ba2,
    const Ba2PackOptions& options,
    Ba2Compression mode,
    bool overwrite,
    std::vector<Ba2CreatedFile>* created = nullptr);

std::expected<Ba2RewriteResult, Ba2OpError> rewrite_ba2_version(
    const std::filesystem::path& archive_path,
    const std::filesystem::path& output_ba2,
    std::uint32_t version,
    bool overwrite);

}  // namespace fo4::archive
