#include "fo4/plugin/merge.hpp"

#include "child_groups.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/form_links.hpp"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace fo4 {
namespace {

void refuse_record(PluginMergeReport& report, const Plugin& source, const Record& record, std::string reason) {
  report.refused.push_back({source.key, record.form_key, record.header.signature, std::move(reason)});
}

void refuse_plugin(PluginMergeReport& report, const Plugin& source, std::string reason) {
  report.refused.push_back({source.key, FormKey{}, Signature{}, std::move(reason)});
}

bool needs_owner_record(std::int32_t type) {
  return type == static_cast<std::int32_t>(GroupType::world_children) ||
         type == static_cast<std::int32_t>(GroupType::cell_children) ||
         type == static_cast<std::int32_t>(GroupType::topic_children);
}

void scan_group(const Plugin& source, const Group& group, std::set<FormKey>& seen, PluginMergeReport& report) {
  for (std::size_t i = 0; i < group.children.size(); ++i) {
    if (const auto* record = std::get_if<Record>(&group.children[i])) {
      if (!seen.insert(record->form_key).second) {
        refuse_record(report, source, *record, "the plugin defines this FormID more than once");
      }
      if (record->undecodable) {
        refuse_record(report, source, *record, "record is undecodable");
      } else if (record->raw_compressed) {
        refuse_record(report, source, *record, "record carries a raw compressed payload");
      }
      continue;
    }
    const auto& child = std::get<Group>(group.children[i]);
    if (needs_owner_record(child.header.group_type) &&
        (i == 0 || !std::holds_alternative<Record>(group.children[i - 1]) || record_child_group(group, i - 1) != &child)) {
      refuse_plugin(report, source, "plugin has a child GRUP that does not directly follow the record it belongs to");
    }
    scan_group(source, child, seen, report);
  }
}

void scan_source(const Plugin& source, PluginMergeReport& report) {
  if (source.header.tes4_flags.is_localized()) {
    refuse_plugin(report, source, "plugin is localized; its string tables are not merged");
  }
  std::set<FormKey> seen;
  for (const auto& group : source.groups) {
    if (group.header.group_type != static_cast<std::int32_t>(GroupType::top)) {
      refuse_plugin(report, source, "plugin has a root GRUP that is not a top record group");
      continue;
    }
    scan_group(source, group, seen, report);
  }
}

bool lists_master(const Plugin& plugin, const PluginKey& key) {
  return std::any_of(plugin.header.masters.begin(), plugin.header.masters.end(),
                     [&](const MasterReference& master) { return master.key == key; });
}

constexpr auto k_no_slot = static_cast<std::size_t>(-1);

std::int32_t group_type_of(GroupType type) { return static_cast<std::int32_t>(type); }

PluginMergeReport stop_merge(PluginMergeReport& report, PluginMergeStatus status, std::string message) {
  auto refused = std::move(report.refused);
  report = PluginMergeReport{};
  report.refused = std::move(refused);
  report.status = status;
  report.message = std::move(message);
  return report;
}

PluginMergeReport stop_merge_refused(PluginMergeReport& report) {
  return stop_merge(report, PluginMergeStatus::refused,
                    std::to_string(report.refused.size()) + " record(s) cannot be merged; nothing was changed");
}

std::optional<std::string> validate_merge_inputs(const Plugin& target,
                                                 std::span<const Plugin* const> sources,
                                                 std::set<PluginKey>& merged_keys) {
  if (sources.empty()) return "choose at least one source plugin";
  for (const auto* source : sources) {
    if (source == nullptr) return "a source plugin is missing";
    if (source->key == target.key) return "the target cannot also be a source";
    if (!merged_keys.insert(source->key).second) {
      return "source " + std::string(source->key.filename()) + " is listed twice";
    }
  }
  if (target.header.tes4_flags.is_localized()) {
    return "the target plugin is localized; its string tables are not merged";
  }
  for (const auto* source : sources) {
    if (lists_master(*source, target.key)) {
      return "source " + std::string(source->key.filename()) + " lists the target as a master";
    }
  }
  for (const auto& key : merged_keys) {
    if (lists_master(target, key)) {
      return "the target lists source " + std::string(key.filename()) + " as a master";
    }
  }
  return std::nullopt;
}

bool order_merge_sources(const std::vector<Plugin>& copies,
                         const std::set<PluginKey>& merged_keys,
                         std::vector<const Plugin*>& ordered) {
  std::set<PluginKey> done;
  std::vector<bool> placed(copies.size(), false);
  while (ordered.size() < copies.size()) {
    bool progressed = false;
    for (std::size_t i = 0; i < copies.size(); ++i) {
      if (placed[i]) continue;
      const bool ready = std::none_of(
          copies[i].header.masters.begin(), copies[i].header.masters.end(),
          [&](const MasterReference& master) {
            return merged_keys.contains(master.key) && !done.contains(master.key);
          });
      if (!ready) continue;
      placed[i] = true;
      done.insert(copies[i].key);
      ordered.push_back(&copies[i]);
      progressed = true;
    }
    if (!progressed) return false;
  }
  return true;
}

bool collect_merge_masters(const Plugin& next,
                           const std::vector<const Plugin*>& ordered,
                           const std::set<PluginKey>& merged_keys,
                           std::vector<MasterDescriptor>& masters,
                           PluginMergeReport& report) {
  std::set<PluginKey> present;
  for (const auto& master : next.header.masters) {
    masters.push_back({master.key, master.kind});
    present.insert(master.key);
  }
  for (const auto* source : ordered) {
    for (const auto& master : source->header.masters) {
      if (merged_keys.contains(master.key) || !present.insert(master.key).second) continue;
      masters.push_back({master.key, master.kind});
      report.masters_added.push_back(master.key);
    }
  }
  return masters.size() <= k_max_plugin_masters;
}

std::optional<std::string> plan_merge_form_ids(const Plugin& next,
                                               const std::vector<const Plugin*>& ordered,
                                               std::uint32_t lowest,
                                               std::uint32_t highest,
                                               std::set<std::uint32_t>& taken,
                                               std::map<FormKey, FormKey>& id_map,
                                               PluginMergeReport& report) {
  for (const auto* record : collect_records(next)) {
    if (record->header.signature == sig_tes4 || record->form_key.owner() != next.key) continue;
    taken.insert(record->form_key.local().value());
  }
  struct Pending {
    FormKey key;
    Signature signature{};
  };
  std::vector<Pending> pending;
  for (const auto* source : ordered) {
    visit_records(*source, [&](const Record& record) {
      if (record.header.signature == sig_tes4 || record.form_key.owner() != source->key) return;
      const auto local = record.form_key.local().value();
      if (local >= lowest && local <= highest && taken.insert(local).second) {
        id_map.emplace(record.form_key, FormKey{next.key, LocalFormId{local}});
      } else {
        pending.push_back({record.form_key, record.header.signature});
      }
    });
  }
  const auto next_hint = next.header.next_form_id & k_full_local_mask;
  std::uint32_t cursor = next_hint > highest ? lowest : std::max(next_hint, lowest);
  for (const auto& item : pending) {
    while (cursor <= highest && taken.contains(cursor)) ++cursor;
    if (cursor > highest) {
      return "the target plugin has no free FormID left for " + item.key.to_string();
    }
    taken.insert(cursor);
    const FormKey renumbered{next.key, LocalFormId{cursor}};
    id_map.emplace(item.key, renumbered);
    report.renumbered.push_back({item.key, renumbered, item.signature});
    ++cursor;
  }
  for (const auto* source : ordered) {
    visit_records(*source, [&](const Record& record) {
      if (record.header.signature == sig_tes4 || record.form_key.owner() != source->key) return;
      report.moved.push_back({record.form_key, id_map.at(record.form_key), record.header.signature});
    });
  }
  return std::nullopt;
}

bool sorts_after_group(const Group& group, const GroupHeader& header) {
  const auto type = header.group_type;
  if (type >= group_type_of(GroupType::interior_cell_block) &&
      type <= group_type_of(GroupType::exterior_cell_subblock)) {
    return group.header.group_type == type && group.header.label_as_u32() > header.label_as_u32();
  }
  if (type >= group_type_of(GroupType::cell_persistent_children) &&
      type <= group_type_of(GroupType::cell_visible_distant_children)) {
    return group.header.group_type > type;
  }
  return false;
}

Group& find_or_add_merge_group(Group& parent, const GroupHeader& header) {
  auto position = parent.children.end();
  for (auto it = parent.children.begin(); it != parent.children.end(); ++it) {
    auto* group = std::get_if<Group>(&*it);
    if (group == nullptr) continue;
    if (group->header.group_type == header.group_type && group->header.label == header.label) return *group;
    if (position == parent.children.end() && sorts_after_group(*group, header)) position = it;
  }
  Group created;
  created.header = header;
  return std::get<Group>(*parent.children.insert(position, std::move(created)));
}

void sort_touched_flat_groups(Plugin& next, const std::set<Signature>& touched) {
  for (const auto signature : touched) {
    for (auto& group : next.groups) {
      if (group.header.group_type != group_type_of(GroupType::top) ||
          group.header.top_label() != signature) {
        continue;
      }
      const bool flat = std::all_of(group.children.begin(), group.children.end(),
                                    [](const GroupChild& item) { return std::holds_alternative<Record>(item); });
      if (!flat) continue;
      std::stable_sort(group.children.begin(), group.children.end(),
                       [](const GroupChild& left, const GroupChild& right) {
                         return std::get<Record>(left).header.form_id.value() <
                                std::get<Record>(right).header.form_id.value();
                       });
    }
  }
}

struct HeldMergeRecord {
  std::size_t slot{k_no_slot};
  bool from_target{true};
};

struct MergeApplier {
  Plugin& next;
  const PluginFormIdContext& new_context;
  const std::set<PluginKey>& merged_keys;
  const std::map<FormKey, FormKey>& id_map;
  const FormLinkTypeLookup& type_lookup;
  std::map<FormKey, HeldMergeRecord>& existing;
  const std::map<FormKey, Signature>& target_types;
  PluginMergeReport& report;
  std::set<Signature>& touched;
  std::optional<FormKey> missed{};

