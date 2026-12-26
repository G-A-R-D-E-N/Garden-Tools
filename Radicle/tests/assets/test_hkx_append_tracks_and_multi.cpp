#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/packfile.hpp"
#include "hkx_edit_fixture.hpp"
#include "hkx_test_fixture.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace {

using fo4::hkx::HkxAnimation;
using fo4::hkx::HkxAnimationKind;
using fo4::hkx::HkxAnnotationTrack;
using fo4::hkx::HkxAppend;
using fo4::hkx::HkxInterleavedAnimation;
using fo4::hkx::HkxPackfile;
using fo4::hkx::HkxSplineOptions;
using fo4::hkx::HkxStatus;
using fo4::test::hkx::add_class_name;
using fo4::test::hkx::build_packfile;
using fo4::test::hkx::filled;
using fo4::test::hkx::TestSection;

std::vector<std::byte> empty_packfile() {
  return build_packfile({
      TestSection{"__classnames__", {}, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", {}, {}, {}, {}},
  });
}

HkxInterleavedAnimation sample_clip(float duration, float tx_end) {
  HkxInterleavedAnimation clip;
  clip.duration = duration;
  clip.frame_count = 3;
  clip.track_count = 1;
  clip.translations = {{0.0f, 0.0f, 0.0f}, {tx_end * 0.5f, 1.0f, 0.0f}, {tx_end, 2.0f, 0.0f}};
  clip.rotations.assign(3, {0.0f, 0.0f, 0.0f, 1.0f});
  clip.scales.assign(3, {1.0f, 1.0f, 1.0f});
  clip.float_track_count = 3;
  // Frame-major: track 0 = identity (0), track 1 = constant (2.5), track 2 = animated (0 -> 0.5 -> 1.0).
  clip.float_tracks = {
      0.0f, 2.5f, 0.0f,
      0.0f, 2.5f, 0.5f,
      0.0f, 2.5f, 1.0f,
  };
  clip.annotation_tracks = {
      HkxAnnotationTrack{"Events", {{0.1f, "FootLeft"}, {0.75f, "FootRight"}}},
      HkxAnnotationTrack{"Empty", {}},
  };
  return clip;
}

}  // namespace

TEST(HkxAppendTracks, InterleavedAppendPreservesAnnotationsAndFloatTracks) {
  const auto source = empty_packfile();
  const auto clip = sample_clip(1.0f, 4.0f);

  HkxAppend appended;
  ASSERT_EQ(fo4::hkx::append_interleaved_animation(source, clip, appended), HkxStatus::Ok);
  EXPECT_EQ(fo4::hkx::verify_append(source, appended.bytes), HkxStatus::Ok);

  HkxPackfile packfile;
  ASSERT_EQ(fo4::hkx::read_packfile(appended.bytes, packfile), HkxStatus::Ok);
  HkxAnimation decoded;
  ASSERT_EQ(fo4::hkx::read_animation(packfile, decoded), HkxStatus::Ok);

  EXPECT_EQ(decoded.kind, HkxAnimationKind::Interleaved);
  EXPECT_EQ(decoded.float_track_count, 3);
  ASSERT_EQ(decoded.float_tracks.size(), clip.float_tracks.size());
  for (std::size_t i = 0; i < clip.float_tracks.size(); ++i) {
    EXPECT_FLOAT_EQ(decoded.float_tracks[i], clip.float_tracks[i]);
  }
  ASSERT_EQ(decoded.annotation_tracks.size(), 2u);
  EXPECT_EQ(decoded.annotation_tracks[0].name, "Events");
  ASSERT_EQ(decoded.annotation_tracks[0].annotations.size(), 2u);
  EXPECT_FLOAT_EQ(decoded.annotation_tracks[0].annotations[0].time, 0.1f);
  EXPECT_EQ(decoded.annotation_tracks[0].annotations[0].text, "FootLeft");
  EXPECT_FLOAT_EQ(decoded.annotation_tracks[0].annotations[1].time, 0.75f);
  EXPECT_EQ(decoded.annotation_tracks[0].annotations[1].text, "FootRight");
  EXPECT_EQ(decoded.annotation_tracks[1].name, "Empty");
  EXPECT_TRUE(decoded.annotation_tracks[1].annotations.empty());
}

