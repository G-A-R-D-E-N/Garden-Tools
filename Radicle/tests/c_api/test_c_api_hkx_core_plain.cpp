#include "c_api_test_common.hpp"
#include "fo4/c_api_hkx.h"
#include "fo4/c_api_hkx_plain.h"
#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/layout.hpp"
#include "hknp_test_support.hpp"
#include "hkx_animation_fixture.hpp"
#include "hkx_clip_fixture.hpp"
#include "hkx_test_fixture.hpp"
#include "temp_data_dir.hpp"
#include <cmath>
#include <optional>

namespace part_test_c_api_hkx {
using namespace fo4::test::hkx;

namespace {

struct HkxDeleter {
  void operator()(radicle_hkx* hkx) const { radicle_hkx_destroy(hkx); }
};
using HkxHandle = std::unique_ptr<radicle_hkx, HkxDeleter>;

HkxHandle open(const std::vector<std::byte>& bytes) {
  radicle_hkx* raw = nullptr;
  EXPECT_EQ(radicle_hkx_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &raw),
            RADICLE_STATUS_OK);
  return HkxHandle(raw);
}

std::string take_text(uint8_t* bytes, size_t size) {
  if (!bytes) return {};
  std::string text(reinterpret_cast<const char*>(bytes), size);
  radicle_free_bytes(bytes);
  return text;
}

std::vector<float> take_floats(float* values, size_t count) {
  std::vector<float> result;
  if (values) result.assign(values, values + count);
  radicle_free_floats(values);
  return result;
}

std::vector<std::int16_t> take_indices(int16_t* values, size_t count) {
  std::vector<std::int16_t> result;
  if (values) result.assign(values, values + count);
  radicle_hkx_free_indices(values);
  return result;
}

}  // namespace