  std::optional<FormKey> translate(const FormKey& key) {
    const auto found = id_map.find(key);
    if (found != id_map.end()) return found->second;
    if (merged_keys.contains(key.owner()) && !missed) missed = key;
    return std::nullopt;
  }

  std::optional<Record> remap_record(const Plugin& source,
                                     const PluginFormIdContext& old_context,
                                     const FormLinkTypeLookup& lookup,
                                     const Record& record) {
    auto key = record.form_key;
    Record copy = record;
    missed.reset();
    const FormKeyTranslator translator = [&](const FormKey& k) { return translate(k); };
    try {
      if (const auto moved = translate(key)) key = *moved;
      copy.subrecords.own_record_bytes();
      copy.form_key = key;
      copy.header.form_id = encode_plugin_record_id(key, new_context);
      remap_record_form_links_by_key(copy, old_context, new_context, translator, lookup);
    } catch (const FormIdError&) {
      if (!missed) throw;
    }
    if (missed) {
      refuse_record(report, source, record,
                    "refers to " + missed->to_string() + ", which " +
                        std::string(missed->owner().filename()) + " does not define");
      return std::nullopt;
    }
    copy.original_range.clear();
    copy.header.data_size = 0;
    copy.uncompressed_size = 0;
    return copy;
  }

