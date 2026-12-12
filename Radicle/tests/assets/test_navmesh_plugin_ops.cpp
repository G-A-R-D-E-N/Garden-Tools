#include "fo4/environment/environment.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/navmesh/collect.hpp"
#include "fo4/navmesh/plugin_ops.hpp"
#include "fo4/plugin/navmesh_structure.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"
#include "temp_data_dir.hpp"

#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <optional>
#include <vector>
#include <filesystem>
#include <string_view>

namespace {
using namespace fo4;
using namespace fo4::navmesh;
using fo4::test::ByteWriter;

FormKey navmesh_key() { return {PluginKey::from_filename("Nav.esp"), LocalFormId{0x800}}; }

Mesh two_triangles() {
  Mesh mesh;
  mesh.parent = 0x810;
  mesh.vertices = {{0, 0, 0}, {100, 0, 0}, {100, 100, 0}, {0, 100, 0}};
  Triangle a;
  a.v = {0, 1, 2};
  Triangle b;
  b.v = {0, 2, 3};
  mesh.triangles = {a, b};
  relink(mesh);
  return mesh;
}

Plugin plugin_with(const Mesh& mesh, bool triangle_map, const Mesh* second = nullptr) {
  ByteWriter out;
  auto record = fo4::test::begin_record(out, "TES4", 1, 0);
  ByteWriter header;
  header.f32(1);
  header.u32(1);
  header.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", header.bytes);
  fo4::test::end_record(out, record);
  auto group = fo4::test::begin_group(out, "NAVM", 0);
  record = fo4::test::begin_record(out, "NAVM", 0, 0x800, 131);
  fo4::test::write_subrecord(out, "NVNM", serialize(mesh));
  if (triangle_map) {
    ByteWriter mnam;
    mnam.u32(0x810);
    mnam.u16(1);
    mnam.u16(0);
    fo4::test::write_subrecord(out, "MNAM", mnam.bytes);
  }
  fo4::test::end_record(out, record);
  if (second != nullptr) {
    record = fo4::test::begin_record(out, "NAVM", 0, 0x801, 131);
    fo4::test::write_subrecord(out, "NVNM", serialize(*second));
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
  auto plugin = read_plugin(out.bytes, "Nav.esp");
  assign_record_form_keys(plugin);
  return plugin;
}

TEST(NavmeshPluginOps, SetGeometryRelinksAndRoundTrips) {
  auto plugin = plugin_with(two_triangles(), false);
  auto mesh = read_mesh(plugin, navmesh_key());
  mesh.vertices.push_back({200, 0, 0});
  auto triangles = mesh.triangles;
  Triangle c;
  c.v = {1, 4, 2};
  triangles.push_back(c);
  set_geometry(plugin, navmesh_key(), mesh.vertices, triangles);
  const auto after = read_mesh(plugin, navmesh_key());
  ASSERT_EQ(after.triangles.size(), 3u);
  EXPECT_EQ(after.triangles[0].edge[1], 2);
  EXPECT_EQ(after.triangles[2].edge[2], 0);
}

TEST(NavmeshPluginOps, TriangleMapBlocksChangingTheTriangleCount) {
  auto plugin = plugin_with(two_triangles(), true);
  auto mesh = read_mesh(plugin, navmesh_key());
  mesh.triangles.pop_back();
  EXPECT_THROW(set_geometry(plugin, navmesh_key(), mesh.vertices, mesh.triangles), NavmeshError);
  EXPECT_EQ(read_mesh(plugin, navmesh_key()).triangles.size(), 2u);
}

TEST(NavmeshPluginOps, InvalidIndexIsRefusedAndLeavesThePluginUntouched) {
  auto plugin = plugin_with(two_triangles(), false);
  auto mesh = read_mesh(plugin, navmesh_key());
  mesh.triangles[0].v[0] = 9;
  EXPECT_THROW(set_geometry(plugin, navmesh_key(), mesh.vertices, mesh.triangles), NavmeshError);
  EXPECT_EQ(read_mesh(plugin, navmesh_key()).triangles[0].v[0], 0);
}

TEST(NavmeshPluginOps, CheckReportsAnInvertedTriangle) {
  auto mesh = two_triangles();
  std::swap(mesh.triangles[1].v[1], mesh.triangles[1].v[2]);
  auto plugin = plugin_with(mesh, false);
  const auto issues = check_navmesh(plugin, navmesh_key());
  const auto inverted = std::count_if(issues.begin(), issues.end(), [](const Issue& i) { return i.kind == IssueKind::inverted; });
  EXPECT_EQ(inverted, 1);
}

TEST(NavmeshPluginOps, FindCoverWritesCoversForBoundaryEdges) {
  auto plugin = plugin_with(two_triangles(), false);
  const auto count = find_cover_edges(plugin, navmesh_key());
  EXPECT_EQ(count, 4u);
  EXPECT_EQ(read_mesh(plugin, navmesh_key()).covers.size(), 4u);
}

TEST(NavmeshPluginOps, CoverEdgeEditsAreWrittenAndARefusedBatchLeavesThePluginUntouched) {
  auto plugin = plugin_with(two_triangles(), true);
  const std::vector<CoverEdit> add{{0, 0, true, std::nullopt}, {1, 1, true, std::array<std::uint8_t, 4>{30, 2, 0, 0}}};
  const auto stats = edit_cover_edges(plugin, navmesh_key(), add);
  EXPECT_EQ(stats.added, 2u);
  auto mesh = read_mesh(plugin, navmesh_key());
  ASSERT_EQ(mesh.covers.size(), 2u);
  ASSERT_TRUE(cover_at(mesh, 1, 1).has_value());
  EXPECT_EQ(mesh.covers[*cover_at(mesh, 1, 1)].data[0], 30);
  EXPECT_NE(mesh.triangles[1].flags & 0x20000u, 0u);

  const std::vector<CoverEdit> refused{{0, 0, false, std::nullopt}, {0, 2, true, std::nullopt}};
  EXPECT_THROW(edit_cover_edges(plugin, navmesh_key(), refused), NavmeshError);
  EXPECT_EQ(read_mesh(plugin, navmesh_key()).covers.size(), 2u);

  edit_cover_edges(plugin, navmesh_key(), std::vector<CoverEdit>{{0, 0, false, std::nullopt}});
  mesh = read_mesh(plugin, navmesh_key());
  ASSERT_EQ(mesh.covers.size(), 1u);
  EXPECT_FALSE(cover_at(mesh, 0, 0).has_value());
  EXPECT_EQ(mesh.triangles[0].flags & k_flag_cover_mask, 0u);
}

TEST(NavmeshPluginOps, DeleteRefusesAMastersNavmeshAndRemovesOwnOnes) {
  auto plugin = plugin_with(two_triangles(), false);
  const FormKey vanilla{PluginKey::from_filename("Fallout4.esm"), LocalFormId{0x800}};
  const auto env = env::Environment::from_plugins({plugin});
  EXPECT_THROW(delete_navmesh(plugin, env, vanilla), NavmeshError);
  EXPECT_FALSE(owns_navmesh(plugin, vanilla));
  delete_navmesh(plugin, env, navmesh_key());
  EXPECT_THROW(read_mesh(plugin, navmesh_key()), NavmeshError);
}

TEST(NavmeshPluginOps, DeleteDropsThePortalLinksOtherNavmeshesHaveToIt) {
  auto right = two_triangles();
  for (auto& v : right.vertices) v[0] += 100;
  ASSERT_GT(link_borders(right, 0x800, two_triangles(), k_border_tolerance), 0u);
  auto plugin = plugin_with(two_triangles(), false, &right);
  const FormKey other{PluginKey::from_filename("Nav.esp"), LocalFormId{0x801}};
  ASSERT_FALSE(read_mesh(plugin, other).links.empty());
  delete_navmesh(plugin, env::Environment::from_plugins({plugin}), navmesh_key());
  const auto after = read_mesh(plugin, other);
  EXPECT_TRUE(std::none_of(after.links.begin(), after.links.end(), [](const EdgeLink& l) { return l.navmesh == 0x800; }));
}

std::vector<std::byte> world_plugin(bool with_master) {
  ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", with_master ? 0x80 : 0, 0, 131);
  ByteWriter hedr;
  hedr.f32(1);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (with_master) {
    fo4::test::write_subrecord(out, "MAST", std::string_view{"Base.esm\0", 9});
    fo4::test::write_subrecord(out, "DATA", std::string_view{"\0\0\0\0\0\0\0\0", 8});
  }
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "WRLD", 0);
  const auto world = fo4::test::begin_record(out, "WRLD", 0, 0x800, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"TestWorld\0", 10});
  fo4::test::end_record(out, world);
  fo4::test::end_group(out, group);
  return out.bytes;
}

