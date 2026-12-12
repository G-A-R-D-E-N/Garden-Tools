#include "fo4/navmesh/generate.hpp"
#include "fo4/navmesh/mesh.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <utility>
#include <vector>

namespace {
using namespace fo4::navmesh;

Mesh quad_mesh() {
  Mesh mesh;
  mesh.vertices = {{0, 0, 0}, {100, 0, 0}, {100, 100, 0}, {0, 100, 0}};
  Triangle a;
  a.v = {0, 1, 2};
  Triangle b;
  b.v = {0, 2, 3};
  mesh.triangles = {a, b};
  relink(mesh);
  return mesh;
}

std::vector<SoupTriangle> rect(float x0, float y0, float x1, float y1, float z0, float z1, bool up) {
  const Vertex a{x0, y0, z0}, b{x1, y0, z0}, c{x1, y1, z1}, d{x0, y1, z1};
  if (up) return {{{a, b, c}}, {{a, c, d}}};
  return {{{a, c, b}}, {{a, d, c}}};
}

std::vector<SoupTriangle> wall_x(float x, float y0, float y1, float z0, float z1) {
  const Vertex a{x, y0, z0}, b{x, y1, z0}, c{x, y1, z1}, d{x, y0, z1};
  return {{{a, b, c}}, {{a, c, d}}};
}

void append(std::vector<SoupTriangle>& to, const std::vector<SoupTriangle>& from) {
  to.insert(to.end(), from.begin(), from.end());
}

Mesh mesh_from(const Generated& generated) {
  Mesh mesh;
  replace_geometry(mesh, generated.vertices, generated.triangles);
  return mesh;
}

std::size_t count_kind(const std::vector<Issue>& issues, IssueKind kind) {
  return static_cast<std::size_t>(std::count_if(issues.begin(), issues.end(), [&](const Issue& i) { return i.kind == kind; }));
}

constexpr Bounds k_bounds{{0, 0, 0}, {480, 480, 0}};

TEST(NavmeshTools, RelinkMatchesDirectedEdges) {
  const auto mesh = quad_mesh();
  EXPECT_EQ(mesh.triangles[0].edge[2], 1);
  EXPECT_EQ(mesh.triangles[1].edge[0], 0);
  EXPECT_EQ(mesh.triangles[0].edge[0], -1);
  EXPECT_EQ(mesh.triangles[0].edge[1], -1);
  EXPECT_TRUE(check(mesh).empty());
}

TEST(NavmeshTools, SerializeParseRoundTrip) {
  auto mesh = quad_mesh();
  mesh.parent = 0x1234;
  mesh.links.push_back({0, 0x5678, 3, 1});
  mesh.triangles[0].flags |= 1u;
  mesh.triangles[0].edge[0] = 0;
  const auto bytes = serialize(mesh);
  std::string error;
  const auto back = parse(bytes, &error);
  ASSERT_TRUE(back.has_value()) << error;
  EXPECT_EQ(back->vertices, mesh.vertices);
  ASSERT_EQ(back->triangles.size(), 2u);
  EXPECT_EQ(back->triangles[0].v, mesh.triangles[0].v);
  EXPECT_EQ(back->triangles[0].flags, mesh.triangles[0].flags);
  ASSERT_EQ(back->links.size(), 1u);
  EXPECT_EQ(back->links[0].navmesh, 0x5678u);
  EXPECT_EQ(back->parent, 0x1234u);
  EXPECT_EQ(serialize(*back), bytes);
  auto truncated = bytes;
  truncated.pop_back();
  EXPECT_FALSE(parse(truncated).has_value());
}

TEST(NavmeshTools, SerializeDropsOverlappingFlag) {
  auto mesh = quad_mesh();
  mesh.triangles[1].flags |= k_flag_overlapping;
  const auto back = parse(serialize(mesh));
  ASSERT_TRUE(back.has_value());
  EXPECT_EQ(back->triangles[1].flags & k_flag_overlapping, 0u);
}

TEST(NavmeshTools, GridDivisorFollowsTriangleCount) {
  Mesh empty;
  EXPECT_EQ(serialize(empty).size(), 16u + 7u * 4u + 36u);
  const auto bytes = serialize(quad_mesh());
  const auto base = 16u + 4u + 4u * 12u + 4u + 2u * 21u + 4u * 5u;
  std::uint32_t divisor = 0;
  std::memcpy(&divisor, bytes.data() + base, 4);
  EXPECT_EQ(divisor, 1u);
}

TEST(NavmeshTools, ReplaceGeometryKeepsLinksOnlyForSameTopology) {
  auto mesh = quad_mesh();
  mesh.links.push_back({0, 9, 0, 0});
  mesh.triangles[0].flags |= 1u;
  mesh.triangles[0].edge[0] = 0;
  mesh.doors.push_back({0, k_door_crc, 7});
  auto moved = mesh.vertices;
  moved[2][2] = 5.0f;
  std::vector<Triangle> same = mesh.triangles;
  replace_geometry(mesh, moved, same);
  EXPECT_EQ(mesh.links.size(), 1u);
  EXPECT_EQ(mesh.triangles[0].flags & 1u, 1u);
  EXPECT_EQ(mesh.doors.size(), 1u);
  Triangle only;
  only.v = {0, 1, 2};
  replace_geometry(mesh, moved, {only});
  EXPECT_TRUE(mesh.links.empty());
  EXPECT_TRUE(mesh.doors.empty());
  EXPECT_EQ(mesh.triangles[0].flags & k_flag_extra_edge_mask, 0u);
  EXPECT_EQ(mesh.triangles[0].edge[0], -1);
}

TEST(NavmeshTools, ValidateRejectsBadIndex) {
  Triangle t;
  t.v = {0, 1, 5};
  const std::vector<Vertex> vertices{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
  EXPECT_TRUE(validate(vertices, std::vector<Triangle>{t}).has_value());
  t.v = {0, 1, 2};
  EXPECT_FALSE(validate(vertices, std::vector<Triangle>{t}).has_value());
}

TEST(NavmeshTools, FindCoverChainsBoundaryEdges) {
  auto mesh = quad_mesh();
  EXPECT_EQ(find_cover(mesh), 4u);
  ASSERT_EQ(mesh.covers.size(), 4u);
  ASSERT_EQ(mesh.cover_map.size(), 4u);
  std::size_t starts = 0;
  for (std::size_t i = 0; i < mesh.covers.size(); ++i) {
    if (mesh.covers[i].data[3] == 128) ++starts;
    if (i > 0) {
      EXPECT_EQ(mesh.covers[i].v[0], mesh.covers[i - 1].v[1]);
    }
  }
  EXPECT_EQ(starts, 1u);
  EXPECT_NE(mesh.triangles[0].flags & k_flag_cover_mask, 0u);
  EXPECT_NE(mesh.triangles[0].flags & (1u << 16), 0u);
  EXPECT_EQ(mesh.triangles[0].flags & (1u << 18), 0u);
  EXPECT_EQ(mesh.cover_map[0].key, 0u * 4u + 0u);
}

TEST(NavmeshTools, CheckReportsInvertedAndDegenerate) {
  auto mesh = quad_mesh();
  std::swap(mesh.triangles[1].v[1], mesh.triangles[1].v[2]);
  relink(mesh);
  auto issues = check(mesh);
  EXPECT_EQ(count_kind(issues, IssueKind::inverted), 1u);
  mesh.vertices.push_back({50, 50, 0});
  mesh.vertices.push_back({60, 50, 0});
  mesh.vertices.push_back({70, 50, 0});
  Triangle flat;
  flat.v = {4, 5, 6};
  mesh.triangles.push_back(flat);
  relink(mesh);
  EXPECT_EQ(count_kind(check(mesh), IssueKind::degenerate), 1u);
}

TEST(NavmeshTools, CheckReportsOverlap) {
  auto mesh = quad_mesh();
  mesh.vertices.push_back({10, 10, 0});
  mesh.vertices.push_back({60, 10, 0});
  mesh.vertices.push_back({10, 60, 0});
  Triangle inner;
  inner.v = {4, 5, 6};
  mesh.triangles.push_back(inner);
  relink(mesh);
  EXPECT_GE(count_kind(check(mesh), IssueKind::overlap), 1u);
}

TEST(NavmeshTools, CheckReportsIslandsButNotLinkedPieces) {
  auto mesh = quad_mesh();
  mesh.vertices.push_back({500, 0, 0});
  mesh.vertices.push_back({600, 0, 0});
  mesh.vertices.push_back({500, 100, 0});
  Triangle apart;
  apart.v = {4, 5, 6};
  mesh.triangles.push_back(apart);
  relink(mesh);
  const auto issues = check(mesh);
  ASSERT_EQ(count_kind(issues, IssueKind::island), 1u);
  mesh.links.push_back({0, 99, 0, 0});
  mesh.triangles[2].flags |= 1u;
  mesh.triangles[2].edge[0] = 0;
  EXPECT_EQ(count_kind(check(mesh), IssueKind::island), 0u);
}

TEST(NavmeshTools, CheckReportsStaleEdge) {
  auto mesh = quad_mesh();
  mesh.triangles[1].edge[0] = -1;
  EXPECT_EQ(count_kind(check(mesh), IssueKind::stale_edge), 1u);
}

TEST(NavmeshTools, CheckReportsUnlinkedDuplicateVertices) {
  Mesh mesh;
  mesh.vertices = {{0, 0, 0}, {100, 0, 0}, {100, 100, 0}, {0, 0, 0}, {100, 100, 0}, {0, 100, 0}};
  Triangle a;
  a.v = {0, 1, 2};
  Triangle b;
  b.v = {3, 4, 5};
  mesh.triangles = {a, b};
  relink(mesh);
  EXPECT_EQ(count_kind(check(mesh), IssueKind::unlinked_edge), 2u);
}

TEST(NavmeshTools, LinkDoorsPicksNearestTriangle) {
  auto mesh = quad_mesh();
  const DoorSite near_site{0xAB, {90, 30, 0}};
  const DoorSite far_site{0xCD, {5000, 0, 0}};
  EXPECT_EQ(link_doors(mesh, std::vector<DoorSite>{near_site, far_site}, 160.0f), 1u);
  ASSERT_EQ(mesh.doors.size(), 1u);
  EXPECT_EQ(mesh.doors[0].door, 0xABu);
  EXPECT_EQ(mesh.doors[0].crc, k_door_crc);
  EXPECT_EQ(mesh.doors[0].triangle, 0);
  EXPECT_NE(mesh.triangles[0].flags & k_flag_door, 0u);
  EXPECT_EQ(mesh.triangles[1].flags & k_flag_door, 0u);
}

TEST(NavmeshTools, LinkBordersStitchesNeighbours) {
  auto left = quad_mesh();
  Mesh right;
  right.vertices = {{100, 0, 0}, {200, 0, 0}, {200, 100, 0}, {100, 100, 0}};
  Triangle a;
  a.v = {0, 1, 2};
  Triangle b;
  b.v = {0, 2, 3};
  right.triangles = {a, b};
  relink(right);
  EXPECT_EQ(link_borders(left, 0x11, right, 16.0f), 1u);
  EXPECT_EQ(link_borders(right, 0x22, left, 16.0f), 1u);
  ASSERT_EQ(left.links.size(), 1u);
  EXPECT_EQ(left.links[0].type, 0u);
  EXPECT_EQ(left.links[0].navmesh, 0x11u);
  EXPECT_EQ(left.links[0].triangle, 1);
  EXPECT_EQ(left.links[0].edge, 2);
  EXPECT_EQ(left.triangles[0].flags & 2u, 2u);
  EXPECT_EQ(left.triangles[0].edge[1], 0);
  left.links.push_back({1, 5, 0, 0});
  left.triangles[1].flags |= 2u;
  left.triangles[1].edge[1] = 1;
  drop_portal_links(left);
  ASSERT_EQ(left.links.size(), 1u);
  EXPECT_EQ(left.links[0].type, 1u);
  EXPECT_EQ(left.triangles[0].flags & 2u, 0u);
  EXPECT_EQ(left.triangles[0].edge[1], -1);
  EXPECT_EQ(left.triangles[1].edge[1], 0);
  EXPECT_EQ(left.triangles[1].flags & 2u, 2u);
}

TEST(NavmeshTools, SinkKeepsTopology) {
  auto mesh = quad_mesh();
  sink(mesh);
  EXPECT_EQ(mesh.triangles.size(), 2u);
  EXPECT_EQ(mesh.vertices[0][2], -k_sink_depth);
  EXPECT_NE(mesh.triangles[0].flags & k_flag_deleted, 0u);
  EXPECT_EQ(mesh.triangles[1].edge[0], 0);
  sink(mesh);
  EXPECT_EQ(mesh.vertices[0][2], -k_sink_depth);
}

TEST(NavmeshGenerate, FlatFloorFillsTheLattice) {
  const auto soup = rect(0, 0, 480, 480, 0, 0, true);
  const auto result = generate(soup, k_bounds, GenerateSettings{});
  EXPECT_EQ(result.vertices.size(), 121u);
  EXPECT_EQ(result.triangles.size(), 200u);
  const auto mesh = mesh_from(result);
  for (const auto& t : mesh.triangles) {
    const auto& a = mesh.vertices[t.v[0]];
    const auto& b = mesh.vertices[t.v[1]];
    const auto& c = mesh.vertices[t.v[2]];
    EXPECT_GT((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]), 0.0f);
    EXPECT_NE(t.flags & k_flag_visited, 0u);
  }
  EXPECT_TRUE(check(mesh).empty());
}

TEST(NavmeshGenerate, BorderVerticesSitOnTheBounds) {
  const auto result = generate(rect(0, 0, 480, 480, 0, 0, true), k_bounds, GenerateSettings{});
  float min_x = 1e9f, max_x = -1e9f;
  for (const auto& v : result.vertices) {
    min_x = std::min(min_x, v[0]);
    max_x = std::max(max_x, v[0]);
  }
  EXPECT_NEAR(min_x, 0.0f, 0.01f);
  EXPECT_NEAR(max_x, 480.0f, 0.01f);
}

TEST(NavmeshGenerate, WallSplitsAndErodes) {
  auto soup = rect(0, 0, 480, 480, 0, 0, true);
  append(soup, wall_x(240, 0, 480, 0, 300));
  const auto result = generate(soup, k_bounds, GenerateSettings{});
  ASSERT_FALSE(result.vertices.empty());
  for (const auto& v : result.vertices) EXPECT_TRUE(v[0] <= 144.01f || v[0] >= 335.99f) << v[0];
  EXPECT_EQ(count_kind(check(mesh_from(result)), IssueKind::island), 1u);
}

TEST(NavmeshGenerate, LowCeilingRemovesFloor) {
  auto low = rect(0, 0, 480, 480, 0, 0, true);
  append(low, rect(0, 0, 480, 480, 100, 100, false));
  EXPECT_TRUE(generate(low, k_bounds, GenerateSettings{}).triangles.empty());
  auto high = rect(0, 0, 480, 480, 0, 0, true);
  append(high, rect(0, 0, 480, 480, 300, 300, false));
  EXPECT_EQ(generate(high, k_bounds, GenerateSettings{}).triangles.size(), 200u);
}

TEST(NavmeshGenerate, RampWalkableAndCliffNot) {
  const auto sloped = std::vector<SoupTriangle>{{{Vertex{0, 0, 0}, Vertex{480, 0, 240}, Vertex{480, 480, 240}}},
                                          {{Vertex{0, 0, 0}, Vertex{480, 480, 240}, Vertex{0, 480, 0}}}};
  const Bounds bounds{{0, 0, 0}, {480, 480, 240}};
  const auto result = generate(sloped, bounds, GenerateSettings{});
  ASSERT_FALSE(result.triangles.empty());
  for (const auto& v : result.vertices) EXPECT_NEAR(v[2], 0.5f * v[0], 20.0f);
  EXPECT_EQ(count_kind(check(mesh_from(result)), IssueKind::island), 0u);
  const auto steep = std::vector<SoupTriangle>{{{Vertex{0, 0, 0}, Vertex{100, 0, 300}, Vertex{100, 480, 300}}},
                                               {{Vertex{0, 0, 0}, Vertex{100, 480, 300}, Vertex{0, 480, 0}}}};
  EXPECT_TRUE(generate(steep, Bounds{{0, 0, 0}, {100, 480, 300}}, GenerateSettings{}).triangles.empty());
}

TEST(NavmeshGenerate, StepAboveClimbDisconnects) {
  auto soup = rect(0, 0, 240, 480, 0, 0, true);
  append(soup, rect(240, 0, 480, 480, 40, 40, true));
  append(soup, wall_x(240, 0, 480, 0, 40));
  const auto result = generate(soup, Bounds{{0, 0, 0}, {480, 480, 40}}, GenerateSettings{});
  ASSERT_FALSE(result.triangles.empty());
  EXPECT_EQ(count_kind(check(mesh_from(result)), IssueKind::island), 1u);
}

TEST(NavmeshGenerate, GrowsCellSizeAtTheTriangleCap) {
  GenerateSettings settings;
  settings.cell_size = 16.0f;
  const Bounds bounds{{0, 0, 0}, {4096, 4096, 0}};
  const auto result = generate(rect(0, 0, 4096, 4096, 0, 0, true), bounds, settings);
  EXPECT_LE(result.triangles.size(), k_max_triangles);
  EXPECT_GT(result.triangles.size(), 1000u);
  EXPECT_GT(result.cell_size, 16.0f);
}

TEST(NavmeshGenerate, SettingsAreValidated) {
  GenerateSettings settings;
  EXPECT_FALSE(check_settings(settings).has_value());
  settings.max_slope_degrees = 90.0f;
  EXPECT_TRUE(check_settings(settings).has_value());
  settings = GenerateSettings{};
  settings.cell_size = 1.0f;
  EXPECT_TRUE(check_settings(settings).has_value());
}

std::size_t chain_starts(const Mesh& mesh) {
  return static_cast<std::size_t>(std::count_if(mesh.covers.begin(), mesh.covers.end(),
                                                [](const Cover& c) { return (c.data[3] & 0x80) != 0; }));
}

TEST(NavmeshCoverEdit, MarkingABoundaryEdgeAddsACoverItsMapRowAndTheTriangleFlag) {
  auto mesh = quad_mesh();
  CoverEditStats stats;
  const std::vector<CoverEdit> edits{{0, 0, true, std::nullopt}};
  ASSERT_FALSE(edit_covers(mesh, edits, &stats).has_value());
  EXPECT_EQ(stats.added, 1u);
  ASSERT_EQ(mesh.covers.size(), 1u);
  EXPECT_EQ(mesh.covers[0].v[0], 1);
  EXPECT_EQ(mesh.covers[0].v[1], 0);
  EXPECT_EQ(mesh.covers[0].data[0], 16);
  EXPECT_EQ(mesh.covers[0].data[3], 0x80);
  ASSERT_EQ(mesh.cover_map.size(), 1u);
  EXPECT_EQ(mesh.cover_map[0].key, 0);
  EXPECT_EQ(mesh.triangles[0].flags & k_flag_cover_mask, 0x10000u);
  EXPECT_EQ(cover_at(mesh, 0, 0), std::optional<std::size_t>{0});
  EXPECT_FALSE(cover_at(mesh, 0, 1).has_value());

  const auto parsed = parse(serialize(mesh));
  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ(parsed->covers.size(), 1u);
  EXPECT_EQ(parsed->cover_map[0].cover, 0);
}

TEST(NavmeshCoverEdit, SharedEdgesAndMissingTrianglesAreRefusedAndTheWholeBatchIsDropped) {
  auto mesh = quad_mesh();
  const auto before = serialize(mesh);
  const std::vector<CoverEdit> shared{{0, 0, true, std::nullopt}, {0, 2, true, std::nullopt}};
  EXPECT_EQ(edit_covers(mesh, shared), std::optional<std::string>{"cover edit edge is not a boundary edge"});
  const std::vector<CoverEdit> missing{{0, 0, true, std::nullopt}, {7, 0, true, std::nullopt}};
  EXPECT_TRUE(edit_covers(mesh, missing).has_value());
  const std::vector<CoverEdit> slot{{0, 3, true, std::nullopt}};
  EXPECT_TRUE(edit_covers(mesh, slot).has_value());
  EXPECT_EQ(serialize(mesh), before);
}

TEST(NavmeshCoverEdit, ChainStartMovesToTheNewFirstCoverAndBackWhenItIsRemoved) {
  auto mesh = quad_mesh();
  ASSERT_FALSE(edit_covers(mesh, std::vector<CoverEdit>{{0, 0, true, std::nullopt}}).has_value());
  ASSERT_FALSE(edit_covers(mesh, std::vector<CoverEdit>{{0, 1, true, std::nullopt}}).has_value());
  ASSERT_EQ(mesh.covers.size(), 2u);
  EXPECT_EQ(mesh.covers[0].data[3] & 0x80, 0);
  EXPECT_EQ(mesh.covers[1].data[3] & 0x80, 0x80);

  CoverEditStats stats;
  ASSERT_FALSE(edit_covers(mesh, std::vector<CoverEdit>{{0, 1, false, std::nullopt}}, &stats).has_value());
  EXPECT_EQ(stats.removed, 1u);
  ASSERT_EQ(mesh.covers.size(), 1u);
  EXPECT_EQ(mesh.covers[0].data[3] & 0x80, 0x80);
  EXPECT_EQ(mesh.triangles[0].flags & k_flag_cover_mask, 0x10000u);
}

TEST(NavmeshCoverEdit, RemovingACoverRenumbersTheMapRowsAfterIt) {
  auto mesh = quad_mesh();
  const std::vector<CoverEdit> add{{0, 0, true, std::nullopt}, {1, 1, true, std::nullopt}, {1, 2, true, std::nullopt}};
  ASSERT_FALSE(edit_covers(mesh, add).has_value());
  ASSERT_EQ(mesh.covers.size(), 3u);
  ASSERT_FALSE(edit_covers(mesh, std::vector<CoverEdit>{{0, 0, false, std::nullopt}}).has_value());
  ASSERT_EQ(mesh.covers.size(), 2u);
  EXPECT_EQ(mesh.triangles[0].flags & k_flag_cover_mask, 0u);
  ASSERT_TRUE(cover_at(mesh, 1, 1).has_value());
  ASSERT_TRUE(cover_at(mesh, 1, 2).has_value());
  EXPECT_EQ(mesh.covers[*cover_at(mesh, 1, 1)].v[0], 3);
  EXPECT_EQ(mesh.covers[*cover_at(mesh, 1, 2)].v[0], 0);
  EXPECT_FALSE(edit_covers(mesh, std::vector<CoverEdit>{{0, 0, false, std::nullopt}}).has_value());
  EXPECT_EQ(mesh.covers.size(), 2u);
}

TEST(NavmeshCoverEdit, ClosingALoopKeepsExactlyOneChainStart) {
  auto mesh = quad_mesh();
  for (const auto& [t, e] : std::vector<std::pair<std::uint32_t, std::uint8_t>>{{0, 0}, {0, 1}, {1, 1}, {1, 2}}) {
    ASSERT_FALSE(edit_covers(mesh, std::vector<CoverEdit>{{t, e, true, std::nullopt}}).has_value());
  }
  EXPECT_EQ(mesh.covers.size(), 4u);
  EXPECT_EQ(chain_starts(mesh), 1u);
  EXPECT_TRUE(check(mesh).empty());
}

TEST(NavmeshCoverEdit, ClearingAnyCoverInAClosedLoopLeavesOneChainStart) {
  const std::vector<std::pair<std::uint32_t, std::uint8_t>> loop{{0, 0}, {0, 1}, {1, 1}, {1, 2}};
  for (const auto& [rt, re] : loop) {
    auto mesh = quad_mesh();
    for (const auto& [t, e] : loop) {
      ASSERT_FALSE(edit_covers(mesh, std::vector<CoverEdit>{{t, e, true, std::nullopt}}).has_value());
    }
    ASSERT_EQ(chain_starts(mesh), 1u);
    ASSERT_FALSE(edit_covers(mesh, std::vector<CoverEdit>{{rt, re, false, std::nullopt}}).has_value());
    EXPECT_EQ(mesh.covers.size(), 3u);
    EXPECT_EQ(chain_starts(mesh), 1u) << "cleared triangle " << rt << " edge " << int(re);
    EXPECT_TRUE(check(mesh).empty());
  }
}

TEST(NavmeshCoverEdit, DataEditChangesTheBytesButKeepsTheChainStartBit) {
  auto mesh = quad_mesh();
  ASSERT_EQ(find_cover(mesh), 4u);
  const auto start = *cover_at(mesh, 0, 0);
  const bool was_start = (mesh.covers[start].data[3] & 0x80) != 0;
  CoverEditStats stats;
  const std::array<std::uint8_t, 4> data{40, 3, 1, 0x80};
  ASSERT_FALSE(edit_covers(mesh, std::vector<CoverEdit>{{0, 0, true, data}}, &stats).has_value());
  EXPECT_EQ(stats.updated, 1u);
  EXPECT_EQ(stats.added, 0u);
  EXPECT_EQ(mesh.covers[start].data[0], 40);
  EXPECT_EQ(mesh.covers[start].data[1], 3);
  EXPECT_EQ(mesh.covers[start].data[2], 1);
  EXPECT_EQ((mesh.covers[start].data[3] & 0x80) != 0, was_start);
  EXPECT_EQ(chain_starts(mesh), 1u);
}

}  // namespace
