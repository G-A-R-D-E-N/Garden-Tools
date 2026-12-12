#pragma once

#include <cstdint>
#include <span>
#include <string_view>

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
