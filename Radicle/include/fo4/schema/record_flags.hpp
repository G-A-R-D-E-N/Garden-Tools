#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "fo4/plugin_core/container.hpp"

namespace fo4::schema {

// Invariant: rows are static, ascending by bit, NUL-terminated ASCII names, and valid for the life of the process; the layout must match radicle_placed_ref_flag_row.
struct FlagRow {
  std::uint32_t bit;
  const char* name;
};

// Constraint: rows are the named record-header bits of a base record from the xEdit pin; every record that names header flags in the xEdit pin has its own table and every other signature returns only Deleted (5) and Ignored (12).
std::span<const FlagRow> record_header_flag_rows(std::string_view signature);

// Constraint: rows are the record-header bits a placed reference carries; the base signature only selects the table for REFR, and an unknown base selects the default table.
std::span<const FlagRow> placed_ref_flag_rows(std::string_view placed_signature, std::string_view base_signature);

}  // namespace fo4::schema

namespace fo4::schema {

// Constraint: a record flag row names one bit of the record header, so the mask is what a
// caller tests; the header keeps the storage and the writer keeps its own bit rules.
struct RecordFlagDescriptor {
  Signature signature{};
  std::string_view path{};
  std::string_view label{};
  std::uint32_t mask{0};
};

std::span<const RecordFlagDescriptor> record_flags(Signature signature);

const RecordFlagDescriptor* record_flag_descriptor(std::string_view path);

bool record_flag_set(const Record& record, const RecordFlagDescriptor& descriptor);

// Absent when the path names no row or the row belongs to another signature.
std::optional<bool> record_flag_value(const Record& record, std::string_view path);

}  // namespace fo4::schema
