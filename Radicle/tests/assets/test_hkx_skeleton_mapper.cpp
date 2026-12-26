#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/hkx/skeleton.hpp"
#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/platform_layout.hpp"
#include "fo4/hkx/retarget.hpp"
#include "hkx_edit_fixture.hpp"
#include "hkx_mapper_fixture.hpp"
#include "hkx_physics_fixture.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {

using fo4::hkx::apply_mapper_edit;
using fo4::hkx::build_skeleton_mapping;
using fo4::hkx::check_mapping_pairs;
using fo4::hkx::find_layout;
using fo4::hkx::HkxLocalFixup;
using fo4::hkx::HkxMapperChainRow;
using fo4::hkx::HkxMapperEdit;
using fo4::hkx::HkxMapperEditKind;
using fo4::hkx::HkxMapperSimpleRow;
using fo4::hkx::HkxMapperTransform;
using fo4::hkx::HkxMappingPair;
using fo4::hkx::HkxObjectView;
using fo4::hkx::HkxPackfile;
using fo4::hkx::HkxQsTransform;
using fo4::hkx::HkxSkeleton;
using fo4::hkx::HkxSkeletonMapper;
using fo4::hkx::HkxStatus;
using fo4::hkx::HkxRemoteFixup;
using fo4::hkx::read_packfile;
using fo4::hkx::read_skeleton;
using fo4::hkx::read_skeleton_mappers;
using fo4::hkx::recompute_mapping_row;
using fo4::hkx::reverse_mapping;
using fo4::hkx::write_skeleton_mappers;
using fo4::test::hkx::default_mapper_spec;
using fo4::test::hkx::mapper_lanes;
using fo4::test::hkx::mapper_packfile;
using fo4::test::hkx::MapperBoneSpec;
using fo4::test::hkx::MapperSpec;
using fo4::test::hkx::member_at;
using fo4::test::hkx::PhysicsSpec;
using fo4::test::hkx::physics_packfile;

constexpr float kS = 0.70710678f;
constexpr float kNear = 1e-6f;
constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
const std::array<float, 4> kIdentity{0.0f, 0.0f, 0.0f, 1.0f};

std::vector<HkxSkeletonMapper> read_mappers(const std::vector<std::byte>& bytes) {
  HkxPackfile packfile;
  EXPECT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  std::vector<HkxSkeletonMapper> mappers;
  EXPECT_EQ(read_skeleton_mappers(packfile, mappers), HkxStatus::Ok);
  return mappers;
}

HkxSkeleton make_skeleton(const std::string& name, const std::vector<MapperBoneSpec>& bones) {
  HkxSkeleton skeleton;
  skeleton.name = name;
  for (const MapperBoneSpec& bone : bones) {
    skeleton.bone_names.push_back(bone.name);
    skeleton.parent_indices.push_back(bone.parent);
    skeleton.reference_pose.push_back(HkxQsTransform{bone.position, bone.rotation, {1.0f, 1.0f, 1.0f}});
    skeleton.lock_translation.push_back(false);
  }
  return skeleton;
}

std::size_t rows_header(const HkxPackfile& packfile, const HkxSkeletonMapper& mapper) {
  return packfile.objects[mapper.object_index].offset + member_at("hkaSkeletonMapper", "mapping") +
         member_at("hkaSkeletonMapperData", "simpleMappings");
}

std::optional<HkxLocalFixup> local_at(const HkxPackfile& packfile, std::size_t source) {
  for (const HkxLocalFixup& fixup : packfile.sections[packfile.data_section].local_fixups) {
    if (fixup.source == source) return fixup;
  }
  return std::nullopt;
}

std::uint32_t u32_at(const HkxPackfile& packfile, std::size_t at) {
  std::uint32_t value = 0;
  std::memcpy(&value, packfile.sections[packfile.data_section].data.data() + at, sizeof value);
  return value;
}

std::size_t differing_bytes(const std::vector<std::byte>& a, const std::vector<std::byte>& b) {
  std::size_t count = 0;
  for (std::size_t i = 0; i < a.size() && i < b.size(); ++i) count += a[i] != b[i] ? 1 : 0;
  return count;
}

bool same_values(const HkxSkeletonMapper& a, const HkxSkeletonMapper& b) {
  return a.mapping_type == b.mapping_type && a.keep_unmapped_local == b.keep_unmapped_local && a.rows == b.rows &&
         a.chains == b.chains && a.unmapped_bones == b.unmapped_bones && a.extracted_motion == b.extracted_motion;
}

void expect_pose(const HkxMapperTransform& transform, const std::array<float, 3>& translation,
                 const std::array<float, 4>& rotation) {
  for (std::size_t axis = 0; axis < 3; ++axis) EXPECT_NEAR(transform.lanes[axis], translation[axis], kNear) << axis;
  for (std::size_t axis = 0; axis < 4; ++axis) EXPECT_NEAR(transform.lanes[4 + axis], rotation[axis], kNear) << axis;
}

bool mentions(const std::string& text, const char* needle) { return text.find(needle) != std::string::npos; }

struct Written {
  HkxStatus status{HkxStatus::Ok};
  std::string refusal;
  std::vector<std::byte> bytes;
};

Written write_edited(const std::vector<std::byte>& source, const std::vector<HkxSkeletonMapper>& edited) {
  Written written;
  written.bytes = {std::byte{1}};
  written.status = write_skeleton_mappers(source, edited, written.bytes, &written.refusal);
  return written;
}

void expect_refused(const std::vector<std::byte>& source, const std::vector<HkxSkeletonMapper>& edited,
                    const char* reason) {
  const Written written = write_edited(source, edited);
  EXPECT_NE(written.status, HkxStatus::Ok);
  EXPECT_TRUE(mentions(written.refusal, reason)) << written.refusal;
  EXPECT_EQ(written.bytes.size(), 1U);
}

HkxMapperSimpleRow row_of(std::int16_t bone_a, std::int16_t bone_b, const std::array<float, 12>& lanes) {
  HkxMapperSimpleRow row;
  row.bone_a = bone_a;
  row.bone_b = bone_b;
  row.a_from_b.lanes = lanes;
  return row;
}

TEST(HkxSkeleton, ReadSkeletonBreaksABoneCountTieOnlyWithAnExactRagdollLink) {
  PhysicsSpec spec;
  spec.animation_rig = fo4::test::hkx::mapper_rig_a();
  spec.physics_rig = fo4::test::hkx::mapper_rig_b();
  const auto bytes = physics_packfile(spec);
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxSkeleton skeleton;
  ASSERT_EQ(read_skeleton(packfile, skeleton), HkxStatus::Ok);
  EXPECT_EQ(skeleton.name, "Animation");

  const auto ragdoll = std::ranges::find(packfile.objects, "hknpRagdollData", &HkxObjectView::class_name);
  const auto animation = std::ranges::find(packfile.objects, "hkaSkeleton", &HkxObjectView::class_name);
  ASSERT_NE(ragdoll, packfile.objects.end());
  ASSERT_NE(animation, packfile.objects.end());
  const auto field = ragdoll->offset + member_at("hknpRagdollData", "skeleton");
  auto& fixups = packfile.sections[packfile.data_section].global_fixups;
  const auto link = std::ranges::find(fixups, field, &HkxRemoteFixup::source);
  ASSERT_NE(link, fixups.end());

  link->destination = animation->offset;
  ASSERT_EQ(read_skeleton(packfile, skeleton), HkxStatus::Ok);
  EXPECT_EQ(skeleton.name, "Physics");
  link->destination = animation->offset + 1;
  EXPECT_EQ(read_skeleton(packfile, skeleton), HkxStatus::UnsupportedLayout);
  EXPECT_TRUE(skeleton.bone_names.empty());
}

TEST(SkeletonMapperHkx, TransformEqualityIsBitwise) {
  HkxMapperTransform a = HkxMapperTransform::identity();
  HkxMapperTransform b = a;
  EXPECT_TRUE(a == b);
  b.lanes[3] = 0.5f;
  EXPECT_FALSE(a == b);
  a.lanes[11] = kNan;
  b = a;
  EXPECT_TRUE(a == b);
  EXPECT_EQ(HkxMapperTransform::identity().lanes[7], 1.0f);
  EXPECT_EQ(HkxMapperTransform::identity().lanes[9], 1.0f);
}

