#include "assets_test_common.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/nif/nif.hpp"
#include "nif_build.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"
#include "real_data_plugins.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace test_collision_lint_suite {

using fo4::test::assets_common::lower;

namespace {

using fo4::nif::CollisionIssue;
using nif_build::Block;
using nif_build::Writer;

constexpr std::uint32_t k_box_crc = 0x064003D4U;
constexpr std::uint16_t k_owner_flags = 0x80;
constexpr std::size_t k_constraint_root_array = 0x50;
constexpr std::size_t k_constraint_root_count = 0x58;
constexpr std::size_t k_constraint_binding = 0x70;
constexpr std::size_t k_compound_array = 0x60;
constexpr std::size_t k_compound_instance = 0x70;
constexpr std::size_t k_compound_child = 0x50;
constexpr std::size_t k_compound_size = 0xF0;

fo4::nif::HknpPackfile box_struct(std::uint32_t packed_filter = 1) {
  fo4::nif::HknpStaticBody body;
  body.packed_filter = packed_filter;
  return fo4::nif::author_hknp_static_body(fo4::nif::make_hknp_box({0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, k_box_crc),
                                           body);
}

std::vector<std::byte> box_packfile(std::uint32_t packed_filter = 1) {
  return fo4::nif::write_hknp_packfile(box_struct(packed_filter));
}

std::size_t box_shape_object(const fo4::nif::HknpPackfile& pack) {
  const auto& root = pack.objects.front();
  std::uint32_t cinfo = 0;
  for (const auto& fixup : root.local) {
    if (fixup.source == 0x40) cinfo = fixup.target;
  }
  for (const auto& fixup : root.global) {
    if (fixup.source == cinfo) return fixup.object;
  }
  throw std::runtime_error("box packfile has no body shape");
}

fo4::nif::HknpPackfile compound_struct(const std::string& cls) {
  auto pack = box_struct();
  const auto shape = box_shape_object(pack);
  std::uint32_t cinfo = 0;
  for (const auto& fixup : pack.objects.front().local) {
    if (fixup.source == 0x40) cinfo = fixup.target;
  }
  fo4::nif::HknpPackObject compound;
  compound.class_name = cls;
  compound.bytes.assign(k_compound_size, std::byte{0});
  compound.bytes[k_compound_array + 8] = std::byte{1};
  compound.local.push_back({static_cast<std::uint32_t>(k_compound_array), static_cast<std::uint32_t>(k_compound_instance)});
  compound.global.push_back({static_cast<std::uint32_t>(k_compound_instance + k_compound_child), static_cast<std::uint32_t>(shape)});
  pack.classes.push_back({0x5EEDF00DU, cls});
  pack.objects.push_back(compound);
  const auto compound_index = static_cast<std::uint32_t>(pack.objects.size() - 1);
  for (auto& fixup : pack.objects.front().global) {
    if (fixup.source == cinfo) fixup.object = compound_index;
  }
  return pack;
}

fo4::nif::HknpPackfile constraint_struct() {
  fo4::nif::HknpPackfile pack;
  pack.classes = {{0x00C0FFEEU, "hknpPhysicsSystemData"}, {0x0BADF00DU, "hkpBallAndSocketConstraintData"}};
  fo4::nif::HknpPackObject root;
  root.class_name = "hknpPhysicsSystemData";
  root.bytes.assign(k_constraint_binding + 0x18, std::byte{0});
  root.bytes[k_constraint_root_count] = std::byte{1};
  root.local.push_back({static_cast<std::uint32_t>(k_constraint_root_array), static_cast<std::uint32_t>(k_constraint_binding)});
  root.global.push_back({static_cast<std::uint32_t>(k_constraint_binding), 1U});
  fo4::nif::HknpPackObject constraint;
  constraint.class_name = "hkpBallAndSocketConstraintData";
  constraint.bytes.assign(0x30, std::byte{0});
  constraint.bytes[0x20] = std::byte{0x1d};
  pack.objects = {root, constraint};
  return pack;
}

fo4::nif::HknpPackfile renamed_shape_struct() {
  auto pack = box_struct();
  const auto shape = box_shape_object(pack);
  const auto old_name = pack.objects[shape].class_name;
  for (auto& cls : pack.classes) {
    if (cls.name == old_name) cls.name = "hknpMoppBvTreeShape";
  }
  for (auto& object : pack.objects) {
    if (object.class_name == old_name) object.class_name = "hknpMoppBvTreeShape";
  }
  return pack;
}

Block node_block(std::int32_t collision, const std::vector<std::int32_t>& extras,
                 const std::vector<std::int32_t>& children) {
  Writer w;
  w.i32(-1);
  w.u32(static_cast<std::uint32_t>(extras.size()));
  for (const auto extra : extras) w.i32(extra);
  w.i32(-1);
  w.u32(0);
  w.transform(fo4::nif::Transform{});
  w.i32(collision);
  w.u32(static_cast<std::uint32_t>(children.size()));
  for (const auto child : children) w.i32(child);
  return Block{"NiNode", w.bytes()};
}

Block object_block(std::int32_t target, std::int32_t data, std::uint32_t body) {
  Writer w;
  w.i32(target);
  w.u16(k_owner_flags);
  w.i32(data);
  w.u32(body);
  return Block{"bhkNPCollisionObject", w.bytes()};
}

Block system_block(const std::vector<std::byte>& packfile) {
  Writer w;
  w.u32(static_cast<std::uint32_t>(packfile.size()));
  w.append(packfile);
  return Block{"bhkPhysicsSystem", w.bytes()};
}

Block bsx_block(std::uint32_t flags) {
  Writer w;
  w.i32(-1);
  w.u32(flags);
  return Block{"BSXFlags", w.bytes()};
}

std::vector<std::byte> collision_nif(const std::vector<std::byte>& packfile, std::int32_t target, std::int32_t data,
                                     std::uint32_t body, std::uint32_t bsx_flags,
                                     const std::vector<std::int32_t>& root_extras = {4}) {
  return nif_build::build_nif({}, {node_block(-1, root_extras, {1}), node_block(2, {}, {}), object_block(target, data, body),
                                   system_block(packfile), bsx_block(bsx_flags)},
                              {0});
}

std::vector<std::byte> two_bsx_nif(std::uint32_t first_flags, std::uint32_t second_flags) {
  return nif_build::build_nif({}, {node_block(-1, {4, 5}, {1}), node_block(2, {}, {}), object_block(1, 3, 0),
                                   system_block(box_packfile()), bsx_block(first_flags), bsx_block(second_flags)},
                              {0});
}

std::vector<fo4::nif::CollisionFinding> findings(const std::vector<std::byte>& bytes) {
  return fo4::nif::lint_collision(fo4::nif::read_nif(bytes));
}

void expect_exactly(const std::vector<std::byte>& bytes, CollisionIssue issue, std::uint32_t block) {
  const auto found = findings(bytes);
  ASSERT_EQ(found.size(), 1U);
  EXPECT_TRUE(found[0].issue == issue);
  EXPECT_EQ(found[0].block, block);
}

bool has_finding(const std::vector<std::byte>& bytes, CollisionIssue issue, std::uint32_t block) {
  const auto found = findings(bytes);
  return std::any_of(found.begin(), found.end(), [issue, block](const fo4::nif::CollisionFinding& finding) {
    return finding.issue == issue && finding.block == block;
  });
}

}

TEST(CollisionLint, AWellFormedBoxCollisionHasNoFindings) {
  EXPECT_TRUE(findings(collision_nif(box_packfile(), 1, 3, 0, 2)).empty());
}

TEST(CollisionLint, ReportsAnObjectWhoseTargetIsNotANode) {
  expect_exactly(collision_nif(box_packfile(), -1, 3, 0, 2), CollisionIssue::dangling_object, 2);
}

TEST(CollisionLint, ReportsAnObjectWhoseSystemIsMissing) {
  EXPECT_TRUE(has_finding(collision_nif(box_packfile(), 1, -1, 0, 2), CollisionIssue::dangling_object, 2));
}

TEST(CollisionLint, ReportsASystemThatNoObjectNames) {
  const auto nif = nif_build::build_nif({}, {node_block(-1, {}, {}), system_block(box_packfile())}, {0});
  expect_exactly(nif, CollisionIssue::system_without_object, 1);
}

TEST(CollisionLint, ReportsABodyIdPastTheEndOfItsSystem) {
  expect_exactly(collision_nif(box_packfile(), 1, 3, 1, 2), CollisionIssue::body_out_of_range, 2);
}

TEST(CollisionLint, ReportsABodyOnLayerZero) {
  expect_exactly(collision_nif(box_packfile(0), 1, 3, 0, 2), CollisionIssue::layer_zero, 3);
}

TEST(CollisionLint, ReportsCollisionWithoutTheBsxHavokFlag) {
  expect_exactly(collision_nif(box_packfile(), 1, 3, 0, 0), CollisionIssue::bsx_mismatch, 2);
}

TEST(CollisionLint, AnOrphanedBsxHavokFlagDoesNotSatisfyTheLint) {
  expect_exactly(collision_nif(box_packfile(), 1, 3, 0, 2, {}), CollisionIssue::bsx_mismatch, 2);
}

TEST(CollisionLint, BsxHavokWithoutCollisionIsNotAFinding) {
  const auto nif = nif_build::build_nif({}, {node_block(-1, {1}, {}), bsx_block(2)}, {0});
  EXPECT_TRUE(findings(nif).empty());
}

TEST(CollisionLint, ReportsAHavokBitOnlyOnALaterBsxFlagsOfTheRoot) {
  expect_exactly(two_bsx_nif(0, 2), CollisionIssue::bsx_mismatch, 2);
  EXPECT_TRUE(findings(two_bsx_nif(2, 0)).empty());
}

TEST(CollisionLint, ReportsACompoundWithOneChild) {
  expect_exactly(collision_nif(fo4::nif::write_hknp_packfile(compound_struct("hknpDynamicCompoundShape")), 1, 3, 0, 2),
                 CollisionIssue::one_child_compound, 3);
}

TEST(CollisionLint, OneChildStaticCompoundIsNotAFinding) {
  EXPECT_TRUE(findings(collision_nif(fo4::nif::write_hknp_packfile(compound_struct("hknpStaticCompoundShape")), 1, 3, 0, 2)).empty());
}

TEST(CollisionLint, ReportsAShapeClassTheDecoderDoesNotHandle) {
  expect_exactly(collision_nif(fo4::nif::write_hknp_packfile(renamed_shape_struct()), 1, 3, 0, 2),
                 CollisionIssue::unsupported_shape, 3);
}

TEST(CollisionLint, ReportsAConstraintAtomTheWalkCannotRead) {
  EXPECT_TRUE(has_finding(collision_nif(fo4::nif::write_hknp_packfile(constraint_struct()), 1, 3, 0, 2),
                          CollisionIssue::unread_atom, 3));
}

TEST(CollisionLint, ReportsAPayloadThatIsNotAPackfile) {
  expect_exactly(collision_nif(std::vector<std::byte>(16, std::byte{0x41}), 1, 3, 0, 2),
                 CollisionIssue::undecodable_system, 3);
}

TEST(CollisionLint, ACompoundWithAChildCountButNoPayloadIsUndecodable) {
  auto pack = compound_struct("hknpStaticCompoundShape");
  pack.objects.back().local.clear();
  expect_exactly(collision_nif(fo4::nif::write_hknp_packfile(pack), 1, 3, 0, 2), CollisionIssue::undecodable_system, 3);
}

TEST(CollisionLint, AConstraintListWithACountButNoPayloadIsUndecodable) {
  auto pack = constraint_struct();
  pack.objects.front().local.clear();
  expect_exactly(collision_nif(fo4::nif::write_hknp_packfile(pack), 1, 3, 0, 2), CollisionIssue::undecodable_system, 3);
}

TEST(CollisionLint, ABodyListWithACountButNoPayloadIsUndecodable) {
  auto pack = box_struct();
  pack.objects.front().local.clear();
  expect_exactly(collision_nif(fo4::nif::write_hknp_packfile(pack), 1, 3, 0, 2), CollisionIssue::undecodable_system, 3);
}

TEST(CollisionLint, AMotionOrInertiaListWithACountButNoPayloadIsUndecodable) {
  for (const std::uint32_t field : {0x20U, 0x30U}) {
    fo4::nif::HknpSystemBody body;
    body.shape = fo4::nif::make_hknp_box({}, {1.0f, 1.0f, 1.0f}, k_box_crc);
    body.mass = 1.0f;
    auto pack = fo4::nif::author_hknp_system({body});
    auto& local = pack.objects.front().local;
    local.erase(std::remove_if(local.begin(), local.end(),
                               [field](const auto& fixup) { return fixup.source == field; }),
                local.end());
    expect_exactly(collision_nif(fo4::nif::write_hknp_packfile(pack), 1, 3, 0, 2), CollisionIssue::undecodable_system, 3);
  }
}

TEST(CollisionLintRealData, VanillaSampleHasNoStructuralFindings) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  }

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  constexpr std::size_t k_stride = 37;
  std::size_t nifs = 0;
  std::size_t with_collision = 0;
  std::size_t failures = 0;
  std::map<CollisionIssue, std::size_t> counts;
  std::string first_failure;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); i += k_stride) {
      const auto& path = reader.entries()[i].path;
      if (lower(path).size() < 4 || lower(path).substr(lower(path).size() - 4) != ".nif") continue;
      ++nifs;
      try {
        const auto nif = fo4::nif::read_nif(reader.extract(i));
        const auto found = fo4::nif::lint_collision(nif);
        if (!found.empty()) ++with_collision;
        for (const auto& finding : found) {
          ++counts[finding.issue];
          if (first_failure.empty()) first_failure = path + " block " + std::to_string(finding.block);
        }
      } catch (const fo4::parse_error& error) {
        ++failures;
        if (first_failure.empty()) first_failure = path + ": " + error.parse_message();
      }
    }
  }

  std::cout << "nifs " << nifs << ", nifs with findings " << with_collision << ", parse failures " << failures << '\n';
  for (const auto& [issue, count] : counts) {
    std::cout << "issue " << static_cast<int>(issue) << " count " << count << '\n';
  }
  if (!first_failure.empty()) std::cout << "first finding: " << first_failure << '\n';
  EXPECT_EQ(counts[CollisionIssue::dangling_object], 0U);
  EXPECT_EQ(counts[CollisionIssue::system_without_object], 0U);
  EXPECT_EQ(counts[CollisionIssue::body_out_of_range], 0U);
  EXPECT_EQ(counts[CollisionIssue::bsx_mismatch], 0U);
  EXPECT_EQ(counts[CollisionIssue::undecodable_system], 0U);
  EXPECT_EQ(counts[CollisionIssue::layer_zero], 0U);
  EXPECT_EQ(counts[CollisionIssue::one_child_compound], 0U);
  EXPECT_EQ(failures, 0U) << first_failure;
  EXPECT_GT(nifs, 0U);
}

}  // namespace test_collision_lint_suite

