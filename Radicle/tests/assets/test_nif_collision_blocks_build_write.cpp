#include "fo4/core/error.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/nif/nif.hpp"
#include "hknp_test_support.hpp"
#include "nif_build.hpp"
#include "nif_fixture.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace test_nif_collision_blocks_suite {

namespace {

using nif_build::Block;
using nif_build::Writer;

Block collision_block(std::string type, const std::vector<std::uint8_t>& payload) {
  Writer w;
  w.u32(static_cast<std::uint32_t>(payload.size()));
  for (const auto value : payload) w.u8(value);
  return Block{std::move(type), w.bytes()};
}

Block raw_block(std::string type, const std::vector<std::uint8_t>& body) {
  Writer w;
  for (const auto value : body) w.u8(value);
  return Block{std::move(type), w.bytes()};
}

std::vector<std::byte> blob_bytes(const std::vector<std::uint8_t>& values) {
  std::vector<std::byte> out;
  out.reserve(values.size());
  for (const auto value : values) out.push_back(std::byte{value});
  return out;
}

Block collision_object_block(std::int32_t target,
                             std::int32_t data,
                             std::uint32_t body_id,
                             std::uint16_t flags = 0) {
  Writer w;
  w.i32(target);
  w.u16(flags);
  w.i32(data);
  w.u32(body_id);
  return Block{"bhkNPCollisionObject", w.bytes()};
}

}

TEST(NifCollision, ReadsPhysicsAndRagdollBlobsInBlockOrder) {
  const auto nif = fo4::nif::read_nif(
      nif_build::build_nif({}, {collision_block("bhkPhysicsSystem", {0x57, 0xE0, 0xE0, 0x57}),
                              collision_block("bhkRagdollSystem", {0x01, 0x02, 0x03})},
                           {}));
  const auto blobs = fo4::nif::read_collision_blobs(nif);
  ASSERT_EQ(blobs.size(), 2U);
  EXPECT_EQ(blobs[0].block, 0U);
  EXPECT_EQ(blobs[0].type, "bhkPhysicsSystem");
  EXPECT_EQ(blobs[0].bytes, blob_bytes({0x57, 0xE0, 0xE0, 0x57}));
  EXPECT_EQ(blobs[1].block, 1U);
  EXPECT_EQ(blobs[1].type, "bhkRagdollSystem");
  EXPECT_EQ(blobs[1].bytes, blob_bytes({0x01, 0x02, 0x03}));
}

TEST(NifCollision, ReadsAZeroLengthPayloadAsAnEmptyBlob) {
  const auto nif = fo4::nif::read_nif(nif_build::build_nif({}, {collision_block("bhkPhysicsSystem", {})}, {}));
  const auto blobs = fo4::nif::read_collision_blobs(nif);
  ASSERT_EQ(blobs.size(), 1U);
  EXPECT_EQ(blobs[0].block, 0U);
  EXPECT_TRUE(blobs[0].bytes.empty());
}

TEST(NifCollision, IgnoresTrailingBytesAfterTheDeclaredLength) {
  Writer w;
  w.u32(2);
  w.u8(0xAA);
  w.u8(0xBB);
  w.u8(0x00);
  w.u8(0x00);
  const auto nif = fo4::nif::read_nif(nif_build::build_nif({}, {Block{"bhkPhysicsSystem", w.bytes()}}, {}));
  const auto blobs = fo4::nif::read_collision_blobs(nif);
  ASSERT_EQ(blobs.size(), 1U);
  EXPECT_EQ(blobs[0].bytes, blob_bytes({0xAA, 0xBB}));
}

TEST(NifCollision, IgnoresBlocksThatAreNotCollisionSystems) {
  const auto nif = fo4::nif::read_nif(
      nif_build::build_nif({}, {collision_block("BSClothExtraData", {0x01, 0x02})}, {}));
  EXPECT_TRUE(fo4::nif::read_collision_blobs(nif).empty());
}

TEST(NifCollision, RejectsABlockShorterThanItsLengthPrefix) {
  const auto nif = fo4::nif::read_nif(
      nif_build::build_nif({}, {raw_block("bhkPhysicsSystem", {0x01, 0x00, 0x00})}, {}));
  nif_build::expect_parse_error([&] { fo4::nif::read_collision_blobs(nif); },
                                "collision block is shorter than its length prefix");
}

TEST(NifCollision, RejectsADeclaredLengthPastTheEndOfItsBlock) {
  const auto nif = fo4::nif::read_nif(
      nif_build::build_nif({}, {raw_block("bhkPhysicsSystem", {0x09, 0x00, 0x00, 0x00, 0xAA, 0xBB})}, {}));
  nif_build::expect_parse_error([&] { fo4::nif::read_collision_blobs(nif); },
                                "collision blob length runs past the end of its block");
}

TEST(NifCollision, AttachesTheOwningObjectFlagsSystemBodyIdAndTarget) {
  const auto nif = fo4::nif::read_nif(nif_build::build_nif(
      {"collision"},
      {nif_build::named_node_block("NiNode", 0, {}, {}),
       collision_block("bhkPhysicsSystem", {0x57, 0xE0, 0xE0, 0x57}),
       collision_object_block(0, 1, 0x1234, 0x0003)},
      {0}));
  const auto blobs = fo4::nif::read_collision_blobs(nif);
  ASSERT_EQ(blobs.size(), 1U);
  EXPECT_EQ(blobs[0].owner, 2);
  EXPECT_EQ(blobs[0].flags, std::uint16_t{0x0003});
  EXPECT_EQ(blobs[0].system_ref, 1);
  EXPECT_EQ(blobs[0].body_id, 0x1234U);
  EXPECT_EQ(blobs[0].target, 0);
  ASSERT_EQ(blobs[0].target_node, 0);
  EXPECT_EQ(nif.nodes()[static_cast<std::size_t>(blobs[0].target_node)].name, "collision");
}

