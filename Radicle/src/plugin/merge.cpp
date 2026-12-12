#include "fo4/plugin/merge.hpp"

#include "child_groups.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/form_links.hpp"

#include <algorithm>
#include <cstddef>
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

}  // namespace

PluginMergeReport merge_plugins(Plugin& target, std::span<const Plugin* const> sources,
                                FormLinkTypeLookup type_lookup) {
  PluginMergeReport report;
  const auto stop = [&](PluginMergeStatus status, std::string message) {
    auto refused = std::move(report.refused);
    report = PluginMergeReport{};
    report.refused = std::move(refused);
    report.status = status;
    report.message = std::move(message);
    return report;
  };
  const auto stop_refused = [&] {
    return stop(PluginMergeStatus::refused,
                std::to_string(report.refused.size()) + " record(s) cannot be merged; nothing was changed");
  };

  if (sources.empty()) return stop(PluginMergeStatus::invalid_input, "choose at least one source plugin");
  std::set<PluginKey> merged_keys;
  for (const auto* source : sources) {
    if (source == nullptr) return stop(PluginMergeStatus::invalid_input, "a source plugin is missing");
    if (source->key == target.key) {
      return stop(PluginMergeStatus::invalid_input, "the target cannot also be a source");
    }
    if (!merged_keys.insert(source->key).second) {
      return stop(PluginMergeStatus::invalid_input,
                  "source " + std::string(source->key.filename()) + " is listed twice");
    }
  }
  if (target.header.tes4_flags.is_localized()) {
    return stop(PluginMergeStatus::invalid_input, "the target plugin is localized; its string tables are not merged");
  }
  for (const auto* source : sources) {
    if (lists_master(*source, target.key)) {
      return stop(PluginMergeStatus::invalid_input, "source " + std::string(source->key.filename()) +
                                                         " lists the target as a master");
    }
  }
  for (const auto& key : merged_keys) {
    if (lists_master(target, key)) {
      return stop(PluginMergeStatus::invalid_input,
                  "the target lists source " + std::string(key.filename()) + " as a master");
    }
  }

  try {
    std::vector<Plugin> copies;
    copies.reserve(sources.size());
    for (const auto* source : sources) {
      copies.push_back(*source);
      assign_record_form_keys(copies.back());
    }
    for (const auto& copy : copies) scan_source(copy, report);
    if (!report.refused.empty()) return stop_refused();

    std::vector<const Plugin*> ordered;
    {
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
        if (!progressed) {
          return stop(PluginMergeStatus::invalid_input, "the source plugins list each other as masters in a cycle");
        }
      }
    }

    auto next = target;
    assign_record_form_keys(next);
    detail::require_plugin_decodable(next, "merge into this plugin");

    std::vector<MasterDescriptor> masters;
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
    if (masters.size() > k_max_plugin_masters) {
      return stop(PluginMergeStatus::master_limit_exceeded,
                  "the merged plugin would need " + std::to_string(masters.size()) +
                      " masters; the limit is " + std::to_string(k_max_plugin_masters));
    }

    const auto id_range = local_form_id_range(next);
    const std::uint32_t lowest = id_range.first;
    const std::uint32_t highest = id_range.second;
    std::set<std::uint32_t> taken;
    for (const auto* record : collect_records(next)) {
      if (record->header.signature == sig_tes4 || record->form_key.owner() != next.key) continue;
      taken.insert(record->form_key.local().value());
    }

    struct Pending {
      FormKey key;
      Signature signature{};
    };
    std::map<FormKey, FormKey> id_map;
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
        return stop(PluginMergeStatus::id_space_exhausted,
                    "the target plugin has no free FormID left for " + item.key.to_string());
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

    if (masters.size() != next.header.masters.size()) {
      next = remap_plugin_masters(std::move(next), masters);
    }
    const auto new_context = plugin_form_id_context(next);
    struct Held {
      std::size_t slot{static_cast<std::size_t>(-1)};
      bool from_target{true};
    };
    std::map<FormKey, Held> existing;
    std::map<FormKey, Signature> target_types;
    for (const auto& group : next.groups) {
      if (group.header.group_type != static_cast<std::int32_t>(GroupType::top)) continue;
      for (std::size_t i = 0; i < group.children.size(); ++i) {
        if (const auto* held = std::get_if<Record>(&group.children[i])) existing[held->form_key].slot = i;
      }
    }
    for (const auto* record : collect_records(next)) {
      if (record->header.signature == sig_tes4) continue;
      existing.try_emplace(record->form_key);
      if (!type_lookup) target_types.emplace(record->form_key, record->header.signature);
    }

    std::optional<FormKey> missed;
    const FormKeyTranslator translate = [&](const FormKey& key) -> std::optional<FormKey> {
      const auto found = id_map.find(key);
      if (found != id_map.end()) return found->second;
      if (merged_keys.contains(key.owner()) && !missed) missed = key;
      return std::nullopt;
    };
    std::set<Signature> touched;
    constexpr auto k_no_slot = static_cast<std::size_t>(-1);
    const auto group_type_of = [](GroupType type) { return static_cast<std::int32_t>(type); };
    const auto sorts_after = [&](const Group& group, const GroupHeader& header) {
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
    };
    const auto find_or_add_group = [&](Group& parent, const GroupHeader& header) -> Group& {
      auto position = parent.children.end();
      for (auto it = parent.children.begin(); it != parent.children.end(); ++it) {
        auto* group = std::get_if<Group>(&*it);
        if (group == nullptr) continue;
        if (group->header.group_type == header.group_type && group->header.label == header.label) return *group;
        if (position == parent.children.end() && sorts_after(*group, header)) position = it;
      }
      Group created;
      created.header = header;
      return std::get<Group>(*parent.children.insert(position, std::move(created)));
    };

    for (const auto* source : ordered) {
      const auto old_context = plugin_form_id_context(*source);
      const RecordIndex source_index(*source);
      const FormLinkTypeLookup lookup = [&](const FormKey& key) -> std::optional<Signature> {
        if (const auto* own = source_index.find(key)) return own->header.signature;
        if (type_lookup) return type_lookup(key);
        const auto held = target_types.find(key);
        if (held == target_types.end()) return std::nullopt;
        return held->second;
      };

      const auto remap_record = [&](const Record& record) -> std::optional<Record> {
        auto key = record.form_key;
        Record copy = record;
        missed.reset();
        try {
          if (const auto moved = translate(key)) key = *moved;
          copy.subrecords.own_record_bytes();
          copy.form_key = key;
          copy.header.form_id = encode_plugin_form_id(key, new_context);
          remap_record_form_links_by_key(copy, old_context, new_context, translate, lookup);
        } catch (const FormIdError&) {
          if (!missed) throw;
        }
        if (missed) {
          refuse_record(report, *source, record,
                        "refers to " + missed->to_string() + ", which " +
                            std::string(missed->owner().filename()) + " does not define");
          return std::nullopt;
        }
        copy.original_range.clear();
        copy.header.data_size = 0;
        copy.uncompressed_size = 0;
        return copy;
      };

      const auto remap_header = [&](const GroupHeader& original) -> std::optional<GroupHeader> {
        auto header = original;
        if (!group_label_is_form_id(header.group_type)) return header;
        missed.reset();
        try {
          auto key = resolve_plugin_form_id(RawFormId{header.label_as_u32()}, old_context);
          if (const auto moved = translate(key)) key = *moved;
          if (missed) throw FormIdError("child GRUP label names a record the plugin does not define");
          header.set_label_as_u32(encode_plugin_form_id(key, new_context).value());
        } catch (const FormIdError& error) {
          refuse_plugin(report, *source,
                        missed ? "a child GRUP is labelled with " + missed->to_string() + ", which " +
                                     std::string(missed->owner().filename()) + " does not define"
                               : std::string("a child GRUP label cannot be resolved: ") + error.what());
          return std::nullopt;
        }
        return header;
      };

      const auto place = [&](Group& container, const Record& original, Record&& copy, bool native)
          -> std::optional<std::size_t> {
        const auto key = copy.form_key;
        const bool top = container.header.group_type == group_type_of(GroupType::top);
        const auto held = existing.find(key);
        std::size_t slot = k_no_slot;
        if (held == existing.end()) {
          slot = container.children.size();
          existing.emplace(key, Held{top ? slot : k_no_slot, false});
          container.children.emplace_back(std::move(copy));
        } else {
          const auto holds_key = [&](std::size_t index) {
            const auto* current = index < container.children.size() ? std::get_if<Record>(&container.children[index]) : nullptr;
            return current != nullptr && current->form_key == key;
          };
          if (top && holds_key(held->second.slot)) {
            slot = held->second.slot;
          } else {
            for (std::size_t i = 0; i < container.children.size(); ++i) {
              if (holds_key(i)) {
                slot = i;
                break;
              }
            }
          }
          if (slot == k_no_slot) {
            refuse_record(report, *source, original,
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
      };

      std::function<void(Group&, const Group&)> merge_children = [&](Group& dest, const Group& src) {
        const bool interior_subblock = src.header.group_type == group_type_of(GroupType::interior_cell_subblock);
        for (std::size_t i = 0; i < src.children.size(); ++i) {
          if (const auto* record = std::get_if<Record>(&src.children[i])) {
            const auto* owned = record_child_group(src, i);
            if (owned != nullptr) ++i;
            auto copy = remap_record(*record);
            if (!copy) continue;
            const auto form_id = copy->header.form_id.value();
            Group* container = &dest;
            if (interior_subblock) {
              auto header = src.header;
              header.group_type = group_type_of(GroupType::interior_cell_block);
              header.set_label_as_u32((form_id & k_full_local_mask) % 10u);
              auto& block = find_or_add_group(dest, header);
              header.group_type = group_type_of(GroupType::interior_cell_subblock);
              header.set_label_as_u32(((form_id & k_full_local_mask) / 10u) % 10u);
              container = &find_or_add_group(block, header);
            }
            const auto native = record->form_key.owner() == source->key;
            const auto slot = place(*container, *record, std::move(*copy), native);
            if (!slot || owned == nullptr) continue;
            const auto header = remap_header(owned->header);
            if (!header) continue;
            const auto next_slot = *slot + 1;
            Group* child = nullptr;
            if (next_slot < container->children.size()) {
              auto* following = std::get_if<Group>(&container->children[next_slot]);
              if (following != nullptr && following->header.group_type == header->group_type &&
                  following->header.label == header->label) {
                child = following;
              }
            }
            if (child == nullptr) {
              Group created;
              created.header = *header;
              const auto inserted = container->children.insert(
                  container->children.begin() + static_cast<std::ptrdiff_t>(next_slot), std::move(created));
              child = &std::get<Group>(*inserted);
            }
            merge_children(*child, *owned);
            continue;
          }
          const auto& child = std::get<Group>(src.children[i]);
          const auto type = child.header.group_type;
          if (type == group_type_of(GroupType::interior_cell_block) ||
              type == group_type_of(GroupType::interior_cell_subblock)) {
            merge_children(dest, child);
            continue;
          }
          if (const auto header = remap_header(child.header)) {
            merge_children(find_or_add_group(dest, *header), child);
          }
        }
      };

      for (const auto& group : source->groups) {
        if (group.children.empty()) continue;
        auto* top = find_or_create_top_group(next, group.header.top_label());
        touched.insert(group.header.top_label());
        merge_children(*top, group);
      }
    }

    if (!report.refused.empty()) return stop_refused();

    for (const auto signature : touched) {
      for (auto& group : next.groups) {
        if (group.header.group_type != static_cast<std::int32_t>(GroupType::top) ||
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
    return stop(PluginMergeStatus::failed, error.what());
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
