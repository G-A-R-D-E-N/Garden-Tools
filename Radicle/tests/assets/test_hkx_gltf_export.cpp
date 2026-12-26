#include "fo4/hkx/animation_index.hpp"
#include "fo4/hkx/animation.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

using fo4::hkx::export_gltf_animation;
using fo4::hkx::HkxAnimation;
using fo4::hkx::HkxAnimationBinding;
using fo4::hkx::HkxAnimationKind;
using fo4::hkx::HkxAnimationTrack;
using fo4::hkx::HkxExtractedMotion;
using fo4::hkx::HkxGltfExport;
using fo4::hkx::HkxGltfExportStatus;
using fo4::hkx::HkxGltfImport;
using fo4::hkx::HkxGltfStatus;
using fo4::hkx::HkxMotionKind;
using fo4::hkx::HkxQsTransform;
using fo4::hkx::HkxSkeleton;
using fo4::hkx::import_gltf_animation;
using fo4::hkx::sample_pose;

namespace {

constexpr std::size_t k_frames = 31;
constexpr float k_full_turn = 6.2831853f;

std::array<float, 4> axis_angle(float x, float y, float z, float angle) {
  const float length = std::sqrt(x * x + y * y + z * z);
  const float s = std::sin(angle / 2) / length;
  return {x * s, y * s, z * s, std::cos(angle / 2)};
}

HkxQsTransform transform(std::array<float, 3> translation, std::array<float, 4> rotation, float scale = 1.0f) {
  HkxQsTransform out;
  out.translation = translation;
  out.rotation = rotation;
  out.scale = {scale, scale, scale};
  return out;
}

HkxSkeleton rig() {
  HkxSkeleton out;
  out.name = "skeleton";
  out.bone_names = {"Root", "COM", "Spine1", "Head"};
  out.parent_indices = {-1, 0, 1, 2};
  out.reference_pose = {transform({0, 0, 0}, {0, 0, 0, 1}), transform({0, 0, 60}, axis_angle(1, 0, 0, 0.3f)),
                        transform({1, 2, 5}, axis_angle(0, 1, 0, -0.5f)),
                        transform({0, 0, 7}, axis_angle(1, 1, 1, 0.7f))};
  return out;
}

struct Clip {
  HkxAnimation animation;
  HkxAnimationBinding binding;
  HkxExtractedMotion motion;
};

HkxQsTransform key(std::size_t bone, std::size_t frame) {
  const float t = static_cast<float>(frame) / static_cast<float>(k_frames - 1);
  if (bone == 0)
    return transform({2, 3, 1}, axis_angle(0, 0, 1, 0.4f));
  return transform({static_cast<float>(bone) + t, 4.0f * t, 60.0f - static_cast<float>(bone)},
                   axis_angle(0.2f, 1.0f, static_cast<float>(bone), 0.1f + 1.5f * t), bone == 2 ? 1.25f : 1.0f);
}

Clip walk(const std::vector<std::int16_t>& bones = {0, 1, 2}) {
  Clip out;
  out.animation.kind = HkxAnimationKind::Interleaved;
  out.animation.duration = 1.0f;
  out.animation.frame_count = k_frames;
  for (const std::int16_t bone : bones) {
    HkxAnimationTrack track;
    for (std::size_t f = 0; f < k_frames; ++f) {
      const auto pose = key(static_cast<std::size_t>(bone), f);
      track.translations.push_back(pose.translation);
      track.rotations.push_back(pose.rotation);
      track.scales.push_back(pose.scale);
    }
    out.animation.tracks.push_back(std::move(track));
  }
  out.binding.transform_track_to_bone_indices = bones;
  return out;
}

void add_motion(Clip& clip) {
  clip.motion.kind = HkxMotionKind::Default;
  clip.motion.duration = clip.animation.duration;
  for (std::size_t f = 0; f < k_frames; ++f) {
    const float t = static_cast<float>(f) / static_cast<float>(k_frames - 1);
    clip.motion.samples.push_back({20.0f * t, 90.0f * t, 0.0f, 1.2f * t});
  }
}

void keep_frames(Clip& clip, std::size_t frames) {
  clip.animation.frame_count = frames;
  for (HkxAnimationTrack& track : clip.animation.tracks) {
    track.translations.resize(frames);
    track.rotations.resize(frames);
    track.scales.resize(frames);
  }
}

HkxSkeleton wide_rig() {
  HkxSkeleton out;
  out.name = "skeleton";
  out.parent_indices.assign(400, 0);
  out.parent_indices[0] = -1;
  out.reference_pose.assign(400, transform({0, 0, 0}, {0, 0, 0, 1}));
  for (std::size_t bone = 0; bone < 400; ++bone)
    out.bone_names.push_back("Bone" + std::to_string(bone));
  return out;
}

Clip still_clip(std::size_t frames, float duration) {
  Clip out = walk({1});
  out.animation.duration = duration;
  out.animation.frame_count = frames;
  out.animation.tracks[0].translations.assign(frames, {0.0f, 0.0f, 0.0f});
  out.animation.tracks[0].rotations.assign(frames, {0.0f, 0.0f, 0.0f, 1.0f});
  out.animation.tracks[0].scales.assign(frames, {1.0f, 1.0f, 1.0f});
  return out;
}

void add_turn(Clip& clip, float radians) {
  clip.motion.kind = HkxMotionKind::Default;
  clip.motion.duration = clip.animation.duration;
  clip.motion.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, radians}};
}

