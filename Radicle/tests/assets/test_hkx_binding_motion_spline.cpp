#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/packfile.hpp"
#include "hkx_animation_fixture.hpp"
#include "hknp_test_support.hpp"
#include "hkx_test_fixture.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

namespace test_hkx_binding_suite {

using fo4::hkx::HkxAnimationBinding;
using fo4::hkx::HkxPackfile;
using fo4::hkx::HkxStatus;
using fo4::hkx::read_binding;
using namespace fo4::test::hkx;

namespace {

std::uint32_t signature_of(const char* class_name) { return fo4::hkx::find_layout(class_name)->signature; }

std::size_t append_string(std::vector<std::byte>& data, const std::string& text) {
  const std::size_t at = data.size();
  for (char ch : text) data.push_back(static_cast<std::byte>(ch));
  data.push_back(std::byte{0});
  return at;
}

std::vector<std::byte> binding_packfile(std::size_t unbacked_float_slots = 0) {
  std::vector<std::byte> names;
  const auto name_at = add_class_name(names, signature_of("hkaAnimationBinding"), "hkaAnimationBinding");
  std::vector<std::byte> data(fo4::hkx::find_layout("hkaAnimationBinding")->size, std::byte{0});
  std::vector<std::uint32_t> local;

  link(local, member_at("hkaAnimationBinding", "originalSkeletonName"), append_string(data, "Rig"));
  patch_u32(data, member_at("hkaAnimationBinding", "blendHint"), 1);

  const std::size_t bones_at = data.size();
  for (std::int16_t index : {std::int16_t{0}, std::int16_t{4}, std::int16_t{-1}}) {
    const auto bits = static_cast<std::uint16_t>(index);
    data.push_back(static_cast<std::byte>(bits & 0xFF));
    data.push_back(static_cast<std::byte>(bits >> 8));
  }
  link(local, member_at("hkaAnimationBinding", "transformTrackToBoneIndices"), bones_at);
  set_count(data, member_at("hkaAnimationBinding", "transformTrackToBoneIndices"), 3);
  set_count(data, member_at("hkaAnimationBinding", "floatTrackToFloatSlotIndices"), unbacked_float_slots);

  return build_packfile({
      TestSection{"__classnames__", names, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", std::move(data), std::move(local), {}, {0, 0, name_at}},
  });
}

std::vector<std::byte> binding_with_animation_packfile() {
  std::vector<std::byte> names;
  const auto binding_name = add_class_name(names, signature_of("hkaAnimationBinding"), "hkaAnimationBinding");
  const auto animation_name = add_class_name(names, signature_of("hkaInterleavedUncompressedAnimation"),
                                             "hkaInterleavedUncompressedAnimation");
  const std::size_t binding_offset = 0;
  std::vector<std::byte> data(fo4::hkx::find_layout("hkaAnimationBinding")->size, std::byte{0});
  const std::size_t animation_offset = data.size();
  data.resize(data.size() + fo4::hkx::find_layout("hkaInterleavedUncompressedAnimation")->size, std::byte{0});

  std::vector<std::uint32_t> global;
  global.push_back(static_cast<std::uint32_t>(binding_offset + member_at("hkaAnimationBinding", "animation")));
  global.push_back(2);
  global.push_back(static_cast<std::uint32_t>(animation_offset));

  return build_packfile({
      TestSection{"__classnames__", names, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", std::move(data), {}, std::move(global),
                  {static_cast<std::uint32_t>(binding_offset), 0, binding_name,
                   static_cast<std::uint32_t>(animation_offset), 0, animation_name}},
  });
}

}  // namespace

TEST(HkxAnimationBinding, DecodesSkeletonNameTrackMapAndBlendHint) {
  const auto bytes = binding_packfile();
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimationBinding binding;
  ASSERT_EQ(read_binding(packfile, binding), HkxStatus::Ok);
  EXPECT_EQ(binding.original_skeleton_name, "Rig");
  EXPECT_EQ(binding.transform_track_to_bone_indices, (std::vector<std::int16_t>{0, 4, -1}));
  EXPECT_TRUE(binding.float_track_to_float_slot_indices.empty());
  EXPECT_EQ(binding.blend_hint, 1);
  EXPECT_FALSE(binding.animation_offset.has_value());
}

TEST(HkxAnimationBinding, ARefusedBindingLeavesNothingBehind) {
  const auto bytes = binding_packfile(1);
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimationBinding binding;
  EXPECT_EQ(read_binding(packfile, binding), HkxStatus::FixupOutOfRange);
  EXPECT_TRUE(binding.original_skeleton_name.empty());
  EXPECT_TRUE(binding.transform_track_to_bone_indices.empty());
  EXPECT_EQ(binding.blend_hint, 0);
}

TEST(HkxAnimationBinding, ResolvesTheAnimationPointerThroughItsGlobalFixup) {
  // Detects a binding report that never says which animation it must be paired with.
  const auto bytes = binding_with_animation_packfile();
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimationBinding binding;
  ASSERT_EQ(read_binding(packfile, binding), HkxStatus::Ok);
  ASSERT_TRUE(binding.animation_offset.has_value());

  bool names_an_animation = false;
  for (const fo4::hkx::HkxObjectView& object : packfile.objects) {
    if (object.offset != *binding.animation_offset) continue;
    names_an_animation = object.class_name == "hkaInterleavedUncompressedAnimation";
  }
  EXPECT_TRUE(names_an_animation);
}

TEST(HkxAnimationBinding, IgnoresAGlobalFixupDestinationPastTheDataSection) {
  // Detects an offset from a fixup past the data section; the destination must be widened after the read.
  const auto bytes = binding_with_animation_packfile();
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  fo4::hkx::HkxSection& section = packfile.sections[packfile.data_section];
  ASSERT_EQ(section.global_fixups.size(), 1u);
  section.global_fixups.front().destination = static_cast<std::uint32_t>(section.data.size());

  HkxAnimationBinding binding;
  ASSERT_EQ(read_binding(packfile, binding), HkxStatus::Ok);
  EXPECT_FALSE(binding.animation_offset.has_value());
}

TEST(HkxAnimationBinding, ReadBindingReportsMissingObjectWhenNoBindingIsPresent) {
  const auto bytes = single_object_packfile("hkRootLevelContainer", signature_of("hkRootLevelContainer"),
                                            filled(32, std::byte{0}), {});
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimationBinding binding;
  EXPECT_EQ(read_binding(packfile, binding), HkxStatus::MissingObject);
}

TEST(HkxAnimationBinding, ReadBindingRefusesAPackfileWithTwoBindings) {
  std::vector<std::byte> names;
  const auto name_at = add_class_name(names, signature_of("hkaAnimationBinding"), "hkaAnimationBinding");
  const std::size_t size = fo4::hkx::find_layout("hkaAnimationBinding")->size;
  const auto second_at = static_cast<std::uint32_t>(size);
  const auto bytes = build_packfile({
      TestSection{"__classnames__", names, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", filled(2 * size, std::byte{0}), {}, {}, {0, 0, name_at, second_at, 0, name_at}},
  });
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimationBinding binding;
  EXPECT_EQ(read_binding(packfile, binding), HkxStatus::UnsupportedLayout);
  EXPECT_TRUE(binding.transform_track_to_bone_indices.empty());
}

TEST(HkxAnimationBinding, ReadBindingRefusesAnObjectCutShortByTheNextObject) {
  std::vector<std::byte> names;
  const auto binding_name = add_class_name(names, signature_of("hkaAnimationBinding"), "hkaAnimationBinding");
  const auto animation_name = add_class_name(names, signature_of("hkaInterleavedUncompressedAnimation"),
                                             "hkaInterleavedUncompressedAnimation");
  constexpr std::uint32_t kCut = 0x20;
  std::vector<std::byte> data(kCut + fo4::hkx::find_layout("hkaInterleavedUncompressedAnimation")->size, std::byte{0});
  const auto bytes = build_packfile({
      TestSection{"__classnames__", names, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", std::move(data), {}, {}, {0, 0, binding_name, kCut, 0, animation_name}},
  });
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimationBinding binding;
  EXPECT_EQ(read_binding(packfile, binding), HkxStatus::Truncated);
  EXPECT_TRUE(binding.transform_track_to_bone_indices.empty());
}

}  // namespace test_hkx_binding_suite

namespace test_hkx_motion_suite {

using fo4::hkx::HkxExtractedMotion;
using fo4::hkx::HkxMotionKind;
using fo4::hkx::HkxPackfile;
using fo4::hkx::HkxStatus;
using fo4::hkx::read_extracted_motion;
using fo4::hkx::read_packfile;
using namespace fo4::test::hkx;

namespace {

HkxStatus read_motion(const std::vector<std::byte>& bytes, HkxExtractedMotion& motion) {
  HkxPackfile packfile;
  EXPECT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  return read_extracted_motion(packfile, motion);
}

}  // namespace

TEST(HkxMotion, AClipWithNoExtractedMotionReadsAsKindNone) {
  HkxExtractedMotion motion;
  EXPECT_EQ(read_motion(motion_packfile(std::nullopt), motion), HkxStatus::Ok);
  EXPECT_EQ(motion.kind, HkxMotionKind::None);
  EXPECT_TRUE(motion.samples.empty());
}

TEST(HkxMotion, ADefaultReferenceFrameDecodesItsAxesDurationAndSamples) {
  MotionSpec spec;
  spec.up = {0.0f, 0.0f, 1.0f};
  spec.forward = {0.6f, 0.8f, 0.0f};
  spec.duration = 2.0f;
  spec.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 2.0f, 3.0f, 0.5f}, {4.0f, 5.0f, 6.0f, 1.0f}};
  HkxExtractedMotion motion;
  ASSERT_EQ(read_motion(motion_packfile(spec), motion), HkxStatus::Ok);

  EXPECT_EQ(motion.kind, HkxMotionKind::Default);
  EXPECT_EQ(motion.class_name, "hkaDefaultAnimatedReferenceFrame");
  EXPECT_EQ(motion.up, spec.up);
  EXPECT_EQ(motion.forward, spec.forward);
  EXPECT_FLOAT_EQ(motion.duration, 2.0f);
  ASSERT_EQ(motion.samples.size(), 3u);
  EXPECT_EQ(motion.samples[1], (std::array<float, 4>{1.0f, 2.0f, 3.0f, 0.5f}));
  EXPECT_EQ(motion.samples[2], (std::array<float, 4>{4.0f, 5.0f, 6.0f, 1.0f}));
}

TEST(HkxMotion, AnotherReferenceFrameClassIsUnsupportedWithNoSamples) {
  MotionSpec spec;
  spec.frame_class = "hkaAnimatedReferenceFrame";
  spec.samples = {{1.0f, 2.0f, 3.0f, 4.0f}};
  HkxExtractedMotion motion;
  ASSERT_EQ(read_motion(motion_packfile(spec), motion), HkxStatus::Ok);

  EXPECT_EQ(motion.kind, HkxMotionKind::Unsupported);
  EXPECT_EQ(motion.class_name, "hkaAnimatedReferenceFrame");
  EXPECT_TRUE(motion.samples.empty());
}

TEST(HkxMotion, AParametricFrameTypeIsUnsupportedWithNoSamples) {
  MotionSpec spec;
  spec.frame_type = 2;
  spec.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.25f}};
  HkxExtractedMotion motion;
  ASSERT_EQ(read_motion(motion_packfile(spec), motion), HkxStatus::Ok);

