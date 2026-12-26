#include "fo4/localization/strings.hpp"

#include "fo4/io/atomic_write.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/text/encoding.hpp"
#include "string_table_rollback.hpp"

#include <algorithm>
#include <exception>
#include <fstream>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace fo4::localization {
namespace {

struct TableRow {
  std::uint32_t id{0};
  std::uint32_t offset{0};
  std::size_t text_offset{0};
  std::size_t text_len{0};
};

bool length_prefixed(StringTableKind kind) noexcept {
  return kind == StringTableKind::dlstrings || kind == StringTableKind::ilstrings;
}

std::uint32_t read_u32(std::span<const std::byte> bytes, std::size_t offset) {
  if (offset > bytes.size() || bytes.size() - offset < 4) {
    throw StringTableError("truncated localized string u32");
  }
  return static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset])) |
         (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + 1])) << 8) |
         (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + 2])) << 16) |
         (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + 3])) << 24);
}

void append_u32(std::vector<std::byte>& out, std::uint32_t value) {
  out.push_back(std::byte{static_cast<std::uint8_t>(value)});
  out.push_back(std::byte{static_cast<std::uint8_t>(value >> 8)});
  out.push_back(std::byte{static_cast<std::uint8_t>(value >> 16)});
  out.push_back(std::byte{static_cast<std::uint8_t>(value >> 24)});
}

std::vector<std::byte> read_file_bytes(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary | std::ios::ate);
  if (!stream) throw StringTableError("could not open localized string file");

  const auto end = stream.tellg();
  if (end == std::streampos(-1)) {
    throw StringTableError("could not determine localized string file size");
  }
  const auto signed_size = static_cast<std::streamoff>(end);
  if (signed_size < 0) throw StringTableError("localized string file size is negative");
  const auto size = static_cast<std::uintmax_t>(signed_size);
  if (size > static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()) ||
      size > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
    throw StringTableError("localized string file is too large for this process");
  }

  std::vector<std::byte> bytes(static_cast<std::size_t>(size));
  stream.seekg(0, std::ios::beg);
  if (!bytes.empty()) {
    stream.read(reinterpret_cast<char*>(bytes.data()),
                static_cast<std::streamsize>(bytes.size()));
    if (!stream) throw StringTableError("could not read localized string file");
  }
  return bytes;
}

void validate_text_bytes(std::span<const std::byte> text) {
  if (std::find(text.begin(), text.end(), std::byte{0}) != text.end()) {
    throw StringTableError("localized string text contains an embedded NUL");
  }
}

std::vector<std::byte> encode_text(std::string_view text) {
  std::vector<std::byte> encoded;
  encoded.reserve(text.size());
  for (const char ch : text) {
    encoded.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  }
  validate_text_bytes(encoded);
  return encoded;
}

struct RecordSlice {
  std::size_t start{0};
  std::size_t text_offset{0};
  std::size_t text_length{0};
};

std::vector<RecordSlice> record_slices(std::span<const std::byte> data,
                                       StringTableKind kind, std::size_t max_records) {
  std::vector<RecordSlice> records;
  std::size_t position = 0;
  while (position < data.size()) {
    if (records.size() == max_records) throw StringTableError("localized string record limit exceeded");
    if (!length_prefixed(kind)) {
      const auto nul = std::find(data.begin() + static_cast<std::ptrdiff_t>(position),
                                 data.end(), std::byte{0});
      if (nul == data.end()) {
        throw StringTableError("unterminated .STRINGS text record");
      }
      const auto length = static_cast<std::size_t>(std::distance(data.begin(), nul)) - position;
      records.push_back({position, position, length});
      position += length + 1;
      continue;
    }

    const auto length = read_u32(data, position);
    if (length == 0) {
      throw StringTableError("DL/IL string record length must include a trailing NUL");
    }
    const auto payload = position + 4;
    if (payload > data.size() || length > data.size() - payload) {
      throw StringTableError("DL/IL string record exceeds the data block");
    }
    const auto end = payload + static_cast<std::size_t>(length);
    if (data[end - 1] != std::byte{0}) {
      throw StringTableError("DL/IL string record is missing its trailing NUL");
    }
    validate_text_bytes(data.subspan(payload, static_cast<std::size_t>(length) - 1));
    records.push_back({position, payload, static_cast<std::size_t>(length) - 1});
    position = end;
  }

  if (position != data.size()) {
    throw StringTableError("localized string data block does not end on a record boundary");
  }
  return records;
}

