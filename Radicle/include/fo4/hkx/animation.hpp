#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/hkx/packfile.hpp"
#include "fo4/hkx/skeleton.hpp"

namespace fo4::hkx {

enum class HkxAnimationKind : std::uint8_t {
  Interleaved = 0,
  Spline = 1,
  View = 2,
  // hkaLosslessCompressedAnimation: samples addressed by channel offset, no spline payload.
  Lossless = 3,
  Predictive = 4,
  Quantized = 5,
};

// Invariant: this is the one spelling of a kind, so the summary text and a consumer's report cannot disagree.
const char* hkx_animation_kind_name(HkxAnimationKind kind);

// Invariant: every class read_animation treats as a clip ends with "Animation"; a skeleton or a container does not.
bool is_animation_class(std::string_view class_name) noexcept;

struct HkxAnimationTrack {
  std::vector<std::array<float, 3>> translations{};
  std::vector<std::array<float, 4>> rotations{};  // x, y, z, w
  std::vector<std::array<float, 3>> scales{};
  std::array<bool, 3> translation_animated{};
  bool rotation_animated{false};
  std::array<bool, 3> scale_animated{};
};

struct HkxAnimationAnnotation {
  float time{0.0f};
  std::string text;
};

struct HkxAnnotationTrack {
  std::string name;
  std::vector<HkxAnimationAnnotation> annotations;
};

struct HkxAnimationBlocks {
  std::size_t count{0};
  std::size_t max_frames_per_block{0};
  float block_duration{0.0f};
};

// Invariant: set only when read_animation returns UnsupportedLayout; feature names the case the decoder declined, empty when the class has no finer case.
struct HkxAnimationRefusal {
  std::string class_name;
  std::string feature;
};

struct HkxAnimation {
  HkxAnimationKind kind{HkxAnimationKind::View};
  std::string class_name;
  std::int32_t type{0};
  float duration{0.0f};
  std::size_t frame_count{0};
  float frame_duration{0.0f};
  std::int32_t float_track_count{0};
  HkxAnimationBlocks blocks{};
  std::vector<HkxAnimationTrack> tracks;
  std::vector<HkxAnnotationTrack> annotation_tracks;
  std::vector<float> float_tracks{};
  HkxAnimationRefusal refusal{};
};

// Requires a decodable animation class in the packfile; an undecoded class comes back as View.
// Interleaved, spline, lossless, predictive and quantized decode; other classes must stay View.
// When multiple supported animations exist, selects the one referenced by a single hkaAnimationBinding if present; otherwise refuses as UnsupportedLayout.
HkxStatus read_animation(const HkxPackfile& packfile, HkxAnimation& out);

// Returns ascending packfile.objects indices for all animation objects (supported codecs and known View classes).
std::vector<std::size_t> list_animation_objects(const HkxPackfile& packfile);

// Decodes the animation object at packfile.objects[object_index]; use list_animation_objects to enumerate multi-clip packfiles.
HkxStatus read_animation(const HkxPackfile& packfile, std::size_t object_index, HkxAnimation& out);

enum class HkxMotionKind : std::uint8_t {
  None = 0,
  Default = 1,
  Unsupported = 2,
};

// Constraint: samples are (x, y, z, w); w is yaw in radians about up; units and axes as stored in the file.
struct HkxExtractedMotion {
  HkxMotionKind kind{HkxMotionKind::None};
  std::string class_name;
  std::array<float, 3> up{0.0f, 0.0f, 1.0f};
  std::array<float, 3> forward{0.0f, 1.0f, 0.0f};
  float duration{0.0f};
  std::vector<std::array<float, 4>> samples;
};

struct HkxMotionSummary {
  std::array<float, 3> net_translation{};
  float net_turn_radians{0.0f};
  float mean_planar_speed{0.0f};
  float mean_turn_rate{0.0f};
};

// Requires a decodable animation class; a clip with no extracted motion comes back as kind None.
HkxStatus read_extracted_motion(const HkxPackfile& packfile, HkxExtractedMotion& out);
// The root motion of the clip at packfile.objects[object_index]; use it for multi-clip packfiles.
HkxStatus read_extracted_motion(const HkxPackfile& packfile, std::size_t object_index, HkxExtractedMotion& out);

// Constraint: the planar projection uses the motion's up vector.
HkxMotionSummary summarize_motion(const HkxExtractedMotion& motion);

// Constraint: queries on a motion that is not previewable return zero, never the stored samples.
inline constexpr float kMotionMaxPreviewTravel = 1000000.0f;
struct HkxMotionPose {
  std::array<float, 3> position{};
  float turn_radians{0.0f};
};

// Requires the Default kind, at least one sample, finite duration >= 0, finite up, forward and samples, finite path length <= 1e6.
bool motion_previewable(const HkxExtractedMotion& motion);
// Constraint: the fraction is clamped to [0, 1]; position and yaw are interpolated linearly between samples.
HkxMotionPose motion_at_fraction(const HkxExtractedMotion& motion, float fraction);
// Constraint: a duration <= 0 or a non-finite time gives the first sample; loop wraps the time into one cycle.
HkxMotionPose motion_at_time(const HkxExtractedMotion& motion, float time, bool loop = false);

namespace detail {
// Requires motion_previewable(motion) to hold; the same interpolation as the public queries without the per-call validation.
HkxMotionPose motion_at_fraction_unchecked(const HkxExtractedMotion& motion, float fraction);
HkxMotionPose motion_at_time_unchecked(const HkxExtractedMotion& motion, float time, bool loop = false);
}  // namespace detail

struct HkxAnimationBinding {
  std::string original_skeleton_name;
  std::optional<std::size_t> animation_offset{};
  std::vector<std::int16_t> transform_track_to_bone_indices;
  std::vector<std::int16_t> float_track_to_float_slot_indices;
  std::vector<std::int16_t> partition_indices;
  std::int8_t blend_hint{0};
};

HkxStatus read_binding(const HkxPackfile& packfile, HkxAnimationBinding& out);
// Decodes the binding at packfile.objects[object_index]; use it for multi-clip packfiles.
HkxStatus read_binding(const HkxPackfile& packfile, std::size_t object_index, HkxAnimationBinding& out);

}  // namespace fo4::hkx

