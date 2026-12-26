#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/animation_index.hpp"
#include "fo4/hkx/behavior_graph.hpp"
#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/hkx/skeleton.hpp"
#include "hkx_animation_fixture.hpp"
#include "hkx_clip_fixture.hpp"
#include "hkx_test_fixture.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace test_hkx_plain_suite {

namespace {

using fo4::hkx::HkxAnimation;
using fo4::hkx::HkxAnimationBinding;
using fo4::hkx::HkxAnimationKind;
using fo4::hkx::HkxBehaviorClip;
using fo4::hkx::HkxExtractedMotion;
using fo4::hkx::HkxMotionKind;
using fo4::hkx::HkxPackfile;
using fo4::hkx::HkxPlainClip;
using fo4::hkx::HkxQsTransform;
using fo4::hkx::HkxSkeleton;
using fo4::hkx::HkxStatus;
using fo4::hkx::k_plain_units_per_metre;
using fo4::test::hkx::clip_generator_packfile;

constexpr float kU = k_plain_units_per_metre;
constexpr float kHalfPi = 1.57079633f;
constexpr std::array<float, 4> kIdentity{0.0f, 0.0f, 0.0f, 1.0f};

HkxQsTransform make_transform(const std::array<float, 3>& translation, const std::array<float, 4>& rotation,
                              const std::array<float, 3>& scale = {1.0f, 1.0f, 1.0f}) {
  HkxQsTransform out{};
  out.translation = translation;
  out.rotation = rotation;
  out.scale = scale;
  return out;
}

HkxSkeleton two_bone_skeleton() {
  HkxSkeleton skeleton;
  skeleton.name = "Rig";
  skeleton.bone_names = {"Root", "Tip"};
  skeleton.parent_indices = {-1, 0};
  skeleton.reference_pose = {make_transform({0.0f, 0.0f, 0.0f}, kIdentity), make_transform({kU, 2.0f * kU, 3.0f * kU}, kIdentity)};
  return skeleton;
}

HkxAnimation tip_clip(float duration, const std::vector<std::array<float, 3>>& translations) {
  HkxAnimation clip;
  clip.kind = HkxAnimationKind::Interleaved;
  clip.duration = duration;
  clip.frame_count = translations.size();
  clip.tracks.resize(1);
  clip.tracks[0].translations = translations;
  clip.tracks[0].rotations.assign(translations.size(), kIdentity);
  clip.tracks[0].scales.assign(translations.size(), std::array<float, 3>{1.0f, 2.0f, 3.0f});
  return clip;
}

HkxAnimationBinding tip_binding() {
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {1};
  return binding;
}

HkxExtractedMotion default_motion(float duration, const std::vector<std::array<float, 4>>& samples) {
  HkxExtractedMotion motion;
  motion.kind = HkxMotionKind::Default;
  motion.duration = duration;
  motion.samples = samples;
  return motion;
}

HkxBehaviorClip clip(const std::string& animation, std::int8_t mode = 1, float speed = 1.0f) {
  HkxBehaviorClip out;
  out.generator = "gen";
  out.animation = animation;
  out.mode = mode;
  out.playback_speed = speed;
  return out;
}

}  // namespace

TEST(HkxPlain, EngineAxesSwapYAndZNegateTranslationYAndScaleToMetres) {
  const auto engine = fo4::hkx::to_engine_axes(make_transform({kU, 2.0f * kU, 3.0f * kU}, {0.1f, 0.2f, 0.3f, 0.9f}, {1.0f, 2.0f, 3.0f}));
  EXPECT_NEAR(engine.translation[0], 1.0f, 1e-5f);
  EXPECT_NEAR(engine.translation[1], 3.0f, 1e-5f);
  EXPECT_NEAR(engine.translation[2], -2.0f, 1e-5f);
  EXPECT_EQ(engine.rotation, (std::array<float, 4>{0.1f, 0.3f, -0.2f, 0.9f}));
  EXPECT_EQ(engine.scale, (std::array<float, 3>{1.0f, 3.0f, 2.0f}));
}

TEST(HkxPlain, RestPoseConvertsEveryBoneInSkeletonOrder) {
  const auto rest = fo4::hkx::plain_rest_pose(two_bone_skeleton());
  ASSERT_EQ(rest.size(), 2u);
  EXPECT_NEAR(rest[1].translation[1], 3.0f, 1e-5f);
  EXPECT_NEAR(rest[1].translation[2], -2.0f, 1e-5f);
  EXPECT_EQ(rest[0].rotation, kIdentity);
}

TEST(HkxPlain, NativeRateKeysEveryFrameAndConvertsAxes) {
  const HkxAnimation animation = tip_clip(2.0f, {{0.0f, 0.0f, 0.0f}, {kU, 0.0f, 0.0f}, {2.0f * kU, kU, 0.0f}});
  HkxPlainClip out;
  ASSERT_EQ(fo4::hkx::sample_plain_clip(two_bone_skeleton(), animation, tip_binding(), nullptr, 0.0f, true, out),
            HkxStatus::Ok);
  EXPECT_EQ(out.key_count, 3u);
  EXPECT_FLOAT_EQ(out.rate, 1.0f);
  EXPECT_FLOAT_EQ(out.length, 2.0f);
  EXPECT_TRUE(out.loop);
  ASSERT_EQ(out.tracks.size(), 1u);
  EXPECT_EQ(out.tracks[0].bone, 1);
  ASSERT_EQ(out.tracks[0].translations.size(), 3u);
  ASSERT_EQ(out.tracks[0].rotations.size(), 3u);
  ASSERT_EQ(out.tracks[0].scales.size(), 3u);
  EXPECT_NEAR(out.tracks[0].translations[2][0], 2.0f, 1e-5f);
  EXPECT_NEAR(out.tracks[0].translations[2][2], -1.0f, 1e-5f);
  EXPECT_EQ(out.tracks[0].scales[1], (std::array<float, 3>{1.0f, 3.0f, 2.0f}));
  EXPECT_EQ(out.root_motion.kind, HkxMotionKind::None);
  EXPECT_TRUE(out.root_motion.deltas.empty());
}

TEST(HkxPlain, ExplicitRateResamplesTheClipWithInterpolation) {
  const HkxAnimation animation = tip_clip(1.0f, {{0.0f, 0.0f, 0.0f}, {kU, 0.0f, 0.0f}});
  HkxPlainClip out;
  ASSERT_EQ(fo4::hkx::sample_plain_clip(two_bone_skeleton(), animation, tip_binding(), nullptr, 4.0f, false, out),
            HkxStatus::Ok);
  EXPECT_EQ(out.key_count, 5u);
  EXPECT_FLOAT_EQ(out.rate, 4.0f);
  EXPECT_FALSE(out.loop);
  ASSERT_EQ(out.tracks[0].translations.size(), 5u);
  EXPECT_NEAR(out.tracks[0].translations[2][0], 0.5f, 1e-5f);
  EXPECT_NEAR(out.tracks[0].translations[4][0], 1.0f, 1e-5f);
}