const RecordSlice& find_record(const std::vector<RecordSlice>& records, std::size_t offset) {
  const auto it = std::lower_bound(records.begin(), records.end(), offset,
                                   [](const RecordSlice& record, std::size_t value) {
                                     return record.start < value;
                                   });
  if (it == records.end() || it->start != offset) {
    throw StringTableError("localized string table offset does not point to a record boundary");
  }
  return *it;
}

struct ParsedStringTable {
  std::span<const std::byte> data;
  std::vector<TableRow> rows;
  std::vector<RecordSlice> records;
};

ParsedStringTable parse_string_table(std::span<const std::byte> bytes,
                                     StringTableKind kind,
                                     std::size_t max_rows,
                                     std::size_t max_records) {
  if (bytes.size() < 8) throw StringTableError("localized string file is smaller than its header");

  const auto count = read_u32(bytes, 0);
  if (count > max_rows) throw StringTableError("localized string row limit exceeded");
  const auto data_size = read_u32(bytes, 4);
  // Widen before comparing so the check is meaningful (and warning-clean)
  // on 64-bit hosts where the constant exceeds the u32 operand's range.
  if (static_cast<std::size_t>(count) > (std::numeric_limits<std::size_t>::max() - 8) / 8) {
    throw StringTableError("localized string table row count overflows address space");
  }
  const auto table_size = static_cast<std::size_t>(count) * 8;
  const auto data_offset = 8 + table_size;
  if (data_offset > bytes.size()) throw StringTableError("localized string offset table is truncated");
  if (static_cast<std::size_t>(data_size) != bytes.size() - data_offset) {
    throw StringTableError("localized string dataSize does not match file size");
  }

  ParsedStringTable parsed{bytes.subspan(data_offset, data_size), {}, {}};
  if (count == 0) {
    if (data_size != 0) throw StringTableError("empty localized string table has non-empty data");
    return parsed;
  }
  parsed.records = record_slices(parsed.data, kind, max_records);
  parsed.rows.reserve(count);
  std::uint32_t previous_id = 0;
  bool have_previous = false;
  for (std::size_t i = 0; i < count; ++i) {
    const auto row_offset = 8 + i * 8;
    const auto id = read_u32(bytes, row_offset);
    const auto offset = read_u32(bytes, row_offset + 4);
    if (have_previous && id <= previous_id) {
      throw StringTableError("localized string IDs must be strictly ascending");
    }
    if (data_size == 0 || offset >= data_size) {
      throw StringTableError("localized string table offset is outside the data block");
    }
    const auto& slice = find_record(parsed.records, offset);
    parsed.rows.push_back({id, offset, slice.text_offset, slice.text_length});
    previous_id = id;
    have_previous = true;
  }
  return parsed;
}

}  // namespace

LocalizedStringTable read_string_table_bounded(std::span<const std::byte> bytes,
                                               StringTableKind kind, StringTableLimits limits) {
  const auto parsed = parse_string_table(bytes, kind, limits.max_rows, limits.max_records);
  LocalizedStringTable table;
  table.kind = kind;
  table.entries.reserve(parsed.rows.size());
  for (const auto& row : parsed.rows) {
    const auto text = parsed.data.subspan(row.text_offset, row.text_len);
    if (text.size() > limits.max_text_bytes) throw StringTableError("localized string text limit exceeded");
    limits.max_text_bytes -= text.size();
    table.entries.push_back({row.id, {text.begin(), text.end()}});
  }
  return table;
}

LocalizedStringTable read_string_table(std::span<const std::byte> bytes, StringTableKind kind) {
  constexpr auto unlimited = std::numeric_limits<std::size_t>::max();
  return read_string_table_bounded(bytes, kind, {unlimited, unlimited, unlimited});
}

std::vector<std::byte> read_string_table_file_bytes(const std::filesystem::path& path) {
  return read_file_bytes(path);
}

LocalizedStringTable read_string_table_file(const std::filesystem::path& path,
                                            StringTableKind kind) {
  const auto bytes = read_string_table_file_bytes(path);
  return read_string_table(bytes, kind);
}

LocalizedStringTableView view_string_table(std::span<const std::byte> bytes,
                                           StringTableKind kind) {
  constexpr auto unlimited = std::numeric_limits<std::size_t>::max();
  const auto parsed = parse_string_table(bytes, kind, unlimited, unlimited);
  LocalizedStringTableView table;
  table.kind = kind;
  table.entries.reserve(parsed.rows.size());
  for (const auto& row : parsed.rows) {
    table.entries.push_back({row.id, parsed.data.subspan(row.text_offset, row.text_len)});
  }
  return table;
}