TEST(HkxAppendTracks, SplineAppendPreservesAnnotationsAndFloatTracks) {
  const auto source = empty_packfile();
  const auto clip = sample_clip(1.0f, 4.0f);

  HkxAppend appended;
  ASSERT_EQ(fo4::hkx::append_spline_animation(source, clip, HkxSplineOptions{}, appended), HkxStatus::Ok);
  EXPECT_EQ(fo4::hkx::verify_append(source, appended.bytes), HkxStatus::Ok);

  HkxPackfile packfile;
  ASSERT_EQ(fo4::hkx::read_packfile(appended.bytes, packfile), HkxStatus::Ok);
  HkxAnimation decoded;
  ASSERT_EQ(fo4::hkx::read_animation(packfile, decoded), HkxStatus::Ok);

  EXPECT_EQ(decoded.kind, HkxAnimationKind::Spline);
  EXPECT_EQ(decoded.float_track_count, 3);
  ASSERT_EQ(decoded.float_tracks.size(), clip.float_tracks.size());
  for (std::size_t i = 0; i < clip.float_tracks.size(); ++i) {
    EXPECT_NEAR(decoded.float_tracks[i], clip.float_tracks[i], 1e-3f);
  }
  ASSERT_EQ(decoded.annotation_tracks.size(), 2u);
  EXPECT_EQ(decoded.annotation_tracks[0].name, "Events");
  ASSERT_EQ(decoded.annotation_tracks[0].annotations.size(), 2u);
  EXPECT_EQ(decoded.annotation_tracks[0].annotations[0].text, "FootLeft");
  EXPECT_EQ(decoded.annotation_tracks[0].annotations[1].text, "FootRight");
}

TEST(HkxAppendTracks, InvalidFloatOrAnnotationPayloadIsRefused) {
  const auto source = empty_packfile();
  HkxAppend appended;

  auto bad_count = sample_clip(1.0f, 2.0f);
  bad_count.float_tracks.pop_back();
  EXPECT_EQ(fo4::hkx::append_interleaved_animation(source, bad_count, appended), HkxStatus::BadSection);
  EXPECT_EQ(fo4::hkx::append_spline_animation(source, bad_count, HkxSplineOptions{}, appended), HkxStatus::BadSection);

  auto bad_nan = sample_clip(1.0f, 2.0f);
  bad_nan.float_tracks[0] = std::numeric_limits<float>::quiet_NaN();
  EXPECT_EQ(fo4::hkx::append_interleaved_animation(source, bad_nan, appended), HkxStatus::BadSection);
  EXPECT_EQ(fo4::hkx::append_spline_animation(source, bad_nan, HkxSplineOptions{}, appended), HkxStatus::BadSection);

  auto bad_note = sample_clip(1.0f, 2.0f);
  bad_note.annotation_tracks[0].annotations[0].time = std::numeric_limits<float>::infinity();
  EXPECT_EQ(fo4::hkx::append_interleaved_animation(source, bad_note, appended), HkxStatus::BadSection);
  EXPECT_EQ(fo4::hkx::append_spline_animation(source, bad_note, HkxSplineOptions{}, appended), HkxStatus::BadSection);
}

