#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/hkx/packfile.hpp"
#include "fo4/hkx/skeleton.hpp"

namespace fo4::hkx {

using HkxVec3 = std::array<float, 3>;
// Constraint: quaternions are stored x, y, z, w, the same order as HkxQsTransform::rotation.
using HkxQuat = std::array<float, 4>;

enum class HkxPhysicsShapeKind : std::uint8_t {
  Unknown,
  Sphere,
  Capsule,
  Box,
  ConvexHull,
  Mesh,
  Compound,
};

struct HkxPhysicsShape {
  // Invariant: id is the shape's object index in the packfile, so a body's shape_id names the same number.
  std::int32_t id{0};
  HkxPhysicsShapeKind kind{HkxPhysicsShapeKind::Unknown};
  HkxVec3 half_extents{};
  float radius{0.0f};
  std::vector<std::int32_t> children;
  // Invariant: empty vertices and face_rings mean the file carried no polytope payload for this shape.
  std::vector<HkxVec3> vertices;
  std::vector<std::vector<std::int32_t>> face_rings;
};

struct HkxRigidBody {
  std::int32_t id{0};
  std::string name;
  // Invariant: -1 means the body names no shape object this reader indexes.
  std::int32_t shape_id{-1};
  std::int32_t bone_index{-1};
  float mass{0.0f};
  // Invariant: a zero center_of_mass means the file carried no measured center of mass for the body.
  HkxVec3 center_of_mass{};
  HkxVec3 position{};
  HkxQuat rotation{0.0f, 0.0f, 0.0f, 1.0f};
};

// Constraint: center_of_mass is in the reference world frame, so it is taken back through the measured rotation first.
HkxVec3 posed_center_of_mass(const HkxRigidBody& body, const HkxVec3& posed_position, const HkxQuat& posed_rotation);

struct HkxConstraintFrame {
  HkxVec3 pivot{};
  std::array<HkxVec3, 3> axes{};
  HkxVec3 world_pivot{};
  std::array<HkxVec3, 3> world_axes{};
};

// Constraint: empty unless `frame` holds sixteen finite floats; pivot and axes are in body space, the world pair uses the body's reference pose.
std::optional<HkxConstraintFrame> constraint_frame(const std::optional<std::vector<float>>& frame, const HkxRigidBody& body);

enum class HkxConstraintKind : std::uint8_t {
  Unknown,
  Fixed,
  Hinge,
  LimitedHinge,
  BallAndSocket,
  Ragdoll,
};

struct HkxPhysicsConstraint {
  std::int32_t id{0};
  HkxConstraintKind kind{HkxConstraintKind::Unknown};
  std::int32_t body_a{0};
  std::int32_t body_b{0};
  float min_angle{0.0f};
  float max_angle{0.0f};
  std::optional<float> twist_min_angle;
  std::optional<float> twist_max_angle;
  std::optional<float> cone_max_angle;
  std::int32_t twist_axis{0};
  std::int32_t twist_ref_axis{1};
  std::int32_t cone_twist_axis{0};
  std::int32_t cone_ref_axis{0};
  std::int32_t limit_axis{0};
  bool has_preview_limits{false};
  // Invariant: a frame read from a file holds sixteen floats, three padded columns then the translation.
  std::optional<std::vector<float>> frame_a;
  std::optional<std::vector<float>> frame_b;
  // Invariant: empty when the constraint kind has no such atom or the byte lies outside the data section; the value is the stored enum, not interpreted.
  std::optional<std::int32_t> cone_angle_mode;
  std::optional<std::int32_t> plane_angle_mode;
  // Invariant: plane limits are read for the ragdoll kind only; friction is the angFriction atom's maxFrictionTorque, read for the ragdoll and limited hinge kinds only.
  std::optional<float> plane_min_angle;
  std::optional<float> plane_max_angle;
  std::optional<float> friction;
};

struct HkxRagdollBoneBinding {
  std::int32_t bone_index{0};
  std::int32_t body_id{0};
};

struct HkxRagdollMapping {
  std::int32_t bone_a{0};
  std::int32_t bone_b{0};
  HkxVec3 a_from_b_translation{};
  HkxQuat a_from_b_rotation{0.0f, 0.0f, 0.0f, 1.0f};
};

struct HkxBoneFrame {
  HkxVec3 position{};
  HkxQuat rotation{0.0f, 0.0f, 0.0f, 1.0f};
};

struct HkxRagdollModel {
  std::vector<HkxPhysicsShape> shapes;
  std::vector<HkxRigidBody> bodies;
  std::vector<HkxPhysicsConstraint> constraints;
  std::vector<HkxRagdollBoneBinding> bone_bindings;
  std::optional<HkxSkeleton> skeleton;
  std::vector<HkxRagdollMapping> mappings;
  std::optional<HkxSkeleton> animation_skeleton;
};

// Constraint: sets each body's bone_index to the first bone bound to it, or -1; call after any change to bone_bindings.
void bind_body_bones(HkxRagdollModel& model);

// Constraint: a parent index that is not an earlier bone is treated as a root, so the result always has one frame per reference pose.
std::vector<HkxBoneFrame> world_reference_frames(const HkxSkeleton& skeleton);

// Constraint: returns false, leaving `out` empty, when there are no mappings, no physics skeleton or a mapping bone is out of range.
bool map_pose(const HkxRagdollModel& model, std::span<const HkxBoneFrame> animation_world,
              std::vector<HkxBoneFrame>& out);

enum class HkxPhysicsValidationLevel : std::uint8_t { Warning, Error };

struct HkxPhysicsValidationFinding {
  HkxPhysicsValidationLevel level{HkxPhysicsValidationLevel::Error};
  std::string where;
  std::string message;
};

std::vector<HkxPhysicsValidationFinding> check_physics_model(const HkxRagdollModel& model,
                                                             std::optional<std::int32_t> skeleton_bone_count = {});

enum class HkxPhysicsLoadStatus : std::uint8_t {
  Ok,
  SkeletonOnly,
  LegacyPhysics,
  UnsupportedShapes,
  MapperMissing,
  NoBodies,
  WrongContainer,
  ParseError,
};

enum class HkxPhysicsLoadSeverity : std::uint8_t { Info, Warning, Error };

struct HkxPhysicsLoadFinding {
  HkxPhysicsLoadSeverity severity{HkxPhysicsLoadSeverity::Info};
  std::string message;
  // Invariant: an empty hint means the finding has no follow-up advice.
  std::string hint;
};

// Invariant: keys sort byte-wise, so a class listing is the same on every platform.
using HkxClassCounts = std::map<std::string, std::int32_t>;

inline constexpr std::string_view kPhysicsRagdollClass = "hknpRagdollData";
inline constexpr std::string_view kPhysicsSkeletonClass = "hkaSkeleton";
inline constexpr std::string_view kPhysicsMapperClass = "hkaSkeletonMapper";
inline constexpr std::string_view kPhysicsMaterialClass = "hknpBSMaterial";

inline constexpr std::int32_t kFallout4FileVersion = 11;
inline constexpr std::int32_t kFallout4PointerSize = 8;

// Constraint: an empty string field means "not set"; the classifier reads only the fields a stage filled in.
struct HkxPhysicsLoadFacts {
  std::string container_problem;
  std::string container_notice;
  std::string parse_stage;
  std::string parse_message;
  std::optional<std::int32_t> file_version;
  std::optional<std::int32_t> pointer_size;
  HkxClassCounts class_counts;
  std::int32_t body_count{0};
  std::int32_t usable_bodies{0};
  std::int32_t skipped_bodies{0};
  std::int32_t skipped_constraints{0};
  std::int32_t unsupported_shape_bodies{0};
  HkxClassCounts unsupported_shape_classes;
  std::int32_t mappings{0};
  std::int32_t shape_count{0};
  std::int32_t constraint_count{0};