  std::optional<GroupHeader> remap_header(const Plugin& source,
                                          const PluginFormIdContext& old_context,
                                          const GroupHeader& original) {
    auto header = original;
    if (!group_label_is_form_id(header.group_type)) return header;
    missed.reset();
    try {
      auto key = resolve_plugin_form_id(RawFormId{header.label_as_u32()}, old_context);
      if (const auto moved = translate(key)) key = *moved;
      if (missed) throw FormIdError("child GRUP label names a record the plugin does not define");
      header.set_label_as_u32(encode_plugin_record_id(key, new_context).value());
    } catch (const FormIdError& error) {
      refuse_plugin(report, source,
                    missed ? "a child GRUP is labelled with " + missed->to_string() + ", which " +
                                 std::string(missed->owner().filename()) + " does not define"
                           : std::string("a child GRUP label cannot be resolved: ") + error.what());
      return std::nullopt;
    }
    return header;
  }

  std::size_t find_existing_slot(const Group& container, const FormKey& key, bool top, std::size_t hint) const {
    const auto holds_key = [&](std::size_t index) {
      const auto* current = index < container.children.size() ? std::get_if<Record>(&container.children[index]) : nullptr;
      return current != nullptr && current->form_key == key;
    };
    if (top && holds_key(hint)) return hint;
    for (std::size_t i = 0; i < container.children.size(); ++i) {
      if (holds_key(i)) return i;
    }
    return k_no_slot;
  }