TEST(HkxPlain, ARateOutsideZeroToTheCapIsRejected) {
  const HkxAnimation animation = tip_clip(1.0f, {{0.0f, 0.0f, 0.0f}, {kU, 0.0f, 0.0f}});
  HkxPlainClip out;
  for (const float rate : {-1.0f, 241.0f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
    EXPECT_EQ(fo4::hkx::sample_plain_clip(two_bone_skeleton(), animation, tip_binding(), nullptr, rate, false, out),
              HkxStatus::BadSection)
        << rate;
  }
}

TEST(HkxPlain, ASingleFrameClipYieldsOneKeyAtTheFileFrameRate) {
  HkxAnimation animation = tip_clip(0.0f, {{0.0f, 0.0f, 0.0f}});
  animation.frame_duration = 0.5f;
  HkxPlainClip out;
  ASSERT_EQ(fo4::hkx::sample_plain_clip(two_bone_skeleton(), animation, tip_binding(), nullptr, 0.0f, false, out),
            HkxStatus::Ok);
  EXPECT_EQ(out.key_count, 1u);
  EXPECT_FLOAT_EQ(out.rate, 2.0f);
}

TEST(HkxPlain, ATrackCountThatDoesNotMatchTheBindingIsRejected) {
  const HkxAnimation animation = tip_clip(1.0f, {{0.0f, 0.0f, 0.0f}, {kU, 0.0f, 0.0f}});
  HkxAnimationBinding binding;
  HkxPlainClip out;
  EXPECT_EQ(fo4::hkx::sample_plain_clip(two_bone_skeleton(), animation, binding, nullptr, 0.0f, false, out),
            HkxStatus::BadSection);
  EXPECT_EQ(out.key_count, 0u);
  EXPECT_TRUE(out.tracks.empty());
}

TEST(HkxPlain, TracksBoundBeyondTheSkeletonAreDroppedAndTheRestKeepKeysAndEvents) {
  HkxAnimation animation = tip_clip(1.0f, {{0.0f, 0.0f, 0.0f}, {kU, 0.0f, 0.0f}});
  animation.tracks.push_back(animation.tracks[0]);
  animation.tracks.push_back(animation.tracks[0]);
  animation.tracks[1].translations[1] = {2.0f * kU, 0.0f, 0.0f};
  animation.annotation_tracks.resize(1);
  animation.annotation_tracks[0].annotations = {{0.5f, "hit"}};
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {94, 1, 2};
  HkxPlainClip out;
  ASSERT_EQ(fo4::hkx::sample_plain_clip(two_bone_skeleton(), animation, binding, nullptr, 0.0f, false, out),
            HkxStatus::Ok);
  ASSERT_EQ(out.tracks.size(), 1u);
  EXPECT_EQ(out.tracks[0].bone, 1);
  ASSERT_EQ(out.tracks[0].translations.size(), 2u);
  EXPECT_NEAR(out.tracks[0].translations[1][0], 2.0f, 1e-5f);
  ASSERT_EQ(out.events.size(), 1u);
  EXPECT_EQ(out.events[0].name, "hit");
}

TEST(HkxPlain, ANegativeBoneIndexAndATwiceBoundBoneAreStillRejected) {
  HkxAnimation animation = tip_clip(1.0f, {{0.0f, 0.0f, 0.0f}, {kU, 0.0f, 0.0f}});
  animation.tracks.push_back(animation.tracks[0]);
  HkxPlainClip out;
  for (const std::vector<std::int16_t>& map : {std::vector<std::int16_t>{1, -1}, std::vector<std::int16_t>{1, 1}}) {
    HkxAnimationBinding binding;
    binding.transform_track_to_bone_indices = map;
    EXPECT_EQ(fo4::hkx::sample_plain_clip(two_bone_skeleton(), animation, binding, nullptr, 0.0f, false, out),
              HkxStatus::BadSection);
  }
}

TEST(HkxPlain, ADuplicateBoneIndexBeyondTheSkeletonIsRejectedBeforeItsTracksAreDropped) {
  HkxAnimation animation = tip_clip(1.0f, {{0.0f, 0.0f, 0.0f}, {kU, 0.0f, 0.0f}});
  animation.tracks.push_back(animation.tracks[0]);
  animation.tracks.push_back(animation.tracks[0]);
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {94, 94, 1};
  HkxPlainClip out;
  EXPECT_EQ(fo4::hkx::sample_plain_clip(two_bone_skeleton(), animation, binding, nullptr, 0.0f, false, out),
            HkxStatus::BadSection);
  EXPECT_TRUE(out.tracks.empty());
}

TEST(HkxPlain, AClipWhoseEveryTrackIsBoundBeyondTheSkeletonIsRejected) {
  HkxAnimation animation = tip_clip(1.0f, {{0.0f, 0.0f, 0.0f}, {kU, 0.0f, 0.0f}});
  animation.tracks.push_back(animation.tracks[0]);
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {94, 95};
  HkxPlainClip out;
  EXPECT_EQ(fo4::hkx::sample_plain_clip(two_bone_skeleton(), animation, binding, nullptr, 0.0f, false, out),
            HkxStatus::BadSection);
  EXPECT_TRUE(out.tracks.empty());
}

TEST(HkxPlain, EventsComeBackOrderedByTimeAcrossAnnotationTracks) {
  HkxAnimation animation = tip_clip(1.0f, {{0.0f, 0.0f, 0.0f}, {kU, 0.0f, 0.0f}});
  fo4::hkx::HkxAnnotationTrack first;
  first.annotations = {{0.75f, "end"}, {0.25f, "start"}};
  fo4::hkx::HkxAnnotationTrack second;
  second.annotations = {{0.25f, "also"}};
  animation.annotation_tracks = {first, second};
  HkxPlainClip out;
  ASSERT_EQ(fo4::hkx::sample_plain_clip(two_bone_skeleton(), animation, tip_binding(), nullptr, 0.0f, false, out),
            HkxStatus::Ok);
  ASSERT_EQ(out.events.size(), 3u);
  EXPECT_EQ(out.events[0].name, "start");
  EXPECT_EQ(out.events[1].name, "also");
  EXPECT_EQ(out.events[2].name, "end");
  EXPECT_FLOAT_EQ(out.events[2].time, 0.75f);
}

TEST(HkxPlain, RootMotionDeltasAreLocalToThePreviousHeading) {
  const HkxAnimation animation = tip_clip(2.0f, {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}});
  const HkxExtractedMotion motion =
      default_motion(2.0f, {{0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, kU, 0.0f, kHalfPi}, {-kU, kU, 0.0f, kHalfPi}});
  HkxPlainClip out;
  ASSERT_EQ(fo4::hkx::sample_plain_clip(two_bone_skeleton(), animation, tip_binding(), &motion, 0.0f, true, out),
            HkxStatus::Ok);
  ASSERT_EQ(out.root_motion.kind, HkxMotionKind::Default);
  ASSERT_EQ(out.root_motion.deltas.size(), 3u);
  EXPECT_EQ(out.root_motion.deltas[0], (std::array<float, 4>{0.0f, 0.0f, 0.0f, 0.0f}));
  EXPECT_NEAR(out.root_motion.deltas[1][0], 0.0f, 1e-5f);
  EXPECT_NEAR(out.root_motion.deltas[1][1], 0.0f, 1e-5f);
  EXPECT_NEAR(out.root_motion.deltas[1][2], -1.0f, 1e-5f);
  EXPECT_NEAR(out.root_motion.deltas[1][3], kHalfPi, 1e-5f);
  EXPECT_NEAR(out.root_motion.deltas[2][0], 0.0f, 1e-5f);
  EXPECT_NEAR(out.root_motion.deltas[2][2], -1.0f, 1e-5f);
  EXPECT_NEAR(out.root_motion.deltas[2][3], 0.0f, 1e-5f);
  EXPECT_NEAR(out.root_motion.net_translation[0], -1.0f, 1e-5f);
  EXPECT_NEAR(out.root_motion.net_translation[1], 0.0f, 1e-5f);
  EXPECT_NEAR(out.root_motion.net_translation[2], -1.0f, 1e-5f);
  EXPECT_NEAR(out.root_motion.net_yaw, kHalfPi, 1e-5f);
  EXPECT_NEAR(out.root_motion.mean_planar_speed, 1.0f, 1e-5f);
  EXPECT_NEAR(out.root_motion.mean_turn_rate, kHalfPi / 2.0f, 1e-5f);
}