  std::int32_t count_of(const std::string& class_name) const;
  bool has(const std::string& class_name) const { return count_of(class_name) > 0; }
};

struct HkxPhysicsLoadReport {
  HkxPhysicsLoadStatus status{HkxPhysicsLoadStatus::Ok};
  std::vector<HkxPhysicsLoadFinding> findings;
  HkxClassCounts class_counts;
  std::optional<std::int32_t> file_version;
  std::optional<std::int32_t> pointer_size;
  std::string failing_stage;
  std::int32_t body_count{0};
  std::int32_t usable_bodies{0};
  std::int32_t skipped_bodies{0};
  std::int32_t skipped_constraints{0};
  std::int32_t unsupported_shape_bodies{0};
  HkxClassCounts unsupported_shape_classes;
  std::int32_t shape_count{0};
  std::int32_t constraint_count{0};
  std::int32_t mappings{0};

  std::int32_t count_of(const std::string& class_name) const;
  bool has(const std::string& class_name) const { return count_of(class_name) > 0; }
  bool mapper_present() const { return has(std::string(kPhysicsMapperClass)); }
  bool material_present() const { return has(std::string(kPhysicsMaterialClass)); }

  std::string status_label() const;
  std::string status_slug() const;
  HkxPhysicsLoadSeverity severity() const;
  std::string headline() const;
  std::string hint() const;
  std::string summary() const;
  HkxClassCounts shape_classes() const;
  HkxClassCounts constraint_classes() const;
  HkxClassCounts physics_classes() const;
  std::string describe_bodies() const;
  std::string describe_mapper() const;
  // Constraint: file_size is optional because a caller that only holds bytes in memory may not know it.
  std::string diagnostics(const std::string& path, std::optional<std::int64_t> file_size = {},
                          const std::string& product = {}) const;
};

// Constraint: lists "Class xN" entries, most common first then by name, or "none" for an empty set.
std::string describe_physics_classes(const HkxClassCounts& counts);
HkxClassCounts physics_classes_of(const HkxClassCounts& counts);

bool is_physics_shape_class(std::string_view class_name);
bool is_physics_constraint_class(std::string_view class_name);
bool is_legacy_physics_class(std::string_view class_name);

// Constraint: returns an empty string when the bytes look like a Fallout 4 packfile, else the reason they do not.
std::string physics_container_problem(std::span<const std::byte> bytes, std::optional<std::int32_t>& file_version,
                                      std::optional<std::int32_t>& pointer_size);

HkxPhysicsLoadReport classify_physics_load(const HkxPhysicsLoadFacts& facts);

enum class HkxPhysicsClassFamily : std::uint8_t { Cloth, NewPhysics, LegacyPhysics };

std::optional<HkxPhysicsClassFamily> physics_class_family(std::string_view class_name);

// Constraint: Ok means a model was produced; MissingObject means the file holds no usable ragdoll; any other status is the read failure.
// Constraint: `report` is filled on every return and `out` is empty unless Ok, so a caller never has to guess why a file produced no model.
HkxStatus read_ragdoll(const HkxPackfile& packfile, HkxRagdollModel& out, HkxPhysicsLoadReport& report);
HkxStatus read_ragdoll(std::span<const std::byte> bytes, HkxRagdollModel& out, HkxPhysicsLoadReport& report);

// Constraint: classifies a file without keeping the model, so a caller that only wants the verdict pays for one call.
HkxPhysicsLoadReport inspect_physics_file(std::span<const std::byte> bytes);

// Invariant: source_path is set only when the model came from the sibling; report_path names the file the report describes.
struct HkxRagdollChoice {
  std::optional<HkxRagdollModel> model;
  HkxPhysicsLoadReport report;
  std::string report_path;
  std::optional<std::string> source_path;
};

using HkxRagdollExtract = std::function<void(const std::string& path, HkxRagdollModel& model, HkxPhysicsLoadReport& report)>;

// Constraint: an own model with bodies or no sibling keeps the own choice without calling extract; a std::system_error from extract becomes a ParseError at the "sibling read" stage.
HkxRagdollChoice choose_ragdoll(const std::string& path, const HkxRagdollModel* own, const HkxPhysicsLoadReport& own_report,
                                const std::optional<std::string>& sibling, const HkxRagdollExtract& extract);

}  // namespace fo4::hkx

