#include "fo4/environment/navmesh_audit.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

namespace {

using fo4::env::NavmeshAuditFinding;
using fo4::env::NavmeshAuditKind;
using fo4::env::NavmeshAuditMesh;
using fo4::env::NavmeshAuditResult;

constexpr std::int16_t k_none = -1;

fo4::FormKey key(std::uint32_t id) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Audit.esm"), fo4::LocalFormId{id}};
}

fo4::NavmeshTriangle tri(std::array<std::uint16_t, 3> vertices, std::array<std::int16_t, 3> edges,
                         std::uint32_t flags = 0) {
  fo4::NavmeshTriangle t;
  t.vertices = vertices;
  t.edges = edges;
  t.flags = flags;
  return t;
}

fo4::NavmeshEdgeLink edge_link(std::uint32_t target, std::int16_t triangle, std::uint8_t edge) {
  fo4::NavmeshEdgeLink l;
  l.navmesh = key(target);
  l.triangle = triangle;
  l.edge = edge;
  return l;
}

NavmeshAuditMesh mesh(std::uint32_t id, std::vector<std::array<float, 3>> vertices,
                      std::vector<fo4::NavmeshTriangle> triangles, std::vector<fo4::NavmeshEdgeLink> links = {}) {
  NavmeshAuditMesh out;
  out.key = key(id);
  out.geometry.vertices = std::move(vertices);
  out.geometry.triangles = std::move(triangles);
  out.geometry.edges = std::move(links);
  return out;
}

NavmeshAuditMesh exterior(NavmeshAuditMesh m, int grid_x, int grid_y) {
  m.geometry.parent.world = key(0x800);
  m.geometry.parent.grid_x = static_cast<std::int16_t>(grid_x);
  m.geometry.parent.grid_y = static_cast<std::int16_t>(grid_y);
  return m;
}

std::size_t count(const NavmeshAuditResult& result, NavmeshAuditKind kind) {
  return static_cast<std::size_t>(std::count_if(result.findings.begin(), result.findings.end(),
                                                [&](const NavmeshAuditFinding& f) { return f.kind == kind; }));
}

const std::vector<std::array<float, 3>> k_quad{{0, 0, 0}, {100, 0, 0}, {0, 100, 0}, {100, 100, 0}};

NavmeshAuditMesh joined_quad(std::uint32_t id) {
  return mesh(id, k_quad, {tri({0, 1, 2}, {k_none, 1, k_none}), tri({1, 3, 2}, {k_none, k_none, 0})});
}

// Detects: a correctly stitched mesh must come back clean, so a reciprocal neighbour edge is never flagged.
TEST(NavmeshAudit, ConnectedInteriorMeshHasNoFindings) {
  const std::array meshes{joined_quad(0x801)};
  const auto result = fo4::env::audit_navmesh_set(meshes);
  EXPECT_EQ(result.navmeshes, 1u);
  EXPECT_EQ(result.triangles, 2u);
  EXPECT_EQ(result.components, 1u);
  EXPECT_TRUE(result.findings.empty());
}

// Detects: a triangle cut off from the rest of its mesh must be reported once, as an island with its size and position.
TEST(NavmeshAudit, DisconnectedTriangleIsReportedAsIslandWithItsSize) {
  auto split = joined_quad(0x801);
  split.geometry.triangles.push_back(tri({0, 1, 3}, {k_none, k_none, k_none}));
  const std::array meshes{split};
  const auto result = fo4::env::audit_navmesh_set(meshes);
  EXPECT_EQ(result.components, 2u);
  ASSERT_EQ(result.findings.size(), 1u);
  EXPECT_EQ(result.findings[0].kind, NavmeshAuditKind::island);
  EXPECT_EQ(result.findings[0].navmesh, key(0x801));
  EXPECT_EQ(result.findings[0].triangle, 2u);
  EXPECT_EQ(result.findings[0].size, 1u);
}

// Detects: equal-size components must not both be flagged; the earlier one is the main body so the result is stable.
TEST(NavmeshAudit, EqualComponentsFlagOnlyTheLaterOne) {
  const std::array meshes{mesh(0x801, k_quad, {tri({0, 1, 2}, {k_none, k_none, k_none})}),
                          mesh(0x802, k_quad, {tri({0, 1, 2}, {k_none, k_none, k_none})})};
  const auto result = fo4::env::audit_navmesh_set(meshes);
  ASSERT_EQ(result.findings.size(), 1u);
  EXPECT_EQ(result.findings[0].navmesh, key(0x802));
}