TEST(NifCollision, AttachesAnObjectThatPrecedesItsSystem) {
  const auto nif = fo4::nif::read_nif(nif_build::build_nif(
      {"node"}, {collision_object_block(2, 1, 5), collision_block("bhkPhysicsSystem", {0x01}),
           nif_build::node_block("NiNode", {}, {})},
      {}));
  const auto blobs = fo4::nif::read_collision_blobs(nif);
  ASSERT_EQ(blobs.size(), 1U);
  EXPECT_EQ(blobs[0].owner, 0);
  EXPECT_EQ(blobs[0].body_id, 5U);
  EXPECT_EQ(blobs[0].target, 2);
  EXPECT_EQ(blobs[0].target_node, 0);
}

TEST(NifCollision, KeepsASystemWithoutAnObjectUnattributed) {
  const auto nif = fo4::nif::read_nif(
      nif_build::build_nif({}, {collision_block("bhkRagdollSystem", {0x01})}, {}));
  const auto blobs = fo4::nif::read_collision_blobs(nif);
  ASSERT_EQ(blobs.size(), 1U);
  EXPECT_EQ(blobs[0].owner, -1);
  EXPECT_EQ(blobs[0].flags, std::uint16_t{0});
  EXPECT_EQ(blobs[0].system_ref, -1);
  EXPECT_EQ(blobs[0].body_id, 0U);
  EXPECT_EQ(blobs[0].target, -1);
  EXPECT_EQ(blobs[0].target_node, -1);
}

TEST(NifCollision, IgnoresAnObjectWhoseDataIsNotACollisionSystem) {
  const auto nif = fo4::nif::read_nif(
      nif_build::build_nif({"node"}, {collision_block("bhkPhysicsSystem", {0x01}),
                                nif_build::node_block("NiNode", {}, {}), collision_object_block(1, 1, 9)},
                           {}));
  const auto blobs = fo4::nif::read_collision_blobs(nif);
  ASSERT_EQ(blobs.size(), 1U);
  EXPECT_EQ(blobs[0].owner, -1);
  EXPECT_EQ(blobs[0].flags, std::uint16_t{0});
  EXPECT_EQ(blobs[0].system_ref, -1);
  EXPECT_EQ(blobs[0].body_id, 0U);
}

TEST(NifCollision, KeepsTheFirstOfTwoObjectsNamingTheSameSystem) {
  const auto nif = fo4::nif::read_nif(nif_build::build_nif(
      {}, {collision_block("bhkPhysicsSystem", {0x01}), collision_object_block(-1, 0, 7),
           collision_object_block(-1, 0, 9)},
      {}));
  const auto blobs = fo4::nif::read_collision_blobs(nif);
  ASSERT_EQ(blobs.size(), 1U);
  EXPECT_EQ(blobs[0].owner, 1);
  EXPECT_EQ(blobs[0].system_ref, 0);
  EXPECT_EQ(blobs[0].body_id, 7U);
}

TEST(NifCollision, KeepsEveryObjectNamingASharedSystem) {
  const auto nif = fo4::nif::read_nif(nif_build::build_nif(
      {"a", "b"},
      {nif_build::named_node_block("NiNode", 0, {}, {}), nif_build::named_node_block("NiNode", 1, {}, {}),
       collision_object_block(0, 4, 7), collision_object_block(1, 4, 9), collision_block("bhkPhysicsSystem", {0x01})},
      {0}));
  const auto blobs = fo4::nif::read_collision_blobs(nif);
  ASSERT_EQ(blobs.size(), 1U);
  EXPECT_EQ(blobs[0].owner, 2);
  EXPECT_EQ(blobs[0].body_id, 7U);
  ASSERT_EQ(blobs[0].owners.size(), 2U);
  EXPECT_EQ(blobs[0].owners[0].owner, 2);
  EXPECT_EQ(blobs[0].owners[0].body_id, 7U);
  EXPECT_EQ(blobs[0].owners[0].target_node, 0);
  EXPECT_EQ(blobs[0].owners[1].owner, 3);
  EXPECT_EQ(blobs[0].owners[1].body_id, 9U);
  EXPECT_EQ(blobs[0].owners[1].target, 1);
  EXPECT_EQ(blobs[0].owners[1].target_node, 1);
}

TEST(NifCollision, IgnoresATargetOutsideTheBlockTable) {
  const auto nif = fo4::nif::read_nif(nif_build::build_nif(
      {}, {collision_block("bhkPhysicsSystem", {0x01}), collision_object_block(99, 0, 3)}, {}));
  const auto blobs = fo4::nif::read_collision_blobs(nif);
  ASSERT_EQ(blobs.size(), 1U);
  EXPECT_EQ(blobs[0].owner, 1);
  EXPECT_EQ(blobs[0].body_id, 3U);
  EXPECT_EQ(blobs[0].target, -1);
  EXPECT_EQ(blobs[0].target_node, -1);
}

TEST(NifCollision, RejectsACollisionObjectShorterThanItsFields) {
  const auto nif = fo4::nif::read_nif(nif_build::build_nif(
      {}, {raw_block("bhkNPCollisionObject", {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00})}, {}));
  nif_build::expect_parse_error([&] { fo4::nif::read_collision_blobs(nif); },
                                "collision object is shorter than its fields");
}

}  // namespace test_nif_collision_blocks_suite