namespace test_collision_plain_suite {

namespace {

using fo4::nif::HknpShape;
using fo4::nif::HknpShapeKind;
using fo4::nif::HknpSystem;
using fo4::nif::HknpVec3;
using fo4::nif::PlainCollision;
using fo4::nif::PlainShapeKind;

fo4::nif::CollisionBlob blob_of(const fo4::nif::HknpPackfile& pack) {
  fo4::nif::CollisionBlob blob;
  blob.type = "bhkPhysicsSystem";
  blob.bytes = fo4::nif::write_hknp_packfile(pack);
  return blob;
}

PlainCollision plain_of(const fo4::nif::HknpPackfile& pack) {
  const std::vector<fo4::nif::CollisionBlob> blobs{blob_of(pack)};
  return fo4::nif::build_plain_collision(blobs);
}

void expect_near3(const std::array<float, 3>& got, const std::array<float, 3>& want, float tolerance = 1.0e-4f) {
  for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(got[k], want[k], tolerance) << "axis " << k;
}

HknpShape sphere_at(const HknpVec3& centre, float radius) {
  HknpShape shape;
  shape.kind = HknpShapeKind::sphere;
  shape.class_name = "hknpSphereShape";
  shape.point_a = centre;
  shape.radius = radius;
  return shape;
}

fo4::nif::HknpCompoundChild child_of(HknpShape shape, const fo4::nif::HknpInstance& placement) {
  fo4::nif::HknpCompoundChild child;
  child.shape = std::move(shape);
  child.placement = placement;
  return child;
}

HknpSystem mesh_system(const fo4::nif::HknpVec3& scale) {
  HknpSystem system;
  HknpShape mesh;
  mesh.kind = HknpShapeKind::compressed_mesh;
  mesh.material_crc = 5;
  mesh.mesh_vertices = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 2}};
  fo4::nif::HknpMeshTriangle quad;
  quad.indices = {0, 1, 2, 3};
  quad.quad = true;
  quad.material_crc = 9;
  fo4::nif::HknpMeshTriangle triangle;
  triangle.indices = {3, 2, 1, 0};
  triangle.material_crc = 11;
  mesh.mesh_triangles = {quad, triangle};
  system.shapes.push_back(mesh);
  fo4::nif::HknpBody body;
  body.shape = 0;
  body.shape_object = 0;
  if (scale != HknpVec3{1, 1, 1}) {
    HknpShape compound;
    compound.kind = HknpShapeKind::compound;
    fo4::nif::HknpInstance instance;
    instance.scale = scale;
    instance.shape = 0;
    instance.child_object = 0;
    compound.instances.push_back(instance);
    system.shapes.push_back(compound);
    body.shape = 1;
  }
  system.bodies.push_back(body);
  return system;
}

}

