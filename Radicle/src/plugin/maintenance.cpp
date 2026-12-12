#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin/maintenance.hpp"
#include "child_groups.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/placement.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/conflict_graph.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/plugin/itpo.hpp"
#include "fo4/plugin_core/xedit_conflict_priorities.hpp"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace fo4::identical {

bool same_record(const Record& left, const Record& right, bool exact = false);

std::optional<Record> remapped_into(const Record& record,
                                    const Plugin& source,
                                    const PluginFormIdContext& target);

}

namespace fo4 {

InjectedCleanupStatus cleanup_injected_form_list(std::span<Plugin*> load_order,
                                                  std::size_t plugin_index,
                                                  const FormKey& key) {
  const auto unsupported = InjectedCleanupStatus::unsupported;
  try {
    if (plugin_index >= load_order.size() || load_order[plugin_index] == nullptr) return unsupported;
    std::map<PluginKey, std::size_t> indices;
    for (std::size_t i = 0; i < load_order.size(); ++i) {
      if (load_order[i] == nullptr || !indices.emplace(load_order[i]->key, i).second) return unsupported;
      for (const auto& master : load_order[i]->header.masters) {
        const auto found = indices.find(master.key);
        if (found == indices.end() || found->second >= i) return unsupported;
      }
    }
    const auto& referring = *load_order[plugin_index];
    if (key.owner() != referring.key) return unsupported;
    const auto* record = find_record(referring, key);
    if (record == nullptr || record->undecodable || record->header.signature.view() != "FLST") return unsupported;
    std::set<FormKey> relevant{key};
    for (const auto& sub : record->subrecords) {
      if (sub.signature.view() != "LNAM" || sub.data.size() != 4) continue;
      std::uint32_t raw = 0;
      for (unsigned j = 0; j != 4; ++j) raw |= std::to_integer<std::uint32_t>(sub.data[j]) << (8 * j);
      if (raw != 0 && raw != 0xffffffffu)
        relevant.insert(resolve_plugin_form_id(RawFormId{raw}, plugin_form_id_context(referring)));
    }
    std::set<std::size_t> duplicate_plugins{plugin_index};
    for (const auto& target : relevant) {
      for (std::size_t i = 0; i < load_order.size(); ++i) {
        if (find_record(*load_order[i], target) != nullptr) duplicate_plugins.insert(i);
      }
    }
    for (std::size_t i : duplicate_plugins) {
      std::set<FormKey> seen;
      for (const auto* item : collect_records(*load_order[i])) {
        if ((i == plugin_index || relevant.contains(item->form_key)) && !seen.insert(item->form_key).second)
          return unsupported;
      }
    }
    std::map<FormKey, std::size_t> first_holder;
    auto first_holder_index = [&](const FormKey& target) -> std::optional<std::size_t> {
      const auto cached = first_holder.find(target);
      if (cached != first_holder.end()) return cached->second;
      for (std::size_t j = 0; j < load_order.size(); ++j) {
        if (find_record(*load_order[j], target) != nullptr) {
          first_holder.emplace(target, j);
          return j;
        }
      }
      return std::nullopt;
    };
    std::size_t editor_ids = 0;
    std::optional<std::size_t> source_index;
    std::vector<std::size_t> remove;
    for (std::size_t i = 0; i < record->subrecords.size(); ++i) {
      const auto& sub = record->subrecords[i];
      if (sub.signature.view() == "EDID") { if (++editor_ids > 1) return unsupported; continue; }
      if (sub.signature.view() != "LNAM" || sub.data.size() != 4) return unsupported;
      std::uint32_t raw = 0;
      for (unsigned j = 0; j != 4; ++j) raw |= std::to_integer<std::uint32_t>(sub.data[j]) << (8 * j);
      if (raw == 0) continue;
      if (raw == 0xffffffffu) return unsupported;
      const auto target = resolve_plugin_form_id(RawFormId{raw}, plugin_form_id_context(referring));
      const auto owner = indices.find(target.owner());
      if (owner == indices.end()) return unsupported;
      const auto first = first_holder_index(target);
      if (!first) return unsupported;
      if (*first == owner->second || *first == plugin_index) continue;
      const auto& source_key = load_order[*first]->key;
      bool source_is_master = false;
      for (const auto& master : referring.header.masters) source_is_master |= master.key == source_key;
      if (source_is_master) continue;
      if (*first <= plugin_index || (source_index && *source_index != *first)) return unsupported;
      source_index = *first;
      remove.push_back(i);
    }
    if (!source_index) return InjectedCleanupStatus::no_injected_references;
    std::vector<const Plugin*> graph_plugins(load_order.begin(), load_order.end());
    const auto graph = ConflictGraph::build(graph_plugins);
    const auto* winner = graph.winner(key);
    if (winner == nullptr || winner->load_order != plugin_index) return unsupported;
    const auto& source = *load_order[*source_index];
    std::set<FormKey> source_records;
    for (const auto* item : collect_records(source)) {
      if (!source_records.insert(item->form_key).second) return unsupported;
    }
    for (const auto& sub : source.tes4.subrecords) {
      const auto sig = sub.signature.view();
      if (sig != "HEDR" && sig != "MAST" && sig != "DATA" && sig != "CNAM" && sig != "SNAM") return unsupported;
    }
    for (const auto& group : source.groups) {
      if (group.header.group_type != 0 || group.header.top_label().view() != "KYWD") return unsupported;
      for (const auto& child : group.children) {
        const auto* item = std::get_if<Record>(&child);
        if (item == nullptr || item->undecodable || item->header.signature.view() != "KYWD") return unsupported;
        for (const auto& sub : item->subrecords) if (sub.signature.view() != "EDID") return unsupported;
      }
    }
    auto next_source = source;
    auto next_referring = referring;
    if (copy_record_as_override(next_source, referring, key, false) != RecordCopyStatus::inserted) return unsupported;
    std::vector<PluginKey> load_order_keys;
    for (const auto* item : load_order) load_order_keys.push_back(item->key);
    next_source = sort_plugin_masters(std::move(next_source), load_order_keys);
    std::optional<std::size_t> previous_master;
    for (const auto& master : next_source.header.masters) {
      const auto index = indices.at(master.key);
      if (previous_master && index <= *previous_master) return unsupported;
      previous_master = index;
    }
    visit_records(next_referring, [&](Record& item) {
      if (item.form_key != key) return;
      for (auto it = remove.rbegin(); it != remove.rend(); ++it)
        item.subrecords.erase(item.subrecords.begin() + static_cast<std::ptrdiff_t>(*it));
      detail::mark_record_modified(next_referring, item);
    });
    static_assert(std::is_nothrow_move_assignable_v<Plugin>);
    *load_order[*source_index] = std::move(next_source);
    *load_order[plugin_index] = std::move(next_referring);
    return InjectedCleanupStatus::updated;
  } catch (const std::exception&) {
    return unsupported;
  }
}

namespace {

using detail::require_plugin_decodable;

using identical::remapped_into;
using identical::same_record;

struct ItmCaches {
  std::map<std::size_t, std::map<FormKey, RecordPlacement>> placements{};
  std::map<std::size_t, RecordIndex> indexes{};
};

struct ItmScan {
  std::span<const Plugin* const> load_order;
  std::size_t plugin_index;
  const Plugin& plugin;
  PluginFormIdContext context;
  std::vector<IdenticalToMaster> out;
  ItmCaches& caches;
  bool exact{false};