  EXPECT_EQ(motion.kind, HkxMotionKind::Unsupported);
  EXPECT_EQ(motion.class_name, "hkaDefaultAnimatedReferenceFrame");
  EXPECT_TRUE(motion.samples.empty());
}

TEST(HkxMotion, AFrameTypeOneIsTheSameDefaultPayloadAsZero) {
  MotionSpec spec;
  spec.frame_type = 1;
  spec.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.25f}};
  HkxExtractedMotion motion;
  ASSERT_EQ(read_motion(motion_packfile(spec), motion), HkxStatus::Ok);

  EXPECT_EQ(motion.kind, HkxMotionKind::Default);
  EXPECT_EQ(motion.samples.size(), 2u);
}

TEST(HkxMotion, AZeroUpOrForwardIsBadSectionNotAnAxisGuess) {
  MotionSpec zero_up;
  zero_up.up = {0.0f, 0.0f, 0.0f};
  zero_up.samples = {{0.0f, 0.0f, 0.0f, 0.0f}};
  HkxExtractedMotion motion;
  EXPECT_EQ(read_motion(motion_packfile(zero_up), motion), HkxStatus::BadSection);
  EXPECT_TRUE(motion.samples.empty());

  MotionSpec zero_forward;
  zero_forward.forward = {0.0f, 0.0f, 0.0f};
  zero_forward.samples = {{0.0f, 0.0f, 0.0f, 0.0f}};
  EXPECT_EQ(read_motion(motion_packfile(zero_forward), motion), HkxStatus::BadSection);
  EXPECT_TRUE(motion.samples.empty());
}

