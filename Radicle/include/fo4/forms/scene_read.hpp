#pragma once

#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/schema/ctda.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace fo4::forms {

struct SceneQuestStages {
  std::int16_t on_start{0};
  std::int16_t on_completion{0};
};

struct ScenePhaseRead {
  const Subrecord* name{nullptr};
  std::optional<std::uint32_t> editor_width;
  std::optional<std::uint16_t> flags;
  std::optional<SceneQuestStages> quest_stages;
  std::optional<std::vector<CtdaCondition>> start_conditions;
  std::optional<std::vector<CtdaCondition>> completion_conditions;
};

struct SceneActorRead {
  std::int32_t alias{0};
  std::uint32_t flags{0};
  std::uint32_t behavior_flags{0};
};

struct SceneStartSceneRead {
  std::uint32_t scene{0};
  std::optional<std::uint16_t> phase_index;
};

struct SceneActionPayloadRead {
  std::optional<float> camera_fov;
  std::optional<float> camera_rate_of_change;
  std::optional<float> looping_max;
  std::optional<float> looping_min;
  std::optional<std::uint32_t> emotion_type;
  std::optional<std::uint32_t> emotion_value;
  std::optional<std::int32_t> dialogue_target_actor;
  std::optional<float> timer_max;
  std::optional<float> timer_min;
  std::optional<SceneQuestStages> quest_stages;
  std::vector<std::int32_t> headtracking;
  std::vector<std::int32_t> npc_headtracking;
  std::vector<SceneStartSceneRead> start_scenes;
};

struct SceneActionRead {
  std::uint16_t type{0};
  const Subrecord* name{nullptr};
  std::optional<std::int32_t> actor_alias;
  std::optional<std::uint32_t> action_index;
  std::optional<std::uint32_t> flags;
  std::optional<std::uint32_t> start_phase;
  std::optional<std::uint32_t> end_phase;
  std::span<const Subrecord> payload_subrecords;
  SceneActionPayloadRead payload;
  std::vector<std::uint32_t> topic_links;
};

struct SceneRead {
  std::optional<std::uint32_t> flags;
  std::vector<ScenePhaseRead> phases;
  std::vector<SceneActorRead> actors;
  std::vector<SceneActionRead> actions;
  std::optional<std::uint32_t> parent_quest;
  std::optional<std::uint32_t> template_scene;
  std::optional<std::uint32_t> last_action_index;
  std::optional<std::uint32_t> scene_index;
  const Subrecord* notes{nullptr};
  std::optional<float> camera_distance_override;
  std::optional<float> dialogue_distance_override;
  std::optional<float> fov_override;
};

std::optional<SceneRead> read_scene(const Record& record);

}