TEST(CollisionPlain, BoxKeepsCentreExtentsMaterialAndLayerInEngineAxes) {
  fo4::nif::HknpStaticBody body;
  body.position = {10.0f, 20.0f, 30.0f};
  body.packed_filter = 0x0A0000F5U;
  const auto plain =
      plain_of(fo4::nif::author_hknp_static_body(fo4::nif::make_hknp_box({1, 2, 3}, {0.5f, 0.25f, 0.125f}, 77U), body));
  ASSERT_EQ(plain.shapes.size(), 1U);
  ASSERT_EQ(plain.bodies.size(), 1U);
  EXPECT_EQ(plain.undecodable_systems, 0U);
  const auto& shape = plain.shapes[0];
  EXPECT_EQ(shape.kind, PlainShapeKind::box);
  expect_near3(shape.origin, {1.0f, 3.0f, -2.0f});
  expect_near3(shape.half_extents, {0.5f, 0.125f, 0.25f});
  EXPECT_EQ(shape.material, 77U);
  EXPECT_EQ(shape.basis, (std::array<float, 9>{1, 0, 0, 0, 1, 0, 0, 0, 1}));
  const auto& placed = plain.bodies[0];
  EXPECT_EQ(placed.packed_filter, 0x0A0000F5U);
  EXPECT_EQ(placed.layer, 0x75U);
  EXPECT_FALSE(placed.dynamic);
  EXPECT_FALSE(placed.has_mass);
  EXPECT_FALSE(placed.has_center_of_mass);
  expect_near3(placed.origin, {10.0f, 30.0f, -20.0f});
  EXPECT_EQ(placed.first_shape, 0U);
  EXPECT_EQ(placed.shape_count, 1U);
}