namespace test_nif_collision_build_suite {

namespace {

constexpr float k_scale = fo4::nif::k_hknp_game_units_per_metre;
constexpr float k_half = 0.5f;

std::vector<float> cube_vertices() {
  std::vector<float> out;
  for (const float x : {-k_half, k_half}) {
    for (const float y : {-k_half, k_half}) {
      for (const float z : {-k_half, k_half}) out.insert(out.end(), {x, y, z});
    }
  }
  return out;
}

std::vector<std::uint16_t> cube_triangles() {
  return {0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1, 2, 3, 7, 2, 7, 6,
          0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3};
}

}

TEST(CollisionBuild, BuildsAnExactConvexHullFromACube) {
  const auto hull = fo4::nif::build_convex_hull_from_mesh(cube_vertices(), cube_triangles(), 0x1234U);
  EXPECT_EQ(hull.shape.kind, fo4::nif::HknpShapeKind::convex);
  EXPECT_EQ(hull.shape.class_name, "hknpConvexShape");
  EXPECT_EQ(hull.shape.shape_flags, fo4::nif::k_convex_shape_flags);
  EXPECT_EQ(hull.shape.convex_radius, 0.0f);
  EXPECT_TRUE(hull.shape.faces.empty());
  EXPECT_TRUE(hull.shape.planes.empty());
  EXPECT_EQ(hull.shape.vertices.size(), 8U);
  EXPECT_EQ(hull.distinct_positions, 8U);
  EXPECT_EQ(hull.face_indices.size(), 36U);
  EXPECT_EQ(hull.triangles_considered, 12U);
  EXPECT_NEAR(hull.nearest_face_distance_metres, k_half / k_scale, 1e-7);
  EXPECT_NEAR(hull.volume_metres3, std::pow(1.0f / k_scale, 3.0f), 1e-9);
  EXPECT_EQ(hull.shape.material_crc, 0x1234U);
  for (const auto& vertex : hull.shape.vertices) {
    for (const float axis : vertex) EXPECT_NEAR(std::fabs(axis), k_half / k_scale, 1e-7);
  }
  for (const auto index : hull.face_indices) {
    EXPECT_LT(static_cast<std::size_t>(index), hull.shape.vertices.size());
  }
  EXPECT_EQ(hull.face_indices[0], 0U);
  EXPECT_EQ(hull.face_indices[1], 1U);
  EXPECT_EQ(hull.face_indices[2], 3U);
}

TEST(CollisionBuild, RefusesARotatedFlatQuadWhoseAabbIsNotThin) {
  const std::vector<float> verts{1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f / 3.0f, 1.0f / 3.0f, 1.0f / 3.0f};
  const std::vector<std::uint16_t> tris{0, 1, 2, 0, 2, 3};
  EXPECT_THROW(fo4::nif::build_convex_hull_from_mesh(verts, tris, 0), std::invalid_argument);
}

TEST(CollisionBuild, BuildsATetrahedronWithItsCentroidFaceDistanceInMetres) {
  const std::vector<float> verts{0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1};
  const std::vector<std::uint16_t> tris{0, 2, 1, 0, 1, 3, 0, 3, 2, 1, 2, 3};
  const auto hull = fo4::nif::build_convex_hull_from_mesh(verts, tris, 0);
  EXPECT_EQ(hull.shape.vertices.size(), 4U);
  EXPECT_EQ(hull.shape.convex_radius, 0.0f);
  EXPECT_EQ(hull.face_indices.size(), 12U);
  EXPECT_NEAR(hull.nearest_face_distance_metres, 0.14433756 / k_scale, 1e-7);
}

TEST(CollisionBuild, KeepsANonZeroOriginHullPositioned) {
  const std::vector<float> offset{100.0f, 200.0f, 300.0f};
  auto verts = cube_vertices();
  for (std::size_t i = 0; i + 2 < verts.size(); i += 3) {
    verts[i] += offset[0];
    verts[i + 1] += offset[1];
    verts[i + 2] += offset[2];
  }
  const auto hull = fo4::nif::build_convex_hull_from_mesh(verts, cube_triangles(), 0);
  EXPECT_EQ(hull.shape.vertices.size(), 8U);
  EXPECT_NEAR(hull.nearest_face_distance_metres, k_half / k_scale, 1e-7);
  for (const auto& vertex : hull.shape.vertices) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      EXPECT_NEAR(std::fabs(vertex[axis] - offset[axis] / k_scale), k_half / k_scale, 1e-5);
    }
  }
}

TEST(CollisionBuild, DeduplicatesSplitRenderVerticesBeforeTheVertexCap) {
  const auto base = cube_vertices();
  const auto base_tris = cube_triangles();
  std::vector<float> verts;
  std::vector<std::uint16_t> tris;
  for (std::size_t copy = 0; copy < 40; ++copy) {
    verts.insert(verts.end(), base.begin(), base.end());
    for (const auto index : base_tris) {
      tris.push_back(static_cast<std::uint16_t>(index + 8 * copy));
    }
  }
  const auto hull = fo4::nif::build_convex_hull_from_mesh(verts, tris, 0);
  const auto single = fo4::nif::build_convex_hull_from_mesh(base, base_tris, 0);
  EXPECT_EQ(hull.distinct_positions, 8U);
  EXPECT_EQ(hull.shape.vertices.size(), 8U);
  EXPECT_EQ(hull.face_indices.size(), 3U * 12U);
  EXPECT_NEAR(hull.volume_metres3, single.volume_metres3, 1e-9);
  for (const auto index : hull.face_indices) {
    EXPECT_LT(static_cast<std::size_t>(index), hull.shape.vertices.size());
  }
}