namespace fo4::hkx {

enum class HkxRagdollEditStatus : std::uint8_t {
  Ok,
  NotARagdoll,
  UnsupportedLayout,
  BadTarget,
  BadValue,
  FieldAbsent,
  SharedStorage,
  ShapeGeometryUnsupported,
  VerifyFailed,
  AngleModeUnsupported,
};

struct HkxRagdollBodyEdit {
  std::int32_t body{0};
  std::optional<HkxVec3> position;
  std::optional<HkxQuat> rotation;
  std::optional<HkxVec3> center_of_mass;
  std::optional<float> mass;
};

struct HkxRagdollConstraintEdit {
  std::int32_t constraint{0};
  std::optional<std::int32_t> body_a;
  std::optional<std::int32_t> body_b;
  std::optional<float> twist_min_angle;
  std::optional<float> twist_max_angle;
  std::optional<float> cone_max_angle;
  std::optional<float> min_angle;
  std::optional<float> max_angle;
  std::optional<std::vector<float>> frame_a;
  std::optional<std::vector<float>> frame_b;
  // Constraint: a plane edit is applied only to a ragdoll constraint whose plane atom stores the mode the edit is defined for; friction is the angular friction atom's maximum torque, finite and not negative.
  std::optional<float> plane_min_angle;
  std::optional<float> plane_max_angle;
  std::optional<float> friction;
};

struct HkxRagdollBoneEdit {
  std::int32_t bone{0};
  std::int32_t body{0};
};

// Constraint: a capsule edit must keep the capsule direction and is refused with ShapeGeometryUnsupported when its derived polytope or mass data cannot be proven.
struct HkxRagdollShapeEdit {
  std::int32_t shape{0};
  std::optional<HkxVec3> a;
  std::optional<HkxVec3> b;
  std::optional<float> radius;
};

// Constraint: friction and restitution are stored as the upper 16 bits of a float32, so a written value reads back truncated.
struct HkxRagdollMaterialEdit {
  std::int32_t material{0};
  std::optional<float> dynamic_friction;
  std::optional<float> static_friction;
  std::optional<float> restitution;
  bool allow_shared{false};
};

struct HkxRagdollEdits {
  std::vector<HkxRagdollBodyEdit> bodies;
  std::vector<HkxRagdollConstraintEdit> constraints;
  std::vector<HkxRagdollBoneEdit> bone_map;
  std::vector<HkxRagdollShapeEdit> shapes;
  std::vector<HkxRagdollMaterialEdit> materials;
};

// Invariant: bytes is empty unless status is Ok, and the source span is never modified.
struct HkxRagdollEditResult {
  HkxRagdollEditStatus status{HkxRagdollEditStatus::Ok};
  std::string message;
  std::vector<std::byte> bytes;
};

// Constraint: every edit is an in-place write of existing fields, so the output has the source's size and every untouched byte is identical.
// Constraint: the result is returned only after the output was re-read and matched the requested edits, so a refusal never carries bytes.
HkxRagdollEditResult apply_ragdoll_edits(std::span<const std::byte> source, const HkxRagdollEdits& edits);

const char* ragdoll_edit_status_name(HkxRagdollEditStatus status);

struct HkxRagdollBodyMeasure {
  std::int32_t body{0};
  // Invariant: -1 means the body names no motion row in the file.
  std::int32_t motion{-1};
  float inverse_mass{0.0f};
  HkxVec3 inverse_inertia{};
  HkxVec3 center_of_mass{};

