#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/motion_preview.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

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
