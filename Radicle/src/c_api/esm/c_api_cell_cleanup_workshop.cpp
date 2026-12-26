#include "c_api_forms_internal.hpp"
#include "fo4/c_api_cell_edit.h"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/placed_reference.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <string>

namespace {

using namespace radicle_c_forms_detail;
using nlohmann::json;

constexpr const char* k_primitive_keyword = "WorkshopLinkedPrimitive";
constexpr const char* k_default_primitive_base = "DefaultEmptyTrigger";
constexpr std::array<const char*, 4> k_recommended_keywords{"WorkshopLinkCenter", "WorkshopLinkSpawn",
                                                            "WorkshopLinkSandbox", "WorkshopLinkContainer"};

json key_by_editor_id(const fo4::env::Environment& env, const char* editor_id, const char* signature) {
  const auto* found = env.find_by_editor_id(editor_id, fo4::Signature::from_string(signature));
  if (found == nullptr || found->record == nullptr) return nullptr;
  return found->record->form_key.to_string();
}

std::string reason_text(fo4::forms::CleanupReason reason) {
  if (reason == fo4::forms::CleanupReason::duplicate) return "duplicate";
  if (reason == fo4::forms::CleanupReason::duplicate_of_special) return "duplicateOfSpecial";
  return "excess";
}

json plan_json(const fo4::forms::CleanupPlan& plan, radicle_cleanup_mode mode) {
  json entries = json::array();
  std::size_t duplicates = 0;
  std::size_t specials = 0;
  std::size_t excess = 0;
  for (const auto& entry : plan.entries) {
    if (entry.reason == fo4::forms::CleanupReason::duplicate) {
      ++duplicates;
    } else if (entry.reason == fo4::forms::CleanupReason::duplicate_of_special) {
      ++specials;
    } else {
      ++excess;
    }
    entries.push_back({{"formKey", entry.reference.to_string()},
                       {"keptFormKey", entry.reason == fo4::forms::CleanupReason::excess ? json(nullptr) : json(entry.kept.to_string())},
                       {"reason", reason_text(entry.reason)}});
  }
  return {{"cell", plan.cell.to_string()},
          {"mode", mode == RADICLE_CLEANUP_MODE_DEDUPE ? "dedupe" : "excess"},
          {"entries", entries},
          {"counts", {{"total", plan.entries.size()}, {"duplicate", duplicates}, {"duplicateOfSpecial", specials}, {"excess", excess}}}};
}

bool plan_for(const radicle_env* env, radicle_form_key cell, const radicle_cleanup_options& options,
              fo4::forms::CleanupPlan& plan, radicle_status& status) {
  const auto mode = options.mode;
  if (mode == RADICLE_CLEANUP_MODE_EXCESS && options.has_max_count == 0) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "excess cleanup requires max_count");
    return false;
  }
  const auto key = to_form_key(cell);
  if (!key) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid CELL key is required");
    return false;
  }
  if (mode != RADICLE_CLEANUP_MODE_DEDUPE && mode != RADICLE_CLEANUP_MODE_EXCESS) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "the cleanup mode is unknown");
    return false;
  }
  plan = fo4::forms::plan_cell_cleanup(env->value, *key,
                                       mode == RADICLE_CLEANUP_MODE_DEDUPE ? fo4::forms::CleanupMode::dedupe
                                                                           : fo4::forms::CleanupMode::excess,
                                       options.has_max_count != 0 ? options.max_count : 0, options.by_model != 0);
  switch (plan.status) {
    case fo4::forms::CleanupPlanStatus::planned:
      return true;
    case fo4::forms::CleanupPlanStatus::cell_missing:
      status = fail(RADICLE_STATUS_NOT_FOUND, "no CELL with that key");
      return false;
    case fo4::forms::CleanupPlanStatus::cell_deleted:
      status = fail(RADICLE_STATUS_NOT_FOUND, "the CELL is deleted");
      return false;
    case fo4::forms::CleanupPlanStatus::not_a_cell:
      status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "the key does not name a CELL");
      return false;
  }
  status = fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown cleanup plan status");
  return false;
}

bool workshop_setup(const radicle_workshop_setup* setup, fo4::forms::WorkshopSetup& out) {
  const auto workbench = to_form_key(setup->workbench);
  const auto keyword = to_form_key(setup->primitive_keyword);
  if (!workbench || !keyword) return false;
  out.workbench = *workbench;
  out.primitive_keyword = *keyword;
  const auto optional_key = [](int32_t has, radicle_form_key key, std::optional<fo4::FormKey>& target) {
    if (has == 0) return true;
    target = to_form_key(key);
    return target.has_value();
  };
  if (!optional_key(setup->has_primitive, setup->primitive, out.primitive) ||
      !optional_key(setup->has_location, setup->location, out.location) ||
      !optional_key(setup->has_primitive_base, setup->primitive_base, out.primitive_base)) {
    return false;
  }
  if (setup->has_primitive_size != 0) {
    for (size_t axis = 0; axis < 3; ++axis) {
      if (!(setup->primitive_size[axis] > 0.0f) || !std::isfinite(setup->primitive_size[axis])) return false;
      out.primitive_size[axis] = setup->primitive_size[axis];
    }
  }
  return true;
}

json workshop_json(const fo4::forms::WorkshopReport& report) {
  json issues = json::array();
  for (const auto& issue : report.issues) {
    issues.push_back({{"code", issue.code}, {"message", issue.message}, {"fixable", issue.fixable}, {"fixed", issue.fixed}});
  }
  return {{"issues", issues},
          {"linkedPrimitive", report.linked_primitive ? json(report.linked_primitive->to_string()) : json(nullptr)},
          {"location", report.location ? json(report.location->to_string()) : json(nullptr)}};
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

}  // namespace

