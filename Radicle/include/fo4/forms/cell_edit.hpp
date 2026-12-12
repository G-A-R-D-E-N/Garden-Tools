#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/plugin/vmad_writer.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::forms {

enum class CellOverrideStatus {
  inserted,
  already_exists,
  source_missing,
  not_a_cell,
};

CellOverrideStatus copy_cell_as_override(Plugin& patch, const Plugin& source, const FormKey& cell);

enum class EnsureOverrideStatus {
  present,
  copied,
  reference_missing,
  reference_deleted,
};

struct EnsureOverrideResult {
  EnsureOverrideStatus status{EnsureOverrideStatus::reference_missing};
  std::string copied_from;
  std::string message;
  bool unavailable() const {
    return status == EnsureOverrideStatus::reference_missing || status == EnsureOverrideStatus::reference_deleted;
  }
};

EnsureOverrideResult ensure_reference_override(Plugin& patch,
                                               const fo4::env::Environment& env,
                                               const FormKey& reference);

struct OwnershipEdit {
  std::optional<FormKey> owner;
  bool no_crime{false};
  std::optional<std::int32_t> faction_rank;
};

struct EnableParentEdit {
  std::optional<FormKey> parent;
  std::uint8_t flags{0};
};

struct TeleportEdit {
  FormKey door;
  PositionRotation destination{};
  std::optional<std::uint32_t> flags{};
  std::optional<std::optional<FormKey>> transition_interior{};
};

struct PrimitiveEdit {
  std::array<float, 3> bounds{};
  std::uint32_t type{0};
};

struct PrimitiveValuesEdit {
  std::optional<std::array<float, 3>> bounds;
  std::optional<std::array<float, 4>> color;
};

struct PlacedScriptValueEdit {
  std::size_t script{0};
  std::size_t property{0};
  std::size_t element{0};
  VmadValue value;
  std::vector<std::size_t> path{};
};

struct PlacedScriptArrayEdit {
  std::size_t script{0};
  std::size_t property{0};
  std::vector<std::size_t> path;
  VmadArrayEdit edit;
};

struct PlacedScriptStructureEdit {
  enum class Op { add_script, remove_script, add_property, remove_property };
  Op op{Op::add_script};
  std::size_t script{0};
  std::size_t property{0};
  std::string name;
  std::uint8_t flags{0};
  std::optional<VmadProperty> value;
};

struct PlacedReferenceEdit {
  std::optional<PositionRotation> transform;
  std::optional<std::optional<float>> scale;
  std::optional<std::string> editor_id;
  std::optional<std::uint32_t> record_flags;
  std::optional<std::optional<std::string>> comments;
  std::optional<std::optional<FormKey>> location_reference;
  std::optional<OwnershipEdit> ownership;
  std::optional<EnableParentEdit> enable_parent;
  std::optional<std::optional<LockDataEdit>> lock;
  std::optional<std::vector<LinkedReferenceEdit>> linked_references;
  std::optional<TeleportEdit> teleport;
  bool remove_teleport{false};
  std::optional<PrimitiveEdit> primitive;
  std::optional<PrimitiveValuesEdit> primitive_values;
  std::optional<bool> open_by_default;
  std::optional<bool> ignored_by_sandbox;
  std::vector<PlacedFieldGroupEdit> fields;
  std::vector<PlacedScriptStructureEdit> script_structure;
  std::vector<PlacedScriptValueEdit> script_values;
  std::vector<PlacedScriptArrayEdit> script_arrays;
  std::optional<std::optional<FormKey>> layer;
};

enum class PlacedReferenceEditStatus {
  edited,
  reference_missing,
  reference_deleted,
  target_cell_missing,
  field_absent,
};

struct PlacedReferenceEditResult {
  PlacedReferenceEditStatus status{PlacedReferenceEditStatus::reference_missing};
  std::string copied_from;
  bool relocated{false};
  std::string message;
};

PlacedReferenceEditResult edit_placed_reference(Plugin& patch,
                                                const fo4::env::Environment& env,
                                                const FormKey& reference,
                                                const PlacedReferenceEdit& edit);