TEST(CollisionPlain, SphereAndCapsuleEndsFollowTheAxisSwap) {
  const auto sphere = plain_of(fo4::nif::author_hknp_static_body(sphere_at({2, 3, 4}, 0.5f), {}));
  ASSERT_EQ(sphere.shapes.size(), 1U);
  EXPECT_EQ(sphere.shapes[0].kind, PlainShapeKind::sphere);
  expect_near3(sphere.shapes[0].origin, {2.0f, 4.0f, -3.0f});
  EXPECT_NEAR(sphere.shapes[0].radius, 0.5f, 1.0e-6f);

  HknpShape capsule;
  capsule.kind = HknpShapeKind::capsule;
  capsule.class_name = "hknpCapsuleShape";
  capsule.radius = 0.5f;
  capsule.point_a = {0, 0, 0};
  capsule.point_b = {0, 0, 2};
  const auto round = plain_of(fo4::nif::author_hknp_static_body(capsule, {}));
  ASSERT_EQ(round.shapes.size(), 1U);
  EXPECT_EQ(round.shapes[0].kind, PlainShapeKind::capsule);
  expect_near3(round.shapes[0].point_a, {0.0f, 0.0f, 0.0f});
  expect_near3(round.shapes[0].point_b, {0.0f, 2.0f, 0.0f});
  EXPECT_NEAR(round.shapes[0].radius, 0.5f, 1.0e-5f);
}

TEST(CollisionPlain, ACapsuleWithEqualEndPointsIsASphereAtThatPoint) {
  const auto capsule_with = [](const HknpVec3& a, const HknpVec3& b) {
    HknpShape capsule;
    capsule.kind = HknpShapeKind::capsule;
    capsule.class_name = "hknpCapsuleShape";
    capsule.radius = 0.5f;
    capsule.point_a = a;
    capsule.point_b = b;
    return plain_of(fo4::nif::author_hknp_static_body(capsule, {}));
  };
  const auto same = capsule_with({1, 2, 3}, {1, 2, 3});
  ASSERT_EQ(same.shapes.size(), 1U);
  EXPECT_EQ(same.shapes[0].kind, PlainShapeKind::sphere);
  expect_near3(same.shapes[0].origin, {1.0f, 3.0f, -2.0f});
  expect_near3(same.shapes[0].point_a, {0.0f, 0.0f, 0.0f}, 0.0f);
  expect_near3(same.shapes[0].point_b, {0.0f, 0.0f, 0.0f}, 0.0f);
  EXPECT_NEAR(same.shapes[0].radius, 0.5f, 1.0e-5f);

  const auto near = capsule_with({1, 2, 3}, {1, 2, 3.000005f});
  ASSERT_EQ(near.shapes.size(), 1U);
  EXPECT_EQ(near.shapes[0].kind, PlainShapeKind::sphere);

  const auto apart = capsule_with({1, 2, 3}, {1, 2, 3.0001f});
  ASSERT_EQ(apart.shapes.size(), 1U);
  EXPECT_EQ(apart.shapes[0].kind, PlainShapeKind::capsule);
}