TEST(HkxMotion, ANonEmptySampleArrayWithoutItsPointerOrPastTheDataIsRefusedNotReadAsEmpty) {
  // Constraint: detects a counted but unreachable sample array read as a clip with no travel.
  for (const auto link : {SampleLink::NoPointer, SampleLink::Truncated}) {
    MotionSpec spec;
    spec.samples = {{0.0f, 0.0f, 0.0f, 0.0f}};
    spec.sample_link = link;
    HkxExtractedMotion motion;
    EXPECT_EQ(read_motion(motion_packfile(spec), motion), HkxStatus::FixupOutOfRange);
    EXPECT_TRUE(motion.samples.empty());
  }
}

TEST(HkxMotion, TwoSupportedClipsInOnePackfileAreRefusedForMotionToo) {
  // Constraint: detects motion read from the first of two clips instead of a refusal.
  MotionSpec spec;
  spec.samples = {{0.0f, 0.0f, 0.0f, 0.0f}};
  spec.second_clip = true;
  HkxExtractedMotion motion;
  EXPECT_EQ(read_motion(motion_packfile(spec), motion), HkxStatus::UnsupportedLayout);
  EXPECT_EQ(motion.kind, HkxMotionKind::None);
  EXPECT_TRUE(motion.samples.empty());
}

TEST(HkxMotion, SummarizeMotionProjectsStepsOntoThePlaneOrthogonalToUp) {
  fo4::hkx::HkxExtractedMotion motion;
  motion.kind = fo4::hkx::HkxMotionKind::Default;
  motion.duration = 2.0f;
  motion.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 5.0f, 0.5f}, {3.0f, 4.0f, 5.0f, 1.0f}};
  const auto summary = fo4::hkx::summarize_motion(motion);
  EXPECT_FLOAT_EQ(summary.net_translation[0], 3.0f);
  EXPECT_FLOAT_EQ(summary.net_translation[1], 4.0f);
  EXPECT_FLOAT_EQ(summary.net_translation[2], 5.0f);
  EXPECT_FLOAT_EQ(summary.net_turn_radians, 1.0f);
  EXPECT_FLOAT_EQ(summary.mean_planar_speed, 3.5f);
  EXPECT_FLOAT_EQ(summary.mean_turn_rate, 0.5f);
}