TEST(CollisionBuild, IgnoresUnreferencedVerticesBeforeTheHull) {
  const auto base = cube_vertices();
  const auto base_tris = cube_triangles();
  std::vector<float> verts{9.0f, 9.0f, 9.0f, 8.0f, 8.0f, 8.0f};
  verts.insert(verts.end(), base.begin(), base.end());
  std::vector<std::uint16_t> tris;
  for (const auto index : base_tris) tris.push_back(static_cast<std::uint16_t>(index + 2));
  const auto hull = fo4::nif::build_convex_hull_from_mesh(verts, tris, 0);
  EXPECT_EQ(hull.shape.vertices.size(), 8U);
  EXPECT_EQ(hull.face_indices[0], 0U);
  EXPECT_EQ(hull.face_indices[1], 1U);
  EXPECT_EQ(hull.face_indices[2], 3U);
  for (const auto index : hull.face_indices) {
    EXPECT_LT(static_cast<std::size_t>(index), 8U);
  }
}

TEST(CollisionBuild, RefusesANonConvexMeshThatDropsAReferencedVertex) {
  auto verts = cube_vertices();
  verts.insert(verts.end(), {0.0f, 0.0f, 0.0f});
  auto tris = cube_triangles();
  tris.insert(tris.end(), {0, 8, 1, 2, 8, 3});
  EXPECT_THROW(fo4::nif::build_convex_hull_from_mesh(verts, tris, 0), std::invalid_argument);
}

TEST(CollisionBuild, RefusesAnAxisAlignedFlatMesh) {
  const std::vector<float> verts{0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0};
  const std::vector<std::uint16_t> tris{0, 1, 2, 0, 2, 3};
  EXPECT_THROW(fo4::nif::build_convex_hull_from_mesh(verts, tris, 0), std::invalid_argument);
}

TEST(CollisionBuild, RefusesInvalidInputs) {
  const std::vector<float> verts{0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1};
  const std::vector<std::uint16_t> out_of_range{0, 1, 9};
  const std::vector<std::uint16_t> one_face{0, 2, 1};
  const std::vector<std::uint16_t> partial_face{0, 1};
  const std::vector<float> empty_verts;
  const std::vector<std::uint16_t> empty_tris;
  EXPECT_THROW(fo4::nif::build_convex_hull_from_mesh(verts, out_of_range, 0), std::invalid_argument);
  auto bad = verts;
  bad[4] = std::numeric_limits<float>::quiet_NaN();
  EXPECT_THROW(fo4::nif::build_convex_hull_from_mesh(bad, one_face, 0), std::invalid_argument);
  EXPECT_THROW(fo4::nif::build_convex_hull_from_mesh(empty_verts, empty_tris, 0), std::invalid_argument);
  EXPECT_THROW(fo4::nif::build_convex_hull_from_mesh(verts, partial_face, 0), std::invalid_argument);
  EXPECT_THROW(fo4::nif::build_convex_hull_from_mesh(verts, one_face, 0, -1.0f), std::invalid_argument);
  EXPECT_THROW(fo4::nif::build_convex_hull_from_mesh(verts, one_face, 0, 1e-3f, 0.0f), std::invalid_argument);
}

TEST(CollisionBuild, AcceptsAToleranceOfZeroByClampingIt) {
  const auto clamped = fo4::nif::build_convex_hull_from_mesh(cube_vertices(), cube_triangles(), 0, 0.0f);
  const auto defaulted = fo4::nif::build_convex_hull_from_mesh(cube_vertices(), cube_triangles(), 0);
  EXPECT_EQ(clamped.shape.vertices, defaulted.shape.vertices);
  EXPECT_EQ(clamped.face_indices, defaulted.face_indices);
}

TEST(CollisionBuild, IsDeterministicAcrossBuilds) {
  const auto first = fo4::nif::build_convex_hull_from_mesh(cube_vertices(), cube_triangles(), 0);
  const auto second = fo4::nif::build_convex_hull_from_mesh(cube_vertices(), cube_triangles(), 0);
  EXPECT_EQ(first.shape.vertices, second.shape.vertices);
  EXPECT_EQ(first.face_indices, second.face_indices);
}

TEST(CollisionBuild, AcceptsExactlyTwoHundredAndFiftyFiveHullVertices) {
  constexpr std::size_t k_ring = 127;
  std::vector<float> verts;
  for (const float z : {-1.0f, 1.0f}) {
    for (std::size_t i = 0; i < k_ring; ++i) {
      const auto angle = 2.0 * 3.14159265358979323846 * static_cast<double>(i) / static_cast<double>(k_ring);
      verts.insert(verts.end(), {static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle)), z});
    }
  }
  verts.insert(verts.end(), {0.0f, 0.0f, 2.5f});
  const auto apex = static_cast<std::uint16_t>(2 * k_ring);
  std::vector<std::uint16_t> tris;
  for (std::size_t i = 0; i < k_ring; ++i) {
    const auto next = (i + 1) % k_ring;
    const auto bottom = static_cast<std::uint16_t>(i);
    const auto bottom_next = static_cast<std::uint16_t>(next);
    const auto top = static_cast<std::uint16_t>(k_ring + i);
    const auto top_next = static_cast<std::uint16_t>(k_ring + next);
    tris.insert(tris.end(), {bottom, bottom_next, top_next, bottom, top_next, top, top, top_next, apex});
  }
  for (std::size_t i = 1; i + 1 < k_ring; ++i) {
    tris.insert(tris.end(), {0, static_cast<std::uint16_t>(i), static_cast<std::uint16_t>(i + 1)});
  }
  const auto hull = fo4::nif::build_convex_hull_from_mesh(verts, tris, 0);
  EXPECT_EQ(hull.shape.vertices.size(), 255U);
}