TEST(CollisionPlain, ConvexHullKeepsPointsAndMargin) {
  HknpShape convex;
  convex.kind = HknpShapeKind::convex;
  convex.class_name = "hknpConvexShape";
  convex.shape_flags = 0x01000143U;
  convex.convex_radius = 0.04f;
  convex.material_crc = 3U;
  convex.vertices = {{0, 0, 0}, {1, 0, 0}, {0, 2, 0}, {0, 0, 3}};
  const auto plain = plain_of(fo4::nif::author_hknp_static_body(convex, {}));
  ASSERT_EQ(plain.shapes.size(), 1U);
  const auto& shape = plain.shapes[0];
  EXPECT_EQ(shape.kind, PlainShapeKind::convex_hull);
  EXPECT_FLOAT_EQ(shape.margin, 0.04f);
  const std::vector<float> want{0, 0, 0, 1, 0, 0, 0, 0, -2, 0, 3, 0};
  ASSERT_EQ(shape.points.size(), want.size());
  for (std::size_t i = 0; i < want.size(); ++i) EXPECT_NEAR(shape.points[i], want[i], 1.0e-6f) << i;
}

TEST(CollisionPlain, CompoundInstanceRotatesScalesThenMoves) {
  fo4::nif::HknpInstance placement;
  placement.rotation_rows = {{{0, -1, 0}, {1, 0, 0}, {0, 0, 1}}};
  placement.translation = {0, 0, 3};
  placement.scale = {2, 2, 2};
  const auto plain = plain_of(fo4::nif::author_hknp_compound_body(
      {child_of(fo4::nif::make_hknp_box({1, 0, 0}, {0.5f, 0.25f, 0.125f}, 1U), placement)}, {}));
  ASSERT_EQ(plain.shapes.size(), 1U);
  const auto& shape = plain.shapes[0];
  EXPECT_EQ(shape.kind, PlainShapeKind::box);
  expect_near3(shape.origin, {0.0f, 3.0f, -2.0f});
  expect_near3(shape.half_extents, {1.0f, 0.25f, 0.5f});
  const std::array<float, 9> want{0, 0, 1, 0, 1, 0, -1, 0, 0};
  for (std::size_t i = 0; i < want.size(); ++i) EXPECT_NEAR(shape.basis[i], want[i], 1.0e-5f) << i;
}

TEST(CollisionPlain, NonUniformScaleMakesAHullForABoxAndSkipsASphere) {
  fo4::nif::HknpInstance stretched;
  stretched.scale = {1, 2, 1};
  const auto boxed = plain_of(fo4::nif::author_hknp_compound_body(
      {child_of(fo4::nif::make_hknp_box({0, 0, 0}, {1, 1, 1}, 1U), stretched)}, {}));
  ASSERT_EQ(boxed.shapes.size(), 1U);
  EXPECT_EQ(boxed.shapes[0].kind, PlainShapeKind::convex_hull);
  ASSERT_EQ(boxed.shapes[0].points.size(), 24U);
  float widest_z = 0.0f;
  for (std::size_t i = 2; i < 24; i += 3) widest_z = std::max(widest_z, std::fabs(boxed.shapes[0].points[i]));
  EXPECT_NEAR(widest_z, 1.98f, 1.0e-4f);

  const auto round =
      plain_of(fo4::nif::author_hknp_compound_body({child_of(sphere_at({0, 0, 0}, 1.0f), stretched)}, {}));
  EXPECT_TRUE(round.shapes.empty());
  EXPECT_EQ(round.skipped_shapes, 1U);
  ASSERT_EQ(round.bodies.size(), 1U);
  EXPECT_EQ(round.bodies[0].shape_count, 0U);
  EXPECT_EQ(round.bodies[0].skipped_shapes, 1U);
}

TEST(CollisionPlain, DynamicBodyCarriesMassAndCentreAndStaticCarriesNone) {
  fo4::nif::HknpSystemBody dynamic;
  dynamic.shape = fo4::nif::make_hknp_box({0.5f, 0, 0}, {1, 1, 1}, 1U);
  dynamic.mass = 4.0f;
  fo4::nif::HknpSystemBody fixed;
  fixed.shape = fo4::nif::make_hknp_box({}, {1, 1, 1}, 1U);
  const auto plain = plain_of(fo4::nif::author_hknp_system({dynamic, fixed}));
  ASSERT_EQ(plain.bodies.size(), 2U);
  EXPECT_TRUE(plain.bodies[0].dynamic);
  EXPECT_TRUE(plain.bodies[0].has_mass);
  EXPECT_NEAR(plain.bodies[0].mass, 4.0f, 1.0e-3f);
  ASSERT_TRUE(plain.bodies[0].has_center_of_mass);
  expect_near3(plain.bodies[0].center_of_mass, {0.5f, 0.0f, 0.0f}, 1.0e-3f);
  EXPECT_FALSE(plain.bodies[1].dynamic);
  EXPECT_FALSE(plain.bodies[1].has_mass);
  EXPECT_FALSE(plain.bodies[1].has_center_of_mass);
  EXPECT_EQ(plain.bodies[1].first_shape, 1U);
}

TEST(CollisionPlain, AnUndecodableSystemIsCountedAndTheOthersKeepTheirIndex) {
  fo4::nif::CollisionBlob junk;
  junk.type = "bhkPhysicsSystem";
  junk.bytes.assign(0x100, std::byte{0});
  const std::vector<fo4::nif::CollisionBlob> blobs{
      junk, blob_of(fo4::nif::author_hknp_static_body(fo4::nif::make_hknp_box({}, {1, 1, 1}, 1U), {}))};
  const auto plain = fo4::nif::build_plain_collision(blobs);
  EXPECT_EQ(plain.undecodable_systems, 1U);
  ASSERT_EQ(plain.bodies.size(), 1U);
  EXPECT_EQ(plain.bodies[0].system, 1U);
  ASSERT_EQ(plain.shapes.size(), 1U);
  EXPECT_EQ(plain.shapes[0].system, 1U);
}

