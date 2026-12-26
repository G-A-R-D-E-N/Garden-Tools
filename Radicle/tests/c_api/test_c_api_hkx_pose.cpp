#include "c_api_test_common.hpp"
#include "fo4/c_api_hkx.h"
#include "fo4/c_api_hkx_plain.h"
#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/layout.hpp"
#include "hknp_test_support.hpp"
#include "hkx_animation_fixture.hpp"
#include "hkx_clip_fixture.hpp"
#include "hkx_test_fixture.hpp"
#include <algorithm>
#include <cmath>
#include <optional>

namespace part_test_c_api_hkx_pose {
using namespace fo4::test::hkx;

namespace {

struct HkxDeleter {
  void operator()(radicle_hkx* hkx) const { radicle_hkx_destroy(hkx); }
};
using HkxHandle = std::unique_ptr<radicle_hkx, HkxDeleter>;

HkxHandle open(const std::vector<std::byte>& bytes) {
  radicle_hkx* raw = nullptr;
  EXPECT_EQ(radicle_hkx_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &raw), RADICLE_STATUS_OK);
  return HkxHandle(raw);
}

std::vector<float> take_floats(float* values, size_t count) {
  std::vector<float> result;
  if (values) result.assign(values, values + count);
  radicle_free_floats(values);
  return result;
}

std::vector<std::byte> rename_original_skeleton(std::vector<std::byte> bytes) {
  const std::vector<std::byte> from{std::byte{'R'}, std::byte{'i'}, std::byte{'g'}, std::byte{0}};
  const std::vector<std::byte> to{std::byte{'N'}, std::byte{'o'}, std::byte{'g'}, std::byte{0}};
  auto at = bytes.begin();
  while ((at = std::search(at, bytes.end(), from.begin(), from.end())) != bytes.end()) {
    std::copy(to.begin(), to.end(), at);
    at += static_cast<std::ptrdiff_t>(to.size());
  }
  return bytes;
}

void expect_near(const std::vector<float>& actual, const std::vector<float>& expected) {
  ASSERT_EQ(actual.size(), expected.size());
  for (size_t i = 0; i < expected.size(); ++i) EXPECT_NEAR(actual[i], expected[i], 1e-5f) << i;
}

HkxHandle motion_handle() {
  MotionSpec spec;
  spec.duration = 2.0f;
  spec.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 5.0f, 0.5f}, {3.0f, 4.0f, 5.0f, 1.0f}};
  return open(motion_packfile(spec));
}

}  // namespace

TEST(CApiHkxPose, LocalPoseBlendsTheFramesAroundTheTimeAndKeepsTheRestPoseForUntrackedBones) {
  const auto skeleton = open(clip_packfile(true));
  const auto clip = open(clip_packfile(false));
  float* values = nullptr;
  size_t count = 0;
  radicle_hkx_clip_pose_info info{};
  ASSERT_EQ(radicle_hkx_clip_pose_at(skeleton.get(), clip.get(), 0.5f, 0, &values, &count, &info), RADICLE_STATUS_OK);
  const auto pose = take_floats(values, count);
  ASSERT_EQ(pose.size(), 30u);
  EXPECT_FLOAT_EQ(info.duration, 1.0f);
  EXPECT_EQ(info.frame_count, 2u);
  expect_near({pose.begin(), pose.begin() + 10}, {0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f});
  expect_near({pose.begin() + 10, pose.begin() + 20}, {2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f});
  expect_near({pose.begin() + 20, pose.begin() + 23}, {100.5f, 1.0f, 0.0f});
  expect_near({pose.begin() + 27, pose.begin() + 30}, {2.0f, 2.0f, 2.0f});
}

TEST(CApiHkxPose, ModelSpacePoseComposesTheParentChain) {
  const auto skeleton = open(clip_packfile(true));
  const auto clip = open(clip_packfile(false));
  float* values = nullptr;
  size_t count = 0;
  radicle_hkx_clip_pose_info info{};
  ASSERT_EQ(radicle_hkx_clip_pose_at(skeleton.get(), clip.get(), 0.5f, 1, &values, &count, &info), RADICLE_STATUS_OK);
  const auto pose = take_floats(values, count);
  ASSERT_EQ(pose.size(), 30u);
  expect_near({pose.begin() + 10, pose.begin() + 13}, {2.5f, 0.0f, 0.0f});
  expect_near({pose.begin() + 20, pose.begin() + 23}, {103.0f, 1.0f, 0.0f});
}