TEST(CollisionBuild, RefusesMoreThanTwoHundredAndFiftyFiveDistinctPositions) {
  constexpr std::size_t k_ring = 128;
  std::vector<float> verts;
  for (const float z : {-1.0f, 1.0f}) {
    for (std::size_t i = 0; i < k_ring; ++i) {
      const auto angle = 2.0 * 3.14159265358979323846 * static_cast<double>(i) / static_cast<double>(k_ring);
      verts.insert(verts.end(), {static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle)), z});
    }
  }
  std::vector<std::uint16_t> tris;
  for (std::size_t i = 0; i < k_ring; ++i) {
    const auto next = (i + 1) % k_ring;
    const auto bottom = static_cast<std::uint16_t>(i);
    const auto bottom_next = static_cast<std::uint16_t>(next);
    const auto top = static_cast<std::uint16_t>(k_ring + i);
    const auto top_next = static_cast<std::uint16_t>(k_ring + next);
    tris.insert(tris.end(), {bottom, bottom_next, top_next, bottom, top_next, top});
  }
  EXPECT_THROW(fo4::nif::build_convex_hull_from_mesh(verts, tris, 0), std::invalid_argument);
}

TEST(CollisionBuild, RefusesAnOpenSurfaceThatMissesAFace) {
  const std::vector<float> verts{0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1};
  const std::vector<std::uint16_t> open_tetrahedron{0, 2, 1, 0, 1, 3, 0, 3, 2};
  EXPECT_THROW(fo4::nif::build_convex_hull_from_mesh(verts, open_tetrahedron, 0), std::invalid_argument);
}

TEST(CollisionBuild, AcceptsASliverThatClosesATJunction) {
  auto verts = cube_vertices();
  verts.insert(verts.end(), {0.0f, -k_half, -k_half});
  std::vector<std::uint16_t> split{0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1, 2, 3, 7, 2, 7, 6,
                                   0, 2, 6, 0, 6, 8, 8, 6, 4, 1, 5, 7, 1, 7, 3};
  EXPECT_THROW(fo4::nif::build_convex_hull_from_mesh(verts, split, 0), std::invalid_argument);
  split.insert(split.end(), {0, 8, 4});
  const auto single = fo4::nif::build_convex_hull_from_mesh(cube_vertices(), cube_triangles(), 0);
  const auto hull = fo4::nif::build_convex_hull_from_mesh(verts, split, 0);
  EXPECT_NEAR(hull.volume_metres3, single.volume_metres3, 1e-9);
}

}  // namespace test_nif_collision_build_suite

namespace test_nif_collision_write_suite {

namespace {

constexpr std::uint32_t k_system_block = 1;

std::vector<std::byte> box_payload(float half) {
  const auto shape = fo4::nif::make_hknp_box(fo4::nif::HknpVec3{0.0f, 0.0f, 0.0f},
                                             fo4::nif::HknpVec3{half, half, half}, 0x1234U);
  return fo4::nif::write_hknp_packfile(fo4::nif::author_hknp_static_body(shape, fo4::nif::HknpStaticBody{}));
}

std::vector<std::byte> prefixed(const std::vector<std::byte>& payload, std::size_t declared) {
  nif_fixture::Writer w;
  w.u32(static_cast<std::uint32_t>(declared));
  w.append(payload);
  return w.bytes();
}

std::vector<std::byte> collision_object_bytes() {
  nif_fixture::Writer w;
  w.i32(-1);
  w.u16(1);
  w.i32(static_cast<std::int32_t>(k_system_block));
  w.u32(42);
  return w.bytes();
}

std::vector<std::byte> collision_nif(const std::vector<std::byte>& block_data) {
  const std::vector<nif_fixture::Block> blocks{
      nif_fixture::node_block("NiNode", -1, fo4::nif::Transform{}, {1}),
      nif_fixture::Block{"bhkPhysicsSystem", block_data},
      nif_fixture::Block{"bhkNPCollisionObject", collision_object_bytes()},
  };
  const std::array<std::string, 4> exports{"AAA", "", "", ""};
  return nif_fixture::build_nif({"root_name"}, blocks, {0}, exports, 9, {0});
}

std::vector<std::byte> block_bytes(const fo4::nif::NifFile& nif, std::uint32_t block) {
  const auto& info = nif.blocks()[block];
  return {nif.bytes().begin() + static_cast<std::ptrdiff_t>(info.offset),
          nif.bytes().begin() + static_cast<std::ptrdiff_t>(info.offset + info.size)};
}

const fo4::nif::CollisionBlob* blob_at(const std::vector<fo4::nif::CollisionBlob>& blobs, std::uint32_t block) {
  const auto found = std::find_if(blobs.begin(), blobs.end(),
                                  [block](const fo4::nif::CollisionBlob& blob) { return blob.block == block; });
  return found == blobs.end() ? nullptr : &*found;
}

}

TEST(CollisionWrite, ReplacesTheBlobAndKeepsTheOtherBlocks) {
  const auto original_payload = box_payload(0.5f);
  const auto replaced_payload = box_payload(1.0f);
  const auto original = collision_nif(prefixed(original_payload, original_payload.size()));
  const auto nif = fo4::nif::read_nif(original);
  const auto replaced = fo4::nif::replace_collision_blob(nif, k_system_block, replaced_payload);
  const auto out = fo4::nif::read_nif(replaced);
  EXPECT_EQ(block_bytes(out, 0), block_bytes(nif, 0)) << "a non-collision block changed";
  EXPECT_EQ(block_bytes(out, 2), block_bytes(nif, 2)) << "the collision object changed";
  const auto blobs = fo4::nif::read_collision_blobs(out);
  const auto* blob = blob_at(blobs, k_system_block);
  ASSERT_NE(blob, nullptr);
  EXPECT_EQ(blob->bytes, replaced_payload);
  EXPECT_EQ(blob->owner, 2);
  EXPECT_EQ(blob->body_id, 42U);
  EXPECT_EQ(out.blocks()[k_system_block].size, 4 + replaced_payload.size());
  const auto system = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blob->bytes));
  ASSERT_EQ(system.shapes.size(), 1U);
  EXPECT_EQ(system.shapes[0].kind, fo4::nif::HknpShapeKind::convex);
}

