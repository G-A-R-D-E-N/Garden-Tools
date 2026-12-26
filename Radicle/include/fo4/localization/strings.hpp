#pragma once

#include "fo4/core/signature.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fo4 {

// Constraint: must return UTF-8 text for a string ID of load_order[plugin_index], or nullopt.
using LocalizedNameResolver = std::function<std::optional<std::string>(std::size_t plugin_index, std::uint32_t string_id)>;

}  // namespace fo4

namespace fo4::localization {

enum class StringTableKind {
  strings,
  dlstrings,
  ilstrings,
};

struct LocalizedStringEntry {
  std::uint32_t id{0};
  std::vector<std::byte> text;
};

struct LocalizedStringTable {
  StringTableKind kind{StringTableKind::strings};
  std::vector<LocalizedStringEntry> entries;
};

struct LocalizedStringEntryView {
  std::uint32_t id{0};
  std::span<const std::byte> text;
};

struct LocalizedStringTableView {
  StringTableKind kind{StringTableKind::strings};
  std::vector<LocalizedStringEntryView> entries;
};

class StringTableError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

struct StringTableLimits {
  std::size_t max_rows;
  std::size_t max_records;
  std::size_t max_text_bytes;
};

LocalizedStringTable read_string_table_bounded(std::span<const std::byte> bytes,
                                               StringTableKind kind, StringTableLimits limits);
LocalizedStringTable read_string_table(std::span<const std::byte> bytes,
                                       StringTableKind kind);
LocalizedStringTable read_string_table_file(const std::filesystem::path& path,
                                            StringTableKind kind);
std::vector<std::byte> read_string_table_file_bytes(const std::filesystem::path& path);
// Returned text spans borrow from bytes and remain valid only while bytes stays alive.
LocalizedStringTableView view_string_table(std::span<const std::byte> bytes,
                                           StringTableKind kind);

std::vector<std::byte> write_string_table(const LocalizedStringTable& table);
void write_string_table_file(const LocalizedStringTable& table,
                             const std::filesystem::path& path);

struct StringTableWrite {
  const LocalizedStringTable* table;
  std::filesystem::path path;
};
void write_string_table_files(std::span<const StringTableWrite> writes);

const LocalizedStringEntry* find_string(const LocalizedStringTable& table,
                                        std::uint32_t id) noexcept;

std::uint32_t next_string_id(const LocalizedStringTable& table, std::uint32_t above = 0) noexcept;
std::uint32_t add_string(LocalizedStringTable& table, std::string_view text, std::uint32_t above = 0);
void insert_string(LocalizedStringTable& table, std::uint32_t id, std::string_view text);
bool set_string(LocalizedStringTable& table, std::uint32_t id, std::string_view text);
bool remove_string(LocalizedStringTable& table, std::uint32_t id);

struct StringIdCopy {
  std::uint32_t old_id;
  std::uint32_t new_id;
};
enum class StringCopyStatus {
  unchanged,
  changed,
  unrelated_text,
  different_text,
};
struct StringCopyResult {
  StringCopyStatus status{StringCopyStatus::unchanged};
  std::uint32_t conflict_id{0};
};
// Constraint: after a conflict the table is partly changed and must be discarded.
StringCopyResult copy_string_ids(LocalizedStringTable& table, std::span<const StringIdCopy> copies);
// Constraint: stays lenient (any row order, mid-record offsets) so removal checks see IDs the strict reader refuses.
std::vector<std::uint32_t> read_string_table_ids(std::span<const std::byte> bytes, StringTableKind kind);

std::optional<std::string> encode_string_text(std::string_view language, std::string_view utf8);

StringTableKind string_table_kind(Signature record, Signature subrecord) noexcept;
std::string_view string_table_extension(StringTableKind kind) noexcept;
std::filesystem::path string_table_path(std::string_view plugin_file_name,
                                        StringTableKind kind,
                                        std::string_view language);

struct LocalizationTables {
  LocalizedStringTable strings{StringTableKind::strings, {}};
  LocalizedStringTable dlstrings{StringTableKind::dlstrings, {}};
  LocalizedStringTable ilstrings{StringTableKind::ilstrings, {}};
};

LocalizedStringTable& table_for(LocalizationTables& tables, StringTableKind kind) noexcept;
const LocalizedStringTable& table_for(const LocalizationTables& tables,
                                      StringTableKind kind) noexcept;

void write_localization_tables(const LocalizationTables& tables,
                               std::string_view plugin_file_name,
                               std::string_view language,
                               const std::filesystem::path& data_dir);

}  // namespace fo4::localization
