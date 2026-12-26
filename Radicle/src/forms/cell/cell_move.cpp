#include "fo4/forms/cell_move.hpp"

#include "fo4/core/signature.hpp"
#include "fo4/environment/cell_view.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/cell_relocate_doors.hpp"
#include "fo4/forms/cell_relocate_nav.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/form_link_mixed.hpp"

#include <map>
#include <utility>
#include <vector>

namespace fo4::forms {
namespace {

bool destination_occupied(Plugin& work, const env::Environment& environment, const FormKey& cell,
                          const FormKey& worldspace, std::int32_t x, std::int32_t y) {
  for (const auto& other : env::find_cells_at_grid(environment, worldspace, x, y)) {
    if (other == cell) continue;
    const auto* patched = find_record(work, other);
    if (patched == nullptr) return true;
    if (patched->header.flags.is_deleted()) continue;
    const auto grid = cell_grid(*patched);
    if (!grid || (grid->first == x && grid->second == y)) return true;
  }
  return false;
}

CellRelocateStatus classify_move(Plugin& work, const env::Environment& environment, const Record& record,
                                 const FormKey& cell, std::int32_t x, std::int32_t y) {
  if (record.header.signature != sig_cell) return CellRelocateStatus::not_a_cell;
  if (record.header.flags.is_deleted()) return CellRelocateStatus::cell_deleted;
  const auto summary = env::describe_cell(environment, cell);
  if (summary && (summary->interior || !summary->grid)) return CellRelocateStatus::not_exterior;
  const auto grid = cell_grid(record);
  if (grid && grid->first == x && grid->second == y) return CellRelocateStatus::unchanged;
  const auto worldspace = exterior_cell_worldspace(work, cell);
  if (worldspace && destination_occupied(work, environment, cell, *worldspace, x, y)) {
    return CellRelocateStatus::destination_occupied;
  }
  return CellRelocateStatus::relocated;
}

bool copy_unpatched_children(Plugin& work, const env::Environment& environment, const FormKey& cell) {
  std::map<std::size_t, std::vector<FormKey>> references;
  std::vector<FormKey> navmeshes;
  for (const auto& child : environment.cell_children(cell)) {
    const auto& record = *child.ref->record;
    if (record.header.flags.is_deleted() || find_record(work, record.form_key) != nullptr) continue;
    if (record.header.signature == sig_navm) {
      navmeshes.push_back(record.form_key);
    } else if (is_placed_reference_signature(record.header.signature)) {
      references[child.ref->plugin].push_back(record.form_key);
    }
  }
  for (const auto& [plugin, keys] : references) {
    if (copy_placed_references_as_overrides(work, environment.plugin(plugin), keys) !=
        PlacedReferenceCopyStatus::inserted) {
      return false;
    }
  }
  for (const auto& navmesh : navmeshes) {
    if (!ensure_navmesh_override(work, environment, navmesh)) return false;
  }
  return true;
}

}

CellMoveToGridResult move_cell_to_grid(Plugin& patch,
                                       const env::Environment& environment,
                                       const FormKey& cell,
                                       std::int32_t x,
                                       std::int32_t y) {
  auto work = patch;
  const Record* record = find_record(work, cell);
  if (record == nullptr) {
    const auto* winner = environment.winner(cell);
    if (winner == nullptr) return {CellMoveFailure::cell_missing};
    if (copy_cell_as_override(work, environment.plugin(winner->plugin), cell) != CellOverrideStatus::inserted) {
      return {CellMoveFailure::not_overridable};
    }
    record = find_record(work, cell);
  }
  const auto status = classify_move(work, environment, *record, cell, x, y);
  if (status != CellRelocateStatus::relocated) return {CellMoveFailure::none, status};
  const auto before = cell_grid(*record);
  if (!copy_unpatched_children(work, environment, cell)) {
    return {CellMoveFailure::children_not_copied, CellRelocateStatus::malformed};
  }
  const auto relocated = relocate_exterior_cell(work, cell, x, y).status;
  if (relocated != CellRelocateStatus::relocated) return {CellMoveFailure::none, relocated};
  if (!before) return {CellMoveFailure::none, CellRelocateStatus::malformed};
  const auto teleports =
      translate_incoming_teleports(work, environment, cell, x - before->first, y - before->second);
  if (teleports.status != TeleportTranslateStatus::translated) {
    return {CellMoveFailure::teleports_not_translated, CellRelocateStatus::malformed};
  }
  patch = std::move(work);
  return {CellMoveFailure::none, CellRelocateStatus::relocated, teleports.updated};
}

}  // namespace fo4::forms