std::vector<std::byte> write_string_table(const LocalizedStringTable& table) {
  if (table.entries.size() > std::numeric_limits<std::uint32_t>::max()) {
    throw StringTableError("localized string table has too many entries");
  }

  std::vector<TableRow> rows;
  rows.reserve(table.entries.size());
  std::vector<std::byte> data;
  // Keyed by std::string rather than std::vector<std::byte>: GCC 14's
  // -Wstringop-overread mis-reports the memcmp bound inside libstdc++'s
  // vector<byte> three-way comparison at -O3 (false positive that breaks
  // -Werror builds). The bytes are opaque payload, so string is equivalent.
  std::map<std::string, std::uint32_t> deduplicated;
  std::set<std::uint32_t> ids;

  for (const auto& entry : table.entries) {
    validate_text_bytes(entry.text);
    if (!ids.insert(entry.id).second) {
      throw StringTableError("localized string table contains a duplicate string ID");
    }

    const auto text_key = [](const std::vector<std::byte>& bytes) {
      if (bytes.empty()) return std::string{};
      const auto* data = reinterpret_cast<const char*>(bytes.data());
      return std::string(data, bytes.size());
    };

    auto found = deduplicated.find(text_key(entry.text));
    std::uint32_t offset = 0;
    if (found != deduplicated.end()) {
      offset = found->second;
    } else {
      if (data.size() > std::numeric_limits<std::uint32_t>::max()) {
        throw StringTableError("localized string data block exceeds u32 offsets");
      }
      offset = static_cast<std::uint32_t>(data.size());
      if (length_prefixed(table.kind)) {
        if (entry.text.size() >= std::numeric_limits<std::uint32_t>::max()) {
          throw StringTableError("localized string text is too large");
        }
        append_u32(data, static_cast<std::uint32_t>(entry.text.size() + 1));
      }
      data.insert(data.end(), entry.text.begin(), entry.text.end());
      data.push_back(std::byte{0});
      deduplicated.emplace(text_key(entry.text), offset);
    }
    rows.push_back({entry.id, offset, 0, 0});
  }

  if (data.size() > std::numeric_limits<std::uint32_t>::max()) {
    throw StringTableError("localized string data block exceeds u32 dataSize");
  }
  std::sort(rows.begin(), rows.end(), [](const auto& lhs, const auto& rhs) {
    return lhs.id < rhs.id;
  });

  std::vector<std::byte> out;
  const auto table_bytes = rows.size() * 8;
  out.reserve(8 + table_bytes + data.size());
  append_u32(out, static_cast<std::uint32_t>(rows.size()));
  append_u32(out, static_cast<std::uint32_t>(data.size()));
  for (const auto& row : rows) {
    append_u32(out, row.id);
    append_u32(out, row.offset);
  }
  out.insert(out.end(), data.begin(), data.end());
  return out;
}

void write_string_table_file(const LocalizedStringTable& table,
                             const std::filesystem::path& path) {
  const auto bytes = write_string_table(table);
  io::write_file_atomic(path, bytes);
}

std::string detail::rollback_string_tables(std::span<const StringTableRollback> steps) {
  std::string failures;
  for (auto it = steps.rbegin(); it != steps.rend(); ++it) {
    std::error_code ec;
    if (it->placed) {
      std::filesystem::remove(it->destination, ec);
      if (ec) failures += " remove " + io::utf8(it->destination) + ": " + ec.message() + ";";
    }
    if (!it->backup.empty()) {
      ec.clear();
      std::filesystem::rename(it->backup, it->destination, ec);
      if (ec) failures += " restore " + io::utf8(it->backup) + " to " + io::utf8(it->destination) + ": " + ec.message() + ";";
    }
  }
  return failures;
}

