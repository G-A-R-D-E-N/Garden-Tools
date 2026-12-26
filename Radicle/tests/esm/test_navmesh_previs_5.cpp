#include "esm_test_helpers.hpp"
#include "fo4/c_api_navmesh.h"
#include "fo4/core/error.hpp"
#include "fo4/environment/navmesh_rules.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/shape/shape_mesh.hpp"
#include "fo4/nif/vertex_desc.hpp"
#include "fo4/previs/csg.hpp"
#include "fo4/previs/detect.hpp"
#include "esm_cell_world_fixture.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>

namespace sec_test_navmesh_walk {
using fo4::test::esm::ByteWriter;
namespace {
struct Tri {
  std::array<std::uint16_t, 3> vertices;
  std::array<std::uint16_t, 3> edges;
  std::uint8_t traversal;
  std::uint32_t flags;
};
struct Link {
  std::uint32_t type;
  std::uint32_t navmesh;
  std::uint16_t triangle;
  std::uint8_t edge;
};
struct DoorRow {
  std::uint16_t triangle;
  std::uint32_t door;
};
struct Mesh {
  std::vector<std::array<float, 3>> vertices;
  std::vector<Tri> triangles;
  std::vector<Link> links;
  std::vector<DoorRow> doors;
  bool exterior{false};
};
ByteWriter encode(const Mesh& mesh) {
  ByteWriter b;
  b.u32(15); b.u32(0x12345678); b.u32(mesh.exterior ? 0x810 : 0);
  if (mesh.exterior) { b.u16(0xFFFE); b.u16(7); } else b.u32(0x811);
  b.u32(static_cast<std::uint32_t>(mesh.vertices.size()));
  for (const auto& v : mesh.vertices) { b.f32(v[0]); b.f32(v[1]); b.f32(v[2]); }
  b.u32(static_cast<std::uint32_t>(mesh.triangles.size()));
  for (const auto& t : mesh.triangles) {
    for (const auto v : t.vertices) b.u16(v);
    for (const auto e : t.edges) b.u16(e);
    b.f32(0); b.u8(t.traversal); b.u32(t.flags);
  }
  b.u32(static_cast<std::uint32_t>(mesh.links.size()));
  for (const auto& l : mesh.links) { b.u32(l.type); b.u32(l.navmesh); b.u16(l.triangle); b.u8(l.edge); }
  b.u32(static_cast<std::uint32_t>(mesh.doors.size()));
  for (const auto& d : mesh.doors) { b.u16(d.triangle); b.u32(0xE48B73F3); b.u32(d.door); }
  for (int i = 0; i < 4; ++i) b.u32(0);
  for (int i = 0; i < 8; ++i) b.f32(0);
  return b;
}
constexpr std::uint16_t k_none = 0xFFFF;
constexpr float k_scale = fo4::env::k_walk_metres_per_unit;
Mesh mesh_a() {
  Mesh m;
  m.exterior = true;
  m.vertices = {{0, 0, 0}, {100, 0, 0}, {0, 100, 0}, {100, 100, 0}};
  m.triangles = {
      {{0, 1, 2}, {0, 1, 3}, 0x01, 0x7u}, {{1, 3, 2}, {k_none, 2, 4}, 0x04, 0x6u}, {{0, 1, 9}, {k_none, k_none, k_none}, 0x01, 0}, };
  m.links = {{0, 0x801, 1, 0}, {0, 0x800, 0, 2}, {1, 0x801, 1, 0}, {0, 0x8FF, 0, 0}, {0, 0x800, 2, 0}};
  m.doors = {{0, 0x810}, {1, 0x810}, {0, 0x810}, {1, 0x811}, {2, 0x811}, {7, 0x812}, {0, 0}};
  return m;
}
Mesh mesh_b() {
  Mesh m;
  m.vertices = {{100, 0, 0}, {0, 0, 0}, {0, -100, 0}, {0, 100, 0}};
  m.triangles = {
      {{0, 1, 3}, {k_none, k_none, k_none}, 0, 0}, {{0, 1, 2}, {k_none, k_none, k_none}, 0, 0}, };
  return m;
}
Mesh mesh_fan() {
  Mesh m;
  m.vertices = {{0, 0, 0}, {100, 0, 0}, {50, 86.6f, 0}, {-50, 86.6f, 0}, {-100, 0, 0}, {-50, -86.6f, 0}, {50, -86.6f, 0}};
  m.triangles = {
      {{0, 1, 2}, {5, 1, 1}, 0, 0x2u}, {{0, 2, 3}, {0, k_none, 2}, 0x01, 0}, {{0, 3, 4}, {1, k_none, 3}, 0, 0}, {{0, 4, 5}, {2, 0, 4}, 0, 0x2u},
      {{0, 5, 6}, {3, k_none, 5}, 0, 0}, {{0, 6, 1}, {4, k_none, 0}, 0, 0}, };
  m.links = {{0, 0x804, 0, 0}, {1, 0x804, 1, 1}};
  m.doors = {{1, 0x830}, {5, 0x831}};
  return m;
}
Mesh mesh_annex() {
  Mesh m;
  m.vertices = {{-100, 0, 0}, {-50, -86.6f, 0}, {-161.6f, -93.3f, 0}, {-100, -170, 0}};
  m.triangles = {
      {{0, 1, 2}, {0, 1, k_none}, 0, 0x1u}, {{2, 1, 3}, {0, k_none, k_none}, 0, 0}, };
  m.links = {{0, 0x803, 3, 1}};
  return m;
}
ByteWriter race_data(std::size_t size, std::uint32_t flags2) {
  ByteWriter b;
  b.bytes.resize(size);
  if (size >= 92) {
    b.bytes[88] = std::byte{static_cast<std::uint8_t>(flags2)};
    b.bytes[89] = std::byte{static_cast<std::uint8_t>(flags2 >> 8)};
    b.bytes[90] = std::byte{static_cast<std::uint8_t>(flags2 >> 16)};
    b.bytes[91] = std::byte{static_cast<std::uint8_t>(flags2 >> 24)};
  }
  return b;
}
radicle_form_key key(std::uint32_t id) { return {"Walk.esm", id}; }
class NavmeshWalk : public testing::Test {
protected:
  void SetUp() override {
    root = std::filesystem::temp_directory_path() / ("radicle_walk_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    path = root / "Walk.esm";
    ByteWriter out;
    auto r = fo4::test::begin_record(out, "TES4", 1, 0);
    ByteWriter h; h.f32(1); h.u32(4); h.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", h.bytes); fo4::test::end_record(out, r);
    auto g = fo4::test::begin_group(out, "NAVM", 0);
    r = fo4::test::begin_record(out, "NAVM", 0, 0x800);
    fo4::test::write_subrecord(out, "NVNM", encode(mesh_a()).bytes); fo4::test::end_record(out, r);
    r = fo4::test::begin_record(out, "NAVM", 0, 0x801);
    fo4::test::write_subrecord(out, "NVNM", encode(mesh_b()).bytes); fo4::test::end_record(out, r);
    r = fo4::test::begin_record(out, "NAVM", 0, 0x802);
    fo4::test::end_record(out, r);
    r = fo4::test::begin_record(out, "NAVM", 0, 0x803);
    fo4::test::write_subrecord(out, "NVNM", encode(mesh_fan()).bytes); fo4::test::end_record(out, r);
    r = fo4::test::begin_record(out, "NAVM", 0, 0x804);
    fo4::test::write_subrecord(out, "NVNM", encode(mesh_annex()).bytes); fo4::test::end_record(out, r);
    fo4::test::end_group(out, g);
    g = fo4::test::begin_group(out, "REFR", 0);
    r = fo4::test::begin_record(out, "REFR", 0, 0x830);
    ByteWriter name; name.u32(0x900);
    ByteWriter lock; lock.u8(255); lock.u8(0); lock.u8(0); lock.u8(0); lock.u32(0x832); lock.u8(0); lock.bytes.resize(16);
    fo4::test::write_subrecord(out, "NAME", name.bytes); fo4::test::write_subrecord(out, "XLOC", lock.bytes);
    fo4::test::end_record(out, r);
    fo4::test::end_group(out, g);
    g = fo4::test::begin_group(out, "RACE", 0);
    const auto add_race = [&](std::uint32_t id, const ByteWriter& data) {
      const auto record_offset = fo4::test::begin_record(out, "RACE", 0, id);
      fo4::test::write_subrecord(out, "DATA", data.bytes); fo4::test::end_record(out, record_offset);
    };
    add_race(0x820, race_data(124, 0x800));
    add_race(0x821, race_data(124, 0x7FF));
    add_race(0x822, race_data(40, 0));
    r = fo4::test::begin_record(out, "RACE", 0, 0x823);
    fo4::test::end_record(out, r);
    ByteWriter old_race; old_race.bytes.resize(100); old_race.bytes[69] = std::byte{0x08};
    r = fo4::test::begin_record(out, "RACE", 0, 0x824, 108);
    fo4::test::write_subrecord(out, "DATA", old_race.bytes); fo4::test::end_record(out, r);
    fo4::test::end_group(out, g);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  }
  void TearDown() override { std::error_code error; std::filesystem::remove_all(root, error); }
  fo4::env::Environment load() {
    const std::filesystem::path paths[] = {path};
    return fo4::env::Environment::load(paths);
  }
  static const fo4::env::RecordRef& record(const fo4::env::Environment& env, std::uint32_t id) {
    return *env.winner(fo4::FormKey{fo4::PluginKey::from_filename("Walk.esm"), fo4::LocalFormId{id}});
  }
  radicle_env* open_env() {
    const auto name = path.string(); const char* paths[] = {name.c_str()};
    radicle_env* env = nullptr;
    EXPECT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);
    return env;
  }
  std::filesystem::path root, path;
};
void expect_point(const std::array<float, 3>& value, float x, float y, float z) {
  EXPECT_NEAR(value[0], x, 1e-4f);
  EXPECT_NEAR(value[1], y, 1e-4f);
  EXPECT_NEAR(value[2], z, 1e-4f);
}
TEST_F(NavmeshWalk, ViewConvertsAxesAndScaleAndFillsClassesAndSkipsBadTriangles) {
  const auto env = load();
  const auto view = fo4::env::build_walk_view(env, record(env, 0x800), 0.1f);
  ASSERT_TRUE(view);
  EXPECT_EQ(view->navmesh.local().value(), 0x800u);
  EXPECT_TRUE(view->has_grid);
  EXPECT_EQ(view->grid_x, 7);
  EXPECT_EQ(view->grid_y, -2);
  ASSERT_EQ(view->vertices.size(), 4u);
  expect_point(view->vertices[1], 100 * k_scale, 0, 0);
  expect_point(view->vertices[2], 0, 0, -100 * k_scale);
  ASSERT_EQ(view->triangles.size(), 3u);
  EXPECT_EQ(view->triangles[1], (std::array<std::uint32_t, 3>{1, 3, 2}));
  EXPECT_EQ(view->triangles[2], (std::array<std::uint32_t, 3>{0, 0, 0}));
  EXPECT_EQ(view->triangle_class, (std::vector<std::uint32_t>{0x01, 0x04, 0}));
  EXPECT_EQ(view->skipped_triangles, 1u);
  const auto interior = fo4::env::build_walk_view(env, record(env, 0x801), 0.1f);
  ASSERT_TRUE(interior);
  EXPECT_FALSE(interior->has_grid);
  EXPECT_FALSE(fo4::env::build_walk_view(env, record(env, 0x802), 0.1f));
}
TEST_F(NavmeshWalk, LinksAreResolvedInsetAndCarryTheEdgeVerdict) {
  const auto env = load();
  const auto view = fo4::env::build_walk_view(env, record(env, 0x800), 0.1f);
  ASSERT_TRUE(view);
  ASSERT_EQ(view->links.size(), 3u);
  const auto& first = view->links[0];
  EXPECT_EQ(first.source_triangle, 0u);
  EXPECT_EQ(first.source_edge, 0u);
  EXPECT_EQ(first.target_navmesh.local().value(), 0x801u);
  EXPECT_EQ(first.target_triangle, 1u);
  EXPECT_EQ(first.target_edge, 0u);
  EXPECT_EQ(first.verdict, fo4::env::PathVerdict::passable);
  expect_point(first.start, 50 * k_scale - 0.044721f, 0, -0.089443f);
  expect_point(first.end, 50 * k_scale - 0.044721f, 0, 0.089443f);
  const auto& own = view->links[1];
  EXPECT_EQ(own.source_triangle, 0u);
  EXPECT_EQ(own.source_edge, 1u);
  EXPECT_EQ(own.target_navmesh.local().value(), 0x800u);
  EXPECT_EQ(own.target_triangle, 0u);
  EXPECT_EQ(own.target_edge, 2u);
  EXPECT_EQ(own.verdict, fo4::env::PathVerdict::passable);
  const auto& typed = view->links[2];
  EXPECT_EQ(typed.source_triangle, 1u);
  EXPECT_EQ(typed.source_edge, 1u);
  EXPECT_EQ(typed.target_triangle, 1u);
  EXPECT_EQ(typed.verdict, fo4::env::PathVerdict::unknown);
}
TEST_F(NavmeshWalk, InsetIsClampedToHalfWayToTheCentroid) {
  const auto env = load();
  const auto view = fo4::env::build_walk_view(env, record(env, 0x800), 100.0f);
  ASSERT_TRUE(view);
  ASSERT_FALSE(view->links.empty());
  expect_point(view->links[0].start, (50 - 8.33333f) * k_scale, 0, -16.66667f * k_scale);
  expect_point(view->links[0].end, (50 - 8.33333f) * k_scale, 0, 16.66667f * k_scale);
}
TEST_F(NavmeshWalk, DoorRegionsGroupValidTrianglesByDoorKeyAndDropTheRest) {
  const auto env = load();
  const auto view = fo4::env::build_walk_view(env, record(env, 0x800), 0.1f);
  ASSERT_TRUE(view);
  ASSERT_EQ(view->doors.size(), 2u);
  EXPECT_EQ(view->doors[0].door.local().value(), 0x810u);
  EXPECT_EQ(view->doors[0].triangles, (std::vector<std::uint32_t>{0, 1}));
  EXPECT_EQ(view->doors[1].door.local().value(), 0x811u);
  EXPECT_EQ(view->doors[1].triangles, (std::vector<std::uint32_t>{1}));
}
TEST_F(NavmeshWalk, AbiViewMatchesTheCoreAndRefusesBadArguments) {
  const auto env = load();
  const auto core = fo4::env::build_walk_view(env, record(env, 0x800), 0.1f);
  ASSERT_TRUE(core);
  radicle_env* abi = open_env();
  ASSERT_NE(abi, nullptr);
  const radicle_record* navm = nullptr;
  ASSERT_EQ(radicle_env_winner(abi, key(0x800), &navm), RADICLE_STATUS_OK);
  const radicle_walk_view* view = nullptr;
  ASSERT_EQ(radicle_navmesh_walk_view(abi, navm, 0.1f, &view), RADICLE_STATUS_OK);
  ASSERT_NE(view, nullptr);
  EXPECT_EQ(view->has_geometry, 1);
  EXPECT_EQ(view->navmesh.local_id, 0x800u);
  EXPECT_EQ(view->has_grid, 1);
  EXPECT_EQ(view->grid_x, 7);
  EXPECT_EQ(view->grid_y, -2);
  EXPECT_FLOAT_EQ(view->metres_per_unit, k_scale);
  ASSERT_EQ(view->vertex_count, 4u);
  EXPECT_FLOAT_EQ(view->vertices[2].z, core->vertices[2][2]);
  ASSERT_EQ(view->triangle_count, 3u);
  EXPECT_EQ(view->triangles[3], 1u);
  EXPECT_EQ(view->triangles[4], 3u);
  EXPECT_EQ(view->triangle_class[0], 0x01u);
  EXPECT_EQ(view->skipped_triangle_count, 1u);
  ASSERT_EQ(view->link_count, 3u);
  EXPECT_EQ(view->links[0].verdict, RADICLE_PATH_PASSABLE);
  EXPECT_EQ(view->links[0].target_navmesh.local_id, 0x801u);
  EXPECT_EQ(view->links[0].target_triangle, 1u);
  EXPECT_EQ(view->links[2].verdict, RADICLE_PATH_UNKNOWN);
  EXPECT_FLOAT_EQ(view->links[0].start.x, core->links[0].start[0]);
  ASSERT_EQ(view->door_count, 2u);
  EXPECT_EQ(view->doors[0].door.local_id, 0x810u);
  EXPECT_EQ(view->doors[0].first_triangle, 0u);
  EXPECT_EQ(view->doors[0].triangle_count, 2u);
  EXPECT_EQ(view->doors[1].first_triangle, 2u);
  ASSERT_EQ(view->door_triangle_count, 3u);
  EXPECT_EQ(view->door_triangles[2], 1u);
  radicle_navmesh_walk_view_free(view);
  radicle_navmesh_walk_view_free(nullptr);
  const radicle_record* empty = nullptr;
  ASSERT_EQ(radicle_env_winner(abi, key(0x802), &empty), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_navmesh_walk_view(abi, empty, 0.1f, &view), RADICLE_STATUS_OK);
  EXPECT_EQ(view->has_geometry, 0);
  EXPECT_EQ(view->vertex_count, 0u);
  radicle_navmesh_walk_view_free(view);
  view = nullptr;
  EXPECT_EQ(radicle_navmesh_walk_view(nullptr, navm, 0.1f, &view), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_navmesh_walk_view(abi, nullptr, 0.1f, &view), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_navmesh_walk_view(abi, navm, 0.1f, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_navmesh_walk_view(abi, navm, -1.0f, &view), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_navmesh_walk_view(abi, navm, std::numeric_limits<float>::quiet_NaN(), &view), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(view, nullptr);
  radicle_env* other = open_env();
  EXPECT_EQ(radicle_navmesh_walk_view(other, navm, 0.1f, &view), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(other);
  radicle_env_destroy(abi);
}
TEST_F(NavmeshWalk, AgentProfileReadsTheLargePathingFlagFromTheRaceAndDefaultsWithoutOne) {
  const auto env = load();
  const auto fallback = fo4::env::agent_profile(env, std::nullopt);
  ASSERT_TRUE(fallback);
  EXPECT_NEAR(fallback->radius, 35 * k_scale, 1e-6f);
  EXPECT_NEAR(fallback->height, 128 * k_scale, 1e-6f);
  EXPECT_FALSE(fallback->large);
  EXPECT_EQ(fallback->forbidden_class, 0u);
  const auto race_key = [](std::uint32_t id) {
    return fo4::FormKey{fo4::PluginKey::from_filename("Walk.esm"), fo4::LocalFormId{id}};
  };
  const auto large = fo4::env::agent_profile(env, race_key(0x820));
  ASSERT_TRUE(large);
  EXPECT_TRUE(large->large);
  EXPECT_EQ(large->forbidden_class, fo4::env::k_walk_class_large_forbidden);
  const auto normal = fo4::env::agent_profile(env, race_key(0x821));
  ASSERT_TRUE(normal);
  EXPECT_FALSE(normal->large);
  EXPECT_EQ(normal->forbidden_class, 0u);
  const auto old_layout = fo4::env::agent_profile(env, race_key(0x824));
  ASSERT_TRUE(old_layout);
  EXPECT_TRUE(old_layout->large);
  EXPECT_FALSE(fo4::env::agent_profile(env, race_key(0x800)));
  EXPECT_FALSE(fo4::env::agent_profile(env, race_key(0x9FF)));
  EXPECT_THROW(fo4::env::agent_profile(env, race_key(0x822)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::agent_profile(env, race_key(0x823)), fo4::env::WorldDecodeError);
  const auto view = fo4::env::build_walk_view(env, record(env, 0x800), 0.1f);
  ASSERT_TRUE(view);
  EXPECT_NE(view->triangle_class[0] & large->forbidden_class, 0u);
  EXPECT_EQ(view->triangle_class[1] & large->forbidden_class, 0u);
  EXPECT_EQ(view->triangle_class[0] & normal->forbidden_class, 0u);
}
TEST_F(NavmeshWalk, AgentProfileThroughTheAbiReportsStatusPerCase) {
  radicle_env* abi = open_env();
  ASSERT_NE(abi, nullptr);
  radicle_agent_profile profile{};
  ASSERT_EQ(radicle_walk_agent_profile(abi, radicle_form_key{}, &profile), RADICLE_STATUS_OK);
  EXPECT_EQ(profile.large, 0);
  EXPECT_FLOAT_EQ(profile.radius, 35 * k_scale);
  EXPECT_FLOAT_EQ(profile.height, 128 * k_scale);
  ASSERT_EQ(radicle_walk_agent_profile(abi, key(0x820), &profile), RADICLE_STATUS_OK);
  EXPECT_EQ(profile.large, 1);
  EXPECT_EQ(profile.forbidden_class, fo4::env::k_walk_class_large_forbidden);
  ASSERT_EQ(radicle_walk_agent_profile(abi, key(0x821), &profile), RADICLE_STATUS_OK);
  EXPECT_EQ(profile.large, 0);
  EXPECT_EQ(profile.forbidden_class, 0u);
  EXPECT_EQ(radicle_walk_agent_profile(abi, key(0x800), &profile), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_walk_agent_profile(abi, key(0x822), &profile), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_walk_agent_profile(abi, radicle_form_key{"Walk.esm", 0x7FFFFFFF}, &profile), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_walk_agent_profile(nullptr, key(0x820), &profile), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_walk_agent_profile(abi, key(0x820), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(abi);
}
using fo4::env::NavmeshPathStatus;
fo4::FormKey core_key(std::uint32_t id) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Walk.esm"), fo4::LocalFormId{id}};
}
std::vector<std::uint32_t> triangles_of(const fo4::env::NavmeshPath& path) {
  std::vector<std::uint32_t> out;
  for (const auto& node : path.nodes) out.push_back(node.triangle);
  return out;
}
constexpr float k_hop = 57.735f;
TEST_F(NavmeshWalk, PathTakesTheShorterWayRoundTheFanAndHonoursTheTraversalClassFilter) {
  const auto env = load();
  fo4::env::NavmeshPathOptions options;
  const auto direct = fo4::env::find_navmesh_path(env, core_key(0x803), 0, core_key(0x803), 2, options);
  ASSERT_EQ(direct.status, NavmeshPathStatus::found);
  EXPECT_EQ(triangles_of(direct), (std::vector<std::uint32_t>{0, 1, 2}));
  EXPECT_NEAR(direct.cost, 2 * k_hop, 0.05f);
  const auto same = fo4::env::find_navmesh_path(env, core_key(0x803), 4, core_key(0x803), 4, options);
  ASSERT_EQ(same.status, NavmeshPathStatus::found);
  EXPECT_EQ(triangles_of(same), (std::vector<std::uint32_t>{4}));
  EXPECT_FLOAT_EQ(same.cost, 0.0f);
  options.forbidden_class = 0x1;
  const auto around = fo4::env::find_navmesh_path(env, core_key(0x803), 0, core_key(0x803), 2, options);
  ASSERT_EQ(around.status, NavmeshPathStatus::found);
  EXPECT_EQ(triangles_of(around), (std::vector<std::uint32_t>{0, 5, 4, 3, 2}));
  EXPECT_NEAR(around.cost, 4 * k_hop, 0.1f);
  const auto forbidden_goal = fo4::env::find_navmesh_path(env, core_key(0x803), 0, core_key(0x803), 1, options);
  EXPECT_EQ(forbidden_goal.status, NavmeshPathStatus::no_path);
  EXPECT_TRUE(forbidden_goal.nodes.empty());
}
TEST_F(NavmeshWalk, PathRefusesUnresolvedEndpointsAndMalformedTriangles) {
  const auto env = load();
  const fo4::env::NavmeshPathOptions options;
  EXPECT_EQ(fo4::env::find_navmesh_path(env, core_key(0x803), 6, core_key(0x803), 0, options).status, NavmeshPathStatus::invalid_endpoint);
  EXPECT_EQ(fo4::env::find_navmesh_path(env, core_key(0x803), 0, core_key(0x803), 6, options).status, NavmeshPathStatus::invalid_endpoint);
  EXPECT_EQ(fo4::env::find_navmesh_path(env, core_key(0x9FF), 0, core_key(0x803), 0, options).status, NavmeshPathStatus::invalid_endpoint);
  EXPECT_EQ(fo4::env::find_navmesh_path(env, core_key(0x802), 0, core_key(0x803), 0, options).status, NavmeshPathStatus::invalid_endpoint);
  EXPECT_EQ(fo4::env::find_navmesh_path(env, core_key(0x800), 2, core_key(0x800), 0, options).status, NavmeshPathStatus::invalid_endpoint);
}
TEST_F(NavmeshWalk, PathDoorsFollowTheCallerStateAndLockAndUnknownDoorsStayClosedByDefault) {
  const auto env = load();
  fo4::env::NavmeshPathOptions options;
  options.door_states = {{core_key(0x830), {true, false}}};
  const auto detour = fo4::env::find_navmesh_path(env, core_key(0x803), 0, core_key(0x803), 2, options);
  ASSERT_EQ(detour.status, NavmeshPathStatus::found);
  EXPECT_EQ(triangles_of(detour), (std::vector<std::uint32_t>{0, 5, 4, 3, 2}));
  for (const auto& node : detour.nodes) EXPECT_FALSE(node.needs_opening);
  options.door_states = {{core_key(0x830), {true, true}}};
  const auto opened = fo4::env::find_navmesh_path(env, core_key(0x803), 0, core_key(0x803), 2, options);
  ASSERT_EQ(opened.status, NavmeshPathStatus::found);
  EXPECT_EQ(triangles_of(opened), (std::vector<std::uint32_t>{0, 1, 2}));
  EXPECT_TRUE(opened.nodes[1].needs_opening);
  EXPECT_FALSE(opened.nodes[0].needs_opening);
  options.door_states = {{core_key(0x830), {true, false}}, {core_key(0x831), {true, true}}};
  const auto shut = fo4::env::find_navmesh_path(env, core_key(0x803), 0, core_key(0x803), 2, options);
  EXPECT_EQ(shut.status, NavmeshPathStatus::no_path);
  options.allow_unknown_doors = true;
  const auto through_unknown = fo4::env::find_navmesh_path(env, core_key(0x803), 0, core_key(0x803), 2, options);
  ASSERT_EQ(through_unknown.status, NavmeshPathStatus::found);
  EXPECT_EQ(triangles_of(through_unknown), (std::vector<std::uint32_t>{0, 5, 4, 3, 2}));
  options = {};
  options.door_states = {{core_key(0x830), {true, false}}};
  const auto blocked_start = fo4::env::find_navmesh_path(env, core_key(0x803), 1, core_key(0x803), 3, options);
  EXPECT_EQ(blocked_start.status, NavmeshPathStatus::no_path);
}
TEST_F(NavmeshWalk, PathCrossesEdgeLinksOnlyWhenTheTypeIsKnownUnlessAskedOtherwise) {
  const auto env = load();
  fo4::env::NavmeshPathOptions options;
  options.door_states = {{core_key(0x831), {true, false}}};
  const auto portal = fo4::env::find_navmesh_path(env, core_key(0x803), 0, core_key(0x804), 1, options);
  ASSERT_EQ(portal.status, NavmeshPathStatus::found);
  EXPECT_EQ(triangles_of(portal), (std::vector<std::uint32_t>{0, 1, 2, 3, 0, 1}));
  EXPECT_EQ(portal.nodes[3].navmesh, core_key(0x803));
  EXPECT_EQ(portal.nodes[4].navmesh, core_key(0x804));
  EXPECT_TRUE(portal.nodes[4].via_link);
  EXPECT_FALSE(portal.nodes[5].via_link);
  EXPECT_FALSE(portal.nodes[3].via_link);
  options.allow_unknown_links = true;
  const auto shortcut = fo4::env::find_navmesh_path(env, core_key(0x803), 0, core_key(0x804), 1, options);
  ASSERT_EQ(shortcut.status, NavmeshPathStatus::found);
  EXPECT_EQ(triangles_of(shortcut), (std::vector<std::uint32_t>{0, 1}));
  EXPECT_TRUE(shortcut.nodes[1].via_link);
  EXPECT_LT(shortcut.cost, portal.cost);
  const auto back = fo4::env::find_navmesh_path(env, core_key(0x804), 1, core_key(0x803), 3, fo4::env::NavmeshPathOptions{});
  ASSERT_EQ(back.status, NavmeshPathStatus::found);
  EXPECT_EQ(triangles_of(back), (std::vector<std::uint32_t>{1, 0, 3}));
}
TEST_F(NavmeshWalk, PathThroughTheAbiSizesTheBufferZeroesOutputsAndReportsStatusPerCase) {
  radicle_env* abi = open_env();
  ASSERT_NE(abi, nullptr);
  size_t count = 99;
  int32_t found = 7;
  float cost = 5.0f;
  ASSERT_EQ(radicle_navmesh_find_path(abi, key(0x803), 0, key(0x803), 2, nullptr, nullptr, 0, &count, &found, &cost), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 3u);
  EXPECT_EQ(found, 1);
  EXPECT_NEAR(cost, 2 * k_hop, 0.05f);
  radicle_navmesh_path_node nodes[2];
  for (auto& node : nodes) node = {key(0x9FF), 77, 77};
  ASSERT_EQ(radicle_navmesh_find_path(abi, key(0x803), 0, key(0x803), 2, nullptr, nodes, 2, &count, &found, &cost), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 3u);
  EXPECT_EQ(nodes[0].triangle, 0u);
  EXPECT_EQ(nodes[1].triangle, 1u);
  EXPECT_EQ(nodes[1].navmesh.local_id, 0x803u);
  radicle_navmesh_path_node four[4];
  const radicle_navmesh_path_door doors[] = {{key(0x830), {1, 1}}};
  radicle_navmesh_path_options options{};
  options.doors = doors;
  options.door_count = 1;
  ASSERT_EQ(radicle_navmesh_find_path(abi, key(0x803), 0, key(0x803), 2, &options, four, 4, &count, &found, &cost), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 3u);
  EXPECT_EQ(four[1].flags, RADICLE_NAVMESH_PATH_NODE_NEEDS_OPENING);
  EXPECT_EQ(four[3].triangle, 0u);
  EXPECT_EQ(four[3].navmesh.plugin, nullptr);
  options = {};
  options.flags = RADICLE_NAVMESH_PATH_ALLOW_UNKNOWN_LINKS;
  ASSERT_EQ(radicle_navmesh_find_path(abi, key(0x803), 0, key(0x804), 1, &options, four, 4, &count, &found, &cost), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 2u);
  EXPECT_EQ(four[1].navmesh.local_id, 0x804u);
  EXPECT_EQ(four[1].flags, RADICLE_NAVMESH_PATH_NODE_VIA_LINK);
  const radicle_navmesh_path_door shut[] = {{key(0x830), {1, 0}}, {key(0x831), {1, 1}}};
  options = {};
  options.doors = shut;
  options.door_count = 2;
  four[0] = {key(0x803), 5, 5};
  ASSERT_EQ(radicle_navmesh_find_path(abi, key(0x803), 0, key(0x803), 2, &options, four, 4, &count, &found, &cost), RADICLE_STATUS_OK);
  EXPECT_EQ(found, 0);
  EXPECT_EQ(count, 0u);
  EXPECT_FLOAT_EQ(cost, 0.0f);
  EXPECT_EQ(four[0].navmesh.plugin, nullptr);
  EXPECT_EQ(four[0].triangle, 0u);
  found = 7; count = 99; cost = 5.0f;
  EXPECT_EQ(radicle_navmesh_find_path(abi, key(0x803), 9, key(0x803), 2, nullptr, nullptr, 0, &count, &found, &cost), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(found, 0);
  EXPECT_EQ(radicle_navmesh_find_path(nullptr, key(0x803), 0, key(0x803), 2, nullptr, nullptr, 0, &count, &found, &cost), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_navmesh_find_path(abi, key(0x803), 0, key(0x803), 2, nullptr, nullptr, 0, nullptr, &found, &cost), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_navmesh_find_path(abi, key(0x803), 0, key(0x803), 2, nullptr, nullptr, 2, &count, &found, &cost), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_navmesh_find_path(abi, radicle_form_key{}, 0, key(0x803), 2, nullptr, nullptr, 0, &count, &found, &cost), RADICLE_STATUS_INVALID_ARGUMENT);
  options = {};
  options.door_count = 1;
  EXPECT_EQ(radicle_navmesh_find_path(abi, key(0x803), 0, key(0x803), 2, &options, nullptr, 0, &count, &found, &cost), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(abi);
}
}
}  // namespace sec_test_navmesh_walk

namespace sec_test_previs_csg_write_p2 {
namespace fs = std::filesystem;
namespace {
fo4::previs::CsgRow make_csg_row(std::uint32_t offset, std::uint32_t word_a, std::uint32_t word_b, std::uint32_t vertices, std::uint32_t indices) {
  fo4::previs::CsgRow row{};
  const std::uint32_t fields[5] = {offset, word_a, word_b, vertices, indices};
  for (std::size_t i = 0; i < 5; ++i) {
    for (std::size_t b = 0; b < 4; ++b) { row.bytes[i * 4 + b] = static_cast<std::byte>((fields[i] >> (8 * b)) & 0xFFu); }
  }
  return row;
}
std::vector<std::vector<std::byte>> stream_chunks(std::size_t stream_bytes) {
  std::vector<std::vector<std::byte>> chunks;
  for (std::size_t at = 0; at < stream_bytes; at += fo4::previs::k_csg_inflated_chunk_max) {
    const auto length = std::min(fo4::previs::k_csg_inflated_chunk_max, stream_bytes - at);
    chunks.push_back(fo4::test::zlib_compress(std::vector<std::byte>(length)));
  }
  return chunks;
}
fo4::nif::ShapeMeshData make_shape(std::uint64_t descriptor, std::size_t vertices, const std::vector<float>& x) {
  fo4::nif::ShapeMeshData shape;
  shape.vertex_desc = descriptor;
  const auto stride = static_cast<std::size_t>(descriptor & 0xFu) * 4u;
  const bool full = ((descriptor >> 44U) & fo4::nif::k_vertex_full_precision) != 0;
  const auto slot = full ? 16u : 8u;
  for (std::size_t v = 0; v < vertices; ++v) {
    std::vector<std::byte> vertex(stride);
    if (full) {
      const float lanes[4] = {x[v % x.size()], 128.0f - static_cast<float>(v), 0.25f, -1.0f};
      std::memcpy(vertex.data(), lanes, sizeof lanes);
    } else { for (std::size_t i = 0; i < slot; ++i) vertex[i] = static_cast<std::byte>((v * 31u + i * 5u) & 0xFFu); }
    for (std::size_t i = slot; i < stride; ++i) vertex[i] = static_cast<std::byte>((v * 17u + i * 3u + 1u) & 0xFFu);
    shape.vertices.insert(shape.vertices.end(), vertex.begin(), vertex.end());
  }
  for (std::uint16_t i = 0; i < 3; ++i) shape.indices.push_back(i);
  return shape;
}
std::string refusal_text(fo4::nif::ShapeMeshData shape, std::size_t trim = 0) {
  if (trim != 0) shape.vertices.resize(shape.vertices.size() - trim);
  try {
    (void)fo4::previs::csg_mesh_from_shape(shape);
  } catch (const fo4::parse_error& error) { return error.parse_message(); }
  return "";
}
}
TEST(PrevisCsgWriter, GeneratedTwentyByteRowRoundTripsStrideDescriptorAndPositions) {
  constexpr std::uint64_t k_desc = 0x0001B00000430205ull;
  constexpr std::size_t k_stride = 20;
  const std::uint16_t lanes[3][3] = {{0x3C00, 0x4000, 0x4200}, {0xBC00, 0x3800, 0x0000}, {0x4400, 0xC000, 0x4800}};
  fo4::nif::ShapeMeshData shape;
  shape.vertex_desc = k_desc;
  for (std::size_t v = 0; v < 3; ++v) {
    std::vector<std::byte> vertex(k_stride, static_cast<std::byte>(0x11 * (v + 1)));
    const std::uint16_t slot[4] = {lanes[v][0], lanes[v][1], lanes[v][2], 0x3C00};
    std::memcpy(vertex.data(), slot, sizeof slot);
    shape.vertices.insert(shape.vertices.end(), vertex.begin(), vertex.end());
  }
  shape.indices = {0, 1, 2};
  const auto mesh = fo4::previs::csg_mesh_from_shape(shape);
  EXPECT_EQ(mesh.vertex_desc, k_desc);
  EXPECT_EQ(mesh.vertices, shape.vertices);
  const auto built = fo4::previs::build_csg(std::vector<fo4::previs::CsgMeshObject>{mesh});
  const auto parsed = fo4::previs::parse_csg(built.bytes);
  ASSERT_EQ(parsed.rows.size(), 1u);
  const auto row = fo4::previs::decode_csg_row(parsed.rows[0].bytes);
  EXPECT_EQ(row.vertex_desc, k_desc);
  EXPECT_EQ(fo4::previs::csg_vertex_stride(row), k_stride);
  EXPECT_EQ(row.vertex_count, 3u);
  EXPECT_EQ(row.index_count, 3u);
  const auto stream = fo4::previs::inflate_csg_stream(parsed);
  ASSERT_EQ(stream.size(), 3 * k_stride + 3 * 2u);
  EXPECT_TRUE(std::equal(shape.vertices.begin(), shape.vertices.end(), stream.begin()));
  EXPECT_EQ(fo4::previs::csg_mesh_positions(mesh), (std::vector<float>{1.0f, 2.0f, 3.0f, -1.0f, 0.5f, 0.0f, 4.0f, -2.0f, 8.0f}));
}
TEST(PrevisCsgCheck, UnshippedShapeLayoutsAreRefusedNotWritten) {
  const std::vector<float> plain{0.0f};
  EXPECT_NE(refusal_text(make_shape(0x0005B00050430208ull, 4, plain)).find("none of the four layouts the game ships"), std::string::npos);
  EXPECT_NE(refusal_text(make_shape(0x0000100000000003ull, 4, plain)).find("the shape's vertex layout"), std::string::npos);
  const std::uint64_t full = 0x0043B00007650408ull;
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float inf = std::numeric_limits<float>::infinity();
  for (const float bad : {65536.0f, 65520.0f, 65505.0f, -65536.0f, nan, inf, -inf}) {
    EXPECT_NE(refusal_text(make_shape(full, 4, {bad})).find("not finite or is past the half range of 65504"), std::string::npos) << bad;
  }
  auto bad_lane = make_shape(full, 4, {1.0f});
  const float past = 70000.0f;
  std::memcpy(bad_lane.vertices.data() + 2 * 32 + 12, &past, sizeof past);
  EXPECT_NE(refusal_text(bad_lane).find("at vertex 2"), std::string::npos);
  EXPECT_NE(refusal_text(make_shape(full, 4, plain), 5).find("not whole vertices"), std::string::npos);
  struct Round {
    float value;
    std::uint16_t half;
  };
  const Round rounded[] = {{0.1f, 0x2E66},          {1.0e-8f, 0x0000},       {-0.1f, 0xAE66},         {573.25f, 0x607A},
                           {573.75f, 0x607C},       {-573.25f, 0xE07A},      {-573.75f, 0xE07C},      {5.9604645e-08f, 0x0001},
                           {6.1035156e-05f, 0x0400}, {-0.0f, 0x8000},        {65504.0f, 0x7BFF},      {-65504.0f, 0xFBFF}};
  for (const auto& expect : rounded) {
    const auto mesh = fo4::previs::csg_mesh_from_shape(make_shape(full, 1, {expect.value}));
    std::uint16_t first = 0;
    std::memcpy(&first, mesh.vertices.data(), sizeof first);
    EXPECT_EQ(first, expect.half) << expect.value;
  }
  const auto lane_four = fo4::previs::csg_mesh_from_shape(make_shape(full, 1, {573.25f}));
  EXPECT_EQ(lane_four.vertices.size(), 24u);
  auto fourth = make_shape(full, 1, {0.0f});
  const float tie = 573.75f;
  std::memcpy(fourth.vertices.data() + 12, &tie, sizeof tie);
  const auto fourth_mesh = fo4::previs::csg_mesh_from_shape(fourth);
  std::uint16_t lane[4]{};
  std::memcpy(lane, fourth_mesh.vertices.data(), sizeof lane);
  EXPECT_EQ(lane[3], 0x607C);
  const auto positions = fo4::previs::csg_mesh_positions(fo4::previs::csg_mesh_from_shape(make_shape(full, 2, {573.25f, 0.1f})));
  ASSERT_EQ(positions.size(), 6u);
  EXPECT_EQ(positions[0], 573.0f);
  EXPECT_EQ(positions[1], 128.0f);
  EXPECT_EQ(positions[2], 0.25f);
  EXPECT_EQ(positions[3], 0.0999755859375f);
  EXPECT_EQ(positions[4], 127.0f);
  auto stored = make_shape(0x0000900000020003ull, 3, plain);
  stored.vertices[12 + 1] = std::byte{0x7C};
  const auto stored_mesh = fo4::previs::csg_mesh_from_shape(stored);
  const auto stored_text = [&] {
    try {
      (void)fo4::previs::csg_mesh_positions(stored_mesh);
    } catch (const fo4::parse_error& error) { return error.parse_message(); }
    return std::string();
  }();
  EXPECT_NE(stored_text.find("half infinity or NaN at vertex 1"), std::string::npos) << stored_text;
  fo4::previs::CsgMeshObject raw;
  raw.vertex_desc = full;
  raw.vertex_count = 4;
  raw.vertices.assign(4u * raw.vertex_bytes(), std::byte{0x11});
  raw.indices = {0, 1, 2};
  EXPECT_THROW(fo4::previs::build_csg(std::vector<fo4::previs::CsgMeshObject>{raw}), fo4::parse_error);
  fo4::previs::CsgFile file;
  file.rows.push_back(make_csg_row(0, 0x07650408u, 0x0043B000u, 4, 3));
  file.chunks = stream_chunks(4 * 32 + 3 * 2);
  const auto index = fo4::previs::CsgRowIndex::build(file);
  const std::vector<fo4::previs::CsgMeshSpan> span{{1, 0, 4, 3, full}};
  EXPECT_FALSE(fo4::previs::check_csg_cell(index, span).checked);
}
TEST(PrevisCsgCheck, CsgRowsMissingIsDrivenByTheVerdict) {
  fo4::previs::CellPrevisInput clean{};
  clean.has_xcri = true;
  clean.cdx_checked = true;
  clean.has_cdx_row = true;
  clean.oc_nif_checked = true;
  EXPECT_FALSE(fo4::previs::diagnose_cell(clean).broken);
  auto broken = clean;
  broken.csg_checked = true;
  broken.csg_broken = true;
  broken.csg_detail = "CSG has no row at stream offset 4096 for OC id 7";
  const auto status = fo4::previs::diagnose_cell(broken);
  ASSERT_TRUE(status.broken);
  const auto* issue = fo4::test::previs::find_issue(status.issues, fo4::previs::PrevisIssue::csg_rows_missing);
  ASSERT_NE(issue, nullptr);
  EXPECT_EQ(issue->detail, broken.csg_detail);
  EXPECT_EQ(fo4::previs::to_string(fo4::previs::PrevisIssue::csg_rows_missing), "csg_rows_missing");
  EXPECT_EQ(static_cast<int>(fo4::previs::PrevisIssue::csg_rows_missing), 14);
  EXPECT_EQ(static_cast<int>(fo4::previs::PrevisIssue::tome_unreadable), 13);
  auto unanswered = clean;
  unanswered.csg_checked = false;
  unanswered.csg_broken = true;
  const auto silent = fo4::previs::diagnose_cell(unanswered);
  EXPECT_FALSE(silent.broken);
  EXPECT_EQ(fo4::test::previs::find_issue(silent.issues, fo4::previs::PrevisIssue::csg_rows_missing), nullptr);
  EXPECT_FALSE(silent.skip_unsupported);
}
TEST(PrevisCsgCheck, ACsgCheckThatDidNotRunIsASkip) {
  fo4::previs::CellPrevisInput in{};
  in.has_xcri = true;
  in.cdx_checked = true;
  in.has_cdx_row = true;
  in.oc_nif_checked = true;
  in.csg_not_run = true;
  in.csg_detail = "the plugin ships no Geometry.csg";
  const auto status = fo4::previs::diagnose_cell(in);
  EXPECT_FALSE(status.broken);
  EXPECT_TRUE(status.skip_unsupported);
  ASSERT_EQ(status.skips.size(), 1u);
  EXPECT_EQ(status.skips[0], "geometry check did not run: the plugin ships no Geometry.csg");
  in.csg_not_run = false;
  in.csg_checked = true;
  const auto ran = fo4::previs::diagnose_cell(in);
  EXPECT_FALSE(ran.skip_unsupported);
  EXPECT_TRUE(ran.skips.empty());
  fo4::previs::CellPrevisInput plain{};
  plain.csg_not_run = true;
  EXPECT_FALSE(fo4::previs::diagnose_cell(plain).skip_unsupported);
}
TEST(PrevisCsgWriter, ShapeUnderATranslatedNodeIsBakedMovedAndARotatedOneIsRefused) {
  const std::uint64_t full = 0x0043B00007650408ull;
  fo4::nif::Transform moved;
  moved.t[0] = 10.0f;
  moved.t[1] = -4.0f;
  moved.t[2] = 28.0f;
  moved.s = 2.0f;
  const auto plain = fo4::previs::csg_mesh_from_shape(make_shape(full, 2, {3.0f, 5.0f}));
  const auto baked = fo4::previs::csg_mesh_from_shape(make_shape(full, 2, {3.0f, 5.0f}), moved);
  const auto before = fo4::previs::csg_mesh_positions(plain);
  const auto after = fo4::previs::csg_mesh_positions(baked);
  ASSERT_EQ(before.size(), 6u);
  ASSERT_EQ(after.size(), 6u);
  for (std::size_t vertex = 0; vertex < 2; ++vertex) {
    for (std::size_t lane = 0; lane < 3; ++lane) { EXPECT_EQ(after[3 * vertex + lane], 2.0f * before[3 * vertex + lane] + moved.t[lane]); }
  }
  EXPECT_EQ(baked.vertices.size(), plain.vertices.size());
  EXPECT_TRUE(std::equal(baked.vertices.begin() + 8, baked.vertices.begin() + 24, plain.vertices.begin() + 8));
  const fo4::nif::Transform identity;
  EXPECT_EQ(fo4::previs::csg_mesh_from_shape(make_shape(full, 2, {3.0f, 5.0f}), identity).vertices, plain.vertices);
  fo4::nif::Transform turned;
  turned.r[0] = 0.0f;
  turned.r[1] = 1.0f;
  turned.r[3] = -1.0f;
  turned.r[4] = 0.0f;
  try {
    (void)fo4::previs::csg_mesh_from_shape(make_shape(full, 2, {3.0f, 5.0f}), turned);
    FAIL() << "a rotated node must be refused";
  } catch (const fo4::parse_error& error) { EXPECT_NE(error.parse_message().find("rotated node"), std::string::npos); }
}
}  // namespace sec_test_previs_csg_write_p2