TEST(SkeletonMapperHkx, ReadsEveryMember) {
  const MapperSpec spec = default_mapper_spec();
  const auto mappers = read_mappers(mapper_packfile(spec));
  ASSERT_EQ(mappers.size(), 1U);
  const HkxSkeletonMapper& mapper = mappers[0];
  EXPECT_EQ(mapper.skeleton_a.name, "RigA");
  EXPECT_EQ(mapper.skeleton_b.name, "RigB");
  EXPECT_EQ(mapper.skeleton_a.bone_names.size(), 3U);
  EXPECT_EQ(mapper.skeleton_b.bone_names[2], "Extra");
  EXPECT_NE(mapper.skeleton_a_object, mapper.skeleton_b_object);
  EXPECT_EQ(mapper.mapping_type, 1);
  EXPECT_TRUE(mapper.keep_unmapped_local);
  ASSERT_EQ(mapper.unmapped_bones.size(), 1U);
  EXPECT_EQ(mapper.unmapped_bones[0], 2);
  EXPECT_EQ(mapper.extracted_motion.lanes, spec.extracted);
  ASSERT_EQ(mapper.rows.size(), 2U);
  EXPECT_EQ(mapper.rows[1].bone_a, 1);
  EXPECT_EQ(mapper.rows[1].bone_b, 1);
  EXPECT_EQ(mapper.rows[0].a_from_b.lanes, spec.rows[0].lanes);
  EXPECT_EQ(mapper.rows[0].a_from_b.lanes[3], 0.125f);
  ASSERT_EQ(mapper.chains.size(), 1U);
  EXPECT_EQ(mapper.chains[0].end_bone_a, 2);
  EXPECT_EQ(mapper.chains[0].end_a_from_b.lanes[0], 0.5f);
}

TEST(SkeletonMapperHkx, ReadIsStrict) {
  HkxPackfile packfile;
  std::vector<HkxSkeletonMapper> mappers;

  MapperSpec bad_translation = default_mapper_spec();
  bad_translation.rows[0].lanes[1] = kNan;
  auto bytes = mapper_packfile(bad_translation);
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  EXPECT_NE(read_skeleton_mappers(packfile, mappers), HkxStatus::Ok);

  MapperSpec zero_rotation = default_mapper_spec();
  zero_rotation.rows[1].lanes = mapper_lanes(0, 0, 0, 0, 0, 0, 0);
  bytes = mapper_packfile(zero_rotation);
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  EXPECT_NE(read_skeleton_mappers(packfile, mappers), HkxStatus::Ok);

  MapperSpec not_a_skeleton = default_mapper_spec();
  not_a_skeleton.skeleton_a_is_not_a_skeleton = true;
  bytes = mapper_packfile(not_a_skeleton);
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  EXPECT_NE(read_skeleton_mappers(packfile, mappers), HkxStatus::Ok);

  bytes = fo4::test::hkx::clip_packfile(true);
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  EXPECT_EQ(read_skeleton_mappers(packfile, mappers), HkxStatus::MissingObject);
}

TEST(SkeletonMapperHkx, PaddingLanesAreNotChecked) {
  MapperSpec spec = default_mapper_spec();
  spec.rows[0].lanes[3] = kNan;
  spec.rows[0].lanes[11] = kNan;
  const auto mappers = read_mappers(mapper_packfile(spec));
  ASSERT_EQ(mappers.size(), 1U);
  ASSERT_EQ(mappers[0].rows.size(), 2U);
  EXPECT_EQ(std::memcmp(mappers[0].rows[0].a_from_b.lanes.data(), spec.rows[0].lanes.data(), 48), 0);
}

TEST(SkeletonMapperHkx, UnchangedModelWritesACopy) {
  const auto source = mapper_packfile(default_mapper_spec());
  const Written written = write_edited(source, read_mappers(source));
  ASSERT_EQ(written.status, HkxStatus::Ok) << written.refusal;
  EXPECT_EQ(written.bytes, source);
}

TEST(SkeletonMapperHkx, ValueEditPatchesInPlace) {
  const auto source = mapper_packfile(default_mapper_spec());
  auto edited = read_mappers(source);
  edited[0].rows[1].a_from_b.lanes[0] = 0.5f;
  edited[0].mapping_type = 0;
  edited[0].keep_unmapped_local = false;
  edited[0].chains[0].end_a_from_b.lanes[0] = 0.75f;
  const Written written = write_edited(source, edited);
  ASSERT_EQ(written.status, HkxStatus::Ok) << written.refusal;
  EXPECT_EQ(written.bytes.size(), source.size());
  EXPECT_GT(differing_bytes(source, written.bytes), 0U);
  EXPECT_LE(differing_bytes(source, written.bytes), 4U + 1U + 4U + 4U);
  const auto back = read_mappers(written.bytes);
  ASSERT_EQ(back.size(), 1U);
  EXPECT_TRUE(same_values(back[0], edited[0]));
}

TEST(SkeletonMapperHkx, RowBonesAndPaddingSurviveAValueEdit) {
  const auto source = mapper_packfile(default_mapper_spec());
  auto edited = read_mappers(source);
  edited[0].rows[0].bone_a = 2;
  edited[0].rows[0].bone_b = 2;
  edited[0].rows[0].a_from_b.lanes[3] = 0.75f;
  const Written written = write_edited(source, edited);
  ASSERT_EQ(written.status, HkxStatus::Ok) << written.refusal;
  const auto back = read_mappers(written.bytes);
  ASSERT_EQ(back.size(), 1U);
  EXPECT_EQ(back[0].rows[0].bone_a, 2);
  EXPECT_EQ(back[0].rows[0].a_from_b.lanes[3], 0.75f);
  EXPECT_TRUE(back[0].rows[1] == edited[0].rows[1]);
}

TEST(SkeletonMapperHkx, AppendingARowRelocatesTheRun) {
  const auto source = mapper_packfile(default_mapper_spec());
  HkxPackfile before;
  ASSERT_EQ(read_packfile(source, before), HkxStatus::Ok);
  auto edited = read_mappers(source);
  const std::size_t header = rows_header(before, edited[0]);
  const auto old_fixup = local_at(before, header);
  ASSERT_TRUE(old_fixup.has_value());
  edited[0].rows.push_back(row_of(2, 2, mapper_lanes(0, 0, 3, 0, 0, 0, 1, 0.5f)));

  const Written written = write_edited(source, edited);
  ASSERT_EQ(written.status, HkxStatus::Ok) << written.refusal;
  HkxPackfile after;
  ASSERT_EQ(read_packfile(written.bytes, after), HkxStatus::Ok);
  const auto back = read_mappers(written.bytes);
  ASSERT_EQ(back.size(), 1U);
  EXPECT_TRUE(same_values(back[0], edited[0]));
  EXPECT_EQ(back[0].rows.size(), 3U);
  EXPECT_EQ(after.objects.size(), before.objects.size());

  const auto fixup = local_at(after, header);
  ASSERT_TRUE(fixup.has_value());
  EXPECT_EQ(fixup->destination % 16U, 0U);
  EXPECT_GE(fixup->destination, before.sections[before.data_section].data.size());
  EXPECT_NE(fixup->destination, old_fixup->destination);
  EXPECT_EQ(u32_at(after, header + 8), 3U);
  EXPECT_EQ(u32_at(after, header + 12), 0x80000000u | 3U);
  const auto& data = after.sections[after.data_section];
  const std::size_t stride = find_layout("hkaSkeletonMapperDataSimpleMapping")->size;
  for (std::size_t i = 0; i < 2 * stride; ++i) EXPECT_EQ(data.data[old_fixup->destination + i], std::byte{0}) << i;
  EXPECT_EQ(data.data[fixup->destination + 4], std::byte{0xA0});
  EXPECT_EQ(data.data[fixup->destination + stride + 4], std::byte{0xA1});
  const auto& locals = data.local_fixups;
  EXPECT_TRUE(std::is_sorted(locals.begin(), locals.end(), [](const HkxLocalFixup& a, const HkxLocalFixup& b) {
    return a.source < b.source;
  }));
  EXPECT_EQ(locals.size(), before.sections[before.data_section].local_fixups.size());
}

TEST(SkeletonMapperHkx, ShrinkingKeepsTheSurvivingRows) {
  const auto source = mapper_packfile(default_mapper_spec());
  auto edited = read_mappers(source);
  edited[0].rows.erase(edited[0].rows.begin());
  const Written written = write_edited(source, edited);
  ASSERT_EQ(written.status, HkxStatus::Ok) << written.refusal;
  const auto back = read_mappers(written.bytes);
  ASSERT_EQ(back.size(), 1U);
  ASSERT_EQ(back[0].rows.size(), 1U);
  EXPECT_EQ(back[0].rows[0].bone_a, 1);
  EXPECT_TRUE(same_values(back[0], edited[0]));
}

