#include "fo4/c_api_localization.h"

#include "../core/c_api_env_internal.hpp"
#include "fo4/localization/strings.hpp"
#include "fo4/text/encoding.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <optional>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using StringTableKind = fo4::localization::StringTableKind;

std::optional<StringTableKind> to_string_table_kind(const radicle_string_source& source) noexcept {
  switch (radicle_c_detail::enum_bits(source)) {
  case RADICLE_STRING_SOURCE_NORMAL:
    return StringTableKind::strings;
  case RADICLE_STRING_SOURCE_DL:
    return StringTableKind::dlstrings;
  case RADICLE_STRING_SOURCE_IL:
    return StringTableKind::ilstrings;
  }
  return std::nullopt;
}

const char* string_table_kind_name(StringTableKind kind) noexcept {
  switch (kind) {
    case StringTableKind::strings:
      return "STRINGS";
    case StringTableKind::dlstrings:
      return "DLSTRINGS";
    case StringTableKind::ilstrings:
      return "ILSTRINGS";
  }
  return "STRINGS";
}

constexpr size_t kMaxFilteredScanEntries = 250000;
constexpr size_t kMaxFilteredScanBytes = 64u * 1024u * 1024u;

std::string decode_entry_text(std::span<const std::byte> raw) {
  if (raw.empty()) return {};
  const std::string_view raw_bytes(reinterpret_cast<const char*>(raw.data()), raw.size());
  return fo4::text::bytes_to_utf8(raw_bytes);
}

void append_unfiltered_entries(const fo4::localization::LocalizedStringTableView& table,
                               size_t offset,
                               size_t limit,
                               nlohmann::json& entries,
                               size_t& total,
                               bool& truncated) {
  total = table.entries.size();
  if (offset >= total) return;
  const size_t end = limit == 0 ? total : offset + std::min(limit, total - offset);
  size_t scanned_bytes = 0;
  for (size_t i = offset; i < end; ++i) {
    if (entries.size() >= kMaxFilteredScanEntries) {
      truncated = true;
      break;
    }
    const auto& entry = table.entries[i];
    if (entry.text.size() > kMaxFilteredScanBytes - scanned_bytes) {
      truncated = true;
      break;
    }
    scanned_bytes += entry.text.size();
    entries.push_back({{"id", entry.id}, {"text", decode_entry_text(entry.text)}});
  }
}

void append_filtered_entries(const fo4::localization::LocalizedStringTableView& table,
                             const std::string& folded_filter,
                             size_t offset,
                             size_t limit,
                             nlohmann::json& entries,
                             size_t& total,
                             bool& truncated) {
  size_t scanned_bytes = 0;
  for (size_t i = 0; i < table.entries.size(); ++i) {
    if (i >= kMaxFilteredScanEntries) {
      truncated = true;
      break;
    }
    const auto& entry = table.entries[i];
    if (entry.text.size() > kMaxFilteredScanBytes - scanned_bytes) {
      truncated = true;
      break;
    }
    scanned_bytes += entry.text.size();
    std::string text = decode_entry_text(entry.text);
    if (fo4::text::fold(text).find(folded_filter) == std::string::npos) {
      continue;
    }
    if (total >= offset && (limit == 0 || entries.size() < limit)) {
      entries.push_back({{"id", entry.id}, {"text", std::move(text)}});
    }
    ++total;
  }
}

radicle_status format_string_table_entries_json(const fo4::localization::LocalizedStringTableView& table,
                                                const char* filter,
                                                size_t offset,
                                                size_t limit,
                                                char** out_json) {
  const std::string folded_filter = (filter != nullptr && filter[0] != '\0') ? fo4::text::fold(filter) : std::string{};
  size_t total = 0;
  bool truncated = false;
  nlohmann::json entries = nlohmann::json::array();
  if (folded_filter.empty()) {
    append_unfiltered_entries(table, offset, limit, entries, total, truncated);
  } else {
    append_filtered_entries(table, folded_filter, offset, limit, entries, total, truncated);
  }
  nlohmann::json payload = {
      {"kind", string_table_kind_name(table.kind)},
      {"total", total},
      {"offset", offset},
      {"returned", entries.size()},
      {"entries", std::move(entries)},
  };
  if (truncated) {
    payload["truncated"] = true;
  }
  return copy_out_string(payload.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace), out_json);
}

}  // namespace

