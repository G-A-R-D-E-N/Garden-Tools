#include "fo4/core/signature.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/record_flags.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "../placed_reference_copy_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace fo4::forms {
namespace {

std::optional<FormKey> worldspace_of(const detail::RecordLocation& located) {
  for (std::size_t depth = located.path.size(); depth-- > 1;) {
    if (located.path[depth]->header.group_type != static_cast<std::int32_t>(GroupType::world_children)) continue;
    const auto* world = detail::preceding_record(*located.path[depth - 1], *located.path[depth]);
    if (world == nullptr || world->header.signature != sig_wrld) return std::nullopt;
    return world->form_key;
  }
  return std::nullopt;
}

bool copy_live_cell(Plugin& next, const env::Environment& env, const env::RecordRef& cell) {
  const auto metadata = env.metadata(cell);
  if (metadata.deleted) return false;
  copy_cell_as_override(next, env.plugin(cell.plugin), metadata.form_key);
  return true;
}

bool make_target_cell(Plugin& next, const env::Environment& env, const FormKey& reference, bool persistent) {
  const auto located = detail::locate_record(next, reference);
  const auto world = worldspace_of(located);
  if (!world || located.record == nullptr) return false;
  if (persistent) {
    if (find_persistent_exterior_cell(next, *world) != nullptr) return true;
    if (const auto* top = env.worldspace_top_cell(*world)) return copy_live_cell(next, env, *top);
    create_worldspace_persistent_cell(next, *world, 0);
    return true;
  }
  const auto view = decode_placed_reference(next, *located.record);
  if (!view || !detail::exterior_grid_in_range(view->transform.x) ||
      !detail::exterior_grid_in_range(view->transform.y)) {
    return false;
  }
  const auto x = detail::grid_coordinate(view->transform.x);
  const auto y = detail::grid_coordinate(view->transform.y);
  if (find_exterior_cell(next, *world, x, y) != nullptr) return true;
  for (const auto* cell : env.worldspace_cells(*world)) {
    const auto grid = cell_grid(*cell->record);
    if (grid && grid->first == x && grid->second == y) return copy_live_cell(next, env, *cell);
  }
  create_exterior_cell(next, ExteriorCellCreation{.worldspace = *world, .x = x, .y = y, .editor_id = std::nullopt, .flags = k_exterior_cell_default_flags});
  return true;
}

}

namespace detail {

bool ensure_persistence_target_cell(Plugin& next,
                                    const env::Environment& env,
                                    const FormKey& reference,
                                    bool persistent) {
  try {
    return make_target_cell(next, env, reference, persistent);
  } catch (const CellError&) {
    return false;
  }
}

}

PersistenceResult set_placed_reference_persistent(Plugin& patch,
                                                  const env::Environment& env,
                                                  const FormKey& reference,
                                                  bool persistent) {
  auto next = patch;
  assign_record_form_keys(next);
  const auto* local = find_record(next, reference);
  const auto* winner = local != nullptr ? nullptr : env.winner(reference);
  if (local == nullptr && winner == nullptr) {
    return {PersistenceStatus::reference_missing, {},
            "Placed reference is not present in the loaded environment: " + reference.to_string()};
  }
  const auto& current = local != nullptr ? *local : *winner->record;
  if (!is_placed_reference_signature(current.header.signature)) {
    return {PersistenceStatus::not_a_placed_reference, {}, reference.to_string() + " is not a placed reference"};
  }
  if (current.header.flags.is_deleted()) {
    return {PersistenceStatus::reference_deleted, {}, reference.to_string() + " is deleted"};
  }
  if (current.header.flags.is_persistent() == persistent) return {PersistenceStatus::unchanged, {}, {}};

  const auto ensured = ensure_reference_override(next, env, reference);
  if (ensured.status == EnsureOverrideStatus::reference_missing) {
    return {PersistenceStatus::reference_missing, {}, ensured.message};
  }
  if (ensured.status == EnsureOverrideStatus::reference_deleted) {
    return {PersistenceStatus::reference_deleted, {}, ensured.message};
  }
  const auto value = find_record(next, reference)->header.flags.value();
  const auto flags = persistent ? (value | RecordFlags::persistent) : (value & ~RecordFlags::persistent);
  auto status = set_record_flags(next, reference, flags);
  if (status == RecordFlagStatus::target_cell_missing) {
    if (detail::ensure_persistence_target_cell(next, env, reference, persistent)) {
      status = set_record_flags(next, reference, flags);
    }
  }
  if (status == RecordFlagStatus::target_cell_missing) {
    return {PersistenceStatus::target_cell_missing, {},
            "No exterior CELL could be found or created to hold " + reference.to_string()};
  }
  if (status != RecordFlagStatus::changed) {
    return {PersistenceStatus::reference_missing, {}, "Placed reference could not be updated: " + reference.to_string()};
  }
  next.original_range.clear();
  patch = std::move(next);
  return {PersistenceStatus::changed, ensured.copied_from, {}};
}

}