TEST(SkeletonMapperHkx, RemovingEveryRowDropsTheFixup) {
  const auto source = mapper_packfile(default_mapper_spec());
  auto edited = read_mappers(source);
  edited[0].rows.clear();
  const Written written = write_edited(source, edited);
  ASSERT_EQ(written.status, HkxStatus::Ok) << written.refusal;
  HkxPackfile after;
  ASSERT_EQ(read_packfile(written.bytes, after), HkxStatus::Ok);
  const std::size_t header = rows_header(after, edited[0]);
  EXPECT_FALSE(local_at(after, header).has_value());
  EXPECT_EQ(u32_at(after, header + 8), 0U);
  EXPECT_EQ(u32_at(after, header + 12) & 0x3FFFFFFFu, 0U);
  EXPECT_EQ(u32_at(after, header), 0U);
  EXPECT_EQ(u32_at(after, header + 4), 0U);
  const auto back = read_mappers(written.bytes);
  ASSERT_EQ(back.size(), 1U);
  EXPECT_TRUE(back[0].rows.empty());
  EXPECT_EQ(back[0].chains.size(), 1U);
}

TEST(SkeletonMapperHkx, GrowingFromNoRowsAddsTheFixup) {
  MapperSpec spec = default_mapper_spec();
  spec.rows.clear();
  const auto source = mapper_packfile(spec);
  auto edited = read_mappers(source);
  ASSERT_TRUE(edited[0].rows.empty());
  edited[0].rows.push_back(row_of(0, 0, mapper_lanes(0, 0, 0, 0, 0, 0, 1)));
  edited[0].rows.push_back(row_of(1, 1, mapper_lanes(0, 1, 0, 0, 0, 0, 1)));
  const Written written = write_edited(source, edited);
  ASSERT_EQ(written.status, HkxStatus::Ok) << written.refusal;
  HkxPackfile after;
  ASSERT_EQ(read_packfile(written.bytes, after), HkxStatus::Ok);
  const std::size_t header = rows_header(after, edited[0]);
  const auto fixup = local_at(after, header);
  ASSERT_TRUE(fixup.has_value());
  EXPECT_EQ(fixup->destination % 16U, 0U);
  EXPECT_EQ(u32_at(after, header + 8), 2U);
  const auto back = read_mappers(written.bytes);
  ASSERT_EQ(back.size(), 1U);
  EXPECT_TRUE(same_values(back[0], edited[0]));
}

TEST(SkeletonMapperHkx, ResizeCarriesAValueEditOnTheSameMapper) {
  const auto source = mapper_packfile(default_mapper_spec());
  auto edited = read_mappers(source);
  edited[0].rows.push_back(row_of(2, 2, mapper_lanes(0, 0, 3, 0, 0, 0, 1)));
  edited[0].rows[0].a_from_b.lanes[0] = 4.0f;
  edited[0].mapping_type = 0;
  const Written written = write_edited(source, edited);
  ASSERT_EQ(written.status, HkxStatus::Ok) << written.refusal;
  const auto back = read_mappers(written.bytes);
  ASSERT_EQ(back.size(), 1U);
  EXPECT_TRUE(same_values(back[0], edited[0]));
}

TEST(SkeletonMapperHkx, WriterRefusals) {
  const auto source = mapper_packfile(default_mapper_spec());
  const auto original = read_mappers(source);

  auto chain_added = original;
  chain_added[0].chains.push_back(chain_added[0].chains[0]);
  expect_refused(source, chain_added, "chain");

  auto bad_bone = original;
  bad_bone[0].rows[0].bone_a = 9;
  expect_refused(source, bad_bone, "is not a bone");

  auto not_unit = original;
  not_unit[0].rows[0].a_from_b.lanes[4] = 2.0f;
  expect_refused(source, not_unit, "unit");

  auto not_finite = original;
  not_finite[0].rows[1].a_from_b.lanes[2] = kNan;
  expect_refused(source, not_finite, "non-finite");

  auto zero_length = original;
  for (std::size_t lane = 4; lane < 8; ++lane) zero_length[0].rows[0].a_from_b.lanes[lane] = 0.0f;
  expect_refused(source, zero_length, "zero-length");

  auto bad_type = original;
  bad_type[0].mapping_type = 2;
  expect_refused(source, bad_type, "mapping type");

  auto moved_skeleton = original;
  moved_skeleton[0].skeleton_a_object = moved_skeleton[0].skeleton_b_object;
  expect_refused(source, moved_skeleton, "skeletons");

  auto unmapped_changed = original;
  unmapped_changed[0].unmapped_bones.push_back(1);
  expect_refused(source, unmapped_changed, "unmapped");

  expect_refused(source, {}, "mapper(s)");
}

TEST(SkeletonMapperHkx, SharedRowStorageIsRefused) {
  MapperSpec spec = default_mapper_spec();
  spec.second_mapper_shares_rows = true;
  const auto source = mapper_packfile(spec);
  const auto original = read_mappers(source);
  ASSERT_EQ(original.size(), 2U);

  auto value_edit = original;
  value_edit[0].rows[0].a_from_b.lanes[0] = 1.0f;
  expect_refused(source, value_edit, "shares");

  auto resize = original;
  resize[0].rows.pop_back();
  expect_refused(source, resize, "shares");

  auto type_only = original;
  type_only[0].mapping_type = 0;
  const Written written = write_edited(source, type_only);
  EXPECT_EQ(written.status, HkxStatus::Ok) << written.refusal;
}

TEST(SkeletonMapperHkx, PartitionRangesBlockOnlyAResize) {
  MapperSpec spec = default_mapper_spec();
  spec.partition_ranges = true;
  const auto source = mapper_packfile(spec);
  const auto original = read_mappers(source);

  auto resize = original;
  resize[0].rows.pop_back();
  expect_refused(source, resize, "simpleMappingPartitionRanges");

  auto value_edit = original;
  value_edit[0].rows[1].a_from_b.lanes[0] = 0.5f;
  const Written written = write_edited(source, value_edit);
  ASSERT_EQ(written.status, HkxStatus::Ok) << written.refusal;
  const auto back = read_mappers(written.bytes);
  ASSERT_EQ(back.size(), 1U);
  EXPECT_TRUE(same_values(back[0], value_edit[0]));
}

TEST(SkeletonMapperHkx, ABuiltMappingRoundTripsThroughTheWriter) {
  MapperSpec spec = default_mapper_spec();
  spec.rows.clear();
  const auto source = mapper_packfile(spec);
  auto edited = read_mappers(source);
  const std::vector<HkxMappingPair> pairs = {{0, 0}, {1, 1}, {2, 2}};
  ASSERT_EQ(build_skeleton_mapping(edited[0].skeleton_a, edited[0].skeleton_b, pairs, edited[0].rows), "");
  ASSERT_EQ(edited[0].rows.size(), 3U);
  expect_pose(edited[0].rows[2].a_from_b, {0, 0, 3}, kIdentity);
  const Written written = write_edited(source, edited);
  ASSERT_EQ(written.status, HkxStatus::Ok) << written.refusal;
  const auto back = read_mappers(written.bytes);
  ASSERT_EQ(back.size(), 1U);
  EXPECT_TRUE(back[0].rows == edited[0].rows);
}

HkxSkeleton one_bone(const std::array<float, 3>& position, const std::array<float, 4>& rotation) {
  return make_skeleton("One", {{"Bone", -1, position, rotation}});
}

TEST(SkeletonMapperHkx, RotationRowFollowsTheHamiltonOrder) {
  const HkxSkeleton a = one_bone({0, 0, 0}, {kS, 0, 0, kS});
  const HkxSkeleton b = one_bone({0, 0, 0}, {0, kS, 0, kS});
  const std::vector<HkxMappingPair> pairs = {{0, 0}};
  std::vector<HkxMapperSimpleRow> rows;
  ASSERT_EQ(build_skeleton_mapping(a, b, pairs, rows), "");
  ASSERT_EQ(rows.size(), 1U);
  expect_pose(rows[0].a_from_b, {0, 0, 0}, {-0.5f, 0.5f, -0.5f, 0.5f});
  EXPECT_EQ(rows[0].a_from_b.lanes[3], 0.0f);
  EXPECT_EQ(rows[0].a_from_b.lanes[8], 1.0f);
  EXPECT_EQ(rows[0].a_from_b.lanes[11], 0.0f);

  std::vector<HkxMapperSimpleRow> swapped;
  ASSERT_EQ(build_skeleton_mapping(b, a, pairs, swapped), "");
  expect_pose(swapped[0].a_from_b, {0, 0, 0}, {0.5f, -0.5f, 0.5f, 0.5f});
  EXPECT_GT(swapped[0].a_from_b.lanes[6], 0.0f);
}

TEST(SkeletonMapperHkx, TranslationRowIsInverseOfAThenB) {
  const HkxSkeleton a = one_bone({1, 0, 0}, kIdentity);
  const HkxSkeleton b = one_bone({0, 2, 0}, kIdentity);
  std::vector<HkxMapperSimpleRow> rows;
  ASSERT_EQ(build_skeleton_mapping(a, b, std::vector<HkxMappingPair>{{0, 0}}, rows), "");
  expect_pose(rows[0].a_from_b, {-1, 2, 0}, kIdentity);
}

