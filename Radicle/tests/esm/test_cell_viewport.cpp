#include "esm_test_helpers.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_navmesh.h"
#include "fo4/environment/navmesh_viewport.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

namespace sec_test_cell_viewport {
namespace {

using fo4::env::NavmeshGeometry;
using fo4::env::merge_navmesh_viewport;

fo4::NavmeshTriangle tri(std::uint16_t a, std::uint16_t b, std::uint16_t c) {
  fo4::NavmeshTriangle t;
  t.vertices = {a, b, c};
  return t;
}

NavmeshGeometry geometry(std::vector<std::array<float, 3>> vertices, std::vector<fo4::NavmeshTriangle> triangles) {
  NavmeshGeometry g;
  g.vertices = std::move(vertices);
  g.triangles = std::move(triangles);
  return g;
}

const std::array<float, 3> k_nan_vertex{std::numeric_limits<float>::quiet_NaN(), 0, 0};

}  // namespace

TEST(CellViewport, OffsetsEachMeshPastThePreviousOnesVertices) {
  const std::array meshes{geometry({{0, 0, 0}, {10, 0, 0}, {0, 10, 5}}, {tri(0, 1, 2)}),
                          geometry({{-4, 2, 1}, {20, 3, -2}, {1, 30, 0}, {9, 9, 9}}, {tri(0, 1, 2), tri(3, 2, 1)})};
  const auto view = merge_navmesh_viewport(meshes, 0);
  ASSERT_EQ(view.vertices.size(), 7u);
  ASSERT_EQ(view.triangles.size(), 3u);
  EXPECT_EQ(view.triangles[0], (std::array<std::uint32_t, 3>{0, 1, 2}));
  EXPECT_EQ(view.triangles[1], (std::array<std::uint32_t, 3>{3, 4, 5}));
  EXPECT_EQ(view.triangles[2], (std::array<std::uint32_t, 3>{6, 5, 4}));
  EXPECT_FALSE(view.truncated);
  EXPECT_EQ(view.dropped_triangles, 0u);
  EXPECT_TRUE(view.has_bounds);
  EXPECT_EQ(view.bounds_min, (std::array<float, 3>{-4, 0, -2}));
  EXPECT_EQ(view.bounds_max, (std::array<float, 3>{20, 30, 9}));
}

TEST(CellViewport, DropsATriangleThatPointsPastItsOwnMeshAndCountsIt) {
  const std::array meshes{geometry({{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, {tri(0, 1, 3), tri(0, 1, 2)}),
                          geometry({{5, 5, 5}, {6, 5, 5}, {5, 6, 5}}, {tri(0, 1, 4), tri(0, 1, 2)})};
  const auto view = merge_navmesh_viewport(meshes, 0);
  ASSERT_EQ(view.triangles.size(), 2u);
  EXPECT_EQ(view.triangles[0], (std::array<std::uint32_t, 3>{0, 1, 2}));
  EXPECT_EQ(view.triangles[1], (std::array<std::uint32_t, 3>{3, 4, 5}));
  EXPECT_EQ(view.dropped_triangles, 2u);
  EXPECT_FALSE(view.truncated);
}

TEST(CellViewport, CapKeepsValidTrianglesOnlyAndSkipsLaterMeshVertices) {
  const std::array meshes{geometry({{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, {tri(0, 1, 9), tri(0, 1, 2), tri(2, 1, 0)}),
                          geometry({{50, 50, 50}, {51, 50, 50}, {50, 51, 50}}, {tri(0, 1, 2)})};
  const auto view = merge_navmesh_viewport(meshes, 2);
  EXPECT_EQ(view.triangles.size(), 2u);
  EXPECT_TRUE(view.truncated);
  EXPECT_EQ(view.dropped_triangles, 1u);
  EXPECT_EQ(view.vertices.size(), 3u);
  EXPECT_EQ(view.bounds_max, (std::array<float, 3>{1, 1, 0}));

  const auto exact = merge_navmesh_viewport(std::span(meshes).first(1), 2);
  EXPECT_EQ(exact.triangles.size(), 2u);
  EXPECT_FALSE(exact.truncated);
}

TEST(CellViewport, CapStillCountsInvalidTrianglesInLaterMeshes) {
  const std::array meshes{geometry({{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, {tri(0, 1, 2)}),
                          geometry({{5, 5, 5}, {6, 5, 5}, {5, 6, 5}}, {tri(0, 1, 3)})};
  const auto view = merge_navmesh_viewport(meshes, 1);
  EXPECT_EQ(view.triangles.size(), 1u);
  EXPECT_EQ(view.dropped_triangles, 1u);
  EXPECT_FALSE(view.truncated);
}

TEST(CellViewport, NonFiniteVerticesStayIndexedButOutOfTheBounds) {
  const std::array meshes{geometry({k_nan_vertex, {3, 4, 5}, {-1, 2, 0}}, {tri(0, 1, 2)})};
  const auto view = merge_navmesh_viewport(meshes, 0);
  ASSERT_EQ(view.vertices.size(), 3u);
  EXPECT_EQ(view.triangles.size(), 1u);
  EXPECT_EQ(view.bounds_min, (std::array<float, 3>{-1, 2, 0}));
  EXPECT_EQ(view.bounds_max, (std::array<float, 3>{3, 4, 5}));
}

TEST(CellViewport, EmptyInputGivesZeroBoundsAndNoFlag) {
  const auto none = merge_navmesh_viewport({}, 0);
  EXPECT_FALSE(none.has_bounds);
  EXPECT_EQ(none.bounds_min, (std::array<float, 3>{0, 0, 0}));
  EXPECT_EQ(none.bounds_max, (std::array<float, 3>{0, 0, 0}));
  const std::array meshes{geometry({k_nan_vertex}, {})};
  EXPECT_FALSE(merge_navmesh_viewport(meshes, 0).has_bounds);
}

TEST(CellViewport, CApiMergesTheNavmeshesOfOneCell) {
  using fo4::test::esm::ByteWriter;
  ByteWriter out;
  auto record = fo4::test::begin_record(out, "TES4", 1, 0, 131);
  ByteWriter header; header.f32(1); header.u32(2); header.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", header.bytes);
  fo4::test::end_record(out, record);
  auto group = fo4::test::begin_group(out, "CELL", 0);
  record = fo4::test::begin_record(out, "CELL", 0, 0x810, 131);
  ByteWriter interior; interior.u8(1); interior.u8(0);
  fo4::test::write_subrecord(out, "DATA", interior.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);

  const auto root = std::filesystem::temp_directory_path() /
      ("cell_viewport_c_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(root);
  const auto source = root / "Viewport.esm";
  {
    std::ofstream file(source, std::ios::binary);
    file.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  }
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(source.string().c_str(), &plugin), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_form_key cell{"Viewport.esm", 0x810};
  const auto build = [&](float z, size_t vertex_count, size_t triangle_count) {
    radicle_form_key made{nullptr, 0};
    EXPECT_EQ(radicle_plugin_create_navmesh(plugin, cell, &made), RADICLE_STATUS_OK) << radicle_last_error();
    for (size_t i = 0; i < vertex_count; ++i) {
      const radicle_navmesh_vertex vertex{static_cast<float>(i) * 10.0f, static_cast<float>(i % 2) * 10.0f, z};
      EXPECT_EQ(radicle_plugin_add_navmesh_vertex(plugin, made, &vertex), RADICLE_STATUS_OK) << radicle_last_error();
    }
    for (size_t i = 0; i < triangle_count; ++i) {
      radicle_navmesh_triangle triangle{};
      triangle.vertices[0] = static_cast<uint16_t>(i);
      triangle.vertices[1] = static_cast<uint16_t>(i + 1);
      triangle.vertices[2] = static_cast<uint16_t>(i + 2);
      triangle.edges[0] = triangle.edges[1] = triangle.edges[2] = -1;
      EXPECT_EQ(radicle_plugin_add_navmesh_triangle(plugin, made, &triangle), RADICLE_STATUS_OK) << radicle_last_error();
    }
  };
  build(10.0f, 3, 1);
  build(20.0f, 4, 2);
  std::filesystem::create_directories(root / "merged");
  const auto merged = root / "merged" / "Viewport.esm";
  ASSERT_EQ(radicle_plugin_write_file(plugin, merged.string().c_str()), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_plugin_destroy(plugin);

  const std::string path = merged.string();
  const char* paths[] = {path.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();

  const radicle_cell_viewport* view = nullptr;
  ASSERT_EQ(radicle_env_cell_viewport(env, cell, 0, &view), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_NE(view, nullptr);
  EXPECT_EQ(view->navmesh_count, 2u);
  EXPECT_EQ(view->skipped_navmesh_count, 0u);
  ASSERT_EQ(view->vertex_count, 7u);
  ASSERT_EQ(view->triangle_count, 3u);
  size_t low = 0, high = 0;
  for (size_t t = 0; t < view->triangle_count; ++t) {
    const auto z = view->vertices[view->triangles[t * 3]].z;
    for (size_t k = 0; k < 3; ++k) {
      ASSERT_LT(view->triangles[t * 3 + k], view->vertex_count);
      EXPECT_EQ(view->vertices[view->triangles[t * 3 + k]].z, z);
    }
    (z == 10.0f ? low : high)++;
  }
  EXPECT_EQ(low, 1u);
  EXPECT_EQ(high, 2u);
  EXPECT_EQ(view->has_bounds, 1);
  EXPECT_EQ(view->bounds_min[2], 10.0f);
  EXPECT_EQ(view->bounds_max[2], 20.0f);
  EXPECT_EQ(view->bounds_max[0], 30.0f);
  EXPECT_EQ(view->truncated, 0);
  radicle_cell_viewport_free(view);

  ASSERT_EQ(radicle_env_cell_viewport(env, cell, 2, &view), RADICLE_STATUS_OK);
  EXPECT_EQ(view->triangle_count, 2u);
  EXPECT_EQ(view->truncated, 1);
  radicle_cell_viewport_free(view);

  const radicle_form_key other{"Viewport.esm", 0x899};
  ASSERT_EQ(radicle_env_cell_viewport(env, other, 0, &view), RADICLE_STATUS_OK);
  EXPECT_EQ(view->navmesh_count, 0u);
  EXPECT_EQ(view->vertex_count, 0u);
  EXPECT_EQ(view->has_bounds, 0);
  radicle_cell_viewport_free(view);

  EXPECT_EQ(radicle_env_cell_viewport(nullptr, cell, 0, &view), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_cell_viewport(env, cell, 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_cell_viewport(env, {nullptr, 0}, 0, &view), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_cell_viewport_free(nullptr);

  radicle_env_destroy(env);
  std::filesystem::remove_all(root);
}

}  // namespace sec_test_cell_viewport
