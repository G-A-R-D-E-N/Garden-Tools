#include "fo4/forms/cell_edit.hpp"

#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/form_link_mixed.hpp"

#include <set>
#include <utility>

namespace fo4::identical {
bool same_record(const Record& left, const Record& right, bool exact);
}

namespace fo4::forms {
namespace {

const fo4::env::RecordRef* own_version(const fo4::env::Environment& env, const FormKey& key,
                                       std::size_t plugin) {
  for (const auto& version : env.versions(key)) {
    if (version.plugin == plugin) return &version;
  }
  return nullptr;
}

std::set<FormKey> placed_cells(const fo4::env::Environment& env, std::size_t plugin,
                               const std::optional<FormKey>& only_cell, std::size_t& deleted) {
  std::set<FormKey> cells;
  for (const auto* ref : env.plugin_records(plugin)) {
    if (ref == nullptr || ref->record == nullptr) continue;
    if (!is_placed_reference_signature(ref->record->header.signature)) continue;
    const auto home = env.cell_of(*ref);
    if (!home || (only_cell && *home != *only_cell)) continue;
    cells.insert(*home);
    if (ref->record->header.flags.is_deleted()) ++deleted;
  }
  return cells;
}

std::vector<IdenticalToMaster> identical_placed(const fo4::env::Environment& env, std::size_t plugin,
                                                const std::optional<FormKey>& only_cell) {
  std::vector<const Plugin*> load_order;
  for (std::size_t index = 0; index <= plugin; ++index) load_order.push_back(&env.plugin(index));
  std::vector<IdenticalToMaster> out;
  for (const auto& item : find_identical_to_master(load_order, plugin, 0, true)) {
    if (!is_placed_reference_signature(item.signature)) continue;
    const auto* own = own_version(env, item.key, plugin);
    if (own != nullptr && own->record != nullptr && own->record->header.flags.is_deleted()) continue;
    const auto home = own == nullptr ? std::nullopt : env.cell_of(*own);
    if (!home || (only_cell && *home != *only_cell)) continue;
    out.push_back(item);
  }
  return out;
}

bool matches_loaded(const Plugin& plugin, const Plugin& loaded, const FormKey& key) {
  const auto* current = find_record(plugin, key);
  const auto* original = find_record(loaded, key);
  if (current == nullptr || original == nullptr) return current == original;
  return identical::same_record(*current, *original, true);
}

bool audit_is_current(const Plugin& plugin, const fo4::env::Environment& env, const CellAudit& audit) {
  const auto index = env.find_plugin(plugin.key.filename());
  if (!index) return false;
  const auto& loaded = env.plugin(*index);
  for (const auto& plan : audit.duplicates) {
    for (const auto& entry : plan.entries) {
      if (!matches_loaded(plugin, loaded, entry.reference) || !matches_loaded(plugin, loaded, entry.kept)) return false;
    }
  }
  for (const auto& item : audit.identical) {
    if (!matches_loaded(plugin, loaded, item.key)) return false;
  }
  return true;
}

}  // namespace

CellAudit audit_plugin_cells(const fo4::env::Environment& env, std::size_t plugin, bool by_model,
                             const std::optional<FormKey>& only_cell) {
  CellAudit audit;
  const auto cells = placed_cells(env, plugin, only_cell, audit.deleted_references);
  audit.identical = identical_placed(env, plugin, only_cell);
  std::set<FormKey> identical_keys;
  for (const auto& item : audit.identical) identical_keys.insert(item.key);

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
  if (!audit_is_current(plugin, env, audit)) return result;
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