  const RecordIndex& index_in(std::size_t index) {
    return caches.indexes.try_emplace(index, *load_order[index]).first->second;
  }

  const RecordPlacement& placement_in(std::size_t index, const FormKey& key) {
    auto [it, inserted] = caches.placements.try_emplace(index);
    if (inserted) it->second = record_placements(*load_order[index]);
    return it->second[key];
  }

  std::optional<std::size_t> owner_index(const FormKey& key) const {
    for (std::size_t index = 0; index < plugin_index; ++index) {
      if (load_order[index] != nullptr && load_order[index]->key == key.owner()) return index;
    }
    return std::nullopt;
  }

  bool held_after(const FormKey& key) {
    for (std::size_t index = plugin_index + 1; index < load_order.size(); ++index) {
      if (load_order[index] != nullptr && index_in(index).find(key) != nullptr) return true;
    }
    return false;
  }

  bool same_version(const Record& version, std::size_t index, const Record& master, std::size_t master_index) {
    return placement_in(index, version.form_key) == placement_in(master_index, version.form_key) &&
           same_record(version, master, exact);
  }

  const Plugin* identical_previous(const Record& record) {
    if (record.undecodable || record.form_key.owner().empty() || record.form_key.owner() == plugin.key) {
      return nullptr;
    }
    const auto owner = owner_index(record.form_key);
    if (!owner) return nullptr;
    const auto* master = index_in(*owner).find(record.form_key);
    if (master == nullptr || master->undecodable) return nullptr;
    const auto master_here = remapped_into(*master, *load_order[*owner], context);
    if (!master_here || !same_version(record, plugin_index, *master_here, *owner)) return nullptr;
    if (held_after(record.form_key)) return load_order[*owner];
    for (std::size_t index = *owner + 1; index < plugin_index; ++index) {
      if (load_order[index] == nullptr) continue;
      const auto* holder = index_in(index).find(record.form_key);
      if (holder == nullptr) continue;
      if (holder->undecodable) return nullptr;
      const auto holder_here = remapped_into(*holder, *load_order[index], context);
      if (!holder_here || !same_version(*holder_here, index, *master_here, *owner)) return nullptr;
    }
    return load_order[*owner];
  }

