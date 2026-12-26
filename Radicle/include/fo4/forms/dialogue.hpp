#pragma once

#include "fo4/plugin_core/container.hpp"
#include "fo4/schema/ctda.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::forms {
enum class DialogueAuthorStatus {
  ok,
  quest_missing,
  branch_missing,
  topic_missing,
  info_missing,
  not_local,
  invalid_argument,
  localized_unsupported,
  undecodable,
  structure_invalid,
};

struct DialogueCreateResult {
  DialogueAuthorStatus status{DialogueAuthorStatus::structure_invalid};
  FormKey key{};
};

struct DialogueBranchSpec {
  std::string editor_id;
  std::uint32_t category{0};
  std::uint32_t flags{0};
};

struct DialogueTopicSpec {
  std::string editor_id;
  std::string name;
  float priority{50.0f};
  std::optional<FormKey> branch;
  std::optional<FormKey> keyword;
  std::uint8_t topic_flags{0};
  std::uint8_t category{0};
  std::uint16_t subtype{0};
  std::string subtype_name;
};

struct DialogueResponseSpec {
  std::string text;
  std::string script_notes;
  std::optional<FormKey> emotion;
  std::optional<FormKey> sound;
  std::uint8_t number{1};
  std::uint16_t interrupt_percent{0};
  std::int32_t camera_target_alias{-1};
  std::int32_t camera_location_alias{-1};
};

inline constexpr double k_info_reset_units_per_hour = 2730.625;
inline constexpr std::uint16_t k_info_no_parent_stage = 0xFFFFu;

struct DialogueInfoSpec {
  std::uint16_t flags{0};
  std::uint16_t reset_hours{0};
  std::vector<DialogueResponseSpec> responses;
  std::vector<CtdaCondition> conditions;
  std::optional<std::uint16_t> set_stage_on_begin;
  std::optional<std::uint16_t> set_stage_on_end;
};

struct DialogueInfoPatch {
  std::optional<std::uint16_t> flags;
  std::optional<std::uint16_t> reset_hours;
  std::optional<std::vector<DialogueResponseSpec>> responses;
  std::optional<std::vector<CtdaCondition>> conditions;
  std::optional<std::uint16_t> set_stage_on_begin;
  std::optional<std::uint16_t> set_stage_on_end;
};

// Constraint: the quest must be local to the plugin.
DialogueCreateResult create_dialogue_branch(Plugin& plugin,
                                            const FormKey& quest,
                                            const DialogueBranchSpec& spec);

// Constraint: the new DIAL goes before the first SCEN and starts with TIFC 0.
DialogueCreateResult create_dialogue_topic(Plugin& plugin,
                                           const FormKey& quest,
                                           const DialogueTopicSpec& spec);

DialogueAuthorStatus set_dialogue_branch_start(Plugin& plugin,
                                               const FormKey& branch,
                                               const FormKey& topic);

// Constraint: the INFO is appended last and the topic's TIFC is rewritten.
DialogueCreateResult create_dialogue_info(Plugin& plugin,
                                          const FormKey& topic,
                                          const DialogueInfoSpec& spec);

// Constraint: full replace of ENAM, the response run and the condition run; an unset stage keeps the existing TIQS half; PNAM and the chain position are kept.
DialogueAuthorStatus update_dialogue_info(Plugin& plugin,
                                          const FormKey& info,
                                          const DialogueInfoSpec& spec);

// Constraint: an unset field keeps its subrecords, an empty list clears its run, a null stage clears its TIQS half, and TIQS is removed when both halves are none; PNAM and the chain position are kept.
DialogueAuthorStatus update_dialogue_info(Plugin& plugin,
                                          const FormKey& info,
                                          const DialogueInfoPatch& patch);

// Constraint: the following INFO is relinked and an empty topic group is dropped.
DialogueAuthorStatus remove_dialogue_info(Plugin& plugin, const FormKey& info);

struct InfoParentStagesRead {
  std::optional<std::uint16_t> on_begin;
  std::optional<std::uint16_t> on_end;
};

struct DialogueResponseRead {
  std::uint32_t emotion{0xFFFFFFFFu};
  std::uint8_t number{0};
  std::uint32_t sound{0};
  std::uint8_t unknown{0};
  std::uint16_t interrupt_percent{0};
  std::int32_t camera_target_alias{-1};
  std::int32_t camera_location_alias{-1};
  const Subrecord* text{nullptr};
  std::uint32_t speaker_idle{0};
  std::uint32_t listener_idle{0};
  std::uint32_t camera_path{0};
  std::optional<std::uint16_t> idle_interrupt_percent;
};

struct DialogueInfoRead {
  const Record* record{nullptr};
  std::uint16_t flags{0};
  std::uint16_t reset_time_encoded{0};
  double reset_hours{0.0};
  std::uint32_t previous{0};
  std::optional<InfoParentStagesRead> parent_stages;
  const Subrecord* prompt{nullptr};
  std::vector<DialogueResponseRead> responses;
};

struct DialogueBranchRead {
  const Record* record{nullptr};
  std::uint32_t category{0};
  std::uint32_t flags{0};
  std::uint32_t topic{0};
};

struct DialogueTopicRead {
  const Record* record{nullptr};
  float priority{0.0f};
  std::uint32_t branch{0};
  std::uint32_t keyword{0};
  std::uint8_t topic_flags{0};
  std::uint8_t category{0};
  std::uint16_t subtype{0};
  const Subrecord* subtype_name{nullptr};
  const Subrecord* name{nullptr};
  std::vector<DialogueInfoRead> infos;
};

struct QuestDialogueRead {
  std::vector<DialogueBranchRead> branches;
  std::vector<DialogueTopicRead> topics;
};

QuestDialogueRead read_quest_dialogue(const Plugin& plugin, const Record& quest);

// Constraint: line is Windows-1252 text; a segment ends at the last . ! or ? within limit, else the last space, else a hard cut at limit, and no segment is blank.
std::vector<std::string> split_response_line(std::string_view line, std::size_t limit);

struct DialogueBulkSpec {
  DialogueTopicSpec topic;
  // Constraint: UTF-8 lines that Windows-1252 can hold; each one becomes one INFO whose responses are its segments.
  std::vector<std::string> lines;
  std::size_t max_chars{160};
};

struct DialogueBulkResult {
  DialogueAuthorStatus status{DialogueAuthorStatus::structure_invalid};
  std::string message;
  FormKey topic{};
  std::vector<FormKey> infos;
  std::vector<std::vector<std::string>> responses;
};

// Constraint: all or nothing; the plugin is left untouched unless the status is ok. max_chars is 1 to 4000 and a line may need at most 255 responses.
DialogueBulkResult create_dialogue_topic_bulk(Plugin& plugin, const FormKey& quest, const DialogueBulkSpec& spec);
// Constraint: edits `staged` in place and can leave it partly edited on failure; the caller discards it then.
DialogueBulkResult stage_dialogue_topic_bulk(Plugin& staged, const FormKey& quest, const DialogueBulkSpec& spec);

}  // namespace fo4::forms