TEST(NavmeshPluginOps, FinalizeOverridesAMasterNeighbourThatNeedsABackLink) {
  const auto world = FormKey::parse("000800:Base.esm");
  auto base = read_plugin(world_plugin(false), "Base.esm");
  const auto home = fo4::forms::create_exterior_cell(
      base, fo4::forms::ExteriorCellCreation{.worldspace = world, .x = 0, .y = 0, .editor_id = std::string_view{"Home"}});
  const auto east = fo4::forms::create_exterior_cell(
      base, fo4::forms::ExteriorCellCreation{.worldspace = world, .x = 1, .y = 0, .editor_id = std::string_view{"East"}});
  const auto east_navmesh = create_navmesh(base, east);
  auto right = two_triangles();
  for (auto& v : right.vertices) v[0] += 100;
  set_geometry(base, east_navmesh, right.vertices, right.triangles);

  fo4::test::TempDataDir dir;
  dir.write("Base.esm", fo4::write_plugin(base), 0);
  const std::vector<std::filesystem::path> paths{dir.path() / "Base.esm"};
  const auto env = env::Environment::load(paths);

  auto patch = read_plugin(world_plugin(true), "Patch.esp");
  const auto ours = create_navmesh_in_cell(patch, env, home);
  const auto left = two_triangles();
  set_geometry(patch, ours, left.vertices, left.triangles);

  const auto stats = finalize_navmesh(patch, env, home, ours);

  EXPECT_GT(stats.border_links, 0u);
  ASSERT_EQ(stats.neighbours.size(), 1u);
  EXPECT_EQ(stats.neighbours[0], east_navmesh);
  const auto overridden = read_mesh(patch, east_navmesh);
  EXPECT_TRUE(std::any_of(overridden.links.begin(), overridden.links.end(),
                          [](const EdgeLink& l) { return l.type == 0 && l.navmesh != 0; }));
  EXPECT_TRUE(read_mesh(base, east_navmesh).links.empty());
}