  bool scan(const Group& group) {
    bool cleared = true;
    for (std::size_t i = 0; i < group.children.size(); ++i) {
      if (const auto* sub = std::get_if<Group>(&group.children[i])) {
        cleared = scan(*sub) && cleared;
        continue;
      }
      const auto& record = std::get<Record>(group.children[i]);
      const auto* child = record_child_group(group, i);
      const bool children_cleared = child == nullptr || scan(*child);
      if (child != nullptr) ++i;
      const auto* previous = children_cleared ? identical_previous(record) : nullptr;
      if (previous == nullptr) {
        cleared = false;
        continue;
      }
      out.push_back({record.form_key, record.header.signature, previous->key});
    }
    return cleared;
  }
};

std::vector<IdenticalToMaster> collect_identical_to_master(std::span<const Plugin* const> load_order,
                                                           std::size_t plugin_index,
                                                           ItmCaches& caches,
                                                           bool exact_only) {
  const auto& plugin = *load_order[plugin_index];
  ItmScan scan{load_order, plugin_index, plugin, plugin_form_id_context(plugin), {}, caches, exact_only};
  for (const auto& group : plugin.groups) scan.scan(group);
  return std::move(scan.out);
}

std::size_t remove_from(Group& group, const std::set<FormKey>& keys) {
  std::size_t removed = 0;
  std::vector<GroupChild> kept;
  kept.reserve(group.children.size());
  for (std::size_t i = 0; i < group.children.size(); ++i) {
    auto& child = group.children[i];
    if (auto* sub = std::get_if<Group>(&child)) {
      const auto count = remove_from(*sub, keys);
      removed += count;
      if (count != 0 && sub->children.empty()) continue;
    } else if (keys.contains(std::get<Record>(child).form_key)) {
      ++removed;
      const auto* owned = record_child_group(group, i);
      if (owned != nullptr) {
        removed += remove_from(std::get<Group>(group.children[i + 1]), keys);
        ++i;
      }
      continue;
    }
    kept.push_back(std::move(child));
  }
  group.children = std::move(kept);
  return removed;
}

}

std::vector<IdenticalToMaster> find_identical_to_master(std::span<const Plugin* const> load_order,
                                                        std::size_t plugin_index,
                                                        std::size_t limit,
                                                        bool exact_only) {
  if (plugin_index >= load_order.size() || load_order[plugin_index] == nullptr) return {};
  ItmCaches caches;
  auto out = collect_identical_to_master(load_order, plugin_index, caches, exact_only);
  if (limit != 0 && out.size() > limit) out.resize(limit);
  return out;
}

std::size_t remove_records(Plugin& plugin, std::span<const FormKey> keys) {
  const std::set<FormKey> wanted(keys.begin(), keys.end());
  visit_records(plugin, [&](const Record& record) {
    if (wanted.contains(record.form_key)) require_decodable(record);
  });
  std::size_t removed = 0;
  std::vector<Group> kept;
  for (auto& group : plugin.groups) {
    const auto count = remove_from(group, wanted);
    removed += count;
    if (count != 0 && group.children.empty()) continue;
    kept.push_back(std::move(group));
  }
  plugin.groups = std::move(kept);
  if (removed != 0) {
    plugin.original_range.clear();
    plugin.original_structure_fingerprint = 0;
  }
  return removed;
}

DeletedRecordCounts count_deleted_records(const Plugin& plugin) {
  DeletedRecordCounts counts;
  visit_records(plugin, [&](const Record& record) {
    if (record.header.signature == sig_tes4 || !record.header.flags.is_deleted()) return;
    ++counts.records;
    if (is_placed_reference_signature(record.header.signature)) ++counts.references;
    if (record.header.signature == sig_navm) ++counts.navmeshes;
  });
  return counts;
}

EslEligibility esl_eligibility(const Plugin& plugin) {
  EslEligibility out;
  const auto first = allows_hardcoded_range(plugin) ? k_first_light_local_id : k_first_full_local_id;
  if (first == k_first_full_local_id) out.capacity = k_light_local_mask + 1 - k_first_full_local_id;
  for (const auto* record : collect_records(plugin)) {
    if (record->header.signature == sig_tes4 || record->form_key.owner() != plugin.key) continue;
    ++out.native_records;
    const auto local = record->form_key.local().value();
    if (local < first || local > k_light_local_mask) ++out.out_of_range;
  }
  return out;
}

EslSlotRange esl_slot_range(const Plugin& plugin) {
  const auto first =
      allows_hardcoded_range(plugin) ? k_first_light_local_id : k_first_full_local_id;
  return EslSlotRange{first, k_light_local_mask,
                      static_cast<std::size_t>(k_light_local_mask) + 1u - first};
}

namespace {

struct EslCompactionPlan {
  EslSlotRange range;
  std::set<std::uint32_t> occupied;
  std::vector<EslCompactionBlocker> moves;
  std::optional<EslCompactionStatus> stop;
};

// Constraint: the one place that decides blockers, capacity and move order for compact_to_esl and the health scan.
EslCompactionPlan plan_esl_compaction(Plugin& plugin, EslCompactionResult& result) {
  require_plugin_decodable(plugin, "compact a plugin into the light range");
  assign_record_form_keys(plugin);
  EslCompactionPlan plan{esl_slot_range(plugin), {}, {}, {}};
  std::set<FormKey> top_level;
  for (const auto& group : plugin.groups) {
    if (group.header.group_type != static_cast<std::int32_t>(GroupType::top)) continue;
    for (const auto& child : group.children) {
      if (const auto* record = std::get_if<Record>(&child)) top_level.insert(record->form_key);
    }
  }

  std::size_t native_records = 0;
  for (const auto* record : collect_records(plugin)) {
    if (record->header.signature == sig_tes4 || record->form_key.owner() != plugin.key) continue;
    ++native_records;
    const auto local = record->form_key.local().value();
    if (local >= plan.range.first && local <= plan.range.last) {
      plan.occupied.insert(local);
      continue;
    }
    if (!top_level.contains(record->form_key)) {
      result.blockers.push_back({record->form_key, record->header.signature, true});
      continue;
    }
    plan.moves.push_back({record->form_key, record->header.signature, false});
  }

  if (!result.blockers.empty()) {
    plan.stop = EslCompactionStatus::blocked_nested_records;
  } else if (plan.moves.empty()) {
    plan.stop = EslCompactionStatus::already_compatible;
  } else if (native_records > plan.range.capacity) {
    plan.stop = EslCompactionStatus::capacity_exceeded;
  }
  std::sort(plan.moves.begin(), plan.moves.end(), [](const auto& left, const auto& right) {
    return left.key.local().value() < right.key.local().value();
  });
  return plan;
}

}  // namespace

EslCompactionResult compact_to_esl(Plugin& plugin) {
  EslCompactionResult result;
  const auto plan = plan_esl_compaction(plugin, result);
  const auto& range = plan.range;
  auto occupied = plan.occupied;
  const auto& moves = plan.moves;
  if (plan.stop == EslCompactionStatus::already_compatible) {
    const auto lowered = lowered_light_next_form_id(plugin);
    if (lowered) {
      auto next = plugin;
      set_hedr_next_form_id(next, *lowered);
      plugin = std::move(next);
      result.next_form_id = *lowered;
    } else {
      result.next_form_id = plugin.header.next_form_id;
    }
  }
  if (plan.stop) {
    result.status = *plan.stop;
    return result;
  }

  auto next = plugin;
  const auto original_flags = next.header.tes4_flags;
  next.header.tes4_flags = RecordFlags{original_flags.value() | RecordFlags::small_file};
  next.tes4.header.flags = next.header.tes4_flags;

  std::uint32_t candidate = range.first;
  std::size_t remapped = 0;
  for (const auto& move : moves) {
    while (candidate <= range.last && occupied.contains(candidate)) ++candidate;
    if (candidate > range.last) {
      result.status = EslCompactionStatus::capacity_exceeded;
      return result;
    }
    if (renumber_local_record(next, move.key, LocalFormId{candidate}) !=
        RecordRenumberStatus::renumbered) {
      result.blockers.push_back({move.key, move.signature, false});
      result.status = EslCompactionStatus::rekey_failed;
      return result;
    }
    occupied.insert(candidate);
    ++candidate;
    ++remapped;
  }
  while (candidate <= range.last && occupied.contains(candidate)) ++candidate;

  next.header.tes4_flags = original_flags;
  next.tes4.header.flags = original_flags;
  set_hedr_next_form_id(next, candidate);
  plugin = std::move(next);
  result.status = EslCompactionStatus::compacted;
  result.remapped = remapped;
  result.next_form_id = candidate;
  return result;
}

CleanDeletedResult clean_deleted_records(Plugin& plugin) {
  CleanDeletedResult result;
  assign_record_form_keys(plugin);
  auto next = plugin;
  visit_records(next, [&](Record& record) {
    if (record.header.signature == sig_tes4 || !record.header.flags.is_deleted()) return;
    if (record.undecodable) {
      ++result.skipped;
      return;
    }
    if (!is_placed_reference_signature(record.header.signature)) {
      ++result.not_reference;
      return;
    }
    if (find_subrecord(record, sig_name) == nullptr) {
      ++result.skipped;
      return;
    }
    if (find_subrecord(record, sig_data) == nullptr) {
      record.subrecords.push_back(Subrecord{sig_data, std::vector<std::byte>(24, std::byte{0}), false});
    }
    record.header.flags = RecordFlags{(record.header.flags.value() & ~RecordFlags::deleted) |
                                      RecordFlags::initially_disabled};
    detail::mark_record_modified(next, record);
    ++result.undeleted;
  });
  if (result.undeleted != 0) plugin = std::move(next);
  return result;
}

RenumberAllResult renumber_all_local_records(Plugin& plugin, std::uint32_t start_local) {
  RenumberAllResult result;
  detail::require_plugin_decodable(plugin, "renumber");
  assign_record_form_keys(plugin);

  std::set<FormKey> top_level;
  for (const auto& group : plugin.groups) {
    if (group.header.group_type != static_cast<std::int32_t>(GroupType::top)) continue;
    for (const auto& child : group.children) {
      if (const auto* record = std::get_if<Record>(&child)) top_level.insert(record->form_key);
    }
  }

  std::vector<std::pair<std::uint32_t, FormKey>> own;
  for (const auto* record : collect_records(plugin)) {
    if (record->header.signature == sig_tes4 || record->form_key.owner() != plugin.key) continue;
    if (!top_level.contains(record->form_key)) {
      result.blockers.push_back(record->form_key);
      continue;
    }
    own.emplace_back(record->form_key.local().value(), record->form_key);
  }
  if (!result.blockers.empty()) {
    result.status = RenumberAllStatus::blocked_nested_records;
    return result;
  }
  if (own.empty()) return result;
  std::sort(own.begin(), own.end(), [](const auto& left, const auto& right) { return left.first < right.first; });

  const auto [lowest, highest] = local_form_id_range(plugin);
  if (start_local < lowest || start_local > highest || own.size() - 1 > highest - start_local) {
    result.status = RenumberAllStatus::out_of_range;
    return result;
  }

  std::vector<std::pair<std::uint32_t, FormKey>> down;
  std::vector<std::pair<std::uint32_t, FormKey>> up;
  for (std::size_t i = 0; i < own.size(); ++i) {
    const auto target = start_local + static_cast<std::uint32_t>(i);
    if (target < own[i].first) down.emplace_back(target, own[i].second);
    if (target > own[i].first) up.emplace_back(target, own[i].second);
  }
  if (down.empty() && up.empty()) {
    result.status = RenumberAllStatus::unchanged;
    return result;
  }

  auto next = plugin;
  const auto move = [&](const std::pair<std::uint32_t, FormKey>& item) {
    if (detail::renumber_local_record_in_place(next, item.second, LocalFormId{item.first}, true) != RecordRenumberStatus::renumbered) {
      result.blockers.push_back(item.second);
      return false;
    }
    ++result.renumbered;
    return true;
  };
  for (const auto& item : down) {
    if (!move(item)) {
      result.status = RenumberAllStatus::rekey_failed;
      result.renumbered = 0;
      return result;
    }
  }
  for (auto it = up.rbegin(); it != up.rend(); ++it) {
    if (!move(*it)) {
      result.status = RenumberAllStatus::rekey_failed;
      result.renumbered = 0;
      return result;
    }
  }
  plugin = std::move(next);
  result.status = RenumberAllStatus::renumbered;
  return result;
}

}

