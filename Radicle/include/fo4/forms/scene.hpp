#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/schema/ctda.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::forms {
class SceneError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

enum class SceneAuthorStatus {
  ok,
  quest_missing,
  not_local,
  invalid_argument,
  undecodable,
  structure_invalid,
};

struct SceneCreateResult {
  SceneAuthorStatus status{SceneAuthorStatus::structure_invalid};
  FormKey key{};
};

struct SceneSpec {
  std::string editor_id;
  std::uint32_t flags{0};
  std::uint32_t index{0};
};

// Constraint: One repeated LCEP/INTT/SSPN/CITC/CTDA entry in a type-4 Start Scene action.
struct SceneStartSceneEntry {
  FormKey scene;
  std::uint16_t phase_index{0};
  std::optional<std::string> phase_name;
  std::vector<CtdaCondition> conditions;
};

enum class SceneStartSceneStatus {
  ok,
  unchanged,
  record_missing,
  action_missing,
  action_not_start_scene,
  index_out_of_range,
  structure_invalid,
};

// Constraint: the type-4 payload reads as an ordered list; no value means the scene, the action index or the action type does not match.
std::optional<std::vector<SceneStartSceneEntry>> read_scene_start_scenes(const Plugin& plugin,
                                                                        const FormKey& scene,
                                                                        std::size_t action_index);

// Constraint: an inserted or rewritten entry must read back at its index and ordinal, or the plugin is left unchanged.
SceneStartSceneStatus insert_scene_start_scene(Plugin& plugin,
                                               const FormKey& scene,
                                               std::size_t action_index,
                                               std::size_t index,
                                               const SceneStartSceneEntry& entry);

SceneStartSceneStatus update_scene_start_scene(Plugin& plugin,
                                               const FormKey& scene,
                                               std::size_t action_index,
                                               std::size_t index,
                                               const SceneStartSceneEntry& entry);

SceneStartSceneStatus remove_scene_start_scene(Plugin& plugin,
                                               const FormKey& scene,
                                               std::size_t action_index,
                                               std::size_t index);

// Constraint: the quest must be local to the plugin, and the new SCEN is appended last in the quest children group.
SceneCreateResult create_scene(Plugin& plugin, const FormKey& quest, const SceneSpec& spec);

// Constraint: the editor-id overload appends a bare SCEN with no phases, which the authoring API cannot express.
FormKey create_scene(Plugin& plugin, const FormKey& quest, std::string_view editor_id);

class SccoError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// Constraint: a Scene Layout entry is one SNAM scene link plus its 8-byte XNAM coordinate,
// Constraint: so this adds both at the end of the leading pair run or changes no bytes at all. Returns false when the SCCO record is missing.
bool add_scco_scene(Plugin& plugin,
                    const FormKey& scco,
                    const FormKey& scene,
                    std::int32_t x,
                    std::int32_t y);

// Constraint: scene_index counts SNAM/XNAM pairs in file order from the run start, so
// Constraint: removing one pair leaves the VNAM markers and Original Coordinates tail untouched. Returns false when the SCCO record or scene pair is missing.
bool remove_scco_scene(Plugin& plugin, const FormKey& scco, std::size_t scene_index);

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
}  // namespace fo4::forms
