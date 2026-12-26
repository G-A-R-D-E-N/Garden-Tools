#include "env_node_fixture.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_navmesh.h"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/terrain.hpp"
#include "fo4/navmesh/mesh.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace fo4::test::envnode;
namespace nav = fo4::navmesh;

constexpr std::uint32_t k_cell_west = 0x802;
constexpr std::uint32_t k_cell_east = 0x803;
constexpr std::uint32_t k_cell_bare = 0x804;

std::vector<Node> land_cell(std::uint32_t cell_id, std::uint32_t land_id, std::int32_t x) {
  std::vector<Node> temporary;
  if (land_id != 0) temporary.push_back(rec("LAND", land_id, {{"VHGT", capi_lod::vhgt(10.0f)}}));
  return {rec("CELL", cell_id, {{"DATA", {std::byte{0}, std::byte{0}}}, {"XCLC", capi_lod::xclc(x, 0)}}), grp(cell_id, 6, {grp(cell_id, 9, std::move(temporary))})};
}

std::vector<std::byte> world_bytes(const std::vector<std::string>& masters, bool with_world) {
  if (!with_world) return make_plugin(masters, {});
  auto cells = land_cell(k_cell_west, 0x812, 0);
  for (auto& node : land_cell(k_cell_east, 0x813, 1)) cells.push_back(std::move(node));
  for (auto& node : land_cell(k_cell_bare, 0, 2)) cells.push_back(std::move(node));
  return make_plugin(masters, {top("WRLD", {rec("WRLD", 0x800, {{"EDID", zstring("TestWorld")}}),
                                              grp(0x800, 1, {grp(0, 4, {grp(0, 5, std::move(cells))})})})});
}

fo4::FormKey to_key(radicle_form_key key) {
  return {fo4::PluginKey::from_filename(key.plugin), fo4::LocalFormId{key.local_id}};
}

class NavmeshGenerateCApi : public ::testing::Test {
 protected:
  void SetUp() override {
    root = std::filesystem::temp_directory_path() /
           ("garden_navmesh_generate_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
  }

  void TearDown() override {
    radicle_plugin_destroy(plugin);
    radicle_env_destroy(env);
    radicle_assets_destroy(assets);
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
  }

  void put(const std::string& name, const std::vector<std::byte>& bytes) { capi_lod::write_bytes(root / name, bytes); }

  void open(const std::vector<std::string>& env_files, const std::string& plugin_file) {
    radicle_plugin_destroy(plugin);
    radicle_env_destroy(env);
    radicle_assets_destroy(assets);
    plugin = nullptr;
    env = nullptr;
    assets = nullptr;
    std::vector<std::string> paths;
    for (const auto& name : env_files) paths.push_back((root / name).string());
    std::vector<const char*> pointers;
    for (const auto& path : paths) pointers.push_back(path.c_str());
    ASSERT_EQ(radicle_env_load(pointers.data(), pointers.size(), &env), RADICLE_STATUS_OK) << radicle_last_error();
    ASSERT_EQ(radicle_assets_open(root.string().c_str(), nullptr, 0, &assets), RADICLE_STATUS_OK) << radicle_last_error();
    ASSERT_EQ(radicle_plugin_read_file((root / plugin_file).string().c_str(), &plugin), RADICLE_STATUS_OK)
        << radicle_last_error();
  }

  fo4::Plugin written(const std::string& name) const {
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    EXPECT_EQ(radicle_plugin_write_bytes(plugin, &bytes, &size), RADICLE_STATUS_OK);
    auto parsed = fo4::read_plugin(std::as_bytes(std::span{bytes, size}), name);
    radicle_free_bytes(bytes);
    return parsed;
  }

  std::vector<std::byte> written_bytes() const {
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    EXPECT_EQ(radicle_plugin_write_bytes(plugin, &bytes, &size), RADICLE_STATUS_OK);
    std::vector<std::byte> out(reinterpret_cast<const std::byte*>(bytes), reinterpret_cast<const std::byte*>(bytes) + size);
    radicle_free_bytes(bytes);
    return out;
  }

  radicle_form_key create(const char* owner, std::uint32_t cell) {
    radicle_form_key made{nullptr, 0};
    EXPECT_EQ(radicle_plugin_create_navmesh(plugin, {owner, cell}, &made), RADICLE_STATUS_OK) << radicle_last_error();
    return made;
  }

  std::filesystem::path root;
  radicle_env* env{nullptr};
  radicle_assets* assets{nullptr};
  radicle_plugin* plugin{nullptr};
};

std::size_t unlinked_slots(const nav::Mesh& mesh) {
  std::size_t count = 0;
  for (const auto& tri : mesh.triangles) {
    for (const auto edge : tri.edge) count += edge < 0 ? 1 : 0;
  }
  return count;
}

}  // namespace

