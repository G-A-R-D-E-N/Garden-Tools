#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/archive/assets.hpp"
#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/hkx/skeleton.hpp"

namespace fo4::hkx {

enum class AnimationKind : std::uint8_t { animation, behaviour, project, character, skeleton, other };

std::string_view animation_kind_name(AnimationKind kind);
std::optional<AnimationKind> animation_kind_from_name(std::string_view name);

struct AnimationProvider {
  std::string label;
  bool archive{false};
  std::filesystem::path source;
  std::filesystem::path file{};
};

struct AnimationIndexEntry {
  std::string path;
  AnimationKind kind{AnimationKind::other};
  std::string project;
  std::string race;
  std::string character;
  std::string folder;
  std::string actor_root;
  std::uint64_t size{0};
  AnimationProvider winner;
  std::vector<AnimationProvider> shadowed;
};

struct AnimationModel {
  std::string path;
  AnimationProvider provider;
};

struct AnimationIndex {
  // Invariant: entries are sorted by path and each path appears once, holding its winning provider and the providers it shadows.
  std::vector<AnimationIndexEntry> entries;
  // Invariant: models are the winning .nif files under an actors folder, sorted by path, so an actor match never rescans the disk.
  std::vector<AnimationModel> models;
  std::vector<std::string> notes;
};

struct AnimationIndexFilter {
  std::optional<AnimationKind> kind;
  std::string project;
  std::string race;
  std::string character;
  std::string query;
};

struct AnimationIndexFacets {
  std::vector<std::string> projects;
  std::vector<std::string> races;
  std::vector<std::string> characters;
};

struct AnimationActorAssets {
  std::string actor_root;
  std::optional<std::string> skeleton;
  std::optional<AnimationProvider> skeleton_provider;
  std::vector<std::string> skeleton_candidates;
  std::optional<std::string> skeleton_nif;
  std::optional<AnimationProvider> skeleton_nif_provider;
  std::vector<std::string> body_candidates;
  std::size_t body_candidate_total{0};
  std::optional<std::string> body;
  std::optional<AnimationProvider> body_provider;
  std::vector<std::string> notes;
};

// Constraint: the key is lowercased with forward slashes, and the kind, project, race and character come from the folders around the role folder.
AnimationIndexEntry classify_animation_path(std::string_view path);

// Requires a resolver whose roots are ordered highest priority first and whose archives are ordered lowest priority first.
AnimationIndex build_animation_index(const archive::AssetResolver& resolver);

// Invariant: the sources come back in winning order, loose roots first and then archives from the last one opened.
std::vector<AnimationProvider> animation_index_sources(const archive::AssetResolver& resolver);

AnimationProvider animation_provider(const archive::AssetResolver& resolver, const archive::AssetLocation& location);

std::vector<std::size_t> filter_animation_index(const AnimationIndex& index, const AnimationIndexFilter& filter);

AnimationIndexFacets animation_index_facets(const AnimationIndex& index);

// Invariant: an actor folder with several skeleton or body candidates reports them and picks none.
AnimationActorAssets resolve_animation_actor(const AnimationIndex& index, std::string_view entry_path);

struct AnimationAssetBytes {
  std::string path;
  AnimationProvider provider;
  std::filesystem::path loose_path;
  std::uint64_t size{0};
  std::vector<std::byte> bytes;
};

// Requires a path ending in .hkx, .hkt or .nif and throws archive::AssetPathError for any other extension or an unsafe path; returns nullopt when no source holds it.
// Invariant: the winner is the one locate picks, so it is the provider the index names, and nothing is written to disk.
// Invariant: bytes is filled only for an archive winner; a loose winner is named by loose_path and size, and a file over 256 MiB throws std::runtime_error.
std::optional<AnimationAssetBytes> read_animation_asset(const archive::AssetResolver& resolver, std::string_view path);

}  // namespace fo4::hkx