namespace fo4::hkx {

// Invariant: samples are frame-major, so sample t of frame f sits at index f * track_count + t.
struct HkxInterleavedAnimation {
  float duration{0.0f};
  std::size_t frame_count{0};
  std::size_t track_count{0};
  std::vector<std::array<float, 3>> translations;
  std::vector<std::array<float, 4>> rotations;
  std::vector<std::array<float, 3>> scales;
  std::vector<HkxAnnotationTrack> annotation_tracks{};
  std::size_t float_track_count{0};
  // Invariant: frame-major float samples, so float track f of frame k sits at index k * float_track_count + f.
  std::vector<float> float_tracks{};
};

// Constraint: the channel tolerances are reserved; channel kind is decided by static_tolerance only, as BGS does.
struct HkxSplineOptions {
  float position_tolerance{0.01f};
  float rotation_tolerance{0.001f};
  float scale_tolerance{0.0005f};
  float static_tolerance{1e-6f};
};

struct HkxSplineBlob {
  std::vector<std::byte> data;
  std::vector<std::uint32_t> block_offsets;
  std::size_t tracks{0};
  std::size_t frames{0};
  std::size_t blocks{0};
  std::size_t max_frames_per_block{0};
  std::size_t mask_size{0};
  float duration{0.0f};
  float frame_duration{0.0f};
  float block_duration{0.0f};
  float block_inverse_duration{0.0f};
  std::size_t float_tracks{0};
  std::vector<std::uint32_t> float_block_offsets{};
};

// Requires finite frame-major samples; encodes the per-block stream decode_spline_animation reads, degree-1 splines.
HkxStatus encode_spline_blob(const HkxInterleavedAnimation& animation, const HkxSplineOptions& options,
                             HkxSplineBlob& out);

}  // namespace fo4::hkx

namespace fo4::hkx {

inline constexpr float kMotionMaxMarkSeconds = 3600.0f;

// Constraint: one pose per whole second from 0 to min(duration, 3600); none when the motion is not previewable.
std::vector<HkxMotionPose> motion_second_marks(const HkxExtractedMotion& motion);

// Constraint: at most max_points poses spread evenly over the samples, including the first and the last when max_points is at least 2 (only the first for 1); none when the motion is not previewable or max_points is 0.
std::vector<HkxMotionPose> motion_path_points(const HkxExtractedMotion& motion, std::size_t max_points);

// Constraint: a turn about the normalised up axis (Z when up is near zero), then the sample position; identity when the motion is not previewable.
HkxQsTransform motion_transform_at(const HkxExtractedMotion& motion, float time, bool loop = false);

// Constraint: each model-space bone is turned and moved by motion_transform_at and keeps its scale; an unchanged copy when the motion is not previewable.
std::vector<HkxQsTransform> place_pose(std::span<const HkxQsTransform> model_pose, const HkxExtractedMotion& motion, float time);

}  // namespace fo4::hkx

