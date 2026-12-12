#pragma once

#include "fo4/forms/quest.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace fo4::quest {

enum class QuestScope {
  dialogue,
  story_manager,
  log_entry,
  objective_target,
  alias,
  stages,
  objectives,
  aliases,
};

struct QuestConditionList {
  QuestScope scope{QuestScope::dialogue};
  std::size_t primary{0};
  std::size_t secondary{0};
  bool supported{true};
  std::vector<CtdaCondition> conditions;
};

struct QuestUnsupported {
  QuestScope scope{QuestScope::dialogue};
  std::size_t primary{0};
  std::size_t secondary{0};
  std::size_t member{0};
  Signature signature{};
  std::string reason;
};

struct QuestStructure {
  bool stages_supported{false};
  bool objectives_supported{false};
  bool aliases_supported{false};
  forms::QuestStages stages;
  forms::QuestObjectives objectives;
  forms::QuestAliases aliases;
  std::vector<QuestConditionList> condition_lists;
  std::vector<QuestUnsupported> unsupported;
};

QuestStructure read_quest_structure(const Plugin& plugin, const FormKey& quest);
QuestStructure read_quest_structure(const RecordIndex& index, const FormKey& quest);

inline constexpr std::size_t k_story_manager_no_index = (std::numeric_limits<std::size_t>::max)();

inline constexpr std::uint32_t k_story_manager_flag_random = 0x00000001u;
inline constexpr std::uint32_t k_story_manager_flag_warn_no_child_quest = 0x00000002u;
inline constexpr std::uint32_t k_story_manager_flag_do_all_before_repeating = 0x00010000u;
inline constexpr std::uint32_t k_story_manager_flag_shares_event = 0x00020000u;
inline constexpr std::uint32_t k_story_manager_flag_num_quests_to_run = 0x00040000u;

enum class StoryManagerNodeKind : std::uint8_t {
  branch = 0,
  quest = 1,
  event = 2,
};

struct StoryManagerQuestEntry {
  FormKey quest;
  std::optional<float> hours_until_reset;
};

struct StoryManagerNode {
  FormKey key;
  StoryManagerNodeKind kind{StoryManagerNodeKind::branch};
  std::string editor_id;
  std::optional<FormKey> parent_node;
  std::optional<FormKey> previous_node;
  std::uint32_t flags{0};
  std::optional<std::uint32_t> max_concurrent_quests;
  std::optional<std::uint32_t> event_type;
  std::optional<std::uint32_t> num_quests_to_run;
  std::optional<float> hours_until_reset;
  std::vector<CtdaCondition> conditions;
  std::vector<StoryManagerQuestEntry> quests;
  std::size_t unresolved_link_count{0};
};

struct StoryManagerTreeNode {
  StoryManagerNode node;
  std::string source_plugin;
  std::size_t parent_index{k_story_manager_no_index};
  std::vector<std::size_t> children;
};

struct StoryManagerTree {
  std::vector<StoryManagerTreeNode> nodes;
  std::vector<std::size_t> roots;
};

StoryManagerNode read_story_manager_node(const Plugin& plugin, const FormKey& node);
StoryManagerTree build_story_manager_tree(std::vector<StoryManagerTreeNode> entries);
StoryManagerTree read_story_manager_tree(const Plugin& plugin);

}