TEST(HkxMotion, FrameTypesOutsideZeroAndOneAreUnsupportedWithNoSamples) {
  for (const std::uint8_t type : {std::uint8_t{3}, std::uint8_t{128}, std::uint8_t{255}}) {
    MotionSpec spec;
    spec.frame_type = type;
    spec.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.25f}};
    HkxExtractedMotion motion;
    ASSERT_EQ(read_motion(motion_packfile(spec), motion), HkxStatus::Ok) << static_cast<int>(type);
    EXPECT_EQ(motion.kind, HkxMotionKind::Unsupported) << static_cast<int>(type);
    EXPECT_TRUE(motion.samples.empty()) << static_cast<int>(type);
  }
}

TEST(HkxMotion, AFrameTheAnimationDoesNotPointAtIsNotBorrowedAsItsMotion) {
  MotionSpec spec;
  spec.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.25f}};
  spec.link_frame = false;
  HkxExtractedMotion motion;
  ASSERT_EQ(read_motion(motion_packfile(spec), motion), HkxStatus::Ok);
  EXPECT_EQ(motion.kind, HkxMotionKind::None);
  EXPECT_TRUE(motion.samples.empty());
}

TEST(HkxMotion, ANonFiniteYawSampleIsBadSectionEvenWhenTheTravelIsFinite) {
  for (const float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
    MotionSpec spec;
    spec.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 30.0f, 0.0f, 0.5f}, {-40.0f, 30.0f, 0.0f, bad}};
    HkxExtractedMotion motion;
    EXPECT_EQ(read_motion(motion_packfile(spec), motion), HkxStatus::BadSection);
    EXPECT_EQ(motion.kind, HkxMotionKind::None);
    EXPECT_TRUE(motion.samples.empty());
  }
}

TEST(HkxMotion, SummarizeMotionAccumulatesCurvedTravelOnTheUpPlaneAndKeepsTurnsUnwrapped) {
  constexpr float kPi = std::numbers::pi_v<float>;
  HkxExtractedMotion motion;
  motion.kind = HkxMotionKind::Default;
  motion.duration = 2.0f;
  motion.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 30.0f, 0.0f, kPi / 4.0f}, {-40.0f, 30.0f, 0.0f, kPi / 2.0f}};

  auto summary = fo4::hkx::summarize_motion(motion);
  EXPECT_NEAR(summary.net_translation[0], -40.0f, 1e-4f);
  EXPECT_NEAR(summary.net_translation[1], 30.0f, 1e-4f);
  EXPECT_NEAR(summary.net_translation[2], 0.0f, 1e-4f);
  EXPECT_NEAR(summary.mean_planar_speed, 35.0f, 1e-4f);
  EXPECT_NEAR(summary.net_turn_radians, kPi / 2.0f, 1e-5f);
  EXPECT_NEAR(summary.mean_turn_rate, kPi / 4.0f, 1e-5f);

  motion.up = {0.0f, 1.0f, 0.0f};
  EXPECT_NEAR(fo4::hkx::summarize_motion(motion).mean_planar_speed, 20.0f, 1e-4f);

  motion.up = {0.0f, 0.0f, 1.0f};
  motion.samples.back() = {-40.0f, 30.0f, 0.0f, -3.0f * kPi};
  summary = fo4::hkx::summarize_motion(motion);
  EXPECT_NEAR(summary.net_turn_radians, -3.0f * kPi, 1e-4f);
  EXPECT_NEAR(summary.mean_turn_rate, -1.5f * kPi, 1e-4f);
}

namespace {

HkxExtractedMotion path_motion() {
  HkxExtractedMotion motion;
  motion.kind = HkxMotionKind::Default;
  motion.duration = 2.0f;
  motion.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f, 1.0f}, {2.0f, 4.0f, 6.0f, 3.0f}};
  return motion;
}

}  // namespace