namespace fo4::hkx {

// Constraint: units per metre must equal k_hknp_game_units_per_metre (69.99125), so a plain value is in engine metres.
inline constexpr float k_plain_units_per_metre = 69.99125f;
inline constexpr float k_plain_max_rate = 240.0f;
inline constexpr float k_plain_up_tolerance = 1e-3f;

// Constraint: engine axes are (x, z, -y) for positions and rotation vectors, (x, z, y) for scale, positions in metres.
HkxQsTransform to_engine_axes(const HkxQsTransform& transform);

struct HkxPlainTrack {
  std::int32_t bone{0};
  std::vector<std::array<float, 3>> translations;
  std::vector<std::array<float, 4>> rotations;  // x, y, z, w
  std::vector<std::array<float, 3>> scales;
};

struct HkxPlainEvent {
  float time{0.0f};
  std::string name;
};

// Invariant: a delta is relative to the previous key's heading, so a sequence of deltas applies to an actor in order.
struct HkxPlainRootMotion {
  HkxMotionKind kind{HkxMotionKind::None};
  std::vector<std::array<float, 4>> deltas;  // x, y, z, yaw in radians about +Y; key 0 is zero
  std::array<float, 3> net_translation{};
  float net_yaw{0.0f};
  float mean_planar_speed{0.0f};
  float mean_turn_rate{0.0f};
};

struct HkxPlainClip {
  float length{0.0f};
  float rate{0.0f};
  bool loop{false};
  std::size_t key_count{0};
  std::vector<HkxPlainTrack> tracks;
  std::vector<HkxPlainEvent> events;
  HkxPlainRootMotion root_motion;
};

// Requires a decoded skeleton in the file's axes; every bone comes back in engine axes.
std::vector<HkxQsTransform> plain_rest_pose(const HkxSkeleton& skeleton);

// Requires rate 0 (the clip's own frame rate) or a finite rate up to k_plain_max_rate; only bones with a track get keys.
HkxStatus sample_plain_clip(const HkxSkeleton& skeleton, const HkxAnimation& animation,
                            const HkxAnimationBinding& binding, const HkxExtractedMotion* motion, float rate, bool loop,
                            HkxPlainClip& out);

}  // namespace fo4::hkx

namespace fo4::hkx {

// Requires a decoded clip whose every track holds frame_count samples, and a binding that maps each track to a bone.
HkxStatus sample_pose(const HkxSkeleton& skeleton, const HkxAnimation& animation, const HkxAnimationBinding& binding,
                      float time, std::vector<HkxQsTransform>& out);

// Constraint: pose is a parent-local pose of skeleton; a normal binding replaces its tracked bones and an additive one composes onto them.
HkxStatus layer_pose(const HkxSkeleton& skeleton, const HkxAnimation& animation, const HkxAnimationBinding& binding,
                     float time, std::vector<HkxQsTransform>& pose);

// Requires one local transform per bone, and every parent index to be -1 or an earlier bone.
HkxStatus model_space_pose(const HkxSkeleton& skeleton, std::span<const HkxQsTransform> local,
                           std::vector<HkxQsTransform>& out);

}  // namespace fo4::hkx

namespace fo4::hkx {

// Invariant: a report always names the bone and track it measured, so a still clip cannot read as a missing track.
struct HkxRootMotionSample {
  std::size_t frame{0};
  float time{0.0f};
  std::array<float, 3> translation{};
  std::array<float, 3> delta{};
};

struct HkxRootMotion {
  bool has_track{false};
  std::int32_t bone{-1};
  std::size_t track{0};
  std::size_t frame_count{0};
  float duration{0.0f};
  float frame_duration{0.0f};
  std::array<float, 3> total{};
  float distance{0.0f};
  float yaw_degrees{0.0f};
  std::array<float, 3> velocity{};
  bool loops{false};
  float loop_gap{0.0f};
  std::vector<HkxRootMotionSample> samples;
};

// Constraint: a clip that ends within this distance of where it started counts as a loop.
inline constexpr float kRootMotionLoopTolerance = 0.01f;

// Requires a decoded clip: the binding maps one track to `bone`, and that track holds at least one translation.
HkxStatus read_root_motion(const HkxAnimation& animation, const HkxAnimationBinding& binding,
                           std::int32_t bone, std::size_t sample_limit, HkxRootMotion& out);

}  // namespace fo4::hkx

