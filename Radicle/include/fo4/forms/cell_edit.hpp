#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/environment/region.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/plugin/maintenance.hpp"
#include "fo4/plugin/vmad_writer.hpp"
#include "fo4/plugin_core/container.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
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

// Position of a subrecord in CELL write order; unknown signatures sort last.
std::size_t cell_subrecord_rank(Signature field);

enum class PlaceAssetStatus {
  placed,
  base_missing,
  base_deleted,
  base_not_placeable,
  cell_missing,
  cell_deleted,
  not_a_cell,
  invalid_transform,
};

struct PlaceAssetRequest {
  FormKey cell;
  FormKey base;
  PositionRotation transform{};
  std::optional<float> scale;
  bool persistent{false};
};

struct PlaceAssetResult {
  PlaceAssetStatus status{PlaceAssetStatus::base_missing};
  FormKey reference{};
  bool cell_overridden{false};
};

// Constraint: a subset of the xEdit base-object list that excludes CMPO, LVLN and the non-object types.
bool is_placeable_base(Signature signature) noexcept;

// Constraint: a refusal leaves patch unchanged; a CELL owned by another plugin is copied into patch as an override first, and the base owner joins the masters.
PlaceAssetResult place_asset(Plugin& patch, const fo4::env::Environment& env, const PlaceAssetRequest& request);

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
  // Constraint: set when the edited values or indices were read from env, not from the patch.
  bool require_winner_base{false};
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

enum class CollectionKind {
  static_collection,
  pack_in,
};

struct CollectionMember {
  FormKey reference;
  FormKey base;
  std::string base_type;
  PositionRotation transform{};
  float scale{1.0f};
};

struct CollectionPlan {
  CollectionKind kind{CollectionKind::static_collection};
  FormKey cell;
  std::array<float, 3> pivot{};
  std::vector<CollectionMember> members;
  std::vector<std::string> refused;
  std::vector<std::string> skipped;
};

// Requires: references.size() <= k_batch_target_limit; refusals are returned in the plan, only a malformed request throws.
CollectionPlan plan_collection(const fo4::env::Environment& env,
                               CollectionKind kind,
                               std::span<const FormKey> references,
                               const std::optional<std::array<float, 3>>& pivot);

struct CollectionOptions {
  std::string editor_id;
  bool replace_members{false};
};

struct CollectionResult {
  FormKey record;
  std::optional<FormKey> pack_in_cell;
  std::optional<FormKey> replacement;
  std::size_t members{0};
  std::vector<std::string> skipped;
};

// Requires: the plan has no refusals and every base, the cell owner and the members' owners are already masters of the patch.
CollectionResult apply_collection(Plugin& patch,
                                  const fo4::env::Environment& env,
                                  const CollectionPlan& plan,
                                  const CollectionOptions& options);

struct WorkshopSetup {
  FormKey workbench;
  FormKey primitive_keyword;
  std::optional<FormKey> primitive;
  std::optional<FormKey> location;
  std::optional<FormKey> primitive_base;
  std::array<float, 3> primitive_size{2048.0f, 2048.0f, 1024.0f};
};

struct WorkshopIssue {
  std::string code;
  std::string message;
  bool fixable{false};
  bool fixed{false};
};

struct WorkshopReport {
  std::vector<WorkshopIssue> issues;
  std::optional<FormKey> linked_primitive;
  std::optional<FormKey> location;
};

// Requires: workbench is a placed REFR; problems are returned as issues, only a missing environment record throws.
WorkshopReport validate_workshop_setup(const fo4::env::Environment& env, const WorkshopSetup& setup);

// Requires: the keyword, primitive, primitive base and location owners are already masters of the patch; fixes only what validate_workshop_setup marked fixable.
WorkshopReport apply_workshop_setup(Plugin& patch, const fo4::env::Environment& env, const WorkshopSetup& setup);

struct CellAudit {
  std::vector<CleanupPlan> duplicates;
  std::vector<IdenticalToMaster> identical;
  // Constraint: deleted references are counted only; clean_deleted_records stays the one rule that undeletes them.
  std::size_t deleted_references{0};
};

