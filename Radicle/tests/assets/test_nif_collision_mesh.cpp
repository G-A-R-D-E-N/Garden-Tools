#include "fo4/nif/havok/hknp_decode.hpp"
#include "fo4/nif/havok/hknp_encode.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "hknp_mesh_walk.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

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
