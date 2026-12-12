#include "fo4/forms/cell_audit.hpp"

#include "fo4/schema/form_link_mixed.hpp"

#include <set>
#include <utility>

namespace fo4::forms {
namespace {

const fo4::env::RecordRef* own_version(const fo4::env::Environment& env, const FormKey& key,
                                       std::size_t plugin) {
  for (const auto& version : env.versions(key)) {
    if (version.plugin == plugin) return &version;
  }
  return nullptr;
}

}  // namespace

CellAudit audit_plugin_cells(const fo4::env::Environment& env, std::size_t plugin, bool by_model,
                             const std::optional<FormKey>& only_cell) {
  CellAudit audit;
  std::set<FormKey> cells;
  for (const auto* ref : env.plugin_records(plugin)) {
    if (ref == nullptr || ref->record == nullptr) continue;
    if (!is_placed_reference_signature(ref->record->header.signature)) continue;
    const auto home = env.cell_of(*ref);
    if (!home || (only_cell && *home != *only_cell)) continue;
    cells.insert(*home);
    if (ref->record->header.flags.is_deleted()) ++audit.deleted_references;
  }

  std::vector<const Plugin*> load_order;
  for (std::size_t index = 0; index <= plugin; ++index) load_order.push_back(&env.plugin(index));
  std::set<FormKey> identical_keys;
  for (const auto& item : find_identical_to_master(load_order, plugin, 0, true)) {
    if (!is_placed_reference_signature(item.signature)) continue;
    const auto* own = own_version(env, item.key, plugin);
    const auto home = own == nullptr ? std::nullopt : env.cell_of(*own);
    if (!home || (only_cell && *home != *only_cell)) continue;
    identical_keys.insert(item.key);
    audit.identical.push_back(item);
  }

  for (const auto& cell : cells) {
    auto plan = plan_cell_cleanup(env, cell, CleanupMode::dedupe, 0, by_model);
    if (plan.status != CleanupPlanStatus::planned) continue;
    std::erase_if(plan.entries, [&](const CleanupEntry& entry) {
      const auto* winner = env.winner(entry.reference);
      return winner == nullptr || winner->plugin != plugin || identical_keys.contains(entry.reference);
    });
    if (!plan.entries.empty()) audit.duplicates.push_back(std::move(plan));
  }
  return audit;
}

CellAuditApply apply_cell_audit(Plugin& plugin, const fo4::env::Environment& env, const CellAudit& audit) {
  CellAuditApply result;
  auto next = plugin;
  for (const auto& plan : audit.duplicates) {
    if (apply_cell_cleanup(next, env, plan).status != CleanupApplyStatus::applied) return result;
    result.duplicates += plan.entries.size();
  }
  std::vector<FormKey> keys;
  for (const auto& item : audit.identical) keys.push_back(item.key);
  if (!keys.empty()) result.identical = remove_records(next, keys);
  if (result.duplicates + result.identical != 0) {
    next.original_range.clear();
    plugin = std::move(next);
  }
  result.status = CleanupApplyStatus::applied;
  return result;
}

}  // namespace fo4::forms