  // Invariant: zero means the file stores no usable inverse mass.
  float mass() const;
  bool operator==(const HkxRagdollBodyMeasure&) const = default;
};

struct HkxRagdollCapsuleMeasure {
  std::int32_t shape{0};
  HkxVec3 a{};
  HkxVec3 b{};
  float radius{0.0f};
  // Invariant: editable is true only when the stored polytope and mass data match the proven capsule model; reason names the first mismatch otherwise.
  bool editable{false};
  std::string reason;
  bool operator==(const HkxRagdollCapsuleMeasure&) const = default;
};

struct HkxRagdollMaterialMeasure {
  std::int32_t material{0};
  float dynamic_friction{0.0f};
  float static_friction{0.0f};
  float restitution{0.0f};
  bool shared{false};
  bool operator==(const HkxRagdollMaterialMeasure&) const = default;
};

struct HkxRagdollMeasures {
  std::vector<HkxRagdollBodyMeasure> bodies;
  std::vector<HkxRagdollCapsuleMeasure> capsules;
  std::vector<HkxRagdollMaterialMeasure> materials;
};

// Constraint: Ok with empty measures means the file holds no ragdoll rows; the shape id of a capsule is its object index, the same number HkxPhysicsShape::id carries.
HkxStatus read_ragdoll_measures(const HkxPackfile& packfile, HkxRagdollMeasures& out);

}  // namespace fo4::hkx