TEST(NavmeshPluginOps, FinalizeRebuildsPortalLinksToSameCellNavmeshes) {
  const auto world = FormKey::parse("000800:Base.esm");
  auto base = read_plugin(world_plugin(false), "Base.esm");
  const auto home = fo4::forms::create_exterior_cell(
      base, fo4::forms::ExteriorCellCreation{.worldspace = world, .x = 0, .y = 0, .editor_id = std::string_view{"Home"}});
  const auto sibling = create_navmesh(base, home);
  auto right = two_triangles();
  for (auto& v : right.vertices) v[0] += 100;
  set_geometry(base, sibling, right.vertices, right.triangles);

  fo4::test::TempDataDir dir;
  dir.write("Base.esm", fo4::write_plugin(base), 0);
  const std::vector<std::filesystem::path> paths{dir.path() / "Base.esm"};
  const auto env = env::Environment::load(paths);

  auto patch = read_plugin(world_plugin(true), "Patch.esp");
  const auto ours = create_navmesh_in_cell(patch, env, home);
  const auto left = two_triangles();
  set_geometry(patch, ours, left.vertices, left.triangles);

  const auto stats = finalize_navmesh(patch, env, home, ours);

  EXPECT_GT(stats.border_links, 0u);
  const auto mesh = read_mesh(patch, ours);
  EXPECT_TRUE(std::any_of(mesh.links.begin(), mesh.links.end(),
                          [](const EdgeLink& l) { return l.type == 0 && l.navmesh != 0; }));
  const auto again = finalize_navmesh(patch, env, home, ours);
  EXPECT_EQ(again.border_links, stats.border_links);

  const auto portal = [](const EdgeLink& l) { return l.type == 0; };
  const auto linked = read_mesh(patch, sibling);
  ASSERT_TRUE(std::any_of(linked.links.begin(), linked.links.end(), portal));
  auto moved = left;
  for (auto& v : moved.vertices) v[0] -= 300;
  set_geometry(patch, ours, moved.vertices, moved.triangles);
  EXPECT_EQ(finalize_navmesh(patch, env, home, ours).border_links, 0u);
  const auto after = read_mesh(patch, sibling);
  EXPECT_TRUE(std::none_of(after.links.begin(), after.links.end(), portal));
}

