#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/plugin/maintenance.hpp"

#include <cstddef>
#include <optional>
#include <vector>

namespace fo4::forms {

struct CellAudit {
  std::vector<CleanupPlan> duplicates;
  std::vector<IdenticalToMaster> identical;
  // Constraint: deleted references are counted only; clean_deleted_records stays the one rule that undeletes them.
  std::size_t deleted_references{0};
};

// Requires an environment that holds the plugin; only_cell narrows every list to one cell.
CellAudit audit_plugin_cells(const fo4::env::Environment& env, std::size_t plugin, bool by_model,
                             const std::optional<FormKey>& only_cell = std::nullopt);

struct CellAuditApply {
  CleanupApplyStatus status{CleanupApplyStatus::refused};
  std::size_t duplicates{0};
  std::size_t identical{0};
};

// Constraint: the plugin is replaced only when every step succeeds; a refusal leaves it untouched.
CellAuditApply apply_cell_audit(Plugin& plugin, const fo4::env::Environment& env, const CellAudit& audit);

}  // namespace fo4::forms
