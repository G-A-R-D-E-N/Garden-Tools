#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "fo4/core/signature.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/schema/vmad.hpp"

namespace fo4 {

struct ScenePayloadPath {
  std::string_view path;
  Signature signature;
  bool link;
};

enum class ScenePart {
  phase,
  actor,
  action,
};

ScalarMutationStatus set_scene_scalar(Plugin& plugin,
                                      const FormKey& scene,
                                      std::string_view path,
                                      std::size_t group_index,
                                      std::string_view value);

FormLinkFieldMutationStatus set_scene_formlink(Plugin& plugin,
                                               const FormKey& scene,
                                               std::string_view path,
                                               const FormKey& target);

FormLinkFieldMutationStatus set_scene_action_formlink(Plugin& plugin,
                                                      const FormKey& scene,
                                                      std::size_t index,
                                                      std::string_view path,
                                                      const FormKey& target);

struct SceneActionCamera { float fov; float rate; };
struct SceneActionCameraState { std::optional<SceneActionCamera> value; };
std::optional<SceneActionCameraState> read_scene_action_camera(const Plugin& plugin, const FormKey& scene, std::size_t action);
FormLinkFieldMutationStatus set_scene_action_camera(Plugin& plugin, const FormKey& scene, std::size_t action,
                                                    std::optional<SceneActionCamera> value);

std::optional<std::vector<FormKey>> read_scene_action_packages(const Plugin& plugin, const FormKey& scene,
                                                               std::size_t action);

FormLinkFieldMutationStatus set_scene_action_packages(Plugin& plugin,
                                                       const FormKey& scene,
                                                       std::size_t action,
                                                       const std::vector<FormKey>& packages);

FormLinkFieldMutationStatus set_scene_action_headtracking(Plugin& plugin, const FormKey& scene,
                                                           std::size_t action,
                                                           const std::vector<std::int32_t>& aliases);

FormLinkFieldMutationStatus insert_scene_action_start_scene(Plugin& plugin, const FormKey& scene,
                                                             std::size_t action, std::size_t index, const FormKey& target);
FormLinkFieldMutationStatus set_scene_action_start_scene(Plugin& plugin, const FormKey& scene,
                                                          std::size_t action, std::size_t index, const FormKey& target);
FormLinkFieldMutationStatus remove_scene_action_start_scene(Plugin& plugin, const FormKey& scene,
                                                             std::size_t action, std::size_t index);

struct SceneStartPhase {
  std::optional<std::uint16_t> index;
  std::optional<std::string> name;
};

std::optional<SceneStartPhase> read_scene_action_start_phase(const Plugin& plugin, const FormKey& scene,
                                                            std::size_t action, std::size_t entry);
FormLinkFieldMutationStatus set_scene_action_start_phase_index(Plugin& plugin, const FormKey& scene,
    std::size_t action, std::size_t entry, std::optional<std::uint16_t> value);
FormLinkFieldMutationStatus set_scene_action_start_phase_name(Plugin& plugin, const FormKey& scene,
    std::size_t action, std::size_t entry, std::optional<std::string_view> value);

std::optional<std::size_t> scene_group_count(const Plugin& plugin, const FormKey& scene, ScenePart part);

// Requires: one row per SCEN action payload member the writer accepts, with the subrecord it is stored in, so a caller's key table can be checked against it.
std::vector<ScenePayloadPath> scene_action_payload_paths();

SubrecordGroupMutationStatus insert_scene_phase(Plugin& plugin,
                                                const FormKey& scene,
                                                std::size_t index,
                                                std::string_view name);

SubrecordGroupMutationStatus remove_scene_phase(Plugin& plugin,
                                                const FormKey& scene,
                                                std::size_t index);

// Constraint: moves the phase to the given index and rewrites every phase reference in this plugin that must follow it; dependent plugins are not rewritten.
SubrecordGroupMutationStatus move_scene_phase(Plugin& plugin,
                                              const FormKey& scene,
                                              std::size_t from,
                                              std::size_t to);

ScalarMutationStatus set_scene_phase_name(Plugin& plugin,
                                          const FormKey& scene,
                                          std::size_t index,
                                          std::string_view name);

SubrecordGroupMutationStatus insert_scene_actor(Plugin& plugin,
                                                const FormKey& scene,
                                                std::size_t index);

SubrecordGroupMutationStatus remove_scene_actor(Plugin& plugin,
                                                const FormKey& scene,
                                                std::size_t index);

SubrecordGroupMutationStatus insert_scene_action(Plugin& plugin,
                                                 const FormKey& scene,
                                                 std::size_t index,
                                                 std::uint16_t type);

SubrecordGroupMutationStatus remove_scene_action(Plugin& plugin,
                                                 const FormKey& scene,
                                                 std::size_t index);

// Constraint: moves the action to the given index and renumbers every action index that must follow it.
SubrecordGroupMutationStatus move_scene_action(Plugin& plugin,
                                               const FormKey& scene,
                                               std::size_t from,
                                               std::size_t to);

ScalarMutationStatus set_scene_action_name(Plugin& plugin,
                                           const FormKey& scene,
                                           std::size_t index,
                                           std::string_view name);

// Constraint: an absent member must be inserted at its canonical position and must read back in its scope, or the plugin is left unchanged.
ScalarMutationStatus ensure_scene_member(Plugin& plugin,
                                         const FormKey& scene,
                                         std::string_view path,
                                         std::size_t group_index);

// Constraint: set_scene_scalar that first creates an absent member only when the value fills it completely.
ScalarMutationStatus put_scene_scalar(Plugin& plugin,
                                      const FormKey& scene,
                                      std::string_view path,
                                      std::size_t group_index,
                                      std::string_view value);

// Constraint: set_scene_formlink or its action form that first creates an absent member for a non-null target.
FormLinkFieldMutationStatus put_scene_formlink(Plugin& plugin,
                                               const FormKey& scene,
                                               std::string_view path,
                                               std::size_t group_index,
                                               const FormKey& target);

}

