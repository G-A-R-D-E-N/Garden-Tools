#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/core/plugin_key.hpp"
#include "fo4/core/signature.hpp"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4 {

enum class CheckCode {
  invalid_master_index,
  unresolved_link,
  wrong_target_type,
  deleted_target,
  circular_leveled_list,
  schema_preflight,
  branch_starting_topic_not_dial,
  topic_children_not_dial,
  deleted_record_content,
  partial_form_content,
  light_object_id_overflow,
  internal_form_id_mismatch,
  invalid_condition,
  injected_record,
  unsupported_vmad_property,
  results_truncated,
  dialogue_info_count_mismatch,
  dialogue_previous_info_cycle,
  dialogue_previous_info_topic_mismatch,
  dialogue_branch_quest_mismatch,
  dialogue_branch_category_invalid,
  scene_parent_quest_missing,
  scene_action_topic_not_dial,
  scene_action_phase_out_of_range,
  scene_action_alias_unknown,
  scene_action_index_order,
  unresolved_string_id,
  unexpected_subrecord,
  duplicate_form_id,
  null_reference,
  none_reference,
  required_subrecord_missing,
  non_persistent_target,
  flst_invalid_entry,
  quest_owned_package,
  not_a_door_reference,
  alias_forced_none,
  quest_not_in_story_manager,
  condition_stage_invalid,
  perk_rank_exceeds,
  morph_index_not_found,
  face_morph_index_not_found,
  tint_layer_index_not_found,
  race_unresolved_for_index,
  event_enum_invalid,
};

enum class CheckSeverity {
  warning,
  error,
};

struct CheckFinding {
  CheckCode code{CheckCode::unresolved_link};
  CheckSeverity severity{CheckSeverity::error};
  PluginKey plugin;
  FormKey record;
  Signature subrecord{};
  std::size_t offset{0};
  FormKey target;
  std::string message;
  std::string detail;
};

namespace localization {
struct LocalizationTables;
}

struct CheckOptions {
  std::vector<PluginKey> plugins;
  std::size_t limit{0};
  // Constraint: a table set must describe one plugin, so it applies only while a single localized plugin is in scope.
  const localization::LocalizationTables* localization_tables{nullptr};
  bool unexpected_subrecords{false};
  bool suppress_unloaded_master_links{false};
  std::vector<FormKey> records;
  std::vector<Signature> signatures;
};

struct CheckRunSummary {
  bool truncated{false};
};

struct QuestCheckRequest {
  PluginKey plugin;
  FormKey quest;
  std::size_t limit{0};
};

std::string_view check_code_name(CheckCode code) noexcept;
std::string_view check_severity_name(CheckSeverity severity) noexcept;

std::vector<std::vector<FormKey>> find_leveled_list_cycles(
    std::span<const Plugin* const> load_order);

std::vector<CheckFinding> check_load_order(std::span<const Plugin* const> load_order,
                                           const CheckOptions& options = {},
                                           CheckRunSummary* summary = nullptr);

std::vector<CheckFinding> check_quest(std::span<const Plugin* const> load_order,
                                      const QuestCheckRequest& request,
                                      CheckRunSummary* summary = nullptr);

}  // namespace fo4