HkxGltfImport round_trip(const Clip& clip, HkxGltfExport& exported) {
  const auto status = export_gltf_animation(rig(), clip.animation, clip.binding, clip.motion, {"walk"}, exported);
  EXPECT_EQ(status, HkxGltfExportStatus::Ok) << exported.message;
  HkxGltfImport imported;
  EXPECT_EQ(import_gltf_animation(exported.bytes, rig(), {}, imported), HkxGltfStatus::Ok) << imported.message;
  return imported;
}

void expect_keys(const HkxGltfImport& imported, std::size_t bone, const std::vector<HkxQsTransform>& want) {
  const std::size_t tracks = imported.animation.track_count;
  for (std::size_t f = 0; f < want.size(); ++f) {
    const std::size_t at = f * tracks + bone;
    for (std::size_t c = 0; c < 3; ++c) {
      EXPECT_NEAR(imported.animation.translations[at][c], want[f].translation[c], 1e-3f) << bone << " frame " << f;
      EXPECT_NEAR(imported.animation.scales[at][c], want[f].scale[c], 1e-4f) << bone << " frame " << f;
    }
    float along = 0.0f;
    for (std::size_t c = 0; c < 4; ++c)
      along += imported.animation.rotations[at][c] * want[f].rotation[c];
    EXPECT_NEAR(std::fabs(along), 1.0f, 1e-5f) << bone << " frame " << f;
  }
}

std::vector<HkxQsTransform> keys_of(std::size_t bone) {
  std::vector<HkxQsTransform> out;
  for (std::size_t f = 0; f < k_frames; ++f)
    out.push_back(key(bone, f));
  return out;
}

HkxGltfExportStatus refusal_of(const HkxSkeleton& skeleton, const Clip& clip) {
  HkxGltfExport out;
  const auto status = export_gltf_animation(skeleton, clip.animation, clip.binding, clip.motion, {}, out);
  EXPECT_TRUE(out.bytes.empty());
  EXPECT_FALSE(out.message.empty());
  return status;
}

}  // namespace

TEST(HkxGltfExport, RoundTripsBoneKeysRootMotionAndAnnotationsThroughTheImporter) {
  Clip clip = walk();
  add_motion(clip);
  clip.animation.annotation_tracks = {{"a", {{0.5f, "HitFrame"}}}, {"b", {{0.25f, "footstep"}}}};
  HkxGltfExport exported;
  const auto imported = round_trip(clip, exported);

  EXPECT_EQ(exported.animated, 3u);
  EXPECT_TRUE(exported.root_motion);
  ASSERT_EQ(imported.animation.frame_count, k_frames);
  EXPECT_FLOAT_EQ(imported.animation.duration, 1.0f);
  EXPECT_EQ(imported.animated, (std::vector<std::string>{"Root", "COM", "Spine1"}));
  EXPECT_EQ(imported.reference_only, (std::vector<std::string>{"Head"}));
  EXPECT_TRUE(imported.rest_mismatch.empty());
  EXPECT_TRUE(imported.unmapped.empty());
  for (std::size_t bone = 0; bone < 3; ++bone)
    expect_keys(imported, bone, keys_of(bone));
  expect_keys(imported, 3, std::vector<HkxQsTransform>(k_frames, rig().reference_pose[3]));

  ASSERT_EQ(imported.motion.samples.size(), k_frames);
  for (std::size_t f = 0; f < k_frames; ++f) {
    for (std::size_t c = 0; c < 4; ++c) {
      EXPECT_NEAR(imported.motion.samples[f][c], clip.motion.samples[f][c], 2e-3f) << "frame " << f;
    }
  }
  ASSERT_EQ(imported.annotations.size(), 2u);
  EXPECT_EQ(imported.annotations[0].text, "footstep");
  EXPECT_FLOAT_EQ(imported.annotations[0].time, 0.25f);
  EXPECT_EQ(imported.annotations[1].text, "HitFrame");
}