TEST(CollisionWrite, ReplacingWithTheSamePayloadReproducesTheFile) {
  const auto payload = box_payload(0.5f);
  const auto original = collision_nif(prefixed(payload, payload.size()));
  const auto nif = fo4::nif::read_nif(original);
  EXPECT_EQ(fo4::nif::replace_collision_blob(nif, k_system_block, payload), original);
}

TEST(CollisionWrite, KeepsBytesAfterTheStoredBlob) {
  const auto payload = box_payload(0.5f);
  const auto replacement = box_payload(1.0f);
  const std::vector<std::byte> tail{std::byte{0xAA}, std::byte{0xBB}, std::byte{0xCC}, std::byte{0xDD}};
  auto block_data = prefixed(payload, payload.size());
  block_data.insert(block_data.end(), tail.begin(), tail.end());
  const auto nif = fo4::nif::read_nif(collision_nif(block_data));
  const auto out = fo4::nif::read_nif(fo4::nif::replace_collision_blob(nif, k_system_block, replacement));
  const auto raw = block_bytes(out, k_system_block);
  ASSERT_EQ(raw.size(), 4 + replacement.size() + tail.size());
  EXPECT_EQ(std::vector<std::byte>(raw.end() - 4, raw.end()), tail);
  const auto blobs = fo4::nif::read_collision_blobs(out);
  const auto* blob = blob_at(blobs, k_system_block);
  ASSERT_NE(blob, nullptr);
  EXPECT_EQ(blob->bytes, replacement);
}

TEST(CollisionWrite, RefusesBlocksAndPayloadsWithTheDocumentedErrorTypes) {
  const auto payload = box_payload(0.5f);
  const auto nif = fo4::nif::read_nif(collision_nif(prefixed(payload, payload.size())));
  EXPECT_THROW(fo4::nif::replace_collision_blob(nif, 0, payload), fo4::parse_error);
  EXPECT_THROW(fo4::nif::replace_collision_blob(nif, 9, payload), fo4::parse_error);
  const auto overlong = fo4::nif::read_nif(collision_nif(prefixed(payload, payload.size() + 1)));
  EXPECT_THROW(fo4::nif::replace_collision_blob(overlong, k_system_block, payload), fo4::parse_error);
  EXPECT_THROW(fo4::nif::replace_collision_blob(nif, k_system_block, {}), std::invalid_argument);
  const std::vector<std::byte> garbage{std::byte{1}, std::byte{2}, std::byte{3}};
  EXPECT_THROW(fo4::nif::replace_collision_blob(nif, k_system_block, garbage), fo4::parse_error);
}

TEST(CollisionWrite, EncodesAPayloadFromMeshGeometryThatDecodesBack) {
  std::vector<float> verts;
  for (const float x : {-0.5f, 0.5f}) {
    for (const float y : {-0.5f, 0.5f}) {
      for (const float z : {-0.5f, 0.5f}) verts.insert(verts.end(), {x, y, z});
    }
  }
  const std::vector<std::uint16_t> tris{0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1,
                                        2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3};
  const auto payload = fo4::nif::encode_collision_payload(verts, tris, 0x1234U, fo4::nif::HknpStaticBody{});
  ASSERT_FALSE(payload.empty());
  const auto hull = fo4::nif::build_convex_hull_from_mesh(verts, tris, 0x1234U);
  const auto direct = fo4::nif::write_hknp_packfile(fo4::nif::author_hknp_static_body(hull.shape, fo4::nif::HknpStaticBody{}));
  EXPECT_EQ(payload, direct);
  const auto system = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(payload));
  ASSERT_EQ(system.shapes.size(), 1U);
  EXPECT_EQ(system.shapes[0].vertices.size(), hull.shape.vertices.size());
}

}  // namespace test_nif_collision_write_suite

namespace test_nif_collision_mesh_suite {

namespace {

using fo4::nif::HknpMeshTriangle;
using fo4::nif::HknpShape;
using fo4::nif::HknpShapeKind;
using fo4::nif::HknpVec3;
using hknp_mesh_walk::Triangle;

HknpShape grid_mesh(std::size_t n, std::uint32_t materials) {
  HknpShape mesh;
  mesh.kind = HknpShapeKind::compressed_mesh;
  mesh.class_name = "hknpCompressedMeshShape";
  mesh.material_crc = 1U;
  for (std::size_t y = 0; y <= n; ++y) {
    for (std::size_t x = 0; x <= n; ++x) {
      mesh.mesh_vertices.push_back({static_cast<float>(x), static_cast<float>(y), 0.25f * static_cast<float>((x * 7 + y * 3) % 5)});
    }
  }
  for (std::size_t y = 0; y < n; ++y) {
    for (std::size_t x = 0; x < n; ++x) {
      const auto a = static_cast<std::uint32_t>(y * (n + 1) + x);
      const auto b = a + 1;
      const auto c = a + static_cast<std::uint32_t>(n + 2);
      const auto d = a + static_cast<std::uint32_t>(n + 1);
      const auto crc = static_cast<std::uint32_t>(10 + (x + y) % materials);
      mesh.mesh_triangles.push_back(HknpMeshTriangle{{a, b, c, 0U}, false, crc});
      mesh.mesh_triangles.push_back(HknpMeshTriangle{{a, c, d, 0U}, false, crc});
    }
  }
  return mesh;
}

std::vector<std::byte> packed(const HknpShape& shape) {
  return fo4::nif::write_hknp_packfile(fo4::nif::author_hknp_static_body(shape, {}));
}

fo4::nif::HknpSystem decoded(const HknpShape& shape) {
  return fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(packed(shape)));
}

const fo4::nif::HknpPackObject& data_object(const fo4::nif::HknpPackfile& pack) {
  for (const auto& object : pack.objects) {
    if (object.class_name == "hknpCompressedMeshShapeData") return object;
  }
  throw std::runtime_error("no compressed mesh data object");
}

}