TEST(HkxPlain, RootMotionVerticalTravelMapsToEngineY) {
  const HkxAnimation animation = tip_clip(1.0f, {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}});
  const HkxExtractedMotion motion = default_motion(1.0f, {{0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 2.0f * kU, 0.0f}});
  HkxPlainClip out;
  ASSERT_EQ(fo4::hkx::sample_plain_clip(two_bone_skeleton(), animation, tip_binding(), &motion, 0.0f, false, out),
            HkxStatus::Ok);
  ASSERT_EQ(out.root_motion.deltas.size(), 2u);
  EXPECT_NEAR(out.root_motion.deltas[1][1], 2.0f, 1e-5f);
  EXPECT_NEAR(out.root_motion.mean_planar_speed, 0.0f, 1e-5f);
}

TEST(HkxPlain, RootMotionWithAnUpAxisThatIsNotZIsUnsupportedAndCarriesNoDeltas) {
  const HkxAnimation animation = tip_clip(1.0f, {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}});
  HkxExtractedMotion motion = default_motion(1.0f, {{0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, kU, 0.0f, 0.0f}});
  motion.up = {0.0f, 1.0f, 0.0f};
  HkxPlainClip out;
  ASSERT_EQ(fo4::hkx::sample_plain_clip(two_bone_skeleton(), animation, tip_binding(), &motion, 0.0f, false, out),
            HkxStatus::Ok);
  EXPECT_EQ(out.root_motion.kind, HkxMotionKind::Unsupported);
  EXPECT_TRUE(out.root_motion.deltas.empty());
}

TEST(HkxPlain, NonFiniteRootMotionIsUnsupported) {
  const HkxAnimation animation = tip_clip(1.0f, {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}});
  const HkxExtractedMotion motion =
      default_motion(1.0f, {{0.0f, 0.0f, 0.0f, 0.0f}, {std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f, 0.0f}});
  HkxPlainClip out;
  ASSERT_EQ(fo4::hkx::sample_plain_clip(two_bone_skeleton(), animation, tip_binding(), &motion, 0.0f, false, out),
            HkxStatus::Ok);
  EXPECT_EQ(out.root_motion.kind, HkxMotionKind::Unsupported);
  EXPECT_TRUE(out.root_motion.deltas.empty());
}

TEST(HkxPlain, NonFiniteRootMotionOnASingleKeyClipIsNeverReportedAsDefault) {
  constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
  constexpr float kInf = std::numeric_limits<float>::infinity();
  const std::vector<std::vector<std::array<float, 4>>> bad = {
      {{0.0f, 0.0f, 0.0f, 0.0f}, {kNaN, 0.0f, 0.0f, 0.0f}},
      {{0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, kInf}},
      {{kNaN, 0.0f, 0.0f, 0.0f}},
  };
  HkxAnimation animation = tip_clip(0.0f, {{0.0f, 0.0f, 0.0f}});
  animation.frame_duration = 0.5f;
  for (const auto& samples : bad) {
    const HkxExtractedMotion motion = default_motion(1.0f, samples);
    HkxPlainClip out;
    ASSERT_EQ(fo4::hkx::sample_plain_clip(two_bone_skeleton(), animation, tip_binding(), &motion, 0.0f, false, out),
              HkxStatus::Ok);
    ASSERT_EQ(out.key_count, 1u);
    EXPECT_EQ(out.root_motion.kind, HkxMotionKind::Unsupported);
    EXPECT_TRUE(out.root_motion.deltas.empty());
  }
}

TEST(HkxPlain, AMotionOfKindNoneReportsNoRootMotion) {
  const HkxAnimation animation = tip_clip(1.0f, {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}});
  HkxExtractedMotion motion;
  HkxPlainClip out;
  ASSERT_EQ(fo4::hkx::sample_plain_clip(two_bone_skeleton(), animation, tip_binding(), &motion, 0.0f, false, out),
            HkxStatus::Ok);
  EXPECT_EQ(out.root_motion.kind, HkxMotionKind::None);
}

TEST(HkxPlainRoles, NamesComeFromTheAnimationFileNameOnly) {
  EXPECT_EQ(fo4::hkx::clip_role_of("Animations\\1HM\\WalkForward.hkt"), "walk");
  EXPECT_EQ(fo4::hkx::clip_role_of("animations/1hm/RunForward.hkx"), "run");
  EXPECT_EQ(fo4::hkx::clip_role_of("Animations\\Idle.hkt"), "idle");
  EXPECT_EQ(fo4::hkx::clip_role_of("Animations\\SneakIdle.hkt"), "sneak_idle");
  EXPECT_EQ(fo4::hkx::clip_role_of("Animations\\SprintForward.hkt"), "sprint");
  EXPECT_EQ(fo4::hkx::clip_role_of("Animations\\TurnLeft90.hkt"), "turn_left_90");
  EXPECT_EQ(fo4::hkx::clip_role_of("Animations\\TurnRight180.hkt"), "turn_right_180");
  EXPECT_EQ(fo4::hkx::clip_role_of("Animations\\TurnInPlaceLeft90.hkt"), "turn_left_90");
  EXPECT_EQ(fo4::hkx::clip_role_of("Animations\\RelaxedTurnInPlaceRight180_NonLooping.hkt"), "turn_right_180");
  EXPECT_EQ(fo4::hkx::clip_role_of("Animations\\Dance.hkt"), "");
  EXPECT_EQ(fo4::hkx::clip_role_of(""), "");
}