std::vector<SoupTriangle> floor_at(float z) {
  return {{{Vertex{0, 0, z}, Vertex{100, 0, z}, Vertex{0, 100, z}}}};
}

TEST(NavmeshCollect, PlaceSoupAppliesScaleAndPosition) {
  const auto placed = place_soup(std::vector<SoupTriangle>{{{Vertex{0, 0, 0}, Vertex{1, 0, 0}, Vertex{0, 1, 0}}}},
                                 {10, 0, 0}, {0, 0, 0}, 2.0f);
  ASSERT_EQ(placed.size(), 1u);
  EXPECT_NEAR(placed[0].p[1][0], 12.0f, 1e-4f);
  EXPECT_NEAR(placed[0].p[2][1], 2.0f, 1e-4f);
  EXPECT_NEAR(placed[0].p[0][0], 10.0f, 1e-4f);
}

TEST(NavmeshCollect, GroundBelowFindsTheHighestSurfaceUnderTheReach) {
  auto soup = floor_at(0.0f);
  const auto upper = floor_at(50.0f);
  soup.insert(soup.end(), upper.begin(), upper.end());
  EXPECT_NEAR(*ground_below(soup, 10, 10, 60, 0), 50.0f, 1e-3f);
  EXPECT_NEAR(*ground_below(soup, 10, 10, 10, 0), 0.0f, 1e-3f);
  EXPECT_NEAR(*ground_below(soup, 10, 10, 10, 45), 50.0f, 1e-3f);
  EXPECT_FALSE(ground_below(soup, 90, 90, 60, 0).has_value());
  EXPECT_FALSE(ground_below(soup, 10, 10, -5, 0).has_value());
}

TEST(NavmeshCollect, CellBoundsUseTheGridForExteriorsAndTheSoupForInteriors) {
  CellSoup exterior;
  exterior.grid = std::make_pair(-3, 5);
  const auto b = cell_bounds(exterior);
  EXPECT_FLOAT_EQ(b.min[0], -12288.0f);
  EXPECT_FLOAT_EQ(b.max[1], 24576.0f);
  CellSoup interior;
  interior.interior = true;
  interior.triangles = floor_at(3.0f);
  const auto i = cell_bounds(interior);
  EXPECT_FLOAT_EQ(i.max[0], 100.0f);
  EXPECT_FLOAT_EQ(i.min[2], 3.0f);
}

}  // namespace
