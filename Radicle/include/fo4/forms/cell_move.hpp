#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/forms/cell.hpp"

#include <cstddef>
#include <cstdint>

namespace fo4::forms {

enum class CellMoveFailure {
  none,
  cell_missing,
  not_overridable,
  children_not_copied,
  teleports_not_translated,
};

struct CellMoveToGridResult {
  CellMoveFailure failure{CellMoveFailure::none};
  CellRelocateStatus status{CellRelocateStatus::cell_missing};
  std::size_t teleports_updated{0};
};

// All or nothing: the patch changes only when failure is none and status is relocated.
CellMoveToGridResult move_cell_to_grid(Plugin& patch,
                                       const env::Environment& environment,
                                       const FormKey& cell,
                                       std::int32_t x,
                                       std::int32_t y);

}  // namespace fo4::forms
