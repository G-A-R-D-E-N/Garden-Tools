#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/previs/detect.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::previs {

// Invariant: a missing, unreadable or empty file reads as no bytes.
std::vector<std::byte> read_patch_file(const std::filesystem::path& path);

// Invariant: commit() stages every file before it replaces any target, and a failed commit puts back what it changed.
class FileTransaction {
 public:
  void write(std::filesystem::path path, std::vector<std::byte> bytes);
  // Invariant: a record describes both versions of what follows it, so a partial rollback keeps the new one.
  void write_record(std::filesystem::path path, std::vector<std::byte> bytes);
  void remove(std::filesystem::path path);
  void expect_before(const std::filesystem::path& path, std::vector<std::byte> bytes);
  std::optional<std::string> commit();

 private:
  struct Entry {
    std::filesystem::path path;
    std::vector<std::byte> bytes;
    bool removal{false};
    bool existed{false};
    bool applied{false};
    bool record{false};
    std::vector<std::byte> before;
    std::optional<std::vector<std::byte>> expected_before;
  };
  std::optional<std::string> snapshot_targets();
  std::optional<std::string> create_parent_folders();
  std::string rollback();
  void remove_created_folders();

  std::vector<Entry> entries_;
  std::vector<std::filesystem::path> created_folders_;
};

// Constraint: locks are taken in key order and held across threads and processes until the handle is released on the same thread.
std::shared_ptr<void> lock_patch_paths(std::vector<std::filesystem::path> paths);

std::optional<CdxFile> read_patch_cdx(const std::filesystem::path& path);

struct CdxRowLookup {
  std::vector<CdxRow> rows;
  std::string source;
  std::string searched;
};

// Invariant: the first plugin in order whose <stem>.cdx has a row for the cell supplies every row; opaque words are copied, never synthesised.
CdxRowLookup find_cdx_rows_in_indexes(const std::filesystem::path& data_dir, std::span<const Plugin* const> order,
                                      const Plugin& patch, const FormKey& row_key, std::uint32_t grid);

enum class TomeOrigin { generated, copied };

class GeneratedTomeLedger {
 public:
  explicit GeneratedTomeLedger(std::filesystem::path ledger_path);

  const std::optional<std::string>& problem() const { return problem_; }
  // Invariant: a ledger belongs to one plugin, and each tome it records to one cell.
  void claim(std::string_view plugin, std::string_view cell);
  std::optional<std::string> other_cell(const std::filesystem::path& tome) const;
  std::optional<TomeOrigin> origin_of(const std::filesystem::path& tome, std::span<const std::byte> bytes) const;
  // Constraint: replaced is the generated tome being overwritten; it stays recognised if the publish is interrupted.
  void record(const std::filesystem::path& tome, std::span<const std::byte> bytes, TomeOrigin origin,
              std::span<const std::byte> replaced = {});
  // Constraint: the master table is the one the CDX with exactly these bytes was encoded against.
  std::optional<std::vector<std::string>> cdx_masters(std::span<const std::byte> cdx) const;
  void record_cdx(std::span<const std::byte> cdx, const std::vector<std::string>& masters,
                  std::span<const std::byte> replaced, const std::vector<std::string>& replaced_masters);
  const std::filesystem::path& path() const { return path_; }
  const std::vector<std::byte>& read_bytes() const { return read_; }
  std::vector<std::byte> pending_bytes() const;

 private:
  std::filesystem::path path_;
  std::vector<std::byte> read_;
  nlohmann::json document_ = {{"tomes", nlohmann::json::object()}};
  std::string cell_;
  std::optional<std::string> problem_;
  bool dirty_{false};
};

// Invariant: a validated tome this tool did not generate is never replaced or removed.
std::optional<std::string> stage_generated_tomes(FileTransaction& files, GeneratedTomeLedger& ledger,
                                                 const std::filesystem::path& tome_path,
                                                 const std::optional<std::filesystem::path>& data_target,
                                                 const std::vector<std::byte>& bytes, TomeOrigin origin);

}  // namespace fo4::previs