TEST(HknpMeshEncode, AuthoredMeshDecodesBackToItsTrianglesAndMaterials) {
  const auto mesh = grid_mesh(12, 3);
  const auto sys = decoded(mesh);
  ASSERT_EQ(sys.shapes.size(), 1U);
  ASSERT_EQ(sys.shapes[0].kind, HknpShapeKind::compressed_mesh);
  EXPECT_EQ(sys.shapes[0].mesh_triangles.size(), mesh.mesh_triangles.size());
  const auto result = hknp_mesh_walk::match_triangles(hknp_mesh_walk::triangles_of(mesh),
                                                      hknp_mesh_walk::triangles_of(sys.shapes[0]), 0.01f);
  EXPECT_EQ(result.unmatched, 0U);
  EXPECT_EQ(result.matched, mesh.mesh_triangles.size());
  EXPECT_LE(result.worst, 0.01f);
}

TEST(HknpMeshEncode, BothTreesEnumerateEveryPrimitiveAndSectionOnce) {
  const auto pack = fo4::nif::author_hknp_static_body(grid_mesh(12, 3), {});
  const auto& data = data_object(pack);
  const std::size_t sections = hknp_mesh_walk::u32_at(data, 0x58);
  ASSERT_GE(sections, 1U);
  const auto section_walk = hknp_mesh_walk::section_tree_leaves(data, hknp_mesh_walk::local_target(data, 0x10),
                                                                hknp_mesh_walk::u32_at(data, 0x18));
  EXPECT_TRUE(section_walk.in_range);
  ASSERT_EQ(section_walk.leaves.size(), sections);
  std::vector<bool> seen_section(sections, false);
  for (const std::size_t section : section_walk.leaves) {
    ASSERT_LT(section, sections);
    EXPECT_FALSE(seen_section[section]);
    seen_section[section] = true;
  }
  const std::size_t base = hknp_mesh_walk::local_target(data, 0x50);
  for (std::size_t s = 0; s < sections; ++s) {
    const std::size_t record = base + 0x60 * s;
    const std::size_t prims = hknp_mesh_walk::u32_at(data, record + 0x50) & 0xFFU;
    const auto walk = hknp_mesh_walk::mesh_tree_leaves(data, hknp_mesh_walk::local_target(data, record),
                                                       hknp_mesh_walk::u32_at(data, record + 0x08));
    EXPECT_TRUE(walk.in_range) << "section " << s;
    ASSERT_EQ(walk.leaves.size(), prims) << "section " << s;
    std::vector<bool> seen(prims, false);
    for (const std::size_t prim : walk.leaves) {
      ASSERT_LT(prim, prims) << "section " << s;
      EXPECT_FALSE(seen[prim]) << "section " << s << " prim " << prim;
      seen[prim] = true;
    }
  }
}

TEST(HknpMeshEncode, LargeMeshSplitsIntoSectionsWithinTheLimits) {
  const auto mesh = grid_mesh(40, 4);
  const auto sys = decoded(mesh);
  ASSERT_EQ(sys.shapes.size(), 1U);
  const auto& decoded_shape = sys.shapes[0];
  EXPECT_GE(decoded_shape.mesh_section_counts.size(), 25U);
  for (const auto count : decoded_shape.mesh_section_counts) EXPECT_LE(count, 128U);
  const auto result = hknp_mesh_walk::match_triangles(hknp_mesh_walk::triangles_of(mesh),
                                                      hknp_mesh_walk::triangles_of(decoded_shape), 0.01f);
  EXPECT_EQ(result.unmatched, 0U);
}

TEST(HknpMeshEncode, QuadsAndAFlatMeshDecodeWithinQuantisation) {
  HknpShape mesh;
  mesh.kind = HknpShapeKind::compressed_mesh;
  mesh.class_name = "hknpCompressedMeshShape";
  mesh.material_crc = 1U;
  mesh.mesh_vertices = {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {2.0f, 0.0f, 0.0f}};
  mesh.mesh_triangles.push_back(HknpMeshTriangle{{0U, 1U, 2U, 3U}, true, 7U});
  mesh.mesh_triangles.push_back(HknpMeshTriangle{{1U, 4U, 2U, 0U}, false, 8U});
  const auto sys = decoded(mesh);
  ASSERT_EQ(sys.shapes.size(), 1U);
  ASSERT_EQ(sys.shapes[0].mesh_triangles.size(), 2U);
  EXPECT_TRUE(sys.shapes[0].mesh_triangles[0].quad);
  EXPECT_FALSE(sys.shapes[0].mesh_triangles[1].quad);
  for (const auto& vertex : sys.shapes[0].mesh_vertices) EXPECT_EQ(vertex[2], 0.0f);
  const auto result = hknp_mesh_walk::match_triangles(hknp_mesh_walk::triangles_of(mesh),
                                                      hknp_mesh_walk::triangles_of(sys.shapes[0]), 2.0e-3f);
  EXPECT_EQ(result.unmatched, 0U);
}