// Constraint: detects a query that extrapolates past either end instead of clamping to the first or last sample.
TEST(HkxMotion, QueriesInterpolateBetweenSamplesAndClampPastEitherEnd) {
  const HkxExtractedMotion motion = path_motion();
  const auto middle = fo4::hkx::motion_at_fraction(motion, 0.25f);
  EXPECT_NEAR(middle.position[0], 1.0f, 1e-6f);
  EXPECT_NEAR(middle.turn_radians, 0.5f, 1e-6f);
  const auto second = fo4::hkx::motion_at_fraction(motion, 0.75f);
  EXPECT_NEAR(second.position[1], 2.0f, 1e-6f);
  EXPECT_NEAR(second.position[2], 3.0f, 1e-6f);
  EXPECT_NEAR(second.turn_radians, 2.0f, 1e-6f);

  EXPECT_EQ(fo4::hkx::motion_at_fraction(motion, -3.0f).position, (std::array<float, 3>{0.0f, 0.0f, 0.0f}));
  EXPECT_EQ(fo4::hkx::motion_at_fraction(motion, 9.0f).position, (std::array<float, 3>{2.0f, 4.0f, 6.0f}));
  EXPECT_NEAR(fo4::hkx::motion_at_time(motion, 99.0f).turn_radians, 3.0f, 1e-6f);
  EXPECT_NEAR(fo4::hkx::motion_at_time(motion, -5.0f).turn_radians, 0.0f, 1e-6f);
  EXPECT_NEAR(fo4::hkx::motion_at_time(motion, 1.0f).position[0], 2.0f, 1e-6f);
  EXPECT_EQ(fo4::hkx::motion_at_time(motion, std::numeric_limits<float>::quiet_NaN()).position,
            (std::array<float, 3>{0.0f, 0.0f, 0.0f}));
  EXPECT_NEAR(fo4::hkx::motion_at_fraction(motion, std::numeric_limits<float>::quiet_NaN()).turn_radians, 0.0f, 1e-6f);
}

// Constraint: detects a looped query that accumulates past one cycle or that wraps a negative time to a negative fraction.
TEST(HkxMotion, ALoopedQueryWrapsIntoOneCycleWithoutAccumulatingPastIt) {
  const HkxExtractedMotion motion = path_motion();
  const auto once = fo4::hkx::motion_at_time(motion, 0.5f, true);
  const auto twice = fo4::hkx::motion_at_time(motion, 4.5f, true);
  EXPECT_EQ(once.position, twice.position);
  EXPECT_NEAR(once.turn_radians, twice.turn_radians, 1e-6f);
  const auto before_start = fo4::hkx::motion_at_time(motion, -0.5f, true);
  const auto last_quarter = fo4::hkx::motion_at_time(motion, 1.5f, true);
  EXPECT_EQ(before_start.position, last_quarter.position);
  EXPECT_NEAR(fo4::hkx::motion_at_time(motion, 2.0f, true).turn_radians, 0.0f, 1e-6f);
  EXPECT_NEAR(fo4::hkx::motion_at_time(motion, 2.0f, false).turn_radians, 3.0f, 1e-6f);

  HkxExtractedMotion instant = motion;
  instant.duration = 0.0f;
  EXPECT_EQ(fo4::hkx::motion_at_time(instant, 5.0f, true).position, (std::array<float, 3>{0.0f, 0.0f, 0.0f}));
}

// Constraint: detects travel that is kept but placed, which would send the preview to a non-finite or absurdly far point.
TEST(HkxMotion, InvalidTravelIsNeverPlacedAndAQueryAnswersZero) {
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float inf = std::numeric_limits<float>::infinity();
  const auto zero = std::array<float, 3>{0.0f, 0.0f, 0.0f};
  EXPECT_TRUE(fo4::hkx::motion_previewable(path_motion()));

  HkxExtractedMotion bad = path_motion();
  bad.samples[1][0] = nan;
  EXPECT_FALSE(fo4::hkx::motion_previewable(bad));
  EXPECT_EQ(fo4::hkx::motion_at_fraction(bad, 0.5f).position, zero);
  bad = path_motion();
  bad.samples[2][3] = inf;
  EXPECT_FALSE(fo4::hkx::motion_previewable(bad));
  bad = path_motion();
  bad.samples[2][1] = 5.0e6f;
  EXPECT_FALSE(fo4::hkx::motion_previewable(bad));
  EXPECT_EQ(fo4::hkx::motion_at_time(bad, 2.0f).position, zero);
  EXPECT_EQ(fo4::hkx::motion_at_time(bad, 2.0f).turn_radians, 0.0f);
  bad = path_motion();
  bad.duration = nan;
  EXPECT_FALSE(fo4::hkx::motion_previewable(bad));
  bad = path_motion();
  bad.up = {0.0f, nan, 1.0f};
  EXPECT_FALSE(fo4::hkx::motion_previewable(bad));
  bad = path_motion();
  bad.kind = HkxMotionKind::Unsupported;
  EXPECT_FALSE(fo4::hkx::motion_previewable(bad));
  bad = path_motion();
  bad.kind = HkxMotionKind::None;
  EXPECT_FALSE(fo4::hkx::motion_previewable(bad));
  bad = path_motion();
  bad.samples.clear();
  EXPECT_FALSE(fo4::hkx::motion_previewable(bad));
  EXPECT_EQ(fo4::hkx::motion_at_fraction(bad, 0.5f).position, zero);
}

}  // namespace test_hkx_motion_suite