TEST(HkxPlainRoles, ResolveBuildsLowercaseArchiveEntriesAndLoopFlags) {
  const std::vector<HkxBehaviorClip> clips = {
      clip("Animations\\1HM\\WalkForward.hkt", 1, 1.0f),
      clip("Animations\\1HM\\RunForward.hkt", 0, 1.5f),
      clip("Animations\\1HM\\Unrelated.hkt"),
  };
  const auto roles = fo4::hkx::resolve_clip_roles(clips, "Meshes\\Actors\\Character\\", "");
  ASSERT_EQ(roles.size(), 2u);
  EXPECT_EQ(roles[0].role, "walk");
  EXPECT_EQ(roles[0].entry, "meshes/actors/character/animations/1hm/walkforward.hkx");
  EXPECT_TRUE(roles[0].loop);
  EXPECT_EQ(roles[1].role, "run");
  EXPECT_FALSE(roles[1].loop);
  EXPECT_FLOAT_EQ(roles[1].playback_speed, 1.5f);
}

TEST(HkxPlainRoles, ADirectoryFilterKeepsOnlyClipsBelowItAndTheFirstMatchWins) {
  const std::vector<HkxBehaviorClip> clips = {
      clip("Animations\\2HM\\WalkForward.hkt"),
      clip("Animations\\1HM\\WalkForward.hkt"),
      clip("Animations\\1HM\\WalkForward_NonLooping.hkt", 0),
      clip("Animations\\2HM\\Idle.hkt"),
  };
  const auto filtered = fo4::hkx::resolve_clip_roles(clips, "", "animations/1hm");
  ASSERT_EQ(filtered.size(), 1u);
  EXPECT_EQ(filtered[0].entry, "animations/1hm/walkforward.hkx");
  EXPECT_TRUE(filtered[0].loop);

  const auto unfiltered = fo4::hkx::resolve_clip_roles(clips, "", "");
  ASSERT_EQ(unfiltered.size(), 2u);
  EXPECT_EQ(unfiltered[0].role, "idle");
  EXPECT_EQ(unfiltered[1].entry, "animations/2hm/walkforward.hkx");
}

TEST(HkxPlainRoles, UnsafeOrForeignPathsNeverBecomeEntries) {
  const std::vector<HkxBehaviorClip> clips = {
      clip("..\\..\\Evil\\WalkForward.hkt"),
      clip("C:\\Evil\\RunForward.hkt"),
      clip("Animations\\Idle.nif"),
  };
  EXPECT_TRUE(fo4::hkx::resolve_clip_roles(clips, "meshes", "").empty());
  const std::vector<HkxBehaviorClip> safe = {clip("Animations\\WalkForward.hkt")};
  EXPECT_TRUE(fo4::hkx::resolve_clip_roles(safe, "..\\meshes", "").empty());
  EXPECT_TRUE(fo4::hkx::resolve_clip_roles(safe, "c:/meshes", "").empty());
  EXPECT_EQ(fo4::hkx::resolve_clip_roles(safe, "", "").size(), 1u);
}

TEST(HkxPlainRoles, ClipGeneratorsAreReadWithTheirNameModeAndSpeed) {
  const auto bytes = clip_generator_packfile({{"WalkGen", "Animations\\1HM\\WalkForward.hkt"}, {"RunGen", "Animations\\1HM\\RunForward.hkt"}},
                                             {1, 0}, 1.25f);
  HkxPackfile packfile;
  ASSERT_EQ(fo4::hkx::read_packfile(bytes, packfile), HkxStatus::Ok);
  std::vector<HkxBehaviorClip> clips;
  ASSERT_EQ(fo4::hkx::read_behavior_clips(packfile, clips), HkxStatus::Ok);
  ASSERT_EQ(clips.size(), 2u);
  EXPECT_EQ(clips[0].generator, "WalkGen");
  EXPECT_EQ(clips[0].animation, "Animations\\1HM\\WalkForward.hkt");
  EXPECT_EQ(clips[0].mode, 1);
  EXPECT_FLOAT_EQ(clips[0].playback_speed, 1.25f);
  EXPECT_EQ(clips[1].animation, "Animations\\1HM\\RunForward.hkt");
  EXPECT_EQ(clips[1].mode, 0);
  const auto roles = fo4::hkx::resolve_clip_roles(clips, "meshes", "");
  ASSERT_EQ(roles.size(), 2u);
  EXPECT_EQ(roles[0].entry, "meshes/animations/1hm/walkforward.hkx");
  EXPECT_TRUE(roles[0].loop);
  EXPECT_FALSE(roles[1].loop);
}

TEST(HkxPlainRoles, APackfileWithoutClipGeneratorsReportsMissingObject) {
  const auto bytes = clip_generator_packfile({}, {}, 1.0f);
  HkxPackfile packfile;
  ASSERT_EQ(fo4::hkx::read_packfile(bytes, packfile), HkxStatus::Ok);
  std::vector<HkxBehaviorClip> clips{clip("stale")};
  EXPECT_EQ(fo4::hkx::read_behavior_clips(packfile, clips), HkxStatus::MissingObject);
  EXPECT_TRUE(clips.empty());
}

}  // namespace test_hkx_plain_suite