namespace fo4::identical {
namespace {

bool is_itm_ignored(const Record& record, const Subrecord& subrecord) {
  static const std::vector<ConflictPriorityRule> ignored = [] {
    std::vector<ConflictPriorityRule> rules;
    for (const auto& rule : xedit_subrecord_priorities()) {
      if (rule.priority == ConflictPriority::ignore) rules.push_back(rule);
    }
    return rules;
  }();
  for (const auto& rule : ignored) {
    if (rule.record == record.header.signature && rule.subrecord == subrecord.signature) return true;
  }
  return false;
}

std::vector<const Subrecord*> comparable_subrecords(const Record& record, bool exact) {
  std::vector<const Subrecord*> out;
  for (const auto& subrecord : record.subrecords) {
    if (exact || !is_itm_ignored(record, subrecord)) out.push_back(&subrecord);
  }
  return out;
}

}

bool same_record(const Record& left, const Record& right, bool exact) {
  if (left.header.signature != right.header.signature || left.header.flags != right.header.flags) return false;
  const auto left_subrecords = comparable_subrecords(left, exact);
  const auto right_subrecords = comparable_subrecords(right, exact);
  if (left_subrecords.size() != right_subrecords.size()) return false;
  for (std::size_t i = 0; i < left_subrecords.size(); ++i) {
    if (left_subrecords[i]->signature != right_subrecords[i]->signature ||
        left_subrecords[i]->data != right_subrecords[i]->data) {
      return false;
    }
  }
  return true;
}

std::optional<Record> remapped_into(const Record& record,
                                    const Plugin& source,
                                    const PluginFormIdContext& target) {
  auto normalized = record;
  try {
    remap_record_form_links(normalized, plugin_form_id_context(source), target,
                            plugin_type_lookup(source));
  } catch (const std::exception&) {
    return std::nullopt;
  }
  return normalized;
}

}