namespace fo4::hkx {

class AnimationSourceError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

struct AnimationSourceRequest {
  std::filesystem::path data_dir{};
  std::filesystem::path mo2_instance{};
  std::string profile{};
};

struct AnimationSources {
  archive::AssetResolver resolver;
  std::string manager{"none"};
  std::string profile;
  std::filesystem::path data_dir;
  // Invariant: true when an archive was skipped or an enabled mod folder is missing, so what the resolver sees is not the whole load order.
  bool incomplete{false};
  std::vector<std::string> notes;
};

// Requires a game Data folder or an MO2 instance whose ini names one, and throws AnimationSourceError instead of returning an empty default.
// Invariant: the resolver's roots are highest priority first and its archives lowest first, so loose files beat archives and a higher mod beats a lower one.
AnimationSources open_animation_sources(const AnimationSourceRequest& request);

}  // namespace fo4::hkx

namespace fo4::hkx {

// Invariant: an undriven flag is set only when the channel is not animated AND the bone's rest value is not the identity, within the thresholds in channel_audit.cpp.
struct HkxChannelTrack {
  std::size_t track{0};
  std::int32_t bone{-1};
  std::string bone_name;
  bool translation_undriven{false};
  bool rotation_undriven{false};
  bool scale_undriven{false};
  float rest_translation_length{0.0f};
  float rest_rotation_degrees{0.0f};
  float rest_scale_deviation{0.0f};
};

struct HkxChannelAudit {
  std::size_t tracks{0};
  std::size_t no_translation{0};
  std::size_t no_rotation{0};
  std::size_t no_scale{0};
  std::size_t offset_translation{0};
  std::size_t offset_rotation{0};
  std::size_t offset_scale{0};
  float max_translation_offset{0.0f};
  float max_rotation_degrees{0.0f};
  std::vector<HkxChannelTrack> offsets;
};

// Requires one in-range, unique bone per track like sample_pose: a bad map is BadSection and a View clip is UnsupportedLayout, never a guessed identity map.
HkxStatus audit_channels(const HkxSkeleton& skeleton, const HkxAnimation& animation, const HkxAnimationBinding& binding,
                         HkxChannelAudit& out);

}  // namespace fo4::hkx