TEST(HkxGltfExport, BakesRootMotionIntoARootThatHasNoTrack) {
  Clip clip = walk({1});
  add_motion(clip);
  HkxGltfExport exported;
  const auto imported = round_trip(clip, exported);

  EXPECT_EQ(imported.animated, (std::vector<std::string>{"Root", "COM"}));
  ASSERT_EQ(imported.motion.samples.size(), k_frames);
  for (std::size_t c = 0; c < 4; ++c)
    EXPECT_NEAR(imported.motion.samples.back()[c], clip.motion.samples.back()[c], 2e-3f);
  expect_keys(imported, 1, keys_of(1));
}

TEST(HkxGltfExport, KeepsTheTrackSetWhenThereIsNoRootMotion) {
  HkxGltfExport exported;
  const auto imported = round_trip(walk({1, 2}), exported);
  EXPECT_FALSE(exported.root_motion);
  EXPECT_EQ(imported.animated, (std::vector<std::string>{"COM", "Spine1"}));
  ASSERT_EQ(imported.motion.samples.size(), k_frames);
  EXPECT_EQ(imported.motion.samples.back(), (std::array<float, 4>{0.0f, 0.0f, 0.0f, 0.0f}));
}

TEST(HkxGltfExport, ClampsLateNotesAndSkipsOnesTheImporterRefuses) {
  Clip clip = walk();
  clip.animation.annotation_tracks = {
      {"a", {{9.0f, "late"}, {0.5f, ""}, {std::numeric_limits<float>::quiet_NaN(), "lost"}}}};
  HkxGltfExport exported;
  const auto imported = round_trip(clip, exported);
  EXPECT_EQ(exported.annotations_written, 1u);
  EXPECT_EQ(exported.annotations_skipped, 2u);
  ASSERT_EQ(imported.annotations.size(), 1u);
  EXPECT_FLOAT_EQ(imported.annotations[0].time, 1.0f);
}

TEST(HkxGltfExport, RefusesClipsItCannotExportFaithfully) {
  Clip additive = walk();
  additive.binding.blend_hint = 1;
  EXPECT_EQ(refusal_of(rig(), additive), HkxGltfExportStatus::AdditiveClip);

  HkxSkeleton two_roots = rig();
  two_roots.parent_indices[1] = -1;
  EXPECT_EQ(refusal_of(two_roots, walk()), HkxGltfExportStatus::UnsupportedRoot);

  Clip still = walk();
  still.animation.frame_count = 1;
  EXPECT_EQ(refusal_of(rig(), still), HkxGltfExportStatus::BadClip);

  Clip stray = walk();
  stray.binding.transform_track_to_bone_indices[2] = 9;
  EXPECT_EQ(refusal_of(rig(), stray), HkxGltfExportStatus::BadClip);

  Clip unread = walk();
  unread.motion.kind = HkxMotionKind::Unsupported;
  EXPECT_EQ(refusal_of(rig(), unread), HkxGltfExportStatus::UnsupportedMotion);

  EXPECT_EQ(refusal_of(rig(), walk({})), HkxGltfExportStatus::NoBoneTrack);
}

// Regression: the export reported success for files the importer then refused.
TEST(HkxGltfExport, RefusesClipsTheImporterWouldNotReadBack) {
  Clip flattened = walk();
  flattened.animation.tracks[1].scales[0] = {0.0f, 1.0f, 1.0f};
  EXPECT_EQ(refusal_of(rig(), flattened), HkxGltfExportStatus::BadValue);

  Clip inside_out = walk();
  inside_out.animation.tracks[1].scales[0] = {-1.0f, 1.0f, 1.0f};
  EXPECT_EQ(refusal_of(rig(), inside_out), HkxGltfExportStatus::BadValue);

  Clip tipped = walk();
  tipped.animation.tracks[0].rotations.assign(k_frames, {1.0f, 0.0f, 0.0f, 0.0f});
  EXPECT_EQ(refusal_of(rig(), tipped), HkxGltfExportStatus::UnsupportedRoot);

  EXPECT_EQ(refusal_of(wide_rig(), still_clip(6000, 400.0f)), HkxGltfExportStatus::ClipTooLarge);
}