TEST(HkxMultiAnimation, EnumeratesAndReadsEachClipByObjectIndex) {
  const auto source = empty_packfile();
  HkxAppend first;
  ASSERT_EQ(fo4::hkx::append_interleaved_animation(source, sample_clip(1.0f, 2.0f), first), HkxStatus::Ok);
  HkxAppend second;
  ASSERT_EQ(fo4::hkx::append_spline_animation(first.bytes, sample_clip(2.0f, 6.0f), HkxSplineOptions{}, second),
            HkxStatus::Ok);

  HkxPackfile packfile;
  ASSERT_EQ(fo4::hkx::read_packfile(second.bytes, packfile), HkxStatus::Ok);

  const auto indices = fo4::hkx::list_animation_objects(packfile);
  ASSERT_EQ(indices.size(), 2u);
  EXPECT_EQ(indices[0], first.object_index);
  EXPECT_EQ(indices[1], second.object_index);

  HkxAnimation a;
  ASSERT_EQ(fo4::hkx::read_animation(packfile, indices[0], a), HkxStatus::Ok);
  EXPECT_EQ(a.kind, HkxAnimationKind::Interleaved);
  EXPECT_FLOAT_EQ(a.duration, 1.0f);

  HkxAnimation b;
  ASSERT_EQ(fo4::hkx::read_animation(packfile, indices[1], b), HkxStatus::Ok);
  EXPECT_EQ(b.kind, HkxAnimationKind::Spline);
  EXPECT_FLOAT_EQ(b.duration, 2.0f);

  HkxAnimation missing;
  EXPECT_EQ(fo4::hkx::read_animation(packfile, packfile.objects.size(), missing), HkxStatus::MissingObject);
}

TEST(HkxMultiAnimation, BindingDisambiguatesTwoSupportedClipsInReadAnimation) {
  const auto source = empty_packfile();
  HkxAppend first;
  ASSERT_EQ(fo4::hkx::append_interleaved_animation(source, sample_clip(1.0f, 2.0f), first), HkxStatus::Ok);
  HkxAppend second;
  ASSERT_EQ(fo4::hkx::append_interleaved_animation(first.bytes, sample_clip(3.5f, 8.0f), second), HkxStatus::Ok);

  const auto* binding_layout = fo4::hkx::find_layout("hkaAnimationBinding");
  ASSERT_NE(binding_layout, nullptr);
  const auto anim_member = fo4::hkx::find_member_offset(*binding_layout, "animation");
  ASSERT_TRUE(anim_member.has_value());

  HkxAppend with_binding;
  ASSERT_EQ(fo4::hkx::append_object(second.bytes, binding_layout->name, binding_layout->signature,
                                    filled(binding_layout->size, std::byte{0}), with_binding),
            HkxStatus::Ok);

  HkxPackfile packfile;
  ASSERT_EQ(fo4::hkx::read_packfile(with_binding.bytes, packfile), HkxStatus::Ok);
  ASSERT_GT(packfile.objects.size(), with_binding.object_index);
  const auto binding_offset = packfile.objects[with_binding.object_index].offset;
  const auto second_offset = packfile.objects[second.object_index].offset;
  packfile.sections[packfile.data_section].global_fixups.push_back(
      {static_cast<std::uint32_t>(binding_offset + *anim_member),
       static_cast<std::uint32_t>(packfile.data_section),
       static_cast<std::uint32_t>(second_offset)});

  HkxAnimation decoded;
  ASSERT_EQ(fo4::hkx::read_animation(packfile, decoded), HkxStatus::Ok);
  EXPECT_FLOAT_EQ(decoded.duration, 3.5f);
  EXPECT_EQ(decoded.kind, HkxAnimationKind::Interleaved);
}