namespace test_hkx_pose_suite {

namespace {

using fo4::hkx::HkxAnimation;
using fo4::hkx::HkxAnimationBinding;
using fo4::hkx::HkxAnimationKind;
using fo4::hkx::HkxAppend;
using fo4::hkx::HkxInterleavedAnimation;
using fo4::hkx::HkxPackfile;
using fo4::hkx::HkxQsTransform;
using fo4::hkx::HkxSkeleton;
using fo4::hkx::HkxStatus;
using fo4::hkx::layer_pose;
using fo4::hkx::model_space_pose;
using fo4::hkx::sample_pose;
using fo4::test::hkx::build_packfile;
using fo4::test::hkx::TestSection;

constexpr float kPi = 3.14159265f;
constexpr std::array<float, 4> kIdentity{0.0f, 0.0f, 0.0f, 1.0f};

std::array<float, 4> turn_about_z(float radians) {
  return {0.0f, 0.0f, std::sin(0.5f * radians), std::cos(0.5f * radians)};
}

HkxQsTransform make_transform(const std::array<float, 3>& translation, const std::array<float, 4>& rotation,
                            const std::array<float, 3>& scale = {1.0f, 1.0f, 1.0f}) {
  HkxQsTransform out{};
  out.translation = translation;
  out.rotation = rotation;
  out.scale = scale;
  return out;
}

HkxSkeleton chain_skeleton() {
  HkxSkeleton skeleton;
  skeleton.name = "Chain";
  skeleton.bone_names = {"Root", "Mid", "Tip"};
  skeleton.parent_indices = {-1, 0, 1};
  skeleton.reference_pose = {make_transform({0.0f, 0.0f, 0.0f}, kIdentity),
                             make_transform({0.0f, 0.0f, 0.0f}, kIdentity),
                             make_transform({0.0f, 0.0f, 0.0f}, kIdentity)};
  return skeleton;
}

std::vector<std::byte> empty_source() {
  const std::vector<std::byte> names;
  return build_packfile({
      TestSection{"__classnames__", names, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", {}, {}, {}, {}},
  });
}

HkxAnimation single_track_clip(float duration, const std::vector<std::array<float, 3>>& translations) {
  HkxAnimation clip;
  clip.kind = HkxAnimationKind::Interleaved;
  clip.duration = duration;
  clip.frame_count = translations.size();
  clip.tracks.resize(1);
  clip.tracks[0].translations = translations;
  clip.tracks[0].rotations.assign(translations.size(), kIdentity);
  clip.tracks[0].scales.assign(translations.size(), std::array<float, 3>{1.0f, 1.0f, 1.0f});
  return clip;
}

template <std::size_t N>
void expect_vector_near(const std::array<float, N>& actual, const std::array<float, N>& expected, float tolerance) {
  for (std::size_t c = 0; c < N; ++c) {
    EXPECT_NEAR(actual[c], expected[c], tolerance) << "component " << c;
  }
}

}  // namespace

TEST(HkxPose, SamplesAnInterleavedClipAtFramesAndBetweenThem) {
  HkxInterleavedAnimation animation;
  animation.duration = 2.0f;
  animation.frame_count = 3;
  animation.track_count = 2;
  for (std::size_t frame = 0; frame < 3; ++frame) {
    for (std::size_t track = 0; track < 2; ++track) {
      animation.translations.push_back({static_cast<float>(frame), static_cast<float>(track), 2.0f});
      animation.rotations.push_back(frame == 1 && track == 0 ? turn_about_z(kPi / 2.0f) : turn_about_z(0.0f));
      animation.scales.push_back({1.0f, 1.0f, 1.0f});
    }
  }
  const auto source = empty_source();
  HkxAppend appended;
  ASSERT_EQ(fo4::hkx::append_interleaved_animation(source, animation, appended), HkxStatus::Ok);
  HkxPackfile written;
  ASSERT_EQ(fo4::hkx::read_packfile(appended.bytes, written), HkxStatus::Ok);
  HkxAnimation clip;
  ASSERT_EQ(fo4::hkx::read_animation(written, clip), HkxStatus::Ok);
  ASSERT_EQ(clip.kind, HkxAnimationKind::Interleaved);

  HkxSkeleton skeleton = chain_skeleton();
  skeleton.reference_pose[1] = make_transform({9.0f, 9.0f, 9.0f}, kIdentity);
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {2, 0};

  std::vector<HkxQsTransform> pose;
  ASSERT_EQ(sample_pose(skeleton, clip, binding, 1.0f, pose), HkxStatus::Ok);
  ASSERT_EQ(pose.size(), 3u);
  expect_vector_near(pose[2].translation, {1.0f, 0.0f, 2.0f}, 1e-5f);
  expect_vector_near(pose[2].rotation, turn_about_z(kPi / 2.0f), 1e-5f);
  expect_vector_near(pose[0].translation, {1.0f, 1.0f, 2.0f}, 1e-5f);
  expect_vector_near(pose[1].translation, {9.0f, 9.0f, 9.0f}, 1e-5f);

  ASSERT_EQ(sample_pose(skeleton, clip, binding, 0.5f, pose), HkxStatus::Ok);
  expect_vector_near(pose[2].translation, {0.5f, 0.0f, 2.0f}, 1e-5f);
  expect_vector_near(pose[2].rotation, turn_about_z(kPi / 4.0f), 1e-5f);

  ASSERT_EQ(sample_pose(skeleton, clip, binding, 1.5f, pose), HkxStatus::Ok);
  expect_vector_near(pose[2].translation, {1.5f, 0.0f, 2.0f}, 1e-5f);
  expect_vector_near(pose[2].rotation, turn_about_z(kPi / 4.0f), 1e-5f);

  ASSERT_EQ(sample_pose(skeleton, clip, binding, 5.0f, pose), HkxStatus::Ok);
  expect_vector_near(pose[2].translation, {2.0f, 0.0f, 2.0f}, 1e-5f);
  ASSERT_EQ(sample_pose(skeleton, clip, binding, -1.0f, pose), HkxStatus::Ok);
  expect_vector_near(pose[2].translation, {0.0f, 0.0f, 2.0f}, 1e-5f);
}

TEST(HkxPose, SplineClipSamplesMatchItsDecodedKeysAndLerpBetweenThem) {
  HkxInterleavedAnimation animation;
  animation.duration = 2.0f;
  animation.frame_count = 5;
  animation.track_count = 2;
  for (std::size_t frame = 0; frame < 5; ++frame) {
    for (std::size_t track = 0; track < 2; ++track) {
      const auto f = static_cast<float>(frame);
      animation.translations.push_back({f, 0.5f * static_cast<float>(track), 2.0f});
      animation.rotations.push_back(turn_about_z(0.1f * f));
      animation.scales.push_back({1.0f + 0.1f * f, 1.0f, 1.0f});
    }
  }
  const auto source = empty_source();
  fo4::hkx::HkxSplineOptions options;
  HkxAppend appended;
  ASSERT_EQ(fo4::hkx::append_spline_animation(source, animation, options, appended), HkxStatus::Ok);
  HkxPackfile written;
  ASSERT_EQ(fo4::hkx::read_packfile(appended.bytes, written), HkxStatus::Ok);
  HkxAnimation clip;
  ASSERT_EQ(fo4::hkx::read_animation(written, clip), HkxStatus::Ok);
  ASSERT_EQ(clip.kind, HkxAnimationKind::Spline);
  ASSERT_EQ(clip.frame_count, 5u);

  HkxSkeleton skeleton = chain_skeleton();
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {1, 2};

  for (std::size_t frame = 0; frame < 5; ++frame) {
    std::vector<HkxQsTransform> pose;
    ASSERT_EQ(sample_pose(skeleton, clip, binding, 0.5f * static_cast<float>(frame), pose), HkxStatus::Ok);
    expect_vector_near(pose[1].translation, clip.tracks[0].translations[frame], 1e-5f);
    expect_vector_near(pose[1].rotation, clip.tracks[0].rotations[frame], 1e-5f);
    expect_vector_near(pose[2].scale, clip.tracks[1].scales[frame], 1e-5f);
  }

  std::vector<HkxQsTransform> mid;
  ASSERT_EQ(sample_pose(skeleton, clip, binding, 0.75f, mid), HkxStatus::Ok);
  const auto& first = clip.tracks[0].translations[1];
  const auto& second = clip.tracks[0].translations[2];
  expect_vector_near(mid[1].translation,
                     {(first[0] + second[0]) / 2.0f, (first[1] + second[1]) / 2.0f, (first[2] + second[2]) / 2.0f},
                     1e-5f);
  const auto& rotation = mid[1].rotation;
  EXPECT_NEAR(rotation[0] * rotation[0] + rotation[1] * rotation[1] + rotation[2] * rotation[2] +
                  rotation[3] * rotation[3],
              1.0f, 1e-5f);
}

TEST(HkxPose, ModelSpaceComposesEachBoneOntoItsParentInTheChain) {
  const HkxSkeleton skeleton = chain_skeleton();
  const auto quarter = turn_about_z(kPi / 2.0f);
  const std::vector<HkxQsTransform> local{
      make_transform({1.0f, 0.0f, 0.0f}, quarter),
      make_transform({1.0f, 0.0f, 0.0f}, kIdentity),
      make_transform({1.0f, 0.0f, 0.0f}, quarter),
  };
  std::vector<HkxQsTransform> model;
  ASSERT_EQ(model_space_pose(skeleton, local, model), HkxStatus::Ok);
  ASSERT_EQ(model.size(), 3u);
  expect_vector_near(model[0].translation, {1.0f, 0.0f, 0.0f}, 1e-5f);
  expect_vector_near(model[0].rotation, quarter, 1e-5f);
  expect_vector_near(model[1].translation, {1.0f, 1.0f, 0.0f}, 1e-5f);
  expect_vector_near(model[1].rotation, quarter, 1e-5f);
  expect_vector_near(model[2].translation, {1.0f, 2.0f, 0.0f}, 1e-5f);
  expect_vector_near(model[2].rotation, turn_about_z(kPi), 1e-5f);
}

TEST(HkxPose, ModelSpaceAppliesParentScaleToChildTranslation) {
  HkxSkeleton skeleton;
  skeleton.bone_names = {"Root", "Child"};
  skeleton.parent_indices = {-1, 0};
  skeleton.reference_pose = {make_transform({0.0f, 0.0f, 0.0f}, kIdentity), make_transform({0.0f, 0.0f, 0.0f}, kIdentity)};
  const std::vector<HkxQsTransform> local{
      make_transform({0.0f, 0.0f, 0.0f}, kIdentity, {2.0f, 2.0f, 2.0f}),
      make_transform({1.0f, 0.0f, 0.0f}, kIdentity),
  };
  std::vector<HkxQsTransform> model;
  ASSERT_EQ(model_space_pose(skeleton, local, model), HkxStatus::Ok);
  ASSERT_EQ(model.size(), 2u);
  expect_vector_near(model[1].translation, {2.0f, 0.0f, 0.0f}, 1e-5f);
}

TEST(HkxPose, AnAdditiveTranslationIsNotScaledByTheBaseBone) {
  const HkxSkeleton skeleton = chain_skeleton();
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {0};
  binding.blend_hint = 2;
  std::vector<HkxQsTransform> pose = skeleton.reference_pose;
  pose[0] = make_transform({1.0f, 0.0f, 0.0f}, kIdentity, {2.0f, 2.0f, 2.0f});
  ASSERT_EQ(layer_pose(skeleton, single_track_clip(1.0f, {{3.0f, 0.0f, 0.0f}}), binding, 0.0f, pose), HkxStatus::Ok);
  expect_vector_near(pose[0].translation, {4.0f, 0.0f, 0.0f}, 1e-5f);
  expect_vector_near(pose[0].scale, {2.0f, 2.0f, 2.0f}, 1e-5f);
}

TEST(HkxPose, RefusesAParentThatIsNotAnEarlierBone) {
  HkxSkeleton skeleton = chain_skeleton();
  skeleton.parent_indices = {-1, 2, 1};
  const std::vector<HkxQsTransform> local(3, make_transform({0.0f, 0.0f, 0.0f}, kIdentity));
  std::vector<HkxQsTransform> model;
  EXPECT_EQ(model_space_pose(skeleton, local, model), HkxStatus::BadSection);
  EXPECT_TRUE(model.empty());
}

TEST(HkxPose, RefusesABindingThatMapsATrackOutsideTheSkeleton) {
  const HkxSkeleton skeleton = chain_skeleton();
  HkxAnimation clip;
  clip.kind = HkxAnimationKind::Interleaved;
  clip.duration = 1.0f;
  clip.frame_count = 1;
  clip.tracks.resize(1);
  clip.tracks[0].translations = {{0.0f, 0.0f, 0.0f}};
  clip.tracks[0].rotations = {kIdentity};
  clip.tracks[0].scales = {{1.0f, 1.0f, 1.0f}};
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {7};
  std::vector<HkxQsTransform> pose;
  EXPECT_EQ(sample_pose(skeleton, clip, binding, 0.0f, pose), HkxStatus::BadSection);
  EXPECT_TRUE(pose.empty());
}

TEST(HkxPose, RefusesABindingThatMapsTwoTracksToOneBone) {
  const HkxSkeleton skeleton = chain_skeleton();
  HkxAnimation clip;
  clip.kind = HkxAnimationKind::Interleaved;
  clip.duration = 1.0f;
  clip.frame_count = 1;
  clip.tracks.resize(2);
  for (fo4::hkx::HkxAnimationTrack& track : clip.tracks) {
    track.translations = {{1.0f, 0.0f, 0.0f}};
    track.rotations = {kIdentity};
    track.scales = {{1.0f, 1.0f, 1.0f}};
  }
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {1, 1};
  std::vector<HkxQsTransform> pose;
  EXPECT_EQ(sample_pose(skeleton, clip, binding, 0.0f, pose), HkxStatus::BadSection);
  EXPECT_TRUE(pose.empty());
}

TEST(HkxPose, ReturnsUnsupportedLayoutForAViewClip) {
  const HkxSkeleton skeleton = chain_skeleton();
  HkxAnimation clip;
  clip.kind = HkxAnimationKind::View;
  clip.duration = 1.0f;
  clip.frame_count = 1;
  const HkxAnimationBinding binding;
  std::vector<HkxQsTransform> pose;
  EXPECT_EQ(sample_pose(skeleton, clip, binding, 0.0f, pose), HkxStatus::UnsupportedLayout);
  EXPECT_TRUE(pose.empty());
}

TEST(HkxPose, RefusesANonFiniteSampleTime) {
  const HkxSkeleton skeleton = chain_skeleton();
  const HkxAnimation clip = single_track_clip(1.0f, {{0.0f, 0.0f, 0.0f}});
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {2};
  for (float time : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
    std::vector<HkxQsTransform> pose;
    EXPECT_EQ(sample_pose(skeleton, clip, binding, time, pose), HkxStatus::BadSection);
    EXPECT_TRUE(pose.empty());
  }
}

TEST(HkxPose, RefusesANonFiniteClipDuration) {
  const HkxSkeleton skeleton = chain_skeleton();
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {2};
  for (float duration : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
    const HkxAnimation clip = single_track_clip(duration, {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}});
    std::vector<HkxQsTransform> pose;
    EXPECT_EQ(sample_pose(skeleton, clip, binding, 0.5f, pose), HkxStatus::BadSection) << duration;
    EXPECT_TRUE(pose.empty());
  }
}

TEST(HkxPose, RefusesANonFiniteSampledTranslation) {
  const HkxSkeleton skeleton = chain_skeleton();
  const HkxAnimation clip =
      single_track_clip(1.0f, {{0.0f, 0.0f, 0.0f}, {std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f}});
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {2};
  std::vector<HkxQsTransform> pose;
  EXPECT_EQ(sample_pose(skeleton, clip, binding, 0.5f, pose), HkxStatus::BadSection);
  EXPECT_TRUE(pose.empty());
}

TEST(HkxPose, RefusesANonFiniteReferencePoseOfABoneNoTrackMaps) {
  HkxSkeleton skeleton = chain_skeleton();
  skeleton.reference_pose[1].translation[0] = std::numeric_limits<float>::quiet_NaN();
  const HkxAnimation clip = single_track_clip(1.0f, {{1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}});
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {2};
  std::vector<HkxQsTransform> pose;
  EXPECT_EQ(sample_pose(skeleton, clip, binding, 0.5f, pose), HkxStatus::BadSection);
  EXPECT_TRUE(pose.empty());
}

TEST(HkxPose, InterpolatesOppositeEndpointsNearTheFloatLimitWithoutOverflow) {
  const HkxSkeleton skeleton = chain_skeleton();
  const float limit = std::numeric_limits<float>::max();
  const HkxAnimation clip = single_track_clip(1.0f, {{-limit, 0.0f, 0.0f}, {limit, 0.0f, 0.0f}});
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {2};
  std::vector<HkxQsTransform> pose;
  ASSERT_EQ(sample_pose(skeleton, clip, binding, 0.5f, pose), HkxStatus::Ok);
  expect_vector_near(pose[2].translation, {0.0f, 0.0f, 0.0f}, 1e-5f);
}

TEST(HkxPose, SamplesASingleFrameClipAtItsOnlyPoseForAnyTime) {
  const HkxSkeleton skeleton = chain_skeleton();
  const HkxAnimation clip = single_track_clip(1.0f, {{4.0f, 5.0f, 6.0f}});
  ASSERT_EQ(clip.frame_count, 1u);
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {2};
  for (float time : {0.0f, 0.75f}) {
    std::vector<HkxQsTransform> pose;
    ASSERT_EQ(sample_pose(skeleton, clip, binding, time, pose), HkxStatus::Ok);
    ASSERT_EQ(pose.size(), 3u);
    expect_vector_near(pose[2].translation, {4.0f, 5.0f, 6.0f}, 1e-5f);
    expect_vector_near(pose[0].translation, {0.0f, 0.0f, 0.0f}, 1e-5f);
  }
}

TEST(HkxPose, HoldsTheFirstSampleWhenTheClipHasZeroDuration) {
  const HkxSkeleton skeleton = chain_skeleton();
  const HkxAnimation clip = single_track_clip(0.0f, {{1.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 0.0f}});
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {2};
  std::vector<HkxQsTransform> pose;
  ASSERT_EQ(sample_pose(skeleton, clip, binding, 0.5f, pose), HkxStatus::Ok);
  ASSERT_EQ(pose.size(), 3u);
  expect_vector_near(pose[2].translation, {1.0f, 0.0f, 0.0f}, 1e-5f);
}

TEST(HkxPose, ReturnsTheReferencePoseForAClipWithNoTracks) {
  HkxSkeleton skeleton = chain_skeleton();
  skeleton.reference_pose[1] = make_transform({9.0f, 9.0f, 9.0f}, kIdentity);
  HkxAnimation clip;
  clip.kind = HkxAnimationKind::Interleaved;
  clip.duration = 2.0f;
  clip.frame_count = 3;
  const HkxAnimationBinding binding;
  std::vector<HkxQsTransform> pose;
  ASSERT_EQ(sample_pose(skeleton, clip, binding, 1.0f, pose), HkxStatus::Ok);
  ASSERT_EQ(pose.size(), 3u);
  expect_vector_near(pose[1].translation, {9.0f, 9.0f, 9.0f}, 1e-5f);
  expect_vector_near(pose[2].translation, {0.0f, 0.0f, 0.0f}, 1e-5f);
}

TEST(HkxPose, ModelSpaceRefusesALocalSpanThatIsNotOneTransformPerBone) {
  const HkxSkeleton skeleton = chain_skeleton();
  std::vector<HkxQsTransform> model;
  for (std::size_t count : {std::size_t{2}, std::size_t{4}}) {
    const std::vector<HkxQsTransform> local(count, make_transform({0.0f, 0.0f, 0.0f}, kIdentity));
    EXPECT_EQ(model_space_pose(skeleton, local, model), HkxStatus::BadSection) << count << " transforms for 3 bones";
    EXPECT_TRUE(model.empty());
  }
}

namespace {

fo4::hkx::HkxAnimation one_bone_clip(const std::vector<std::array<float, 3>>& positions) {
  fo4::hkx::HkxAnimation animation;
  animation.duration = static_cast<float>(positions.size() - 1);
  animation.frame_duration = 1.0f;
  animation.frame_count = positions.size();
  fo4::hkx::HkxAnimationTrack track;
  track.translations = positions;
  for (std::size_t frame = 0; frame < positions.size(); ++frame) {
    track.rotations.push_back({0.0f, 0.0f, 0.0f, 1.0f});
    track.scales.push_back({1.0f, 1.0f, 1.0f});
  }
  animation.tracks.push_back(std::move(track));
  return animation;
}

fo4::hkx::HkxAnimationBinding root_binding() {
  fo4::hkx::HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {0};
  return binding;
}

}  // namespace

TEST(RootMotion, ReportsTheDistanceAndVelocityOfAStraightWalk) {
  const auto animation = one_bone_clip({{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 0.0f}});
  fo4::hkx::HkxRootMotion motion;
  ASSERT_EQ(fo4::hkx::read_root_motion(animation, root_binding(), 0, 64, motion), fo4::hkx::HkxStatus::Ok);
  EXPECT_TRUE(motion.has_track);
  EXPECT_EQ(motion.frame_count, 4U);
  EXPECT_FLOAT_EQ(motion.total[0], 3.0f);
  EXPECT_FLOAT_EQ(motion.distance, 3.0f);
  EXPECT_FLOAT_EQ(motion.velocity[0], 1.0f);
  EXPECT_FLOAT_EQ(motion.yaw_degrees, 0.0f);
  EXPECT_FALSE(motion.loops);
  EXPECT_FLOAT_EQ(motion.loop_gap, 3.0f);
  ASSERT_EQ(motion.samples.size(), 4U);
  EXPECT_FLOAT_EQ(motion.samples[2].delta[0], 1.0f);
  EXPECT_FLOAT_EQ(motion.samples[2].time, 2.0f);
}

TEST(RootMotion, MarksAClipThatEndsWhereItStartedAsALoop) {
  // Constraint: detects a walk that reports travel for a clip whose root returns, which would double the motion.
  const auto animation = one_bone_clip({{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}});
  fo4::hkx::HkxRootMotion motion;
  ASSERT_EQ(fo4::hkx::read_root_motion(animation, root_binding(), 0, 64, motion), fo4::hkx::HkxStatus::Ok);
  EXPECT_TRUE(motion.loops);
  EXPECT_FLOAT_EQ(motion.loop_gap, 0.0f);
  EXPECT_FLOAT_EQ(motion.distance, 2.0f);
  EXPECT_FLOAT_EQ(motion.velocity[0], 0.0f);
}

TEST(RootMotion, TurnsTheRootRotationIntoADegreeHeading) {
  auto animation = one_bone_clip({{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}});
  animation.tracks[0].rotations.back() = {0.0f, 0.0f, 0.70710677f, 0.70710677f};
  fo4::hkx::HkxRootMotion motion;
  ASSERT_EQ(fo4::hkx::read_root_motion(animation, root_binding(), 0, 64, motion), fo4::hkx::HkxStatus::Ok);
  EXPECT_NEAR(motion.yaw_degrees, 90.0f, 0.01f);
}

TEST(RootMotion, RefusesABoneTheBindingDoesNotAnimate) {
  const auto animation = one_bone_clip({{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}});
  fo4::hkx::HkxRootMotion motion;
  EXPECT_EQ(fo4::hkx::read_root_motion(animation, root_binding(), 5, 64, motion), fo4::hkx::HkxStatus::MissingObject);
  EXPECT_FALSE(motion.has_track);
}

TEST(RootMotion, ShowsOnePageOfSamplesAndKeepsTheFrameCount) {
  // Constraint: detects a bounded reply that also truncates the reported totals to the page.
  const auto animation = one_bone_clip({{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 0.0f}});
  fo4::hkx::HkxRootMotion motion;
  ASSERT_EQ(fo4::hkx::read_root_motion(animation, root_binding(), 0, 2, motion), fo4::hkx::HkxStatus::Ok);
  EXPECT_EQ(motion.samples.size(), 2U);
  EXPECT_EQ(motion.frame_count, 4U);
  EXPECT_FLOAT_EQ(motion.distance, 3.0f);
}

// Regression: a bone the clip never drives but whose rest pose is not the identity must be reported with its offsets, as the BGS channels audit did.
TEST(HkxChannelAudit, ReportsAnUndrivenChannelWithANonIdentityRestPose) {
  HkxSkeleton skeleton = chain_skeleton();
  skeleton.reference_pose[0] = make_transform({0.0f, 0.5f, 0.0f}, turn_about_z(kPi / 2.0f), {1.2f, 1.0f, 1.0f});
  const HkxAnimation clip = single_track_clip(1.0f, {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}});
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {0};
  fo4::hkx::HkxChannelAudit audit;
  ASSERT_EQ(fo4::hkx::audit_channels(skeleton, clip, binding, audit), HkxStatus::Ok);
  EXPECT_EQ(audit.tracks, 1U);
  EXPECT_EQ(audit.no_translation, 1U);
  EXPECT_EQ(audit.offset_translation, 1U);
  EXPECT_EQ(audit.offset_rotation, 1U);
  EXPECT_EQ(audit.offset_scale, 1U);
  EXPECT_NEAR(audit.max_translation_offset, 0.5f, 1e-5f);
  EXPECT_NEAR(audit.max_rotation_degrees, 90.0f, 0.01f);
  ASSERT_EQ(audit.offsets.size(), 1U);
  EXPECT_EQ(audit.offsets[0].bone_name, "Root");
  EXPECT_TRUE(audit.offsets[0].translation_undriven);
}