TEST(CollisionPlain, MeshSplitsQuadsKeepsMaterialsAndSwapsAxes) {
  PlainCollision plain;
  fo4::nif::append_plain_collision(mesh_system({1, 1, 1}), 0, plain);
  ASSERT_EQ(plain.shapes.size(), 1U);
  const auto& mesh = plain.shapes[0];
  EXPECT_EQ(mesh.kind, PlainShapeKind::triangle_mesh);
  EXPECT_EQ(mesh.material, 5U);
  EXPECT_EQ(mesh.indices, (std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3, 3, 2, 1}));
  EXPECT_EQ(mesh.triangle_materials, (std::vector<std::uint32_t>{9, 9, 11}));
  ASSERT_EQ(mesh.points.size(), 12U);
  EXPECT_EQ(std::vector<float>(mesh.points.begin() + 9, mesh.points.end()), (std::vector<float>{0, 2, -1}));
}

TEST(CollisionPlain, AMirroredPlacementFlipsTriangleWinding) {
  PlainCollision plain;
  fo4::nif::append_plain_collision(mesh_system({-1, 1, 1}), 0, plain);
  ASSERT_EQ(plain.shapes.size(), 1U);
  EXPECT_EQ(plain.shapes[0].indices, (std::vector<std::uint32_t>{0, 2, 1, 0, 3, 2, 3, 1, 2}));
  EXPECT_FLOAT_EQ(plain.shapes[0].points[3], -1.0f);
}

TEST(CollisionPlain, AnUnsupportedBodyShapeIsCountedAsSkipped) {
  HknpSystem system;
  fo4::nif::HknpBody body;
  body.shape = -1;
  body.shape_object = 3;
  system.bodies.push_back(body);
  PlainCollision plain;
  fo4::nif::append_plain_collision(system, 0, plain);
  EXPECT_EQ(plain.skipped_shapes, 1U);
  ASSERT_EQ(plain.bodies.size(), 1U);
  EXPECT_EQ(plain.bodies[0].shape_count, 0U);
  EXPECT_EQ(plain.bodies[0].skipped_shapes, 1U);
}