namespace {

using fo4::hkx::HkxAnimationBinding;
using fo4::hkx::HkxAnimationTrack;
using fo4::hkx::HkxClipEdit;
using fo4::hkx::HkxEditReport;
using fo4::hkx::HkxEditStatus;
using fo4::hkx::HkxQsTransform;
using fo4::hkx::HkxSkeleton;
using fo4::hkx::mirror_pose;
using fo4::test::hkx::z_turn;

constexpr float kTurn = 0.5f;

HkxQsTransform at(float x, float y, float z) {
  return {{x, y, z}, z_turn(0.0f), {1.0f, 1.0f, 1.0f}};
}

HkxSkeleton arms() {
  HkxSkeleton skeleton;
  skeleton.name = "Rig";
  skeleton.bone_names = {"Root", "Spine", "LArm", "RArm", "LHand", "RHand"};
  skeleton.parent_indices = {-1, 0, 1, 1, 2, 3};
  skeleton.reference_pose = {at(0, 0, 0), at(0, 0, 10), at(-5, 0, 0), at(5, 0, 0), at(-3, 0, 0), at(3, 0, 0)};
  return skeleton;
}

HkxClipEdit posed(const HkxSkeleton& skeleton, const std::vector<std::int16_t>& bones, HkxAnimationBinding& binding) {
  HkxClipEdit clip;
  clip.animation.kind = HkxAnimationKind::Interleaved;
  clip.animation.frame_count = 3;
  binding.transform_track_to_bone_indices = bones;
  for (const std::int16_t bone : bones) {
    const HkxQsTransform& rest = skeleton.reference_pose[static_cast<std::size_t>(bone)];
    HkxAnimationTrack track;
    track.translations.assign(3, rest.translation);
    track.rotations.assign(3, rest.rotation);
    track.scales.assign(3, rest.scale);
    if (bone == 2)
      track.rotations[0] = z_turn(kTurn);
    clip.animation.tracks.push_back(std::move(track));
  }
  return clip;
}

template <std::size_t N> void expect_near(const std::array<float, N>& actual, const std::array<float, N>& expected) {
  for (std::size_t c = 0; c < N; ++c)
    EXPECT_NEAR(actual[c], expected[c], 1e-4f) << c;
}

}  // namespace

TEST(HkxMirrorPose, MovesALeftBonePoseToItsRightPartnerAndBack) {
  const HkxSkeleton skeleton = arms();
  HkxAnimationBinding binding;
  HkxClipEdit clip = posed(skeleton, {0, 1, 2, 3, 4, 5}, binding);
  HkxEditReport report;
  ASSERT_EQ(mirror_pose(clip, skeleton, binding, 0, 1, &report), HkxEditStatus::Ok);
  EXPECT_EQ(report.mirrored_pairs, 2u);
  EXPECT_TRUE(report.mirror_unwritten.empty());
  expect_near(clip.animation.tracks[2].rotations[1], z_turn(0.0f));
  expect_near(clip.animation.tracks[3].rotations[1], z_turn(-kTurn));
  expect_near(clip.animation.tracks[5].rotations[1], z_turn(0.0f));
  expect_near(clip.animation.tracks[5].translations[1], std::array<float, 3>{3.0f, 0.0f, 0.0f});

  ASSERT_EQ(mirror_pose(clip, skeleton, binding, 1, 2), HkxEditStatus::Ok);
  for (std::size_t track = 0; track < 6; ++track) {
    expect_near(clip.animation.tracks[track].rotations[2], clip.animation.tracks[track].rotations[0]);
    expect_near(clip.animation.tracks[track].translations[2], clip.animation.tracks[track].translations[0]);
  }
}

TEST(HkxMirrorPose, ReportsAPartnerThatHasNoTrackToHoldTheMirroredPose) {
  const HkxSkeleton skeleton = arms();
  HkxAnimationBinding binding;
  HkxClipEdit clip = posed(skeleton, {0, 1, 2, 4}, binding);
  HkxEditReport report;
  ASSERT_EQ(mirror_pose(clip, skeleton, binding, 0, 0, &report), HkxEditStatus::Ok);
  EXPECT_EQ(report.mirror_unwritten, (std::vector<std::string>{"RArm", "RHand"}));
  expect_near(clip.animation.tracks[2].rotations[0], z_turn(0.0f));
}

