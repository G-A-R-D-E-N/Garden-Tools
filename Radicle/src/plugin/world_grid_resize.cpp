#include "field_writer_internal.hpp"

#include "fo4/schema/scalar.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::detail {
namespace {

// Constraint: the largest shipped WRLD grid is 148996 bytes, so this only stops a bounds edit
// Constraint: from asking for a payload no plugin can carry while keeping the multiplication exact.
constexpr std::uint64_t k_max_world_grid_cells = 1u << 22;

// Invariant: NAM0/NAM9 store world units, 4096 to the cell. xEdit counts the grid from the
// Constraint: element's native value, which TwbFloatDef.ToValue has already scaled by the 1/4096 on the def
// Constraint: (Core/wbDefinitionsCommon.pas wbWorldColumnsCounter, Core/wbInterface.pas TwbFloatDef.ToValue).
constexpr float k_world_units_per_cell = 4096.0f;

std::optional<std::size_t> single_subrecord(const Record& record, Signature signature) {
  std::optional<std::size_t> found;
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
    if (record.subrecords[i].signature != signature) continue;
    if (found) {
      throw schema::ScalarError("record has duplicate " + signature.to_string() + " subrecords");
    }
    found = i;
  }
  return found;
}

float subrecord_float(const Record& record, std::size_t subrecord, std::size_t offset) {
  const auto& data = record.subrecords[subrecord].data;
  if (data.size() < offset + sizeof(float)) {
    throw schema::ScalarError("WRLD bounds subrecord is shorter than eight bytes");
  }
  float value = 0.0f;
  std::memcpy(&value, data.data() + offset, sizeof(value));
  return value;
}

std::int64_t world_bound_cells(float value) {
  if (!std::isfinite(value)) {
    throw schema::ScalarError("WRLD bounds must be finite");
  }
  constexpr float sentinel = std::numeric_limits<float>::max();
  if (value == sentinel || value == -sentinel) return 0;
  const double scaled = std::nearbyint(static_cast<double>(value) / static_cast<double>(k_world_units_per_cell));
  constexpr double k_max_bound_cells = static_cast<double>(std::int64_t{1} << 24);
  if (!std::isfinite(scaled) || std::fabs(scaled) > k_max_bound_cells) {
    throw schema::ScalarError("WRLD bounds describe a grid that is too large");
  }
  return static_cast<std::int64_t>(scaled);
}

struct WorldGridSize {
  std::size_t columns;
  std::size_t rows;
};

WorldGridSize world_grid_size(float min_x, float min_y, float max_x, float max_y) {
  const auto columns = world_bound_cells(max_x) - world_bound_cells(min_x) + 1;
  const auto rows = world_bound_cells(max_y) - world_bound_cells(min_y) + 1;
  if (columns <= 0 || rows <= 0) {
    throw schema::ScalarError("WRLD bounds do not describe a grid");
  }
  if (static_cast<std::uint64_t>(columns) * static_cast<std::uint64_t>(rows) >
      k_max_world_grid_cells) {
    throw schema::ScalarError("WRLD bounds describe a grid that is too large");
  }
  return {static_cast<std::size_t>(columns), static_cast<std::size_t>(rows)};
}

void require_world_grid(const std::vector<std::byte>& payload, WorldGridSize size,
                        Signature signature) {
  constexpr std::size_t k_cell = sizeof(std::uint32_t);
  if (payload.size() % k_cell != 0 || payload.size() != size.columns * size.rows * k_cell) {
    throw schema::ScalarError("WRLD " + signature.to_string() +
                              " does not match its NAM0/NAM9 bounds");
  }
}

std::vector<std::byte> resized_world_grid(const std::vector<std::byte>& payload,
                                          WorldGridSize old_size, WorldGridSize new_size) {
  constexpr std::size_t k_cell = sizeof(std::uint32_t);
  std::vector<std::byte> resized(new_size.columns * new_size.rows * k_cell, std::byte{0});
  const auto rows = std::min(old_size.rows, new_size.rows);
  const auto columns = std::min(old_size.columns, new_size.columns);
  for (std::size_t row = 0; row < rows; ++row) {
    const auto from =
        payload.begin() + static_cast<std::ptrdiff_t>(row * old_size.columns * k_cell);
    const auto to =
        resized.begin() + static_cast<std::ptrdiff_t>(row * new_size.columns * k_cell);
    std::copy_n(from, columns * k_cell, to);
  }
  return resized;
}

}  // namespace

