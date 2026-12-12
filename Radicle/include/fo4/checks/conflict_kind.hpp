#pragma once

#include "fo4/checks/modgroups.hpp"
#include "fo4/plugin_core/conflict_graph.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/xedit_conflict_priorities.hpp"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4 {

enum class ConflictCategory {
  unknown,
  only_one,
  no_conflict,
  benign,
  override_,
  conflict,
  critical,
};

enum class ConflictRole {
  unknown,
  ignored,
  identical_to_master,
  only_one,
  hidden_by_modgroup,
  master,
  benign,
  override_,
  identical_to_master_wins,
  wins,
  loses,
};

struct SubrecordConflict {
  Signature signature{};
  std::size_t ordinal{0};
  ConflictCategory category{ConflictCategory::unknown};
  std::vector<ConflictRole> roles;
};

struct FieldConflict {
  std::string path;
  ConflictCategory category{ConflictCategory::unknown};
  std::vector<ConflictRole> roles;
};

struct RecordConflict {
  FormKey key;
  ConflictCategory category{ConflictCategory::unknown};
  std::vector<ConflictRole> roles;
  std::vector<SubrecordConflict> subrecords;
  std::vector<FieldConflict> fields;
};

std::string_view conflict_category_name(ConflictCategory category) noexcept;
std::string_view conflict_role_name(ConflictRole role) noexcept;

struct ConflictQuery {
  std::span<const Plugin* const> load_order;
  FormKey key;
  ConflictPriority record_priority{ConflictPriority::normal};
  std::span<const ConflictPriorityRule> priorities{};
  std::span<const ModGroupHide> modgroup_hides{};
};

struct FieldValueGroup {
  std::vector<PluginKey> plugins;
};

struct FieldComparison {
  Signature signature{};
  std::size_t ordinal{0};
  std::vector<FieldValueGroup> groups;
};

struct RecordComparison {
  FormKey key;
  std::vector<FieldValueGroup> record_groups;
  std::vector<FieldComparison> fields;
};

RecordComparison compare_record_across_plugins(
    const ConflictGraph& graph,
    std::span<const Plugin* const> load_order,
    const FormKey& key,
    std::span<const ConflictPriorityRule> priorities = {});

std::vector<RecordComparison> compare_conflicts_across_plugins(
    const ConflictGraph& graph,
    std::span<const Plugin* const> load_order,
    std::span<const ConflictPriorityRule> priorities = {});

RecordConflict classify_record_conflict(const ConflictGraph& graph, const ConflictQuery& query);

std::vector<RecordConflict> classify_conflicts(const ConflictGraph& graph,
                                               std::span<const Plugin* const> load_order,
                                               std::span<const ConflictPriorityRule> priorities = {},
                                               std::span<const ModGroupHide> modgroup_hides = {});

}  // namespace fo4