// Regression: a partner with no track was not reported when only the scale of its pose differed.
TEST(HkxMirrorPose, ReportsAPartnerThatCannotHoldAMirroredScale) {
  const HkxSkeleton skeleton = arms();
  HkxAnimationBinding binding;
  HkxClipEdit clip = posed(skeleton, {0, 1, 2, 4, 5}, binding);
  clip.animation.tracks[2].rotations[0] = z_turn(0.0f);
  clip.animation.tracks[2].scales[0] = {2.0f, 2.0f, 2.0f};
  HkxEditReport report;
  ASSERT_EQ(mirror_pose(clip, skeleton, binding, 0, 0, &report), HkxEditStatus::Ok);
  EXPECT_EQ(report.mirror_unwritten, (std::vector<std::string>{"RArm"}));
  expect_near(clip.animation.tracks[4].scales[0], std::array<float, 3>{2.0f, 2.0f, 2.0f});
  expect_near(clip.animation.tracks[4].translations[0], std::array<float, 3>{6.0f, 0.0f, 0.0f});
}

TEST(HkxMirrorPose, KeepsAChildLocalScaleWhenItsMirroredParentHoldsTheScale) {
  const HkxSkeleton skeleton = arms();
  HkxAnimationBinding binding;
  HkxClipEdit clip = posed(skeleton, {0, 1, 2, 3, 4, 5}, binding);
  clip.animation.tracks[2].scales[0] = {2.0f, 2.0f, 2.0f};
  ASSERT_EQ(mirror_pose(clip, skeleton, binding, 0, 1), HkxEditStatus::Ok);
  expect_near(clip.animation.tracks[3].scales[1], std::array<float, 3>{2.0f, 2.0f, 2.0f});
  expect_near(clip.animation.tracks[5].scales[1], std::array<float, 3>{1.0f, 1.0f, 1.0f});
}

// Regression: a rig standing away from the origin was mirrored across the wrong axis.
TEST(HkxMirrorPose, MirrorsARigThatStandsAwayFromTheOrigin) {
  HkxSkeleton skeleton = arms();
  skeleton.reference_pose[0] = at(100, 0, 0);
  HkxAnimationBinding binding;
  HkxClipEdit clip = posed(skeleton, {0, 1, 2, 3, 4, 5}, binding);
  clip.animation.tracks[2].translations[0] = {-5.0f, 2.0f, 0.0f};
  ASSERT_EQ(mirror_pose(clip, skeleton, binding, 0, 1), HkxEditStatus::Ok);
  expect_near(clip.animation.tracks[3].translations[1], std::array<float, 3>{5.0f, 2.0f, 0.0f});
}

TEST(HkxMirrorPose, RefusesWithoutTouchingTheClip) {
  const HkxSkeleton skeleton = arms();
  HkxAnimationBinding binding;
  HkxClipEdit clip = posed(skeleton, {0, 1, 2, 3}, binding);
  EXPECT_EQ(mirror_pose(clip, skeleton, binding, 3, 0), HkxEditStatus::BadRange);
  EXPECT_EQ(mirror_pose(clip, skeleton, binding, 0, 3), HkxEditStatus::BadRange);

  HkxAnimationBinding additive = binding;
  additive.blend_hint = 1;
  EXPECT_EQ(mirror_pose(clip, skeleton, additive, 0, 0), HkxEditStatus::UnsupportedClip);

  HkxAnimationBinding outside = binding;
  outside.transform_track_to_bone_indices[1] = 6;
  EXPECT_EQ(mirror_pose(clip, skeleton, outside, 0, 0), HkxEditStatus::BindingMismatch);

  HkxSkeleton unsided = skeleton;
  unsided.bone_names = {"Root", "Spine", "Neck", "Head", "Jaw", "Tongue"};
  EXPECT_EQ(mirror_pose(clip, unsided, binding, 0, 0), HkxEditStatus::NoMirrorPairs);
  expect_near(clip.animation.tracks[2].rotations[0], z_turn(kTurn));
}

TEST(HkxMirrorPose, RefusesABindingThatNamesAnotherSkeleton) {
  const HkxSkeleton skeleton = arms();
  HkxAnimationBinding binding;
  HkxClipEdit clip = posed(skeleton, {0, 1, 2, 3}, binding);
  binding.original_skeleton_name = "Other";
  EXPECT_EQ(mirror_pose(clip, skeleton, binding, 0, 0), HkxEditStatus::BindingMismatch);
  binding.original_skeleton_name = "rig";
  EXPECT_EQ(mirror_pose(clip, skeleton, binding, 0, 0), HkxEditStatus::Ok);
}