namespace test_hkx_motion_preview_suite {

using fo4::hkx::HkxExtractedMotion;
using fo4::hkx::HkxQsTransform;
using fo4::hkx::HkxMotionKind;
using fo4::hkx::motion_path_points;
using fo4::hkx::motion_second_marks;
using fo4::hkx::motion_transform_at;
using fo4::hkx::place_pose;

namespace {

HkxExtractedMotion walk(std::size_t samples, float duration) {
  HkxExtractedMotion motion;
  motion.kind = HkxMotionKind::Default;
  motion.duration = duration;
  for (std::size_t i = 0; i < samples; ++i) motion.samples.push_back({0.0f, static_cast<float>(i), 0.0f, 0.0f});
  return motion;
}

}  // namespace

TEST(HkxMotionMarks, OnePosePerWholeSecondFollowsTheMotion) {
  HkxExtractedMotion motion;
  motion.kind = HkxMotionKind::Default;
  motion.duration = 2.5f;
  motion.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 5.0f, 0.0f, 0.0f}};
  const auto marks = motion_second_marks(motion);
  ASSERT_EQ(marks.size(), 3u);
  EXPECT_NEAR(marks[0].position[1], 0.0f, 1e-4f);
  EXPECT_NEAR(marks[1].position[1], 2.0f, 1e-4f);
  EXPECT_NEAR(marks[2].position[1], 4.0f, 1e-4f);
}

TEST(HkxMotionMarks, AMotionThatIsNotPreviewableHasNoMarks) {
  HkxExtractedMotion none;
  none.duration = 2.0f;
  EXPECT_TRUE(motion_second_marks(none).empty());
  HkxExtractedMotion no_samples;
  no_samples.kind = HkxMotionKind::Default;
  no_samples.duration = 2.0f;
  EXPECT_TRUE(motion_second_marks(no_samples).empty());
}

TEST(HkxMotionMarks, AVeryLongMotionIsCappedAtTheMarkLimit) {
  HkxExtractedMotion motion;
  motion.kind = HkxMotionKind::Default;
  motion.duration = 1.0e9f;
  motion.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}};
  EXPECT_EQ(motion_second_marks(motion).size(), 3601u);
}

TEST(HkxMotionPath, ASampleListWithinTheLimitIsReturnedWhole) {
  const auto points = motion_path_points(walk(4, 1.0f), 10);
  ASSERT_EQ(points.size(), 4u);
  EXPECT_EQ(points[3].position[1], 3.0f);
}

TEST(HkxMotionPath, ALongSampleListIsSpreadEvenlyKeepingBothEnds) {
  const auto points = motion_path_points(walk(101, 1.0f), 11);
  ASSERT_EQ(points.size(), 11u);
  EXPECT_EQ(points.front().position[1], 0.0f);
  EXPECT_EQ(points[5].position[1], 50.0f);
  EXPECT_EQ(points.back().position[1], 100.0f);
}

TEST(HkxMotionPath, AZeroOrOnePointLimitAndAnUnpreviewableMotionStayWithinTheirBounds) {
  EXPECT_TRUE(motion_path_points(walk(4, 1.0f), 0).empty());
  EXPECT_EQ(motion_path_points(walk(4, 1.0f), 1).size(), 1u);
  HkxExtractedMotion none;
  EXPECT_TRUE(motion_path_points(none, 10).empty());
}

namespace {

HkxExtractedMotion quarter_turn(std::array<float, 3> up) {
  HkxExtractedMotion motion;
  motion.kind = HkxMotionKind::Default;
  motion.up = up;
  motion.duration = 2.0f;
  motion.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {10.0f, 20.0f, 0.0f, std::numbers::pi_v<float> / 2.0f}};
  return motion;
}

std::array<float, 3> turned(const std::array<float, 4>& q, const std::array<float, 3>& v) {
  const std::array<float, 3> t{2.0f * (q[1] * v[2] - q[2] * v[1]), 2.0f * (q[2] * v[0] - q[0] * v[2]), 2.0f * (q[0] * v[1] - q[1] * v[0])};
  return {v[0] + q[3] * t[0] + (q[1] * t[2] - q[2] * t[1]), v[1] + q[3] * t[1] + (q[2] * t[0] - q[0] * t[2]),
          v[2] + q[3] * t[2] + (q[0] * t[1] - q[1] * t[0])};
}

void expect_near3(const std::array<float, 3>& actual, std::array<float, 3> expected) {
  for (std::size_t axis = 0; axis < 3; ++axis) EXPECT_NEAR(actual[axis], expected[axis], 1e-4f) << "axis " << axis;
}

}  // namespace

// Constraint: detects a sign or axis flip in the root-motion turn: a positive turn must swing forward to the left about the clip's own up axis (BGS RootMotionTests.PositiveAngleTurnsForwardLeftAboutUp).
TEST(HkxMotionTransform, APositiveTurnSwingsForwardLeftAboutTheUpAxis) {
  const HkxQsTransform about_z = motion_transform_at(quarter_turn({0.0f, 0.0f, 1.0f}), 2.0f);
  expect_near3(turned(about_z.rotation, {0.0f, 1.0f, 0.0f}), {-1.0f, 0.0f, 0.0f});
  expect_near3(about_z.translation, {10.0f, 20.0f, 0.0f});
  const HkxQsTransform about_y = motion_transform_at(quarter_turn({0.0f, 2.0f, 0.0f}), 2.0f);
  expect_near3(turned(about_y.rotation, {0.0f, 0.0f, 1.0f}), {1.0f, 0.0f, 0.0f});
  const HkxQsTransform no_up = motion_transform_at(quarter_turn({0.0f, 0.0f, 0.0f}), 2.0f);
  expect_near3(turned(no_up.rotation, {0.0f, 1.0f, 0.0f}), {-1.0f, 0.0f, 0.0f});
}