TEST(SkeletonMapperHkx, ChildOfATurnedRootMapsToAnIdentityRoot) {
  const HkxSkeleton a = make_skeleton("Turned", {{"Root", -1, {0, 0, 0}, {kS, 0, 0, kS}}, {"Child", 0, {0, 1, 0}, kIdentity}});
  const HkxSkeleton b = one_bone({0, 0, 0}, kIdentity);
  std::vector<HkxMapperSimpleRow> rows;
  ASSERT_EQ(build_skeleton_mapping(a, b, std::vector<HkxMappingPair>{{1, 0}}, rows), "");
  expect_pose(rows[0].a_from_b, {0, -1, 0}, {-kS, 0, 0, kS});

  std::vector<HkxMapperSimpleRow> reversed;
  ASSERT_EQ(reverse_mapping(rows, reversed), "");
  std::vector<HkxMapperSimpleRow> direct;
  ASSERT_EQ(build_skeleton_mapping(b, a, std::vector<HkxMappingPair>{{0, 1}}, direct), "");
  ASSERT_EQ(reversed.size(), 1U);
  EXPECT_EQ(reversed[0].bone_a, 0);
  EXPECT_EQ(reversed[0].bone_b, 1);
  for (std::size_t lane = 0; lane < 12; ++lane) {
    EXPECT_NEAR(reversed[0].a_from_b.lanes[lane], direct[0].a_from_b.lanes[lane], 1e-5f) << lane;
  }
  EXPECT_EQ(reversed[0].a_from_b.lanes[3], 0.0f);
  EXPECT_EQ(reversed[0].a_from_b.lanes[8], 1.0f);
}

TEST(SkeletonMapperHkx, RecomputeKeepsScaleAndPadding) {
  const HkxSkeleton a = one_bone({1, 0, 0}, kIdentity);
  const HkxSkeleton b = one_bone({0, 2, 0}, kIdentity);
  HkxMapperTransform transform = HkxMapperTransform::identity();
  transform.lanes = {9.0f, 9.0f, 9.0f, 0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 0.25f};
  ASSERT_EQ(recompute_mapping_row(a, 0, b, 0, transform), "");
  expect_pose(transform, {-1, 2, 0}, kIdentity);
  EXPECT_EQ(transform.lanes[3], 0.5f);
  EXPECT_EQ(transform.lanes[8], 2.0f);
  EXPECT_EQ(transform.lanes[9], 3.0f);
  EXPECT_EQ(transform.lanes[10], 4.0f);
  EXPECT_EQ(transform.lanes[11], 0.25f);

  const HkxMapperTransform before = transform;
  EXPECT_TRUE(mentions(recompute_mapping_row(a, 5, b, 0, transform), "is not a bone"));
  EXPECT_TRUE(transform == before);
}

TEST(SkeletonMapperHkx, PairChecksRefuseBadInput) {
  const HkxSkeleton a = make_skeleton("A", {{"Root", -1, {0, 0, 0}, kIdentity}, {"Kid", 0, {0, 1, 0}, kIdentity}});
  const HkxSkeleton b = one_bone({0, 0, 0}, kIdentity);
  EXPECT_EQ(check_mapping_pairs(a, b, std::vector<HkxMappingPair>{{1, 0}}), "");
  EXPECT_TRUE(mentions(check_mapping_pairs(a, b, std::vector<HkxMappingPair>{}), "at least one"));
  EXPECT_TRUE(mentions(check_mapping_pairs(a, b, std::vector<HkxMappingPair>{{0, 0}, {0, 0}}), "already mapped"));
  EXPECT_TRUE(mentions(check_mapping_pairs(a, b, std::vector<HkxMappingPair>{{2, 0}}), "is not a bone"));
  EXPECT_TRUE(mentions(check_mapping_pairs(a, b, std::vector<HkxMappingPair>{{-1, 0}}), "is not a bone"));

  HkxSkeleton forward = a;
  forward.parent_indices[0] = 1;
  EXPECT_TRUE(mentions(check_mapping_pairs(forward, b, std::vector<HkxMappingPair>{{1, 0}}), "before children"));

  HkxSkeleton long_rotation = a;
  long_rotation.reference_pose[1].rotation = {0, 0, 0, 2};
  EXPECT_TRUE(mentions(check_mapping_pairs(long_rotation, b, std::vector<HkxMappingPair>{{1, 0}}), "unit quaternion"));

  HkxSkeleton scaled = a;
  scaled.reference_pose[1].scale = {2, 2, 2};
  EXPECT_TRUE(mentions(check_mapping_pairs(scaled, b, std::vector<HkxMappingPair>{{1, 0}}), "scale"));

  std::vector<HkxMapperSimpleRow> rows = {row_of(7, 7, mapper_lanes(0, 0, 0, 0, 0, 0, 1))};
  std::vector<HkxMapperSimpleRow> built;
  EXPECT_FALSE(build_skeleton_mapping(forward, b, std::vector<HkxMappingPair>{{1, 0}}, built).empty());
  EXPECT_TRUE(built.empty());
  rows[0].a_from_b.lanes[4] = 3.0f;
  std::vector<HkxMapperSimpleRow> reversed;
  EXPECT_TRUE(mentions(reverse_mapping(rows, reversed), "cannot be inverted"));
  EXPECT_TRUE(reversed.empty());
}

HkxMapperEdit edit_of(HkxMapperEditKind kind, std::size_t row = 0) {
  HkxMapperEdit edit;
  edit.kind = kind;
  edit.row = row;
  return edit;
}

TEST(SkeletonMapperHkx, EditsApplyToTheModel) {
  const auto mappers = read_mappers(mapper_packfile(default_mapper_spec()));
  const HkxSkeletonMapper& mapper = mappers[0];
  HkxSkeletonMapper out;

  HkxMapperEdit bones = edit_of(HkxMapperEditKind::SetRowBones, 1);
  bones.bone_a = 2;
  bones.bone_b = 2;
  auto report = apply_mapper_edit(mapper, bones, out);
  ASSERT_TRUE(report.changed) << report.refusal;
  EXPECT_EQ(out.rows[1].bone_a, 2);
  EXPECT_EQ(out.rows[1].bone_b, 2);
  EXPECT_TRUE(out.rows[1].a_from_b == mapper.rows[1].a_from_b);

  HkxMapperEdit transform = edit_of(HkxMapperEditKind::SetRowTransform, 0);
  transform.transform.lanes = {1, 2, 3, 0.5f, 0, 0, 0, 1, 1, 1, 1, 0};
  report = apply_mapper_edit(mapper, transform, out);
  ASSERT_TRUE(report.changed) << report.refusal;
  EXPECT_TRUE(out.rows[0].a_from_b == transform.transform);

  HkxMapperEdit pose = edit_of(HkxMapperEditKind::SetRowPose, 0);
  pose.transform.lanes = {7, 8, 9, 0.9f, 0, 0, 0, 1, 5, 5, 5, 0.9f};
  report = apply_mapper_edit(mapper, pose, out);
  ASSERT_TRUE(report.changed) << report.refusal;
  EXPECT_EQ(out.rows[0].a_from_b.lanes[0], 7.0f);
  EXPECT_EQ(out.rows[0].a_from_b.lanes[3], 0.125f);
  EXPECT_EQ(out.rows[0].a_from_b.lanes[8], 1.0f);
  EXPECT_EQ(out.rows[0].a_from_b.lanes[11], 0.0f);

  HkxMapperEdit insert = edit_of(HkxMapperEditKind::InsertRow, 1);
  insert.bone_a = 2;
  insert.bone_b = 2;
  report = apply_mapper_edit(mapper, insert, out);
  ASSERT_TRUE(report.changed) << report.refusal;
  ASSERT_EQ(out.rows.size(), 3U);
  EXPECT_EQ(out.rows[1].bone_a, 2);
  expect_pose(out.rows[1].a_from_b, {0, 0, 3}, kIdentity);
  EXPECT_EQ(out.rows[1].a_from_b.lanes[8], 1.0f);
  EXPECT_EQ(out.rows[2].bone_a, 1);

  HkxMapperEdit remove = edit_of(HkxMapperEditKind::RemoveRow, 0);
  report = apply_mapper_edit(mapper, remove, out);
  ASSERT_TRUE(report.changed) << report.refusal;
  ASSERT_EQ(out.rows.size(), 1U);
  EXPECT_EQ(out.rows[0].bone_a, 1);

  HkxMapperEdit chain_bones = edit_of(HkxMapperEditKind::SetChainBones, 0);
  chain_bones.bone_a = 0;
  chain_bones.end_bone_a = 1;
  chain_bones.bone_b = 0;
  chain_bones.end_bone_b = 2;
  report = apply_mapper_edit(mapper, chain_bones, out);
  ASSERT_TRUE(report.changed) << report.refusal;
  EXPECT_EQ(out.chains[0].end_bone_b, 2);
  EXPECT_TRUE(out.chains[0].start_a_from_b == mapper.chains[0].start_a_from_b);

  HkxMapperEdit chain_transforms = edit_of(HkxMapperEditKind::SetChainTransforms, 0);
  chain_transforms.transform.lanes[0] = 3.0f;
  chain_transforms.end_transform.lanes[0] = 4.0f;
  report = apply_mapper_edit(mapper, chain_transforms, out);
  ASSERT_TRUE(report.changed) << report.refusal;
  EXPECT_EQ(out.chains[0].start_a_from_b.lanes[0], 3.0f);
  EXPECT_EQ(out.chains[0].end_a_from_b.lanes[0], 4.0f);

  HkxMapperEdit type = edit_of(HkxMapperEditKind::SetMappingType);
  type.mapping_type = 0;
  report = apply_mapper_edit(mapper, type, out);
  ASSERT_TRUE(report.changed) << report.refusal;
  EXPECT_EQ(out.mapping_type, 0);

  HkxMapperEdit keep = edit_of(HkxMapperEditKind::SetKeepUnmappedLocal);
  keep.flag = false;
  report = apply_mapper_edit(mapper, keep, out);
  ASSERT_TRUE(report.changed) << report.refusal;
  EXPECT_FALSE(out.keep_unmapped_local);

  HkxSkeletonMapper stale = mapper;
  stale.rows[1].a_from_b.lanes = {9, 9, 9, 0.5f, 0, 0, 0, 1, 2, 2, 2, 0.25f};
  HkxMapperEdit recompute = edit_of(HkxMapperEditKind::RecomputeRow, 1);
  report = apply_mapper_edit(stale, recompute, out);
  ASSERT_TRUE(report.changed) << report.refusal;
  expect_pose(out.rows[1].a_from_b, {0, 1, 0}, kIdentity);
  EXPECT_EQ(out.rows[1].a_from_b.lanes[3], 0.5f);
  EXPECT_EQ(out.rows[1].a_from_b.lanes[8], 2.0f);
  EXPECT_EQ(out.rows[1].a_from_b.lanes[11], 0.25f);
}