// Regression: a zero parent scale left a mirrored child off its position and the call did not say so.
TEST(HkxMirrorPose, ReportsAChildAZeroParentScaleCannotPlace) {
  HkxSkeleton skeleton = arms();
  HkxAnimationBinding binding;
  HkxClipEdit held = posed(skeleton, {0, 1, 2, 3, 4, 5}, binding);
  held.animation.tracks[2].rotations[0] = z_turn(0.0f);
  held.animation.tracks[2].scales[0] = {0.0f, 0.0f, 0.0f};
  HkxEditReport report;
  ASSERT_EQ(mirror_pose(held, skeleton, binding, 0, 1, &report), HkxEditStatus::Ok);
  EXPECT_TRUE(report.mirror_unwritten.empty());

  skeleton.reference_pose[5] = at(4, 0, 0);
  HkxClipEdit clip = posed(skeleton, {0, 1, 2, 3, 4, 5}, binding);
  clip.animation.tracks[2].rotations[0] = z_turn(0.0f);
  clip.animation.tracks[2].scales[0] = {0.0f, 0.0f, 0.0f};
  ASSERT_EQ(mirror_pose(clip, skeleton, binding, 0, 1, &report), HkxEditStatus::Ok);
  EXPECT_EQ(report.mirror_unwritten, (std::vector<std::string>{"RHand"}));
}

// Regression: a rig turned off the model axes was mirrored across a model axis and reported Ok.
TEST(HkxMirrorPose, RefusesARigTurnedOffTheModelAxes) {
  HkxSkeleton skeleton = arms();
  skeleton.reference_pose[0].rotation = z_turn(0.5235988f);
  HkxAnimationBinding binding;
  HkxClipEdit clip = posed(skeleton, {0, 1, 2, 3, 4, 5}, binding);
  clip.animation.tracks[2].translations[0] = {-5.0f, 2.0f, 0.0f};
  EXPECT_EQ(mirror_pose(clip, skeleton, binding, 0, 1), HkxEditStatus::UnalignedRig);
  expect_near(clip.animation.tracks[3].translations[1], std::array<float, 3>{5.0f, 0.0f, 0.0f});
}

// Detects: a right-angle turn or two opposite leans being taken for a rig turned off the model axes.
TEST(HkxMirrorPose, MirrorsRightAngleTurnsAndPairsThatLeanOppositeWays) {
  for (const float turn : {1.5707963f, 3.1415927f}) {
    HkxSkeleton skeleton = arms();
    skeleton.reference_pose[0].rotation = z_turn(turn);
    HkxAnimationBinding binding;
    HkxClipEdit clip = posed(skeleton, {0, 1, 2, 3, 4, 5}, binding);
    clip.animation.tracks[2].translations[0] = {-5.0f, 2.0f, 0.0f};
    ASSERT_EQ(mirror_pose(clip, skeleton, binding, 0, 1), HkxEditStatus::Ok) << turn;
    expect_near(clip.animation.tracks[3].translations[1], std::array<float, 3>{5.0f, 2.0f, 0.0f});
  }

  HkxSkeleton skeleton = arms();
  skeleton.reference_pose[3] = at(5, 0, 1);
  skeleton.reference_pose[5] = at(3, 0, -2.6f);
  HkxAnimationBinding binding;
  HkxClipEdit clip = posed(skeleton, {0, 1, 2, 3, 4, 5}, binding);
  ASSERT_EQ(mirror_pose(clip, skeleton, binding, 0, 1), HkxEditStatus::Ok);
  expect_near(clip.animation.tracks[3].translations[1], std::array<float, 3>{5.0f, 0.0f, 1.0f});
  expect_near(clip.animation.tracks[5].translations[1], std::array<float, 3>{3.0f, 0.0f, -2.6f});
}

