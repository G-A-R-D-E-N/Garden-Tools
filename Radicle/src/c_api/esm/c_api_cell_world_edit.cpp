#include "c_api_forms_internal.hpp"
#include "fo4/c_api_cell_edit.h"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/forms/placed_reference_batch.hpp"
#include "fo4/forms/settlement_blueprint.hpp"
#include "fo4/schema/formlink_lists.hpp"

#include <nlohmann/json.hpp>

#include <new>

#include <cmath>
#include <map>
#include <set>

namespace {

using namespace radicle_c_forms_detail;

std::optional<std::vector<fo4::FormKey>> to_form_keys(const radicle_form_key* keys, size_t count) {
  std::vector<fo4::FormKey> out;
  out.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    const auto key = to_form_key(keys[i]);
    if (!key) return std::nullopt;
    out.push_back(*key);
  }
  return out;
}

radicle_status paste_refusal(fo4::forms::PasteStatus status) {
  switch (status) {
    case fo4::forms::PasteStatus::pasted:
      return RADICLE_STATUS_OK;
    case fo4::forms::PasteStatus::reference_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "no placed reference with that key");
    case fo4::forms::PasteStatus::reference_deleted:
      return fail(RADICLE_STATUS_NOT_FOUND, "the placed reference is deleted");
    case fo4::forms::PasteStatus::unsupported_signature:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the reference signature cannot be pasted");
    case fo4::forms::PasteStatus::target_cell_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "the target CELL is missing or deleted");
    case fo4::forms::PasteStatus::outside_worldspace:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the position falls outside the worldspace grid");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown paste status");
}