TEST(SkeletonMapperHkx, RefusedEditsLeaveTheOutputAlone) {
  const auto mappers = read_mappers(mapper_packfile(default_mapper_spec()));
  const HkxSkeletonMapper& mapper = mappers[0];
  HkxSkeletonMapper out;
  out.mapping_type = 77;

  const auto refused = [&](const HkxMapperEdit& edit, const char* reason) {
    const auto report = apply_mapper_edit(mapper, edit, out);
    EXPECT_FALSE(report.changed);
    EXPECT_TRUE(mentions(report.refusal, reason)) << report.refusal;
    EXPECT_EQ(out.mapping_type, 77);
    EXPECT_TRUE(out.rows.empty());
  };

  HkxMapperEdit duplicate = edit_of(HkxMapperEditKind::SetRowBones, 1);
  duplicate.bone_a = 0;
  duplicate.bone_b = 1;
  refused(duplicate, "already mapped");

  HkxMapperEdit insert_duplicate = edit_of(HkxMapperEditKind::InsertRow, 0);
  insert_duplicate.bone_a = 1;
  insert_duplicate.bone_b = 2;
  refused(insert_duplicate, "already mapped");

  HkxMapperEdit far_row = edit_of(HkxMapperEditKind::RemoveRow, 5);
  refused(far_row, "no row");

  HkxMapperEdit far_insert = edit_of(HkxMapperEditKind::InsertRow, 5);
  far_insert.bone_a = 2;
  far_insert.bone_b = 2;
  refused(far_insert, "no position");

  HkxMapperEdit bad_bone = edit_of(HkxMapperEditKind::SetRowBones, 0);
  bad_bone.bone_a = 9;
  refused(bad_bone, "is not a bone");

  HkxMapperEdit bad_chain = edit_of(HkxMapperEditKind::SetChainBones, 0);
  bad_chain.end_bone_b = 9;
  refused(bad_chain, "is not a bone");

  HkxMapperEdit long_rotation = edit_of(HkxMapperEditKind::SetRowTransform, 0);
  long_rotation.transform.lanes[7] = 2.0f;
  refused(long_rotation, "unit");

  HkxMapperEdit not_finite = edit_of(HkxMapperEditKind::SetRowTransform, 0);
  not_finite.transform.lanes[1] = kNan;
  refused(not_finite, "non-finite");

  HkxMapperEdit zero_length = edit_of(HkxMapperEditKind::SetRowTransform, 0);
  for (std::size_t lane = 4; lane < 8; ++lane) zero_length.transform.lanes[lane] = 0.0f;
  refused(zero_length, "zero-length");

  HkxMapperEdit bad_type = edit_of(HkxMapperEditKind::SetMappingType);
  bad_type.mapping_type = 2;
  refused(bad_type, "mapping type");

  HkxMapperEdit far_chain = edit_of(HkxMapperEditKind::SetChainTransforms, 3);
  refused(far_chain, "no row");
}

TEST(SkeletonMapperHkx, ADuplicatePairNeedsTheExplicitFlag) {
  const auto mappers = read_mappers(mapper_packfile(default_mapper_spec()));
  HkxSkeletonMapper out;
  HkxMapperEdit insert = edit_of(HkxMapperEditKind::InsertRowWithTransform, 2);
  insert.bone_a = 1;
  insert.bone_b = 2;
  EXPECT_FALSE(apply_mapper_edit(mappers[0], insert, out).changed);
  insert.allow_duplicate_pair = true;
  const auto report = apply_mapper_edit(mappers[0], insert, out);
  ASSERT_TRUE(report.changed) << report.refusal;
  EXPECT_EQ(out.rows.size(), 3U);
  EXPECT_TRUE(out.rows[2].a_from_b == insert.transform);
}

}  // namespace

// Constraint: detects out-of-bounds parent reads and an int16 removal index that turns root parents -1 into -2.
TEST(HkxSkeletonDocument, HandlesMissingOrBadParentsAndWideRemovalIndices) {
  fo4::hkx::HkxSkeleton bare;
  bare.bone_names = {"Root"};
  const auto document = fo4::hkx::skeleton_document(bare);
  ASSERT_EQ(document.roots.size(), 1U);
  EXPECT_EQ(document.bones[0].depth, 0U);

  fo4::hkx::HkxSkeleton broken;
  broken.bone_names = {"A", "B"};
  broken.parent_indices = {-1, 7};
  const auto diagnosed = fo4::hkx::skeleton_document(broken);
  EXPECT_FALSE(diagnosed.diagnostics.empty());
  fo4::hkx::HkxSkeletonEdit edit;
  edit.kind = fo4::hkx::HkxSkeletonEditKind::Reparent;
  edit.bone = 0;
  edit.parent = 1;
  fo4::hkx::HkxSkeleton out;
  const auto refused = fo4::hkx::apply_skeleton_edit(broken, edit, out);
  EXPECT_FALSE(refused.changed);
  EXPECT_NE(refused.refusal.find("past the last bone"), std::string::npos);

  fo4::hkx::HkxSkeleton wide;
  wide.bone_names.resize(32769);
  for (std::size_t i = 0; i < wide.bone_names.size(); ++i) wide.bone_names[i] = "b" + std::to_string(i);
  wide.parent_indices.assign(wide.bone_names.size(), static_cast<std::int16_t>(-1));
  edit.kind = fo4::hkx::HkxSkeletonEditKind::Remove;
  edit.bone = 32768;
  ASSERT_TRUE(fo4::hkx::apply_skeleton_edit(wide, edit, out).changed);
  EXPECT_TRUE(std::all_of(out.parent_indices.begin(), out.parent_indices.end(), [](std::int16_t p) { return p == -1; }));

  fo4::hkx::HkxSkeleton short_parents;
  short_parents.bone_names = {"A", "B", "C"}; short_parents.parent_indices = {-1};
  edit.bone = 2;
  const auto mismatch = fo4::hkx::apply_skeleton_edit(short_parents, edit, out);
  EXPECT_FALSE(mismatch.changed);
  EXPECT_NE(mismatch.refusal.find("one parent index per bone"), std::string::npos);
  edit.kind = static_cast<fo4::hkx::HkxSkeletonEditKind>(9);
  EXPECT_NE(fo4::hkx::apply_skeleton_edit(wide, edit, out).refusal.find("unknown skeleton edit kind"), std::string::npos);
}