namespace fo4 {
namespace {

using identical::remapped_into;
using identical::same_record;

struct ItpoScan {
  std::span<const Plugin* const> load_order;
  std::size_t plugin_index;
  const Plugin& plugin;
  PluginFormIdContext context;
  std::vector<IdenticalToPreviousOverride> out;
  std::map<std::size_t, std::map<FormKey, RecordPlacement>> placements{};
  std::map<std::size_t, RecordIndex> indexes{};
  bool exact{false};

  const RecordPlacement& placement_in(std::size_t index, const FormKey& key) {
    auto [it, inserted] = placements.try_emplace(index);
    if (inserted) it->second = record_placements(*load_order[index]);
    return it->second[key];
  }

  const RecordIndex& index_in(std::size_t index) {
    return indexes.try_emplace(index, *load_order[index]).first->second;
  }

  std::optional<std::size_t> owner_index(const FormKey& key) const {
    for (std::size_t index = 0; index < plugin_index; ++index) {
      if (load_order[index] != nullptr && load_order[index]->key == key.owner()) return index;
    }
    return std::nullopt;
  }

  std::optional<std::size_t> previous_holder(const FormKey& key, std::size_t owner) {
    for (std::size_t index = plugin_index; index > owner + 1; --index) {
      const auto* holder = load_order[index - 1];
      if (holder == nullptr || index_in(index - 1).find(key) == nullptr) continue;
      const bool is_master = std::any_of(plugin.header.masters.begin(), plugin.header.masters.end(),
                                         [&](const MasterReference& master) { return master.key == holder->key; });
      return is_master ? std::optional<std::size_t>{index - 1} : std::nullopt;
    }
    return std::nullopt;
  }

