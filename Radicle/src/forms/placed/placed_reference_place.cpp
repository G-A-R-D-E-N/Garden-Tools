#include "fo4/forms/cell_edit.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "../placed_reference_copy_internal.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace fo4::forms {
namespace {

constexpr std::array k_placeable_bases{
    Signature::from_string("ACTI"), Signature::from_string("ADDN"), Signature::from_string("ALCH"),
    Signature::from_string("AMMO"), Signature::from_string("ARMO"), Signature::from_string("BNDS"),
    Signature::from_string("BOOK"), Signature::from_string("CONT"), Signature::from_string("DOOR"),
    Signature::from_string("FLOR"), Signature::from_string("FURN"), Signature::from_string("HAZD"),
    Signature::from_string("IDLM"), Signature::from_string("INGR"), Signature::from_string("KEYM"),
    Signature::from_string("LIGH"), Signature::from_string("LVLI"), Signature::from_string("MISC"),
    Signature::from_string("MSTT"), Signature::from_string("NOTE"), Signature::from_string("NPC_"),
    Signature::from_string("PROJ"), Signature::from_string("SCOL"), Signature::from_string("SCRL"),
    Signature::from_string("STAT"), Signature::from_string("TACT"), Signature::from_string("TERM"),
    Signature::from_string("TREE"), Signature::from_string("WEAP"),
};

struct Located {
  const Record* record{nullptr};
  const Plugin* source{nullptr};
};

Located locate(const Plugin& patch, const env::Environment& env, const FormKey& key) {
  if (const auto* own = find_record(patch, key)) return {own, &patch};
  if (key.owner() == patch.key) return {};
  const auto* winner = env.winner(key);
  if (winner == nullptr || winner->record == nullptr) return {};
  return {winner->record, &env.plugin(winner->plugin)};
}

bool finite(const PositionRotation& transform) {
  return std::isfinite(transform.x) && std::isfinite(transform.y) && std::isfinite(transform.z) &&
         std::isfinite(transform.rx) && std::isfinite(transform.ry) && std::isfinite(transform.rz);
}

}  // namespace

bool is_placeable_base(Signature signature) noexcept {
  return std::find(k_placeable_bases.begin(), k_placeable_bases.end(), signature) != k_placeable_bases.end();
}

PlaceAssetResult place_asset(Plugin& patch, const env::Environment& env, const PlaceAssetRequest& request) {
  if (!finite(request.transform) || (request.scale && !(std::isfinite(*request.scale) && *request.scale > 0.0f))) {
    return {PlaceAssetStatus::invalid_transform, {}, false};
  }
  const auto base = locate(patch, env, request.base);
  if (base.record == nullptr) return {PlaceAssetStatus::base_missing, {}, false};
  if (base.record->header.flags.is_deleted()) return {PlaceAssetStatus::base_deleted, {}, false};
  const auto signature = base.record->header.signature;
  if (!is_placeable_base(signature)) return {PlaceAssetStatus::base_not_placeable, {}, false};

  const auto cell = locate(patch, env, request.cell);
  if (cell.record == nullptr) return {PlaceAssetStatus::cell_missing, {}, false};
  if (cell.record->header.signature != sig_cell) return {PlaceAssetStatus::not_a_cell, {}, false};
  if (cell.record->header.flags.is_deleted()) return {PlaceAssetStatus::cell_deleted, {}, false};

  auto next = patch;
  const bool overridden = cell.source != &patch;
  if (overridden) {
    const auto copied = copy_cell_as_override(next, *cell.source, request.cell);
    if (copied == CellOverrideStatus::source_missing) return {PlaceAssetStatus::cell_missing, {}, false};
    if (copied == CellOverrideStatus::not_a_cell) return {PlaceAssetStatus::not_a_cell, {}, false};
  }
  if (request.base.owner() != next.key) detail::add_missing_masters(next, *base.source, {request.base.owner()});

  PlacedReferenceCreation creation;
  creation.cell = request.cell;
  creation.base = request.base;
  creation.transform = request.transform;
  creation.persistent = request.persistent;
  creation.kind = signature == sig_npc_ ? PlacedReferenceKind::npc : PlacedReferenceKind::object;
  creation.cell_is_override = request.cell.owner() != next.key;
  const auto key = create_placed_reference(next, creation);
  if (request.scale && !set_placed_reference_scale(next, key, request.scale)) {
    throw PlacedReferenceError("placed reference scale could not be written");
  }
  patch = std::move(next);
  return {PlaceAssetStatus::placed, key, overridden};
}

}  // namespace fo4::forms