namespace {

using fo4::hkx::HkxAnimationBinding;
using fo4::test::hkx::editable_packfile;
using fo4::test::hkx::EditSpec;
using fo4::test::hkx::kEditFrames;

void expect_near_array(const std::array<float, 3>& a, const std::array<float, 3>& b, float tolerance = 1e-5f) {
  for (std::size_t i = 0; i < 3; ++i) EXPECT_NEAR(a[i], b[i], tolerance);
}

using fo4::hkx::HkxRetarget;
using fo4::hkx::HkxRetargetOptions;
using fo4::hkx::HkxRetargetStatus;
using fo4::hkx::HkxSkeleton;
using fo4::test::hkx::rotation_angle;
using fo4::test::hkx::z_turn;

HkxSkeleton retarget_rig(const std::string& name, const std::vector<std::string>& bones, float middle, float tip) {
  HkxSkeleton rig;
  rig.name = name;
  rig.bone_names = bones;
  rig.parent_indices = {-1, 0, 1};
  for (const float height : {0.0f, middle, tip}) {
    rig.reference_pose.push_back({{0.0f, 0.0f, height}, {0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}});
  }
  return rig;
}

HkxSkeleton retarget_source() { return retarget_rig("Rig", {"Root", "Spine", "Head"}, 10.0f, 5.0f); }
HkxSkeleton retarget_target() { return retarget_rig("Tall", {"Root", "Neck", "HEAD"}, 20.0f, 10.0f); }

std::vector<std::byte> retargetable_packfile() {
  EditSpec spec;
  spec.blend_hint = 0;
  spec.partitioned = false;
  return editable_packfile(spec);
}

// Detects a retarget that keeps the source's track map or bone lengths, drops events or leaves root motion unscaled.
TEST(HkxRetargeting, MovesABoundClipToATallerRigAndRebindsIt) {
  HkxRetarget result;
  ASSERT_EQ(fo4::hkx::retarget_clip(retargetable_packfile(), retarget_source(), retarget_target(), {}, result),
            HkxRetargetStatus::Ok)
      << result.report.message;
  EXPECT_FLOAT_EQ(result.report.scale, 2.0f);
  EXPECT_EQ(result.report.map.unmatched_source, std::vector<std::string>{"Spine"});
  EXPECT_EQ(result.report.map.unmatched_target, std::vector<std::string>{"Neck"});

  HkxPackfile after;
  ASSERT_EQ(read_packfile(result.bytes, after), HkxStatus::Ok);
  fo4::hkx::HkxAnimation moved;
  ASSERT_EQ(fo4::hkx::read_animation(after, moved), HkxStatus::Ok);
  HkxAnimationBinding binding;
  ASSERT_EQ(fo4::hkx::read_binding(after, binding), HkxStatus::Ok);
  fo4::hkx::HkxExtractedMotion motion;
  ASSERT_EQ(fo4::hkx::read_extracted_motion(after, motion), HkxStatus::Ok);

  EXPECT_EQ(binding.original_skeleton_name, "Tall");
  EXPECT_EQ(binding.transform_track_to_bone_indices, (std::vector<std::int16_t>{0, 2}));
  ASSERT_EQ(moved.tracks.size(), 2u);
  ASSERT_EQ(moved.frame_count, kEditFrames);
  ASSERT_EQ(motion.samples.size(), kEditFrames);
  for (std::size_t frame = 0; frame < kEditFrames; ++frame) {
    const auto step = static_cast<float>(frame);
    expect_near_array(moved.tracks[0].translations[frame], {20.0f * step, 0.0f, -2.0f * step}, 0.05f);
    expect_near_array(moved.tracks[1].translations[frame], {20.0f * step + 2.0f, 2.0f, -2.0f * step}, 0.05f);
    EXPECT_LT(rotation_angle(moved.tracks[1].rotations[frame], z_turn(0.2f * step)), 0.01f) << frame;
    EXPECT_NEAR(motion.samples[frame][0], 2.0f * step, 1e-4f);
    EXPECT_NEAR(motion.samples[frame][1], 4.0f * step, 1e-4f);
    EXPECT_NEAR(motion.samples[frame][3], 0.1f * step, 1e-4f);
  }
  ASSERT_EQ(moved.annotation_tracks.size(), 1u);
  ASSERT_EQ(moved.annotation_tracks[0].annotations.size(), 3u);
  EXPECT_EQ(moved.annotation_tracks[0].annotations[1].text, "b");
}

// Detects copying source local rotations onto a rig whose bones are oriented differently.
TEST(HkxRetargeting, ASourceAtRestLeavesATargetWithOtherBoneAxesAtRest) {
  const HkxSkeleton source = retarget_source();
  HkxSkeleton target = retarget_target();
  target.reference_pose[1].rotation = z_turn(1.0f);
  target.reference_pose[2].rotation = z_turn(-0.5f);
  fo4::hkx::HkxRetargetMap map;
  std::string message;
  ASSERT_EQ(fo4::hkx::map_retarget_bones(source, target, {.bone_map = {{"spine", "Neck"}}}, map, message),
            HkxRetargetStatus::Ok)
      << message;
  fo4::hkx::HkxInterleavedAnimation out;
  fo4::hkx::HkxRetargetReport report;
  ASSERT_EQ(fo4::hkx::retarget_samples(source, target, {}, map, source.reference_pose, 1, 0, out, report),
            HkxRetargetStatus::Ok);
  ASSERT_EQ(out.track_count, 3u);
  for (std::size_t bone = 0; bone < out.track_count; ++bone) {
    EXPECT_LT(rotation_angle(out.rotations[bone], target.reference_pose[bone].rotation), 2e-3f) << bone;
    expect_near_array(out.translations[bone], target.reference_pose[bone].translation, 1e-4f);
  }
}

// Detects a file written for an unknown blend, an unbound second clip, the wrong source rig, a mistyped bone or an empty map.
TEST(HkxRetargeting, RefusesWhatItCannotCarryAcrossAndWritesNothing) {
  const auto refusal = [](const std::vector<std::byte>& clip, const HkxSkeleton& source, const HkxRetargetOptions& options) {
    HkxRetarget result;
    const auto status = fo4::hkx::retarget_clip(clip, source, retarget_target(), options, result);
    EXPECT_TRUE(result.bytes.empty());
    EXPECT_FALSE(result.report.message.empty());
    return status;
  };
  EditSpec strange;
  strange.partitioned = false;
  strange.blend_hint = 3;
  EXPECT_EQ(refusal(editable_packfile(strange), retarget_source(), {}), HkxRetargetStatus::UnsupportedClip);
  EditSpec unbound;
  unbound.blend_hint = 0;
  unbound.partitioned = false;
  unbound.second_clip = true;
  EXPECT_EQ(refusal(editable_packfile(unbound), retarget_source(), {}), HkxRetargetStatus::BadClip);
  HkxSkeleton other = retarget_source();
  other.name = "Other";
  EXPECT_EQ(refusal(retargetable_packfile(), other, {}), HkxRetargetStatus::SkeletonMismatch);
  EXPECT_EQ(refusal(retargetable_packfile(), retarget_source(), {.bone_map = {{"Spine", "Tail"}}}),
            HkxRetargetStatus::BadBoneMap);
  EXPECT_EQ(refusal(retargetable_packfile(), retarget_source(), {.bone_map = {{"", "Root"}, {"", "HEAD"}}}),
            HkxRetargetStatus::BadBoneMap);
}

using fo4::hkx::HkxQsTransform;

using Offsets = std::vector<std::array<float, 3>>;

HkxSkeleton jointed_rig(const std::string& name, std::vector<std::string> bones, std::vector<std::int16_t> parents,
                        const Offsets& offsets) {
  HkxSkeleton rig;
  rig.name = name;
  rig.bone_names = std::move(bones);
  rig.parent_indices = std::move(parents);
  for (const auto& offset : offsets) rig.reference_pose.push_back({offset, {0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}});
  return rig;
}

HkxSkeleton leg_rig(const Offsets& offsets) {
  return jointed_rig("Rig", {"Root", "Pelvis", "Thigh", "Calf", "Foot"}, {-1, 0, 1, 2, 3}, offsets);
}

HkxSkeleton arm_rig(const Offsets& offsets) {
  return jointed_rig("Rig", {"Root", "Spine", "Upper", "Fore", "Hand", "Weapon"}, {-1, 0, 1, 2, 3, 1}, offsets);
}

HkxSkeleton gun_source() { return arm_rig({{0, 0, 0}, {0, 0, 10}, {5, 0, 0}, {4, 1, 0}, {4, -1, 0}, {10, 5, 0}}); }
HkxSkeleton gun_target() { return arm_rig({{0, 0, 0}, {0, 0, 10}, {6, 0, 0}, {7, 1.5f, 0}, {7, -1.5f, 0}, {12, 5, 0}}); }

std::array<float, 4> x_turn(float angle) { return {std::sin(angle / 2.0f), 0.0f, 0.0f, std::cos(angle / 2.0f)}; }

struct Sampled {
  HkxRetargetStatus status{HkxRetargetStatus::Ok};
  fo4::hkx::HkxRetargetReport report;
  std::vector<HkxQsTransform> pose;
};

Sampled sample_one(const HkxSkeleton& source, const HkxSkeleton& target, const HkxRetargetOptions& options,
                   std::span<const HkxQsTransform> source_local, std::int8_t blend_hint = 0) {
  Sampled result;
  fo4::hkx::HkxRetargetMap map;
  result.status = fo4::hkx::map_retarget_bones(source, target, options, map, result.report.message);
  if (result.status != HkxRetargetStatus::Ok) return result;
  fo4::hkx::HkxInterleavedAnimation out;
  result.status =
      fo4::hkx::retarget_samples(source, target, options, map, source_local, 1, blend_hint, out, result.report);
  for (std::size_t i = 0; i < out.rotations.size(); ++i) {
    result.pose.push_back({out.translations[i], out.rotations[i], out.scales[i]});
  }
  return result;
}

std::vector<HkxQsTransform> in_model_space(const HkxSkeleton& skeleton, std::span<const HkxQsTransform> local) {
  std::vector<HkxQsTransform> out;
  EXPECT_EQ(fo4::hkx::model_space_pose(skeleton, local, out), HkxStatus::Ok);
  return out;
}

// Detects pinned feet drifting when the target leg has other proportions, a knee that flips or a foot that loses its turn.
TEST(HkxRetargeting, PinnedFeetGoWhereTheSourceFeetGoScaledByLegLength) {
  const HkxSkeleton source = leg_rig({{0, 0, 0}, {0, 0, 10}, {0, 0, 0}, {0, 1, -5}, {0, -1, -5}});
  const HkxSkeleton target = leg_rig({{0, 0, 0}, {0, 0, 20}, {0, 0, 0}, {0, 2, -12}, {0, -2, -8}});
  std::vector<HkxQsTransform> squat = source.reference_pose;
  squat[2].rotation = x_turn(0.3f);
  squat[3].rotation = x_turn(-0.6f);
  const float leg_scale = (std::sqrt(148.0f) + std::sqrt(68.0f)) / (2.0f * std::sqrt(26.0f));
  const auto foot = in_model_space(source, squat)[4].translation;

  const Sampled loose = sample_one(source, target, {}, squat);
  const Sampled pinned = sample_one(source, target, {.feet = {{"Thigh", "Calf", "Foot"}}}, squat);
  ASSERT_EQ(pinned.status, HkxRetargetStatus::Ok) << pinned.report.message;
  ASSERT_EQ(pinned.pose.size(), 5u);
  const auto loose_model = in_model_space(target, loose.pose);
  const auto pinned_model = in_model_space(target, pinned.pose);

  EXPECT_GT(std::fabs(loose_model[4].translation[1] - leg_scale * foot[1]), 1.0f);
  expect_near_array(pinned_model[4].translation, {0.0f, leg_scale * foot[1], leg_scale * foot[2]}, 0.02f);
  EXPECT_GT(pinned_model[3].translation[1], 0.0f);
  EXPECT_LT(rotation_angle(pinned_model[4].rotation, loose_model[4].rotation), 2e-3f);
  EXPECT_NEAR(pinned.report.scale, leg_scale, 1e-4f);
  EXPECT_EQ(pinned.report.unreached, 0u);
}

// Detects a support hand left where the longer arm puts it, a grip that ignores its release distance or moves the weapon.
TEST(HkxRetargeting, AGrippingHandHoldsTheAnchorAndLetsGoByDistance) {
  const HkxSkeleton source = gun_source();
  const HkxSkeleton target = gun_target();
  const auto hand_with = [&](const HkxSkeleton& rig, std::optional<float> hold_within, std::optional<float> release_beyond) {
    const HkxRetargetOptions options{.grips = {{{"Upper", "Fore", "Hand"}, "Weapon", hold_within, release_beyond}}};
    const Sampled result = sample_one(source, rig, options, source.reference_pose);
    EXPECT_EQ(result.status, HkxRetargetStatus::Ok) << result.report.message;
    return std::pair{in_model_space(rig, result.pose), result.report.unreached};
  };
  const float held_at = std::sqrt(34.0f);

  const auto [held, held_missed] = hand_with(target, std::nullopt, std::nullopt);
  expect_near_array(held[4].translation, {15.0f, 0.0f, 10.0f}, 0.02f);
  expect_near_array(held[5].translation, {12.0f, 5.0f, 10.0f}, 1e-4f);
  EXPECT_GT(held[3].translation[1], 0.0f);
  EXPECT_EQ(held_missed, 0u);
  expect_near_array(hand_with(target, 0.0f, 1.0f).first[4].translation, {20.0f, 0.0f, 10.0f}, 0.02f);
  expect_near_array(hand_with(target, held_at - 1.0f, held_at + 1.0f).first[4].translation, {17.5f, 0.0f, 10.0f}, 0.02f);

  HkxSkeleton far = target;
  far.reference_pose[5].translation = {40.0f, 5.0f, 0.0f};
  const auto [stretched, stretched_missed] = hand_with(far, std::nullopt, std::nullopt);
  expect_near_array(stretched[4].translation, {6.0f + 2.0f * std::sqrt(51.25f), 0.0f, 10.0f}, 0.02f);
  EXPECT_EQ(stretched_missed, 1u);
}

// Detects a limb solved against itself, out of order, through an unmapped bone or with half a distance pair.
TEST(HkxRetargeting, RefusesALimbItCannotSolve) {
  const HkxSkeleton source = gun_source();
  const auto status_of = [&](const HkxRetargetOptions& options) {
    const Sampled result = sample_one(source, gun_target(), options, source.reference_pose);
    EXPECT_FALSE(result.report.message.empty());
    return result.status;
  };
  const fo4::hkx::HkxLimb arm{"Upper", "Fore", "Hand"};
  EXPECT_EQ(status_of({.grips = {{arm, "Hand"}}}), HkxRetargetStatus::BadLimb);
  EXPECT_EQ(status_of({.grips = {{arm, "Weapon", 1.0f}}}), HkxRetargetStatus::BadLimb);
  EXPECT_EQ(status_of({.grips = {{arm, "Weapon", 3.0f, 2.0f}}}), HkxRetargetStatus::BadLimb);
  EXPECT_EQ(status_of({.feet = {{"Hand", "Fore", "Upper"}}}), HkxRetargetStatus::BadLimb);
  EXPECT_EQ(status_of({.bone_map = {{"", "Fore"}}, .feet = {arm}}), HkxRetargetStatus::BadLimb);
}

// Detects a calibration pair that is ignored, applied to one side only or accepted with one pose missing.
TEST(HkxRetargeting, ACalibrationPairMapsTheSourcePoseOntoTheTargetPose) {
  const HkxSkeleton source = retarget_source();
  const HkxSkeleton target = retarget_target();
  HkxRetargetOptions options{.bone_map = {{"spine", "Neck"}}};
  options.source_pose = source.reference_pose;
  options.source_pose[1].rotation = x_turn(0.4f);
  options.target_pose = target.reference_pose;
  options.target_pose[1].rotation = z_turn(0.7f);
  options.target_pose[2].translation = {0.0f, 0.0f, 11.0f};

  const Sampled posed = sample_one(source, target, options, options.source_pose);
  ASSERT_EQ(posed.status, HkxRetargetStatus::Ok) << posed.report.message;
  ASSERT_EQ(posed.pose.size(), 3u);
  for (std::size_t bone = 0; bone < posed.pose.size(); ++bone) {
    EXPECT_LT(rotation_angle(posed.pose[bone].rotation, options.target_pose[bone].rotation), 2e-3f) << bone;
    expect_near_array(posed.pose[bone].translation, options.target_pose[bone].translation, 1e-4f);
  }
  const Sampled resting = sample_one(source, target, options, source.reference_pose);
  EXPECT_GT(rotation_angle(resting.pose[1].rotation, options.target_pose[1].rotation), 0.2f);

  options.target_pose.clear();
  EXPECT_EQ(sample_one(source, target, options, source.reference_pose).status, HkxRetargetStatus::BadPose);
}

// Detects a calibration pose read without the binding's track map, or taken from a clip of deltas.
TEST(HkxRetargeting, ReadsACalibrationPoseFromTheFirstFrameOfAClip) {
  std::vector<HkxQsTransform> pose;
  std::string message;
  ASSERT_EQ(fo4::hkx::read_retarget_pose(retargetable_packfile(), retarget_source(), pose, message), HkxRetargetStatus::Ok)
      << message;
  ASSERT_EQ(pose.size(), 3u);
  expect_near_array(pose[1].translation, {0.0f, 0.0f, 10.0f}, 1e-4f);
  expect_near_array(pose[2].translation, {1.0f, 1.0f, 0.0f}, 1e-4f);

  EditSpec additive;
  additive.partitioned = false;
  EXPECT_EQ(fo4::hkx::read_retarget_pose(editable_packfile(additive), retarget_source(), pose, message),
            HkxRetargetStatus::BadPose);
  EXPECT_TRUE(pose.empty());
  EXPECT_FALSE(message.empty());
}

// Detects an additive delta copied onto other bone axes, layered in the wrong order or given feet pinning.
TEST(HkxRetargeting, AdditiveDeltasTurnWithTheTargetsBoneAxesInBothBlendOrders) {
  const HkxSkeleton source = retarget_source();
  HkxSkeleton target = retarget_target();
  target.reference_pose[2].rotation = z_turn(1.0f);
  const std::vector<HkxQsTransform> delta = [] {
    std::vector<HkxQsTransform> out(3, {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}});
    out[2].rotation = x_turn(0.3f);
    return out;
  }();
  const std::array<float, 4> turned{std::sin(0.15f) * std::cos(1.0f), -std::sin(0.15f) * std::sin(1.0f), 0.0f,
                                    std::cos(0.15f)};
  const HkxRetargetOptions options{.bone_map = {{"spine", "Neck"}}, .feet = {{"Root", "Neck", "HEAD"}}};
  for (const auto& [hint, expected] : {std::pair{std::int8_t{2}, turned}, std::pair{std::int8_t{1}, x_turn(0.3f)}}) {
    const Sampled result = sample_one(source, target, options, delta, hint);
    ASSERT_EQ(result.status, HkxRetargetStatus::Ok) << result.report.message;
    ASSERT_EQ(result.pose.size(), 3u);
    EXPECT_TRUE(result.report.additive);
    EXPECT_TRUE(result.report.limbs_skipped);
    EXPECT_LT(rotation_angle(result.pose[0].rotation, {0.0f, 0.0f, 0.0f, 1.0f}), 2e-3f);
    EXPECT_LT(rotation_angle(result.pose[1].rotation, {0.0f, 0.0f, 0.0f, 1.0f}), 2e-3f);
    EXPECT_LT(rotation_angle(result.pose[2].rotation, expected), 2e-3f) << static_cast<int>(hint);
    for (const HkxQsTransform& bone : result.pose) expect_near_array(bone.translation, {0.0f, 0.0f, 0.0f}, 1e-3f);
  }
}

