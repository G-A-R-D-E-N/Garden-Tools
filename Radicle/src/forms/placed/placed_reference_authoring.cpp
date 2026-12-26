#include "fo4/forms/placed_reference_authoring.hpp"

#include "fo4/core/signature.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "../placed_reference_copy_internal.hpp"

#include <cmath>
#include <utility>

namespace fo4::forms {
namespace {

void require_room(Plugin& next, const fo4::env::Environment& env, const FormKey& key, const char* which) {
  const auto ensured = ensure_reference_override(next, env, key);
  if (ensured.unavailable()) {
    throw PlacedReferenceError(std::string(which) + " room is not available: " + ensured.message);
  }
  const auto* record = find_record(next, key);
  if (record == nullptr || !find_subrecord(*record, Signature::from_string("XRMR"))) {
    throw PlacedReferenceError(std::string(which) + " room " + key.to_string() + " is not a room reference");
  }
}

// Must run before any link to these keys is encoded: a looked-up default base has no master yet.
void ensure_link_masters(Plugin& next, const fo4::env::Environment& env, const AuthoredSpec& spec) {
  for (const auto* key : {&spec.base, &spec.room_a, &spec.room_b}) {
    if (key->owner().empty()) continue;
    if (const auto* winner = env.winner(*key)) {
      detail::add_missing_masters(next, env.plugin(winner->plugin), {key->owner()});
    }
  }
  assign_record_form_keys(next);
}

PlaneEdit plane_of(const AuthoredSpec& spec) {
  if (!(spec.width > 0.0f) || !(spec.height > 0.0f)) throw PlacedReferenceError("a plane needs a positive width and height");
  PlaneEdit plane;
  plane.width = spec.width;
  plane.height = spec.height;
  plane.position = {spec.transform.x, spec.transform.y, spec.transform.z};
  plane.rotation = axis_angle_from_euler(spec.transform.rx, spec.transform.ry, spec.transform.rz);
  return plane;
}

}  // namespace

FormKey create_authored_reference(Plugin& patch, const fo4::env::Environment& env, const AuthoredSpec& spec) {
  const bool primitive = spec.kind == AuthoredKind::primitive;
  if (primitive && (spec.primitive_type < 1 || spec.primitive_type > 3)) {
    throw PlacedReferenceError("a primitive type must be 1 (box), 2 (sphere) or 3 (plane)");
  }
  if (primitive || spec.kind == AuthoredKind::multibound) {
    for (const auto extent : spec.size) {
      if (!std::isfinite(extent) || extent < 0.0f) throw PlacedReferenceError("a size must be finite and not negative");
    }
  }
  if (spec.kind == AuthoredKind::portal && (spec.room_a == spec.room_b || spec.room_a.owner().empty() || spec.room_b.owner().empty())) {
    throw PlacedReferenceError("a portal needs two different rooms");
  }

  auto next = patch;
  assign_record_form_keys(next);
  ensure_link_masters(next, env, spec);
  if (spec.kind == AuthoredKind::portal) {
    require_room(next, env, spec.room_a, "origin");
    require_room(next, env, spec.room_b, "destination");
  }
  const bool local_cell = spec.cell.owner() == next.key;
  if (!local_cell && find_record(next, spec.cell) == nullptr) {
    const auto* cell = env.winner(spec.cell);
    if (cell == nullptr || copy_cell_as_override(next, env.plugin(cell->plugin), spec.cell) != CellOverrideStatus::inserted) {
      throw PlacedReferenceError("the cell " + spec.cell.to_string() + " could not be overridden");
    }
  }

  PlacedReferenceCreation creation;
  creation.cell = spec.cell;
  creation.base = spec.base;
  creation.transform = spec.transform;
  creation.persistent = false;
  creation.cell_is_override = !local_cell;
  const auto key = create_placed_reference(next, creation);
  if (!spec.editor_id.empty()) set_placed_reference_editor_id(next, key, spec.editor_id);

  switch (spec.kind) {
    case AuthoredKind::room:
      set_placed_reference_room(next, key, true);
      break;
    case AuthoredKind::portal:
      set_placed_reference_portal(next, key, plane_of(spec), std::make_pair(spec.room_a, spec.room_b));
      add_placed_reference_linked_room(next, spec.room_a, spec.room_b);
      add_placed_reference_linked_room(next, spec.room_b, spec.room_a);
      break;
    case AuthoredKind::occlusion_plane:
      set_placed_reference_occlusion_plane(next, key, plane_of(spec), {});
      break;
    case AuthoredKind::multibound:
      set_placed_reference_multibound_extent(next, key, spec.size);
      break;
    case AuthoredKind::primitive:
      set_placed_reference_primitive_block(next, key, PrimitiveBlock{spec.size, spec.color, spec.primitive_type});
      break;
  }
  next.original_range.clear();
  patch = std::move(next);
  return key;
}

MultiboundAssignment assign_multibound(Plugin& patch,
                                       const fo4::env::Environment& env,
                                       const std::optional<FormKey>& multibound,
                                       std::span<const FormKey> references) {
  auto next = patch;
  assign_record_form_keys(next);
  if (multibound) {
    const auto ensured = ensure_reference_override(next, env, *multibound);
    if (ensured.unavailable()) {
      throw PlacedReferenceError("the multibound is not available: " + ensured.message);
    }
    const auto* record = find_record(next, *multibound);
    if (record == nullptr || !find_subrecord(*record, Signature::from_string("XMBO"))) {
      throw PlacedReferenceError(multibound->to_string() + " is not a multibound reference");
    }
  }
  MultiboundAssignment result;
  for (const auto& key : references) {
    const auto skip = [&](const std::string& why) { result.skipped.push_back(key.to_string() + ": " + why); };
    if (multibound && key == *multibound) {
      skip("a multibound cannot sit inside itself");
      continue;
    }
    const auto ensured = ensure_reference_override(next, env, key);
    if (ensured.unavailable()) {
      skip(ensured.message);
      continue;
    }
    set_placed_reference_multibound_link(next, key, multibound);
    ++result.changed;
  }
  next.original_range.clear();
  patch = std::move(next);
  return result;
}

}  // namespace fo4::forms