  bool same_version(const Record& version, std::size_t previous_index, const Record& previous) {
    return placement_in(plugin_index, version.form_key) == placement_in(previous_index, version.form_key) &&
           same_record(version, previous, exact);
  }

  const Plugin* identical_previous(const Record& record) {
    if (record.undecodable || record.form_key.owner().empty() || record.form_key.owner() == plugin.key) {
      return nullptr;
    }
    const auto owner = owner_index(record.form_key);
    if (!owner) return nullptr;
    const auto holder = previous_holder(record.form_key, *owner);
    if (!holder) return nullptr;
    const auto* previous = index_in(*holder).find(record.form_key);
    if (previous == nullptr || previous->undecodable) return nullptr;
    const auto previous_here = remapped_into(*previous, *load_order[*holder], context);
    if (!previous_here || !same_version(record, *holder, *previous_here)) return nullptr;
    return load_order[*holder];
  }

  bool scan(const Group& group) {
    bool cleared = true;
    for (std::size_t i = 0; i < group.children.size(); ++i) {
      if (const auto* sub = std::get_if<Group>(&group.children[i])) {
        cleared = scan(*sub) && cleared;
        continue;
      }
      const auto& record = std::get<Record>(group.children[i]);
      const auto* child = record_child_group(group, i);
      const bool children_cleared = child == nullptr || scan(*child);
      if (child != nullptr) ++i;
      const auto* previous = children_cleared ? identical_previous(record) : nullptr;
      if (previous == nullptr) {
        cleared = false;
        continue;
      }
      out.push_back({record.form_key, record.header.signature, previous->key});
    }
    return cleared;
  }
};

}

std::vector<IdenticalToPreviousOverride> find_identical_to_previous_override(
    std::span<const Plugin* const> load_order,
    std::size_t plugin_index,
    std::size_t limit,
    bool exact_only) {
  if (plugin_index >= load_order.size() || load_order[plugin_index] == nullptr) return {};
  const auto& plugin = *load_order[plugin_index];
  ItpoScan scan{load_order, plugin_index, plugin, plugin_form_id_context(plugin), {}, {}, {}, exact_only};
  for (const auto& group : plugin.groups) scan.scan(group);
  if (limit != 0 && scan.out.size() > limit) scan.out.resize(limit);
  return std::move(scan.out);
}

std::size_t remove_identical_to_previous_override(Plugin& plugin,
                                                  std::span<const Plugin* const> load_order,
                                                  std::size_t plugin_index) {
  if (plugin_index >= load_order.size()) return 0;
  std::vector<const Plugin*> order(load_order.begin(), load_order.end());
  order[plugin_index] = &plugin;
  std::vector<FormKey> keys;
  for (const auto& item : find_identical_to_previous_override(order, plugin_index, 0, true)) {
    keys.push_back(item.key);
  }
  return remove_records(plugin, keys);
}

}