TEST(CApiHkxPose, ATimeBeyondTheClipClampsToTheLastFrame) {
  const auto skeleton = open(clip_packfile(true));
  const auto clip = open(clip_packfile(false));
  float* values = nullptr;
  size_t count = 0;
  radicle_hkx_clip_pose_info info{};
  ASSERT_EQ(radicle_hkx_clip_pose_at(skeleton.get(), clip.get(), 50.0f, 0, &values, &count, &info), RADICLE_STATUS_OK);
  const auto pose = take_floats(values, count);
  expect_near({pose.begin(), pose.begin() + 3}, {1.0f, 0.0f, 0.0f});
}

TEST(CApiHkxPose, BadArgumentsAndMissingPartsAreRefused) {
  const auto skeleton = open(clip_packfile(true));
  const auto clip = open(clip_packfile(false));
  float* values = nullptr;
  size_t count = 0;
  radicle_hkx_clip_pose_info info{};
  EXPECT_EQ(radicle_hkx_clip_pose_at(skeleton.get(), clip.get(), -1.0f, 0, &values, &count, &info),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_clip_pose_at(skeleton.get(), clip.get(), NAN, 0, &values, &count, &info),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_clip_pose_at(skeleton.get(), clip.get(), 0.0f, 2, &values, &count, &info),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_clip_pose_at(skeleton.get(), clip.get(), 0.0f, 0, nullptr, &count, &info),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_clip_pose_at(clip.get(), clip.get(), 0.0f, 0, &values, &count, &info), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(values, nullptr);
  EXPECT_EQ(count, 0u);
}

TEST(CApiHkxPose, SkeletonMatchComparesTheBindingNameIgnoringCase) {
  const auto skeleton = open(clip_packfile(true));
  const auto clip = open(clip_packfile(false));
  int32_t match = -1;
  ASSERT_EQ(radicle_hkx_clip_skeleton_match(skeleton.get(), clip.get(), &match), RADICLE_STATUS_OK);
  EXPECT_EQ(match, 1);

  const auto other = open(rename_original_skeleton(clip_packfile(false)));
  ASSERT_EQ(radicle_hkx_clip_skeleton_match(skeleton.get(), other.get(), &match), RADICLE_STATUS_OK);
  EXPECT_EQ(match, 2);

  EXPECT_EQ(radicle_hkx_clip_skeleton_match(skeleton.get(), clip.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_clip_skeleton_match(clip.get(), clip.get(), &match), RADICLE_STATUS_NOT_FOUND);
}

TEST(CApiHkxPose, BoneMotionReportsTheTrackTranslationAndItsSamples) {
  const auto skeleton = open(clip_packfile(true));
  const auto clip = open(clip_packfile(false));
  radicle_hkx_bone_motion_info info{};
  float* samples = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_bone_motion_read(skeleton.get(), clip.get(), 0, 10, &info, &samples, &count), RADICLE_STATUS_OK);
  expect_near(take_floats(samples, count), {0.0f, 0, 0, 0, 0, 0, 0, 1.0f, 1, 0, 0, 1, 0, 0});
  EXPECT_EQ(info.bone, 0);
  EXPECT_EQ(info.track, 0u);
  EXPECT_EQ(info.frame_count, 2u);
  EXPECT_FLOAT_EQ(info.duration, 1.0f);
  EXPECT_FLOAT_EQ(info.frame_duration, 1.0f);
  EXPECT_FLOAT_EQ(info.total[0], 1.0f);
  EXPECT_FLOAT_EQ(info.distance, 1.0f);
  EXPECT_FLOAT_EQ(info.velocity[0], 1.0f);
  EXPECT_EQ(info.loops, 0);
  EXPECT_FLOAT_EQ(info.loop_gap, 1.0f);

  ASSERT_EQ(radicle_hkx_bone_motion_read(skeleton.get(), clip.get(), 0, 1, &info, &samples, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_floats(samples, count).size(), 7u);
  EXPECT_EQ(info.frame_count, 2u);
}

TEST(CApiHkxPose, BoneMotionRefusesAnUntrackedBoneAndAnOutOfRangeBone) {
  const auto skeleton = open(clip_packfile(true));
  const auto clip = open(clip_packfile(false));
  radicle_hkx_bone_motion_info info{};
  float* samples = nullptr;
  size_t count = 0;
  EXPECT_EQ(radicle_hkx_bone_motion_read(skeleton.get(), clip.get(), 1, 10, &info, &samples, &count),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_hkx_bone_motion_read(skeleton.get(), clip.get(), 3, 10, &info, &samples, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_bone_motion_read(skeleton.get(), clip.get(), -1, 10, &info, &samples, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(samples, nullptr);
}

TEST(CApiHkxPose, MotionQueryHonoursTimeAndLoop) {
  const auto hkx = motion_handle();
  radicle_hkx_motion_query_info info{};
  ASSERT_EQ(radicle_hkx_motion_query(hkx.get(), 1.0f, 0, &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.kind, 1);
  EXPECT_EQ(info.previewable, 1);
  EXPECT_EQ(info.sample_count, 3u);
  expect_near({info.origin, info.origin + 4}, {0, 0, 0, 0});
  expect_near({info.at, info.at + 4}, {3, 0, 5, 0.5f});
  expect_near({info.net_translation, info.net_translation + 3}, {3, 4, 5});
  EXPECT_FLOAT_EQ(info.net_turn_radians, 1.0f);
  EXPECT_FLOAT_EQ(info.mean_planar_speed, 3.5f);

  ASSERT_EQ(radicle_hkx_motion_query(hkx.get(), 3.0f, 0, &info), RADICLE_STATUS_OK);
  expect_near({info.at, info.at + 4}, {3, 4, 5, 1});
  ASSERT_EQ(radicle_hkx_motion_query(hkx.get(), 3.0f, 1, &info), RADICLE_STATUS_OK);
  expect_near({info.at, info.at + 4}, {3, 0, 5, 0.5f});
}

TEST(CApiHkxPose, MotionQueryKeepsAHugeYawInterpolationFinite) {
  MotionSpec spec;
  spec.duration = 2.0f;
  spec.samples = {{0.0f, 0.0f, 0.0f, -3e38f}, {0.0f, 0.0f, 0.0f, 3e38f}};
  const auto hkx = open(motion_packfile(spec));
  radicle_hkx_motion_query_info info{};
  ASSERT_EQ(radicle_hkx_motion_query(hkx.get(), 0.0f, 0, &info), RADICLE_STATUS_OK);
  ASSERT_EQ(info.previewable, 1);
  EXPECT_FLOAT_EQ(info.origin[3], -3e38f);
  EXPECT_EQ(info.net_turn_radians, 0.0f);
  EXPECT_EQ(info.mean_turn_rate, 0.0f);
}

TEST(CApiHkxPose, LoopingAHugeDurationWrapsWithoutOverflow) {
  MotionSpec spec;
  spec.duration = 3e38f;
  spec.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 5.0f, 0.5f}, {3.0f, 4.0f, 5.0f, 1.0f}};
  const auto hkx = open(motion_packfile(spec));
  radicle_hkx_motion_query_info info{};
  ASSERT_EQ(radicle_hkx_motion_query(hkx.get(), 2e38f, 1, &info), RADICLE_STATUS_OK);
  expect_near({info.at, info.at + 4}, {3.0f, 4.0f / 3.0f, 5.0f, 2.0f / 3.0f});
}

TEST(CApiHkxPose, MotionQueryOnAClipWithoutMotionIsNotPreviewable) {
  const auto hkx = open(motion_packfile(std::nullopt));
  radicle_hkx_motion_query_info info{};
  ASSERT_EQ(radicle_hkx_motion_query(hkx.get(), 0.0f, 0, &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.kind, 0);
  EXPECT_EQ(info.previewable, 0);
  EXPECT_EQ(info.sample_count, 0u);
  expect_near({info.at, info.at + 4}, {0, 0, 0, 0});

  EXPECT_EQ(radicle_hkx_motion_query(hkx.get(), -1.0f, 0, &info), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_motion_query(hkx.get(), 0.0f, 2, &info), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_motion_query(hkx.get(), 0.0f, 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiHkxPose, MotionPathPointsAndSecondMarksFollowTheSamples) {
  const auto hkx = motion_handle();
  float* values = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_motion_path_points(hkx.get(), 2, &values, &count), RADICLE_STATUS_OK);
  expect_near(take_floats(values, count), {0, 0, 0, 0, 3, 4, 5, 1});
  ASSERT_EQ(radicle_hkx_motion_path_points(hkx.get(), 0, &values, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
  ASSERT_EQ(radicle_hkx_motion_second_marks(hkx.get(), &values, &count), RADICLE_STATUS_OK);
  expect_near(take_floats(values, count), {0, 0, 0, 0, 3, 0, 5, 0.5f, 3, 4, 5, 1});

  const auto none = open(motion_packfile(std::nullopt));
  ASSERT_EQ(radicle_hkx_motion_second_marks(none.get(), &values, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
}

}  // namespace part_test_c_api_hkx_pose