template <class Fn>
radicle_status cell_guarded(const char* what, Fn&& fn) {
  return guarded(what, [&] {
    try {
      return fn();
    } catch (const fo4::forms::CellError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::forms::PlacedReferenceError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

std::optional<fo4::FormKey> place_into(fo4::Plugin& work, const fo4::env::Environment& env, const fo4::FormKey& cell,
                                        const fo4::FormKey& base, const fo4::forms::PositionRotation& transform,
                                        bool persistent, bool initially_disabled, std::optional<float> scale,
                                        const char* editor_id, radicle_status& status) {
  fo4::Signature base_signature{};
  if (const auto* local = fo4::find_record(work, base)) {
    base_signature = local->header.signature;
  } else if (const auto* winner = env.winner(base)) {
    base_signature = winner->record->header.signature;
  } else {
    status = fail(RADICLE_STATUS_NOT_FOUND, "no base record with that key");
    return std::nullopt;
  }
  if (!fo4::schema::is_sig_base_object(base_signature)) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "the base record type cannot be placed");
    return std::nullopt;
  }
  if (fo4::find_record(work, cell) == nullptr) {
    const auto* winner = env.winner(cell);
    if (winner == nullptr) {
      status = fail(RADICLE_STATUS_NOT_FOUND, "no CELL with that key");
      return std::nullopt;
    }
    if (fo4::forms::copy_cell_as_override(work, env.plugin(winner->plugin), cell) != fo4::forms::CellOverrideStatus::inserted) {
      status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "the key does not name a CELL that can be overridden");
      return std::nullopt;
    }
  }
  fo4::forms::PlacedReferenceCreation creation;
  creation.cell = cell;
  creation.base = base;
  creation.transform = transform;
  creation.persistent = persistent;
  creation.initially_disabled = initially_disabled;
  creation.kind = base_signature == fo4::sig_npc_ ? fo4::forms::PlacedReferenceKind::npc : fo4::forms::PlacedReferenceKind::object;
  creation.cell_is_override = cell.owner() != work.key;
  const auto key = fo4::forms::create_placed_reference(work, creation);
  if (scale && !fo4::forms::set_placed_reference_scale(work, key, *scale)) {
    status = fail(RADICLE_STATUS_INTERNAL_ERROR, "the new reference could not take its scale");
    return std::nullopt;
  }
  if (editor_id != nullptr && *editor_id != '\0' && !fo4::forms::set_placed_reference_editor_id(work, key, editor_id)) {
    status = fail(RADICLE_STATUS_INTERNAL_ERROR, "the new reference could not take its editor ID");
    return std::nullopt;
  }
  return key;
}

constexpr size_t k_blueprint_listed_rows = 500;

radicle_status blueprint_plan(const radicle_env& env, const char* path, int32_t has_cell, radicle_form_key cell,
                              fo4::forms::SettlementBlueprint& blueprint, fo4::forms::BlueprintPlan& plan) {
  try {
    blueprint = fo4::forms::read_settlement_blueprint(utf8_path(path));
  } catch (const fo4::forms::BlueprintError& error) {
    return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
  }
  std::optional<fo4::FormKey> key;
  if (has_cell != 0) {
    key = to_form_key(cell);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid CELL key is required");
  } else {
    key = fo4::forms::blueprint_header_cell(env.value, blueprint);
  }
  const auto* winner = key ? env.value.winner(*key) : nullptr;
  if (winner == nullptr || winner->record->header.signature != fo4::sig_cell || winner->record->header.flags.is_deleted()) {
    return fail(RADICLE_STATUS_NOT_FOUND, has_cell != 0 ? "no CELL with that key" : "the blueprint cell is not loaded; pass a cell");
  }
  plan = fo4::forms::plan_settlement_blueprint(env.value, blueprint, *key, [](std::string_view signature) {
    return fo4::schema::is_sig_base_object(fo4::Signature::from_string(signature));
  });
  return RADICLE_STATUS_OK;
}

nlohmann::json blueprint_report(const fo4::forms::SettlementBlueprint& blueprint, const fo4::forms::BlueprintPlan& plan) {
  using nlohmann::json;
  const auto vector = [](float x, float y, float z) { return json{{"x", x}, {"y", y}, {"z", z}}; };
  std::map<std::string, size_t> by_reason;
  for (const auto& skipped : plan.skipped) ++by_reason[std::string(fo4::forms::blueprint_skip_reason_name(skipped.reason))];
  std::set<std::string> base_owners;
  for (const auto& placement : plan.placements) base_owners.emplace(placement.base.owner().filename());
  json report{{"settlementName", blueprint.settlement_name},
              {"cellFormKey", plan.cell.to_string()},
              {"interior", plan.interior},
              {"itemCount", blueprint.items.size()},
              {"placeCount", plan.placements.size()},
              {"skippedCount", plan.skipped.size()},
              {"skippedByReason", by_reason},
              {"baseOwners", base_owners},
              {"connectedObjectsSkipped", plan.connected_objects_skipped},
              {"extraDataSkipped", plan.extra_data_skipped},
              {"placements", json::array()},
              {"skipped", json::array()},
              {"listTruncated", plan.placements.size() > k_blueprint_listed_rows || plan.skipped.size() > k_blueprint_listed_rows}};
  for (size_t i = 0; i < std::min(plan.placements.size(), k_blueprint_listed_rows); ++i) {
    const auto& placement = plan.placements[i];
    json row{{"index", placement.index},
             {"name", placement.name},
             {"baseFormKey", placement.base.to_string()},
             {"cellFormKey", placement.cell.to_string()},
             {"position", vector(placement.transform.x, placement.transform.y, placement.transform.z)},
             {"rotationRadians", vector(placement.transform.rx, placement.transform.ry, placement.transform.rz)}};
    if (placement.scale) row["scale"] = *placement.scale;
    report["placements"].push_back(std::move(row));
  }
  for (size_t i = 0; i < std::min(plan.skipped.size(), k_blueprint_listed_rows); ++i) {
    const auto& skipped = plan.skipped[i];
    report["skipped"].push_back({{"index", skipped.index},
                                 {"name", skipped.name},
                                 {"pluginName", skipped.plugin_name},
                                 {"formId", skipped.form_id},
                                 {"reason", std::string(fo4::forms::blueprint_skip_reason_name(skipped.reason))}});
  }
  return report;
}

}  // namespace

static_assert(static_cast<int>(fo4::forms::PasteStatus::outside_worldspace) == RADICLE_PASTE_OUTSIDE_WORLDSPACE);
static_assert(static_cast<int>(fo4::forms::BatchScope::loaded) == RADICLE_BATCH_SCOPE_LOADED);