  std::optional<std::size_t> place(const Plugin& source,
                                   Group& container,
                                   const Record& original,
                                   Record&& copy,
                                   bool native) {
    const auto key = copy.form_key;
    const bool top = container.header.group_type == group_type_of(GroupType::top);
    const auto held = existing.find(key);
    std::size_t slot = k_no_slot;
    if (held == existing.end()) {
      slot = container.children.size();
      existing.emplace(key, HeldMergeRecord{top ? slot : k_no_slot, false});
      container.children.emplace_back(std::move(copy));
    } else {
      slot = find_existing_slot(container, key, top, held->second.slot);
      if (slot == k_no_slot) {
        refuse_record(report, source, original,
                      "the target already holds " + key.to_string() + " in a different place of its record tree");
        return std::nullopt;
      }
      if (top) held->second.slot = slot;
      container.children[slot] = std::move(copy);
      if (held->second.from_target) {
        report.target_replaced.push_back(key);
        held->second.from_target = false;
      } else {
        ++report.overrides_replaced;
      }
    }
    ++(native ? report.native_records_copied : report.override_records_copied);
    return slot;
  }

  Group& ensure_owned_child(Group& container, std::size_t record_slot, const GroupHeader& header) {
    const auto next_slot = record_slot + 1;
    if (next_slot < container.children.size()) {
      auto* following = std::get_if<Group>(&container.children[next_slot]);
      if (following != nullptr && following->header.group_type == header.group_type &&
          following->header.label == header.label) {
        return *following;
      }
    }
    Group created;
    created.header = header;
    const auto inserted = container.children.insert(
        container.children.begin() + static_cast<std::ptrdiff_t>(next_slot), std::move(created));
    return std::get<Group>(*inserted);
  }

  Group* resolve_record_container(Group& dest, const Group& src, std::uint32_t form_id, bool interior_subblock) {
    if (!interior_subblock) return &dest;
    auto header = src.header;
    header.group_type = group_type_of(GroupType::interior_cell_block);
    header.set_label_as_u32((form_id & k_full_local_mask) % 10u);
    auto& block = find_or_add_merge_group(dest, header);
    header.group_type = group_type_of(GroupType::interior_cell_subblock);
    header.set_label_as_u32(((form_id & k_full_local_mask) / 10u) % 10u);
    return &find_or_add_merge_group(block, header);
  }

  void merge_children(const Plugin& source,
                      const PluginFormIdContext& old_context,
                      const FormLinkTypeLookup& lookup,
                      Group& dest,
                      const Group& src) {
    const bool interior_subblock = src.header.group_type == group_type_of(GroupType::interior_cell_subblock);
    for (std::size_t i = 0; i < src.children.size(); ++i) {
      if (const auto* record = std::get_if<Record>(&src.children[i])) {
        const auto* owned = record_child_group(src, i);
        if (owned != nullptr) ++i;
        auto copy = remap_record(source, old_context, lookup, *record);
        if (!copy) continue;
        Group* container = resolve_record_container(dest, src, copy->header.form_id.value(), interior_subblock);
        const auto slot = place(source, *container, *record, std::move(*copy), record->form_key.owner() == source.key);
        if (!slot || owned == nullptr) continue;
        if (const auto header = remap_header(source, old_context, owned->header)) {
          merge_children(source, old_context, lookup, ensure_owned_child(*container, *slot, *header), *owned);
        }
        continue;
      }
      const auto& child = std::get<Group>(src.children[i]);
      const auto type = child.header.group_type;
      if (type == group_type_of(GroupType::interior_cell_block) ||
          type == group_type_of(GroupType::interior_cell_subblock)) {
        merge_children(source, old_context, lookup, dest, child);
      } else if (const auto header = remap_header(source, old_context, child.header)) {
        merge_children(source, old_context, lookup, find_or_add_merge_group(dest, *header), child);
      }
    }
  }

