#pragma once

#include "fo4/plugin_core/container.hpp"
#include "fo4/core/signature.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <variant>

namespace fo4 {

inline bool is_supported_renumber_group_type(std::int32_t type) {
  return type >= static_cast<std::int32_t>(GroupType::top) &&
         type <= static_cast<std::int32_t>(GroupType::quest_children);
}

inline void collect_supported_renumber_records(const Group& group,
                                               bool path_supported,
                                               std::set<FormKey>& supported) {
  const bool here = path_supported && is_supported_renumber_group_type(group.header.group_type);
  for (const auto& child : group.children) {
    if (const auto* nested = std::get_if<Group>(&child)) {
      collect_supported_renumber_records(*nested, here, supported);
    } else if (here) {
      supported.insert(std::get<Record>(child).form_key);
    }
  }
}

inline std::set<FormKey> collect_supported_renumber_records(const Plugin& plugin) {
  std::set<FormKey> supported;
  for (const auto& group : plugin.groups) {
    collect_supported_renumber_records(group, true, supported);
  }
  return supported;
}

inline bool is_owned_child_group_type(std::int32_t type) {
  return type == static_cast<std::int32_t>(GroupType::world_children) ||
         type == static_cast<std::int32_t>(GroupType::cell_children) ||
         type == static_cast<std::int32_t>(GroupType::topic_children);
}

inline const Group* owned_child_group(const Group& parent, std::size_t record_index) {
  if (record_index + 1 >= parent.children.size()) return nullptr;
  const auto* next = std::get_if<Group>(&parent.children[record_index + 1]);
  return next != nullptr && is_owned_child_group_type(next->header.group_type) ? next : nullptr;
}

inline const Group* quest_child_group(const Group& parent, std::size_t record_index) {
  if (record_index + 1 >= parent.children.size()) return nullptr;
  const auto* next = std::get_if<Group>(&parent.children[record_index + 1]);
  return next != nullptr && next->header.group_type == static_cast<std::int32_t>(GroupType::quest_children)
             ? next
             : nullptr;
}

inline const Group* record_child_group(const Group& parent, std::size_t record_index) {
  const auto& record = std::get<Record>(parent.children[record_index]);
  const auto* child = owned_child_group(parent, record_index);
  if (child == nullptr && record.header.signature == sig_qust) child = quest_child_group(parent, record_index);
  return child != nullptr && child->header.label_as_u32() == record.header.form_id.value() ? child : nullptr;
}

inline Group* ensure_u32_sorted_group(std::vector<GroupChild>& children, GroupType type, std::uint32_t label) {
  const auto raw_type = static_cast<std::int32_t>(type);
  auto insert_at = children.end();
  for (auto it = children.begin(); it != children.end(); ++it) {
    auto* group = std::get_if<Group>(&*it);
    if (group == nullptr || group->header.group_type != raw_type) continue;
    const auto existing = group->header.label_as_u32();
    if (existing == label) return group;
    if (existing > label && insert_at == children.end()) insert_at = it;
  }
  Group created;
  created.header.group_type = raw_type;
  created.header.set_label_as_u32(label);
  return &std::get<Group>(*children.emplace(insert_at, std::move(created)));
}

inline bool extract_interior_cell_from_block(Group& block,
                                             const FormKey& cell_key,
                                             std::uint32_t want_block,
                                             std::uint32_t want_subblock,
                                             std::optional<Record>& moved_cell,
                                             std::optional<Group>& moved_children) {
  for (std::size_t si = 0; si < block.children.size(); ++si) {
    auto* subblock = std::get_if<Group>(&block.children[si]);
    if (subblock == nullptr ||
        subblock->header.group_type != static_cast<std::int32_t>(GroupType::interior_cell_subblock)) {
      continue;
    }
    for (std::size_t ri = 0; ri < subblock->children.size(); ++ri) {
      const auto* record = std::get_if<Record>(&subblock->children[ri]);
      if (record == nullptr || record->form_key != cell_key) continue;
      if (block.header.label_as_u32() == want_block && subblock->header.label_as_u32() == want_subblock) {
        return true;
      }
      moved_cell = std::move(std::get<Record>(subblock->children[ri]));
      auto stop = ri + 1;
      if (record_child_group(*subblock, ri) != nullptr) {
        moved_children = std::move(std::get<Group>(subblock->children[ri + 1]));
        stop = ri + 2;
      }
      subblock->children.erase(subblock->children.begin() + static_cast<std::ptrdiff_t>(ri),
                               subblock->children.begin() + static_cast<std::ptrdiff_t>(stop));
      if (subblock->children.empty()) {
        block.children.erase(block.children.begin() + static_cast<std::ptrdiff_t>(si));
      }
      return true;
    }
  }
  return false;
}

inline void relocate_interior_cell_if_needed(Plugin& plugin, const FormKey& cell_key, std::uint32_t new_object_id) {
  const auto want_block = new_object_id % 10u;
  const auto want_subblock = (new_object_id / 10u) % 10u;
  for (auto& top : plugin.groups) {
    if (top.header.group_type != static_cast<std::int32_t>(GroupType::top) ||
        top.header.top_label() != sig_cell) {
      continue;
    }
    for (std::size_t bi = 0; bi < top.children.size(); ++bi) {
      auto* block = std::get_if<Group>(&top.children[bi]);
      if (block == nullptr ||
          block->header.group_type != static_cast<std::int32_t>(GroupType::interior_cell_block)) {
        continue;
      }
      std::optional<Record> moved_cell;
      std::optional<Group> moved_children;
      if (!extract_interior_cell_from_block(*block, cell_key, want_block, want_subblock, moved_cell, moved_children)) {
        continue;
      }
      if (!moved_cell.has_value()) return;
      if (block->children.empty()) top.children.erase(top.children.begin() + static_cast<std::ptrdiff_t>(bi));
      auto* dst_block = ensure_u32_sorted_group(top.children, GroupType::interior_cell_block, want_block);
      auto* dst_subblock =
          ensure_u32_sorted_group(dst_block->children, GroupType::interior_cell_subblock, want_subblock);
      dst_subblock->children.emplace_back(std::move(*moved_cell));
      if (moved_children.has_value()) dst_subblock->children.emplace_back(std::move(*moved_children));
      plugin.original_structure_fingerprint = 0;
      return;
    }
  }
}

}  // namespace fo4