extern "C" {

radicle_status radicle_plugin_paste_placed_references(radicle_plugin* patch, const radicle_env* env,
                                                      radicle_form_key target_cell, const radicle_paste_item* items,
                                                      size_t count, radicle_paste_status* out_status,
                                                      size_t* out_failed_index, radicle_form_key** out_new_references) try {
  clear_error();
  if (out_new_references != nullptr) *out_new_references = nullptr;
  if (out_failed_index != nullptr) *out_failed_index = 0;
  if (out_status != nullptr) *out_status = RADICLE_PASTE_REFERENCE_MISSING;
  if (!all_present(patch, env, out_status, out_failed_index, out_new_references) || (items == nullptr && count != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, items, out_status, out_failed_index and out_new_references are required");
  }
  const auto cell = to_form_key(target_cell);
  if (!cell) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid target CELL key is required");
  return cell_guarded("unknown exception while pasting placed references", [&] {
    auto work = patch->value;
    std::vector<fo4::FormKey> pasted;
    pasted.reserve(count);
    for (size_t i = 0; i < count; ++i) {
      const auto reference = to_form_key(items[i].reference);
      if (!reference) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid reference key is required");
      const auto result = fo4::forms::paste_placed_reference(
          work, env->value, *reference,
          {.target_cell = *cell,
           .transform = {items[i].position[0], items[i].position[1], items[i].position[2], items[i].rotation[0],
                         items[i].rotation[1], items[i].rotation[2]}});
      if (result.status != fo4::forms::PasteStatus::pasted) {
        *out_status = static_cast<radicle_paste_status>(result.status);
        *out_failed_index = i;
        return paste_refusal(result.status);
      }
      pasted.push_back(result.new_reference);
    }
    auto* keys = static_cast<radicle_form_key*>(std::malloc((count == 0 ? 1 : count) * sizeof(radicle_form_key)));
    if (keys == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate pasted reference keys");
    const char* owner = patch->value.key.filename().data();
    for (size_t i = 0; i < count; ++i) keys[i] = {owner, pasted[i].local().value()};
    patch->value = std::move(work);
    *out_status = RADICLE_PASTE_PASTED;
    *out_new_references = keys;
    return RADICLE_STATUS_OK;
  });
} catch (const std::bad_alloc&) {
  return fail(RADICLE_STATUS_OUT_OF_MEMORY, "out of memory");
}

radicle_status radicle_env_collect_batch_targets(const radicle_env* env, const radicle_batch_selection* selection,
                                                 radicle_form_key** out_references, size_t* out_count,
                                                 size_t* out_cells) {
  clear_error();
  if (out_references != nullptr) *out_references = nullptr;
  if (out_count != nullptr) *out_count = 0;
  if (out_cells != nullptr) *out_cells = 0;
  if (!all_present(env, selection, out_references, out_count, out_cells) ||
      (selection->references == nullptr && selection->reference_count != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, selection and every out parameter are required");
  }
  if (selection->scope < RADICLE_BATCH_SCOPE_REFERENCES || selection->scope > RADICLE_BATCH_SCOPE_LOADED) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the batch scope is unknown");
  }
  return cell_guarded("unknown exception while collecting batch targets", [&] {
    fo4::forms::BatchSelection native;
    native.scope = static_cast<fo4::forms::BatchScope>(selection->scope);
    if (native.scope == fo4::forms::BatchScope::references) {
      auto keys = to_form_keys(selection->references, selection->reference_count);
      if (!keys) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid reference key is required");
      native.references = std::move(*keys);
    } else if (native.scope == fo4::forms::BatchScope::cell) {
      const auto cell = to_form_key(selection->cell);
      if (!cell) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid CELL key is required");
      native.cell = *cell;
    }
    if (selection->has_match_base != 0) {
      native.match_base = to_form_key(selection->match_base);
      if (!native.match_base) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid match_base key is required");
    } else if (native.scope == fo4::forms::BatchScope::loaded) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the loaded scope needs match_base");
    }
    const auto targets = fo4::forms::collect_batch_targets(env->value, native);
    auto* keys = static_cast<radicle_form_key*>(
        std::malloc((targets.references.empty() ? 1 : targets.references.size()) * sizeof(radicle_form_key)));
    if (keys == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate batch target keys");
    try {
      for (size_t i = 0; i < targets.references.size(); ++i) keys[i] = to_c_key(*env, targets.references[i]);
    } catch (...) {
      std::free(keys);
      throw;
    }
    *out_references = keys;
    *out_count = targets.references.size();
    *out_cells = targets.cells;
    return RADICLE_STATUS_OK;
  });
}

size_t radicle_batch_target_limit(void) { return fo4::forms::k_batch_target_limit; }

radicle_status radicle_plugin_apply_placed_batch(radicle_plugin* patch, const radicle_env* env,
                                                 const radicle_form_key* references, size_t count,
                                                 const radicle_batch_action* action, size_t* out_changed,
                                                 char*** out_skipped, size_t* out_skipped_count) try {
  clear_error();
  if (out_changed != nullptr) *out_changed = 0;
  if (out_skipped != nullptr) *out_skipped = nullptr;
  if (out_skipped_count != nullptr) *out_skipped_count = 0;
  if (!all_present(patch, env, action, out_changed, out_skipped, out_skipped_count) ||
      (references == nullptr && count != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, references, action and every out parameter are required");
  }
  if (count > fo4::forms::k_batch_target_limit) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a batch holds at most 2000 references");
  }
  const auto keys = to_form_keys(references, count);
  if (!keys) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid reference key is required");
  fo4::forms::BatchAction native;
  const auto link = [](radicle_form_key key, std::optional<fo4::FormKey>& out) {
    out.reset();
    if (key.plugin == nullptr) return true;
    out = to_form_key(key);
    return out.has_value();
  };
  if (action->has_replace_base != 0) {
    native.replace_base = to_form_key(action->replace_base);
    if (!native.replace_base) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid replace_base key is required");
  }
  if (action->has_enable_parent != 0) {
    fo4::forms::EnableParentEdit parent;
    if (!link(action->enable_parent, parent.parent)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the enable parent key is invalid");
    parent.flags = action->enable_parent_flags;
    if (parent.parent) native.enable_parent.emplace(parent);
    else native.enable_parent.emplace(std::nullopt);
  }
  if (action->has_layer != 0) {
    std::optional<fo4::FormKey> layer;
    if (!link(action->layer, layer)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the layer key is invalid");
    native.layer.emplace(layer);
  }
  if (action->has_persistent != 0) native.persistent = action->persistent != 0;
  return cell_guarded("unknown exception while applying a placed reference batch", [&] {
    auto work = patch->value;
    const auto result = fo4::forms::apply_placed_batch(work, env->value, *keys, native);
    if (const auto status = copy_strings(result.skipped, out_skipped, out_skipped_count); status != RADICLE_STATUS_OK) {
      return status;
    }
    patch->value = std::move(work);
    *out_changed = result.changed;
    return RADICLE_STATUS_OK;
  });
} catch (const std::bad_alloc&) {
  return fail(RADICLE_STATUS_OUT_OF_MEMORY, "out of memory");
}

radicle_status radicle_plugin_duplicate_interior_cell(radicle_plugin* patch, const radicle_env* env,
                                                      radicle_form_key cell, const char* editor_id,
                                                      radicle_cell_duplicate_result* out_result) try {
  clear_error();
  if (out_result != nullptr) *out_result = {{nullptr, 0}, 0, 0};
  const auto source = to_form_key(cell);
  if (!all_present(patch, env, editor_id, out_result) || !source) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, a valid CELL key, editor_id and out_result are required");
  }
  if (!text_representable(editor_id)) return bad_text();
  return cell_guarded("unknown exception while duplicating an interior cell", [&] {
    const auto result = fo4::forms::duplicate_interior_cell(patch->value, env->value, *source, editor_id);
    *out_result = {{patch->value.key.filename().data(), result.cell.local().value()}, result.references,
                   result.navmeshes_skipped};
    return RADICLE_STATUS_OK;
  });
} catch (const std::bad_alloc&) {
  return fail(RADICLE_STATUS_OUT_OF_MEMORY, "out of memory");
}

radicle_status radicle_plugin_create_worldspace(radicle_plugin* plugin, const char* editor_id,
                                                radicle_form_key* out_worldspace,
                                                radicle_form_key* out_persistent_cell) try {
  clear_error();
  if (out_worldspace != nullptr) *out_worldspace = {nullptr, 0};
  if (out_persistent_cell != nullptr) *out_persistent_cell = {nullptr, 0};
  if (!all_present(plugin, editor_id, out_worldspace, out_persistent_cell)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, editor_id and both out keys are required");
  }
  if (!text_representable(editor_id)) return bad_text();
  return cell_guarded("unknown exception while creating a worldspace", [&] {
    const auto result = fo4::forms::create_worldspace(plugin->value, editor_id);
    const char* owner = plugin->value.key.filename().data();
    *out_worldspace = {owner, result.worldspace.local().value()};
    *out_persistent_cell = {owner, result.persistent_cell.local().value()};
    return RADICLE_STATUS_OK;
  });
} catch (const std::bad_alloc&) {
  return fail(RADICLE_STATUS_OUT_OF_MEMORY, "out of memory");
}

radicle_status radicle_plugin_place_reference(radicle_plugin* patch, const radicle_env* env, radicle_form_key cell,
                                              radicle_form_key base, const float position[3], const float rotation[3],
                                              int32_t persistent, int32_t initially_disabled, int32_t has_scale,
                                              float scale, const char* editor_id, radicle_form_key* out_key) try {
  clear_error();
  if (out_key != nullptr) *out_key = {nullptr, 0};
  const auto cell_key = to_form_key(cell);
  const auto base_key = to_form_key(base);
  if (!all_present(patch, env, position, rotation, out_key) || !cell_key || !base_key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, valid cell and base keys, position, rotation and out_key are required");
  }
  for (size_t axis = 0; axis < 3; ++axis) {
    if (!std::isfinite(position[axis]) || !std::isfinite(rotation[axis])) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "position and rotation must be finite");
    }
  }
  if (has_scale != 0 && !(std::isfinite(scale) && scale > 0.0f)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "scale must be finite and positive");
  }
  if (editor_id != nullptr && !text_representable(editor_id)) return bad_text();
  return cell_guarded("unknown exception while placing a reference", [&] {
    auto work = patch->value;
    radicle_status status = RADICLE_STATUS_OK;
    const auto key = place_into(work, env->value, *cell_key, *base_key,
                                {position[0], position[1], position[2], rotation[0], rotation[1], rotation[2]},
                                persistent != 0, initially_disabled != 0,
                                has_scale != 0 ? std::optional<float>{scale} : std::nullopt, editor_id, status);
    if (!key) return status;
    patch->value = std::move(work);
    *out_key = {patch->value.key.filename().data(), key->local().value()};
    return RADICLE_STATUS_OK;
  });
} catch (const std::bad_alloc&) {
  return fail(RADICLE_STATUS_OUT_OF_MEMORY, "out of memory");
}

radicle_status radicle_env_plan_settlement_blueprint(const radicle_env* env, const char* blueprint_path, int32_t has_cell,
                                                     radicle_form_key cell, char** out_report_json) {
  clear_error();
  if (out_report_json != nullptr) *out_report_json = nullptr;
  if (!all_present(env, blueprint_path, out_report_json)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, blueprint_path and out_report_json are required");
  }
  return cell_guarded("unknown exception while planning a settlement blueprint", [&] {
    fo4::forms::SettlementBlueprint blueprint;
    fo4::forms::BlueprintPlan plan;
    const auto status = blueprint_plan(*env, blueprint_path, has_cell, cell, blueprint, plan);
    if (status != RADICLE_STATUS_OK) return status;
    return copy_out_string(blueprint_report(blueprint, plan).dump(), out_report_json);
  });
}

radicle_status radicle_plugin_apply_settlement_blueprint(radicle_plugin* patch, const radicle_env* env,
                                                         const char* blueprint_path, int32_t has_cell,
                                                         radicle_form_key cell, char** out_report_json) {
  clear_error();
  if (out_report_json != nullptr) *out_report_json = nullptr;
  if (!all_present(patch, env, blueprint_path, out_report_json)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, blueprint_path and out_report_json are required");
  }
  return cell_guarded("unknown exception while applying a settlement blueprint", [&] {
    fo4::forms::SettlementBlueprint blueprint;
    fo4::forms::BlueprintPlan plan;
    auto status = blueprint_plan(*env, blueprint_path, has_cell, cell, blueprint, plan);
    if (status != RADICLE_STATUS_OK) return status;
    if (plan.placements.empty()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "no blueprint item can be placed; plan it to see why");
    auto work = patch->value;
    for (const auto& placement : plan.placements) {
      if (!place_into(work, env->value, placement.cell, placement.base, placement.transform, false, false, placement.scale,
                      nullptr, status)) {
        return status;
      }
    }
    auto report = blueprint_report(blueprint, plan);
    report["created"] = plan.placements.size();
    status = copy_out_string(report.dump(), out_report_json);
    if (status == RADICLE_STATUS_OK) patch->value = std::move(work);
    return status;
  });
}

}  // extern "C"