  void apply_source(const Plugin& source) {
    const auto old_context = plugin_form_id_context(source);
    const RecordIndex source_index(source);
    const FormLinkTypeLookup lookup = [&](const FormKey& key) -> std::optional<Signature> {
      if (const auto* own = source_index.find(key)) return own->header.signature;
      if (type_lookup) return type_lookup(key);
      const auto held = target_types.find(key);
      return held == target_types.end() ? std::nullopt : std::optional<Signature>{held->second};
    };
    for (const auto& group : source.groups) {
      if (group.children.empty()) continue;
      auto* top = find_or_create_top_group(next, group.header.top_label());
      touched.insert(group.header.top_label());
      merge_children(source, old_context, lookup, *top, group);
    }
  }
};

void index_target_records(const Plugin& next,
                          bool need_types,
                          std::map<FormKey, HeldMergeRecord>& existing,
                          std::map<FormKey, Signature>& target_types) {
  for (const auto& group : next.groups) {
    if (group.header.group_type != group_type_of(GroupType::top)) continue;
    for (std::size_t i = 0; i < group.children.size(); ++i) {
      if (const auto* held = std::get_if<Record>(&group.children[i])) existing[held->form_key].slot = i;
    }
  }
  for (const auto* record : collect_records(next)) {
    if (record->header.signature == sig_tes4) continue;
    existing.try_emplace(record->form_key);
    if (need_types) target_types.emplace(record->form_key, record->header.signature);
  }
}

}  // namespace

PluginMergeReport merge_plugins(Plugin& target, std::span<const Plugin* const> sources,
                                FormLinkTypeLookup type_lookup) {
  PluginMergeReport report;
  std::set<PluginKey> merged_keys;
  if (const auto invalid = validate_merge_inputs(target, sources, merged_keys)) {
    return stop_merge(report, PluginMergeStatus::invalid_input, *invalid);
  }

  try {
    std::vector<Plugin> copies;
    copies.reserve(sources.size());
    for (const auto* source : sources) {
      copies.push_back(*source);
      assign_record_form_keys(copies.back());
    }
    for (const auto& copy : copies) scan_source(copy, report);
    if (!report.refused.empty()) return stop_merge_refused(report);

    std::vector<const Plugin*> ordered;
    if (!order_merge_sources(copies, merged_keys, ordered)) {
      return stop_merge(report, PluginMergeStatus::invalid_input, "the source plugins list each other as masters in a cycle");
    }

    auto next = target;
    assign_record_form_keys(next);
    detail::require_plugin_decodable(next, "merge into this plugin");

    std::vector<MasterDescriptor> masters;
    if (!collect_merge_masters(next, ordered, merged_keys, masters, report)) {
      return stop_merge(report, PluginMergeStatus::master_limit_exceeded,
                        "the merged plugin would need " + std::to_string(masters.size()) +
                            " masters; the limit is " + std::to_string(k_max_plugin_masters));
    }

    const auto [lowest, highest] = local_form_id_range(next);
    std::set<std::uint32_t> taken;
    std::map<FormKey, FormKey> id_map;
    if (const auto exhausted = plan_merge_form_ids(next, ordered, lowest, highest, taken, id_map, report)) {
      return stop_merge(report, PluginMergeStatus::id_space_exhausted, *exhausted);
    }

    if (masters.size() != next.header.masters.size()) {
      next = remap_plugin_masters(std::move(next), masters);
    }
    const auto new_context = plugin_form_id_context(next);
    std::map<FormKey, HeldMergeRecord> existing;
    std::map<FormKey, Signature> target_types;
    index_target_records(next, !type_lookup, existing, target_types);

    std::set<Signature> touched;
    MergeApplier applier{next, new_context, merged_keys, id_map, type_lookup, existing, target_types, report, touched, {}};
    for (const auto* source : ordered) applier.apply_source(*source);
    if (!report.refused.empty()) return stop_merge_refused(report);

    sort_touched_flat_groups(next, touched);
    const auto highest_taken = taken.empty() ? lowest : *taken.rbegin() + 1u;
    if (highest_taken > (next.header.next_form_id & k_full_local_mask)) {
      set_hedr_next_form_id(next, highest_taken);
    }
    next.original_range.clear();
    for (const auto& master : next.header.masters) report.masters.push_back(master.key);
    target = std::move(next);
    report.status = PluginMergeStatus::merged;
    report.message = "merged " + std::to_string(sources.size()) + " plugin(s)";
    return report;
  } catch (const std::exception& error) {
    return stop_merge(report, PluginMergeStatus::failed, error.what());
  }
}

std::string format_merge_form_id_map(const PluginMergeReport& report) {
  std::string text;
  for (const auto& item : report.moved) {
    text += item.from.to_string() + " -> " + item.to.to_string() + " " + item.signature.to_string() + "\n";
  }
  return text;
}

}  // namespace fo4