// Regression: a lopsided reference pose that was never turned was refused.
TEST(HkxMirrorPose, MirrorsALopsidedRigThatIsNotTurned) {
  HkxSkeleton skeleton = arms();
  skeleton.reference_pose[3] = at(5, 0, -1);
  skeleton.reference_pose[5] = at(3, 0, -2);
  HkxAnimationBinding binding;
  HkxClipEdit clip = posed(skeleton, {0, 1, 2, 3, 4, 5}, binding);
  ASSERT_EQ(mirror_pose(clip, skeleton, binding, 0, 1), HkxEditStatus::Ok);
  expect_near(clip.animation.tracks[3].rotations[1], z_turn(-kTurn));
  expect_near(clip.animation.tracks[3].translations[1], std::array<float, 3>{5.0f, 0.0f, -1.0f});
  expect_near(clip.animation.tracks[5].translations[1], std::array<float, 3>{3.0f, 0.0f, -2.0f});

  HkxSkeleton single = arms();
  single.bone_names = {"Root", "Spine", "LArm", "RArm", "Jaw", "Tongue"};
  single.reference_pose[3] = at(5, 0, -2);
  HkxClipEdit other = posed(single, {0, 1, 2, 3}, binding);
  EXPECT_EQ(mirror_pose(other, single, binding, 0, 1), HkxEditStatus::Ok);
}

// Regression: a turned rig with one pair, or pairs that lean unequally, was mirrored across a model axis.
TEST(HkxMirrorPose, RefusesATurnedRigThatNoTwoPairsAgreeOn) {
  for (const float turn : {0.5235988f, 1.0471976f}) {
    HkxSkeleton single = arms();
    single.bone_names = {"Root", "Spine", "LArm", "RArm", "Jaw", "Tongue"};
    single.reference_pose[0].rotation = z_turn(turn);
    HkxAnimationBinding binding;
    HkxClipEdit clip = posed(single, {0, 1, 2, 3}, binding);
    EXPECT_EQ(mirror_pose(clip, single, binding, 0, 1), HkxEditStatus::UnalignedRig) << turn;
  }

  HkxSkeleton lopsided = arms();
  lopsided.reference_pose[0].rotation = z_turn(0.5235988f);
  lopsided.reference_pose[5] = at(3, 2, 0);
  HkxAnimationBinding binding;
  HkxClipEdit clip = posed(lopsided, {0, 1, 2, 3, 4, 5}, binding);
  EXPECT_EQ(mirror_pose(clip, lopsided, binding, 0, 1), HkxEditStatus::UnalignedRig);
}

// Regression: a non-unit root rotation moved the children in one composition and not in the other.
TEST(HkxMirrorPose, ReadsANonUnitRotationAsItsUnitRotation) {
  HkxSkeleton skeleton;
  skeleton.name = "Rig";
  skeleton.bone_names = {"Root", "LArm", "RArm"};
  skeleton.parent_indices = {-1, 0, 0};
  skeleton.reference_pose = {at(0, 0, 0), at(-5, 0, 0), at(5, 0, 0)};
  skeleton.reference_pose[0].rotation = {0.0f, 0.0f, 1.0f, 1.0f};
  HkxAnimationBinding binding;
  HkxClipEdit clip = posed(skeleton, {1, 2}, binding);
  clip.animation.tracks[1].rotations[0] = z_turn(0.0f);
  HkxEditReport report;
  ASSERT_EQ(mirror_pose(clip, skeleton, binding, 0, 1, &report), HkxEditStatus::Ok);
  EXPECT_TRUE(report.mirror_unwritten.empty());
  expect_near(clip.animation.tracks[0].translations[1], std::array<float, 3>{-5.0f, 0.0f, 0.0f});
  expect_near(clip.animation.tracks[1].translations[1], std::array<float, 3>{5.0f, 0.0f, 0.0f});
}
