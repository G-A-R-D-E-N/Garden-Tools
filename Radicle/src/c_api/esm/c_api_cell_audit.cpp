#include "c_api_forms_internal.hpp"
#include "fo4/c_api_cell_edit.h"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/placed_reference.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <string>

namespace {

using namespace radicle_c_forms_detail;
using nlohmann::json;

constexpr size_t k_default_rows = 500;
constexpr size_t k_max_rows = 5000;

json audit_json(const fo4::forms::CellAudit& audit, size_t limit) {
  json cells = json::array();
  size_t duplicate_total = 0;
  size_t shown = 0;
  for (const auto& plan : audit.duplicates) {
    json entries = json::array();
    for (const auto& entry : plan.entries) {
      ++duplicate_total;
      if (shown >= limit) continue;
      ++shown;
      entries.push_back({{"formKey", entry.reference.to_string()},
                         {"keptFormKey", entry.kept.to_string()},
                         {"reason", entry.reason == fo4::forms::CleanupReason::duplicate ? "duplicate" : "duplicateOfSpecial"}});
    }
    if (!entries.empty()) cells.push_back({{"cell", plan.cell.to_string()}, {"entries", entries}});
  }
  json identical = json::array();
  for (const auto& item : audit.identical) {
    if (identical.size() >= limit) break;
    identical.push_back({{"formKey", item.key.to_string()},
                         {"type", item.signature.to_string()},
                         {"previousPlugin", std::string(item.previous.filename())}});
  }
  return {{"counts", {{"duplicates", duplicate_total}, {"identicalOverrides", audit.identical.size()}, {"deletedReferences", audit.deleted_references}}},
          {"duplicates", cells},
          {"identicalOverrides", identical},
          {"truncated", duplicate_total > limit || audit.identical.size() > limit}};
}

bool audit_for(const radicle_env* env, const fo4::Plugin& plugin, int32_t has_cell, radicle_form_key cell, int32_t by_model,
               fo4::forms::CellAudit& audit, radicle_status& status) {
  std::optional<fo4::FormKey> only;
  if (has_cell != 0) {
    only = to_form_key(cell);
    if (!only) {
      status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid CELL key is required");
      return false;
    }
  }
  const auto index = env->value.find_plugin(plugin.key.filename());
  if (!index) {
    status = fail(RADICLE_STATUS_NOT_FOUND, "the plugin is not in the environment");
    return false;
  }
  audit = fo4::forms::audit_plugin_cells(env->value, *index, by_model != 0, only);
  return true;
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_audit_cells(const radicle_plugin* plugin, const radicle_env* env, int32_t has_cell,
                                          radicle_form_key cell, int32_t by_model, size_t row_limit, char** out_audit_json) {
  clear_error();
  if (out_audit_json != nullptr) *out_audit_json = nullptr;
  if (!all_present(plugin, env, out_audit_json)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, env and out_audit_json are required");
  return guarded("unknown exception while auditing cells", [&] {
    fo4::forms::CellAudit audit;
    radicle_status status = RADICLE_STATUS_OK;
    if (!audit_for(env, plugin->value, has_cell, cell, by_model, audit, status)) return status;
    return copy_out_string(audit_json(audit, row_limit == 0 ? k_default_rows : std::min(row_limit, k_max_rows)).dump(), out_audit_json);
  });
}

radicle_status radicle_plugin_apply_cell_audit(radicle_plugin* patch, const radicle_env* env, int32_t has_cell,
                                               radicle_form_key cell, int32_t by_model, size_t* out_duplicates,
                                               size_t* out_identical) {
  clear_error();
  if (out_duplicates != nullptr) *out_duplicates = 0;
  if (out_identical != nullptr) *out_identical = 0;
  if (!all_present(patch, env, out_duplicates, out_identical)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, out_duplicates and out_identical are required");
  }
  return guarded("unknown exception while applying a cell audit", [&] {
    fo4::forms::CellAudit audit;
    radicle_status status = RADICLE_STATUS_OK;
    if (!audit_for(env, patch->value, has_cell, cell, by_model, audit, status)) return status;
    auto work = patch->value;
    const auto result = fo4::forms::apply_cell_audit(work, env->value, audit);
    if (result.status != fo4::forms::CleanupApplyStatus::applied) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the cell audit was refused and nothing changed: a duplicate could not be removed, or the plugin changed after the environment was loaded");
    }
    if (result.duplicates + result.identical != 0) patch->value = std::move(work);
    *out_duplicates = result.duplicates;
    *out_identical = result.identical;
    return RADICLE_STATUS_OK;
  });
}

}  // extern "C"
