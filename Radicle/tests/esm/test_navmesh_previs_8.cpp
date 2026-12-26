#include "esm_test_helpers.hpp"
#include "fo4/c_api_navmesh.h"
#include "fo4/core/error.hpp"
#include "fo4/environment/navmesh.hpp"
#include "fo4/environment/navmesh_rules.hpp"
#include "fo4/previs/csg.hpp"
#include "navmesh_read_fixture.hpp"
#include "previs_oracles.hpp"
#include "temp_dir.hpp"
#include "test_previs_units_fixture.hpp"
#include <filesystem>
#include <fstream>

namespace sec_test_navmesh {
using fo4::test::esm::ByteWriter;
namespace {
ByteWriter geometry(bool exterior, std::uint32_t version = 15) {
  ByteWriter b;
  b.u32(version); b.u32(0x12345678); b.u32(exterior ? 0x810 : 0);
  if (exterior) { b.u16(0xFFFE); b.u16(7); } else b.u32(0x811);
  b.u32(1); b.f32(1.5f); b.f32(-2); b.f32(3);
  b.u32(1); b.u16(0); b.u16(1); b.u16(2); b.u16(0xFFFF); b.u16(0); b.u16(7);
  b.f32(4.5f); b.u8(0xAA); b.u16(0x8012); b.u16(0xABCD);
  b.u32(1); b.u32(0xDEADBEEF); b.u32(0x812); b.u16(0xFFFD); b.u8(2);
  b.u32(1); b.u16(0xFFFB); b.u32(0xABCDEF); b.u32(0x813);
  for (int i = 0; i < 4; ++i) b.u32(0);
  for (int i = 0; i < 8; ++i) b.f32(0);
  return b;
}
ByteWriter extra_edge_geometry(std::uint32_t flags, std::array<std::uint16_t, 3> edges, std::uint32_t extra_count) {
  ByteWriter b;
  b.u32(15); b.u32(0x12345678); b.u32(0); b.u32(0x811);
  b.u32(1); b.f32(1.5f); b.f32(-2); b.f32(3);
  b.u32(1); b.u16(0); b.u16(1); b.u16(2);
  for (const auto edge : edges) b.u16(edge);
  b.f32(4.5f); b.u8(0xAA); b.u32(flags);
  b.u32(extra_count);
  for (std::uint32_t i = 0; i < extra_count; ++i) { b.u32(0xDEADBEEF); b.u32(0x812); b.u16(0xFFFD); b.u8(2); }
  b.u32(0);
  for (int i = 0; i < 4; ++i) b.u32(0);
  for (int i = 0; i < 8; ++i) b.f32(0);
  return b;
}
ByteWriter navi_paths() {
  ByteWriter b;
  b.u32(2); b.u32(2); b.u32(0x800); b.u32(0x810); b.u32(1); b.u32(0x810);
  b.u32(1); b.u32(0x800); b.u32(7);
  return b;
}
TEST_F(NavmeshRead, StoredGeometryLinksFlagsAndParentUnionMatchAbi) {
  for (const auto exterior : {false, true}) {
    write(geometry(exterior), info(exterior));
    const auto env = load(); const auto mesh = fo4::env::decode_navmesh(env, record(env, 0x800));
    ASSERT_TRUE(mesh); EXPECT_EQ(mesh->version, 15u);
    EXPECT_EQ(mesh->parent.crc, 0x12345678u);
    if (exterior) { EXPECT_EQ(mesh->parent.grid_y, -2); EXPECT_EQ(mesh->parent.grid_x, 7); }
    else { EXPECT_EQ(mesh->parent.cell.local().value(), 0x811u); }
    ASSERT_EQ(mesh->vertices.size(), 1); EXPECT_EQ(mesh->vertices[0][0], 1.5f);
    ASSERT_EQ(mesh->triangles.size(), 1); const auto& t = mesh->triangles[0];
    EXPECT_EQ(t.edges[0], -1); EXPECT_EQ(t.vertices[2], 2); EXPECT_EQ(t.clearance, 4.5f);
    EXPECT_EQ(t.flags, 0xABCD8012u); EXPECT_EQ(t.traversal, 0xAA);
    ASSERT_EQ(mesh->edges.size(), 1); EXPECT_EQ(mesh->edges[0].triangle, -3);
    EXPECT_EQ(mesh->edges[0].navmesh.local().value(), 0x812u);
    ASSERT_EQ(mesh->doors.size(), 1); EXPECT_EQ(mesh->doors[0].door.local().value(), 0x813u);
    EXPECT_EQ(mesh->opaque_tail.size(), 48u);
    const auto navi = fo4::env::decode_navmesh_info(env, record(env, 0x801)); ASSERT_EQ(navi.size(), 1);
    EXPECT_EQ(navi[0].preferred_edges[0].local().value(), 0x814u); EXPECT_EQ(navi[0].has_island, exterior);
    EXPECT_EQ(navi[0].island.size(), exterior ? 50u : 0u);
    const auto name = path.string(); const char* paths[] = {name.c_str()}; radicle_env* abi = nullptr;
    ASSERT_EQ(radicle_env_load(paths, 1, &abi), RADICLE_STATUS_OK);
    const radicle_record** records = nullptr; std::size_t count = 0;
    ASSERT_EQ(radicle_env_plugin_records(abi, 0, &records, &count), RADICLE_STATUS_OK);
    for (std::size_t i = 0; i < count; ++i) {
      if (env.plugin_records(0)[i]->record->header.signature == fo4::Signature::from_string("NAVM")) {
        const radicle_navmesh* value = nullptr;
        EXPECT_EQ(radicle_navmesh_decode(abi, records[i], &value), RADICLE_STATUS_OK);
        if (value) { EXPECT_EQ(value->triangles[0].flags, 0xABCD8012u); radicle_navmesh_free(value); }
      } else if (env.plugin_records(0)[i]->record->header.signature == fo4::Signature::from_string("NAVI")) {
        const radicle_navi* value = nullptr;
        EXPECT_EQ(radicle_navi_decode(abi, records[i], &value), RADICLE_STATUS_OK);
        if (value) { EXPECT_EQ(value->info_count, 1u); EXPECT_EQ(value->infos[0].island_size, exterior ? 50u : 0u); radicle_navi_free(value); }
      }
    }
    radicle_free_record_array(records); radicle_env_destroy(abi);
    const auto bytes = fo4::write_plugin(env.plugin(0));
    EXPECT_EQ(bytes, fo4::test::original_bytes(env.plugin(0)));
  }
}
TEST_F(NavmeshRead, RejectsUnsupportedTruncatedDuplicateAndOverflowPayloads) {
  auto bad = geometry(false); bad.bytes.pop_back();
  auto overflow = geometry(false); overflow.patch_u32(16, 0xFFFFFFFFu);
  for (const auto& b : {bad, overflow, geometry(false, 16)}) {
    write(b, info(false)); const auto env = load();
    EXPECT_THROW(fo4::env::decode_navmesh(env, record(env, 0x800)), fo4::env::WorldDecodeError);
  }
  write(geometry(false), info(false), true); const auto env = load();
  EXPECT_THROW(fo4::env::decode_navmesh(env, record(env, 0x800)), fo4::env::WorldDecodeError);
  bad = info(true); bad.bytes.pop_back(); write(geometry(false), bad); const auto bad_env = load();
  EXPECT_THROW(fo4::env::decode_navmesh_info(bad_env, record(bad_env, 0x801)), fo4::env::WorldDecodeError);
}
TEST_F(NavmeshRead, PrecutMapListsEachReferenceWithItsTriangles) {
  ByteWriter map;
  map.u32(0x815); map.u16(2); map.u16(0); map.u16(0xFFFE);
  map.u32(0x816); map.u16(0);
  write(geometry(false), info(false), false, 131, nullptr, 15, &map);
  const auto env = load(); const auto mesh = fo4::env::decode_navmesh(env, record(env, 0x800));
  ASSERT_TRUE(mesh); ASSERT_EQ(mesh->precut.size(), 2u);
  EXPECT_EQ(mesh->precut[0].reference.local().value(), 0x815u);
  EXPECT_EQ(mesh->precut[0].triangles, (std::vector<std::uint16_t>{0, 0xFFFE}));
  EXPECT_EQ(mesh->precut[1].reference.local().value(), 0x816u);
  EXPECT_TRUE(mesh->precut[1].triangles.empty());
  const auto name = path.string(); const char* paths[] = {name.c_str()}; radicle_env* abi = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &abi), RADICLE_STATUS_OK);
  const radicle_record** records = nullptr; std::size_t count = 0;
  ASSERT_EQ(radicle_env_plugin_records(abi, 0, &records, &count), RADICLE_STATUS_OK);
  std::size_t decoded = 0;
  for (std::size_t i = 0; i < count; ++i) {
    if (env.plugin_records(0)[i]->record->header.signature != fo4::Signature::from_string("NAVM")) continue;
    const radicle_navmesh* value = nullptr;
    ASSERT_EQ(radicle_navmesh_decode(abi, records[i], &value), RADICLE_STATUS_OK);
    ASSERT_EQ(value->precut_count, 2u);
    ASSERT_EQ(value->precut[0].triangle_count, 2u);
    EXPECT_EQ(value->precut[0].triangles[1], 0xFFFE);
    EXPECT_EQ(value->precut[1].triangle_count, 0u);
    radicle_navmesh_free(value); ++decoded;
  }
  EXPECT_EQ(decoded, 1u);
  radicle_free_record_array(records); radicle_env_destroy(abi);
}
TEST_F(NavmeshRead, TruncatedPrecutMapIsRefused) {
  for (const std::size_t keep : {std::size_t{3}, std::size_t{7}}) {
    ByteWriter map; map.u32(0x815); map.u16(2); map.u16(1); map.u16(2);
    map.bytes.resize(keep);
    write(geometry(false), info(false), false, 131, nullptr, 15, &map);
    const auto env = load();
    EXPECT_THROW(fo4::env::decode_navmesh(env, record(env, 0x800)), fo4::env::WorldDecodeError);
  }
}
TEST_F(NavmeshRead, MissingGeometryStaysAbsent) {
  write(ByteWriter{}, info(false)); const auto env = load();
  EXPECT_FALSE(fo4::env::decode_navmesh(env, record(env, 0x800)));
}
TEST_F(NavmeshRead, InfoPrefixWritesReparseAndMalformedLayoutsStayAbsent) {
  write(geometry(false), info(true)); const auto env = load(); auto plugin = env.plugin(0);
  const auto key = record(env, 0x801).record->form_key;
  for (const auto* name : {"NAVI\\LocationX", "NAVI\\LocationY", "NAVI\\LocationZ", "NAVI\\Preferred"}) {
    EXPECT_EQ(fo4::set_record_scalar(plugin, key, *fo4::schema::scalar_field_descriptor(name), 0, "1.25"), fo4::ScalarMutationStatus::updated);
  }
  const auto field = fo4::schema::formlink_field_descriptor("NAVI\\Navmeshes"); ASSERT_TRUE(field);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *field, 0, record(env, 0x800).record->form_key), fo4::FormLinkFieldMutationStatus::unchanged);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, key, *field, 0, key), fo4::schema::FormLinkFieldError);
  fo4::write_plugin_file(plugin, path); const auto reread = load();
  const auto values = fo4::env::decode_navmesh_info(reread, record(reread, 0x801)); ASSERT_EQ(values.size(), 1);
  EXPECT_EQ(values[0].location, (std::array<float,3>{1.25f,1.25f,1.25f})); EXPECT_EQ(values[0].preferred, 1.25f);
  EXPECT_EQ(values[0].island.size(), 50);
  auto malformed = info(true); malformed.bytes.pop_back(); write(geometry(false), malformed);
  const auto bad_env = load(); auto bad = bad_env.plugin(0); const auto before = fo4::write_plugin(bad);
  EXPECT_EQ(fo4::set_record_scalar(bad, key, *fo4::schema::scalar_field_descriptor("NAVI\\Preferred"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::write_plugin(bad), before);
}
TEST_F(NavmeshRead, CAbiDecodeRejectsRecordsFromAnotherEnvironmentWithoutWriting) {
  write(geometry(false), info(false));
  const auto name = path.string(); const char* paths[] = {name.c_str()};
  radicle_env* env_a = nullptr; radicle_env* env_b = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env_a), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_env_load(paths, 1, &env_b), RADICLE_STATUS_OK);
  const radicle_record* navm = nullptr; const radicle_record* navi = nullptr;
  ASSERT_EQ(radicle_env_winner(env_a, radicle_form_key{"Navigation.esm", 0x800}, &navm), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_env_winner(env_a, radicle_form_key{"Navigation.esm", 0x801}, &navi), RADICLE_STATUS_OK);
  radicle_navmesh navmesh_sentinel{};
  const radicle_navmesh* navmesh_out = &navmesh_sentinel;
  EXPECT_EQ(radicle_navmesh_decode(env_b, navm, &navmesh_out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("does not belong"), std::string::npos);
  EXPECT_EQ(navmesh_out, &navmesh_sentinel);
  radicle_navi navi_sentinel{};
  const radicle_navi* navi_out = &navi_sentinel;
  EXPECT_EQ(radicle_navi_decode(env_b, navi, &navi_out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("does not belong"), std::string::npos);
  EXPECT_EQ(navi_out, &navi_sentinel);
  radicle_env_destroy(env_b); radicle_env_destroy(env_a);
}
TEST_F(NavmeshRead, ExtraEdgeFlagIndexesExtraEdgeArray) {
  write(extra_edge_geometry(0x5, {0, 0xFFFF, 1}, 2), info(false));
  const auto env = load(); const auto mesh = fo4::env::decode_navmesh(env, record(env, 0x800));
  ASSERT_TRUE(mesh); ASSERT_EQ(mesh->edges.size(), 2u); ASSERT_EQ(mesh->triangles.size(), 1u);
  const auto& t = mesh->triangles[0];
  EXPECT_TRUE(t.edge_is_extra(0)); EXPECT_FALSE(t.edge_is_extra(1)); EXPECT_TRUE(t.edge_is_extra(2));
  EXPECT_EQ(t.edges[1], -1);
}
TEST_F(NavmeshRead, FlaggedEdgeIndexPastExtraEdgeCountFailsClosed) {
  for (const auto& edges : {std::array<std::uint16_t, 3>{1, 0, 0}, std::array<std::uint16_t, 3>{0xFFFF, 0, 0}}) {
    write(extra_edge_geometry(0x1, edges, 1), info(false)); const auto env = load();
    EXPECT_THROW(fo4::env::decode_navmesh(env, record(env, 0x800)), fo4::env::WorldDecodeError);
  }
}
TEST(NavmeshAbi, TriangleEdgeAccessorReadsFlagBitsAndRefusesOutOfRange) {
  radicle_navmesh_triangle triangle{};
  triangle.flags = 0x5;
  int32_t is_extra = -1;
  EXPECT_EQ(radicle_navmesh_triangle_edge_is_extra(&triangle, 0, &is_extra), RADICLE_STATUS_OK); EXPECT_EQ(is_extra, 1);
  EXPECT_EQ(radicle_navmesh_triangle_edge_is_extra(&triangle, 1, &is_extra), RADICLE_STATUS_OK); EXPECT_EQ(is_extra, 0);
  EXPECT_EQ(radicle_navmesh_triangle_edge_is_extra(&triangle, 3, &is_extra), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_navmesh_triangle_edge_is_extra(nullptr, 0, &is_extra), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST_F(NavmeshRead, PathPayloadDecodesListsAndAnchorsAndFailsClosed) {
  write(geometry(false), info(false)); const auto absent = load();
  EXPECT_TRUE(fo4::env::decode_navmesh_paths(absent, record(absent, 0x801)).paths.empty());
  const auto good = navi_paths();
  auto truncated = good; truncated.bytes.pop_back();
  auto trailing = good; trailing.bytes.push_back(std::byte{0});
  write(geometry(false), info(false), false, 131, &good); const auto env = load();
  const auto decoded = fo4::env::decode_navmesh_paths(env, record(env, 0x801));
  ASSERT_EQ(decoded.paths.size(), 2u);
  ASSERT_EQ(decoded.paths[0].size(), 2u); EXPECT_EQ(decoded.paths[0][0].local().value(), 0x800u); EXPECT_EQ(decoded.paths[0][1].local().value(), 0x810u);
  ASSERT_EQ(decoded.paths[1].size(), 1u); EXPECT_EQ(decoded.paths[1][0].local().value(), 0x810u);
  ASSERT_EQ(decoded.anchors.size(), 1u);
  EXPECT_EQ(decoded.anchors[0].first.local().value(), 0x800u); EXPECT_EQ(decoded.anchors[0].second, 7u);
  const auto name = path.string(); const char* files[] = {name.c_str()}; radicle_env* abi = nullptr;
  ASSERT_EQ(radicle_env_load(files, 1, &abi), RADICLE_STATUS_OK);
  const radicle_record* navi = nullptr;
  ASSERT_EQ(radicle_env_winner(abi, radicle_form_key{"Navigation.esm", 0x801}, &navi), RADICLE_STATUS_OK);
  const radicle_navi_path_list* list = nullptr;
  ASSERT_EQ(radicle_navi_path_list_decode(abi, navi, &list), RADICLE_STATUS_OK);
  ASSERT_EQ(list->path_count, 2u); EXPECT_EQ(list->paths[0].navmesh_count, 2u); EXPECT_EQ(list->paths[0].navmeshes[1].local_id, 0x810u);
  ASSERT_EQ(list->anchor_count, 1u); EXPECT_EQ(list->anchors[0].value, 7u);
  radicle_navi_path_list_free(list); radicle_env_destroy(abi);
  for (const auto* bad : {&truncated, &trailing}) {
    write(geometry(false), info(false), false, 131, bad); const auto bad_env = load();
    EXPECT_THROW(fo4::env::decode_navmesh_paths(bad_env, record(bad_env, 0x801)), fo4::env::WorldDecodeError);
  }
}
TEST_F(NavmeshRead, PathListAbiRefusesForeignEnvironmentNullArgumentsAndNonNaviRecords) {
  const auto good = navi_paths();
  write(geometry(false), info(false), false, 131, &good);
  const auto name = path.string(); const char* paths[] = {name.c_str()};
  radicle_env* env_a = nullptr; radicle_env* env_b = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env_a), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_env_load(paths, 1, &env_b), RADICLE_STATUS_OK);
  const radicle_record* navm = nullptr; const radicle_record* navi = nullptr;
  ASSERT_EQ(radicle_env_winner(env_a, radicle_form_key{"Navigation.esm", 0x800}, &navm), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_env_winner(env_a, radicle_form_key{"Navigation.esm", 0x801}, &navi), RADICLE_STATUS_OK);
  const radicle_navi_path_list* list = nullptr;
  EXPECT_EQ(radicle_navi_path_list_decode(env_b, navi, &list), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("does not belong"), std::string::npos);
  EXPECT_EQ(list, nullptr);
  EXPECT_EQ(radicle_navi_path_list_decode(nullptr, navi, &list), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_navi_path_list_decode(env_a, nullptr, &list), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_navi_path_list_decode(env_a, navi, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_navi_path_list_decode(env_a, navm, &list), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(list, nullptr);
  radicle_navi_path_list_free(nullptr);
  radicle_env_destroy(env_b); radicle_env_destroy(env_a);
}
TEST_F(NavmeshRead, PathPayloadRequiresNaviVersionFifteen) {
  const auto good = navi_paths();
  write(geometry(false), info(false), false, 131, &good, 14);
  const auto env = load();
  try {
    fo4::env::decode_navmesh_paths(env, record(env, 0x801));
    ADD_FAILURE() << "path payload decoded at NVER 14";
  } catch (const fo4::env::WorldDecodeError& error) { EXPECT_NE(std::string(error.what()).find("version 15 is required"), std::string::npos); }
  EXPECT_THROW(fo4::env::decode_navmesh_info(env, record(env, 0x801)), fo4::env::WorldDecodeError);
}
TEST_F(NavmeshRead, LegacyFormVersionIsRejectedWithoutChangingBytes) {
  for (const auto version : {127u, 128u}) {
    write(geometry(false), info(false), false, static_cast<std::uint16_t>(version));
    const auto env = load();
    if (version < 128) {
      EXPECT_THROW(fo4::env::decode_navmesh(env, record(env, 0x800)), fo4::env::WorldDecodeError);
    } else { EXPECT_TRUE(fo4::env::decode_navmesh(env, record(env, 0x800))); }
    EXPECT_EQ(fo4::write_plugin(env.plugin(0)), fo4::test::original_bytes(env.plugin(0)));
  }
}
TEST(NavmeshRules, DoorVerdictFollowsLockLevelKeyAndOwnership) {
  fo4::env::LockData lock;
  lock.level = fo4::env::k_lock_requires_key;
  lock.key = fo4::FormKey{fo4::PluginKey::from_filename("Fallout4.esm"), fo4::LocalFormId{0x800}};
  EXPECT_EQ(fo4::env::door_verdict(std::nullopt, {true, false}), fo4::env::PathVerdict::unknown);
  EXPECT_EQ(fo4::env::door_verdict(lock, {false, true}), fo4::env::PathVerdict::passable);
  EXPECT_EQ(fo4::env::door_verdict(lock, {true, false}), fo4::env::PathVerdict::blocked);
  EXPECT_EQ(fo4::env::door_verdict(lock, {true, true}), fo4::env::PathVerdict::needs_opening);
  lock.level = 1;
  EXPECT_EQ(fo4::env::door_verdict(lock, {true, true}), fo4::env::PathVerdict::unknown);
  lock.level = fo4::env::k_lock_requires_key;
  lock.key = fo4::FormKey{};
  EXPECT_EQ(fo4::env::door_verdict(lock, {true, true}), fo4::env::PathVerdict::unknown);
}
TEST(NavmeshRules, OnlyTypeZeroEdgeLinksAreUsable) {
  EXPECT_EQ(fo4::env::edge_link_verdict(0), fo4::env::PathVerdict::passable);
  EXPECT_EQ(fo4::env::edge_link_verdict(1), fo4::env::PathVerdict::unknown);
  EXPECT_EQ(fo4::env::edge_link_verdict(2), fo4::env::PathVerdict::unknown);
  EXPECT_EQ(fo4::env::edge_link_verdict(3), fo4::env::PathVerdict::unknown);
}
ByteWriter u32_data(std::uint32_t value) { ByteWriter b; b.u32(value); return b; }
ByteWriter lock_data(std::uint8_t level, std::size_t size) {
  ByteWriter b;
  b.u8(level); b.u8(0); b.u8(0); b.u8(0); b.u32(0x830); b.u8(0);
  b.bytes.resize(size);
  return b;
}
ByteWriter teleport_data(std::uint32_t door) {
  ByteWriter b;
  b.u32(door);
  for (int i = 0; i < 6; ++i) b.f32(0);
  b.u32(0); b.u32(0);
  return b;
}
radicle_form_key ref_key(std::uint32_t id) { return {"Navigation.esm", id}; }
class NavmeshDoors : public NavmeshRead {
protected:
  void write_refs() {
    ByteWriter out;
    auto r = fo4::test::begin_record(out, "TES4", 1, 0);
    ByteWriter h; h.f32(1); h.u32(2); h.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", h.bytes); fo4::test::end_record(out, r);
    const auto g = fo4::test::begin_group(out, "REFR", 0);
    const auto name = u32_data(0x900);
    const auto refr = [&](std::uint32_t id) { return fo4::test::begin_record(out, "REFR", 0, id); };
    const auto put = [&](std::string_view sig, const ByteWriter& data) { fo4::test::write_subrecord(out, sig, data.bytes); };
    auto at = refr(0x820); put("NAME", name); put("XLOC", lock_data(255, 16)); fo4::test::end_record(out, at);
    at = refr(0x821); put("NAME", name); put("XLOC", lock_data(1, 16)); fo4::test::end_record(out, at);
    at = refr(0x822); put("NAME", name); put("XLOC", lock_data(255, 4)); fo4::test::end_record(out, at);
    at = refr(0x823); put("NAME", name); fo4::test::end_record(out, at);
    at = refr(0x824); put("NAME", name); put("XTEL", teleport_data(0x820)); fo4::test::end_record(out, at);
    at = refr(0x825); put("NAME", name); put("XTEL", teleport_data(0x9FF)); fo4::test::end_record(out, at);
    at = refr(0x826); put("NAME", name); fo4::test::end_record(out, at);
    fo4::test::end_group(out, g);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  }
  radicle_env* open_env() {
    const auto name = path.string(); const char* paths[] = {name.c_str()};
    radicle_env* env = nullptr;
    EXPECT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);
    return env;
  }
};
TEST_F(NavmeshDoors, DoorPassableFollowsLockLevelKeyAndCallerState) {
  write_refs();
  radicle_env* env = open_env();
  ASSERT_NE(env, nullptr);
  const radicle_form_key none{};
  const radicle_door_state locked_no_key{1, 0}, locked_key{1, 1}, unlocked{0, 0};
  radicle_path_verdict verdict = RADICLE_PATH_UNKNOWN;
  ASSERT_EQ(radicle_door_passable(env, none, ref_key(0x820), &locked_no_key, &verdict), RADICLE_STATUS_OK);
  EXPECT_EQ(verdict, RADICLE_PATH_BLOCKED);
  ASSERT_EQ(radicle_door_passable(env, none, ref_key(0x820), &locked_key, &verdict), RADICLE_STATUS_OK);
  EXPECT_EQ(verdict, RADICLE_PATH_NEEDS_OPENING);
  ASSERT_EQ(radicle_door_passable(env, none, ref_key(0x820), &unlocked, &verdict), RADICLE_STATUS_OK);
  EXPECT_EQ(verdict, RADICLE_PATH_PASSABLE);
  ASSERT_EQ(radicle_door_passable(env, none, ref_key(0x821), &locked_key, &verdict), RADICLE_STATUS_OK);
  EXPECT_EQ(verdict, RADICLE_PATH_UNKNOWN);
  ASSERT_EQ(radicle_door_passable(env, none, ref_key(0x822), &locked_key, &verdict), RADICLE_STATUS_OK);
  EXPECT_EQ(verdict, RADICLE_PATH_UNKNOWN);
  ASSERT_EQ(radicle_door_passable(env, none, ref_key(0x823), &locked_no_key, &verdict), RADICLE_STATUS_OK);
  EXPECT_EQ(verdict, RADICLE_PATH_UNKNOWN);
  EXPECT_EQ(radicle_door_passable(env, none, ref_key(0x9FF), &locked_no_key, &verdict), RADICLE_STATUS_NOT_FOUND);
  radicle_env_destroy(env);
}
TEST_F(NavmeshDoors, TeleportLegAndEdgeLinkVerdictsThroughTheAbi) {
  write_refs();
  radicle_env* env = open_env();
  ASSERT_NE(env, nullptr);
  const radicle_door_state unlocked{0, 0};
  radicle_teleport_leg leg{};
  ASSERT_EQ(radicle_door_teleport_leg(env, ref_key(0x824), &unlocked, &leg), RADICLE_STATUS_OK);
  EXPECT_EQ(leg.destination_door.local_id, 0x820u);
  EXPECT_EQ(leg.has_navmesh, 0);
  EXPECT_EQ(leg.has_approach, 0);
  EXPECT_EQ(leg.verdict, RADICLE_PATH_UNKNOWN);
  ASSERT_EQ(radicle_door_teleport_leg(env, ref_key(0x825), &unlocked, &leg), RADICLE_STATUS_OK);
  EXPECT_EQ(leg.destination_door.local_id, 0x9FFu);
  EXPECT_EQ(leg.has_navmesh, 0);
  EXPECT_EQ(radicle_door_teleport_leg(env, ref_key(0x826), &unlocked, &leg), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_door_teleport_leg(env, ref_key(0x9FF), &unlocked, &leg), RADICLE_STATUS_NOT_FOUND);
  radicle_path_verdict verdict = RADICLE_PATH_BLOCKED;
  ASSERT_EQ(radicle_navmesh_edge_link_usable(env, 0, radicle_form_key{}, &verdict), RADICLE_STATUS_OK);
  EXPECT_EQ(verdict, RADICLE_PATH_PASSABLE);
  ASSERT_EQ(radicle_navmesh_edge_link_usable(env, 1, radicle_form_key{}, &verdict), RADICLE_STATUS_OK);
  EXPECT_EQ(verdict, RADICLE_PATH_UNKNOWN);
  radicle_env_destroy(env);
}
}
}  // namespace sec_test_navmesh