// Constraint: detects a placement that moves bones without turning them, turns them about the wrong point, or writes into the caller's pose (BGS RootMotionTests.SyntheticDefaultFrameParsesThenPlacesWithoutMutatingPose).
TEST(HkxMotionTransform, PlacingAPoseTurnsAndMovesEveryBoneAndLeavesTheInputAlone) {
  std::vector<HkxQsTransform> pose(2);
  for (std::size_t bone = 0; bone < pose.size(); ++bone) {
    pose[bone].translation = {0.0f, static_cast<float>(bone + 1), 0.0f};
    pose[bone].rotation = {0.0f, 0.0f, 0.0f, 1.0f};
    pose[bone].scale = {1.0f, 1.0f, 1.0f};
  }
  const std::vector<HkxQsTransform> original = pose;
  const auto placed = place_pose(pose, quarter_turn({0.0f, 0.0f, 1.0f}), 2.0f);
  ASSERT_EQ(placed.size(), 2u);
  expect_near3(placed[0].translation, {9.0f, 20.0f, 0.0f});
  expect_near3(placed[1].translation, {8.0f, 20.0f, 0.0f});
  expect_near3(turned(placed[0].rotation, {0.0f, 1.0f, 0.0f}), {-1.0f, 0.0f, 0.0f});
  expect_near3(placed[1].scale, {1.0f, 1.0f, 1.0f});
  for (std::size_t bone = 0; bone < pose.size(); ++bone) EXPECT_EQ(pose[bone].translation, original[bone].translation);
}

// Constraint: detects a motion that is not previewable (bad travel) moving the pose or giving a non-identity root (BGS RootMotionTests.InvalidTravelIsRetainedButNeverPlaced).
TEST(HkxMotionTransform, AMotionThatIsNotPreviewableIsIdentityAndNeverPlaced) {
  HkxExtractedMotion invalid = quarter_turn({0.0f, 0.0f, 1.0f});
  invalid.samples[1][0] = std::nanf("");
  const HkxQsTransform root = motion_transform_at(invalid, 2.0f);
  EXPECT_EQ(root.translation, (std::array<float, 3>{0.0f, 0.0f, 0.0f}));
  EXPECT_EQ(root.rotation, (std::array<float, 4>{0.0f, 0.0f, 0.0f, 1.0f}));
  EXPECT_EQ(root.scale, (std::array<float, 3>{1.0f, 1.0f, 1.0f}));
  std::vector<HkxQsTransform> pose(1);
  pose[0].translation = {0.0f, 1.0f, 0.0f};
  pose[0].rotation = {0.0f, 0.0f, 0.0f, 1.0f};
  const auto placed = place_pose(pose, invalid, 2.0f);
  ASSERT_EQ(placed.size(), 1u);
  EXPECT_EQ(placed[0].translation, pose[0].translation);
  EXPECT_EQ(placed[0].rotation, pose[0].rotation);
}

}  // namespace test_hkx_motion_preview_suite