// Detects an additive clip that is refused, written as a full pose or given another blend hint.
TEST(HkxRetargeting, CarriesAnAdditiveClipAsDeltas) {
  EditSpec spec;
  spec.partitioned = false;
  HkxRetarget result;
  ASSERT_EQ(fo4::hkx::retarget_clip(editable_packfile(spec), retarget_source(), retarget_target(), {}, result),
            HkxRetargetStatus::Ok)
      << result.report.message;
  EXPECT_TRUE(result.report.additive);

  HkxPackfile after;
  ASSERT_EQ(read_packfile(result.bytes, after), HkxStatus::Ok);
  fo4::hkx::HkxAnimation moved;
  ASSERT_EQ(fo4::hkx::read_animation(after, moved), HkxStatus::Ok);
  HkxAnimationBinding binding;
  ASSERT_EQ(fo4::hkx::read_binding(after, binding), HkxStatus::Ok);
  EXPECT_EQ(binding.blend_hint, 1);
  ASSERT_EQ(moved.tracks.size(), 2u);
  for (std::size_t frame = 0; frame < kEditFrames; ++frame) {
    const auto step = static_cast<float>(frame);
    expect_near_array(moved.tracks[0].translations[frame], {20.0f * step, 0.0f, -2.0f * step}, 0.05f);
    expect_near_array(moved.tracks[1].translations[frame], {20.0f * step + 2.0f, 2.0f, -2.0f * step}, 0.05f);
    EXPECT_LT(rotation_angle(moved.tracks[1].rotations[frame], z_turn(0.2f * step)), 0.01f) << frame;
  }
}