namespace sec_test_previs_units_p2 {
using namespace test_previs_units_shared;
TEST(PrevisBakeFromPlacements, RedirectsOnlyTheFirstExtraAndLeavesTheRestUntouched) {
  const auto template_bytes = nif_build::build_nif( {}, {root_with_extras({2, 3}, {1}),
       nif_build::shape_with_refs("BSTriShape", -1, fo4::nif::Transform{}, nif_build::k_full, 16, -1, -1, -1, nif_build::triangle_vertices(), {0, 1, 2}),
       shared_extra_block(0x2088054Du, 300u, {200u, 100u, 50u}), shared_extra_block(0x2088054Du, 400u, {500u, 250u, 125u})}, {0});
  const auto dir = fs::temp_directory_path() / "previs_bake_redirect_first_extra";
  fs::create_directories(dir);
  const auto template_path = dir / "template_OC.NIF";
  {
    std::ofstream file(template_path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(template_bytes.data()), static_cast<std::streamsize>(template_bytes.size()));
  }
  fo4::previs::BakeOcPlacementsRequest request{.template_oc_nif = template_path, .placements = {}};
  request.csg_file_hash = 0xDEADBEEFu;
  request.csg_data_offset = 0x1234u;
  request.local_radius = 2.0f;
  for (int i = 0; i < 2; ++i) {
    fo4::previs::OcPlacement placement;
    placement.xform = fo4::previs::placement_transform_from_euler(10.0f * static_cast<float>(i), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    request.placements.push_back(placement);
  }
  const auto out = dir / "baked_OC.NIF";
  ASSERT_EQ(fo4::previs::bake_oc_from_placements(request, out), fo4::previs::BakeOcStatus::ok);
  const auto baked = read_bytes(out);
  const auto nif = fo4::nif::read_nif(baked);
  const auto template_nif = fo4::nif::read_nif(template_bytes);
  ASSERT_EQ(nif.blocks().size(), template_nif.blocks().size());
  const auto first = fo4::previs::read_shared_geom_header(block_bytes(baked, nif, 2));
  ASSERT_TRUE(first.has_value());
  ASSERT_EQ(first->objects.size(), 1u);
  EXPECT_EQ(first->objects[0].file_hash, 0xDEADBEEFu);
  EXPECT_EQ(first->objects[0].data_offset, 0x1234u);
  EXPECT_EQ(first->objects[0].combined_count, 2u);
  EXPECT_EQ(first->objects[0].vertex_count, 300u);
  const auto before = block_bytes(template_bytes, template_nif, 3);
  const auto after = block_bytes(baked, nif, 3);
  EXPECT_TRUE(std::equal(before.begin(), before.end(), after.begin(), after.end()));
  std::error_code ec;
  fs::remove_all(dir, ec);
}
TEST(PrevisBakeRealData, BakesMultiExtraShellToASinglePatchOwnedExtra) {
  const fo4::test::TempDir oracles{"previs_oracles"};
  if (const auto skip = fo4::test::load_previs_oracles(oracles.path); !skip.empty()) GTEST_SKIP() << skip;
  const fs::path shell_oc = oracles.path / "00000FEC_0A82376A_OC.NIF";
  const auto shell_bytes = read_bytes(shell_oc);
  std::size_t shell_extras = 0;
  std::set<std::uint32_t> shipped_hashes;
  const auto shell_nif = fo4::nif::read_nif(shell_bytes);
  for (const auto& block : shell_nif.blocks()) {
    if (block.type != "BSPackedCombinedSharedGeomDataExtra") continue;
    ++shell_extras;
    const auto header = fo4::previs::read_shared_geom_header( std::span<const std::byte>(shell_bytes).subspan(block.offset, block.size));
    if (!header.has_value()) continue;
    for (const auto& object : header->objects) shipped_hashes.insert(object.file_hash);
  }
  ASSERT_GE(shell_extras, 2u) << "fixture must be the multi-extra shell";
  ASSERT_FALSE(shipped_hashes.empty());
  constexpr std::string_view k_obj = "o tri\n" "v 0 0 0\n" "v 1 0 0\n" "v 0 1 0\n" "f 1 2 3\n";
  fo4::nif::ImportOptions options{.material = "PIPEMETAL:Materials\\metal\\PipeMetal.bgsm", .tex_diffuse = {}, .tex_normal = {}, .box_collision = false,
                                  .hull_collision = false, .mesh_collision = false, .body_mass = 0.0f, .from_blender = false, .skeleton = {}};
  std::vector<std::byte> stat_bytes;
  try {
    stat_bytes = fo4::nif::import_obj(k_obj, options);
  } catch (...) { GTEST_SKIP() << "import_obj unavailable"; }
  ASSERT_TRUE(fo4::previs::stat_mesh_nif(stat_bytes));
  constexpr std::uint32_t k_patch_hash = 0x0BADC0DEu;
  constexpr std::uint32_t k_offset = 0x20000u;
  fo4::previs::OcPlacement placement;
  placement.xform = fo4::previs::placement_transform_from_euler(4.0f, 5.0f, 6.0f, 0.0f, 0.0f, 0.0f, 1.0f);
  fo4::previs::SharedGeomObjectWrite object;
  object.data_offset = k_offset;
  object.vertex_count = 3;
  object.triangle_count = {1, 1, 1};
  const float local_center[3] = {0.0f, 0.0f, 0.0f};
  object.records.push_back(fo4::previs::record_for_placement(placement, local_center, 1.0f));
  const auto out = fs::temp_directory_path() / "previs_multi_extra" / "single_extra_OC.NIF";
  fs::create_directories(out.parent_path());
  ASSERT_EQ(fo4::previs::bake_oc_shared_objects_bytes(stat_bytes, shell_oc, k_patch_hash, std::span<const fo4::previs::SharedGeomObjectWrite>(&object, 1), out),
            fo4::previs::BakeOcStatus::ok);
  const auto baked = read_bytes(out);
  const auto baked_nif = fo4::nif::read_nif(baked);
  std::size_t extras = 0;
  std::size_t objects = 0;
  std::size_t foreign = 0;
  std::size_t kept_offsets = 0;
  for (const auto& block : baked_nif.blocks()) {
    if (block.type != "BSPackedCombinedSharedGeomDataExtra") continue;
    ++extras;
    const auto header = fo4::previs::read_shared_geom_header( std::span<const std::byte>(baked).subspan(block.offset, block.size));
    ASSERT_TRUE(header.has_value());
    for (const auto& baked_object : header->objects) {
      ++objects;
      if (baked_object.file_hash != k_patch_hash) ++foreign;
      if (baked_object.data_offset == k_offset) ++kept_offsets;
    }
  }
  EXPECT_EQ(extras, 1u) << "every extra but the baked one must be dropped with its LOD shape";
  EXPECT_EQ(objects, 1u) << "the vanilla object of the second extra must not survive";
  EXPECT_EQ(foreign, 0u) << "a surviving object would name the vanilla container";
  EXPECT_EQ(kept_offsets, 1u) << "the baked object keeps the patch's row offset";
}
TEST(PrevisBakeFromPlacementsRealData, ResizesSharedExtraForExtraPlacements) {
  const fo4::test::TempDir oracles{"previs_oracles"};
  if (const auto skip = fo4::test::load_previs_oracles(oracles.path); !skip.empty()) GTEST_SKIP() << skip;
  fs::path template_oc;
  std::size_t patchable_slots = 0;
  for (const auto& entry : fs::directory_iterator(oracles.path)) {
    if (!entry.is_regular_file()) continue;
    if (entry.path().extension() != ".NIF" && entry.path().extension() != ".nif") continue;
    const auto template_bytes = read_bytes(entry.path());
    const auto nif = fo4::nif::read_nif(template_bytes);
    std::size_t blocks = 0;
    std::size_t slots = 0;
    for (const auto& block : nif.blocks()) {
      if (block.type != "BSPackedCombinedSharedGeomDataExtra") continue;
      const auto span = std::span<const std::byte>(template_bytes).subspan(block.offset, block.size);
      const auto layout = fo4::previs::detect_shared_geom_layout(span);
      if (!layout.has_value() || layout->combined_per_object != 1) continue;
      ++blocks;
      slots += layout->object_count;
    }
    if (blocks == 1 && slots > 0) {
      template_oc = entry.path();
      patchable_slots = slots;
      break;
    }
  }
  if (template_oc.empty()) GTEST_SKIP() << "no single-block patchable _OC oracle";
  fo4::previs::BakeOcPlacementsRequest request{.template_oc_nif = template_oc, .placements = {}};
  for (std::size_t i = 0; i < patchable_slots + 1; ++i) {
    fo4::previs::OcPlacement placement;
    placement.xform = fo4::previs::placement_transform_from_euler(static_cast<float>(i), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    request.placements.push_back(placement);
  }
  const auto out = fs::temp_directory_path() / "previs_rebuild_oc" / "resized_OC.NIF";
  fs::create_directories(out.parent_path());
  ASSERT_EQ(fo4::previs::bake_oc_from_placements(request, out), fo4::previs::BakeOcStatus::ok);
}
TEST(PrevisBakeFromPlacementsRealData, ResizesOneBlockOnMultiExtraTemplate) {
  const fo4::test::TempDir oracles{"previs_oracles"};
  if (const auto skip = fo4::test::load_previs_oracles(oracles.path); !skip.empty()) GTEST_SKIP() << skip;
  const fs::path template_oc = oracles.path / "00000FEC_0A82376A_OC.NIF";
  const auto template_bytes = read_bytes(template_oc);
  const auto nif = fo4::nif::read_nif(template_bytes);
  std::size_t patchable_slots = 0;
  std::size_t patchable_blocks = 0;
  for (const auto& block : nif.blocks()) {
    if (block.type != "BSPackedCombinedSharedGeomDataExtra") continue;
    const auto span = std::span<const std::byte>(template_bytes).subspan(block.offset, block.size);
    const auto layout = fo4::previs::detect_shared_geom_layout(span);
    if (!layout.has_value() || layout->combined_per_object != 1) continue;
    ++patchable_blocks;
    patchable_slots += layout->object_count;
  }
  if (patchable_blocks < 2 || patchable_slots == 0) GTEST_SKIP();
  fo4::previs::BakeOcPlacementsRequest request{.template_oc_nif = template_oc, .placements = {}};
  for (std::size_t i = 0; i < patchable_slots + 1; ++i) {
    fo4::previs::OcPlacement placement;
    placement.xform = fo4::previs::placement_transform_from_euler(static_cast<float>(i), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    request.placements.push_back(placement);
  }
  const auto out = fs::temp_directory_path() / "previs_rebuild_oc" / "multi_resized_OC.NIF";
  fs::create_directories(out.parent_path());
  ASSERT_EQ(fo4::previs::bake_oc_from_placements(request, out), fo4::previs::BakeOcStatus::ok);
}
TEST(PrevisBake, RejectsNonOcSource) {
  const std::vector<std::byte> source{std::byte{0x4E}, std::byte{0x49}, std::byte{0x46}, std::byte{0x20}, std::byte{0x01}};
  const auto out = std::filesystem::temp_directory_path() / "previs_bake_reject" / "x_OC.NIF";
  EXPECT_EQ(fo4::previs::bake_oc_single_source_bytes(source, out), fo4::previs::BakeOcStatus::unsupported);
}
TEST(PrevisCApi, ReadsCdxRowsAndTheUvdHeader) {
  const auto cdx = fo4::previs::write_cdx({{{6u, 0x3Cu, 7u, 9u}}});
  const auto* cdx_data = reinterpret_cast<const uint8_t*>(cdx.data());
  size_t count = 0;
  ASSERT_EQ(radicle_previs_cdx_rows(cdx_data, cdx.size(), nullptr, 0, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 1u);
  radicle_previs_cdx_row row{};
  ASSERT_EQ(radicle_previs_cdx_rows(cdx_data, cdx.size(), &row, 1, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(row.key, 6u);
  EXPECT_EQ(row.form, 0x3Cu);
  EXPECT_EQ(row.value, 7u);
  EXPECT_EQ(row.extra, 9u);
  const std::vector<std::byte> payload(fo4::previs::k_uvd_header_min, std::byte{0});
  const auto uvd = fo4::previs::write_uvd({"T-test", payload});
  radicle_previs_uvd_header header{};
  ASSERT_EQ(radicle_previs_uvd_read(reinterpret_cast<const uint8_t*>(uvd.data()), uvd.size(), &header), RADICLE_STATUS_OK);
  EXPECT_EQ(header.crc_matches, 1);
  EXPECT_EQ(header.banner_size, 6u);
  radicle_previs_cdx_row sentinel{0xA5u, 0xA5u, 0xA5u, 0xA5u};
  EXPECT_EQ(radicle_previs_cdx_rows(cdx_data, cdx.size(), &sentinel, 0, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(sentinel.key, 0xA5u);
  EXPECT_NE(radicle_previs_cdx_rows(cdx_data, 1, nullptr, 0, &count), RADICLE_STATUS_OK);
  auto corrupt_uvd = uvd;
  corrupt_uvd.back() = static_cast<std::byte>(std::to_integer<unsigned char>(corrupt_uvd.back()) ^ 0xFFu);
  radicle_previs_uvd_header corrupt_header{};
  ASSERT_EQ(radicle_previs_uvd_read(reinterpret_cast<const uint8_t*>(corrupt_uvd.data()), corrupt_uvd.size(), &corrupt_header), RADICLE_STATUS_OK);
  EXPECT_EQ(corrupt_header.crc_matches, 0);
  EXPECT_NE(radicle_previs_uvd_read(reinterpret_cast<const uint8_t*>(uvd.data()), uvd.size() - 1, &header), RADICLE_STATUS_OK);
}
}  // namespace sec_test_previs_units_p2

namespace sec_test_previs_psg {
namespace {
using fo4::previs::CsgRow;
using fo4::previs::PsgFile;
constexpr std::uint32_t k_desc_24_low = 0x05430206u;
constexpr std::uint32_t k_desc_24_high = 0x0003B000u;
constexpr std::size_t k_stride = 24;
CsgRow row_of(std::uint32_t offset, std::uint32_t low, std::uint32_t high, std::uint32_t vertices, std::uint32_t indices) {
  CsgRow row{};
  const std::uint32_t fields[5] = {offset, low, high, vertices, indices};
  std::memcpy(row.bytes.data(), fields, sizeof fields);
  return row;
}
std::vector<std::byte> patterned(std::size_t length, std::uint32_t seed) {
  std::vector<std::byte> bytes(length);
  for (std::size_t i = 0; i < length; ++i) bytes[i] = static_cast<std::byte>((i * 7u + seed + (i >> 9u)) & 0xFFu);
  return bytes;
}
// Constraint: the first mesh must span the 64 KiB chunk boundary, so the stream needs two chunks.
PsgFile two_mesh_psg() {
  PsgFile psg;
  const std::uint32_t first_vertices = 3000;
  const std::uint32_t first_indices = 300;
  const std::uint32_t second_vertices = 10;
  const std::uint32_t second_indices = 6;
  const std::size_t first_bytes = first_vertices * k_stride + first_indices * 2u;
  const std::size_t second_bytes = second_vertices * k_stride + second_indices * 2u;
  psg.rows.push_back(row_of(0, k_desc_24_low, k_desc_24_high, first_vertices, first_indices));
  psg.rows.push_back(row_of(static_cast<std::uint32_t>(first_bytes), k_desc_24_low, k_desc_24_high, second_vertices, second_indices));
  psg.stream = patterned(first_bytes + second_bytes, 5);
  return psg;
}
}  // namespace
TEST(PrevisPsg, WritesAndParsesTheHeaderRowsAndStream) {
  const auto psg = two_mesh_psg();
  const auto bytes = fo4::previs::write_psg(psg);
  ASSERT_GE(bytes.size(), fo4::previs::k_psg_header_bytes);
  EXPECT_EQ(std::memcmp(bytes.data(), "bpsg", 4), 0);
  std::uint32_t rows = 0;
  std::memcpy(&rows, bytes.data() + 4, 4);
  EXPECT_EQ(rows, 2u);
  EXPECT_EQ(bytes.size(), fo4::previs::k_psg_header_bytes + 2 * fo4::previs::k_csg_row_bytes + psg.stream.size());
  const auto parsed = fo4::previs::parse_psg(bytes);
  ASSERT_EQ(parsed.rows.size(), 2u);
  EXPECT_EQ(parsed.rows[1].bytes, psg.rows[1].bytes);
  EXPECT_EQ(parsed.stream, psg.stream);
  EXPECT_TRUE(fo4::previs::validate_psg(bytes).empty());
}
TEST(PrevisPsg, CompressingKeepsTheRowsAndDeflatesTheStreamInSixtyFourKibChunks) {
  const auto psg = two_mesh_psg();
  const auto csg_bytes = fo4::previs::compress_psg(fo4::previs::write_psg(psg));
  EXPECT_TRUE(fo4::previs::validate_csg(csg_bytes).empty());
  const auto csg = fo4::previs::parse_csg(csg_bytes);
  ASSERT_EQ(csg.rows.size(), 2u);
  EXPECT_EQ(csg.rows[0].bytes, psg.rows[0].bytes);
  EXPECT_EQ(csg.rows[1].bytes, psg.rows[1].bytes);
  const std::size_t chunks = (psg.stream.size() + fo4::previs::k_csg_inflated_chunk_max - 1) / fo4::previs::k_csg_inflated_chunk_max;
  ASSERT_EQ(csg.chunks.size(), chunks);
  EXPECT_GE(chunks, 2u);
  EXPECT_EQ(fo4::previs::inflate_csg_stream(csg), psg.stream);
  EXPECT_EQ(std::memcmp(csg_bytes.data(), "bcsg", 4), 0);
}
TEST(PrevisPsg, RefusesAWrongMagicATruncatedFileAndANoGeometryFile) {
  auto bytes = fo4::previs::write_psg(two_mesh_psg());
  auto wrong = bytes;
  wrong[0] = static_cast<std::byte>('x');
  EXPECT_FALSE(fo4::previs::validate_psg(wrong).empty());
  EXPECT_THROW(fo4::previs::compress_psg(wrong), fo4::parse_error);
  const std::vector<std::byte> truncated(bytes.begin(), bytes.begin() + 20);
  EXPECT_FALSE(fo4::previs::validate_psg(truncated).empty());
  const std::vector<std::byte> shorter(bytes.begin(), bytes.begin() + 4);
  EXPECT_THROW(fo4::previs::parse_psg(shorter), fo4::parse_error);
  EXPECT_FALSE(fo4::previs::validate_psg(fo4::previs::write_psg(PsgFile{})).empty());
}
TEST(PrevisPsg, TheCApiCompressesAPsgAndCountsItsRowsAndChunks) {
  const auto psg = fo4::previs::write_psg(two_mesh_psg());
  const auto* data = reinterpret_cast<const uint8_t*>(psg.data());
  std::uint8_t* csg = nullptr;
  std::size_t size = 0;
  std::size_t rows = 0;
  std::size_t chunks = 0;
  ASSERT_EQ(radicle_previs_compress_psg(data, psg.size(), &csg, &size, &rows, &chunks), RADICLE_STATUS_OK);
  const auto expected = fo4::previs::compress_psg(psg);
  ASSERT_EQ(size, expected.size());
  EXPECT_EQ(std::memcmp(csg, expected.data(), size), 0);
  EXPECT_EQ(rows, 2u);
  EXPECT_EQ(chunks, fo4::previs::parse_csg(expected).chunks.size());
  radicle_free_bytes(csg);
  csg = nullptr;
  EXPECT_NE(radicle_previs_compress_psg(data, 4, &csg, &size, &rows, &chunks), RADICLE_STATUS_OK);
  EXPECT_EQ(csg, nullptr);
  EXPECT_EQ(size, 0u);
}
TEST(PrevisPsg, RefusesRowsThatDoNotChainOrDoNotCoverTheStream) {
  auto gap = two_mesh_psg();
  gap.rows[1] = row_of(7, k_desc_24_low, k_desc_24_high, 10, 6);
  const auto gap_issues = fo4::previs::validate_psg(fo4::previs::write_psg(gap));
  ASSERT_FALSE(gap_issues.empty());
  EXPECT_NE(gap_issues.front().find("row 1"), std::string::npos);
  EXPECT_THROW(fo4::previs::compress_psg(fo4::previs::write_psg(gap)), fo4::parse_error);
  auto longer = two_mesh_psg();
  longer.stream.push_back(std::byte{0});
  EXPECT_FALSE(fo4::previs::validate_psg(fo4::previs::write_psg(longer)).empty());
  auto shorter = two_mesh_psg();
  shorter.stream.pop_back();
  EXPECT_FALSE(fo4::previs::validate_psg(fo4::previs::write_psg(shorter)).empty());
}
TEST(PrevisPsg, AnUnmeasuredDescriptorEndsTheLayoutCheckWithoutAVerdict) {
  PsgFile psg;
  psg.rows.push_back(row_of(0, 0x00000001u, 0x00000000u, 4, 3));
  psg.stream = patterned(64, 1);
  const auto bytes = fo4::previs::write_psg(psg);
  EXPECT_TRUE(fo4::previs::validate_psg(bytes).empty());
  const auto csg = fo4::previs::parse_csg(fo4::previs::compress_psg(bytes));
  EXPECT_EQ(fo4::previs::inflate_csg_stream(csg), psg.stream);
}
TEST(PrevisPsg, CompressingAConvertedStreamReproducesBuildCsgChunks) {
  const auto psg = two_mesh_psg();
  const auto chunks = fo4::previs::deflate_csg_stream(psg.stream);
  const auto csg = fo4::previs::parse_csg(fo4::previs::compress_psg(fo4::previs::write_psg(psg)));
  EXPECT_EQ(csg.chunks, chunks);
}
}  // namespace sec_test_previs_psg
