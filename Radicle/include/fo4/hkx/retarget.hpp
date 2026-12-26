#pragma once

#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/skeleton.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fo4::hkx {

struct HkxBonePair {
  std::string source;
  std::string target;
};

// Target bone names of one leg or arm; each bone descends from the one before it, directly or through other bones.
struct HkxLimb {
  std::string root;
  std::string middle;
  std::string end;
};

// Invariant: the two distances are given together with 0 <= hold_within <= release_beyond, or not at all (always held).
struct HkxHandGrip {
  HkxLimb arm;
  std::string anchor;
  std::optional<float> hold_within{};
  std::optional<float> release_beyond{};
};

struct HkxRetargetOptions {
  // Invariant: a pair overrides name matching for its target; an empty source leaves that target at its reference pose.
  std::vector<HkxBonePair> bone_map{};
  bool match_names{true};
  std::vector<HkxLimb> feet{};
  std::vector<HkxHandGrip> grips{};
  // Constraint: a calibration pair, one local transform per bone of its skeleton; both empty means the reference poses.
  std::vector<HkxQsTransform> source_pose{};
  std::vector<HkxQsTransform> target_pose{};
};

enum class HkxRetargetStatus : std::uint8_t {
  Ok,
  BadClip,
  BadSkeleton,
  BadBoneMap,
  SkeletonMismatch,
  UnsupportedClip,
  UnsupportedMotion,
  WriteFailed,
  BadLimb,
  BadPose,
};

const char* hkx_retarget_status_name(HkxRetargetStatus status);

struct HkxRetargetMap {
  // Invariant: one entry per target bone; the source bone index, or -1.
  std::vector<std::int32_t> source_of;
  std::vector<HkxBonePair> mapped;
  std::vector<std::string> unmatched_source;
  std::vector<std::string> unmatched_target;
};

struct HkxRetargetReport {
  HkxRetargetMap map;
  std::size_t clips{0};
  std::size_t frames{0};
  std::size_t tracks{0};
  float scale{1.0f};
  bool additive{false};
  bool converted_from_ps4{false};
  // Invariant: set when feet or grips were asked for and an additive clip took none of them.
  bool limbs_skipped{false};
  // Frame and limb pairs whose goal lay beyond the limb's reach.
  std::size_t unreached{0};
  float readback_position{0.0f};
  float readback_rotation{0.0f};
  // Invariant: set to the reason whenever the status is not Ok.
  std::string message;
};

struct HkxRetarget {
  // Invariant: empty unless the status is Ok.
  std::vector<std::byte> bytes;
  HkxRetargetReport report;
};

HkxRetargetStatus map_retarget_bones(const HkxSkeleton& source, const HkxSkeleton& target, const HkxRetargetOptions& options,
                                     HkxRetargetMap& out, std::string& message);

// Requires `source_local` with one local transform per source bone for each frame, frame-major; deltas when blend_hint is not 0.
// Invariant: rotations move as model-space turns from the base pose; `out` holds the mapped targets in bone order.
// Sets the report's scale, additive, limbs_skipped, unreached and message.
HkxRetargetStatus retarget_samples(const HkxSkeleton& source, const HkxSkeleton& target, const HkxRetargetOptions& options,
                                   const HkxRetargetMap& map, std::span<const HkxQsTransform> source_local, std::size_t frames,
                                   std::int8_t blend_hint, HkxInterleavedAnimation& out, HkxRetargetReport& report);

// Lays the first frame of a one-clip, non-additive PC or PS4 packfile over the skeleton's reference pose.
HkxRetargetStatus read_retarget_pose(std::span<const std::byte> clip, const HkxSkeleton& skeleton,
                                     std::vector<HkxQsTransform>& out, std::string& message);

// Requires a PC or PS4 packfile whose every clip has one binding made for `source`; the output is a PC packfile.
// match_names compares names ignoring ASCII case.
HkxRetargetStatus retarget_clip(std::span<const std::byte> clip, const HkxSkeleton& source, const HkxSkeleton& target,
                                const HkxRetargetOptions& options, HkxRetarget& out);

}  // namespace fo4::hkx