void write_string_table_files(std::span<const StringTableWrite> writes) {
  std::vector<io::StagedFile> staged;
  staged.reserve(writes.size());
  for (const auto& write : writes) {
    const auto bytes = write_string_table(*write.table);
    auto file = io::StagedFile::create(write.path);
    file.write(bytes);
    file.finish();
    file.verify(bytes.size());
    staged.push_back(std::move(file));
  }

  std::vector<detail::StringTableRollback> steps;
  steps.reserve(writes.size());
  try {
    for (std::size_t i = 0; i < writes.size(); ++i) {
      detail::StringTableRollback step{writes[i].path, {}, false};
      std::error_code ec;
      const auto existing = std::filesystem::symlink_status(step.destination, ec);
      if (std::filesystem::exists(existing)) {
        if (std::filesystem::is_directory(existing)) {
          throw std::filesystem::filesystem_error("string table destination is a directory",
                                                  step.destination,
                                                  std::make_error_code(std::errc::is_a_directory));
        }
        std::filesystem::permissions(staged[i].path(), existing.permissions(), ec);
        step.backup = staged[i].path();
        step.backup += ".bak";
        std::filesystem::rename(step.destination, step.backup);
      }
      steps.push_back(std::move(step));
      std::move(staged[i]).commit();
      steps.back().placed = true;
    }
  } catch (...) {
    const auto original = std::current_exception();
    const auto failures = detail::rollback_string_tables(steps);
    if (!failures.empty()) {
      try {
        std::rethrow_exception(original);
      } catch (const std::exception& error) {
        throw std::runtime_error(std::string("string table write failed: ") + error.what() +
                                 "; rollback failed:" + failures);
      } catch (...) {
        throw std::runtime_error("string table write failed; rollback failed:" + failures);
      }
    }
    std::rethrow_exception(original);
  }
  for (const auto& step : steps) {
    std::error_code ec;
    if (!step.backup.empty()) std::filesystem::remove(step.backup, ec);
  }
}

const LocalizedStringEntry* find_string(const LocalizedStringTable& table,
                                        std::uint32_t id) noexcept {
  const auto it = std::find_if(table.entries.begin(), table.entries.end(),
                               [id](const auto& entry) { return entry.id == id; });
  return it == table.entries.end() ? nullptr : &*it;
}

StringCopyResult copy_string_ids(LocalizedStringTable& table, std::span<const StringIdCopy> copies) {
  std::map<std::uint32_t, std::size_t> rows;
  for (std::size_t i = 0; i < table.entries.size(); ++i) rows.emplace(table.entries[i].id, i);

  // Every source is resolved before the first copy, so one copy never feeds another.
  std::vector<std::pair<std::uint32_t, std::optional<std::size_t>>> resolved;
  for (const auto& copy : copies) {
    if (copy.new_id == 0 || copy.old_id == copy.new_id) continue;
    const auto source = copy.old_id == 0 ? rows.end() : rows.find(copy.old_id);
    resolved.emplace_back(copy.new_id,
                          source == rows.end() ? std::nullopt : std::optional<std::size_t>{source->second});
  }

  StringCopyResult result;
  for (const auto& [new_id, source] : resolved) {
    const auto existing = rows.find(new_id);
    if (existing == rows.end()) {
      if (!source) continue;
      auto text = table.entries[*source].text;
      rows.emplace(new_id, table.entries.size());
      table.entries.push_back({new_id, std::move(text)});
      result.status = StringCopyStatus::changed;
    } else if (!source) {
      return {StringCopyStatus::unrelated_text, new_id};
    } else if (table.entries[existing->second].text != table.entries[*source].text) {
      return {StringCopyStatus::different_text, new_id};
    }
  }
  return result;
}

std::vector<std::uint32_t> read_string_table_ids(std::span<const std::byte> bytes, StringTableKind kind) {
  const std::size_t count = read_u32(bytes, 0);
  const std::size_t data_size = read_u32(bytes, 4);
  if (count > (bytes.size() - 8) / 8 || data_size > bytes.size() - 8 - count * 8) {
    throw StringTableError("localized string table is truncated");
  }
  const auto data = bytes.subspan(8 + count * 8, data_size);
  std::size_t terminated_end = data.size();
  while (terminated_end > 0 && data[terminated_end - 1] != std::byte{0}) --terminated_end;

  std::vector<std::uint32_t> ids;
  ids.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    const std::size_t offset = read_u32(bytes, 12 + i * 8);
    if (offset >= data.size()) throw StringTableError("localized string table offset is outside the data block");
    if (length_prefixed(kind)) {
      const std::size_t length = read_u32(data, offset);
      if (length > data.size() - offset - 4) throw StringTableError("DL/IL string record exceeds the data block");
    } else if (offset >= terminated_end) {
      throw StringTableError("unterminated .STRINGS text record");
    }
    ids.push_back(read_u32(bytes, 8 + i * 8));
  }
  return ids;
}

std::uint32_t next_string_id(const LocalizedStringTable& table, std::uint32_t above) noexcept {
  if (above == std::numeric_limits<std::uint32_t>::max()) return 0;
  std::uint32_t next = above + 1;
  for (const auto& entry : table.entries) {
    if (entry.id == std::numeric_limits<std::uint32_t>::max()) return 0;
    if (entry.id >= next) next = entry.id + 1;
  }
  return next;
}

std::uint32_t add_string(LocalizedStringTable& table, std::string_view text, std::uint32_t above) {
  if (text.empty()) return 0;
  auto encoded = encode_text(text);
  const auto id = next_string_id(table, above);
  if (id == 0) throw StringTableError("localized string table has no free ID");
  table.entries.push_back({id, std::move(encoded)});
  return id;
}

