#include "fo4/forms/placed_reference_batch.hpp"

#include "fo4/binary/raw.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/record_flags.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "../placed_reference_copy_internal.hpp"

#include <algorithm>
#include <unordered_set>
#include <string>
#include <utility>

namespace fo4::forms {
namespace {

std::optional<FormKey> base_of(const fo4::env::Environment& env, const fo4::env::RecordRef& ref) {
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature != Signature::from_string("NAME") || sub.data.size() != 4) continue;
    const auto key = env.resolve_link(ref, RawFormId{binary::raw::read_u32(sub.data, 0)});
    if (key.owner().empty() && key.local().value() == 0) return std::nullopt;
    return key;
  }
  return std::nullopt;
}

bool live_placed(const fo4::env::RecordRef* ref) {
  return ref != nullptr && ref->record != nullptr && !ref->record->header.flags.is_deleted() &&
         is_placed_reference_signature(ref->record->header.signature);
}

void add_cell_targets(const fo4::env::Environment& env,
                      const fo4::env::RecordRef& cell,
                      const BatchSelection& selection,
                      BatchTargets& out) {
  if (cell.record == nullptr || cell.record->header.flags.is_deleted()) return;
  bool held = false;
  for (const auto& child : env.cell_children(cell.record->form_key)) {
    if (out.references.size() > k_batch_target_limit) return;
    if (!live_placed(child.ref)) continue;
    if (selection.match_base && base_of(env, *child.ref) != selection.match_base) continue;
    out.references.push_back(child.ref->record->form_key);
    held = true;
  }
  if (held) ++out.cells;
}

std::optional<std::string> apply_persistence(Plugin& next,
                                             const fo4::env::Environment& env,
                                             const FormKey& key,
                                             bool persistent) {
  const auto* record = find_record(next, key);
  if (record == nullptr) return "reference is missing from the patch";
  const auto current = record->header.flags.value();
  if (((current & RecordFlags::persistent) != 0) == persistent) return std::nullopt;
  const auto wanted = persistent ? (current | RecordFlags::persistent) : (current & ~RecordFlags::persistent);
  auto status = fo4::set_record_flags(next, key, wanted);
  if (status == RecordFlagStatus::target_cell_missing) {
    detail::ensure_persistence_target_cell(next, env, key, persistent);
    status = fo4::set_record_flags(next, key, wanted);
  }
  if (status == RecordFlagStatus::target_cell_missing) return "the cell that would hold the reference is not available";
  if (status == RecordFlagStatus::changed || status == RecordFlagStatus::unchanged) return std::nullopt;
  return "persistence cannot be changed on this record";
}

}  // namespace

BatchTargets collect_batch_targets(const fo4::env::Environment& env, const BatchSelection& selection) {
  BatchTargets out;
  if (selection.scope == BatchScope::references) {
    std::unordered_set<FormKey> seen;
    for (const auto& key : selection.references) {
      if (out.references.size() > k_batch_target_limit) break;
      const auto* winner = env.winner(key);
      if (!live_placed(winner) || !seen.insert(key).second) continue;
      if (selection.match_base && base_of(env, *winner) != selection.match_base) continue;
      out.references.push_back(key);
    }
    out.cells = out.references.empty() ? 0 : 1;
    return out;
  }
  if (selection.scope == BatchScope::cell) {
    const auto* cell = env.winner(selection.cell);
    if (cell != nullptr) add_cell_targets(env, *cell, selection, out);
    return out;
  }
  if (!selection.match_base) throw PlacedReferenceError("searching every loaded cell requires a base object to match");
  for (const auto* cell : env.interior_cells()) add_cell_targets(env, *cell, selection, out);
  for (const auto* world : env.winners_of(Signature::from_string("WRLD"))) {
    if (out.references.size() > k_batch_target_limit) break;
    const auto key = world->record->form_key;
    if (const auto* top = env.worldspace_top_cell(key)) add_cell_targets(env, *top, selection, out);
    for (const auto* cell : env.worldspace_cells(key)) add_cell_targets(env, *cell, selection, out);
  }
  return out;
}

BatchResult apply_placed_batch(Plugin& patch,
                               const fo4::env::Environment& env,
                               std::span<const FormKey> references,
                               const BatchAction& action) {
  if (references.size() > k_batch_target_limit) throw PlacedReferenceError("too many references for one batch");
  if (action.replace_base) {
    const auto* base = env.winner(*action.replace_base);
    if (base == nullptr || base->record == nullptr || base->record->header.flags.is_deleted()) {
      throw PlacedReferenceError("replacement base " + action.replace_base->to_string() + " is not in the load order");
    }
    if (!is_placeable_base(base->record->header.signature)) {
      throw PlacedReferenceError("replacement base " + action.replace_base->to_string() + " cannot be placed");
    }
  }
  if (action.layer && action.layer->has_value()) {
    const auto* layer = env.winner(**action.layer);
    if (layer == nullptr || layer->record == nullptr || layer->record->header.flags.is_deleted() ||
        layer->record->header.signature != Signature::from_string("LAYR")) {
      throw PlacedReferenceError((*action.layer)->to_string() + " is not a LAYR record");
    }
  }
  const std::optional<EnableParentEdit>* parent_edit =
      action.enable_parent && action.enable_parent->has_value() ? &*action.enable_parent : nullptr;
  if (parent_edit != nullptr && (*parent_edit)->parent) {
    if (!live_placed(env.winner(*(*parent_edit)->parent))) {
      throw PlacedReferenceError("enable parent " + (*parent_edit)->parent->to_string() + " is not a placed reference");
    }
  }

  auto next = patch;
  assign_record_form_keys(next);
  BatchResult result;
  const auto base_signature = action.replace_base ? env.winner(*action.replace_base)->record->header.signature
                                                  : Signature{};
  for (const auto& key : references) {
    std::optional<Plugin> before;
    if (action.persistent || find_record(next, key) == nullptr) before = next;
    const auto ensured = ensure_reference_override(next, env, key);
    const auto skip = [&](const std::string& why) {
      result.skipped.push_back(key.to_string() + ": " + why);
      if (before) next = std::move(*before);
    };
    if (ensured.unavailable()) {
      skip(ensured.message);
      continue;
    }
    const auto* record = find_record(next, key);
    if (record == nullptr) {
      skip("reference is missing from the patch");
      continue;
    }
    if (action.replace_base) {
      const bool actor = record->header.signature == Signature::from_string("ACHR");
      if (actor != (base_signature == Signature::from_string("NPC_"))) {
        skip(actor ? "an actor reference needs an NPC_ base" : "only an actor reference takes an NPC_ base");
        continue;
      }
    }
    if (parent_edit != nullptr && (*parent_edit)->parent == key) {
      skip("a reference cannot be its own enable parent");
      continue;
    }
    if (action.persistent) {
      if (const auto why = apply_persistence(next, env, key, *action.persistent)) {
        skip(*why);
        continue;
      }
    }
    if (action.replace_base) set_placed_reference_base(next, key, *action.replace_base);
    if (parent_edit != nullptr) {
      set_placed_reference_enable_parent(next, key, (*parent_edit)->parent, (*parent_edit)->flags);
    } else if (action.enable_parent) {
      set_placed_reference_enable_parent(next, key, std::nullopt, 0);
    }
    if (action.layer) set_placed_reference_layer(next, key, *action.layer);
    ++result.changed;
  }
  next.original_range.clear();
  patch = std::move(next);
  return result;
}

}  // namespace fo4::forms
