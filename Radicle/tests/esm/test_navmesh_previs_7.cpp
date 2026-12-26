#include "esm_test_helpers.hpp"
#include "fo4/environment/navmesh.hpp"
#include "fo4/navmesh/mesh.hpp"
#include "fo4/plugin/navmesh_structure.hpp"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>

namespace sec_test_navmesh_tools {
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
void append(std::vector<SoupTriangle>& to, const std::vector<SoupTriangle>& from) { to.insert(to.end(), from.begin(), from.end()); }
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
    if (i > 0) { EXPECT_EQ(mesh.covers[i].v[0], mesh.covers[i - 1].v[1]); }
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
  return static_cast<std::size_t>(std::count_if(mesh.covers.begin(), mesh.covers.end(), [](const Cover& c) { return (c.data[3] & 0x80) != 0; }));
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
}  // namespace sec_test_navmesh_tools

namespace sec_test_navmesh_structure {
using fo4::test::esm::ByteWriter;
namespace {
using namespace fo4;
FormKey key_for(std::uint32_t id) {
  return {PluginKey::from_filename("Navigation.esm"), LocalFormId{id}};
}
ByteWriter minimal_geometry() {
  ByteWriter b;
  b.u32(15); b.u32(0x12345678); b.u32(0); b.u32(0x810);
  for (int i = 0; i < 8; ++i) b.u32(0);
  for (int i = 0; i < 8; ++i) b.f32(0);
  return b;
}
ByteWriter structure_geometry(bool cover_mapped) {
  ByteWriter b;
  b.u32(15); b.u32(0x12345678); b.u32(0); b.u32(0x810);
  b.u32(5);
  for (int i = 0; i < 5; ++i) { b.f32(static_cast<float>(i)); b.f32(0); b.f32(0); }
  b.u32(2);
  b.u16(1); b.u16(2); b.u16(3); b.u16(0xFFFF); b.u16(1); b.u16(0); b.f32(4.5f); b.u8(0xAA); b.u32(0x4);
  b.u16(2); b.u16(3); b.u16(4); b.u16(0); b.u16(0xFFFF); b.u16(0xFFFF); b.f32(4.5f); b.u8(0xAA); b.u32(0);
  b.u32(1); b.u32(0); b.u32(0x802); b.u16(1); b.u8(0);
  b.u32(1); b.u16(0); b.u32(0x87654321); b.u32(0x812);
  b.u32(1); b.u16(2); b.u16(4); b.u32(0);
  b.u32(cover_mapped ? 1 : 0);
  if (cover_mapped) { b.u16(1); b.u16(0); }
  b.u32(1); b.f32(0.5f); b.f32(0.25f); b.f32(0.125f); b.u16(1); b.u32(7);
  b.u32(1); b.f32(1); b.f32(1); b.f32(0); b.f32(0); b.f32(0); b.f32(10); b.f32(10); b.f32(10);
  b.u32(0);
  return b;
}
Plugin structure_plugin(bool cover_mapped = false, bool with_lists = true) {
  const auto geometry = structure_geometry(cover_mapped);
  ByteWriter pnam; pnam.u16(1); pnam.u16(3);
  ByteWriter nnam; nnam.u16(2);
  ByteWriter mnam; mnam.u32(0x812); mnam.u16(2); mnam.u16(0); mnam.u16(1);
  ByteWriter sentinel; sentinel.u32(0x12345678);
  ByteWriter out;
  auto record = fo4::test::begin_record(out, "TES4", 1, 0);
  ByteWriter header; header.f32(1); header.u32(2); header.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", header.bytes); fo4::test::end_record(out, record);
  auto group = fo4::test::begin_group(out, "NAVM", 0);
  record = fo4::test::begin_record(out, "NAVM", 0, 0x800, 131);
  fo4::test::write_subrecord(out, "NVNM", geometry.bytes);
  if (with_lists) {
    fo4::test::write_subrecord(out, "PNAM", pnam.bytes);
    fo4::test::write_subrecord(out, "NNAM", nnam.bytes);
    fo4::test::write_subrecord(out, "MNAM", mnam.bytes);
  }
  fo4::test::end_record(out, record);
  record = fo4::test::begin_record(out, "NAVM", 0, 0x802, 131);
  fo4::test::write_subrecord(out, "NVNM", minimal_geometry().bytes);
  fo4::test::end_record(out, record); fo4::test::end_group(out, group);
  group = fo4::test::begin_group(out, "REFR", 0);
  record = fo4::test::begin_record(out, "REFR", 0, 0x812);
  fo4::test::write_subrecord(out, "ZZZZ", sentinel.bytes);
  fo4::test::end_record(out, record); fo4::test::end_group(out, group);
  return read_plugin(out.bytes, "Navigation.esm");
}
ByteWriter sized_geometry(std::uint32_t vertices, std::uint32_t triangles, std::uint32_t edges) {
  ByteWriter b;
  b.u32(15); b.u32(0x12345678); b.u32(0); b.u32(0x810);
  b.u32(vertices);
  for (std::uint32_t i = 0; i < vertices; ++i) { b.f32(0); b.f32(0); b.f32(0); }
  b.u32(triangles);
  for (std::uint32_t i = 0; i < triangles; ++i) {
    b.u16(0); b.u16(1); b.u16(2); b.u16(0xFFFF); b.u16(0xFFFF); b.u16(0xFFFF);
    b.f32(0); b.u8(0); b.u32(0);
  }
  b.u32(edges);
  for (std::uint32_t i = 0; i < edges; ++i) { b.u32(0); b.u32(0x802); b.u16(0); b.u8(0); }
  for (int i = 0; i < 4; ++i) b.u32(0);
  for (int i = 0; i < 9; ++i) b.u32(0);
  return b;
}
Plugin sized_plugin(std::uint32_t vertices, std::uint32_t triangles, std::uint32_t edges) {
  const auto geometry = sized_geometry(vertices, triangles, edges);
  ByteWriter out;
  auto record = fo4::test::begin_record(out, "TES4", 1, 0);
  ByteWriter header; header.f32(1); header.u32(2); header.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", header.bytes); fo4::test::end_record(out, record);
  auto group = fo4::test::begin_group(out, "NAVM", 0);
  record = fo4::test::begin_record(out, "NAVM", 0, 0x800, 131);
  fo4::test::write_subrecord(out, "NVNM", geometry.bytes);
  fo4::test::end_record(out, record);
  record = fo4::test::begin_record(out, "NAVM", 0, 0x802, 131);
  fo4::test::write_subrecord(out, "NVNM", minimal_geometry().bytes);
  fo4::test::end_record(out, record); fo4::test::end_group(out, group);
  return read_plugin(out.bytes, "Navigation.esm");
}
Plugin unreadable_neighbor_plugin(bool undecodable = false) {
  const auto geometry = structure_geometry(false);
  ByteWriter garbage; garbage.u32(0xFFFFFFFF);
  ByteWriter out;
  auto record = fo4::test::begin_record(out, "TES4", 1, 0);
  ByteWriter header; header.f32(1); header.u32(2); header.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", header.bytes); fo4::test::end_record(out, record);
  auto group = fo4::test::begin_group(out, "NAVM", 0);
  record = fo4::test::begin_record(out, "NAVM", 0, 0x800, 131);
  fo4::test::write_subrecord(out, "NVNM", geometry.bytes);
  fo4::test::end_record(out, record);
  record = fo4::test::begin_record(out, "NAVM", undecodable ? 0x00040000u : 0u, 0x802, 131);
  if (undecodable) {
    out.u32(16);
    out.raw("not a zlib stream");
  } else { fo4::test::write_subrecord(out, "NVNM", garbage.bytes); }
  fo4::test::end_record(out, record); fo4::test::end_group(out, group);
  return read_plugin(out.bytes, "Navigation.esm");
}
env::NavmeshTriangle triangle(std::array<std::uint16_t, 3> vertices, std::array<std::int16_t, 3> edges, std::uint32_t flags = 0) {
  env::NavmeshTriangle value;
  value.vertices = vertices;
  value.edges = edges;
  value.clearance = 1.0f;
  value.traversal = 0;
  value.flags = flags;
  return value;
}
template <class Check> void with_environment(Plugin& plugin, Check&& check) {
  const auto bytes = write_plugin(plugin);
  const auto root = std::filesystem::temp_directory_path() /
      ("navmesh_structure_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(root);
  const auto path = root / "Navigation.esm";
  {
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  {
    const std::filesystem::path paths[] = {path};
    const auto loaded = fo4::env::Environment::load(paths);
    check(loaded);
  }
  std::error_code error;
  std::filesystem::remove_all(root, error);
}
template <class Check> void expect_decoded(Plugin& plugin, Check&& check) {
  with_environment(plugin, [&](const fo4::env::Environment& loaded) {
    const auto geometry = fo4::env::decode_navmesh(loaded, *loaded.winner(key_for(0x800)));
    ASSERT_TRUE(geometry.has_value());
    check(*geometry);
  });
}
template <class Check> void expect_covers(Plugin& plugin, Check&& check) {
  with_environment(plugin, [&](const fo4::env::Environment& loaded) {
    const auto covers = fo4::env::decode_navmesh_covers(loaded, *loaded.winner(key_for(0x800)));
    ASSERT_TRUE(covers.has_value());
    check(*covers);
  });
}
TEST(NavmeshStructure, AddVertexAppendsAndRejectsNonFinite) {
  auto plugin = structure_plugin();
  EXPECT_EQ(add_navmesh_vertex(plugin, key_for(0x800), {7, 8, 9}), ScalarMutationStatus::updated);
  EXPECT_THROW(add_navmesh_vertex(plugin, key_for(0x800), {std::numeric_limits<float>::quiet_NaN(), 0, 0}), schema::ScalarError);
  expect_decoded(plugin, [](const env::NavmeshGeometry& g) {
    ASSERT_EQ(g.vertices.size(), 6u);
    EXPECT_EQ(g.vertices[5], (std::array<float, 3>{7, 8, 9}));
  });
}
TEST(NavmeshStructure, VertexRemovalRefusesListsCoversAndReferences) {
  auto listed = structure_plugin();
  EXPECT_THROW(remove_navmesh_vertex(listed, key_for(0x800), 0), schema::ScalarError);
  auto plugin = structure_plugin(false, false);
  EXPECT_THROW(remove_navmesh_vertex(plugin, key_for(0x800), 0), schema::ScalarError);
  EXPECT_EQ(remove_navmesh_cover(plugin, key_for(0x800), 0), ScalarMutationStatus::updated);
  EXPECT_THROW(remove_navmesh_vertex(plugin, key_for(0x800), 1), schema::ScalarError);
  EXPECT_EQ(remove_navmesh_vertex(plugin, key_for(0x800), 0), ScalarMutationStatus::updated);
  expect_decoded(plugin, [](const env::NavmeshGeometry& g) {
    ASSERT_EQ(g.vertices.size(), 4u);
    EXPECT_EQ(g.triangles[0].vertices, (std::array<std::uint16_t, 3>{0, 1, 2}));
    EXPECT_EQ(g.triangles[1].vertices, (std::array<std::uint16_t, 3>{1, 2, 3}));
  });
}
TEST(NavmeshStructure, TriangleAddValidatesAndRemovalRenumbersReferences) {
  auto plugin = structure_plugin(false, false);
  EXPECT_EQ(add_navmesh_triangle(plugin, key_for(0x800), triangle({0, 1, 2}, {-1, -1, -1})), ScalarMutationStatus::updated);
  EXPECT_THROW(add_navmesh_triangle(plugin, key_for(0x800), triangle({0, 1, 9}, {-1, -1, -1})), schema::ScalarError);
  EXPECT_THROW(add_navmesh_triangle(plugin, key_for(0x800), triangle({0, 1, 2}, {3, -1, -1})), schema::ScalarError);
  EXPECT_THROW(add_navmesh_triangle(plugin, key_for(0x800), triangle({0, 1, 2}, {1, -1, -1}, 0x1)), schema::ScalarError);
  EXPECT_EQ(add_navmesh_triangle(plugin, key_for(0x800), triangle({0, 1, 4}, {-1, -1, -1})), ScalarMutationStatus::updated);
  EXPECT_EQ(add_navmesh_edge_link(plugin, key_for(0x800), {0, key_for(0x802), 3, 1}), ScalarMutationStatus::updated);
  EXPECT_THROW(remove_navmesh_triangle(plugin, key_for(0x800), 0), schema::ScalarError);
  EXPECT_THROW(remove_navmesh_triangle(plugin, key_for(0x800), 1), schema::ScalarError);
  EXPECT_EQ(remove_navmesh_triangle(plugin, key_for(0x800), 2), ScalarMutationStatus::updated);
  expect_decoded(plugin, [](const env::NavmeshGeometry& g) {
    ASSERT_EQ(g.triangles.size(), 3u);
    ASSERT_EQ(g.edges.size(), 2u);
    EXPECT_EQ(g.edges.back().triangle, 3);
    EXPECT_EQ(g.edges.back().edge, 1);
  });
}
TEST(NavmeshStructure, EdgeLinkRemovalRefusesExtraEdgeAndAddValidatesTargets) {
  auto plugin = structure_plugin();
  EXPECT_THROW(remove_navmesh_edge_link(plugin, key_for(0x800), 0), schema::ScalarError);
  EXPECT_THROW(add_navmesh_edge_link(plugin, key_for(0x800), {3, key_for(0x802), 1, 2}), schema::ScalarError);
  EXPECT_THROW(add_navmesh_edge_link(plugin, key_for(0x800), {1, key_for(0x802), -1, 2}), schema::ScalarError);
  EXPECT_THROW(add_navmesh_edge_link(plugin, key_for(0x800), {1, key_for(0x812), 1, 2}), schema::ScalarError);
  EXPECT_THROW(add_navmesh_edge_link(plugin, key_for(0x800), {1, FormKey{}, 1, 2}), schema::ScalarError);
  EXPECT_THROW(add_navmesh_edge_link(plugin, key_for(0x800), {0, key_for(0x802), 1, 3}), schema::ScalarError);
  EXPECT_EQ(add_navmesh_edge_link(plugin, key_for(0x800), {1, key_for(0x802), 1, 2}), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navmesh_edge_link(plugin, key_for(0x800), 1), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navmesh_edge_link(plugin, key_for(0x800), 5), ScalarMutationStatus::subrecord_missing);
}
TEST(NavmeshStructure, DoorAddAndRemoveValidateReferenceKinds) {
  auto plugin = structure_plugin();
  EXPECT_THROW(add_navmesh_door(plugin, key_for(0x800), {1, 0xABC, key_for(0x802)}), schema::ScalarError);
  EXPECT_THROW(add_navmesh_door(plugin, key_for(0x800), {4, 0xABC, key_for(0x812)}), schema::ScalarError);
  EXPECT_EQ(add_navmesh_door(plugin, key_for(0x800), {1, 0xABC, key_for(0x812)}), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navmesh_door(plugin, key_for(0x800), 0), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navmesh_door(plugin, key_for(0x800), 5), ScalarMutationStatus::subrecord_missing);
  expect_decoded(plugin, [](const env::NavmeshGeometry& g) {
    ASSERT_EQ(g.doors.size(), 1u);
    EXPECT_EQ(g.doors[0].crc, 0xABCu);
  });
}
TEST(NavmeshStructure, CoverRemovalRefusesMappedCoverAndAddValidatesVertices) {
  auto mapped = structure_plugin(true, false);
  EXPECT_THROW(remove_navmesh_cover(mapped, key_for(0x800), 0), schema::ScalarError);
  EXPECT_THROW(remove_navmesh_triangle(mapped, key_for(0x800), 0), schema::ScalarError);
  auto plugin = structure_plugin();
  EXPECT_THROW(add_navmesh_cover(plugin, key_for(0x800), {{9, 0}, {0, 0, 0, 0}}), schema::ScalarError);
  EXPECT_THROW(add_navmesh_cover(plugin, key_for(0x800), {{9, 0}, {1, 0, 0, 0}}), schema::ScalarError);
  EXPECT_EQ(add_navmesh_cover(plugin, key_for(0x800), {{4, 0}, {1, 0, 0, 0}}), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navmesh_cover(plugin, key_for(0x800), 1), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navmesh_cover(plugin, key_for(0x800), 0), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navmesh_cover(plugin, key_for(0x800), 0), ScalarMutationStatus::subrecord_missing);
}
// Detects: a cover must be removable once its cover triangle mappings are cleared.
TEST(NavmeshStructure, CoverMapEditsUnblockCoverRemoval) {
  auto plugin = structure_plugin(true, false);
  EXPECT_THROW(remove_navmesh_cover(plugin, key_for(0x800), 0), schema::ScalarError);
  EXPECT_THROW(add_navmesh_cover_map(plugin, key_for(0x800), {9, 0}), schema::ScalarError);
  EXPECT_THROW(add_navmesh_cover_map(plugin, key_for(0x800), {0, 9}), schema::ScalarError);
  EXPECT_EQ(add_navmesh_cover_map(plugin, key_for(0x800), {2, 0}), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navmesh_cover_map(plugin, key_for(0x800), 2), ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(remove_navmesh_cover_map(plugin, key_for(0x800), 0), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navmesh_cover_map(plugin, key_for(0x800), 0), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navmesh_cover(plugin, key_for(0x800), 0), ScalarMutationStatus::updated);
  expect_decoded(plugin, [](const env::NavmeshGeometry& g) { EXPECT_EQ(g.triangles.size(), 2u); });
}
TEST(NavmeshStructure, CoverTablesReadKeyThenCoverInStoredOrder) {
  auto plugin = structure_plugin(true, false);
  expect_covers(plugin, [](const env::NavmeshCoverData& data) {
    ASSERT_EQ(data.covers.size(), 1u);
    EXPECT_EQ(data.covers[0].vertices[0], 2u);
    EXPECT_EQ(data.covers[0].vertices[1], 4u);
    ASSERT_EQ(data.cover_map.size(), 1u);
    EXPECT_EQ(data.cover_map[0].key, 1u);
    EXPECT_EQ(data.cover_map[0].cover, 0u);
  });
  auto unmapped = structure_plugin(false, false);
  expect_covers(unmapped, [](const env::NavmeshCoverData& data) {
    EXPECT_EQ(data.covers.size(), 1u);
    EXPECT_TRUE(data.cover_map.empty());
  });
}
TEST(NavmeshStructure, CoverMapAddWritesKeyThenCoverAndValidatesBoth) {
  auto plugin = structure_plugin(true, false);
  EXPECT_THROW(add_navmesh_cover_map(plugin, key_for(0x800), {3, 0}), schema::ScalarError);
  EXPECT_THROW(add_navmesh_cover_map(plugin, key_for(0x800), {8, 0}), schema::ScalarError);
  EXPECT_THROW(add_navmesh_cover_map(plugin, key_for(0x800), {6, 1}), schema::ScalarError);
  EXPECT_EQ(add_navmesh_cover_map(plugin, key_for(0x800), {6, 0}), ScalarMutationStatus::updated);
  expect_covers(plugin, [](const env::NavmeshCoverData& data) {
    ASSERT_EQ(data.cover_map.size(), 2u);
    EXPECT_EQ(data.cover_map[1].key, 6u);
    EXPECT_EQ(data.cover_map[1].cover, 0u);
  });
}
TEST(NavmeshStructure, CoverMapEditsSetAndClearTheTriangleCoverBit) {
  auto plugin = structure_plugin(false, false);
  EXPECT_EQ(add_navmesh_cover_map(plugin, key_for(0x800), {6, 0}), ScalarMutationStatus::updated);
  EXPECT_EQ(add_navmesh_cover_map(plugin, key_for(0x800), {6, 0}), ScalarMutationStatus::updated);
  expect_decoded(plugin, [](const env::NavmeshGeometry& g) { EXPECT_EQ(g.triangles[1].flags, 1u << 18); });
  EXPECT_EQ(remove_navmesh_cover_map(plugin, key_for(0x800), 0), ScalarMutationStatus::updated);
  expect_decoded(plugin, [](const env::NavmeshGeometry& g) { EXPECT_EQ(g.triangles[1].flags, 1u << 18); });
  EXPECT_EQ(remove_navmesh_cover_map(plugin, key_for(0x800), 0), ScalarMutationStatus::updated);
  expect_decoded(plugin, [](const env::NavmeshGeometry& g) { EXPECT_EQ(g.triangles[1].flags, 0u); });
}
TEST(NavmeshStructure, AttachEdgeLinkMarksTheLocalEdgeAsExtra) {
  auto plugin = structure_plugin();
  const auto key = key_for(0x800);
  ASSERT_EQ(add_navmesh_edge_link(plugin, key, {0, key_for(0x802), 0, 1}), ScalarMutationStatus::updated);
  EXPECT_EQ(attach_navmesh_edge_link(plugin, key, 2, 1, 1), ScalarMutationStatus::subrecord_missing);
  EXPECT_THROW(attach_navmesh_edge_link(plugin, key, 1, 2, 1), schema::ScalarError);
  EXPECT_THROW(attach_navmesh_edge_link(plugin, key, 1, 1, 3), schema::ScalarError);
  EXPECT_THROW(attach_navmesh_edge_link(plugin, key, 1, 1, 0), schema::ScalarError);
  EXPECT_THROW(attach_navmesh_edge_link(plugin, key, 1, 0, 2), schema::ScalarError);
  EXPECT_THROW(attach_navmesh_edge_link(plugin, key, 0, 1, 1), schema::ScalarError);
  EXPECT_EQ(attach_navmesh_edge_link(plugin, key, 1, 1, 1), ScalarMutationStatus::updated);
  expect_decoded(plugin, [](const env::NavmeshGeometry& g) {
    EXPECT_EQ(g.triangles[1].edges[1], 1);
    EXPECT_EQ(g.triangles[1].flags, 0x2u);
  });
  EXPECT_THROW(remove_navmesh_edge_link(plugin, key, 1), schema::ScalarError);
}
TEST(NavmeshStructure, AttachEdgeLinkRefusesALinkBeyondTheI16Range) {
  auto plugin = sized_plugin(3, 1, 32768);
  EXPECT_THROW(attach_navmesh_edge_link(plugin, key_for(0x800), 32767, 0, 0), schema::ScalarError);
  EXPECT_EQ(attach_navmesh_edge_link(plugin, key_for(0x800), 32766, 0, 0), ScalarMutationStatus::updated);
}
TEST(NavmeshStructure, CoverDataBytesKeepStoredOrder) {
  auto plugin = structure_plugin();
  EXPECT_EQ(add_navmesh_cover(plugin, key_for(0x800), {{4, 0}, {16, 9, 3, 128}}), ScalarMutationStatus::updated);
  expect_covers(plugin, [](const env::NavmeshCoverData& data) {
    ASSERT_EQ(data.covers.size(), 2u);
    EXPECT_EQ(data.covers[1].vertices[0], 4u);
    EXPECT_EQ(data.covers[1].vertices[1], 0u);
    EXPECT_EQ(data.covers[1].data[0], 16u);
    EXPECT_EQ(data.covers[1].data[1], 9u);
    EXPECT_EQ(data.covers[1].data[2], 3u);
    EXPECT_EQ(data.covers[1].data[3], 128u);
  });
}
TEST(NavmeshStructure, WaypointAddValidatesAndRemoveReparses) {
  auto plugin = structure_plugin();
  EXPECT_THROW(add_navmesh_waypoint(plugin, key_for(0x800), {{std::numeric_limits<float>::quiet_NaN(), 0, 0}, 0, 0}), schema::ScalarError);
  EXPECT_THROW(add_navmesh_waypoint(plugin, key_for(0x800), {{0, 0, 0}, 9, 0}), schema::ScalarError);
  EXPECT_EQ(add_navmesh_waypoint(plugin, key_for(0x800), {{1, 2, 3}, 1, 5}), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navmesh_waypoint(plugin, key_for(0x800), 1), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navmesh_waypoint(plugin, key_for(0x800), 1), ScalarMutationStatus::subrecord_missing);
  expect_decoded(plugin, [](const env::NavmeshGeometry& g) { EXPECT_EQ(g.triangles.size(), 2u); });
}
TEST(NavmeshStructure, MissingAndNonNavmeshRecordsRefuse) {
  auto plugin = structure_plugin();
  EXPECT_EQ(remove_navmesh_vertex(plugin, key_for(0x999), 0), ScalarMutationStatus::record_missing);
  EXPECT_THROW(add_navmesh_vertex(plugin, key_for(0x812), {0, 0, 0}), schema::ScalarError);
  EXPECT_EQ(remove_navmesh_cover(plugin, key_for(0x802), 0), ScalarMutationStatus::subrecord_missing);
}
TEST(NavmeshStructure, EdgeLinkTriangleIsDestinationIndexAndSurvivesLocalRemoval) {
  auto plugin = structure_plugin(false, false);
  EXPECT_EQ(add_navmesh_edge_link(plugin, key_for(0x800), {1, key_for(0x802), 5, 2}), ScalarMutationStatus::updated);
  EXPECT_EQ(add_navmesh_triangle(plugin, key_for(0x800), triangle({0, 1, 2}, {-1, -1, -1})), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navmesh_triangle(plugin, key_for(0x800), 2), ScalarMutationStatus::updated);
  expect_decoded(plugin, [](const env::NavmeshGeometry& g) {
    ASSERT_EQ(g.triangles.size(), 2u);
    ASSERT_EQ(g.edges.size(), 2u);
    EXPECT_EQ(g.edges.back().triangle, 5);
  });
}
TEST(NavmeshStructure, TriangleRemovalRefusesWhileAnotherNavmeshLinksAtOrAboveIt) {
  auto plugin = structure_plugin(false, false);
  ASSERT_EQ(add_navmesh_triangle(plugin, key_for(0x800), triangle({0, 1, 2}, {-1, -1, -1})), ScalarMutationStatus::updated);
  ASSERT_EQ(add_navmesh_edge_link(plugin, key_for(0x802), {1, key_for(0x800), 2, 0}), ScalarMutationStatus::updated);
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW(static_cast<void>(remove_navmesh_triangle(plugin, key_for(0x800), 2)), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
  ASSERT_EQ(remove_navmesh_edge_link(plugin, key_for(0x802), 0), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navmesh_triangle(plugin, key_for(0x800), 2), ScalarMutationStatus::updated);
}
TEST(NavmeshStructure, TriangleRemovalRefusesWhenAnotherNavmeshCannotBeRead) {
  auto plugin = unreadable_neighbor_plugin();
  const auto before = fo4::write_plugin(plugin);
  try {
    static_cast<void>(remove_navmesh_triangle(plugin, key_for(0x800), 0));
    FAIL() << "removal proceeded while another navmesh was unreadable";
  } catch (const schema::ScalarError& error) { EXPECT_STREQ(error.what(), "cannot remove a triangle while another navmesh in this plugin cannot be read"); }
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(NavmeshStructure, TriangleRemovalRefusesWhenAnotherNavmeshCannotBeDecompressed) {
  auto plugin = unreadable_neighbor_plugin(true);
  try {
    static_cast<void>(remove_navmesh_triangle(plugin, key_for(0x800), 0));
    FAIL() << "removal proceeded while a compressed navmesh that may hold an inbound link was undecodable";
  } catch (const schema::ScalarError& error) { EXPECT_STREQ(error.what(), "cannot remove a triangle while another navmesh in this plugin cannot be read"); }
}
TEST(NavmeshStructure, CountCapsRefuseAtTheIndexedWidth) {
  auto vertices_full = sized_plugin(65535, 0, 0);
  EXPECT_THROW(add_navmesh_vertex(vertices_full, key_for(0x800), {0, 0, 0}), schema::ScalarError);
  auto vertices_room = sized_plugin(65534, 0, 0);
  EXPECT_EQ(add_navmesh_vertex(vertices_room, key_for(0x800), {0, 0, 0}), ScalarMutationStatus::updated);
  auto triangles_full = sized_plugin(3, 32767, 0);
  EXPECT_THROW(add_navmesh_triangle(triangles_full, key_for(0x800), triangle({0, 1, 2}, {-1, -1, -1})), schema::ScalarError);
  auto triangles_room = sized_plugin(3, 32766, 0);
  EXPECT_EQ(add_navmesh_triangle(triangles_room, key_for(0x800), triangle({0, 1, 2}, {-1, -1, -1})), ScalarMutationStatus::updated);
  auto edges_full = sized_plugin(3, 0, 32767);
  EXPECT_THROW(add_navmesh_edge_link(edges_full, key_for(0x800), {0, key_for(0x802), 0, 0}), schema::ScalarError);
  auto edges_room = sized_plugin(3, 0, 32766);
  EXPECT_EQ(add_navmesh_edge_link(edges_room, key_for(0x800), {0, key_for(0x802), 0, 0}), ScalarMutationStatus::updated);
}
TEST(NavmeshStructure, RefusedAndMissingEditsLeaveBytesUnchanged) {
  auto plugin = structure_plugin();
  const auto before = write_plugin(plugin);
  EXPECT_THROW(remove_navmesh_vertex(plugin, key_for(0x800), 2), schema::ScalarError);
  EXPECT_THROW(remove_navmesh_triangle(plugin, key_for(0x800), 0), schema::ScalarError);
  EXPECT_EQ(remove_navmesh_door(plugin, key_for(0x800), 9), ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(write_plugin(plugin), before);
}
}
}  // namespace sec_test_navmesh_structure