TEST_F(NavmeshGenerateCApi, DefaultSettingsMatchNullSettings) {
  radicle_navmesh_generate_settings settings{};
  ASSERT_EQ(radicle_navmesh_generate_default_settings(&settings), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_navmesh_generate_default_settings(nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  const nav::GenerateSettings native;
  EXPECT_EQ(settings.cell_size, native.cell_size);
  EXPECT_EQ(settings.agent_height, native.agent_height);
  EXPECT_EQ(settings.agent_radius, native.agent_radius);
  EXPECT_EQ(settings.max_climb, native.max_climb);
  EXPECT_EQ(settings.max_slope_degrees, native.max_slope_degrees);
  put("Test.esp", world_bytes({}, true));
  open({"Test.esp"}, "Test.esp");
  const auto navmesh = create("Test.esp", k_cell_west);
  radicle_navmesh_generate_stats with_null{};
  radicle_navmesh_generate_stats with_defaults{};
  ASSERT_EQ(radicle_plugin_generate_navmesh(plugin, env, assets, {"Test.esp", k_cell_west}, navmesh, nullptr, &with_null),
            RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_plugin_generate_navmesh(plugin, env, assets, {"Test.esp", k_cell_west}, navmesh, &settings, &with_defaults),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(with_null.triangle_count, with_defaults.triangle_count);
  EXPECT_EQ(with_null.vertex_count, with_defaults.vertex_count);
}

TEST_F(NavmeshGenerateCApi, FlatLandGeneratesALinkedMeshThatRoundTrips) {
  put("Test.esp", world_bytes({}, true));
  open({"Test.esp"}, "Test.esp");
  const auto navmesh = create("Test.esp", k_cell_west);
  radicle_navmesh_generate_stats stats{};
  ASSERT_EQ(radicle_plugin_generate_navmesh(plugin, env, assets, {"Test.esp", k_cell_west}, navmesh, nullptr, &stats),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_GT(stats.triangle_count, 100u);
  EXPECT_GT(stats.land_triangle_count, 0u);
  EXPECT_EQ(stats.model_count, 0u);
  EXPECT_EQ(stats.soup_triangle_count, stats.land_triangle_count);
  const auto native_env = fo4::env::Environment::load(std::vector<std::filesystem::path>{root / "Test.esp"});
  const auto cell = fo4::FormKey::parse("000802:Test.esp");
  std::optional<float> ground;
  for (const auto& child : native_env.cell_children(cell)) {
    if (child.ref->record->header.signature != fo4::Signature::from_string("LAND")) continue;
    const auto grid = fo4::env::decode_land_heights(fo4::env::decode_landscape(native_env, *child.ref));
    ASSERT_TRUE(grid.has_value());
    ground = grid->heights[0];
  }
  ASSERT_TRUE(ground.has_value());
  const auto patch = written("Test.esp");
  const auto key = to_key(navmesh);
  const auto mesh = nav::read_mesh(patch, key);
  ASSERT_EQ(mesh.triangles.size(), stats.triangle_count);
  ASSERT_EQ(mesh.vertices.size(), stats.vertex_count);
  for (const auto& vertex : mesh.vertices) {
    EXPECT_NEAR(vertex[2], *ground, 1e-3f);
    EXPECT_GE(vertex[0], 0.0f);
    EXPECT_LE(vertex[0], 4096.0f);
    EXPECT_GE(vertex[1], 0.0f);
    EXPECT_LE(vertex[1], 4096.0f);
  }
  EXPECT_LT(unlinked_slots(mesh), mesh.triangles.size() * 3 / 4);
  for (const auto& issue : nav::check(mesh)) {
    EXPECT_NE(issue.kind, nav::IssueKind::degenerate);
    EXPECT_NE(issue.kind, nav::IssueKind::inverted);
    EXPECT_NE(issue.kind, nav::IssueKind::bad_index);
    EXPECT_NE(issue.kind, nav::IssueKind::stale_edge);
  }
  put("Roundtrip.esp", written_bytes());
  radicle_env* reloaded = nullptr;
  const auto path = (root / "Roundtrip.esp").string();
  const char* paths[] = {path.c_str()};
  ASSERT_EQ(radicle_env_load(paths, 1, &reloaded), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_record** records = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_cell_navmeshes(reloaded, {"Roundtrip.esp", k_cell_west}, &records, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 1u);
  const radicle_navmesh* decoded = nullptr;
  ASSERT_EQ(radicle_navmesh_decode(reloaded, records[0], &decoded), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(decoded->vertex_count, stats.vertex_count);
  EXPECT_EQ(decoded->triangle_count, stats.triangle_count);
  EXPECT_EQ(decoded->parent.grid_x, 0);
  radicle_navmesh_free(decoded);
  radicle_free_record_array(records);
  radicle_env_destroy(reloaded);
  radicle_navmesh_generate_settings coarse{};
  ASSERT_EQ(radicle_navmesh_generate_default_settings(&coarse), RADICLE_STATUS_OK);
  coarse.cell_size *= 2.0f;
  radicle_navmesh_generate_stats again{};
  ASSERT_EQ(radicle_plugin_generate_navmesh(plugin, env, assets, {"Test.esp", k_cell_west}, navmesh, &coarse, &again),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_LT(again.triangle_count, stats.triangle_count);
  EXPECT_EQ(nav::read_mesh(written("Test.esp"), key).triangles.size(), again.triangle_count);
}

TEST_F(NavmeshGenerateCApi, ARefusedNavmeshCopyLeavesThePluginByteIdentical) {
  auto master = make_plugin({}, {top("CELL", {grp(0, 2, {grp(0, 3, {
      rec("CELL", 0x800, {{"DATA", {std::byte{1}, std::byte{0}}}, {"FULL", {std::byte{0x34}, std::byte{0x12}, std::byte{0}, std::byte{0}}}}),
      grp(0x800, 6, {grp(0x800, 9, {rec("NAVM", 0x801)})})})})})});
  master[8] |= std::byte{0x80};
  put("Loc.esm", master);
  put("Test.esp", make_plugin({}, {}));
  open({"Loc.esm"}, "Test.esp");
  const auto before = written_bytes();
  radicle_navmesh_finalize_stats stats{};
  EXPECT_EQ(radicle_plugin_finalize_navmesh(plugin, env, {"Loc.esm", 0x800}, {"Loc.esm", 0x801}, &stats, nullptr, 0),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("string tables"), std::string::npos);
  EXPECT_EQ(written_bytes(), before);
}

TEST_F(NavmeshGenerateCApi, RefusalsLeaveThePluginUnchanged) {
  put("Test.esp", world_bytes({}, true));
  open({"Test.esp"}, "Test.esp");
  const radicle_form_key west{"Test.esp", k_cell_west};
  const auto navmesh = create("Test.esp", k_cell_west);
  const auto before = written_bytes();
  radicle_navmesh_generate_stats stats{};
  EXPECT_EQ(radicle_plugin_generate_navmesh(nullptr, env, assets, west, navmesh, nullptr, &stats), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_generate_navmesh(plugin, nullptr, assets, west, navmesh, nullptr, &stats), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_generate_navmesh(plugin, env, nullptr, west, navmesh, nullptr, &stats), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_generate_navmesh(plugin, env, assets, {nullptr, 0}, navmesh, nullptr, &stats), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_generate_navmesh(plugin, env, assets, west, {nullptr, 0}, nullptr, &stats), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_navmesh_generate_settings bad{};
  ASSERT_EQ(radicle_navmesh_generate_default_settings(&bad), RADICLE_STATUS_OK);
  bad.cell_size = 1.0f;
  EXPECT_EQ(radicle_plugin_generate_navmesh(plugin, env, assets, west, navmesh, &bad, &stats), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_navmesh_generate_default_settings(&bad), RADICLE_STATUS_OK);
  bad.max_slope_degrees = 90.0f;
  EXPECT_EQ(radicle_plugin_generate_navmesh(plugin, env, assets, west, navmesh, &bad, &stats), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_navmesh_generate_default_settings(&bad), RADICLE_STATUS_OK);
  bad.agent_height = 100000.0f;
  EXPECT_EQ(radicle_plugin_generate_navmesh(plugin, env, assets, west, navmesh, &bad, &stats), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_generate_navmesh(plugin, env, assets, {"Test.esp", 0x8FF}, navmesh, nullptr, &stats), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_generate_navmesh(plugin, env, assets, {"Test.esp", 0x812}, navmesh, nullptr, &stats), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_generate_navmesh(plugin, env, assets, west, {"Test.esp", 0x8FF}, nullptr, &stats), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_generate_navmesh(plugin, env, assets, {"Test.esp", k_cell_bare}, navmesh, nullptr, &stats), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("no collision"), std::string::npos);
  EXPECT_EQ(written_bytes(), before);
}

TEST_F(NavmeshGenerateCApi, FinalizeLinksTheBordersOfAdjacentCells) {
  put("Test.esp", world_bytes({}, true));
  open({"Test.esp"}, "Test.esp");
  const auto west = create("Test.esp", k_cell_west);
  const auto east = create("Test.esp", k_cell_east);
  radicle_navmesh_generate_stats stats{};
  ASSERT_EQ(radicle_plugin_generate_navmesh(plugin, env, assets, {"Test.esp", k_cell_west}, west, nullptr, &stats), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(radicle_plugin_generate_navmesh(plugin, env, assets, {"Test.esp", k_cell_east}, east, nullptr, &stats), RADICLE_STATUS_OK)
      << radicle_last_error();
  put("Base.esp", written_bytes());
  open({"Base.esp"}, "Base.esp");
  radicle_navmesh_finalize_stats finalized{};
  radicle_form_key neighbours[4]{};
  EXPECT_EQ(radicle_plugin_finalize_navmesh(plugin, env, {"Base.esp", k_cell_west}, west, nullptr, neighbours, 4), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_finalize_navmesh(plugin, env, {"Base.esp", k_cell_west}, {"Base.esp", west.local_id}, &finalized, neighbours, 4),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_GT(finalized.border_links, 0u);
  ASSERT_EQ(finalized.neighbour_count, 1u);
  EXPECT_EQ(neighbours[0].local_id, east.local_id);
  EXPECT_STREQ(neighbours[0].plugin, "Base.esp");
  const auto patch = written("Base.esp");
  const auto is_portal = [](const nav::EdgeLink& link) { return link.type == 0 && link.navmesh != 0; };
  for (const auto id : {west.local_id, east.local_id}) {
    const auto mesh = nav::read_mesh(patch, {fo4::PluginKey::from_filename("Base.esp"), fo4::LocalFormId{id}});
    EXPECT_TRUE(std::any_of(mesh.links.begin(), mesh.links.end(), is_portal));
  }
  radicle_navmesh_finalize_stats counted{};
  ASSERT_EQ(radicle_plugin_finalize_navmesh(plugin, env, {"Base.esp", k_cell_west}, {"Base.esp", west.local_id}, &counted, nullptr, 0),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(counted.border_links, finalized.border_links);
  EXPECT_EQ(counted.neighbour_count, 0u);
}

TEST_F(NavmeshGenerateCApi, AMasterNavmeshIsOverriddenIntoThePatch) {
  put("Test.esp", world_bytes({}, true));
  open({"Test.esp"}, "Test.esp");
  const auto west = create("Test.esp", k_cell_west);
  put("Base.esp", written_bytes());
  put("Patch.esp", world_bytes({"Base.esp"}, false));
  open({"Base.esp", "Patch.esp"}, "Patch.esp");
  const auto before = written_bytes();
  const radicle_form_key base_cell{"Base.esp", k_cell_west};
  const radicle_form_key base_navmesh{"Base.esp", west.local_id};
  radicle_navmesh_generate_stats stats{};
  const auto status = radicle_plugin_generate_navmesh(plugin, env, assets, base_cell, base_navmesh, nullptr, &stats);
  ASSERT_EQ(status, RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_GT(stats.triangle_count, 100u);
  const auto patch = written("Patch.esp");
  const auto mesh = nav::read_mesh(patch, {fo4::PluginKey::from_filename("Base.esp"), fo4::LocalFormId{west.local_id}});
  EXPECT_EQ(mesh.triangles.size(), stats.triangle_count);
  open({"Base.esp", "Patch.esp"}, "Patch.esp");
  EXPECT_EQ(radicle_plugin_generate_navmesh(plugin, env, assets, {"Base.esp", k_cell_bare}, base_navmesh, nullptr, &stats), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(written_bytes(), before);
}