// Regression: root motion was sampled at the clip's frames only, so motion between two frames was dropped.
TEST(HkxGltfExport, KeepsRootMotionThatMovesBetweenTwoFrames) {
  Clip clip = walk({1});
  keep_frames(clip, 2);
  clip.motion.kind = HkxMotionKind::Default;
  clip.motion.duration = 1.0f;
  clip.motion.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {10.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}};
  HkxGltfExport exported;
  const auto imported = round_trip(clip, exported);

  EXPECT_EQ(exported.frames, 2u);
  ASSERT_EQ(imported.motion.samples.size(), k_frames);
  EXPECT_NEAR(imported.motion.samples[15][0], 10.0f, 2e-3f);
}

TEST(HkxGltfExport, RefusesAClipBoundToAnotherSkeleton) {
  Clip other = walk();
  other.binding.original_skeleton_name = "Other";
  EXPECT_EQ(refusal_of(rig(), other), HkxGltfExportStatus::BadClip);

  Clip same = walk();
  same.binding.original_skeleton_name = "SKELETON";
  HkxGltfExport exported;
  round_trip(same, exported);
  EXPECT_EQ(exported.animated, 3u);
}

// Regression: root motion past the animation's end was cut off and the export still reported success.
TEST(HkxGltfExport, RefusesRootMotionThatRunsPastTheAnimation) {
  Clip longer = walk({1});
  add_motion(longer);
  longer.motion.duration = 2.0f;
  EXPECT_EQ(refusal_of(rig(), longer), HkxGltfExportStatus::UnsupportedMotion);

  Clip settled = walk({1});
  settled.motion.kind = HkxMotionKind::Default;
  settled.motion.duration = 2.0f;
  settled.motion.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {10.0f, 0.0f, 0.0f, 0.0f}, {10.0f, 0.0f, 0.0f, 0.0f}};
  HkxGltfExport exported;
  round_trip(settled, exported);
  EXPECT_TRUE(exported.root_motion);
}

// Regression: the export reported success for a .glb larger than the file-backed importers read.
TEST(HkxGltfExport, RefusesAFileLargerThanImportReads) {
  const Clip clip = walk();
  HkxGltfExport out;
  const std::string name(fo4::hkx::k_gltf_max_file_bytes, 'a');
  EXPECT_EQ(export_gltf_animation(rig(), clip.animation, clip.binding, clip.motion, {name}, out),
            HkxGltfExportStatus::ClipTooLarge);
  EXPECT_TRUE(out.bytes.empty());
}

// Regression: an annotation the HKX writer refuses went into the .glb, so the round trip could not be saved.
TEST(HkxGltfExport, RefusesAnAnnotationTheHkxWriterCannotSave) {
  Clip clip = walk();
  clip.animation.annotation_tracks = {{"a", {{0.5f, std::string(256, 'n')}}}};
  EXPECT_EQ(refusal_of(rig(), clip), HkxGltfExportStatus::BadValue);

  clip.animation.annotation_tracks[0].annotations[0].text.resize(255);
  HkxGltfExport exported;
  const auto imported = round_trip(clip, exported);
  ASSERT_EQ(imported.annotations.size(), 1u);
  EXPECT_EQ(imported.annotations[0].text.size(), 255u);
}

// Regression: the keys either side of a whole turn are the same rotation, so the turn was dropped.
TEST(HkxGltfExport, KeepsWholeTurnsOfRootMotion) {
  Clip clip = walk({1});
  keep_frames(clip, 2);
  add_turn(clip, 2.0f * k_full_turn);
  HkxGltfExport exported;
  const auto imported = round_trip(clip, exported);

  ASSERT_EQ(imported.motion.samples.size(), k_frames);
  EXPECT_NEAR(imported.motion.samples[15][3], k_full_turn, 2e-3f);
  EXPECT_NEAR(imported.motion.samples.back()[3], 2.0f * k_full_turn, 2e-3f);
}