namespace fo4::hkx {

// Invariant: a clip summary holds names, counts and the decoder's kind, never the sampled poses.
struct HkxSummaryClip {
  HkxAnimationKind kind{HkxAnimationKind::View};
  std::string class_name;
  float duration{0.0f};
  std::size_t frame_count{0};
  std::size_t track_count{0};
  std::size_t annotation_count{0};
};

// Invariant: names one animation object the decoder did not return, so an empty clip list is never silent.
struct HkxUndecodedClip {
  std::string class_name;
  std::string reason;
  std::string detail;
};

// Invariant: the summary reports the first skeleton, animation and binding a packfile holds, because the decoders stop there.
// Invariant: every animation object that did not decode lands in undecoded instead of vanishing from clips.
struct HkxSummary {
  bool has_skeleton{false};
  std::string skeleton_name;
  std::vector<std::string> bone_names;
  std::vector<std::int16_t> parent_indices;
  std::vector<HkxSummaryClip> clips;
  std::vector<HkxUndecodedClip> undecoded;
  std::vector<std::string> binding_skeletons;
  std::size_t object_count{0};
};

// Requires a decodable packfile; a container without a skeleton or a decoded animation yields the empty section.
HkxSummary read_summary(const HkxPackfile& packfile);

// Invariant: one line per entry with control bytes replaced, so a stored name cannot forge a summary line.
std::string render_summary(const HkxSummary& summary, std::size_t bone_limit = std::numeric_limits<std::size_t>::max());

}  // namespace fo4::hkx