TEST(CollisionPlain, DecodesPackedFilterBodyMetadataInertiaConstraintsBonesAndBoneMap) {
  HknpSystem system;
  fo4::nif::HknpShape shape;
  shape.kind = fo4::nif::HknpShapeKind::convex;
  shape.has_mass_properties = true;
  shape.mass_properties.mass = 7.5f;
  shape.mass_properties.center = {1.0f, 2.0f, 3.0f};
  system.shapes.push_back(shape);

  fo4::nif::HknpBody body;
  body.shape = 0;
  body.packed_filter = (0x1234U << 16) | 0x8000U | (0x15U << 8) | 0x2AU;
  body.flags = 0x55AAU;
  body.quality = 3U;
  body.material_slot = 2U;
  body.material_flags = 0x11U;
  body.resolved_material_crc = 0xCAFEBABEU;
  body.dynamic = true;
  body.motion_index = 0U;
  system.bodies.push_back(body);

  fo4::nif::HknpDynInertia inertia;
  inertia.inverse_mass = 0.25f;
  inertia.mass = 4.0f;
  inertia.density = 1.5f;
  inertia.inverse_inertia = {0.1f, 0.2f, 0.3f};
  inertia.center = {0.2f, 0.4f, 0.6f};
  inertia.orientation = {0.0f, 0.7071f, 0.0f, 0.7071f};
  inertia.motion_properties_id = 9U;
  system.inertias.push_back(inertia);

  fo4::nif::HknpConstraint constraint;
  constraint.child_body = 1;
  constraint.parent_body = 0;
  constraint.kind = "hkpRagdollConstraintData";
  constraint.breakable = true;
  constraint.break_threshold = 12.5f;
  constraint.has_frames = true;
  constraint.pivot_a = {1.0f, 0.0f, 0.0f};
  constraint.pivot_b = {0.0f, 1.0f, 0.0f};
  constraint.rotation_a = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
  constraint.rotation_b = {{{0, -1, 0}, {1, 0, 0}, {0, 0, 1}}};
  constraint.twist = {true, -0.5f, 0.5f, 0.9f};
  constraint.cone = {true, 0.0f, 0.8f, 0.7f};
  constraint.plane = {true, -0.3f, 0.4f, 0.6f};
  constraint.hinge = {false, 0.0f, 0.0f, 1.0f};
  constraint.friction = 2.0f;
  constraint.motor_enabled = true;
  constraint.linear_limit = {true, -1.0f, 2.0f, 0.5f};
  constraint.linear_motor_enabled = true;
  constraint.setup_stabilization = true;
  constraint.ball_socket_method = 2U;
  constraint.unread_atom = 42U;
  system.constraints.push_back(constraint);

  fo4::nif::HknpBone bone;
  bone.parent = -1;
  bone.translation = {3.0f, 4.0f, 5.0f};
  bone.translation_w = 1.0f;
  bone.rotation = {0.0f, 0.0f, 0.7071f, 0.7071f};
  bone.scale = {1.0f, 2.0f, 3.0f};
  bone.scale_w = 1.0f;
  bone.lock_translation = true;
  system.bones.push_back(bone);

  system.bone_to_body = {0, -1, 1};

  PlainCollision plain;
  fo4::nif::append_plain_collision(system, 0, plain);

  ASSERT_EQ(plain.bodies.size(), 1U);
  const auto& b = plain.bodies[0];
  EXPECT_EQ(b.packed_filter, body.packed_filter);
  EXPECT_EQ(b.layer, 0x2AU);
  EXPECT_EQ(b.biped_part, 0x15U);
  EXPECT_TRUE(b.no_collide_cc);
  EXPECT_EQ(b.system_group, 0x1234U);
  EXPECT_EQ(b.flags, 0x55AAU);
  EXPECT_EQ(b.quality, 3U);
  EXPECT_EQ(b.material_slot, 2U);
  EXPECT_EQ(b.material_flags, 0x11U);
  EXPECT_EQ(b.resolved_material_crc, 0xCAFEBABEU);
  ASSERT_TRUE(b.has_inertia);
  EXPECT_FLOAT_EQ(b.inverse_mass, 0.25f);
  EXPECT_FLOAT_EQ(b.mass, 4.0f);
  EXPECT_FLOAT_EQ(b.density, 1.5f);
  expect_near3(b.inverse_inertia, {0.1f, 0.2f, 0.3f});
  EXPECT_FLOAT_EQ(b.inertia_orientation[1], 0.7071f);
  EXPECT_FLOAT_EQ(b.inertia_orientation[3], 0.7071f);
  EXPECT_EQ(b.motion_properties_id, 9U);

  ASSERT_EQ(plain.constraints.size(), 1U);
  const auto& c = plain.constraints[0];
  EXPECT_EQ(c.system, 0U);
  EXPECT_EQ(c.child_body, 1);
  EXPECT_EQ(c.parent_body, 0);
  EXPECT_EQ(c.kind, "hkpRagdollConstraintData");
  EXPECT_TRUE(c.breakable);
  EXPECT_FLOAT_EQ(c.break_threshold, 12.5f);
  EXPECT_TRUE(c.has_frames);
  expect_near3(c.pivot_a, {1.0f, 0.0f, 0.0f});
  EXPECT_FLOAT_EQ(c.rotation_b[1], -1.0f);
  EXPECT_TRUE(c.twist.present);
  EXPECT_FLOAT_EQ(c.twist.max, 0.5f);
  EXPECT_TRUE(c.linear_limit.present);
  EXPECT_FLOAT_EQ(c.linear_limit.max, 2.0f);
  EXPECT_TRUE(c.motor_enabled);
  EXPECT_TRUE(c.linear_motor_enabled);
  EXPECT_TRUE(c.setup_stabilization);
  EXPECT_EQ(c.ball_socket_method, 2U);
  EXPECT_EQ(c.unread_atom, 42U);

  ASSERT_EQ(plain.bones.size(), 1U);
  const auto& bn = plain.bones[0];
  EXPECT_EQ(bn.system, 0U);
  EXPECT_EQ(bn.parent, -1);
  expect_near3(bn.translation, {3.0f, 4.0f, 5.0f});
  EXPECT_FLOAT_EQ(bn.translation_w, 1.0f);
  EXPECT_FLOAT_EQ(bn.rotation[2], 0.7071f);
  expect_near3(bn.scale, {1.0f, 2.0f, 3.0f});
  EXPECT_TRUE(bn.lock_translation);

  ASSERT_EQ(plain.bone_to_body.size(), 1U);
  EXPECT_EQ(plain.bone_to_body[0], (std::vector<std::int32_t>{0, -1, 1}));

  // Fallback center_of_mass from shape mass properties when inertia mass is 0.
  system.inertias[0].mass = 0.0f;
  system.inertias[0].inverse_mass = 0.0f;
  PlainCollision fallback;
  fo4::nif::append_plain_collision(system, 0, fallback);
  ASSERT_EQ(fallback.bodies.size(), 1U);
  EXPECT_TRUE(fallback.bodies[0].has_mass);
  EXPECT_FLOAT_EQ(fallback.bodies[0].mass, 7.5f);
  EXPECT_TRUE(fallback.bodies[0].has_inertia);
  EXPECT_FLOAT_EQ(fallback.bodies[0].inverse_mass, 0.0f);
  EXPECT_FLOAT_EQ(fallback.bodies[0].inertia_mass, 0.0f);
  EXPECT_TRUE(fallback.bodies[0].has_center_of_mass);
  expect_near3(fallback.bodies[0].center_of_mass, {1.0f, 3.0f, -2.0f});
}

