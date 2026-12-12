#pragma once

#include "fo4/plugin_core/container.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace fo4::forms {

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

}