namespace test_hkx_spline_rotation_suite {

using fo4::hkx::HkxAnimation;
using fo4::hkx::HkxPackfile;
using fo4::hkx::HkxStatus;
using fo4::hkx::read_animation;
using namespace fo4::test::hkx;

TEST(HkxAnimation, DecodesAThreeComponentQuaternionAtTwentyFourBits) {
  // Detects the 24-bit format read at the 40-bit width, which must consume three bytes per control point.
  const auto bytes = spline_rotation_packfile(3, 1);
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimation animation;
  ASSERT_EQ(read_animation(packfile, animation), HkxStatus::Ok);

  ASSERT_EQ(animation.tracks.size(), 1u);
  ASSERT_EQ(animation.tracks[0].rotations.size(), 2u);
  for (const std::array<float, 4>& rotation : animation.tracks[0].rotations) {
    EXPECT_NEAR(rotation[0], 0.0f, 1e-6f);
    EXPECT_NEAR(rotation[1], 1.0f, 1e-6f);
    EXPECT_NEAR(rotation[2], 0.0f, 1e-6f);
    EXPECT_NEAR(rotation[3], 0.0f, 1e-6f);
  }
  EXPECT_TRUE(animation.tracks[0].rotation_animated);
}

TEST(HkxAnimation, DecodesAThreeComponentQuaternionAtFortyBitsAroundTheFieldCentre) {
  // Detects 40-bit fields centred on 2049 instead of 2047, which biased every decoded component by about -0.0007.
  const auto bytes = spline_rotation_packfile(1, 1);
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimation animation;
  ASSERT_EQ(read_animation(packfile, animation), HkxStatus::Ok);

  ASSERT_EQ(animation.tracks.size(), 1u);
  ASSERT_EQ(animation.tracks[0].rotations.size(), 2u);
  for (const std::array<float, 4>& rotation : animation.tracks[0].rotations) {
    EXPECT_NEAR(rotation[0], 0.0f, 1e-6f);
    EXPECT_NEAR(rotation[1], 0.0f, 1e-6f);
    EXPECT_NEAR(rotation[2], 0.0f, 1e-6f);
    EXPECT_NEAR(rotation[3], 1.0f, 1e-6f);
  }
}

TEST(HkxAnimation, DecodesAFourNibbleQuaternionAtSixteenBits) {
  // Detects the 16-bit format read at the 40-bit width, which must consume two bytes per control point.
  const auto bytes = spline_rotation_packfile(4, 1);
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimation animation;
  ASSERT_EQ(read_animation(packfile, animation), HkxStatus::Ok);

  ASSERT_EQ(animation.tracks.size(), 1u);
  ASSERT_EQ(animation.tracks[0].rotations.size(), 2u);
  for (const std::array<float, 4>& rotation : animation.tracks[0].rotations) {
    EXPECT_NEAR(rotation[0], 1.0f, 1e-6f);
    EXPECT_NEAR(rotation[1], 0.0f, 1e-6f);
    EXPECT_NEAR(rotation[2], 0.0f, 1e-6f);
    EXPECT_NEAR(rotation[3], 0.0f, 1e-6f);
  }
}

TEST(HkxAnimation, ASplineRotationQuantisationOutsideTheSixFormatsIsRejected) {
  // Detects an unknown format decoded at the 40-bit width instead of refused: the width must be known.
  const auto bytes = spline_rotation_packfile(6, 1);
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimation animation;
  EXPECT_EQ(read_animation(packfile, animation), HkxStatus::BadSection);
}

TEST(HkxAnimation, ASplineDegreeAboveThreeIsRejected) {
  // Detects a knot table accepted at a degree Havok never writes: the degree must stay at or below three.
  const auto bytes = spline_rotation_packfile(3, 4);
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimation animation;
  EXPECT_EQ(read_animation(packfile, animation), HkxStatus::BadSection);
}

TEST(HkxAnimation, ASplineRotationKnotsThatDescendAreBadSection) {
  // Requires nondecreasing knots, so a descending rotation channel must be refused.
  const auto bytes = spline_rotation_packfile(3, 1, true);
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimation animation;
  EXPECT_EQ(read_animation(packfile, animation), HkxStatus::BadSection);
  EXPECT_TRUE(animation.tracks.empty());
}

TEST(HkxAnimation, ASplineDegreeAboveItsItemCountIsBadSection) {
  // Requires degree + 1 control points, so a degree-2 rotation over two points must be refused.
  const auto bytes = spline_rotation_packfile(3, 2);
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimation animation;
  EXPECT_EQ(read_animation(packfile, animation), HkxStatus::BadSection);
  EXPECT_TRUE(animation.tracks.empty());
}

TEST(HkxAnimation, ASplineQuaternionWithHugeComponentsNormalisesToAUnitQuaternion) {
  // Requires the squared length in double, so components near 2e20 must not overflow to a zero quaternion.
  const auto bytes = spline_static_rotation_packfile({2e20f, 0.0f, 0.0f, 2e20f});
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimation animation;
  ASSERT_EQ(read_animation(packfile, animation), HkxStatus::Ok);

  ASSERT_EQ(animation.tracks.size(), 1u);
  ASSERT_EQ(animation.tracks[0].rotations.size(), 2u);
  EXPECT_NEAR(animation.tracks[0].rotations[0][0], 0.70710678f, 1e-6f);
  EXPECT_NEAR(animation.tracks[0].rotations[0][3], 0.70710678f, 1e-6f);
}

TEST(HkxAnimation, ASplineQuaternionWithTinyComponentsNormalisesToAUnitQuaternion) {
  // Requires the squared length in double, so components near 1e-30 must not underflow to the identity.
  const auto bytes = spline_static_rotation_packfile({1e-30f, 0.0f, 0.0f, 1e-30f});
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimation animation;
  ASSERT_EQ(read_animation(packfile, animation), HkxStatus::Ok);

  ASSERT_EQ(animation.tracks.size(), 1u);
  ASSERT_EQ(animation.tracks[0].rotations.size(), 2u);
  EXPECT_NEAR(animation.tracks[0].rotations[0][0], 0.70710678f, 1e-6f);
  EXPECT_NEAR(animation.tracks[0].rotations[0][3], 0.70710678f, 1e-6f);
}

TEST(HkxAnimation, ASplineZeroQuaternionIsBadSection) {
  // Requires a zero-length quaternion to be refused rather than replaced by identity.
  const auto bytes = spline_static_rotation_packfile({0.0f, 0.0f, 0.0f, 0.0f});
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimation animation;
  EXPECT_EQ(read_animation(packfile, animation), HkxStatus::BadSection);
  EXPECT_TRUE(animation.tracks.empty());
}

}  // namespace test_hkx_spline_rotation_suite
