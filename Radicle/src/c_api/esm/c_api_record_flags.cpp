#include "../core/c_api_internal.hpp"
#include "fo4/c_api_cell.h"
#include "fo4/schema/flag_rows.hpp"

#include <cstddef>
#include <string_view>
#include <type_traits>

namespace {

using namespace radicle_c_detail;

static_assert(sizeof(radicle_placed_ref_flag_row) == sizeof(fo4::schema::FlagRow));
static_assert(std::is_same_v<decltype(radicle_placed_ref_flag_row::bit), decltype(fo4::schema::FlagRow::bit)>);
static_assert(std::is_same_v<decltype(radicle_placed_ref_flag_row::name), decltype(fo4::schema::FlagRow::name)>);
static_assert(std::is_standard_layout_v<radicle_placed_ref_flag_row> && std::is_standard_layout_v<fo4::schema::FlagRow>);

// Constraint: names are xEdit Core/wbDefinitionsFO4.pas @93cc0bc5 wbXESP lines 4330-4336; the bits must be read as positions in a U8, not record-header bits.
constexpr radicle_placed_ref_flag_row k_enable_parent[] = {
    {0, "Set Enable State to Opposite of Parent"},
    {1, "Pop In"},
};

template <std::size_t N>
void give(const radicle_placed_ref_flag_row (&rows)[N], const radicle_placed_ref_flag_row** out_rows, std::size_t* out_count) {
  *out_rows = rows;
  *out_count = N;
}

void give_rows(std::span<const fo4::schema::FlagRow> rows, const radicle_placed_ref_flag_row** out_rows, std::size_t* out_count) {
  *out_rows = reinterpret_cast<const radicle_placed_ref_flag_row*>(rows.data());
  *out_count = rows.size();
}

}  // namespace

extern "C" radicle_status radicle_record_flag_table(const char* signature,
                                                    const radicle_placed_ref_flag_row** out_rows,
                                                    std::size_t* out_count) {
  if (signature == nullptr || out_rows == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "signature, out_rows and out_count are required");
  }
  give_rows(fo4::schema::record_header_flag_rows(signature), out_rows, out_count);
  return RADICLE_STATUS_OK;
}

extern "C" radicle_status radicle_enable_parent_flag_table(const radicle_placed_ref_flag_row** out_rows,
                                                           std::size_t* out_count) {
  if (out_rows == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_rows and out_count are required");
  }
  give(k_enable_parent, out_rows, out_count);
  return RADICLE_STATUS_OK;
}