namespace fo4 {

struct VmadObjectValue {
  FormKey target;
  std::int16_t alias{-1};
};

// Constraint: remap_scene_phase_indices treats this entry as the phase the edit removes.
inline constexpr std::uint32_t k_scene_phase_removed = 0xFFFFFFFFu;

using VmadValue = std::variant<VmadObjectValue, std::string, std::int32_t, float, bool>;

ScalarMutationStatus set_vmad_property(Plugin& plugin, const FormKey& record,
                                      std::size_t script, std::size_t property,
                                      const VmadValue& value, std::size_t element = 0);

// Constraint: path indexes VmadProperty::value_tree children down to a scalar leaf of a struct, struct array or array property.
ScalarMutationStatus set_vmad_value_path(Plugin& plugin, const FormKey& record,
                                         std::size_t script, std::size_t property,
                                         std::span<const std::size_t> path, const VmadValue& value);

struct VmadArrayEdit {
  bool remove{false};
  std::size_t index{0};
  std::optional<VmadValue> value;
  std::optional<VmadStruct> blank{};
};

struct VmadMemberDeclaration {
  std::string name;
  std::string type;
};

std::optional<std::uint8_t> vmad_type_for_papyrus(std::string_view type);
VmadStruct blank_vmad_struct(std::span<const VmadMemberDeclaration> members);
VmadProperty blank_vmad_property(std::string_view name, std::string_view type,
                                 std::span<const VmadMemberDeclaration> members);

// Constraint: an empty path addresses the property's own array; append needs value for a scalar array and copies the last struct for a struct array.
ScalarMutationStatus resize_vmad_array(Plugin& plugin, const FormKey& record,
                                       std::size_t script, std::size_t property,
                                       std::span<const std::size_t> path, const VmadArrayEdit& edit);

enum class VmadStructureMutationStatus {
  updated,
  unchanged,
  already_present,
  record_missing,
  subrecord_missing,
  index_out_of_range,
  not_authorable,
  binding_missing,
};

VmadStructureMutationStatus add_vmad(Plugin& plugin, const FormKey& record);

VmadStructureMutationStatus add_vmad_script(Plugin& plugin, const FormKey& record,
                                            std::size_t index, std::string_view name,
                                            std::uint8_t flags);

VmadStructureMutationStatus remove_vmad_script(Plugin& plugin, const FormKey& record,
                                               std::size_t index);

VmadStructureMutationStatus add_vmad_property(Plugin& plugin, const FormKey& record,
                                              std::size_t script, std::size_t index,
                                              const VmadProperty& property);

VmadStructureMutationStatus remove_vmad_property(Plugin& plugin, const FormKey& record,
                                                 std::size_t script, std::size_t index);

VmadStructureMutationStatus replace_vmad_property(Plugin& plugin, const FormKey& record,
                                                  std::size_t script, std::size_t index,
                                                  const VmadProperty& property);

VmadStructureMutationStatus bootstrap_quest_vmad_fragment(Plugin& plugin, const FormKey& record,
                                                          std::uint16_t stage, std::int32_t stage_index,
                                                          std::string_view script,
                                                          std::string_view function);

VmadStructureMutationStatus add_quest_vmad_fragment(Plugin& plugin, const FormKey& record,
                                                    std::uint16_t stage, std::int32_t stage_index,
                                                    std::string_view script,
                                                    std::string_view function);

VmadStructureMutationStatus set_quest_vmad_fragment(Plugin& plugin, const FormKey& record,
                                                    std::uint16_t stage, std::string_view script,
                                                    std::string_view function);

VmadStructureMutationStatus set_quest_vmad_fragment(Plugin& plugin, const FormKey& record,
                                                    std::uint16_t stage, std::int32_t stage_index,
                                                    std::string_view script,
                                                    std::string_view function);

VmadStructureMutationStatus remove_quest_vmad_fragment(Plugin& plugin, const FormKey& record,
                                                       std::uint16_t stage);

VmadStructureMutationStatus remove_quest_vmad_fragment(Plugin& plugin, const FormKey& record,
                                                       std::uint16_t stage,
                                                       std::int32_t stage_index);

VmadStructureMutationStatus add_quest_alias_script(Plugin& plugin, const FormKey& record,
                                                   std::int16_t alias_id, std::size_t index,
                                                   std::string_view name, std::uint8_t flags);

VmadStructureMutationStatus remove_quest_alias_script(Plugin& plugin, const FormKey& record,
                                                      std::int16_t alias_id, std::size_t index);

VmadStructureMutationStatus add_quest_alias_script_property(Plugin& plugin, const FormKey& record,
                                                            std::int16_t alias_id, std::size_t script,
                                                            std::size_t index,
                                                            const VmadProperty& property);

VmadStructureMutationStatus remove_quest_alias_script_property(Plugin& plugin, const FormKey& record,
                                                               std::int16_t alias_id,
                                                               std::size_t script, std::size_t index);

VmadStructureMutationStatus set_quest_alias_script_value(Plugin& plugin, const FormKey& record,
                                                  std::int16_t alias_id, std::size_t script,
                                                  std::size_t property, const VmadValue& value,
                                                  std::size_t element = 0);

VmadStructureMutationStatus add_vmad_fragment(Plugin& plugin, const FormKey& record,
                                              std::uint32_t key, std::string_view script,
                                              std::string_view function);

VmadStructureMutationStatus set_vmad_fragment(Plugin& plugin, const FormKey& record,
                                              std::uint32_t key, std::string_view script,
                                              std::string_view function);

VmadStructureMutationStatus remove_vmad_fragment(Plugin& plugin, const FormKey& record,
                                                 std::uint32_t key);

// Constraint: PACK, INFO, SCEN, PERK and TERM store no fragment section until one is bound; this appends the empty section once and names its fragment script, with an empty fragment count for the indexed PERK and TERM layout.
VmadStructureMutationStatus bootstrap_vmad_fragment_section(Plugin& plugin, const FormKey& record,
                                                            std::string_view script);

VmadStructureMutationStatus add_scene_vmad_phase_fragment(Plugin& plugin, const FormKey& record,
                                                          std::uint32_t phase_index,
                                                          std::uint8_t phase_flag,
                                                          std::string_view script,
                                                          std::string_view function);

VmadStructureMutationStatus set_scene_vmad_phase_fragment(Plugin& plugin, const FormKey& record,
                                                          std::uint32_t phase_index,
                                                          std::uint8_t phase_flag,
                                                          std::string_view script,
                                                          std::string_view function);

VmadStructureMutationStatus remove_scene_vmad_phase_fragment(Plugin& plugin,
                                                             const FormKey& record,
                                                             std::uint32_t phase_index,
                                                             std::uint8_t phase_flag);

// Constraint: rewrites every scene phase fragment index through old_to_new; a removed phase is not representable.
VmadStructureMutationStatus remap_scene_phase_indices(Plugin& plugin,
                                                      const FormKey& record,
                                                      std::span<const std::uint32_t> old_to_new);

}