enum class DuplicateStatus {
  duplicated,
  reference_missing,
  reference_deleted,
  parent_cell_missing,
  unsupported_signature,
};

struct DuplicateOptions {
  PositionRotation offset{};
  bool keep_editor_id{false};
};

struct DuplicateResult {
  DuplicateStatus status{DuplicateStatus::reference_missing};
  FormKey new_reference{};
};

DuplicateResult duplicate_placed_reference(Plugin& patch,
                                           const fo4::env::Environment& env,
                                           const FormKey& reference,
                                           const DuplicateOptions& options);

enum class PasteStatus {
  pasted,
  reference_missing,
  reference_deleted,
  unsupported_signature,
  target_cell_missing,
  outside_worldspace,
};

struct PasteOptions {
  FormKey target_cell;
  PositionRotation transform{};
};

struct PasteResult {
  PasteStatus status{PasteStatus::reference_missing};
  FormKey new_reference{};
};

// Requires: target_cell is a live CELL in the patch or the load order; it is copied into the patch as an override when the patch lacks it.
// Constraint: the copy keeps every field of the source but its editor ID and takes a new local key; links keep pointing at the source's targets, and a persistent exterior copy lands in the worldspace persistent CELL while a temporary one lands in the grid CELL its position falls in. Every refusal leaves the patch unchanged.
PasteResult paste_placed_reference(Plugin& patch,
                                   const fo4::env::Environment& env,
                                   const FormKey& reference,
                                   const PasteOptions& options);

enum class DeleteStatus {
  deleted,
  marked_deleted,
  referenced,
  reference_missing,
  already_deleted,
};

struct DeleteResult {
  DeleteStatus status{DeleteStatus::reference_missing};
};

DeleteResult delete_placed_reference(Plugin& patch,
                                     const fo4::env::Environment& env,
                                     const FormKey& reference);

enum class PersistenceStatus {
  changed,
  unchanged,
  reference_missing,
  reference_deleted,
  not_a_placed_reference,
  target_cell_missing,
};

struct PersistenceResult {
  PersistenceStatus status{PersistenceStatus::reference_missing};
  std::string copied_from;
  std::string message;
};

// Requires: a refusal leaves patch unchanged; the reference keeps its FormID and is only refiled in the matching CELL child group.
PersistenceResult set_placed_reference_persistent(Plugin& patch,
                                                  const fo4::env::Environment& env,
                                                  const FormKey& reference,
                                                  bool persistent);

struct CellLightingEdit {
  std::optional<std::array<std::uint8_t, 3>> ambient;
  std::optional<std::array<std::uint8_t, 3>> directional;
  std::optional<std::array<std::uint8_t, 3>> fog_near_color;
  std::optional<float> fog_near;
  std::optional<float> fog_far;
  std::optional<std::int32_t> directional_rotation_xy;
  std::optional<std::int32_t> directional_rotation_z;
  std::optional<float> directional_fade;
  std::optional<float> fog_clip_distance;
  std::optional<float> fog_power;
  std::optional<std::array<std::uint8_t, 3>> fog_far_color;
  std::optional<float> fog_max;
  std::optional<float> light_fade_begin;
  std::optional<float> light_fade_end;
  std::optional<std::uint32_t> inherits;
};

struct CellEdit {
  std::optional<std::uint16_t> flags;
  std::optional<CellLightingEdit> lighting;
  std::optional<std::optional<FormKey>> lighting_template;
  std::optional<float> water_height;
  std::optional<std::optional<FormKey>> water;
  std::optional<std::optional<FormKey>> image_space;
  std::optional<std::optional<FormKey>> encounter_zone;
  std::optional<std::optional<FormKey>> location;
  std::optional<std::optional<FormKey>> acoustic_space;
  std::optional<std::optional<FormKey>> music_type;
  std::optional<std::optional<FormKey>> sky_weather_region;
  std::optional<std::optional<FormKey>> god_rays;
  std::optional<std::optional<FormKey>> lock_list;
  std::optional<std::optional<FormKey>> owner;
  std::optional<std::int32_t> owner_rank;
  std::optional<std::vector<FormKey>> regions;
  std::optional<std::uint32_t> record_flags;
  std::optional<std::optional<FormKey>> exterior_lod_worldspace;
  std::optional<float> exterior_lod_x;
  std::optional<float> exterior_lod_y;
  std::optional<float> exterior_lod_z;
  std::optional<std::string> editor_id;
};