extern "C" {

radicle_status radicle_string_table_bytes_ids(const uint8_t* bytes,
                                              size_t size,
                                              radicle_string_source source,
                                              uint32_t* out_ids,
                                              size_t capacity,
                                              size_t* out_count) {
  clear_error();
  const auto kind = to_string_table_kind(source);
  if (!kind || out_count == nullptr || (bytes == nullptr && size != 0) || (out_ids == nullptr && capacity != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "valid source, out_count, and the buffers for their sizes are required");
  }
  *out_count = 0;
  return guarded("unknown exception while reading string table IDs", [&] {
    const std::span<const std::byte> span(reinterpret_cast<const std::byte*>(bytes), size);
    try {
      const auto ids = fo4::localization::read_string_table_ids(span, *kind);
      *out_count = ids.size();
      if (ids.size() > capacity) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "capacity is below the ID count");
      std::copy(ids.begin(), ids.end(), out_ids);
      return RADICLE_STATUS_OK;
    } catch (const fo4::localization::StringTableError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

radicle_status radicle_string_table_bytes_copy_ids(const uint8_t* bytes,
                                                   size_t size,
                                                   radicle_string_source source,
                                                   const uint32_t* old_ids,
                                                   const uint32_t* new_ids,
                                                   size_t count,
                                                   radicle_string_copy_status* out_status,
                                                   uint32_t* out_conflict_id,
                                                   uint8_t** out_bytes,
                                                   size_t* out_size) {
  clear_error();
  if (out_bytes) *out_bytes = nullptr;
  if (out_size) *out_size = 0;
  const auto kind = to_string_table_kind(source);
  if (!kind || out_status == nullptr || out_conflict_id == nullptr || out_bytes == nullptr || out_size == nullptr ||
      (bytes == nullptr && size != 0) || ((old_ids == nullptr || new_ids == nullptr) && count != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "valid source, every output, and the buffers for their sizes are required");
  }
  *out_status = RADICLE_STRING_COPY_UNCHANGED;
  *out_conflict_id = 0;
  return guarded("unknown exception while copying string table IDs", [&] {
    const std::span<const std::byte> span(reinterpret_cast<const std::byte*>(bytes), size);
    try {
      auto table = fo4::localization::read_string_table(span, *kind);
      std::vector<fo4::localization::StringIdCopy> copies;
      copies.reserve(count);
      for (size_t i = 0; i < count; ++i) copies.push_back({old_ids[i], new_ids[i]});
      const auto result = fo4::localization::copy_string_ids(table, copies);
      *out_conflict_id = result.conflict_id;
      switch (result.status) {
        case fo4::localization::StringCopyStatus::unchanged:
          return RADICLE_STATUS_OK;
        case fo4::localization::StringCopyStatus::unrelated_text:
          *out_status = RADICLE_STRING_COPY_UNRELATED_TEXT;
          return RADICLE_STATUS_OK;
        case fo4::localization::StringCopyStatus::different_text:
          *out_status = RADICLE_STRING_COPY_DIFFERENT_TEXT;
          return RADICLE_STATUS_OK;
        case fo4::localization::StringCopyStatus::changed:
          break;
      }
      const auto written = fo4::localization::write_string_table(table);
      const auto status = copy_out_bytes(std::span<const std::byte>(written), out_bytes, out_size,
                                         CopyMessages{"out_bytes and out_size are required",
                                                      "failed to allocate the string table"});
      if (status == RADICLE_STATUS_OK) *out_status = RADICLE_STRING_COPY_CHANGED;
      return status;
    } catch (const fo4::localization::StringTableError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

radicle_status radicle_string_table_entries_json(const char* path,
                                                 radicle_string_source source,
                                                 const char* filter,
                                                 size_t offset,
                                                 size_t limit,
                                                 char** out_json) {
  clear_error();
  const auto kind = to_string_table_kind(source);
  if (path == nullptr || path[0] == '\0' || !kind || out_json == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path, a valid source and out_json are required");
  }
  *out_json = nullptr;
  return guarded("unknown exception while enumerating a string table file", [&] {
    std::error_code ec;
    const auto table_path = utf8_path(path);
    if (!std::filesystem::is_regular_file(table_path, ec) || ec) {
      return fail(RADICLE_STATUS_IO_ERROR, "localized string table file does not exist or is not a regular file");
    }
    std::vector<std::byte> bytes;
    try {
      bytes = fo4::localization::read_string_table_file_bytes(table_path);
    } catch (const fo4::localization::StringTableError& error) {
      return fail_exception(RADICLE_STATUS_IO_ERROR, error);
    }
    try {
      const auto table = fo4::localization::view_string_table(bytes, *kind);
      return format_string_table_entries_json(table, filter, offset, limit, out_json);
    } catch (const fo4::localization::StringTableError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

radicle_status radicle_string_table_bytes_entries_json(const uint8_t* bytes,
                                                       size_t size,
                                                       radicle_string_source source,
                                                       const char* filter,
                                                       size_t offset,
                                                       size_t limit,
                                                       char** out_json) {
  clear_error();
  const auto kind = to_string_table_kind(source);
  if (!kind || out_json == nullptr || (bytes == nullptr && size != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "valid source, out_json, and bytes when size > 0 are required");
  }
  *out_json = nullptr;
  return guarded("unknown exception while enumerating string table bytes", [&] {
    const std::span<const std::byte> span(reinterpret_cast<const std::byte*>(bytes), size);
    try {
      const auto table = fo4::localization::view_string_table(span, *kind);
      return format_string_table_entries_json(table, filter, offset, limit, out_json);
    } catch (const fo4::localization::StringTableError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

}  // extern "C"