void insert_string(LocalizedStringTable& table, std::uint32_t id, std::string_view text) {
  auto encoded = encode_text(text);
  std::sort(table.entries.begin(), table.entries.end(),
            [](const LocalizedStringEntry& lhs, const LocalizedStringEntry& rhs) {
              return lhs.id < rhs.id;
            });
  const auto it = std::lower_bound(table.entries.begin(), table.entries.end(), id,
                                   [](const LocalizedStringEntry& entry, std::uint32_t value) {
                                     return entry.id < value;
                                   });
  if (it != table.entries.end() && it->id == id) {
    throw StringTableError("localized string table already has this string ID");
  }
  table.entries.insert(it, LocalizedStringEntry{id, std::move(encoded)});
}

bool set_string(LocalizedStringTable& table, std::uint32_t id, std::string_view text) {
  auto encoded = encode_text(text);
  const auto it = std::find_if(table.entries.begin(), table.entries.end(),
                               [id](const auto& entry) { return entry.id == id; });
  if (it == table.entries.end()) return false;
  it->text = std::move(encoded);
  return true;
}

bool remove_string(LocalizedStringTable& table, std::uint32_t id) {
  const auto it = std::find_if(table.entries.begin(), table.entries.end(),
                               [id](const auto& entry) { return entry.id == id; });
  if (it == table.entries.end()) return false;
  table.entries.erase(it);
  return true;
}

std::optional<std::string> encode_string_text(std::string_view language, std::string_view utf8) {
  if (utf8.find('\0') != std::string_view::npos || !text::is_valid_utf8(utf8)) return std::nullopt;
  if (text::fold(language) != "en") return std::string(utf8);
  return text::utf8_to_record_text(utf8);
}

StringTableKind string_table_kind(Signature record, Signature subrecord) noexcept {

  if (record != sig_lscr && subrecord == sig_desc) return StringTableKind::dlstrings;
  if (record == sig_qust && subrecord == sig_cnam) return StringTableKind::dlstrings;
  if (record == sig_book && subrecord == sig_cnam) return StringTableKind::dlstrings;
  if (record == sig_info && subrecord != sig_rnam) return StringTableKind::ilstrings;
  return StringTableKind::strings;
}

std::string_view string_table_extension(StringTableKind kind) noexcept {
  switch (kind) {
    case StringTableKind::dlstrings:
      return ".DLSTRINGS";
    case StringTableKind::ilstrings:
      return ".ILSTRINGS";
    case StringTableKind::strings:
      return ".STRINGS";
  }
  return ".STRINGS";
}

std::filesystem::path string_table_path(std::string_view plugin_file_name,
                                        StringTableKind kind,
                                        std::string_view language) {
  if (language.empty() || !std::all_of(language.begin(), language.end(), [](char ch) {
        return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z');
      })) {
    throw std::invalid_argument("localization language must be ASCII letters only");
  }
  const auto stem = io::utf8(io::from_utf8(plugin_file_name).stem());
  std::string name = stem;
  name += '_';
  name += language;
  name += string_table_extension(kind);
  return std::filesystem::path("Strings") / io::from_utf8(name);
}

LocalizedStringTable& table_for(LocalizationTables& tables, StringTableKind kind) noexcept {
  switch (kind) {
    case StringTableKind::dlstrings:
      return tables.dlstrings;
    case StringTableKind::ilstrings:
      return tables.ilstrings;
    case StringTableKind::strings:
      return tables.strings;
  }
  return tables.strings;
}

const LocalizedStringTable& table_for(const LocalizationTables& tables,
                                      StringTableKind kind) noexcept {
  switch (kind) {
    case StringTableKind::dlstrings:
      return tables.dlstrings;
    case StringTableKind::ilstrings:
      return tables.ilstrings;
    case StringTableKind::strings:
      return tables.strings;
  }
  return tables.strings;
}

void write_localization_tables(const LocalizationTables& tables,
                               std::string_view plugin_file_name,
                               std::string_view language,
                               const std::filesystem::path& data_dir) {
  const auto directory = data_dir / "Strings";
  std::filesystem::create_directories(directory);
  std::vector<StringTableWrite> writes;
  for (const auto kind : {StringTableKind::strings, StringTableKind::dlstrings,
                          StringTableKind::ilstrings}) {
    writes.push_back({&table_for(tables, kind), data_dir / string_table_path(plugin_file_name, kind, language)});
  }
  write_string_table_files(writes);
}

}  // namespace fo4::localization