// Regression: an animated channel or an identity rest pose must not be flagged, or every clip would look broken.
TEST(HkxChannelAudit, DrivenChannelsAndIdentityRestPosesAreNotOffsets) {
  HkxSkeleton skeleton = chain_skeleton();
  skeleton.reference_pose[1] = make_transform({0.0f, 0.5f, 0.0f}, turn_about_z(kPi / 2.0f), {1.2f, 1.0f, 1.0f});
  HkxAnimation clip = single_track_clip(1.0f, {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}});
  clip.tracks.resize(2);
  clip.tracks[0].translation_animated = {true, false, false};
  clip.tracks[0].rotation_animated = true;
  clip.tracks[0].scale_animated = {false, true, false};
  HkxAnimationBinding binding;
  binding.transform_track_to_bone_indices = {1, 0};
  fo4::hkx::HkxChannelAudit audit;
  ASSERT_EQ(fo4::hkx::audit_channels(skeleton, clip, binding, audit), HkxStatus::Ok);
  EXPECT_EQ(audit.no_translation, 1U);
  EXPECT_EQ(audit.no_rotation, 1U);
  EXPECT_EQ(audit.no_scale, 1U);
  EXPECT_EQ(audit.offset_translation, 0U);
  EXPECT_EQ(audit.offset_rotation, 0U);
  EXPECT_EQ(audit.offset_scale, 0U);
  EXPECT_TRUE(audit.offsets.empty());
}