static_assert(static_cast<int>(fo4::forms::CleanupMode::excess) == RADICLE_CLEANUP_MODE_EXCESS);

extern "C" {

radicle_status radicle_env_plan_cell_cleanup(const radicle_env* env, radicle_form_key cell,
                                             const radicle_cleanup_options* options, char** out_plan_json) {
  clear_error();
  if (out_plan_json != nullptr) *out_plan_json = nullptr;
  if (!all_present(env, options, out_plan_json)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, options and out_plan_json are required");
  }
  return cell_guarded("unknown exception while planning a cell cleanup", [&] {
    fo4::forms::CleanupPlan plan;
    radicle_status status = RADICLE_STATUS_OK;
    if (!plan_for(env, cell, *options, plan, status)) return status;
    return copy_out_string(plan_json(plan, options->mode).dump(), out_plan_json);
  });
}

radicle_status radicle_plugin_apply_cell_cleanup(radicle_plugin* patch, const radicle_env* env, radicle_form_key cell,
                                                 const radicle_cleanup_options* options, size_t* out_deleted) {
  clear_error();
  if (out_deleted != nullptr) *out_deleted = 0;
  if (!all_present(patch, env, options, out_deleted)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, options and out_deleted are required");
  }
  return cell_guarded("unknown exception while applying a cell cleanup", [&] {
    fo4::forms::CleanupPlan plan;
    radicle_status status = RADICLE_STATUS_OK;
    if (!plan_for(env, cell, *options, plan, status)) return status;
    auto work = patch->value;
    const auto result = fo4::forms::apply_cell_cleanup(work, env->value, plan);
    if (result.status != fo4::forms::CleanupApplyStatus::applied) {
      for (size_t i = 0; i < result.entry_status.size() && i < plan.entries.size(); ++i) {
        const auto key = plan.entries[i].reference.to_string();
        if (result.entry_status[i] == fo4::forms::DeleteStatus::referenced) {
          return fail(RADICLE_STATUS_INVALID_ARGUMENT, (key + " is referenced by other records and cannot be deleted").c_str());
        }
        if (result.entry_status[i] == fo4::forms::DeleteStatus::reference_missing) {
          return fail(RADICLE_STATUS_NOT_FOUND, ("placed reference is not present: " + key).c_str());
        }
      }
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the cell cleanup was refused");
    }
    patch->value = std::move(work);
    *out_deleted = plan.entries.size();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_env_workshop_context(const radicle_env* env, int32_t has_location, radicle_form_key location,
                                            char** out_context_json) {
  clear_error();
  if (out_context_json != nullptr) *out_context_json = nullptr;
  if (!all_present(env, out_context_json)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_context_json are required");
  return cell_guarded("unknown exception while reading the workshop context", [&] {
    const auto keyword = key_by_editor_id(env->value, k_primitive_keyword, "KYWD");
    if (keyword.is_null()) {
      return fail(RADICLE_STATUS_NOT_FOUND, "The required keyword WorkshopLinkedPrimitive is not in the load order");
    }
    if (has_location != 0) {
      const auto key = to_form_key(location);
      if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid location key is required");
      const auto* winner = env->value.winner(*key);
      if (winner == nullptr || winner->record == nullptr ||
          winner->record->header.signature != fo4::Signature::from_string("LCTN")) {
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, (key->to_string() + " is not a LCTN record").c_str());
      }
    }
    json keywords = json::array();
    keywords.push_back({{"name", k_primitive_keyword}, {"required", true}, {"found", true}});
    for (const auto* name : k_recommended_keywords) {
      keywords.push_back({{"name", name}, {"required", false}, {"found", !key_by_editor_id(env->value, name, "KYWD").is_null()}});
    }
    const json out{{"keywords", keywords},
                   {"primitiveKeyword", keyword},
                   {"primitiveBase", key_by_editor_id(env->value, k_default_primitive_base, "ACTI")}};
    return copy_out_string(out.dump(), out_context_json);
  });
}

radicle_status radicle_env_validate_workshop_setup(const radicle_env* env, const radicle_workshop_setup* setup,
                                                   char** out_report_json) {
  clear_error();
  if (out_report_json != nullptr) *out_report_json = nullptr;
  if (!all_present(env, setup, out_report_json)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, setup and out_report_json are required");
  return cell_guarded("unknown exception while validating a workshop setup", [&] {
    fo4::forms::WorkshopSetup native;
    if (!workshop_setup(setup, native)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the workshop setup holds an invalid key or size");
    if (env->value.winner(native.workbench) == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "no workbench with that key");
    return copy_out_string(workshop_json(fo4::forms::validate_workshop_setup(env->value, native)).dump(), out_report_json);
  });
}

radicle_status radicle_plugin_apply_workshop_setup(radicle_plugin* patch, const radicle_env* env,
                                                   const radicle_workshop_setup* setup, char** out_report_json) {
  clear_error();
  if (out_report_json != nullptr) *out_report_json = nullptr;
  if (!all_present(patch, env, setup, out_report_json)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, setup and out_report_json are required");
  }
  return cell_guarded("unknown exception while applying a workshop setup", [&] {
    fo4::forms::WorkshopSetup native;
    if (!workshop_setup(setup, native)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the workshop setup holds an invalid key or size");
    if (env->value.winner(native.workbench) == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "no workbench with that key");
    auto work = patch->value;
    const auto report = fo4::forms::apply_workshop_setup(work, env->value, native);
    const auto status = copy_out_string(workshop_json(report).dump(), out_report_json);
    if (status == RADICLE_STATUS_OK) patch->value = std::move(work);
    return status;
  });
}

}  // extern "C"
