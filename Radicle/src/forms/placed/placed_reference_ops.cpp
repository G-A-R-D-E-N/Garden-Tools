#include "fo4/forms/cell_edit.hpp"
#include "fo4/environment/placed.hpp"

#include "fo4/forms/cell.hpp"
#include "fo4/binary/raw.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/forms/record_flags.hpp"
#include "../placed_reference_copy_internal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <utility>

namespace fo4::forms {
namespace {

void require_applied(bool applied) {
  if (!applied) throw PlacedReferenceError("placed reference disappeared during edit");
}

PlacedReferenceEditStatus present_status(PresentFieldEdit state) {
  if (state == PresentFieldEdit::updated) return PlacedReferenceEditStatus::edited;
  return state == PresentFieldEdit::record_missing ? PlacedReferenceEditStatus::reference_missing
                                                   : PlacedReferenceEditStatus::field_absent;
}

void require_structure(VmadStructureMutationStatus status, const char* what) {
  switch (status) {
    case VmadStructureMutationStatus::updated:
      return;
    case VmadStructureMutationStatus::already_present:
      throw PlacedReferenceError(std::string(what) + " is already on the reference");
    case VmadStructureMutationStatus::index_out_of_range:
    case VmadStructureMutationStatus::subrecord_missing:
      throw PlacedReferenceError(std::string("the reference has no ") + what + " at that index");
    case VmadStructureMutationStatus::not_authorable:
      throw PlacedReferenceError(std::string("the reference's scripts cannot be rewritten to change the ") + what);
    default:
      throw PlacedReferenceError(std::string("the ") + what + " could not be changed");
  }
}

const Subrecord* vmad_of(const Plugin& plugin, const FormKey& reference) {
  const auto* record = find_record(plugin, reference);
  if (record == nullptr) return nullptr;
  const auto it = std::find_if(record->subrecords.begin(), record->subrecords.end(),
                               [](const Subrecord& sub) { return sub.signature == Signature::from_string("VMAD"); });
  return it == record->subrecords.end() ? nullptr : &*it;
}

void apply_script_structure(Plugin& next, const FormKey& reference, const PlacedScriptStructureEdit& item) {
  using Op = PlacedScriptStructureEdit::Op;
  switch (item.op) {
    case Op::add_script: {
      if (item.name.empty()) throw PlacedReferenceError("a script needs a name");
      if (vmad_of(next, reference) == nullptr) require_structure(add_vmad(next, reference), "script data");
      const auto count = read_vmad_scripts(vmad_of(next, reference)->data).scripts.size();
      require_structure(add_vmad_script(next, reference, count, item.name, item.flags), "script");
      return;
    }
    case Op::remove_script:
      require_structure(remove_vmad_script(next, reference, item.script), "script");
      return;
    case Op::add_property: {
      if (!item.value) throw PlacedReferenceError("a new script property needs a value");
      const auto* vmad = vmad_of(next, reference);
      if (vmad == nullptr) throw PlacedReferenceError("the reference has no scripts");
      const auto scripts = read_vmad_scripts(vmad->data);
      if (item.script >= scripts.scripts.size()) throw PlacedReferenceError("the reference has no script at that index");
      const auto at = scripts.scripts[item.script].properties.size();
      require_structure(add_vmad_property(next, reference, item.script, at, *item.value), "script property");
      return;
    }
    case Op::remove_property:
      require_structure(remove_vmad_property(next, reference, item.script, item.property), "script property");
      return;
  }
}

void ensure_move_target(Plugin& next,
                        const fo4::env::Environment& env,
                        const fo4::env::RecordRef& winner,
                        const PositionRotation& transform) {
  const auto world = env.world_of(winner);
  if (!world.has_value()) return;
  if (winner.record->header.flags.is_persistent()) {
    const auto* top = env.worldspace_top_cell(*world);
    if (top == nullptr) return;
    const auto metadata = env.metadata(*top);
    if (!metadata.deleted) copy_cell_as_override(next, env.plugin(top->plugin), metadata.form_key);
    return;
  }
  if (!detail::exterior_grid_in_range(transform.x) || !detail::exterior_grid_in_range(transform.y)) {
    return;
  }
  const auto x = detail::grid_coordinate(transform.x);
  const auto y = detail::grid_coordinate(transform.y);
  for (const auto* cell : env.worldspace_cells(*world)) {
    const auto grid = cell_grid(*cell->record);
    if (!grid.has_value() || grid->first != x || grid->second != y) continue;
    const auto metadata = env.metadata(*cell);
    if (!metadata.deleted) copy_cell_as_override(next, env.plugin(cell->plugin), metadata.form_key);
    return;
  }
}

PlacedLinkSignature link_signatures(const fo4::env::Environment& env) {
  return [&env](const Plugin& plugin, const FormKey& key) -> std::optional<Signature> {
    if (const auto* record = find_record(plugin, key)) return record->header.signature;
    if (const auto* winner = env.winner(key)) return winner->record->header.signature;
    return std::nullopt;
  };
}

struct CurrentRecord {
  const Record* record{nullptr};
  const Plugin* plugin{nullptr};
};

CurrentRecord current_record(const Plugin& patch, const fo4::env::Environment& env, const FormKey& key) {
  if (const auto* record = find_record(patch, key)) return {record, &patch};
  if (const auto* winner = env.winner(key)) return {winner->record, &env.plugin(winner->plugin)};
  return {};
}

const Subrecord* first_sub(const Record& record, Signature signature) {
  const auto it = std::find_if(record.subrecords.begin(), record.subrecords.end(),
                               [&](const Subrecord& sub) { return sub.signature == signature; });
  return it == record.subrecords.end() ? nullptr : &*it;
}

struct SplineLink {
  FormKey target;
  std::uint32_t extra{0};
};

std::vector<SplineLink> spline_links(const CurrentRecord& at) {
  std::vector<SplineLink> out;
  if (at.record == nullptr) return out;
  const auto context = plugin_form_id_context(*at.plugin);
  for (const auto& sub : at.record->subrecords) {
    if (sub.signature != Signature::from_string("XPLK") || sub.data.size() < 4) continue;
    const auto raw = binary::raw::read_u32(sub.data, 0);
    if (raw == 0) continue;
    const auto extra = sub.data.size() >= 8 ? binary::raw::read_u32(sub.data, 4) : 0u;
    out.push_back({resolve_plugin_form_id(RawFormId{raw}, context), extra});
  }
  return out;
}

bool is_spline(const CurrentRecord& at) {
  if (at.record == nullptr) return false;
  const auto* xbsd = first_sub(*at.record, Signature::from_string("XBSD"));
  return xbsd != nullptr && xbsd->data.size() >= 20;
}

std::optional<std::array<float, 3>> position_of(const CurrentRecord& at) {
  if (at.record == nullptr) return std::nullopt;
  const auto* data = first_sub(*at.record, Signature::from_string("DATA"));
  if (data == nullptr || data->data.size() < 12) return std::nullopt;
  return std::array<float, 3>{binary::raw::read_f32(data->data, 0), binary::raw::read_f32(data->data, 4),
                              binary::raw::read_f32(data->data, 8)};
}

void require_override(Plugin& next, const fo4::env::Environment& env, const FormKey& reference) {
  const auto ensured = ensure_reference_override(next, env, reference);
  if (ensured.status == EnsureOverrideStatus::reference_missing ||
      ensured.status == EnsureOverrideStatus::reference_deleted) {
    throw PlacedReferenceError("spline connection " + reference.to_string() + ": " + ensured.message);
  }
}

void set_links(Plugin& next, const fo4::env::Environment& env, const FormKey& reference,
               const std::vector<SplineLink>& links) {
  PlacedFieldGroupEdit group{"splineConnections", {}};
  for (const auto& link : links) {
    group.subs.push_back({"XPLK", {link.target.to_string(), static_cast<double>(link.extra)}});
  }
  require_applied(set_placed_reference_field_group(next, reference, group, link_signatures(env)));
}

std::string spline_end_problem(const FormKey& end, const CurrentRecord& at) {
  if (at.record == nullptr) return "connected end " + end.to_string() + " is not in the loaded plugins";
  if (at.record->header.flags.is_deleted()) return "connected end " + end.to_string() + " is deleted";
  if (!position_of(at)) return "connected end " + end.to_string() + " has no readable position";
  return {};
}

void add_note(std::string& notes, const std::string& note) {
  if (note.empty()) return;
  if (!notes.empty()) notes += "; ";
  notes += note;
}

// Invariant: a fitted spline sits unrotated halfway between its first two connected ends, and XBSD half extents reach each end.
std::string fit_spline(Plugin& next, const fo4::env::Environment& env, const FormKey& spline) {
  const auto at = current_record(next, env, spline);
  if (!is_spline(at)) return {};
  const auto links = spline_links(at);
  if (links.size() < 2) return {};
  const auto unfitted = [&](const std::string& reason) { return "spline " + spline.to_string() + " was left unfitted: " + reason; };
  if (at.record->header.flags.is_deleted()) return unfitted("the spline is deleted");
  const auto start_at = current_record(next, env, links[0].target);
  const auto end_at = current_record(next, env, links[1].target);
  if (const auto problem = spline_end_problem(links[0].target, start_at); !problem.empty()) return unfitted(problem);
  if (const auto problem = spline_end_problem(links[1].target, end_at); !problem.empty()) return unfitted(problem);
  const auto start = *position_of(start_at);
  const auto end = *position_of(end_at);
  const auto xbsd = first_sub(*at.record, Signature::from_string("XBSD"))->data;
  const auto flag = fo4::env::spline_flag_offset(at.record->header.form_version);
  float scale = 1.0f;
  if (const auto* xscl = first_sub(*at.record, Signature::from_string("XSCL")); xscl != nullptr && xscl->data.size() >= 4) {
    const auto stored = binary::raw::read_f32(xscl->data, 0);
    if (std::isfinite(stored) && stored > 0.0f) scale = stored;
  }
  const PositionRotation middle{.x = (start[0] + end[0]) / 2.0f,
                                .y = (start[1] + end[1]) / 2.0f,
                                .z = (start[2] + end[2]) / 2.0f};
  require_override(next, env, spline);
  auto moved = move_placed_reference(next, spline, middle);
  if (moved == PlacedReferenceMoveStatus::target_cell_missing) {
    if (const auto* winner = env.winner(spline); winner != nullptr) ensure_move_target(next, env, *winner, middle);
    moved = move_placed_reference(next, spline, middle);
  }
  if (moved == PlacedReferenceMoveStatus::reference_missing || moved == PlacedReferenceMoveStatus::target_cell_missing) {
    return unfitted("it could not be moved between its ends");
  }
  std::vector<PlacedFieldToken> tokens{static_cast<double>(binary::raw::read_f32(xbsd, 0)),
                                       static_cast<double>(binary::raw::read_f32(xbsd, 4))};
  for (std::size_t axis = 0; axis < 3; ++axis) {
    tokens.emplace_back(static_cast<double>((end[axis] - start[axis]) / 2.0f / scale));
  }
  tokens.emplace_back(xbsd.size() > flag ? static_cast<double>(std::to_integer<std::uint8_t>(xbsd[flag])) : 0.0);
  PlacedFieldGroupEdit group{"spline", {{"XBSD", std::move(tokens)}}};
  require_applied(set_placed_reference_field_group(next, spline, group, link_signatures(env)));
  return {};
}

std::string link_spline_ends(Plugin& next, const fo4::env::Environment& env, const FormKey& spline) {
  const auto at = current_record(next, env, spline);
  if (!is_spline(at)) return {};
  for (const auto& end : spline_links(at)) {
    if (end.target == spline) throw PlacedReferenceError("a spline cannot connect to itself");
    auto links = spline_links(current_record(next, env, end.target));
    if (std::any_of(links.begin(), links.end(), [&](const SplineLink& link) { return link.target == spline; })) continue;
    require_override(next, env, end.target);
    links.push_back({spline, 0});
    set_links(next, env, end.target, links);
  }
  return fit_spline(next, env, spline);
}

std::string follow_moved_end(Plugin& next, const fo4::env::Environment& env, const FormKey& reference) {
  std::string notes;
  for (const auto& link : spline_links(current_record(next, env, reference))) {
    if (link.target == reference) continue;
    if (is_spline(current_record(next, env, link.target))) add_note(notes, fit_spline(next, env, link.target));
  }
  return notes;
}

std::optional<FormKey> patch_cell_of(const Plugin& patch, const FormKey& reference) {
  const auto located = detail::locate_record(patch, reference);
  for (const auto* group : located.path) {
    if (group->header.group_type == static_cast<std::int32_t>(GroupType::cell_children)) {
      return resolve_plugin_form_id(RawFormId{group->header.label_as_u32()}, plugin_form_id_context(patch));
    }
  }
  return std::nullopt;
}

const Record* find_in_patch_or_winner(const Plugin& next, const fo4::env::Environment& env, const FormKey& key) {
  const auto* local = find_record(next, key);
  if (local != nullptr) return local;
  const auto* winner = env.winner(key);
  return winner == nullptr ? nullptr : winner->record;
}

void require_layer_target(const Plugin& next, const fo4::env::Environment& env, const std::optional<FormKey>& layer) {
  if (!layer.has_value() || (layer->owner().empty() && layer->local().value() == 0)) return;
  const auto* target = find_in_patch_or_winner(next, env, *layer);
  if (target == nullptr || target->header.signature != Signature::from_string("LAYR")) {
    throw PlacedReferenceError("layer must be an existing LAYR record");
  }
}

void require_ownership_owner(const Plugin& next, const fo4::env::Environment& env, const OwnershipEdit& ownership) {
  if (!ownership.owner.has_value()) return;
  const auto* owner = find_in_patch_or_winner(next, env, *ownership.owner);
  if (owner == nullptr) {
    throw PlacedReferenceError("ownership owner must be an existing NPC_ or FACT record");
  }
  const auto owner_signature = owner->header.signature;
  const bool is_faction = owner_signature == Signature::from_string("FACT");
  if (!is_faction && owner_signature != Signature::from_string("NPC_")) {
    throw PlacedReferenceError("ownership owner must be an NPC_ or FACT record");
  }
  if (ownership.faction_rank.has_value() && !is_faction) {
    throw PlacedReferenceError("ownership rank is only allowed with a FACT owner");
  }
}

void apply_scalar_edits(Plugin& next, const fo4::env::Environment& env, const FormKey& reference,
                        const PlacedReferenceEdit& edit) {
  if (edit.scale.has_value()) {
    require_applied(set_placed_reference_scale(next, reference, *edit.scale));
  }
  if (edit.editor_id.has_value()) {
    require_applied(set_placed_reference_editor_id(next, reference, *edit.editor_id));
  }
  if (edit.record_flags.has_value()) {
    require_applied(set_placed_reference_record_flags(next, reference, *edit.record_flags));
  }
  if (edit.comments.has_value()) {
    require_applied(set_placed_reference_comments(next, reference, *edit.comments));
  }
  if (edit.location_reference.has_value()) {
    require_applied(set_placed_reference_location_reference(next, reference, *edit.location_reference));
  }
  if (edit.layer.has_value()) {
    require_layer_target(next, env, *edit.layer);
    require_applied(set_placed_reference_layer(next, reference, *edit.layer));
  }
  if (edit.ownership.has_value()) {
    require_ownership_owner(next, env, *edit.ownership);
    require_applied(set_placed_reference_ownership(next, reference, edit.ownership->owner,
                                                   edit.ownership->no_crime, edit.ownership->faction_rank));
  }
  if (edit.enable_parent.has_value()) {
    require_applied(set_placed_reference_enable_parent(next, reference, edit.enable_parent->parent,
                                                       edit.enable_parent->flags));
  }
  if (edit.lock.has_value()) {
    require_applied(set_placed_reference_lock(next, reference, *edit.lock));
  }
  if (edit.linked_references.has_value()) {
    require_applied(set_placed_reference_linked_references(next, reference, *edit.linked_references));
  }
  if (edit.open_by_default.has_value()) {
    require_applied(set_placed_reference_open_by_default(next, reference, *edit.open_by_default));
  }
  if (edit.ignored_by_sandbox.has_value()) {
    require_applied(set_placed_reference_ignored_by_sandbox(next, reference, *edit.ignored_by_sandbox));
  }
}

void apply_script_value_edits(Plugin& next, const FormKey& reference, const PlacedReferenceEdit& edit) {
  for (const auto& item : edit.script_values) {
    ScalarMutationStatus status = ScalarMutationStatus::record_missing;
    try {
      status = item.path.empty()
                   ? set_vmad_property(next, reference, item.script, item.property, item.value, item.element)
                   : set_vmad_value_path(next, reference, item.script, item.property, item.path, item.value);
    } catch (const schema::ScalarError& error) {
      throw PlacedReferenceError(error.what());
    }
    if (status == ScalarMutationStatus::subrecord_missing) {
      throw PlacedReferenceError("the reference has no script property at that index");
    }
    require_applied(status == ScalarMutationStatus::updated || status == ScalarMutationStatus::unchanged);
  }
  for (const auto& item : edit.script_arrays) {
    ScalarMutationStatus status = ScalarMutationStatus::record_missing;
    try {
      status = resize_vmad_array(next, reference, item.script, item.property, item.path, item.edit);
    } catch (const schema::ScalarError& error) {
      throw PlacedReferenceError(error.what());
    }
    if (status == ScalarMutationStatus::subrecord_missing) {
      throw PlacedReferenceError("the reference has no script array element at that index");
    }
    require_applied(status == ScalarMutationStatus::updated);
  }
}

void apply_field_and_script_edits(Plugin& next, const fo4::env::Environment& env, const FormKey& reference,
                                  const PlacedReferenceEdit& edit) {
  if (!edit.fields.empty()) {
    const auto signature_of = link_signatures(env);
    for (const auto& group : edit.fields) {
      require_applied(set_placed_reference_field_group(next, reference, group, signature_of));
    }
  }
  for (const auto& item : edit.script_structure) {
    apply_script_structure(next, reference, item);
  }
  apply_script_value_edits(next, reference, edit);
}

// Returns the failing status of the first present-field edit (teleport, primitive) that did not apply.
std::optional<PlacedReferenceEditStatus> apply_present_edits(Plugin& next, const FormKey& reference,
                                                             const PlacedReferenceEdit& edit) {
  if (edit.teleport.has_value() && edit.remove_teleport) {
    throw PlacedReferenceError("teleport cannot be set and removed in one edit");
  }
  std::optional<PresentFieldEdit> state;
  if (edit.teleport.has_value()) {
    state = set_placed_reference_teleport(next, reference, edit.teleport->door, edit.teleport->destination,
                                          edit.teleport->flags, edit.teleport->transition_interior, true);
  } else if (edit.remove_teleport) {
    state = remove_placed_reference_teleport(next, reference);
  }
  if (state.has_value() && *state != PresentFieldEdit::updated) return present_status(*state);
  state.reset();
  if (edit.primitive.has_value()) {
    state = set_placed_reference_primitive(next, reference, edit.primitive->bounds, edit.primitive->type);
  }
  if (state.has_value() && *state != PresentFieldEdit::updated) return present_status(*state);
  state.reset();
  if (edit.primitive_values.has_value()) {
    state = set_placed_reference_primitive_values(next, reference, edit.primitive_values->bounds,
                                                  edit.primitive_values->color);
  }
  if (state.has_value() && *state != PresentFieldEdit::updated) return present_status(*state);
  return std::nullopt;
}

}

EnsureOverrideResult ensure_reference_override(Plugin& patch,
                                               const fo4::env::Environment& env,
                                               const FormKey& reference) {
  if (find_record(patch, reference) != nullptr) {
    return {EnsureOverrideStatus::present, {}, {}};
  }
  const auto* winner = env.winner(reference);
  if (winner == nullptr) {
    return {EnsureOverrideStatus::reference_missing, {},
            "Placed reference is not present in the loaded environment: " + reference.to_string()};
  }
  const auto source_name = std::string(env.plugin(winner->plugin).key.filename());
  if (winner->record->header.flags.is_deleted()) {
    return {EnsureOverrideStatus::reference_deleted, {},
            "The winning version of " + reference.to_string() + " is deleted in " + source_name};
  }
  const auto copied = copy_placed_reference_as_override(patch, env.plugin(winner->plugin), reference, false);
  if (copied == PlacedReferenceCopyStatus::source_missing) {
    return {EnsureOverrideStatus::reference_missing, {},
            "Winning source no longer contains placed reference " + reference.to_string()};
  }
  if (copied == PlacedReferenceCopyStatus::already_exists) {
    return {EnsureOverrideStatus::present, {}, {}};
  }
  return {EnsureOverrideStatus::copied, source_name, {}};
}

namespace {

void require_winner_base(const Plugin& patch, const fo4::env::Environment& env, const FormKey& reference,
                         const PlacedReferenceEdit& edit) {
  const auto* local = find_record(patch, reference);
  if (local == nullptr) return;
  const auto stale = [] {
    return PlacedReferenceError(
        "the patch already holds different data for this reference than the values shown; "
        "save the patch and reload the data with it loaded after any other plugin that changes the "
        "reference, then try again");
  };
  const auto* winner = env.winner(reference);
  if (winner == nullptr) {
    if (reference.owner() == patch.key) return;
    throw stale();
  }
  const auto& source = env.plugin(winner->plugin);
  auto shown = *winner->record;
  try {
    remap_record_form_links(shown, plugin_form_id_context(source), plugin_form_id_context(patch),
                            plugin_type_lookup(source));
  } catch (const std::exception&) {
    throw stale();
  }
  const auto same = [&](const char* signature) {
    const auto values = [wanted = Signature::from_string(signature)](const Record& record) {
      std::vector<std::vector<std::byte>> found;
      for (const auto& sub : record.subrecords) {
        if (sub.signature == wanted) found.push_back(sub.data);
      }
      return found;
    };
    return values(shown) == values(*local);
  };
  const auto scripts = !edit.script_structure.empty() || !edit.script_values.empty() || !edit.script_arrays.empty();
  if ((edit.lock && !same("XLOC")) || ((edit.teleport || edit.remove_teleport) && !same("XTEL")) ||
      (scripts && !same("VMAD")) || (edit.linked_references && !same("XLKR")) ||
      (edit.ownership && (!same("XOWN") || !same("XRNK"))) || (edit.enable_parent && !same("XESP")) ||
      ((edit.primitive || edit.primitive_values) && !same("XPRM"))) {
    throw stale();
  }
}

}

PlacedReferenceEditResult edit_placed_reference(Plugin& patch,
                                                const fo4::env::Environment& env,
                                                const FormKey& reference,
                                                const PlacedReferenceEdit& edit) {
  if (edit.require_winner_base) require_winner_base(patch, env, reference, edit);
  auto next = patch;
  const auto ensured = ensure_reference_override(next, env, reference);
  if (ensured.status == EnsureOverrideStatus::reference_missing) {
    return {PlacedReferenceEditStatus::reference_missing, {}, false, ensured.message};
  }
  if (ensured.status == EnsureOverrideStatus::reference_deleted) {
    return {PlacedReferenceEditStatus::reference_deleted, {}, false, ensured.message};
  }
  const auto& copied_from = ensured.copied_from;
  const auto failed = [&](PlacedReferenceEditStatus status) {
    return PlacedReferenceEditResult{status, copied_from, false, {}};
  };

  bool relocated = false;
  std::string notes;
  if (edit.transform.has_value()) {
    auto moved = move_placed_reference(next, reference, *edit.transform);
    if (moved == PlacedReferenceMoveStatus::target_cell_missing) {
      if (const auto* winner = env.winner(reference); winner != nullptr) {
        ensure_move_target(next, env, *winner, *edit.transform);
      }
      moved = move_placed_reference(next, reference, *edit.transform);
    }
    if (moved == PlacedReferenceMoveStatus::reference_missing) {
      return failed(PlacedReferenceEditStatus::reference_missing);
    }
    if (moved == PlacedReferenceMoveStatus::target_cell_missing) {
      return failed(PlacedReferenceEditStatus::target_cell_missing);
    }
    relocated = moved == PlacedReferenceMoveStatus::relocated;
  }
  apply_scalar_edits(next, env, reference, edit);
  apply_field_and_script_edits(next, env, reference, edit);
  if (const auto present_failure = apply_present_edits(next, reference, edit); present_failure.has_value()) {
    return failed(*present_failure);
  }

  if (std::any_of(edit.fields.begin(), edit.fields.end(),
                  [](const PlacedFieldGroupEdit& group) { return group.group == "splineConnections"; })) {
    add_note(notes, link_spline_ends(next, env, reference));
  }
  if (edit.transform.has_value()) add_note(notes, follow_moved_end(next, env, reference));

  next.original_range.clear();
  patch = std::move(next);
  return {PlacedReferenceEditStatus::edited, copied_from, relocated, std::move(notes)};
}

DuplicateResult duplicate_placed_reference(Plugin& patch,
                                           const fo4::env::Environment& env,
                                           const FormKey& reference,
                                           const DuplicateOptions& options) {
  const auto* local = find_record(patch, reference);
  const auto* winner = env.winner(reference);
  if (local == nullptr && winner == nullptr) return {DuplicateStatus::reference_missing, {}};
  const auto deleted = local != nullptr ? local->header.flags.is_deleted()
                                        : winner->record->header.flags.is_deleted();
  if (deleted) return {DuplicateStatus::reference_deleted, {}};
  const auto cell = local != nullptr ? patch_cell_of(patch, reference) : env.cell_of(*winner);
  if (!cell.has_value()) return {DuplicateStatus::parent_cell_missing, {}};

  auto next = patch;
  if (find_record(patch, *cell) == nullptr) {
    const auto* cell_winner = env.winner(*cell);
    if (cell_winner == nullptr || cell_winner->record->header.flags.is_deleted()) {
      return {DuplicateStatus::parent_cell_missing, {}};
    }
    copy_cell_as_override(next, env.plugin(cell_winner->plugin), *cell);
  }

  const auto patch_copy = local != nullptr ? std::optional<Plugin>{patch} : std::nullopt;
  const auto& source = patch_copy ? *patch_copy : env.plugin(winner->plugin);
  const auto copied = copy_placed_reference_as_new(next, source, reference);
  if (copied.status == PlacedReferenceCopyNewStatus::source_missing) {
    return {DuplicateStatus::reference_missing, {}};
  }
  if (copied.status == PlacedReferenceCopyNewStatus::unsupported_signature) {
    return {DuplicateStatus::unsupported_signature, {}};
  }
  if (copied.status == PlacedReferenceCopyNewStatus::parent_cell_missing) {
    return {DuplicateStatus::parent_cell_missing, {}};
  }

  const auto new_key = copied.new_reference;
  if (!options.keep_editor_id) require_applied(set_placed_reference_editor_id(next, new_key, ""));
  const auto view = decode_placed_reference(next, *find_record(next, new_key));
  if (!view.has_value()) throw PlacedReferenceError("duplicated placed reference is malformed");
  auto transform = view->transform;
  transform.x += options.offset.x;
  transform.y += options.offset.y;
  transform.z += options.offset.z;
  transform.rx += options.offset.rx;
  transform.ry += options.offset.ry;
  transform.rz += options.offset.rz;
  require_applied(set_placed_reference_transform(next, new_key, transform));

  next.original_range.clear();
  patch = std::move(next);
  return {DuplicateStatus::duplicated, new_key};
}

DeleteResult delete_placed_reference(Plugin& patch,
                                     const fo4::env::Environment& env,
                                     const FormKey& reference) {
  if (reference.owner() == patch.key) {
    const auto removed = delete_local_record(patch, reference);
    if (removed == RecordDeleteStatus::deleted) return {DeleteStatus::deleted};
    if (removed == RecordDeleteStatus::referenced) return {DeleteStatus::referenced};
    return {DeleteStatus::reference_missing};
  }

  auto next = patch;
  const auto ensured = ensure_reference_override(next, env, reference);
  if (ensured.status == EnsureOverrideStatus::reference_missing) return {DeleteStatus::reference_missing};
  if (ensured.status == EnsureOverrideStatus::reference_deleted) return {DeleteStatus::already_deleted};
  const auto marked = mark_override_deleted(next, reference);
  if (marked == MarkDeletedStatus::already_deleted) return {DeleteStatus::already_deleted};
  if (marked != MarkDeletedStatus::marked) return {DeleteStatus::reference_missing};
  next.original_range.clear();
  patch = std::move(next);
  return {DeleteStatus::marked_deleted};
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
