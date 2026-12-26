#include "../core/c_api_env_internal.hpp"
#include "fo4/c_api_placed_create.h"
#include "fo4/environment/cell_view.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <cmath>
#include <cstddef>

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

namespace {

radicle_status place_outcome(fo4::forms::PlaceAssetStatus status) {
  switch (status) {
    case fo4::forms::PlaceAssetStatus::placed:
      return RADICLE_STATUS_OK;
    case fo4::forms::PlaceAssetStatus::base_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "no record with that base key");
    case fo4::forms::PlaceAssetStatus::base_deleted:
      return fail(RADICLE_STATUS_NOT_FOUND, "the base record is deleted");
    case fo4::forms::PlaceAssetStatus::base_not_placeable:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the base record type cannot be placed");
    case fo4::forms::PlaceAssetStatus::cell_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "no CELL with that key");
    case fo4::forms::PlaceAssetStatus::cell_deleted:
      return fail(RADICLE_STATUS_NOT_FOUND, "the CELL is deleted");
    case fo4::forms::PlaceAssetStatus::not_a_cell:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the key does not name a CELL");
    case fo4::forms::PlaceAssetStatus::invalid_transform:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "position, rotation and scale must be finite and the scale positive");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown place asset status");
}

std::optional<fo4::FormKey> cell_at_grid(const fo4::Plugin& patch, const fo4::env::Environment& env,
                                         const fo4::FormKey& world, std::int32_t x, std::int32_t y) {
  if (fo4::forms::exterior_cell_coordinate_valid(x) && fo4::forms::exterior_cell_coordinate_valid(y)) {
    if (const auto* own = fo4::forms::find_exterior_cell(patch, world, x, y)) return own->form_key;
  }
  return fo4::env::find_cell_at_grid(env, world, x, y);
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_create_placed_actor(radicle_plugin* plugin,
                                                  radicle_form_key cell,
                                                  radicle_form_key base,
                                                  const float position[3],
                                                  const float rotation[3],
                                                  int32_t persistent,
                                                  int32_t initially_disabled,
                                                  radicle_form_key* out_key) {
  clear_error();
  if (out_key != nullptr) *out_key = {nullptr, 0};
  if (plugin == nullptr || position == nullptr || rotation == nullptr || out_key == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, position, rotation and out_key are required");
  }
  for (std::size_t axis = 0; axis < 3; ++axis) {
    if (!std::isfinite(position[axis]) || !std::isfinite(rotation[axis])) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "position and rotation must be finite");
    }
  }
  return guarded("unknown exception while creating ACHR", [&] {
    const auto cell_key = to_form_key(cell);
    const auto base_key = to_form_key(base);
    if (!cell_key || !base_key) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid cell and base form ID are required");
    }
    if (fo4::find_record(plugin->value, *cell_key) == nullptr) {
      return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such CELL record");
    }
    try {
      fo4::forms::PlacedReferenceCreation creation;
      creation.cell = *cell_key;
      creation.base = *base_key;
      creation.cell_is_override = cell_key->owner() != plugin->value.key;
      creation.transform = fo4::forms::PositionRotation{position[0], position[1], position[2],
                                                        rotation[0], rotation[1], rotation[2]};
      creation.persistent = persistent != 0;
      creation.initially_disabled = initially_disabled != 0;
      creation.kind = fo4::forms::PlacedReferenceKind::npc;
      const auto key = fo4::forms::create_placed_reference(plugin->value, creation);
      *out_key = {plugin->value.key.filename().data(), key.local().value()};
      return RADICLE_STATUS_OK;
    } catch (const fo4::forms::PlacedReferenceError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

radicle_status radicle_plugin_place_asset(radicle_plugin* patch, const radicle_env* env,
                                          const radicle_place_asset_request* request, radicle_form_key* out_key) {
  clear_error();
  if (out_key != nullptr) *out_key = {nullptr, 0};
  if (!all_present(patch, env, request, out_key)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, request and out_key are required");
  }
  return guarded("unknown exception while placing an asset", [&] {
    const auto base_key = to_form_key(request->base);
    if (!base_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid base form ID is required");
    try {
      fo4::forms::PlaceAssetRequest native;
      native.base = *base_key;
      const auto& at = request->position;
      const auto& facing = request->rotation;
      native.transform = fo4::forms::PositionRotation{at[0], at[1], at[2], facing[0], facing[1], facing[2]};
      if (request->has_scale != 0) native.scale = request->scale;
      native.persistent = request->persistent != 0;
      if (request->cell.plugin != nullptr) {
        const auto cell_key = to_form_key(request->cell);
        if (!cell_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid cell form ID is required");
        native.cell = *cell_key;
      } else {
        const auto world_key = to_form_key(request->worldspace);
        if (!world_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a cell or a worldspace with a grid is required");
        const auto found = cell_at_grid(patch->value, env->value, *world_key, request->grid_x, request->grid_y);
        if (!found) return fail(RADICLE_STATUS_NOT_FOUND, "no exterior CELL at that worldspace grid");
        native.cell = *found;
      }
      const auto result = fo4::forms::place_asset(patch->value, env->value, native);
      if (result.status != fo4::forms::PlaceAssetStatus::placed) return place_outcome(result.status);
      *out_key = {patch->value.key.filename().data(), result.reference.local().value()};
      return RADICLE_STATUS_OK;
    } catch (const fo4::forms::PlacedReferenceError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::forms::CellError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

}