namespace fo4 {
namespace {

// Constraint: must return the status and blocker count compact_to_esl would, and throw where it would throw.
EslCompactionResult compaction_outcome(const Plugin& plugin) {
  EslCompactionResult result;
  Plugin probe = plugin;
  const auto plan = plan_esl_compaction(probe, result);
  if (plan.stop) {
    result.status = *plan.stop;
    return result;
  }
  probe.header.tes4_flags = RecordFlags{probe.header.tes4_flags.value() | RecordFlags::small_file};
  probe.tes4.header.flags = probe.header.tes4_flags;
  auto candidate = plan.range.first;
  while (plan.occupied.contains(candidate)) ++candidate;
  if (renumber_local_record(probe, plan.moves.front().key, LocalFormId{candidate}) != RecordRenumberStatus::renumbered) {
    result.status = EslCompactionStatus::rekey_failed;
    return result;
  }
  result.status = EslCompactionStatus::compacted;
  return result;
}

void classify_esl(const Plugin& plugin, PluginHealth& row) {
  const auto& esl = row.eligibility;
  const auto total = std::to_string(esl.native_records);
  if (row.light) {
    row.esl = EslVerdict::already_light;
    row.esl_reason = esl.ids_fit_light_range()
        ? "already light"
        : "already light, but " + std::to_string(esl.out_of_range) + " of " + total +
              " native record(s) are outside the light ID range";
    return;
  }
  if (!esl.can_fit()) {
    row.esl = EslVerdict::cannot;
    row.esl_reason = total + " native record(s) exceed the " + std::to_string(esl.capacity) + "-slot light capacity";
    return;
  }
  if (esl.ids_fit_light_range()) {
    row.esl = EslVerdict::eligible;
    row.esl_reason = "all " + total + " native record(s) already use light-range IDs";
    return;
  }
  EslCompactionResult result;
  try {
    result = compaction_outcome(plugin);
  } catch (const std::exception& error) {
    row.esl = EslVerdict::cannot;
    row.esl_reason = error.what();
    return;
  }
  const auto outside = std::to_string(esl.out_of_range) + " of " + total;
  switch (result.status) {
    case EslCompactionStatus::compacted:
    case EslCompactionStatus::already_compatible:
      row.esl = EslVerdict::needs_compaction;
      row.esl_reason = outside + " native record(s) must be renumbered into the light range";
      return;
    case EslCompactionStatus::capacity_exceeded:
      row.esl = EslVerdict::cannot;
      row.esl_reason = total + " native record(s) exceed the light capacity";
      return;
    case EslCompactionStatus::blocked_nested_records:
      row.esl = EslVerdict::cannot;
      row.esl_reason = std::to_string(result.blockers.size()) + " record(s) cannot be renumbered (nested records)";
      return;
    case EslCompactionStatus::rekey_failed:
      row.esl = EslVerdict::cannot;
      row.esl_reason = "a record cannot be renumbered into the light range";
      return;
  }
}

}  // namespace

std::vector<PluginHealth> scan_load_order_health(std::span<const Plugin* const> load_order,
                                                 std::span<const bool> scan_cleaning) {
  ItmCaches caches;
  std::vector<PluginHealth> rows(load_order.size());
  for (std::size_t i = 0; i < load_order.size(); ++i) {
    const auto* plugin = load_order[i];
    if (plugin == nullptr) continue;
    auto& row = rows[i];
    row.key = plugin->key;
    try {
      row.master = is_master_plugin(plugin->header.tes4_flags, plugin->key);
      row.light = classify_plugin_kind(plugin->header.tes4_flags, plugin->key) == PluginKind::light;
      row.eligibility = esl_eligibility(*plugin);
      classify_esl(*plugin, row);
      if (!scan_cleaning.empty() && (i >= scan_cleaning.size() || !scan_cleaning[i])) continue;
      row.cleaning_scanned = true;
      row.deleted = count_deleted_records(*plugin);
      if (!plugin->header.masters.empty()) {
        row.itm = collect_identical_to_master(load_order.first(i + 1), i, caches, k_itm_cleaner_exact_only).size();
      }
    } catch (const std::exception& error) {
      row.error = error.what();
      row.itm = 0;
    }
  }
  return rows;
}

}  // namespace fo4