// Detects: an edge link between two navmeshes must join them, and the same set without the link must show the island.
TEST(NavmeshAudit, EdgeLinkConnectsMeshesAndMissingLinkLeavesAnIsland) {
  const auto a_to_b = tri({0, 1, 2}, {0, k_none, k_none}, 0x1u);
  const auto b_to_a = tri({0, 1, 2}, {0, k_none, k_none}, 0x1u);
  const std::array linked{mesh(0x801, k_quad, {a_to_b}, {edge_link(0x802, 0, 0)}),
                          mesh(0x802, k_quad, {b_to_a}, {edge_link(0x801, 0, 0)})};
  const auto joined = fo4::env::audit_navmesh_set(linked);
  EXPECT_EQ(joined.components, 1u);
  EXPECT_TRUE(joined.findings.empty());

  const std::array apart{mesh(0x801, k_quad, {tri({0, 1, 2}, {k_none, k_none, k_none})}),
                         mesh(0x802, k_quad, {tri({0, 1, 2}, {k_none, k_none, k_none})})};
  EXPECT_EQ(count(fo4::env::audit_navmesh_set(apart), NavmeshAuditKind::island), 1u);
}

// Detects: a link to a navmesh outside the audited set (a single-cell audit next to another cell) must not be a broken link or an island.
TEST(NavmeshAudit, LinkToNavmeshOutsideTheSetIsExternalNotBroken) {
  const auto leaving = tri({0, 1, 2}, {0, k_none, k_none}, 0x1u);
  const std::array meshes{joined_quad(0x801), mesh(0x802, k_quad, {leaving}, {edge_link(0x999, 0, 0)})};
  const auto result = fo4::env::audit_navmesh_set(meshes);
  EXPECT_EQ(result.components, 2u);
  EXPECT_TRUE(result.findings.empty());
}

// Detects: every way a neighbour or edge link can fail to resolve must be reported with its triangle, edge and target.
TEST(NavmeshAudit, UnresolvableLinksAreBrokenLinks) {
  const auto first = tri({0, 1, 2}, {9, 1, 0}, 0x6u);
  const auto second = tri({0, 1, 3}, {2, 3, k_none}, 0x3u);
  const std::array meshes{
      mesh(0x801, k_quad, {first, second}, {edge_link(0x802, 7, 0), edge_link(0x802, 0, 3), {}}),
      mesh(0x802, k_quad, {tri({0, 1, 2}, {k_none, k_none, k_none})})};
  const auto result = fo4::env::audit_navmesh_set(meshes);
  std::vector<std::array<std::uint32_t, 2>> places;
  for (const auto& f : result.findings) {
    if (f.kind == NavmeshAuditKind::broken_link) places.push_back({f.triangle, f.edge});
  }
  EXPECT_EQ(places, (std::vector<std::array<std::uint32_t, 2>>{{0, 0}, {0, 1}, {0, 2}, {1, 0}, {1, 1}}));
  EXPECT_EQ(result.findings[0].target, key(0x801));
  EXPECT_EQ(result.findings[2].target, key(0x802));
}

const std::vector<std::array<float, 3>> k_seam_left{{4096, 1000, 0}, {4096, 2000, 0}, {3000, 1500, 0}};
const std::vector<std::array<float, 3>> k_seam_right{{4096, 1000, 0}, {4096, 2000, 0}, {5000, 1500, 0}};

// Detects: an unseamed free edge on a cell boundary must be an open seam only when the neighbour cell has a navmesh, otherwise only counted.
TEST(NavmeshAudit, FreeBoundaryEdgeNextToAMeshedCellIsAnOpenSeam) {
  const std::array meshes{
      exterior(mesh(0x801, k_seam_left, {tri({0, 1, 2}, {k_none, k_none, k_none})}), 0, 0),
      exterior(mesh(0x802, k_seam_right, {tri({1, 0, 2}, {k_none, k_none, k_none})}), 1, 0),
      exterior(mesh(0x803, {{20480, 0, 0}, {20480, 100, 0}, {21000, 50, 0}}, {tri({0, 1, 2}, {k_none, k_none, k_none})}), 5, 0)};
  const auto result = fo4::env::audit_navmesh_set(meshes);
  ASSERT_EQ(count(result, NavmeshAuditKind::open_border_edge), 2u);
  EXPECT_EQ(result.findings[0].navmesh, key(0x801));
  EXPECT_EQ(result.findings[0].edge, 0u);
  EXPECT_EQ(result.findings[1].navmesh, key(0x802));
  EXPECT_EQ(result.findings[1].edge, 0u);
  EXPECT_EQ(result.outer_edges, 1u);
}

