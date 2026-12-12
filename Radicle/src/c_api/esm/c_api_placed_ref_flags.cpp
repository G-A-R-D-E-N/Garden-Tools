#include "../core/c_api_internal.hpp"
#include "fo4/c_api_cell.h"
#include "fo4/schema/flag_rows.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>

namespace {

using namespace radicle_c_detail;

static_assert(sizeof(radicle_placed_ref_flag_row) == sizeof(fo4::schema::FlagRow));
static_assert(std::is_same_v<decltype(radicle_placed_ref_flag_row::bit), decltype(fo4::schema::FlagRow::bit)>);
static_assert(std::is_same_v<decltype(radicle_placed_ref_flag_row::name), decltype(fo4::schema::FlagRow::name)>);
static_assert(std::is_standard_layout_v<radicle_placed_ref_flag_row> && std::is_standard_layout_v<fo4::schema::FlagRow>);

}  // namespace

extern "C" radicle_status radicle_placed_ref_flag_table(const char* placed_signature,
                                                        const char* base_signature,
                                                        const radicle_placed_ref_flag_row** out_rows,
                                                        std::size_t* out_count) {
  if (placed_signature == nullptr || out_rows == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "placed_signature, out_rows and out_count are required");
  }
  const auto rows = fo4::schema::placed_ref_flag_rows(placed_signature, base_signature == nullptr ? std::string_view{} : base_signature);
  *out_rows = reinterpret_cast<const radicle_placed_ref_flag_row*>(rows.data());
  *out_count = rows.size();
  return RADICLE_STATUS_OK;
}