// Requires an environment that holds the plugin; only_cell narrows every list to one cell.
CellAudit audit_plugin_cells(const fo4::env::Environment& env, std::size_t plugin, bool by_model,
                             const std::optional<FormKey>& only_cell = std::nullopt);

struct CellAuditApply {
  CleanupApplyStatus status{CleanupApplyStatus::refused};
  std::size_t duplicates{0};
  std::size_t identical{0};
};

// Constraint: the plugin is replaced only when every step succeeds; a refusal leaves it untouched.
CellAuditApply apply_cell_audit(Plugin& plugin, const fo4::env::Environment& env, const CellAudit& audit);

struct RegionEditEntry {
  std::optional<std::size_t> source;
  std::uint32_t type{0};
  std::uint8_t override_value{0};
  std::uint8_t priority{0};
  std::optional<FormKey> music;
  std::optional<std::string> map_name;
  std::optional<std::uint32_t> map_name_id;
  std::vector<fo4::env::RegionObject> objects;
  std::vector<FormKey> grasses;
  std::vector<fo4::env::RegionWeather> weathers;
  std::vector<fo4::env::RegionSound> sounds;
  std::optional<float> lod_multiplier;
  std::optional<float> occlusion_accuracy_dist;
};

struct RegionEdit {
  std::optional<fo4::env::ByteColor> map_color;
  std::optional<FormKey> worldspace;
  std::optional<std::vector<fo4::env::RegionArea>> areas;
  std::optional<std::vector<RegionEditEntry>> entries;
};

enum class RegionEditStatus {
  edited,
  region_missing,
  region_deleted,
  not_a_region,
  target_missing,
  target_type_not_allowed,
  target_not_master,
  invalid_value,
  malformed,
  map_name_unresolved,
};

struct RegionEditResult {
  RegionEditStatus status{RegionEditStatus::region_missing};
  std::string copied_from;
};

// Constraint: each block (colour and worldspace, areas, entries) the edit names is rewritten and every other block stays byte-identical.
RegionEditResult edit_region(Plugin& patch,
                             const fo4::env::Environment& env,
                             const FormKey& region,
                             const RegionEdit& edit);

struct WorldEdit {
  std::optional<std::optional<FormKey>> parent;
  std::optional<std::uint16_t> parent_flags;
  std::optional<std::optional<FormKey>> climate;
  std::optional<std::optional<FormKey>> water;
  std::optional<std::optional<FormKey>> lighting_template;
  std::optional<float> default_land_height;
  std::optional<float> default_water_height;
  std::optional<std::array<float, 2>> bounds_min;
  std::optional<std::array<float, 2>> bounds_max;
  std::optional<std::uint8_t> flags;
  std::optional<std::optional<FormKey>> lod_water;
  std::optional<float> lod_water_height;
  std::optional<std::array<std::int32_t, 2>> map_usable;
  std::optional<std::array<std::int16_t, 2>> map_nw;
  std::optional<std::array<std::int16_t, 2>> map_se;
  std::optional<std::array<float, 4>> map_offset;
  std::optional<float> lod_multiplier;
  std::optional<std::array<std::int16_t, 2>> fixed_center;
  std::optional<std::optional<FormKey>> music;
  std::optional<std::optional<FormKey>> encounter_zone;
  std::optional<std::optional<FormKey>> location;
  std::optional<std::string> map_image;
};

enum class WorldEditStatus {
  edited,
  world_missing,
  world_deleted,
  not_a_world,
  target_missing,
  target_type_not_allowed,
  target_not_master,
  invalid_value,
  malformed,
};

struct WorldEditResult {
  WorldEditStatus status{WorldEditStatus::world_missing};
  std::string copied_from;
};

WorldEditResult edit_world(Plugin& patch,
                           const fo4::env::Environment& env,
                           const FormKey& world,
                           const WorldEdit& edit);

enum class WorldPropertyKind {
  scalar,
  link,
  flags,
  text,
};

struct WorldPropertyDescriptor {
  std::string name;
  std::string label;
  WorldPropertyKind kind{WorldPropertyKind::scalar};
  double minimum{0.0};
  double maximum{0.0};
  std::vector<std::string> targets;
};

std::vector<WorldPropertyDescriptor> world_property_descriptors();
}  // namespace fo4::forms