// Detects: edge links that stitch the seam must clear the open-seam findings and the islands on both sides.
TEST(NavmeshAudit, StitchedSeamHasNoFindings) {
  const std::array meshes{
      exterior(mesh(0x801, k_seam_left, {tri({0, 1, 2}, {0, k_none, k_none}, 0x1u)}, {edge_link(0x802, 0, 0)}), 0, 0),
      exterior(mesh(0x802, k_seam_right, {tri({1, 0, 2}, {0, k_none, k_none}, 0x1u)}, {edge_link(0x801, 0, 0)}), 1, 0)};
  const auto result = fo4::env::audit_navmesh_set(meshes);
  EXPECT_EQ(result.components, 1u);
  EXPECT_TRUE(result.findings.empty());
  EXPECT_EQ(result.outer_edges, 0u);
}

// Detects: a vertex off the boundary by more than the tolerance must not be a border edge, and a half-unit error must still be.
TEST(NavmeshAudit, BoundaryToleranceIsOneUnit) {
  const std::array snapped{
      exterior(mesh(0x801, {{4096.5f, 1000, 0}, {4095.6f, 2000, 0}, {3000, 1500, 0}}, {tri({0, 1, 2}, {k_none, k_none, k_none})}), 0, 0),
      exterior(mesh(0x802, k_seam_right, {tri({1, 0, 2}, {k_none, k_none, k_none})}), 1, 0)};
  EXPECT_EQ(count(fo4::env::audit_navmesh_set(snapped), NavmeshAuditKind::open_border_edge), 2u);

  const std::array off{
      exterior(mesh(0x801, {{4098, 1000, 0}, {4098, 2000, 0}, {3000, 1500, 0}}, {tri({0, 1, 2}, {k_none, k_none, k_none})}), 0, 0),
      exterior(mesh(0x802, k_seam_right, {tri({1, 0, 2}, {k_none, k_none, k_none})}), 1, 0)};
  EXPECT_EQ(count(fo4::env::audit_navmesh_set(off), NavmeshAuditKind::open_border_edge), 1u);
}

// Detects: interior navmeshes have no cell boundary, so free edges there must never produce seam findings.
TEST(NavmeshAudit, InteriorFreeEdgesAreNotSeams) {
  const std::array meshes{mesh(0x801, k_seam_left, {tri({0, 1, 2}, {k_none, k_none, k_none})})};
  EXPECT_TRUE(fo4::env::audit_navmesh_set(meshes).findings.empty());
}

// Detects: a triangle with a repeated or out-of-range vertex must be skipped and counted, not read past the vertex table.
TEST(NavmeshAudit, InvalidTrianglesAreSkippedAndCounted) {
  const std::array meshes{exterior(
      mesh(0x801, k_seam_left, {tri({0, 1, 2}, {k_none, k_none, k_none}), tri({0, 0, 1}, {k_none, k_none, k_none}),
                                tri({0, 1, 9}, {k_none, k_none, k_none}), tri({0, 1, 2}, {0, k_none, k_none})}),
      0, 0)};
  const auto result = fo4::env::audit_navmesh_set(meshes);
  EXPECT_EQ(result.skipped_triangles, 2u);
  EXPECT_EQ(count(result, NavmeshAuditKind::broken_link), 0u);
}

// Detects: an empty set must produce an empty result instead of dividing or indexing into nothing.
TEST(NavmeshAudit, EmptySetIsEmpty) {
  const auto result = fo4::env::audit_navmesh_set({});
  EXPECT_EQ(result.navmeshes, 0u);
  EXPECT_EQ(result.components, 0u);
  EXPECT_TRUE(result.findings.empty());
}

}  // namespace