bool is_world_bounds_path(std::string_view path) {
  return path == "WRLD\\BoundsMinX" || path == "WRLD\\BoundsMinY" ||
         path == "WRLD\\BoundsMaxX" || path == "WRLD\\BoundsMaxY";
}

// Constraint: Validates the whole resize before write_scalar mutates the record, so a bad bounds value or a malformed existing grid leaves the plugin unchanged. Cells that survive keep their row and column; cells a grow adds are zero and a shrink drops the trailing rows and columns.
std::vector<WorldGridWrite> prepare_world_grid_resize(const Record& record, std::string_view path,
                                                      std::span<const std::byte> encoded) {
  constexpr Signature nam0 = Signature::from_string("NAM0");
  constexpr Signature nam9 = Signature::from_string("NAM9");
  constexpr Signature ofst = Signature::from_string("OFST");
  constexpr Signature clsz = Signature::from_string("CLSZ");
  const auto ofst_index = single_subrecord(record, ofst);
  const auto clsz_index = single_subrecord(record, clsz);
  if (!ofst_index && !clsz_index) return {};
  const auto nam0_index = single_subrecord(record, nam0);
  const auto nam9_index = single_subrecord(record, nam9);
  if (!nam0_index || !nam9_index) {
    throw schema::ScalarError("WRLD cell grids require NAM0 and NAM9 bounds");
  }
  float min_x = subrecord_float(record, *nam0_index, 0);
  float min_y = subrecord_float(record, *nam0_index, 4);
  float max_x = subrecord_float(record, *nam9_index, 0);
  float max_y = subrecord_float(record, *nam9_index, 4);
  const auto old_size = world_grid_size(min_x, min_y, max_x, max_y);
  float written = 0.0f;
  if (encoded.size() != sizeof(written)) {
    throw schema::ScalarError("WRLD bounds must be four bytes");
  }
  std::memcpy(&written, encoded.data(), sizeof(written));
  if (path == "WRLD\\BoundsMinX") min_x = written;
  if (path == "WRLD\\BoundsMinY") min_y = written;
  if (path == "WRLD\\BoundsMaxX") max_x = written;
  if (path == "WRLD\\BoundsMaxY") max_y = written;
  const auto new_size = world_grid_size(min_x, min_y, max_x, max_y);

  std::vector<WorldGridWrite> writes;
  const auto consider = [&](Signature signature, std::optional<std::size_t> index) {
    if (!index) return;
    const auto& payload = record.subrecords[*index].data;
    require_world_grid(payload, old_size, signature);
    if (old_size.columns == new_size.columns && old_size.rows == new_size.rows) return;
    writes.push_back({*index, resized_world_grid(payload, old_size, new_size)});
  };
  consider(ofst, ofst_index);
  consider(clsz, clsz_index);
  return writes;
}

void apply_world_grid_writes(Record& working, std::vector<WorldGridWrite>& grid_writes) {
  for (auto& grid : grid_writes) {
    working.subrecords[grid.subrecord].data = std::move(grid.data);
    // Invariant: a grid past 65535 bytes is read with its XXXX size subrecord kept in front of it. The writer
    // Constraint: emits that size from the payload, so the kept copy must follow the resize or the record in
    // Constraint: memory no longer matches what a reread of its own bytes returns.
    if (grid.subrecord == 0) continue;
    auto& prefix = working.subrecords[grid.subrecord - 1];
    if (prefix.signature != Signature::from_string("XXXX") || prefix.data.size() != 4) continue;
    const auto size = static_cast<std::uint32_t>(working.subrecords[grid.subrecord].data.size());
    std::memcpy(prefix.data.data(), &size, sizeof(size));
  }
}

}  // namespace fo4::detail