namespace fo4::hkx {

enum class HkxPreviewStatus : std::uint8_t {
  Ok,
  NoBodies,
  TooManyBodies,
  TooManyConstraints,
  UnsupportedShape,
  BadMass,
  BadPose,
  BadFrame,
  BadConstraint,
  MissingLimits,
  BadOption,
  BadTarget,
  PoseUnavailable,
  Diverged,
};

const char* preview_status_name(HkxPreviewStatus status);

inline constexpr std::int32_t kPreviewMaxBodies = 128;
inline constexpr std::int32_t kPreviewMaxConstraints = 512;
inline constexpr std::int32_t kPreviewMaxStepsPerCall = 20000;
inline constexpr float kPreviewMinMass = 0.0001f;
inline constexpr float kPreviewMaxMass = 100000.0f;
inline constexpr float kPreviewMaxImpulse = 10000.0f;
inline constexpr double kPreviewStep = 1.0 / 120.0;

struct HkxPreviewOptions {
  float gravity{9.81f};
  bool ground{true};
  float ground_z{0.0f};
  bool body_collision{true};
};

struct HkxPreviewBodyState {
  std::int32_t body{0};
  float mass{0.0f};
  HkxVec3 position{};
  HkxQuat rotation{0.0f, 0.0f, 0.0f, 1.0f};
  HkxVec3 center_of_mass{};
  HkxVec3 linear_velocity{};
  HkxVec3 angular_velocity{};
  bool grounded{false};
};

struct HkxPreviewConstraintState {
  std::int32_t constraint{0};
  HkxConstraintKind kind{HkxConstraintKind::Unknown};
  float anchor_error{0.0f};
  std::optional<float> twist_angle;
  std::optional<float> cone_angle;
  std::optional<float> hinge_angle;
  std::optional<float> twist_min;
  std::optional<float> twist_max;
  std::optional<float> cone_max;
  std::optional<float> hinge_min;
  std::optional<float> hinge_max;
  // Invariant: the largest excess of a measured angle over its effective limit, zero while every angle is inside.
  float violation{0.0f};
  bool overridden{false};
};

// Constraint: this class holds all preview state; it never writes the model, the measures or any file, so an override cannot reach a save.
// Constraint: capsule bodies only, a fixed 1/120 s step and fixed iteration counts, so the same input always gives the same bits.
class HkxPhysicsPreview {
 public:
  HkxPhysicsPreview();
  ~HkxPhysicsPreview();
  HkxPhysicsPreview(const HkxPhysicsPreview&) = delete;
  HkxPhysicsPreview& operator=(const HkxPhysicsPreview&) = delete;

  // Requires the measures to come from read_ragdoll_measures on the same packfile as the model. On any refusal the preview stays closed.
  HkxPreviewStatus open(const HkxRagdollModel& model, const HkxRagdollMeasures& measures, const HkxPreviewOptions& options,
                        std::string* message = nullptr);
  bool is_open() const;

  // Constraint: recover is reset, which returns every body to the authored pose or the last set_pose, with zero velocity.
  void reset();
  HkxPreviewStatus step(std::int32_t count, std::string* message = nullptr);
  // Constraint: a non-finite value is refused; a magnitude above kPreviewMaxImpulse is clamped to it.
  HkxPreviewStatus apply_impulse(std::int32_t body, const HkxVec3& linear, const std::optional<HkxVec3>& angular = {});
  // Constraint: only the limit fields of the edit are used; any body or frame field is refused so a preview cannot rebind or move a joint.
  HkxPreviewStatus override_limits(const HkxRagdollConstraintEdit& limits, std::string* message = nullptr);
  void clear_overrides();
  // Constraint: places every bound body from the animation pose through the mapper and resets motion, and fails closed when the pose cannot be mapped.
  HkxPreviewStatus set_pose(std::span<const HkxBoneFrame> animation_world, std::string* message = nullptr);

  std::int64_t steps() const;
  std::vector<HkxPreviewBodyState> bodies() const;
  std::vector<HkxPreviewConstraintState> constraints() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace fo4::hkx