namespace fo4::hkx {

inline constexpr float k_gltf_min_frame_rate = 30.0f;
inline constexpr std::size_t k_gltf_max_frames = 100000;
inline constexpr std::size_t k_gltf_max_frame_tracks = std::size_t{1} << 22;
// Constraint: the file-backed import paths read no more than this.
inline constexpr std::size_t k_gltf_max_file_bytes = std::size_t{64} * 1024 * 1024;

enum class HkxGltfStatus : std::uint8_t {
  Ok = 0,
  Malformed,            // container, JSON, buffer, accessor or index is broken
  SparseAccessor,       // an animation accessor uses sparse storage
  UnsupportedAccessor,  // not plain 32-bit float SCALAR, VEC3 or VEC4
  UnsupportedChannel,   // a path other than translation, rotation, scale or weights; or an unknown interpolation on a bone
  InvalidSkeleton,      // no bones, duplicate bone names, or parent and pose counts that do not match the bones
  NoSkin,
  AmbiguousSkin,        // several skins and no choice, no match, or more than one match
  NoAnimation,
  AmbiguousAnimation,   // several animations and no choice, no match, or more than one match
  BadJoint,             // a joint of the chosen skin has no name or shares one
  MissingBone,          // an animated joint names no bone of the skeleton
  HierarchyMismatch,    // a joint's parent differs from its bone's parent
  AnimatedNonBone,      // an animated non-bone node has bones below it, or is a joint of another skin
  DuplicateChannel,     // a bone has two channels for one path
  NoAnimatedBone,
  BadRotation,          // a zero, tiny or non-finite rotation
  BadKeyTimes,          // key times that do not strictly increase
  BadAnnotation,
  ClipTooLarge,         // too long, too short, or too many frame-tracks
  DegenerateTransform,  // a pose that cannot be decomposed
  UnsupportedRoot,      // not exactly one root bone, or a root half turn about a horizontal axis
};

const char* hkx_gltf_status_name(HkxGltfStatus status);

using HkxGltfUriLoader = std::function<std::vector<std::byte>(std::string_view uri)>;

struct HkxGltfOptions {
  // Requires a name when the file holds several animations.
  std::optional<std::string> animation;
  // Requires a skin index, skin name or root joint name when the file holds several skins.
  std::optional<std::string> skin;
  // Requires a loader for an external buffer; it resolves a relative, percent-decoded path and must stay in the folder.
  HkxGltfUriLoader load_uri;
};

struct HkxGltfImport {
  // Invariant: frame-major, one track per skeleton bone in skeleton order, positions in game units, Havok axes.
  HkxInterleavedAnimation animation;
  // Invariant: the root's planar travel and turn about Z, rebased to frame 0; all zero when the root is not animated.
  HkxExtractedMotion motion;
  std::vector<HkxAnimationAnnotation> annotations;
  float frame_rate{0.0f};
  std::vector<std::string> animated;
  std::vector<std::string> reference_only;
  std::vector<std::string> unmapped;
  std::vector<std::string> rest_mismatch;
  std::size_t weight_channels{0};
  std::size_t non_bone_channels{0};
  // Invariant: the worst gap between the glTF curves and the baked frames, in units, radians and scale.
  float sampling_position{0.0f};
  float sampling_rotation{0.0f};
  float sampling_scale{0.0f};
  // Invariant: set to the reason whenever the status is not Ok.
  std::string message;
};

// Requires a .glb, or a .gltf whose buffers are data: URIs or readable through options.load_uri.
// Requires skeleton.bone_names, parent_indices and reference_pose to be the same length.
// Constraint: fail closed; any input the baker cannot place exactly is refused and `out` is left cleared.
HkxGltfStatus import_gltf_animation(std::span<const std::byte> bytes, const HkxSkeleton& skeleton,
                                    const HkxGltfOptions& options, HkxGltfImport& out);

enum class HkxGltfExportStatus : std::uint8_t {
  Ok = 0,
  InvalidSkeleton,    // no bones, unnamed or duplicate bones, a bad parent or pose count, or a cycle
  UnsupportedRoot,    // not exactly one root bone
  AdditiveClip,       // the binding's blend hint is not normal
  UnsupportedMotion,  // a root-motion frame that cannot be read in full, or motion too sharp to keep
  BadClip,            // undecoded, under two frames, unmapped tracks, or a bone turning too sharply to keep
  NoBoneTrack,
  ClipTooLarge,
  BadValue,
};

const char* hkx_gltf_export_status_name(HkxGltfExportStatus status);

struct HkxGltfExportOptions {
  std::string name;
};

struct HkxGltfExport {
  std::vector<std::byte> bytes;
  std::size_t bones{0};
  std::size_t animated{0};
  std::size_t frames{0};
  float frame_rate{0.0f};
  float duration{0.0f};
  std::size_t annotations_written{0};
  std::size_t annotations_skipped{0};
  std::size_t float_tracks{0};
  bool root_motion{false};
  // Invariant: set to the reason whenever the status is not Ok.
  std::string message;
};

// Requires the skeleton the binding maps onto, with exactly one root bone, and a non-additive clip of two frames or
// more. Constraint: writes a .glb that import_gltf_animation reads back; extracted motion is baked into the root bone's
// keys.
HkxGltfExportStatus export_gltf_animation(const HkxSkeleton& skeleton, const HkxAnimation& animation,
                                          const HkxAnimationBinding& binding, const HkxExtractedMotion& motion,
                                          const HkxGltfExportOptions& options, HkxGltfExport& out);

}  // namespace fo4::hkx