namespace fo4::hkx {

enum class HkxEditStatus : std::uint8_t {
  Ok = 0,
  BadPackfile,
  UnsupportedClip,
  UnsupportedMotion,
  BindingMismatch,
  BadRange,
  BadValue,
  NotRebuildable,
  BudgetExceeded,
  WriteFailed,
  ZeroRotation,
  NoMirrorPairs,
  UnalignedRig,
};

// Invariant: this is the one spelling of a status, so a consumer's refusal text and the log cannot disagree.
const char* hkx_edit_status_name(HkxEditStatus status);

// Invariant: an edit keeps the track set, so the binding's track maps stay valid for the edited clip.
struct HkxClipEdit {
  HkxAnimation animation;
  HkxExtractedMotion motion;
};

struct HkxEditReport {
  std::size_t annotations_dropped{0};
  bool resampled{false};
  float position_error{0.0f};
  float rotation_error{0.0f};
  float scale_error{0.0f};
  std::size_t mirrored_pairs{0};
  std::vector<std::string> mirror_unwritten{};
  std::vector<std::string> mirror_ambiguous{};
};

struct HkxRetimeBudget {
  float position{std::numeric_limits<float>::infinity()};
  float rotation{std::numeric_limits<float>::infinity()};
  float scale{std::numeric_limits<float>::infinity()};
};

struct HkxKey {
  std::optional<std::array<float, 3>> translation;
  std::optional<std::array<float, 4>> rotation;
  std::optional<std::array<float, 3>> scale;
};

// Requires one decodable clip, no float tracks, absent or Default root motion and a binding at the clip; else refused.
HkxEditStatus open_clip_edit(std::span<const std::byte> source, HkxClipEdit& out);

// Constraint: every edit works on a copy and swaps it in on success; trim requires first <= last and two frames kept.
HkxEditStatus trim_clip(HkxClipEdit& clip, std::size_t first_frame, std::size_t last_frame,
                        HkxEditReport* report = nullptr);

// Requires a finite length in seconds that is above 0; the scale (length / current length) must be in [0.01, 100].
HkxEditStatus retime_clip_to_duration(HkxClipEdit& clip, float seconds, bool keep_frame_rate,
                                      const HkxRetimeBudget& budget = {}, HkxEditReport* report = nullptr);

// Requires a scale in [0.01, 100]; keep_frame_rate resamples, otherwise the same frames play at another rate.
HkxEditStatus retime_clip(HkxClipEdit& clip, float scale, bool keep_frame_rate, const HkxRetimeBudget& budget = {},
                          HkxEditReport* report = nullptr);

// Requires 1 <= blend_frames <= frame_count - 1; the last frames ease into frame 0 and root motion is left alone.
HkxEditStatus loop_clip(HkxClipEdit& clip, std::size_t blend_frames, HkxEditReport* report = nullptr);

// Requires at least one field set; a rotation must be finite and not all zero, and is stored normalised.
HkxEditStatus set_key(HkxClipEdit& clip, std::size_t track, std::size_t frame, const HkxKey& key);

HkxEditStatus copy_pose(HkxClipEdit& clip, std::size_t from_frame, std::size_t to_frame);

// Constraint: frame-structure edits must refuse with NotRebuildable while Default root motion has samples.
HkxEditStatus insert_frames(HkxClipEdit& clip, std::size_t at, std::size_t count);
HkxEditStatus delete_frames(HkxClipEdit& clip, std::size_t first, std::size_t count,
                            HkxEditReport* report = nullptr);
// Requires the moved block to start at `to` in the result; annotation times stay where they are.
HkxEditStatus move_frames(HkxClipEdit& clip, std::size_t first, std::size_t count, std::size_t to);

// Requires the clip's binding and its non-additive skeleton; writes the left/right mirror of from_frame into to_frame.
HkxEditStatus mirror_pose(HkxClipEdit& clip, const HkxSkeleton& skeleton, const HkxAnimationBinding& binding,
                          std::size_t from_frame, std::size_t to_frame, HkxEditReport* report = nullptr);

// Requires a finite time in [0, duration]; an unknown track name creates the track.
HkxEditStatus add_annotation(HkxClipEdit& clip, std::string_view track_name, float time, std::string_view text);
HkxEditStatus edit_annotation(HkxClipEdit& clip, std::size_t track, std::size_t index, float time,
                              std::string_view text);
HkxEditStatus remove_annotation(HkxClipEdit& clip, std::size_t track, std::size_t index);

struct HkxSaveOptions {
  bool spline{false};
  HkxSplineOptions spline_options{};
  float max_position_error{0.02f};
  float max_rotation_error{0.01f};
  float max_scale_error{0.01f};
};

// Requires `source` to be the file the edit was opened from; out stays empty on any refusal.
HkxEditStatus save_clip_edit(std::span<const std::byte> source, const HkxClipEdit& edited,
                             const HkxSaveOptions& options, std::vector<std::byte>& out,
                             HkxEditReport* report = nullptr);

// Requires `source` to be the file the edit was opened from; the check save_clip_edit runs on its own output, so a caller may pass an edit that differs from `written`.
HkxEditStatus verify_clip_save(std::span<const std::byte> source, const HkxClipEdit& edited, const HkxSaveOptions& options,
                               std::span<const std::byte> written, HkxEditReport* report = nullptr);

}  // namespace fo4::hkx

