#include "esm_test_helpers.hpp"
#include "fo4/c_api_authoring.h"
#include "fo4/c_api_navmesh.h"
#include "fo4/environment/navmesh.hpp"
#include "fo4/environment/navmesh_rules.hpp"
#include "fo4/plugin/navmesh_structure.hpp"
#include "esm_cell_world_fixture.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>

namespace sec_test_navi_structure {
using fo4::test::esm::ByteWriter;
namespace {
using namespace fo4;
FormKey key(std::uint32_t id) {
  return {PluginKey::from_filename("Navigation.esm"), LocalFormId{id}};
}
ByteWriter navmesh_geometry(std::uint32_t cell) {
  ByteWriter b;
  b.u32(15); b.u32(0x12345678); b.u32(0); b.u32(cell);
  for (int i = 0; i < 7; ++i) b.u32(0);
  for (int i = 0; i < 9; ++i) b.u32(0);
  return b;
}
ByteWriter info_bytes(std::uint32_t navmesh, std::uint32_t flags, std::uint32_t cell) {
  ByteWriter b;
  b.u32(navmesh); b.u32(flags);
  for (int i = 0; i < 4; ++i) b.f32(0);
  b.u32(0); b.u32(0); b.u32(0);
  b.u8(0);
  b.u32(0); b.u32(0); b.u32(cell);
  return b;
}
Plugin navi_plugin() {
  ByteWriter out;
  auto record = fo4::test::begin_record(out, "TES4", 1, 0, 131);
  ByteWriter header; header.f32(1); header.u32(2); header.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", header.bytes);
  fo4::test::end_record(out, record);
  auto group = fo4::test::begin_group(out, "NAVM", 0);
  for (const auto id : {0x800u, 0x802u}) {
    record = fo4::test::begin_record(out, "NAVM", 0, id, 131);
    fo4::test::write_subrecord(out, "NVNM", navmesh_geometry(0x810).bytes);
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
  group = fo4::test::begin_group(out, "NAVI", 0);
  record = fo4::test::begin_record(out, "NAVI", 0, 0x801, 131);
  ByteWriter version; version.u32(15);
  fo4::test::write_subrecord(out, "NVER", version.bytes);
  ByteWriter paths; paths.u32(0); paths.u32(0);
  fo4::test::write_subrecord(out, "NVPP", paths.bytes);
  fo4::test::write_subrecord(out, "NVMI", info_bytes(0x800, 0, 0x810).bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  group = fo4::test::begin_group(out, "CELL", 0);
  record = fo4::test::begin_record(out, "CELL", 0, 0x810, 131);
  ByteWriter interior; interior.u8(1); interior.u8(0);
  fo4::test::write_subrecord(out, "DATA", interior.bytes);
  fo4::test::end_record(out, record);
  record = fo4::test::begin_record(out, "CELL", 0, 0x811, 131);
  ByteWriter exterior; exterior.u8(0); exterior.u8(0);
  fo4::test::write_subrecord(out, "DATA", exterior.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  group = fo4::test::begin_group(out, "REFR", 0);
  record = fo4::test::begin_record(out, "REFR", 0, 0x812, 131);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return read_plugin(out.bytes, "Navigation.esm");
}
std::array<char, 4> group_label_bytes(std::uint32_t value) {
  return {
      static_cast<char>(value & 0xFFu), static_cast<char>((value >> 8) & 0xFFu), static_cast<char>((value >> 16) & 0xFFu),
      static_cast<char>((value >> 24) & 0xFFu), };
}
Plugin navi_plugin_with_exterior() {
  ByteWriter out;
  auto record = fo4::test::begin_record(out, "TES4", 1, 0, 131);
  ByteWriter header; header.f32(1); header.u32(2); header.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", header.bytes);
  fo4::test::end_record(out, record);
  const auto world_label = group_label_bytes(0x820);
  const auto grid_label = group_label_bytes(0);
  const auto world_top = fo4::test::begin_group(out, "WRLD", 0);
  record = fo4::test::begin_record(out, "WRLD", 0, 0x820, 131);
  fo4::test::end_record(out, record);
  const auto world_children = fo4::test::begin_group(out, std::string_view{world_label.data(), 4}, 1);
  const auto block = fo4::test::begin_group(out, std::string_view{grid_label.data(), 4}, 4);
  const auto subblock = fo4::test::begin_group(out, std::string_view{grid_label.data(), 4}, 5);
  record = fo4::test::begin_record(out, "CELL", 0, 0x830, 131);
  ByteWriter exterior; exterior.u8(0); exterior.u8(0);
  fo4::test::write_subrecord(out, "DATA", exterior.bytes);
  ByteWriter grid; grid.i32(7); grid.i32(3);
  fo4::test::write_subrecord(out, "XCLC", grid.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, subblock);
  fo4::test::end_group(out, block);
  fo4::test::end_group(out, world_children);
  fo4::test::end_group(out, world_top);
  return read_plugin(out.bytes, "Navigation.esm");
}
// An override of a master CELL keeps the master as owner, the shape ownership must not gate.
Plugin navi_plugin_with_override_cell() {
  ByteWriter out;
  auto record = fo4::test::begin_record(out, "TES4", 1, 0, 131);
  ByteWriter header; header.f32(1); header.u32(1); header.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", header.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  ByteWriter data; data.u32(0); data.u32(0);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, record);
  const auto cell_label = group_label_bytes(0x810);
  const auto group = fo4::test::begin_group(out, "CELL", 0);
  const auto children = fo4::test::begin_group(out, std::string_view{cell_label.data(), 4}, 2);
  record = fo4::test::begin_record(out, "CELL", 0, 0x810, 131);
  ByteWriter interior; interior.u8(1); interior.u8(0);
  fo4::test::write_subrecord(out, "DATA", interior.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, group);
  return read_plugin(out.bytes, "Navigation.esm");
}
template <class Check> void expect_reparsed(const Plugin& plugin, Check&& check) {
  const auto bytes = write_plugin(plugin);
  const auto loaded = env::Environment::from_plugins({read_plugin(bytes, "Navigation.esm")});
  check(loaded);
}
template <class Check> void expect_infos(const Plugin& plugin, Check&& check) {
  expect_reparsed(plugin, [&](const env::Environment& loaded) {
    const auto infos = env::decode_navmesh_info(loaded, *loaded.winner(key(0x801)));
    check(infos);
  });
}
std::optional<std::vector<std::byte>> subrecord_bytes(Plugin& plugin, const FormKey& record_key, const char* signature) {
  const auto* found = find_record(plugin, record_key);
  if (found == nullptr) return std::nullopt;
  for (const auto& sub : found->subrecords) { if (sub.signature == Signature::from_string(signature)) return sub.data; }
  return std::nullopt;
}
std::uint32_t read_u32(const std::vector<std::byte>& data, std::size_t at) {
  std::uint32_t value = 0;
  std::memcpy(&value, data.data() + at, sizeof value);
  return value;
}
bool temporary_contains(const Group& group, const FormKey& record_key, bool temporary) {
  for (const auto& child : group.children) {
    if (const auto* record = std::get_if<Record>(&child)) {
      if (temporary && record->form_key == record_key) return true;
    } else if (const auto* nested = std::get_if<Group>(&child)) {
      const bool inside = nested->header.group_type == static_cast<std::int32_t>(GroupType::cell_temporary_children);
      if (temporary_contains(*nested, record_key, temporary || inside)) return true;
    }
  }
  return false;
}
TEST(NaviStructure, AddInfoAppendsAndRoundTrips) {
  auto plugin = navi_plugin();
  env::NavmeshInfo info;
  info.navmesh = key(0x802);
  info.location = {1.0f, 2.0f, 3.0f};
  info.preferred = 4.5f;
  info.parent.cell = key(0x810);
  EXPECT_EQ(add_navi_info(plugin, key(0x801), info), ScalarMutationStatus::updated);
  expect_infos(plugin, [](const std::vector<env::NavmeshInfo>& infos) {
    ASSERT_EQ(infos.size(), 2u);
    EXPECT_EQ(infos[0].navmesh, key(0x800));
    EXPECT_EQ(infos[1].navmesh, key(0x802));
    EXPECT_EQ(infos[1].location, (std::array<float, 3>{1.0f, 2.0f, 3.0f}));
    EXPECT_EQ(infos[1].preferred, 4.5f);
    EXPECT_EQ(infos[1].parent.cell, key(0x810));
  });
}
TEST(NaviStructure, RefusedEditsLeaveBytesUnchanged) {
  auto plugin = navi_plugin();
  const auto before = write_plugin(plugin);
  env::NavmeshInfo duplicate;
  duplicate.navmesh = key(0x800);
  duplicate.parent.cell = key(0x810);
  EXPECT_THROW(add_navi_info(plugin, key(0x801), duplicate), schema::ScalarError);
  env::NavmeshInfo anchored;
  anchored.navmesh = key(0x802);
  anchored.flags = 0x40;
  anchored.parent.cell = key(0x810);
  EXPECT_THROW(add_navi_info(plugin, key(0x801), anchored), schema::ScalarError);
  env::NavmeshInfo not_navm;
  not_navm.navmesh = key(0x812);
  not_navm.parent.cell = key(0x810);
  EXPECT_THROW(add_navi_info(plugin, key(0x801), not_navm), schema::ScalarError);
  env::NavmeshInfo islanded;
  islanded.navmesh = key(0x802);
  islanded.has_island = true;
  islanded.parent.cell = key(0x810);
  EXPECT_THROW(add_navi_info(plugin, key(0x801), islanded), schema::ScalarError);
  EXPECT_THROW(add_navi_info(plugin, key(0x802), anchored), schema::ScalarError);
  EXPECT_THROW(add_navi_link(plugin, key(0x801), 0, NaviLinkKind::edge, key(0x812)), schema::ScalarError);
  EXPECT_THROW(add_navi_link(plugin, key(0x801), 0, NaviLinkKind::door, key(0x802)), schema::ScalarError);
  env::NaviDoorLink wrong_door;
  wrong_door.door = key(0x802);
  EXPECT_THROW(add_navi_door(plugin, key(0x801), 0, wrong_door), schema::ScalarError);
  EXPECT_THROW(add_navi_deleted(plugin, key(0x801), key(0x812)), schema::ScalarError);
  EXPECT_EQ(write_plugin(plugin), before);
}
TEST(NaviStructure, LinksAddAndRemoveByKind) {
  auto plugin = navi_plugin();
  EXPECT_EQ(add_navi_link(plugin, key(0x801), 0, NaviLinkKind::edge, key(0x802)), ScalarMutationStatus::updated);
  EXPECT_EQ(add_navi_link(plugin, key(0x801), 0, NaviLinkKind::preferred_edge, key(0x802)), ScalarMutationStatus::updated);
  env::NaviDoorLink door;
  door.crc = 0xABCDEF01u;
  door.door = key(0x812);
  EXPECT_EQ(add_navi_door(plugin, key(0x801), 0, door), ScalarMutationStatus::updated);
  expect_infos(plugin, [](const std::vector<env::NavmeshInfo>& infos) {
    ASSERT_EQ(infos.size(), 1u);
    ASSERT_EQ(infos[0].edges.size(), 1u);
    EXPECT_EQ(infos[0].edges[0], key(0x802));
    ASSERT_EQ(infos[0].preferred_edges.size(), 1u);
    ASSERT_EQ(infos[0].doors.size(), 1u);
    EXPECT_EQ(infos[0].doors[0].crc, 0xABCDEF01u);
    EXPECT_EQ(infos[0].doors[0].door, key(0x812));
  });
  EXPECT_EQ(remove_navi_link(plugin, key(0x801), 0, NaviLinkKind::edge, 0), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navi_link(plugin, key(0x801), 0, NaviLinkKind::edge, 0), ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(add_navi_link(plugin, key(0x801), 3, NaviLinkKind::edge, key(0x802)), ScalarMutationStatus::subrecord_missing);
  expect_infos(plugin, [](const std::vector<env::NavmeshInfo>& infos) {
    ASSERT_EQ(infos.size(), 1u);
    EXPECT_TRUE(infos[0].edges.empty());
    EXPECT_EQ(infos[0].preferred_edges.size(), 1u);
    EXPECT_EQ(infos[0].doors.size(), 1u);
  });
}
TEST(NaviStructure, RemoveInfoDropsEntriesAndReportsMissing) {
  auto plugin = navi_plugin();
  env::NavmeshInfo info;
  info.navmesh = key(0x802);
  info.parent.cell = key(0x810);
  EXPECT_EQ(add_navi_info(plugin, key(0x801), info), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navi_info(plugin, key(0x801), 1), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navi_info(plugin, key(0x801), 1), ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(remove_navi_info(plugin, key(0x801), 0), ScalarMutationStatus::updated);
  expect_infos(plugin, [](const std::vector<env::NavmeshInfo>& infos) { EXPECT_TRUE(infos.empty()); });
}
TEST(NaviStructure, DeletedListCreatesAndDrainsNvsi) {
  auto plugin = navi_plugin();
  EXPECT_FALSE(subrecord_bytes(plugin, key(0x801), "NVSI").has_value());
  EXPECT_EQ(add_navi_deleted(plugin, key(0x801), key(0x800)), ScalarMutationStatus::updated);
  EXPECT_EQ(add_navi_deleted(plugin, key(0x801), key(0x802)), ScalarMutationStatus::updated);
  const auto list = subrecord_bytes(plugin, key(0x801), "NVSI");
  ASSERT_TRUE(list.has_value());
  ASSERT_EQ(list->size(), 8u);
  EXPECT_EQ(read_u32(*list, 4), 0x802u);
  EXPECT_EQ(remove_navi_deleted(plugin, key(0x801), 0), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navi_deleted(plugin, key(0x801), 1), ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(remove_navi_deleted(plugin, key(0x801), 0), ScalarMutationStatus::updated);
  EXPECT_FALSE(subrecord_bytes(plugin, key(0x801), "NVSI").has_value());
  EXPECT_EQ(remove_navi_deleted(plugin, key(0x801), 0), ScalarMutationStatus::subrecord_missing);
}
TEST(NaviStructure, APathCountLargerThanThePayloadIsRefused) {
  auto plugin = navi_plugin();
  auto* record = const_cast<Record*>(find_record(plugin, key(0x801)));
  ASSERT_NE(record, nullptr);
  for (auto& sub : record->subrecords) {
    if (sub.signature == Signature::from_string("NVPP")) sub.data.assign(8, std::byte{0xFF});
  }
  EXPECT_THROW(remove_navi_path(plugin, key(0x801), 0), schema::ScalarError);
}
TEST(NaviStructure, CreateNavmeshPlacesInteriorTemporaryChildren) {
  auto plugin = navi_plugin();
  const auto created = create_navmesh(plugin, key(0x810));
  bool placed = false;
  for (const auto& group : plugin.groups) placed = placed || temporary_contains(group, created, false);
  EXPECT_TRUE(placed);
  expect_reparsed(plugin, [&](const env::Environment& loaded) {
    const auto geometry = env::decode_navmesh(loaded, *loaded.winner(created));
    ASSERT_TRUE(geometry.has_value());
    EXPECT_EQ(geometry->version, 15u);
    EXPECT_EQ(geometry->parent.cell, key(0x810));
    EXPECT_TRUE(geometry->vertices.empty());
  });
}
TEST(NaviStructure, CreateNavmeshPlacesExteriorTemporaryChildren) {
  auto plugin = navi_plugin_with_exterior();
  const auto created = create_navmesh(plugin, key(0x830));
  bool placed = false;
  for (const auto& group : plugin.groups) placed = placed || temporary_contains(group, created, false);
  EXPECT_TRUE(placed);
  expect_reparsed(plugin, [&](const env::Environment& loaded) {
    const auto geometry = env::decode_navmesh(loaded, *loaded.winner(created));
    ASSERT_TRUE(geometry.has_value());
    EXPECT_EQ(geometry->version, 15u);
    EXPECT_EQ(geometry->parent.world, key(0x820));
    EXPECT_EQ(geometry->parent.grid_x, 7);
    EXPECT_EQ(geometry->parent.grid_y, 3);
  });
}
// Detects: the owner gate refused an override of a master CELL, so a navmesh must be creatable there.
TEST(NaviStructure, CreateNavmeshAcceptsAnOverriddenMasterCell) {
  auto plugin = navi_plugin_with_override_cell();
  const FormKey master_cell{PluginKey::from_filename("Fallout4.esm"), LocalFormId{0x810}};
  const auto created = create_navmesh(plugin, master_cell);
  bool placed = false;
  for (const auto& group : plugin.groups) placed = placed || temporary_contains(group, created, false);
  EXPECT_TRUE(placed);
  expect_reparsed(plugin, [&](const env::Environment& loaded) {
    const auto geometry = env::decode_navmesh(loaded, *loaded.winner(created));
    ASSERT_TRUE(geometry.has_value());
    EXPECT_EQ(geometry->version, 15u);
    EXPECT_EQ(geometry->parent.cell, master_cell);
  });
}
TEST(NaviStructure, CreateNavmeshRefusesExteriorAndNonCellParents) {
  auto plugin = navi_plugin();
  const auto before = write_plugin(plugin);
  EXPECT_THROW(create_navmesh(plugin, key(0x811)), schema::ScalarError);
  EXPECT_THROW(create_navmesh(plugin, key(0x812)), schema::ScalarError);
  EXPECT_THROW(create_navmesh(plugin, key(0x800)), schema::ScalarError);
  EXPECT_EQ(write_plugin(plugin), before);
}
TEST(NaviStructure, CreateNavmeshRefusesFormVersionBelow128) {
  auto plugin = navi_plugin();
  plugin.header.form_version = 127;
  const auto before = write_plugin(plugin);
  EXPECT_THROW(create_navmesh(plugin, key(0x810)), schema::ScalarError);
  EXPECT_EQ(write_plugin(plugin), before);
}
TEST(NaviStructure, CAbiExportsValidateAndRoundTrip) {
  const auto source = write_plugin(navi_plugin());
  const auto root = std::filesystem::temp_directory_path() /
      ("navi_structure_c_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(root);
  const auto path = root / "Navigation.esm";
  {
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(source.data()), static_cast<std::streamsize>(source.size()));
  }
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK);
  const radicle_form_key navi{"Navigation.esm", 0x801};
  const radicle_form_key navm_802{"Navigation.esm", 0x802};
  const radicle_form_key cell{"Navigation.esm", 0x810};
  const radicle_form_key refr{"Navigation.esm", 0x812};
  radicle_navmesh_info info{};
  info.navmesh = navm_802;
  info.location = {1.0f, 2.0f, 3.0f};
  info.preferred = 4.5f;
  info.parent.cell = cell;
  EXPECT_EQ(radicle_plugin_add_navi_info(plugin, navi, &info), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_add_navi_info(plugin, navi, &info), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_navmesh_info anchored = info;
  anchored.flags = 0x40;
  EXPECT_EQ(radicle_plugin_add_navi_info(plugin, navi, &anchored), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_navmesh_info no_cell = info;
  no_cell.parent.cell = {nullptr, 0};
  EXPECT_EQ(radicle_plugin_add_navi_info(plugin, navi, &no_cell), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_navmesh_info null_edges = info;
  null_edges.edge_count = 1;
  null_edges.edges = nullptr;
  EXPECT_EQ(radicle_plugin_add_navi_info(plugin, navi, &null_edges), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_navmesh_info null_preferred = info;
  null_preferred.preferred_edge_count = 1;
  null_preferred.preferred_edges = nullptr;
  EXPECT_EQ(radicle_plugin_add_navi_info(plugin, navi, &null_preferred), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_navmesh_info null_doors = info;
  null_doors.door_count = 1;
  null_doors.doors = nullptr;
  EXPECT_EQ(radicle_plugin_add_navi_info(plugin, navi, &null_doors), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_navi_info(nullptr, navi, &info), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_navi_info(plugin, navi, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_navi_info(plugin, {"Navigation.esm", 0x899}, &info), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_add_navi_link(plugin, navi, 0, RADICLE_NAVI_EDGE, navm_802), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_add_navi_link(plugin, navi, 0, RADICLE_NAVI_DOOR, navm_802), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_navi_link(plugin, navi, 5, RADICLE_NAVI_EDGE, navm_802), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_remove_navi_link(plugin, navi, 0, RADICLE_NAVI_EDGE, 0), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_remove_navi_link(plugin, navi, 0, RADICLE_NAVI_EDGE, 0), RADICLE_STATUS_NOT_FOUND);
  const radicle_navi_door_link door{0x1234, refr};
  const radicle_navi_door_link bad_door{0x1234, navm_802};
  EXPECT_EQ(radicle_plugin_add_navi_door(plugin, navi, 1, &door), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_add_navi_door(plugin, navi, 1, &bad_door), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_navi_deleted(plugin, navi, navm_802), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_add_navi_deleted(plugin, navi, refr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_remove_navi_deleted(plugin, navi, 0), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_remove_navi_deleted(plugin, navi, 0), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_remove_navi_info(plugin, navi, 1), RADICLE_STATUS_OK);
  const radicle_form_key path_links[2] = {navm_802, {"Navigation.esm", 0x800}};
  EXPECT_EQ(radicle_plugin_add_navi_path(plugin, navi, path_links, 2), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_add_navi_path(plugin, navi, nullptr, 1), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_navi_path(plugin, navi, path_links, 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_navi_path(plugin, navi, &path_links[0], 1), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_remove_navi_path(plugin, navi, 2), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_remove_navi_path(plugin, navi, 1), RADICLE_STATUS_OK);
  radicle_form_key made{nullptr, 0};
  EXPECT_EQ(radicle_plugin_create_navmesh(plugin, cell, &made), RADICLE_STATUS_OK);
  ASSERT_NE(made.plugin, nullptr);
  const auto created = FormKey{PluginKey::from_filename("Navigation.esm"), LocalFormId{made.local_id}};
  radicle_form_key refused{nullptr, 0};
  EXPECT_EQ(radicle_plugin_create_navmesh(plugin, {"Navigation.esm", 0x811}, &refused), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_create_navmesh(plugin, refr, &refused), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_create_navmesh(plugin, cell, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_create_navmesh(nullptr, cell, &refused), RADICLE_STATUS_INVALID_ARGUMENT);
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_plugin_write_bytes(plugin, &bytes, &size), RADICLE_STATUS_OK);
  const auto parsed = read_plugin(std::as_bytes(std::span{bytes, size}), "Navigation.esm");
  EXPECT_NE(find_record(parsed, created), nullptr);
  radicle_free_bytes(bytes);
  radicle_plugin_destroy(plugin);
  std::filesystem::remove_all(root);
}
TEST(NaviStructure, FixtureAnchorInfoRemovalIsRefused) {
  auto plugin = fo4::test::navmesh_writer_fixture();
  EXPECT_THROW(remove_navi_info(plugin, fo4::test::navmesh_key(0x801), 0), schema::ScalarError);
  EXPECT_EQ(remove_navi_deleted(plugin, fo4::test::navmesh_key(0x801), 0), ScalarMutationStatus::subrecord_missing);
}
}
}  // namespace sec_test_navi_structure

namespace sec_test_navmesh_audit {
namespace {
using fo4::env::NavmeshAuditFinding;
using fo4::env::NavmeshAuditKind;
using fo4::env::NavmeshAuditMesh;
using fo4::env::NavmeshAuditResult;
constexpr std::int16_t k_none = -1;
fo4::FormKey key(std::uint32_t id) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Audit.esm"), fo4::LocalFormId{id}};
}
fo4::NavmeshTriangle tri(std::array<std::uint16_t, 3> vertices, std::array<std::int16_t, 3> edges, std::uint32_t flags = 0) {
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
  return static_cast<std::size_t>(std::count_if(result.findings.begin(), result.findings.end(), [&](const NavmeshAuditFinding& f) { return f.kind == kind; }));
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
  const std::array meshes{mesh(0x801, k_quad, {tri({0, 1, 2}, {k_none, k_none, k_none})}), mesh(0x802, k_quad, {tri({0, 1, 2}, {k_none, k_none, k_none})})};
  const auto result = fo4::env::audit_navmesh_set(meshes);
  ASSERT_EQ(result.findings.size(), 1u);
  EXPECT_EQ(result.findings[0].navmesh, key(0x802));
}
// Detects: an edge link between two navmeshes must join them, and the same set without the link must show the island.
TEST(NavmeshAudit, EdgeLinkConnectsMeshesAndMissingLinkLeavesAnIsland) {
  const auto a_to_b = tri({0, 1, 2}, {0, k_none, k_none}, 0x1u);
  const auto b_to_a = tri({0, 1, 2}, {0, k_none, k_none}, 0x1u);
  const std::array linked{mesh(0x801, k_quad, {a_to_b}, {edge_link(0x802, 0, 0)}), mesh(0x802, k_quad, {b_to_a}, {edge_link(0x801, 0, 0)})};
  const auto joined = fo4::env::audit_navmesh_set(linked);
  EXPECT_EQ(joined.components, 1u);
  EXPECT_TRUE(joined.findings.empty());
  const std::array apart{mesh(0x801, k_quad, {tri({0, 1, 2}, {k_none, k_none, k_none})}), mesh(0x802, k_quad, {tri({0, 1, 2}, {k_none, k_none, k_none})})};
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
  const std::array meshes{exterior( mesh(0x801, k_seam_left, {tri({0, 1, 2}, {k_none, k_none, k_none}), tri({0, 0, 1}, {k_none, k_none, k_none}),
                                tri({0, 1, 9}, {k_none, k_none, k_none}), tri({0, 1, 2}, {0, k_none, k_none})}), 0, 0)};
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
}  // namespace sec_test_navmesh_audit
