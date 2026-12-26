#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/core/plugin_key.hpp"
#include "fo4/plugin_core/conflict_graph.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/xedit_conflict_priorities.hpp"

namespace fo4 {

struct ModGroupItem {
  std::string filename;
  std::vector<std::uint32_t> crc32s;
  bool optional{false};
  bool target{true};
  bool source{true};
  bool forbidden{false};
  bool ignore_order{false};
  bool ignore_order_in_block{false};
};

struct ModGroup {
  std::string name;
  std::vector<ModGroupItem> items;
  bool enabled{true};
};

struct ModGroupModule {
  PluginKey key;
  std::size_t load_order{0};
  std::optional<std::uint32_t> crc32;
};

enum class ModGroupMessageLevel { hint, warning, error };

struct ModGroupMessage {
  ModGroupMessageLevel level{ModGroupMessageLevel::hint};
  std::string text;
};

struct ModGroupStatus {
  bool valid{false};
  std::size_t present{0};
  std::vector<ModGroupMessage> messages;
};

struct ModGroupHide {
  PluginKey source;
  PluginKey target;
};

std::string_view mod_group_level_name(ModGroupMessageLevel level) noexcept;

// Invariant: input is xEdit .modgroups text and lines before the first [section], blank lines and ; lines are skipped.
std::vector<ModGroup> parse_mod_groups(std::string_view text);
std::string format_mod_group(const ModGroup& group);
std::string format_mod_groups(std::span<const ModGroup> groups);

// Requires: modules lists the loaded plugins in load order with their file CRC-32.
ModGroupStatus check_mod_group(const ModGroup& group, std::span<const ModGroupModule> modules);
std::vector<ModGroupHide> active_mod_group_hides(std::span<const ModGroup> groups,
                                                 std::span<const ModGroupModule> modules);

// Invariant: add writes the current CRC into a present item that lists none, update appends it to an item whose list lacks it; forbidden items are never touched.
bool update_mod_group_crcs(ModGroup& group,
                           std::span<const ModGroupModule> modules,
                           bool add,
                           bool update);

// Requires: plugin_paths are loaded plugin files; every distinct <stem>.modgroups beside one is read once, in order, and a group name seen earlier wins.
std::vector<ModGroup> load_mod_groups_beside(std::span<const std::filesystem::path> plugin_paths);

std::uint32_t crc32_of(std::span<const std::byte> bytes) noexcept;
std::optional<std::uint32_t> file_crc32(const std::filesystem::path& path);

}  // namespace fo4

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