namespace fo4::hkx {

enum class HkxTrackNameSource : std::uint8_t {
  None = 0,
  Explicit,
  Sibling,
  Embedded,
};

const char* hkx_track_name_source_name(HkxTrackNameSource source);

using HkxReadFilter = std::function<bool(const std::filesystem::path&)>;

struct HkxTrackNames {
  std::vector<std::string> names;
  HkxTrackNameSource source{HkxTrackNameSource::None};
  std::filesystem::path skeleton;
};

// Constraint: a track with no map entry, a bone outside the skeleton or no skeleton is named "track N".
std::string track_name(const HkxAnimationBinding& binding, const HkxSkeleton* skeleton, std::size_t track);

// Constraint: looks only in the CharacterAssets folder beside the Animations ancestor, then in the animation's own folder; nullopt when no file there reads as a skeleton. A candidate the allowed filter refuses is never opened, and one with fewer bones than the binding's track map reaches is skipped.
std::optional<std::filesystem::path> find_sibling_skeleton(const std::filesystem::path& animation_path,
                                                           const HkxAnimationBinding* binding = nullptr,
                                                           const HkxReadFilter& allowed = {});

// Constraint: an .hkx entry (case-insensitive) whose file name starts with "skeleton" or that sits under a CharacterAssets folder; either slash separates.
bool is_skeleton_entry(std::string_view entry_name);

// Constraint: the first entry under the CharacterAssets folder beside the last "/Animations/" of the animation entry that is_skeleton_entry accepts; nullopt without one.
std::optional<std::string> skeleton_entry_name(std::string_view animation_entry, std::span<const std::string> entry_names);

// Constraint: refuses blank text, a colon, a leading slash, a ".." part, and anything that does not end in .hkx or .hkt.
bool is_safe_virtual_path(std::string_view virtual_path);

// Constraint: a safe hint wins with forward slashes and no leading slash; otherwise the caller's data-relative path, which may be nullopt.
std::optional<std::string> packed_animation_key(const std::optional<std::string>& data_relative, std::string_view hint);

// Constraint: skeleton order is the explicit path, the sibling skeleton, then the one in the animation packfile; one that cannot be read is skipped, never an error.
HkxTrackNames name_tracks(const std::filesystem::path& animation_path, const HkxPackfile& animation, const HkxAnimationBinding& binding,
                          std::size_t track_count, const std::filesystem::path& explicit_skeleton = {},
                          const HkxReadFilter& allowed = {});

}  // namespace fo4::hkx

namespace fo4::hkx {

enum class ModlistScanMode : std::uint8_t { characters, clips };

struct ModlistScanLimits {
  std::size_t max_files{5000};
  std::size_t max_findings{200};
  std::size_t max_details{40};
  std::size_t max_animations{2000};
};

struct ModlistFinding {
  // Invariant: one of unreadable-character, unreadable-behaviour, missing-animations, missing-clip-animations, roundtrip-loss.
  std::string kind;
  std::string path;
  std::string source;
  // Invariant: the first max_details lines; detail_total holds the exact count.
  std::vector<std::string> details;
  std::size_t detail_total{0};
};

struct ModlistScan {
  ModlistScanMode mode{ModlistScanMode::characters};
  std::size_t mod_roots{0};
  std::size_t candidates{0};
  std::size_t scanned{0};
  std::size_t checked{0};
  std::size_t broken{0};
  std::size_t missing{0};
  std::size_t unreadable{0};
  std::size_t round_trip_losses{0};
  std::size_t findings_total{0};
  std::vector<ModlistFinding> findings;
  bool truncated_files{false};
  bool truncated_findings{false};
  bool truncated_animations{false};
  bool incomplete{false};
  std::vector<std::string> notes;

  // Invariant: ok means no missing reference, unreadable file or round-trip loss; complete means no read was cut or missed (a findings list cut at its cap is not one, the totals are exact), so ok without complete is not a clean verdict.
  bool ok() const { return missing == 0 && unreadable == 0 && round_trip_losses == 0; }
  bool complete() const { return !truncated_files && !truncated_animations && !incomplete; }
};

// Requires data_dir to be the game's Data folder, so files it provides are not counted as a mod's; the winning copy of each mod-owned file is judged from the full view.
ModlistScan scan_modlist(const archive::AssetResolver& assets, const std::filesystem::path& data_dir, ModlistScanMode mode,
                         const ModlistScanLimits& limits);

// Requires an MO2 instance, because a modlist scan is about the mods; throws AnimationSourceError with that reason when none is given.
ModlistScan run_modlist_scan(const AnimationSourceRequest& request, ModlistScanMode mode, const ModlistScanLimits& limits);

}  // namespace fo4::hkx