namespace fo4::hkx {

struct HkxAppend {
  std::vector<std::byte> bytes;
  // Invariant: object_index is the appended object's position in the file's object order.
  std::size_t object_index{0};
};

// Requires a reader-accepted packfile, a class the layout table knows, and instance_bytes of exactly its size.
HkxStatus append_object(std::span<const std::byte> source, std::string_view class_name, std::uint32_t signature,
                        std::span<const std::byte> instance_bytes, HkxAppend& out);

// Invariant: verify needs one more object with unchanged old offsets and bytes; empty skips the byte check.
HkxStatus verify_append(std::span<const std::byte> source, std::span<const std::byte> written,
                        std::span<const std::byte> expected_instance = {});

// Requires frame_count * track_count finite samples; appends a clip with transforms, optional float/annotation tracks, and no binding.
HkxStatus append_interleaved_animation(std::span<const std::byte> source, const HkxInterleavedAnimation& animation,
                                       HkxAppend& out);

// Requires a clip whose derived block timing is finite and positive; writes optional float/annotation tracks and no binding.
// Constraint: the reader accepts only the six rotation quantisations it decodes, so this writer uses format 5.
HkxStatus append_spline_animation(std::span<const std::byte> source, const HkxInterleavedAnimation& animation,
                                  const HkxSplineOptions& options, HkxAppend& out);

// Constraint: the packfile must be one read from `source` and edited in memory; it is laid out again with the source's headers.
HkxStatus rewrite_packfile(std::span<const std::byte> source, const HkxPackfile& packfile,
                           std::vector<std::byte>& out);

struct HkxRemoval {
  // Invariant: ascending indices into the object list as read, the requested objects plus any the cascade took.
  std::vector<std::size_t> removed;
  // Invariant: empty on success, else one sentence naming why nothing was removed.
  std::string refusal;
};

// Requires a packfile as read and not grown since: its object list must still match the data section's virtual fixups.
// Constraint: removal does not move anything, so the dead bytes are zeroed and their fixups dropped and the file does not shrink.
// Constraint: an object is refused while anything outside the dead bytes points at it; with cascade, an object whose referrers all died dies too.
// Invariant: on any refusal the packfile is unchanged; on success its object list is stale, so write it with rewrite_packfile and read the result.
HkxStatus remove_objects(HkxPackfile& packfile, std::span<const std::size_t> object_indices, bool cascade,
                         HkxRemoval& out);

struct HkxSubtree {
  std::size_t root{0};
  // Invariant: ascending object indices, the root included.
  std::vector<std::size_t> objects;
  // Invariant: ascending indices of objects the subtree points at but does not own.
  std::vector<std::size_t> shared;
};

// Requires a packfile as read; the subtree is the root plus every object whose referrers all belong to it, grown to a fixed point.
HkxStatus subtree_of(const HkxPackfile& packfile, std::size_t root, HkxSubtree& out);

struct HkxPaste {
  std::vector<std::byte> bytes;
  // Invariant: copies[i] is the new index of the i-th subtree object; root is the copy of the pasted root.
  std::vector<std::size_t> copies;
  std::size_t root{0};
  // Invariant: counts pointers re-aimed from an original object or region at its copy.
  std::size_t pointers{0};
  // Invariant: empty on success, else one sentence naming why nothing was pasted.
  std::string refusal;
};

// Constraint: an unattached copy at the end of the same file; a pointer to an object outside the subtree keeps its original target.
HkxStatus paste_subtree(std::span<const std::byte> bytes, std::size_t root, HkxPaste& out);

// Constraint: refuses a subtree that shares objects with its file, and one whose event or variable names are not a prefix of the target's.
HkxStatus paste_subtree(std::span<const std::byte> from, std::size_t root, std::span<const std::byte> into, HkxPaste& out);

enum class HkxRepackVerdict : std::uint8_t {
  Equal = 0,
  ReadFailed,
  Refused,
  RewriteFailed,
  RereadFailed,
  Differs,
};

struct HkxRepackReport {
  HkxRepackVerdict verdict{HkxRepackVerdict::ReadFailed};
  HkxStatus status{HkxStatus::Ok};
  // Invariant: informational only; the contract is model equality, and rewrite_packfile re-lays the fixup tables.
  bool bytes_identical{false};
  std::size_t source_size{0};
  std::size_t rewritten_size{0};
  // Invariant: empty unless the verdict is Differs, then one sentence naming the first differing part.
  std::string difference;
};

// Constraint: `b` is the reread of a rewrite of `a`, so b's section data may only extend a's with 0xFF filler; empty means equal.
std::string first_packfile_difference(const HkxPackfile& a, const HkxPackfile& b);

// Constraint: Equal means read, rewrite_packfile, reread gives the same packfile model; Refused is a writer-unsupported layout.
HkxRepackReport repack_check(std::span<const std::byte> bytes);

}  // namespace fo4::hkx

namespace fo4::hkx {

// Requires an animation object `object_index` with no annotation tracks; an existing list is UnsupportedLayout.
// Constraint: a non-finite time, a NUL byte or a string over 255 bytes is BadSection.
// Invariant: only the annotationTracks array header is patched; existing __data__ bytes and fixups stay, new bytes follow.
HkxStatus set_animation_annotations(std::span<const std::byte> source, std::size_t object_index,
                                    std::span<const HkxAnnotationTrack> tracks, HkxAppend& out);

}  // namespace fo4::hkx