TEST(CApiHkx, SkeletonBonesParentsAndPoseDecodeThroughTheCAbi) {
  const auto hkx = open(clip_packfile(true));
  ASSERT_TRUE(hkx);
  uint8_t* name = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_hkx_skeleton_name(hkx.get(), &name, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(name, size), "Rig");
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_skeleton_bone_count(hkx.get(), &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 3u);

  const char* const expected_names[] = {"Root", "Spine", "Head"};
  const int16_t expected_parents[] = {-1, 0, 1};
  for (size_t bone = 0; bone < count; ++bone) {
    ASSERT_EQ(radicle_hkx_skeleton_bone_name(hkx.get(), bone, &name, &size), RADICLE_STATUS_OK);
    EXPECT_EQ(take_text(name, size), expected_names[bone]);
    int16_t parent = 99;
    ASSERT_EQ(radicle_hkx_skeleton_bone_parent(hkx.get(), bone, &parent), RADICLE_STATUS_OK);
    EXPECT_EQ(parent, expected_parents[bone]);
    radicle_hkx_qs_transform pose{};
    ASSERT_EQ(radicle_hkx_skeleton_bone_pose(hkx.get(), bone, &pose), RADICLE_STATUS_OK);
    EXPECT_FLOAT_EQ(pose.translation[0], static_cast<float>(bone + 1));
    EXPECT_FLOAT_EQ(pose.translation[1], 0.0f);
    EXPECT_FLOAT_EQ(pose.rotation[0], 0.0f);
    EXPECT_FLOAT_EQ(pose.rotation[3], 1.0f);
    EXPECT_FLOAT_EQ(pose.scale[2], 1.0f);
  }

  // Regression: the ABI must expose partitions and float slots, or FO4IDE cannot name them.
  int32_t locked = -1;
  ASSERT_EQ(radicle_hkx_skeleton_bone_lock_translation(hkx.get(), 1, &locked), RADICLE_STATUS_OK);
  EXPECT_EQ(locked, 1);
  ASSERT_EQ(radicle_hkx_skeleton_bone_lock_translation(hkx.get(), 0, &locked), RADICLE_STATUS_OK);
  EXPECT_EQ(locked, 0);

  float* floats = nullptr;
  size_t floats_count = 0;
  ASSERT_EQ(radicle_hkx_skeleton_reference_floats(hkx.get(), &floats, &floats_count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_floats(floats, floats_count), (std::vector<float>{0.5f, 1.25f}));

  size_t slots = 0;
  ASSERT_EQ(radicle_hkx_skeleton_float_slot_count(hkx.get(), &slots), RADICLE_STATUS_OK);
  ASSERT_EQ(slots, 2u);
  int32_t named = -1;
  ASSERT_EQ(radicle_hkx_skeleton_float_slot(hkx.get(), 0, &named, &name, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(named, 1);
  EXPECT_EQ(take_text(name, size), "speed");
  ASSERT_EQ(radicle_hkx_skeleton_float_slot(hkx.get(), 1, &named, &name, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(named, 0);
  EXPECT_EQ(name, nullptr);

  size_t frames = 0;
  ASSERT_EQ(radicle_hkx_skeleton_local_frame_count(hkx.get(), &frames), RADICLE_STATUS_OK);
  ASSERT_EQ(frames, 1u);
  int16_t frame_bone = -2;
  int32_t has_frame = -1;
  ASSERT_EQ(radicle_hkx_skeleton_local_frame(hkx.get(), 0, &frame_bone, &has_frame), RADICLE_STATUS_OK);
  EXPECT_EQ(frame_bone, 2);
  EXPECT_EQ(has_frame, 1);

  size_t partitions = 0;
  ASSERT_EQ(radicle_hkx_skeleton_partition_count(hkx.get(), &partitions), RADICLE_STATUS_OK);
  ASSERT_EQ(partitions, 1u);
  int16_t start_bone = -1;
  int16_t bone_count = -1;
  ASSERT_EQ(radicle_hkx_skeleton_partition(hkx.get(), 0, &named, &name, &size, &start_bone, &bone_count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(named, 1);
  EXPECT_EQ(take_text(name, size), "upper");
  EXPECT_EQ(start_bone, 1);
  EXPECT_EQ(bone_count, 2);
}

TEST(CApiHkx, LosslessAnimationReportsKindThreeAndItsDecodedTracks) {
  // Constraint: detects a kind that missed the Radicle enum and a track read through the ABI at the wrong stride.
  const auto hkx = open(lossless_packfile());
  ASSERT_TRUE(hkx);
  radicle_hkx_animation_header header{};
  ASSERT_EQ(radicle_hkx_read_animation_header(hkx.get(), &header), RADICLE_STATUS_OK);
  EXPECT_EQ(header.kind, 3);
  EXPECT_EQ(header.frame_count, 3u);
  EXPECT_EQ(header.track_count, 2u);
  EXPECT_FLOAT_EQ(header.duration, 2.0f);
  EXPECT_EQ(header.annotation_track_count, 1u);

  float* values = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_animation_track_translations(hkx.get(), 1, &values, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_floats(values, count), (std::vector<float>{5, 0, 0, 15, 0, 0, 25, 0, 0}));

  radicle_hkx_track_flags flags{};
  ASSERT_EQ(radicle_hkx_animation_track_flags(hkx.get(), 1, &flags), RADICLE_STATUS_OK);
  EXPECT_EQ(flags.translation_animated[0], 1);
  EXPECT_EQ(flags.translation_animated[1], 0);
  EXPECT_EQ(flags.rotation_animated, 1);
  EXPECT_EQ(flags.scale_animated[0], 0);
}

TEST(CApiHkx, AnimationHeaderTracksAndFloatsDecodeThroughTheCAbi) {
  const auto hkx = open(clip_packfile(true));
  ASSERT_TRUE(hkx);
  radicle_hkx_animation_header header{};
  ASSERT_EQ(radicle_hkx_read_animation_header(hkx.get(), &header), RADICLE_STATUS_OK);
  EXPECT_EQ(header.kind, 0);
  EXPECT_EQ(header.type, 1);
  EXPECT_FLOAT_EQ(header.duration, 1.0f);
  EXPECT_EQ(header.frame_count, 2u);
  EXPECT_FLOAT_EQ(header.frame_duration, 1.0f);
  EXPECT_EQ(header.float_track_count, 1);
  EXPECT_EQ(header.block_count, 1u);
  EXPECT_EQ(header.block_max_frames_per_block, 2u);
  EXPECT_FLOAT_EQ(header.block_duration, 1.0f);
  EXPECT_EQ(header.track_count, 2u);
  EXPECT_EQ(header.annotation_track_count, 1u);

  uint8_t* name = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_hkx_animation_class_name(hkx.get(), &name, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(name, size), "hkaInterleavedUncompressedAnimation");

  float* values = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_animation_track_translations(hkx.get(), 1, &values, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_floats(values, count), (std::vector<float>{100, 1, 0, 101, 1, 0}));
  ASSERT_EQ(radicle_hkx_animation_track_translations(hkx.get(), 0, &values, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_floats(values, count), (std::vector<float>{0, 0, 0, 1, 0, 0}));
  ASSERT_EQ(radicle_hkx_animation_track_rotations(hkx.get(), 1, &values, &count), RADICLE_STATUS_OK);
  const auto q = turn();
  EXPECT_EQ(take_floats(values, count), (std::vector<float>{0, 0, 0, 1, q[0], q[1], q[2], q[3]}));
  ASSERT_EQ(radicle_hkx_animation_track_rotations(hkx.get(), 0, &values, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_floats(values, count), (std::vector<float>{0, 0, 0, 1, 0, 0, 0, 1}));
  ASSERT_EQ(radicle_hkx_animation_track_scales(hkx.get(), 1, &values, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_floats(values, count), (std::vector<float>{2, 2, 2, 2, 2, 2}));
  ASSERT_EQ(radicle_hkx_animation_track_scales(hkx.get(), 0, &values, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_floats(values, count), (std::vector<float>{1, 1, 1, 1, 1, 1}));

  radicle_hkx_track_flags flags{};
  ASSERT_EQ(radicle_hkx_animation_track_flags(hkx.get(), 0, &flags), RADICLE_STATUS_OK);
  for (size_t axis = 0; axis < 3; ++axis) {
    EXPECT_EQ(flags.translation_animated[axis], 1);
    EXPECT_EQ(flags.scale_animated[axis], 1);
  }
  EXPECT_EQ(flags.rotation_animated, 1);

  ASSERT_EQ(radicle_hkx_animation_float_tracks(hkx.get(), &values, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_floats(values, count), (std::vector<float>{5.5f, 6.5f}));
}

TEST(CApiHkx, AnnotationTrackNameTimesAndTextDecodeThroughTheCAbi) {
  const auto hkx = open(clip_packfile(true));
  ASSERT_TRUE(hkx);
  uint8_t* name = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_hkx_animation_annotation_track_name(hkx.get(), 0, &name, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(name, size), "Root");
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_animation_annotation_count(hkx.get(), 0, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 2u);
  float time = -1.0f;
  ASSERT_EQ(radicle_hkx_animation_annotation_time(hkx.get(), 0, 0, &time), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(time, 0.25f);
  ASSERT_EQ(radicle_hkx_animation_annotation_text(hkx.get(), 0, 0, &name, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(name, size), "start");
  ASSERT_EQ(radicle_hkx_animation_annotation_time(hkx.get(), 0, 1, &time), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(time, 0.75f);
  ASSERT_EQ(radicle_hkx_animation_annotation_text(hkx.get(), 0, 1, &name, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(name, size), "end");
}

TEST(CApiHkx, BindingNamesTheSkeletonTheAnimationAndTheThreeIndexArrays) {
  const auto hkx = open(clip_packfile(true));
  ASSERT_TRUE(hkx);
  radicle_hkx_binding_header header{};
  ASSERT_EQ(radicle_hkx_read_binding_header(hkx.get(), &header), RADICLE_STATUS_OK);
  EXPECT_EQ(header.has_animation_offset, 1);
  const size_t expected_offset =
      fo4::hkx::find_layout("hkaSkeleton")->size + fo4::hkx::find_layout("hkaAnimationBinding")->size;
  EXPECT_EQ(header.animation_offset, expected_offset);
  EXPECT_EQ(header.blend_hint, 1);

  uint8_t* name = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_hkx_binding_original_skeleton_name(hkx.get(), &name, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(name, size), "Rig");

  int16_t* values = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_binding_transform_track_to_bone(hkx.get(), &values, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_indices(values, count), (std::vector<std::int16_t>{0, 2}));
  ASSERT_EQ(radicle_hkx_binding_float_track_to_float_slot(hkx.get(), &values, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_indices(values, count), (std::vector<std::int16_t>{0}));
  ASSERT_EQ(radicle_hkx_binding_partitions(hkx.get(), &values, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_indices(values, count), (std::vector<std::int16_t>{5, 6}));
}

TEST(CApiHkx, ABindingWithNoAnimationPointerReportsNoAnimationOffset) {
  const auto hkx = open(clip_packfile(true, {-1, 0, 1}, false));
  ASSERT_TRUE(hkx);
  radicle_hkx_binding_header header{};
  header.has_animation_offset = 7;
  header.animation_offset = 7;
  ASSERT_EQ(radicle_hkx_read_binding_header(hkx.get(), &header), RADICLE_STATUS_OK);
  EXPECT_EQ(header.has_animation_offset, 0);
  EXPECT_EQ(header.animation_offset, 0u);
  EXPECT_EQ(header.blend_hint, 1);
}

TEST(CApiHkx, APackfileWithoutASkeletonAnswersNotFoundForItAndStillDecodesTheClip) {
  const auto hkx = open(clip_packfile(false));
  ASSERT_TRUE(hkx);
  uint8_t* name = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_hkx_skeleton_name(hkx.get(), &name, &size), RADICLE_STATUS_NOT_FOUND);
  size_t count = 0;
  EXPECT_EQ(radicle_hkx_skeleton_bone_count(hkx.get(), &count), RADICLE_STATUS_NOT_FOUND);
  radicle_hkx_qs_transform pose{};
  EXPECT_EQ(radicle_hkx_skeleton_bone_pose(hkx.get(), 0, &pose), RADICLE_STATUS_NOT_FOUND);
  radicle_hkx_animation_header header{};
  EXPECT_EQ(radicle_hkx_read_animation_header(hkx.get(), &header), RADICLE_STATUS_OK);
  EXPECT_EQ(header.track_count, 2u);
}

TEST(CApiHkx, APackfileWithNoSkeletonAnimationOrBindingAnswersNotFoundForEveryRead) {
  const auto bytes = single_object_packfile("hkRootLevelContainer", signature_of("hkRootLevelContainer"),
                                            filled(32, std::byte{0}), {});
  const auto hkx = open(bytes);
  ASSERT_TRUE(hkx);
  size_t count = 0;
  EXPECT_EQ(radicle_hkx_skeleton_bone_count(hkx.get(), &count), RADICLE_STATUS_NOT_FOUND);
  radicle_hkx_animation_header animation{};
  EXPECT_EQ(radicle_hkx_read_animation_header(hkx.get(), &animation), RADICLE_STATUS_NOT_FOUND);
  float* values = nullptr;
  EXPECT_EQ(radicle_hkx_animation_float_tracks(hkx.get(), &values, &count), RADICLE_STATUS_NOT_FOUND);
  radicle_hkx_binding_header binding{};
  EXPECT_EQ(radicle_hkx_read_binding_header(hkx.get(), &binding), RADICLE_STATUS_NOT_FOUND);
}

TEST(CApiHkx, ADamagedSkeletonIsAParseErrorWhileTheClipAndBindingStillRead) {
  const auto hkx = open(clip_packfile(true, {-1, 0, 7}));
  ASSERT_TRUE(hkx);
  size_t count = 0;
  EXPECT_EQ(radicle_hkx_skeleton_bone_count(hkx.get(), &count), RADICLE_STATUS_PARSE_ERROR);
  radicle_hkx_animation_header header{};
  EXPECT_EQ(radicle_hkx_read_animation_header(hkx.get(), &header), RADICLE_STATUS_OK);
  radicle_hkx_binding_header binding{};
  EXPECT_EQ(radicle_hkx_read_binding_header(hkx.get(), &binding), RADICLE_STATUS_OK);
}

TEST(CApiHkx, OutOfRangeIndicesAndMissingArgumentsAreInvalidArgument) {
  const auto hkx = open(clip_packfile(true));
  ASSERT_TRUE(hkx);
  uint8_t* name = nullptr;
  size_t size = 0;
  int16_t parent = 0;
  radicle_hkx_qs_transform pose{};
  EXPECT_EQ(radicle_hkx_skeleton_bone_name(hkx.get(), 3, &name, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_skeleton_bone_parent(hkx.get(), 3, &parent), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_skeleton_bone_pose(hkx.get(), 3, &pose), RADICLE_STATUS_INVALID_ARGUMENT);
  float* values = nullptr;
  size_t count = 0;
  EXPECT_EQ(radicle_hkx_animation_track_translations(hkx.get(), 2, &values, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_hkx_track_flags flags{};
  EXPECT_EQ(radicle_hkx_animation_track_flags(hkx.get(), 2, &flags), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_animation_annotation_count(hkx.get(), 1, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  float time = 0.0f;
  EXPECT_EQ(radicle_hkx_animation_annotation_time(hkx.get(), 0, 2, &time), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_animation_annotation_text(hkx.get(), 0, 2, &name, &size), RADICLE_STATUS_INVALID_ARGUMENT);

  EXPECT_EQ(radicle_hkx_skeleton_bone_count(nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_skeleton_bone_count(hkx.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_animation_track_scales(hkx.get(), 0, nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiHkx, BytesThatAreNotAPackfileFailTheReadAndLeaveTheHandleNull) {
  const std::vector<std::byte> garbage(64, std::byte{0});
  radicle_hkx* hkx = reinterpret_cast<radicle_hkx*>(1);
  EXPECT_EQ(radicle_hkx_read(reinterpret_cast<const uint8_t*>(garbage.data()), garbage.size(), &hkx),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(hkx, nullptr);
  EXPECT_EQ(radicle_hkx_read(nullptr, 0, &hkx), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_read(reinterpret_cast<const uint8_t*>(garbage.data()), 0, &hkx),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiHkx, AClipWithoutExtractedMotionReportsKindNoneWithNoSamples) {
  const auto handle = open(motion_packfile(std::nullopt));
  radicle_hkx_motion_header header{};
  ASSERT_EQ(radicle_hkx_read_motion_header(handle.get(), &header), RADICLE_STATUS_OK);
  EXPECT_EQ(header.kind, 0);
  EXPECT_EQ(header.sample_count, 0u);
}

TEST(CApiHkx, ExtractedMotionHeaderAndSamplesReachTheCallerInFileOrder) {
  MotionSpec spec;
  spec.duration = 2.0f;
  spec.samples = {{0.0f, 0.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 5.0f, 0.5f}, {3.0f, 4.0f, 5.0f, 1.0f}};
  const auto handle = open(motion_packfile(spec));
  radicle_hkx_motion_header header{};
  ASSERT_EQ(radicle_hkx_read_motion_header(handle.get(), &header), RADICLE_STATUS_OK);
  EXPECT_EQ(header.kind, 1);
  EXPECT_FLOAT_EQ(header.duration, 2.0f);
  EXPECT_FLOAT_EQ(header.up[2], 1.0f);
  EXPECT_FLOAT_EQ(header.forward[1], 1.0f);
  EXPECT_EQ(header.sample_count, 3u);
  EXPECT_FLOAT_EQ(header.net_translation[0], 3.0f);
  EXPECT_FLOAT_EQ(header.net_translation[1], 4.0f);
  EXPECT_FLOAT_EQ(header.net_translation[2], 5.0f);
  EXPECT_FLOAT_EQ(header.net_turn_radians, 1.0f);
  EXPECT_FLOAT_EQ(header.mean_planar_speed, 3.5f);
  EXPECT_FLOAT_EQ(header.mean_turn_rate, 0.5f);

  float* values = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_motion_samples(handle.get(), &values, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 12u);
  EXPECT_EQ(take_floats(values, count),
            (std::vector<float>{0, 0, 0, 0, 3, 0, 5, 0.5f, 3, 4, 5, 1}));
}

TEST(CApiHkx, ProjectAndCharacterPackfilesExposeTheirLinks) {
  const auto project = open(project_packfile({"Characters\\Baby.hkx", "Characters\\Alt.hkx"}));
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_project_character_count(project.get(), &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 2u);
  uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_hkx_project_character_name(project.get(), 0, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "Characters\\Baby.hkx");
  ASSERT_EQ(radicle_hkx_project_character_name(project.get(), 1, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "Characters\\Alt.hkx");
  EXPECT_EQ(radicle_hkx_project_character_name(project.get(), 2, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_character_behavior_name(project.get(), &bytes, &size), RADICLE_STATUS_NOT_FOUND);

  const auto character = open(character_packfile(
      "CharacterAssets\\skeleton.hkx", "Behaviors\\BabyBehavior.hkx",
      {{"Animations\\Cry.hkx", "Animations\\Laugh.hkx"}, {"Animations\\Laugh.hkx"}}));
  ASSERT_EQ(radicle_hkx_character_behavior_name(character.get(), &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "Behaviors\\BabyBehavior.hkx");
  ASSERT_EQ(radicle_hkx_character_rig_name(character.get(), &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "CharacterAssets\\skeleton.hkx");
  ASSERT_EQ(radicle_hkx_character_animation_count(character.get(), &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 2u);
  ASSERT_EQ(radicle_hkx_character_animation_name(character.get(), 0, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "Animations\\Cry.hkx");
  ASSERT_EQ(radicle_hkx_character_animation_name(character.get(), 1, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "Animations\\Laugh.hkx");
  EXPECT_EQ(radicle_hkx_character_animation_name(character.get(), 2, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_project_character_count(character.get(), &count), RADICLE_STATUS_NOT_FOUND);
}

TEST(CApiHkx, ProjectChainResolvesProjectCharacterBehaviorAndSkeleton) {
  fo4::test::TempDataDir dir;
  const auto write_file = [&](const char* rel, const std::vector<std::byte>& data) {
    const auto full = dir.path() / rel;
    std::filesystem::create_directories(full.parent_path());
    std::ofstream out(full, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  };
  write_file("Meshes/AnimObjects/Baby/Baby.hkx", project_packfile({"Characters\\Baby.hkx"}));
  write_file("Meshes/AnimObjects/Baby/Characters/Baby.hkx",
             character_packfile("CharacterAssets\\skeleton.hkx", "Behaviors\\BabyBehavior.hkx",
                                {{"Animations\\Cry.hkx"}}));
  write_file("Meshes/AnimObjects/Baby/Behaviors/BabyBehavior.hkx", clip_packfile(true));
  write_file("Meshes/AnimObjects/Baby/CharacterAssets/skeleton.hkx", clip_packfile(true));
  write_file("Meshes/AnimObjects/Baby/Animations/Cry.hkx", clip_packfile(true));
  write_file("Meshes/AnimObjects/Toy/Toy.hkx", project_packfile({"Characters\\Toy.hkx"}, {}, "Anims"));

  const std::string data_dir = dir.path().string();
  radicle_assets* assets = nullptr;
  ASSERT_EQ(radicle_assets_open(data_dir.c_str(), nullptr, 0, &assets), RADICLE_STATUS_OK);
  struct AssetsGuard {
    radicle_assets* ptr;
    ~AssetsGuard() { radicle_assets_destroy(ptr); }
  } assets_guard{assets};

  radicle_hkx_project_chain* chain = nullptr;
  ASSERT_EQ(radicle_hkx_project_chain_resolve(assets, "Meshes\\AnimObjects\\Baby\\Baby.hkx", &chain),
            RADICLE_STATUS_OK);
  struct ChainGuard {
    radicle_hkx_project_chain* ptr;
    ~ChainGuard() { radicle_hkx_project_chain_destroy(ptr); }
  } chain_guard{chain};

  uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_hkx_project_chain_root(chain, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "meshes/animobjects/baby");
  ASSERT_EQ(radicle_hkx_project_chain_animation_root(chain, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "meshes/animobjects/baby");
  radicle_hkx_project_chain* toy = nullptr;
  ASSERT_EQ(radicle_hkx_project_chain_resolve(assets, "Meshes\\AnimObjects\\Toy\\Toy.hkx", &toy), RADICLE_STATUS_OK);
  const ChainGuard toy_guard{toy};
  ASSERT_EQ(radicle_hkx_project_chain_animation_root(toy, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "meshes/animobjects/toy/anims");

  size_t link_count = 0;
  ASSERT_EQ(radicle_hkx_project_chain_link_count(chain, &link_count), RADICLE_STATUS_OK);
  ASSERT_EQ(link_count, 4u);
  radicle_hkx_chain_link_info link_info{};
  ASSERT_EQ(radicle_hkx_project_chain_link_read_info(chain, 2, &link_info), RADICLE_STATUS_OK);
  EXPECT_EQ(link_info.exists, 1);
  EXPECT_EQ(link_info.blocked, 0);
  ASSERT_EQ(radicle_hkx_project_chain_link_text(chain, 2, 0, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "behaviour");
  ASSERT_EQ(radicle_hkx_project_chain_link_text(chain, 2, 2, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "meshes/animobjects/baby/behaviors/babybehavior.hkx");
  EXPECT_EQ(radicle_hkx_project_chain_link_text(chain, 2, 9, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);

  size_t anim_count = 0;
  ASSERT_EQ(radicle_hkx_project_chain_animation_count(chain, &anim_count), RADICLE_STATUS_OK);
  ASSERT_EQ(anim_count, 1u);
  ASSERT_EQ(radicle_hkx_project_chain_animation_text(chain, 0, 2, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "meshes/animobjects/baby/animations/cry.hkx");

  size_t problems = 99;
  ASSERT_EQ(radicle_hkx_project_chain_problem_count(chain, &problems), RADICLE_STATUS_OK);
  EXPECT_EQ(problems, 0u);
}
}  // namespace part_test_c_api_hkx

namespace part_test_c_api_hkx_plain {
using namespace fo4::test::hkx;

namespace {

constexpr float kU = fo4::hkx::k_plain_units_per_metre;

struct HkxDeleter {
  void operator()(radicle_hkx* hkx) const { radicle_hkx_destroy(hkx); }
};
using HkxHandle = std::unique_ptr<radicle_hkx, HkxDeleter>;

struct ClipDeleter {
  void operator()(radicle_hkx_plain_clip* clip) const { radicle_hkx_plain_clip_destroy(clip); }
};
using ClipHandle = std::unique_ptr<radicle_hkx_plain_clip, ClipDeleter>;

struct RolesDeleter {
  void operator()(radicle_hkx_clip_roles* roles) const { radicle_hkx_clip_roles_destroy(roles); }
};
using RolesHandle = std::unique_ptr<radicle_hkx_clip_roles, RolesDeleter>;

HkxHandle open(const std::vector<std::byte>& bytes) {
  radicle_hkx* raw = nullptr;
  EXPECT_EQ(radicle_hkx_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &raw), RADICLE_STATUS_OK);
  return HkxHandle(raw);
}

std::string take_text(uint8_t* bytes, size_t size) {
  if (!bytes) return {};
  std::string text(reinterpret_cast<const char*>(bytes), size);
  radicle_free_bytes(bytes);
  return text;
}

std::vector<float> take_floats(float* values, size_t count) {
  std::vector<float> result;
  if (values) result.assign(values, values + count);
  radicle_free_floats(values);
  return result;
}

ClipHandle sample(const HkxHandle& skeleton, const HkxHandle& clip, float rate, int32_t loop = 0) {
  radicle_hkx_plain_clip* raw = nullptr;
  EXPECT_EQ(radicle_hkx_plain_clip_sample(skeleton.get(), clip.get(), rate, loop, &raw), RADICLE_STATUS_OK);
  return ClipHandle(raw);
}

void expect_near(const std::vector<float>& actual, const std::vector<float>& expected) {
  ASSERT_EQ(actual.size(), expected.size());
  for (size_t i = 0; i < expected.size(); ++i) EXPECT_NEAR(actual[i], expected[i], 1e-5f) << i;
}

}  // namespace

TEST(CApiHkxPlain, RestPoseComesBackInEngineAxesAndMetres) {
  const auto hkx = open(clip_packfile(true));
  ASSERT_TRUE(hkx);
  float* values = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_plain_skeleton_rest(hkx.get(), &values, &count), RADICLE_STATUS_OK);
  const auto rest = take_floats(values, count);
  ASSERT_EQ(rest.size(), 30u);
  expect_near({rest.begin() + 10, rest.begin() + 20}, {2.0f / kU, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f});
}

TEST(CApiHkxPlain, ASkeletonReadOnAFileWithoutOneIsNotFound) {
  const auto hkx = open(clip_packfile(false));
  ASSERT_TRUE(hkx);
  float* values = nullptr;
  size_t count = 0;
  EXPECT_EQ(radicle_hkx_plain_skeleton_rest(hkx.get(), &values, &count), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(values, nullptr);
}

TEST(CApiHkxPlain, NativeRateSamplesEveryFrameOfEveryBoundTrack) {
  const auto skeleton = open(clip_packfile(true));
  const auto clip = open(clip_packfile(false));
  ASSERT_TRUE(skeleton);
  ASSERT_TRUE(clip);
  const auto sampled = sample(skeleton, clip, 0.0f, 1);
  ASSERT_TRUE(sampled);
  radicle_hkx_plain_clip_info info{};
  ASSERT_EQ(radicle_hkx_plain_clip_read_info(sampled.get(), &info), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(info.length, 1.0f);
  EXPECT_FLOAT_EQ(info.rate, 1.0f);
  EXPECT_EQ(info.loop, 1);
  EXPECT_EQ(info.key_count, 2u);
  EXPECT_EQ(info.track_count, 2u);
  EXPECT_EQ(info.event_count, 2u);
  EXPECT_EQ(info.root_motion_kind, 0);

  int32_t bone = -1;
  ASSERT_EQ(radicle_hkx_plain_clip_track_bone(sampled.get(), 0, &bone), RADICLE_STATUS_OK);
  EXPECT_EQ(bone, 0);
  ASSERT_EQ(radicle_hkx_plain_clip_track_bone(sampled.get(), 1, &bone), RADICLE_STATUS_OK);
  EXPECT_EQ(bone, 2);

  float* values = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_plain_clip_track_translations(sampled.get(), 1, &values, &count), RADICLE_STATUS_OK);
  expect_near(take_floats(values, count), {100.0f / kU, 0.0f, -1.0f / kU, 101.0f / kU, 0.0f, -1.0f / kU});
  ASSERT_EQ(radicle_hkx_plain_clip_track_scales(sampled.get(), 1, &values, &count), RADICLE_STATUS_OK);
  expect_near(take_floats(values, count), {2, 2, 2, 2, 2, 2});
  ASSERT_EQ(radicle_hkx_plain_clip_track_rotations(sampled.get(), 1, &values, &count), RADICLE_STATUS_OK);
  const auto q = turn();
  expect_near(take_floats(values, count), {0, 0, 0, 1, q[0], q[2], -q[1], q[3]});
}

TEST(CApiHkxPlain, ATrackBoundBeyondTheSkeletonIsDroppedAndTheBoundTracksStillSample) {
  const auto skeleton = open(clip_packfile(true, {-1, 0}));
  const auto clip = open(clip_packfile(false));
  ASSERT_TRUE(skeleton);
  ASSERT_TRUE(clip);
  const auto sampled = sample(skeleton, clip, 0.0f);
  ASSERT_TRUE(sampled);
  radicle_hkx_plain_clip_info info{};
  ASSERT_EQ(radicle_hkx_plain_clip_read_info(sampled.get(), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.key_count, 2u);
  EXPECT_EQ(info.track_count, 1u);
  EXPECT_EQ(info.event_count, 2u);
  int32_t bone = -1;
  ASSERT_EQ(radicle_hkx_plain_clip_track_bone(sampled.get(), 0, &bone), RADICLE_STATUS_OK);
  EXPECT_EQ(bone, 0);
  float* values = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_plain_clip_track_translations(sampled.get(), 0, &values, &count), RADICLE_STATUS_OK);
  expect_near(take_floats(values, count), {0.0f, 0.0f, 0.0f, 1.0f / kU, 0.0f, 0.0f});
}

TEST(CApiHkxPlain, AnExplicitRateResamplesTheClip) {
  const auto skeleton = open(clip_packfile(true));
  const auto clip = open(clip_packfile(false));
  const auto sampled = sample(skeleton, clip, 4.0f);
  ASSERT_TRUE(sampled);
  radicle_hkx_plain_clip_info info{};
  ASSERT_EQ(radicle_hkx_plain_clip_read_info(sampled.get(), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.key_count, 5u);
  EXPECT_FLOAT_EQ(info.rate, 4.0f);
  EXPECT_EQ(info.loop, 0);
  float* values = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_plain_clip_track_translations(sampled.get(), 0, &values, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 15u);
  expect_near(take_floats(values, count),
              {0, 0, 0, 0.25f / kU, 0, 0, 0.5f / kU, 0, 0, 0.75f / kU, 0, 0, 1.0f / kU, 0, 0});
}

TEST(CApiHkxPlain, EventsReachTheCallerOrderedByTime) {
  const auto skeleton = open(clip_packfile(true));
  const auto clip = open(clip_packfile(false));
  const auto sampled = sample(skeleton, clip, 0.0f);
  ASSERT_TRUE(sampled);
  float time = 0.0f;
  uint8_t* name = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_hkx_plain_clip_event_time(sampled.get(), 0, &time), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(time, 0.25f);
  ASSERT_EQ(radicle_hkx_plain_clip_event_name(sampled.get(), 0, &name, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(name, size), "start");
  ASSERT_EQ(radicle_hkx_plain_clip_event_time(sampled.get(), 1, &time), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(time, 0.75f);
  ASSERT_EQ(radicle_hkx_plain_clip_event_name(sampled.get(), 1, &name, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(name, size), "end");
  EXPECT_EQ(radicle_hkx_plain_clip_event_time(sampled.get(), 2, &time), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_plain_clip_event_name(sampled.get(), 2, &name, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiHkxPlain, AClipWithoutExtractedMotionHasNoRootMotionTrack) {
  const auto skeleton = open(clip_packfile(true));
  const auto clip = open(clip_packfile(false));
  const auto sampled = sample(skeleton, clip, 0.0f);
  ASSERT_TRUE(sampled);
  float* values = nullptr;
  size_t count = 0;
  EXPECT_EQ(radicle_hkx_plain_clip_root_motion(sampled.get(), &values, &count), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(values, nullptr);
}

TEST(CApiHkxPlain, BadArgumentsAreInvalidArgumentAndLeaveTheOutputNull) {
  const auto skeleton = open(clip_packfile(true));
  const auto clip = open(clip_packfile(false));
  radicle_hkx_plain_clip* out = reinterpret_cast<radicle_hkx_plain_clip*>(0x1);
  EXPECT_EQ(radicle_hkx_plain_clip_sample(skeleton.get(), clip.get(), -1.0f, 0, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out, nullptr);
  EXPECT_EQ(radicle_hkx_plain_clip_sample(skeleton.get(), clip.get(), 241.0f, 0, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_plain_clip_sample(skeleton.get(), clip.get(), std::nanf(""), 0, &out),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_plain_clip_sample(skeleton.get(), clip.get(), 0.0f, 2, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_plain_clip_sample(skeleton.get(), clip.get(), 0.0f, 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_plain_clip_sample(nullptr, clip.get(), 0.0f, 0, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_plain_clip_sample(skeleton.get(), nullptr, 0.0f, 0, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out, nullptr);

  const auto no_skeleton = open(clip_packfile(false));
  EXPECT_EQ(radicle_hkx_plain_clip_sample(no_skeleton.get(), clip.get(), 0.0f, 0, &out), RADICLE_STATUS_NOT_FOUND);

  const auto sampled = sample(skeleton, clip, 0.0f);
  ASSERT_TRUE(sampled);
  float* values = nullptr;
  size_t count = 0;
  int32_t bone = 0;
  EXPECT_EQ(radicle_hkx_plain_clip_track_translations(sampled.get(), 2, &values, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_plain_clip_track_bone(sampled.get(), 2, &bone), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_plain_clip_track_bone(nullptr, 0, &bone), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_plain_clip_read_info(nullptr, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_plain_clip_read_info(sampled.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_hkx_plain_clip_destroy(nullptr);
}

TEST(CApiHkxPlain, ClipRolesReadFromABehaviorFileAndResolveUnderTheRootAndDirectory) {
  const auto behavior = open(clip_generator_packfile({{"WalkGen", "Animations\\1HM\\WalkForward.hkt"},
                                                      {"RunGen", "Animations\\2HM\\RunForward.hkt"}},
                                                     {1, 0}, 1.5f));
  ASSERT_TRUE(behavior);
  radicle_hkx_clip_roles* raw = nullptr;
  ASSERT_EQ(radicle_hkx_clip_roles_read(behavior.get(), "Meshes\\Actors\\Character", nullptr, &raw), RADICLE_STATUS_OK);
  RolesHandle all(raw);
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_clip_roles_count(all.get(), &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 2u);

  uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_hkx_clip_role_name(all.get(), 0, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "walk");
  ASSERT_EQ(radicle_hkx_clip_role_entry(all.get(), 0, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "meshes/actors/character/animations/1hm/walkforward.hkx");
  radicle_hkx_clip_role_info info{};
  ASSERT_EQ(radicle_hkx_clip_role_read_info(all.get(), 0, &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.loop, 1);
  EXPECT_FLOAT_EQ(info.playback_speed, 1.5f);
  ASSERT_EQ(radicle_hkx_clip_role_read_info(all.get(), 1, &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.loop, 0);
  EXPECT_EQ(radicle_hkx_clip_role_entry(all.get(), 2, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);

  ASSERT_EQ(radicle_hkx_clip_roles_read(behavior.get(), nullptr, "animations/2hm", &raw), RADICLE_STATUS_OK);
  RolesHandle filtered(raw);
  ASSERT_EQ(radicle_hkx_clip_roles_count(filtered.get(), &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 1u);
  ASSERT_EQ(radicle_hkx_clip_role_name(filtered.get(), 0, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "run");
}

TEST(CApiHkxPlain, ClipRolesOnAFileWithoutClipGeneratorsAreNotFound) {
  const auto skeleton = open(clip_packfile(true));
  radicle_hkx_clip_roles* raw = reinterpret_cast<radicle_hkx_clip_roles*>(0x1);
  EXPECT_EQ(radicle_hkx_clip_roles_read(skeleton.get(), nullptr, nullptr, &raw), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(raw, nullptr);
  EXPECT_EQ(radicle_hkx_clip_roles_read(nullptr, nullptr, nullptr, &raw), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_clip_roles_read(skeleton.get(), nullptr, nullptr, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_hkx_clip_roles_destroy(nullptr);
}
}  // namespace part_test_c_api_hkx_plain
