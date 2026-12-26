#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace fo4::schema {

// Invariant: static NUL-terminated ASCII rows matching radicle_schema_flag_entry layout.
struct EditorFlagEntry {
  std::uint32_t bit;
  const char* label;
  const char* short_label;
  const char* help;
  std::int32_t locked;
};

// Invariant: static NUL-terminated ASCII rows matching radicle_schema_enum_entry layout.
struct EditorEnumEntry {
  std::uint32_t value;
  const char* label;
};

std::span<const EditorFlagEntry> editor_flag_table(std::string_view table_name);
std::span<const EditorEnumEntry> editor_enum_table(std::string_view table_name);
std::span<const char* const> editor_string_enum_table(std::string_view table_name);
std::string_view editor_schema_tables_json();

}  // namespace fo4::schema