TEST(CollisionPlain, FillPhysicsResolvesMotionViaInertiaMotionPropertiesId) {
  HknpSystem system;
  HknpShape shape = sphere_at({0.0f, 0.0f, 0.0f}, 0.5f);
  shape.shape_flags = 0x12345678U;
  system.shapes.push_back(shape);

  // Two motions, three inertias (inertias.size() > motions.size()).
  fo4::nif::HknpDynMotion motion0;
  motion0.gravity_factor = 0.25f;
  motion0.linear_damping = 0.1f;
  motion0.angular_damping = 0.2f;
  motion0.max_linear_velocity = 10.0f;
  motion0.max_angular_velocity = 5.0f;

  fo4::nif::HknpDynMotion motion1;
  motion1.gravity_factor = 2.5f;
  motion1.linear_damping = 0.75f;
  motion1.angular_damping = 0.85f;
  motion1.max_linear_velocity = 42.0f;
  motion1.max_angular_velocity = 18.0f;
  system.motions = {motion0, motion1};

  fo4::nif::HknpDynInertia inertia0;
  inertia0.motion_properties_id = 1;  // maps body motion_index 0 -> motions[1]
  fo4::nif::HknpDynInertia inertia1;
  inertia1.motion_properties_id = 0;  // maps body motion_index 1 -> motions[0]
  fo4::nif::HknpDynInertia inertia2;
  inertia2.motion_properties_id = 9;  // out of range for motions (size 2)
  system.inertias = {inertia0, inertia1, inertia2};

  fo4::nif::HknpBody body0;
  body0.shape = 0;
  body0.dynamic = true;
  body0.motion_index = 0;
  body0.trigger_manifold_tolerance = 7;
  body0.friction_combine_policy = 1;
  body0.restitution_combine_policy = 2;
  body0.welding_tolerance = 0.05f;
  body0.max_contact_impulse = 100.0f;
  body0.fraction_of_clipped_impulse_to_apply = 0.5f;
  body0.mass_changer_category = 3;
  body0.mass_changer_heavy_object_factor = 4.0f;
  body0.soft_contact_force_factor = 0.25f;
  body0.soft_contact_damp_factor = 0.5f;
  body0.soft_contact_separation_velocity = 12;
  body0.surface_velocity_object = 42;
  body0.disabling_collisions_between_cvx_cvx_dynamic_objects_distance = 0.125f;

  fo4::nif::HknpBody body1;
  body1.shape = 0;
  body1.dynamic = true;
  body1.motion_index = 1;

  fo4::nif::HknpBody body2;
  body2.shape = 0;
  body2.dynamic = true;
  body2.motion_index = 2;  // inertia2.motion_properties_id = 9 (invalid)

  system.bodies = {body0, body1, body2};
  system.unsupported.push_back({"hknpExternMeshShape", 17});

  PlainCollision plain;
  fo4::nif::append_plain_collision(system, 3, plain);

  ASSERT_EQ(plain.bodies.size(), 3U);
  ASSERT_EQ(plain.shapes.size(), 3U);
  EXPECT_EQ(plain.shapes[0].shape_flags, 0x12345678U);

  // body0 must resolve to motions[1], NOT motions[0].
  EXPECT_TRUE(plain.bodies[0].has_motion);
  EXPECT_FLOAT_EQ(plain.bodies[0].gravity_factor, 2.5f);
  EXPECT_FLOAT_EQ(plain.bodies[0].linear_damping, 0.75f);
  EXPECT_FLOAT_EQ(plain.bodies[0].angular_damping, 0.85f);
  EXPECT_FLOAT_EQ(plain.bodies[0].max_linear_velocity, 42.0f);
  EXPECT_FLOAT_EQ(plain.bodies[0].max_angular_velocity, 18.0f);

  // body0 material fields.
  EXPECT_EQ(plain.bodies[0].trigger_manifold_tolerance, 7U);
  EXPECT_EQ(plain.bodies[0].friction_combine_policy, 1U);
  EXPECT_EQ(plain.bodies[0].restitution_combine_policy, 2U);
  EXPECT_FLOAT_EQ(plain.bodies[0].welding_tolerance, 0.05f);
  EXPECT_FLOAT_EQ(plain.bodies[0].max_contact_impulse, 100.0f);
  EXPECT_FLOAT_EQ(plain.bodies[0].fraction_of_clipped_impulse_to_apply, 0.5f);
  EXPECT_EQ(plain.bodies[0].mass_changer_category, 3U);
  EXPECT_FLOAT_EQ(plain.bodies[0].mass_changer_heavy_object_factor, 4.0f);
  EXPECT_FLOAT_EQ(plain.bodies[0].soft_contact_force_factor, 0.25f);
  EXPECT_FLOAT_EQ(plain.bodies[0].soft_contact_damp_factor, 0.5f);
  EXPECT_EQ(plain.bodies[0].soft_contact_separation_velocity, 12U);
  EXPECT_EQ(plain.bodies[0].surface_velocity_object, 42U);
  EXPECT_FLOAT_EQ(plain.bodies[0].disabling_collisions_between_cvx_cvx_dynamic_objects_distance, 0.125f);

  // body1 must resolve to motions[0].
  EXPECT_TRUE(plain.bodies[1].has_motion);
  EXPECT_FLOAT_EQ(plain.bodies[1].gravity_factor, 0.25f);
  EXPECT_FLOAT_EQ(plain.bodies[1].max_linear_velocity, 10.0f);

  // body2 has motion_properties_id out of range -> has_motion must be false.
  EXPECT_FALSE(plain.bodies[2].has_motion);

  // Unsupported shapes exported with system index.
  ASSERT_EQ(plain.unsupported_shapes.size(), 1U);
  EXPECT_EQ(plain.unsupported_shapes[0].system, 3U);
  EXPECT_EQ(plain.unsupported_shapes[0].class_name, "hknpExternMeshShape");
  EXPECT_EQ(plain.unsupported_shapes[0].object, 17U);
}

TEST(CollisionPlain, BuildPlainCollisionTransfersUnsupportedShapesWithSystemIndex) {
  const auto valid = blob_of(fo4::nif::author_hknp_static_body(sphere_at({0.0f, 0.0f, 0.0f}, 0.5f), {}));
  auto bad_pack = fo4::nif::author_hknp_static_body(sphere_at({0.0f, 0.0f, 0.0f}, 0.5f), {});
  for (auto& cls : bad_pack.classes) {
    if (cls.name == "hknpSphereShape") cls.name = "hknpMoppBvTreeShape";
  }
  for (auto& object : bad_pack.objects) {
    if (object.class_name == "hknpSphereShape") object.class_name = "hknpMoppBvTreeShape";
  }
  const std::vector<fo4::nif::CollisionBlob> blobs{valid, blob_of(bad_pack)};
  const auto plain = fo4::nif::build_plain_collision(blobs);
  EXPECT_EQ(plain.undecodable_systems, 0U);
  ASSERT_EQ(plain.unsupported_shapes.size(), 1U);
  EXPECT_EQ(plain.unsupported_shapes[0].system, 1U);
  EXPECT_EQ(plain.unsupported_shapes[0].class_name, "hknpMoppBvTreeShape");
}

}  // namespace test_collision_plain_suite