TEST(HkxGltfExport, RefusesATurnThatNoReadableKeySpacingCanHold) {
  Clip clip = walk({1});
  keep_frames(clip, 2);
  clip.animation.duration = 1.0f / 240.0f;
  add_turn(clip, k_full_turn);
  EXPECT_EQ(refusal_of(rig(), clip), HkxGltfExportStatus::UnsupportedMotion);
}

// Regression: the clip nlerps between frames and glTF slerps between keys, so a wide turn of a bone drifted.
TEST(HkxGltfExport, FollowsAWideBoneTurnBetweenTwoFrames) {
  Clip clip = walk({1});
  keep_frames(clip, 2);
  clip.animation.tracks[0].rotations = {{0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 0.0f}};
  HkxGltfExport exported;
  const auto imported = round_trip(clip, exported);

  ASSERT_EQ(imported.animation.frame_count, k_frames);
  std::vector<HkxQsTransform> pose;
  for (std::size_t f = 0; f < k_frames; ++f) {
    const float time = static_cast<float>(f) / static_cast<float>(k_frames - 1);
    ASSERT_EQ(sample_pose(rig(), clip.animation, clip.binding, time, pose), fo4::hkx::HkxStatus::Ok);
    float along = 0.0f;
    for (std::size_t c = 0; c < 4; ++c)
      along += imported.animation.rotations[f * imported.animation.track_count + 1][c] * pose[1].rotation[c];
    EXPECT_GT(std::fabs(along), std::cos(0.01f)) << "frame " << f;
  }
}

// Regression: keys added for root motion ignored the importer's frame budget, so a long clip was refused.
TEST(HkxGltfExport, AddsNoMoreKeysThanALongClipCanReadBack) {
  Clip clip = still_clip(3001, 100.0f);
  clip.motion.kind = HkxMotionKind::Default;
  clip.motion.duration = 100.0f;
  for (std::size_t i = 0; i <= 24000; ++i) {
    const float at = static_cast<float>(i % 8);
    clip.motion.samples.push_back({at <= 3.0f ? 0.1f * at : 0.06f * (8.0f - at), 0.0f, 0.0f, 0.0f});
  }
  HkxGltfExport exported;
  EXPECT_EQ(export_gltf_animation(wide_rig(), clip.animation, clip.binding, clip.motion, {}, exported),
            HkxGltfExportStatus::Ok)
      << exported.message;
}

// Regression: key spacing dropped a motion sample next to a frame and the export still reported success.
TEST(HkxGltfExport, RefusesAMotionExcursionNoReadableKeySpacingCanHold) {
  Clip clip = walk({1});
  keep_frames(clip, 2);
  clip.motion.kind = HkxMotionKind::Default;
  clip.motion.duration = 1.0f;
  clip.motion.samples.assign(1001, {0.0f, 0.0f, 0.0f, 0.0f});
  clip.motion.samples[999][0] = 0.5f;
  EXPECT_EQ(refusal_of(rig(), clip), HkxGltfExportStatus::UnsupportedMotion);
}

// Regression: rotation error went unchecked where keys could not be added, so a drifting file was written.
TEST(HkxGltfExport, RefusesABoneTurnNoReadableKeySpacingCanHold) {
  Clip clip = walk({1});
  keep_frames(clip, 2);
  clip.animation.duration = 1.0f / 240.0f;
  clip.animation.tracks[0].rotations = {{0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 0.0f}};
  EXPECT_EQ(refusal_of(rig(), clip), HkxGltfExportStatus::BadClip);
}

// Regression: a turn swung the root's offset between keys, and the straight translation keys cut across the arc.
TEST(HkxGltfExport, FollowsTheArcOfARootOffsetThatRootMotionTurns) {
  Clip clip = walk({0, 1});
  keep_frames(clip, 2);
  clip.animation.tracks[0].translations.assign(2, {100.0f, 0.0f, 0.0f});
  clip.animation.tracks[0].rotations.assign(2, {0.0f, 0.0f, 0.0f, 1.0f});
  add_turn(clip, k_full_turn / 4.0f);
  HkxGltfExport exported;
  const auto imported = round_trip(clip, exported);

  ASSERT_FALSE(imported.motion.samples.empty());
  const auto& middle = imported.motion.samples[imported.motion.samples.size() / 2];
  EXPECT_NEAR(middle[0], 0.0f, 0.05f);
  EXPECT_NEAR(middle[1], 0.0f, 0.05f);
  EXPECT_NEAR(middle[3], k_full_turn / 8.0f, 2e-3f);
}