// Detects a file with two clips that is refused, half retargeted or has its shared root motion scaled twice.
TEST(HkxRetargeting, RetargetsEveryClipAndScalesSharedRootMotionOnce) {
  EditSpec spec;
  spec.blend_hint = 0;
  spec.partitioned = false;
  spec.second_bound_clip = true;
  HkxRetarget result;
  ASSERT_EQ(fo4::hkx::retarget_clip(editable_packfile(spec), retarget_source(), retarget_target(), {}, result),
            HkxRetargetStatus::Ok)
      << result.report.message;
  EXPECT_EQ(result.report.clips, 2u);
  EXPECT_EQ(result.report.frames, 2 * kEditFrames);

  HkxPackfile after;
  ASSERT_EQ(read_packfile(result.bytes, after), HkxStatus::Ok);
  std::size_t bindings = 0;
  for (std::size_t i = 0; i < after.objects.size(); ++i) {
    if (after.objects[i].class_name != "hkaAnimationBinding") continue;
    ++bindings;
    HkxAnimationBinding binding;
    ASSERT_EQ(fo4::hkx::read_binding(after, i, binding), HkxStatus::Ok);
    EXPECT_EQ(binding.original_skeleton_name, "Tall");
    ASSERT_TRUE(binding.animation_offset.has_value());
    for (std::size_t clip = 0; clip < after.objects.size(); ++clip) {
      if (after.objects[clip].offset != *binding.animation_offset) continue;
      fo4::hkx::HkxAnimation moved;
      ASSERT_EQ(fo4::hkx::read_animation(after, clip, moved), HkxStatus::Ok);
      fo4::hkx::HkxExtractedMotion motion;
      ASSERT_EQ(fo4::hkx::read_extracted_motion(after, clip, motion), HkxStatus::Ok);
      ASSERT_EQ(moved.tracks.size(), 2u);
      expect_near_array(moved.tracks[1].translations[4], {82.0f, 2.0f, -8.0f}, 0.05f);
      ASSERT_EQ(motion.samples.size(), kEditFrames);
      EXPECT_NEAR(motion.samples[4][1], 16.0f, 1e-4f);
    }
  }
  EXPECT_EQ(bindings, 2u);
}

// Detects a PS4 clip that is refused, or read with PC member offsets and retargeted into other values.
TEST(HkxRetargeting, ReadsAPs4ClipAndWritesTheSameResultAsFromPc) {
  EditSpec spec;
  spec.blend_hint = 0;
  spec.partitioned = false;
  spec.extra_reference = false;
  std::vector<std::byte> pc = editable_packfile(spec);
  const std::string version = "hk_2014.1.0-r1";
  for (std::size_t i = 0; i < version.size(); ++i) pc[0x28 + i] = static_cast<std::byte>(version[i]);
  const auto ps4 = fo4::hkx::convert_packfile_platform(pc, fo4::hkx::HkxPlatform::Ps4);
  ASSERT_EQ(ps4.status, fo4::hkx::HkxPackfileConvertStatus::Ok) << ps4.reason;
  ASSERT_TRUE(fo4::hkx::is_ps4_packfile(ps4.bytes));

  HkxRetarget from_ps4;
  HkxRetarget from_pc;
  ASSERT_EQ(fo4::hkx::retarget_clip(ps4.bytes, retarget_source(), retarget_target(), {}, from_ps4), HkxRetargetStatus::Ok)
      << from_ps4.report.message;
  ASSERT_EQ(fo4::hkx::retarget_clip(pc, retarget_source(), retarget_target(), {}, from_pc), HkxRetargetStatus::Ok);
  EXPECT_TRUE(from_ps4.report.converted_from_ps4);
  EXPECT_FALSE(from_pc.report.converted_from_ps4);
  EXPECT_FALSE(fo4::hkx::is_ps4_packfile(from_ps4.bytes));

  HkxPackfile first;
  HkxPackfile second;
  ASSERT_EQ(read_packfile(from_ps4.bytes, first), HkxStatus::Ok);
  ASSERT_EQ(read_packfile(from_pc.bytes, second), HkxStatus::Ok);
  fo4::hkx::HkxAnimation a;
  fo4::hkx::HkxAnimation b;
  ASSERT_EQ(fo4::hkx::read_animation(first, a), HkxStatus::Ok);
  ASSERT_EQ(fo4::hkx::read_animation(second, b), HkxStatus::Ok);
  ASSERT_EQ(a.tracks.size(), b.tracks.size());
  for (std::size_t track = 0; track < a.tracks.size(); ++track) {
    EXPECT_EQ(a.tracks[track].translations, b.tracks[track].translations) << track;
    EXPECT_EQ(a.tracks[track].rotations, b.tracks[track].rotations) << track;
  }
}

}  // namespace