namespace fo4::hkx {

enum class HkxGltfSaveStatus : std::uint8_t {
  Ok = 0,
  BadImport,            // the import does not match the skeleton, or holds no frames
  BadTemplate,          // not a packfile this writer can lay out again
  TemplateNoClip,       // not exactly one decodable clip
  TemplateNoBinding,    // no single binding that names the template clip
  TemplateFloatTracks,  // float tracks would be dropped
  TemplateTrackMap,     // the track-to-bone map is out of range, repeated or missing
  UnmappedBone,         // glTF animates a bone the template has no track for
  AnnotationsReplaced,  // the template has events and replace_annotations is off
  MotionReplaced,       // the template frame has motion and replace_motion is off
  UnsupportedMotion,    // frame class, up axis or a moving root with no frame
  SharedData,           // the template clip cannot be cut out without touching other data
  WriteFailed,          // a writer refused the clip
  ReadBack,             // the reopened file disagrees with what was meant
  OverBudget,           // the stored curves drift past the error budget
  SkeletonMismatch,     // the binding names a different skeleton than the one given
};

const char* hkx_gltf_save_status_name(HkxGltfSaveStatus status);

struct HkxGltfSaveOptions {
  bool replace_annotations{false};
  bool replace_motion{false};
  HkxSplineOptions spline;
  float max_position_error{0.05f};
  float max_rotation_error{0.002f};
  float max_scale_error{0.002f};
  // Appends a track to the template binding for each animated bone it lacks.
  bool add_tracks{false};
};

struct HkxGltfSaveReport {
  std::size_t tracks{0};
  std::size_t frames{0};
  float frame_rate{0.0f};
  float duration{0.0f};
  // Invariant: one name per template track, in track order; a track is animated or held at the reference pose.
  std::vector<std::string> animated;
  std::vector<std::string> reference_tracks;
  // Invariant: skeleton bones the template has no track for; glTF did not animate them, so nothing was lost.
  std::vector<std::string> untracked_bones;
  std::vector<std::string> added_tracks;
  std::vector<std::string> unmapped_joints;
  std::vector<std::string> rest_mismatch;
  std::size_t weight_channels{0};
  std::size_t non_bone_channels{0};
  std::size_t annotations_replaced{0};
  std::size_t annotations_written{0};
  bool motion_replaced{false};
  std::size_t motion_samples{0};
  bool binding_linked{false};
  std::string binding_skeleton_name;
  // Invariant: match, mismatch, or unverified when either name is empty.
  std::string skeleton_match;
  float sampling_position{0.0f};
  float sampling_rotation{0.0f};
  float sampling_scale{0.0f};
  float readback_position{0.0f};
  float readback_rotation{0.0f};
  float readback_scale{0.0f};
  // Invariant: set to the reason whenever the status is not Ok.
  std::string message;
};

struct HkxGltfSave {
  // Invariant: empty unless the status is Ok, so a refusal never hands back a half-written file.
  std::vector<std::byte> bytes;
  HkxGltfSaveReport report;
};

// Requires a template packfile that holds one clip and one binding naming it, and an import made against `skeleton`.
// Constraint: the template's binding is kept; its animation pointer moves to the new clip, and add_tracks only appends to its track map.
// Constraint: fail closed; any template or import this cannot place exactly is refused and `out.bytes` stays empty.
HkxGltfSaveStatus save_gltf_animation(std::span<const std::byte> template_bytes, const HkxSkeleton& skeleton,
                                      const HkxGltfImport& imported, const HkxGltfSaveOptions& options,
                                      HkxGltfSave& out);

}  // namespace fo4::hkx