// Regression: a clip the pose sampler would refuse must be refused here too, never audited through a guessed identity map.
TEST(HkxChannelAudit, RefusesABindingThatDoesNotGiveOneBonePerTrack) {
  const HkxSkeleton skeleton = chain_skeleton();
  const HkxAnimation clip = single_track_clip(1.0f, {{0.0f, 0.0f, 0.0f}});
  fo4::hkx::HkxChannelAudit audit;
  HkxAnimationBinding empty_map;
  EXPECT_EQ(fo4::hkx::audit_channels(skeleton, clip, empty_map, audit), HkxStatus::BadSection);
  HkxAnimationBinding out_of_range;
  out_of_range.transform_track_to_bone_indices = {7};
  EXPECT_EQ(fo4::hkx::audit_channels(skeleton, clip, out_of_range, audit), HkxStatus::BadSection);
  HkxAnimation twin = single_track_clip(1.0f, {{0.0f, 0.0f, 0.0f}});
  twin.tracks.resize(2);
  HkxAnimationBinding duplicate;
  duplicate.transform_track_to_bone_indices = {1, 1};
  EXPECT_EQ(fo4::hkx::audit_channels(skeleton, twin, duplicate, audit), HkxStatus::BadSection);
  HkxAnimation view = clip;
  view.kind = HkxAnimationKind::View;
  HkxAnimationBinding one;
  one.transform_track_to_bone_indices = {0};
  EXPECT_EQ(fo4::hkx::audit_channels(skeleton, view, one, audit), HkxStatus::UnsupportedLayout);
}

}  // namespace test_hkx_pose_suite