enum class CellEditStatus {
  edited,
  cell_missing,
  cell_deleted,
  not_a_cell,
  target_missing,
  target_type_not_allowed,
  target_not_master,
  interior_flag_locked,
  invalid_value,
  malformed,
};

struct CellEditResult {
  CellEditStatus status{CellEditStatus::cell_missing};
  std::string copied_from;
};

CellEditResult edit_cell(Plugin& patch,
                         const fo4::env::Environment& env,
                         const FormKey& cell,
                         const CellEdit& edit);

enum class CellPropertyKind {
  scalar,
  link,
  colour,
  flags,
};

struct CellPropertyDescriptor {
  std::string name;
  std::string label;
  CellPropertyKind kind{CellPropertyKind::scalar};
  double minimum{0.0};
  double maximum{0.0};
  bool multiple{false};
  std::vector<std::string> targets;
};

std::vector<CellPropertyDescriptor> cell_property_descriptors();

enum class CleanupMode {
  dedupe,
  excess,
};

enum class CleanupPlanStatus {
  planned,
  cell_missing,
  cell_deleted,
  not_a_cell,
};

enum class CleanupReason {
  duplicate,
  duplicate_of_special,
  excess,
};

struct CleanupEntry {
  FormKey reference{};
  FormKey kept{};
  CleanupReason reason{CleanupReason::duplicate};
};

struct CleanupPlan {
  CleanupPlanStatus status{CleanupPlanStatus::cell_missing};
  FormKey cell{};
  std::vector<CleanupEntry> entries;
};

CleanupPlan plan_cell_cleanup(const fo4::env::Environment& env,
                              const FormKey& cell,
                              CleanupMode mode,
                              std::size_t max_count,
                              bool by_model);

enum class CleanupApplyStatus {
  applied,
  refused,
};

struct CleanupApplyResult {
  CleanupApplyStatus status{CleanupApplyStatus::refused};
  std::vector<DeleteStatus> entry_status;
};

CleanupApplyResult apply_cell_cleanup(Plugin& patch,
                                      const fo4::env::Environment& env,
                                      const CleanupPlan& plan);

struct CellDuplicateResult {
  FormKey cell;
  std::size_t references{0};
  std::size_t navmeshes_skipped{0};
};

// Requires: cell names an interior CELL whose winning version is not deleted, and editor_id is unused by the patch's CELLs.
// Constraint: the copy takes the winning CELL and its winning children under new local keys, and links between them follow the copies.
// Constraint: navmeshes are left out, because a copied NAVM needs a NAVI entry that only a navmesh rebuild can write.
// Constraint: every refusal leaves the patch unchanged.
CellDuplicateResult duplicate_interior_cell(Plugin& patch,
                                            const fo4::env::Environment& env,
                                            const FormKey& cell,
                                            std::string_view editor_id);

struct WorldspaceCreation {
  FormKey worldspace;
  FormKey persistent_cell;
};

// Requires: editor_id is non-empty, holds no NUL and is unused by the plugin's WRLDs.
// Constraint: the WRLD takes the schema defaults and gets its persistent CELL, so exterior cells can be added at once.
WorldspaceCreation create_worldspace(Plugin& plugin, std::string_view editor_id);

struct CellDeleteResult {
  std::size_t references{0};
  std::size_t navmeshes{0};
};

// Requires: cell names a CELL that this plugin created, not an override and not a worldspace's persistent CELL.
// Constraint: the children group goes with it and empty block groups are dropped; refused while another record in the plugin links into it, leaving the plugin unchanged.
CellDeleteResult delete_plugin_cell(Plugin& plugin, const FormKey& cell);

}  // namespace fo4::forms