TEST(HknpMeshEncode, MeshAuthorRejectsTrianglesItCannotWrite) {
  auto empty = grid_mesh(2, 1);
  empty.mesh_triangles.clear();
  EXPECT_THROW(packed(empty), std::invalid_argument);

  auto outside = grid_mesh(2, 1);
  outside.mesh_triangles[0].indices[2] = 999U;
  EXPECT_THROW(packed(outside), std::invalid_argument);

  auto degenerate_quad = grid_mesh(2, 1);
  degenerate_quad.mesh_triangles[0].quad = true;
  degenerate_quad.mesh_triangles[0].indices[3] = degenerate_quad.mesh_triangles[0].indices[2];
  EXPECT_THROW(packed(degenerate_quad), std::invalid_argument);

  auto nan = grid_mesh(2, 1);
  nan.mesh_vertices[1][1] = std::numeric_limits<float>::quiet_NaN();
  EXPECT_THROW(packed(nan), std::invalid_argument);

  auto many = grid_mesh(2, 1);
  for (std::uint32_t i = 0; i < 257; ++i) {
    many.mesh_triangles.push_back(HknpMeshTriangle{{0U, 1U, 2U, 0U}, false, 1000U + i});
  }
  EXPECT_THROW(packed(many), std::invalid_argument);
}

TEST(HknpMeshEncode, FiniteExtremesWhoseRangeOverflowsFloatAreRefused) {
  const float big = std::numeric_limits<float>::max();
  auto wide = grid_mesh(2, 1);
  wide.mesh_vertices.front() = {-big, -big, -big};
  wide.mesh_vertices.back() = {big, big, big};
  EXPECT_THROW(packed(wide), std::invalid_argument);
}

TEST(HknpMeshEncode, LargeFiniteRangeDecodesToFiniteVertices) {
  auto large = grid_mesh(2, 1);
  for (auto& vertex : large.mesh_vertices) {
    for (auto& value : vertex) value *= 1.0e30f;
  }
  const auto sys = decoded(large);
  ASSERT_EQ(sys.shapes.size(), 1U);
  ASSERT_FALSE(sys.shapes[0].mesh_vertices.empty());
  for (const auto& vertex : sys.shapes[0].mesh_vertices) {
    for (const float value : vertex) EXPECT_TRUE(std::isfinite(value));
  }
}

TEST(HknpMeshEncode, FloorSlabSetsSharedVertexSplitAndPassesBvhQuery) {
  HknpShape slab;
  slab.kind = HknpShapeKind::compressed_mesh;
  slab.class_name = "hknpCompressedMeshShape";
  slab.material_crc = 0x064003D4U;
  slab.mesh_vertices = {
      {-1.8288f, -1.8288f, -0.2f}, {1.8288f, -1.8288f, -0.2f}, {1.8288f, 1.8288f, -0.2f}, {-1.8288f, 1.8288f, -0.2f},
      {-1.8288f, -1.8288f, 0.0f},  {1.8288f, -1.8288f, 0.0f},  {1.8288f, 1.8288f, 0.0f},  {-1.8288f, 1.8288f, 0.0f},
  };
  const std::uint32_t faces[12][3] = {
      {4, 5, 6}, {4, 6, 7}, {0, 2, 1}, {0, 3, 2}, {0, 1, 5}, {0, 5, 4},
      {2, 3, 7}, {2, 7, 6}, {1, 2, 6}, {1, 6, 5}, {3, 0, 4}, {3, 4, 7},
  };
  for (const auto& tri : faces) {
    slab.mesh_triangles.push_back(HknpMeshTriangle{{tri[0], tri[1], tri[2], 0U}, false, 0x064003D4U});
  }

  const auto pack = fo4::nif::author_hknp_static_body(slab, {});
  const auto& data = data_object(pack);
  const auto query = hknp_mesh_walk::query_compressed_mesh_bvh(
      data, {-2.0f, -2.0f, -1.0f}, {2.0f, 2.0f, 1.0f});
  EXPECT_EQ(query.visited_sections, 1U);
  EXPECT_EQ(query.visited_prims, 12U);
  EXPECT_TRUE(query.shared_vertices_split_valid);
  EXPECT_TRUE(query.all_vertices_packed);
  EXPECT_TRUE(query.bounds_contain_prims);

  const auto sys = decoded(slab);
  ASSERT_EQ(sys.shapes.size(), 1U);
  const auto match = hknp_mesh_walk::match_triangles(hknp_mesh_walk::triangles_of(slab),
                                                     hknp_mesh_walk::triangles_of(sys.shapes[0]), 0.01f);
  EXPECT_EQ(match.unmatched, 0U);
  EXPECT_EQ(match.matched, 12U);
}

TEST(HknpMeshEncode, ZeroThicknessFlatFloorSlabPassesBvhQuery) {
  HknpShape flat;
  flat.kind = HknpShapeKind::compressed_mesh;
  flat.class_name = "hknpCompressedMeshShape";
  flat.material_crc = 0x064003D4U;
  flat.mesh_vertices = {
      {-2.0f, -2.0f, 0.0f}, {2.0f, -2.0f, 0.0f}, {2.0f, 2.0f, 0.0f}, {-2.0f, 2.0f, 0.0f},
  };
  flat.mesh_triangles.push_back(HknpMeshTriangle{{0U, 1U, 2U, 0U}, false, 0x064003D4U});
  flat.mesh_triangles.push_back(HknpMeshTriangle{{0U, 2U, 3U, 0U}, false, 0x064003D4U});

  const auto pack = fo4::nif::author_hknp_static_body(flat, {});
  const auto& data = data_object(pack);
  const auto query = hknp_mesh_walk::query_compressed_mesh_bvh(
      data, {-3.0f, -3.0f, -0.5f}, {3.0f, 3.0f, 0.5f});
  EXPECT_EQ(query.visited_sections, 1U);
  EXPECT_EQ(query.visited_prims, 2U);
  EXPECT_TRUE(query.shared_vertices_split_valid);
  EXPECT_TRUE(query.all_vertices_packed);
  EXPECT_TRUE(query.bounds_contain_prims);
}

}  // namespace test_nif_collision_mesh_suite
