#include "esm_test_helpers.hpp"
#include "env_node_fixture.hpp"
#include "fo4/c_api_cell.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_navmesh.h"
#include "fo4/c_api_records.h"
#include "fo4/core/signature.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/base_records.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "temp_data_dir.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>

namespace sec_test_world_nav_workshop {
using fo4::test::esm::ByteWriter;
namespace {
std::string form_id_label(std::uint32_t form_id) {
  std::string label(4, '\0');
  label[0] = static_cast<char>(form_id & 0xFFu);
  label[1] = static_cast<char>((form_id >> 8) & 0xFFu);
  label[2] = static_cast<char>((form_id >> 16) & 0xFFu);
  label[3] = static_cast<char>((form_id >> 24) & 0xFFu);
  return label;
}
ByteWriter make_u32(std::uint32_t value) {
  ByteWriter w;
  w.u32(value);
  return w;
}
ByteWriter make_data_placement(float px, float py, float pz, float rx, float ry, float rz) {
  ByteWriter w;
  w.f32(px); w.f32(py); w.f32(pz);
  w.f32(rx); w.f32(ry); w.f32(rz);
  return w;
}
ByteWriter make_xprm(float bx, float by, float bz, std::uint32_t type) {
  ByteWriter w;
  w.f32(bx); w.f32(by); w.f32(bz);
  w.f32(0.1f); w.f32(0.5f); w.f32(0.9f); w.f32(0.75f);
  w.u32(type);
  return w;
}
ByteWriter make_stat_nvnm() {
  ByteWriter b;
  b.u32(15u);
  b.u32(0x11223344u);
  b.u32(0u);
  b.u32(0u);
  b.u32(3u);
  b.f32(0.0f); b.f32(0.0f); b.f32(0.0f);
  b.f32(128.0f); b.f32(0.0f); b.f32(0.0f);
  b.f32(0.0f); b.f32(128.0f); b.f32(16.0f);
  b.u32(1u);
  b.u16(0u); b.u16(1u); b.u16(2u);
  b.u16(0xFFFFu); b.u16(0u); b.u16(0xFFFFu);
  b.f32(64.0f);
  b.u8(0x01u);
  b.u32(0x00000002u);
  b.u32(1u);
  b.u32(0u);
  b.u32(0x00000801u);
  b.u16(3u);
  b.u8(1u);
  b.u32(0u);
  b.u32(0u);
  b.u32(0u);
  b.u32(0u);
  b.u32(1u);
  b.f32(128.0f); b.f32(128.0f);
  b.f32(0.0f); b.f32(0.0f); b.f32(0.0f);
  b.f32(128.0f); b.f32(128.0f); b.f32(16.0f);
  b.u32(1u);
  b.u16(0u);
  return b;
}
class WorldNavWorkshopFixture : public testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() / ("radicle_world_nav_workshop_" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    plugin_path_ = root_ / "WorldParity.esm";
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }
  void write_plugin_bytes(const ByteWriter& writer) const {
    std::ofstream out(plugin_path_, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(writer.bytes.data()), static_cast<std::streamsize>(writer.bytes.size()));
  }
  ByteWriter build_full_fixture_plugin() const {
    ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", 1u, 0u);
    ByteWriter hedr;
    hedr.f32(1.0f); hedr.u32(16u); hedr.u32(0x900u);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);
    {
      const auto g = fo4::test::begin_group(out, "STAT", 0);
      auto r = fo4::test::begin_record(out, "STAT", 0u, 0x801u);
      fo4::test::write_subrecord(out, "NVNM", make_stat_nvnm().bytes);
      fo4::test::end_record(out, r);
      r = fo4::test::begin_record(out, "STAT", 0u, 0x802u);
      fo4::test::end_record(out, r);
      r = fo4::test::begin_record(out, "STAT", 0u, 0x803u);
      ByteWriter bad;
      bad.u32(14u);
      bad.u32(0u); bad.u32(0u); bad.u32(0u);
      fo4::test::write_subrecord(out, "NVNM", bad.bytes);
      fo4::test::end_record(out, r);
      fo4::test::end_group(out, g);
    }
    for (const auto& [signature, id] : {std::pair{"FURN", 0x804u}, std::pair{"ACTI", 0x805u}}) {
      const auto g = fo4::test::begin_group(out, signature, 0);
      const auto r = fo4::test::begin_record(out, signature, 0u, id);
      fo4::test::write_subrecord(out, "NVNM", make_stat_nvnm().bytes);
      fo4::test::end_record(out, r);
      fo4::test::end_group(out, g);
    }
    {
      const auto g = fo4::test::begin_group(out, "BNDS", 0);
      const auto r = fo4::test::begin_record(out, "BNDS", 0u, 0x810u);
      ByteWriter dnam;
      dnam.f32(2.0f);
      dnam.u16(6u);
      dnam.u16(1u);
      dnam.f32(0.25f); dnam.f32(0.5f); dnam.f32(0.75f);
      dnam.f32(0.8f);
      dnam.f32(0.4f);
      fo4::test::write_subrecord(out, "DNAM", dnam.bytes);
      fo4::test::write_subrecord(out, "TNAM", make_u32(0x811u).bytes);
      fo4::test::end_record(out, r);
      fo4::test::end_group(out, g);
    }
    {
      const auto g = fo4::test::begin_group(out, "ACTI", 0);
      const auto r = fo4::test::begin_record(out, "ACTI", 0u, 0x820u);
      ByteWriter fnam;
      fnam.u16(0x0003u);
      fo4::test::write_subrecord(out, "FNAM", fnam.bytes);
      ByteWriter pnam;
      pnam.u8(255u); pnam.u8(128u); pnam.u8(64u); pnam.u8(0u);
      fo4::test::write_subrecord(out, "PNAM", pnam.bytes);
      fo4::test::write_subrecord(out, "WNAM", make_u32(0x821u).bytes);
      fo4::test::write_subrecord(out, "SNAM", make_u32(0x822u).bytes);
      fo4::test::write_subrecord(out, "VNAM", make_u32(0x823u).bytes);
      fo4::test::write_subrecord(out, "KNAM", make_u32(0x824u).bytes);
      fo4::test::write_subrecord(out, "ATTX", std::string_view{"Toggle Power\0", 13});
      fo4::test::write_subrecord(out, "MODL", std::string_view{"Meshes\\SetDressing\\Generator.nif\0", 33});
      fo4::test::write_subrecord(out, "KSIZ", make_u32(2u).bytes);
      ByteWriter kwda;
      kwda.u32(0x825u); kwda.u32(0x826u);
      fo4::test::write_subrecord(out, "KWDA", kwda.bytes);
      ByteWriter prps;
      prps.u32(0x827u); prps.f32(10.0f);
      prps.u32(0x828u); prps.f32(2.5f);
      fo4::test::write_subrecord(out, "PRPS", prps.bytes);
      fo4::test::end_record(out, r);
      fo4::test::end_group(out, g);
    }
    {
      const auto cell_top = fo4::test::begin_group(out, "CELL", 0);
      const auto block = fo4::test::begin_group(out, std::string_view{"\0\0\0\0", 4}, 2);
      const auto sub_block = fo4::test::begin_group(out, std::string_view{"\0\0\0\0", 4}, 3);
      const auto cell = fo4::test::begin_record(out, "CELL", 0u, 0x830u);
      fo4::test::write_subrecord(out, "DATA", std::string_view{"\x01\x00", 2});
      fo4::test::end_record(out, cell);
      const auto cell_children = fo4::test::begin_group( out, form_id_label(0x830u), static_cast<std::int32_t>(fo4::GroupType::cell_children));
      const auto temp = fo4::test::begin_group( out, form_id_label(0x830u), static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children));
      {
        const auto r = fo4::test::begin_record(out, "REFR", (1u << 27) | (1u << 26), 0x840u);
        fo4::test::write_subrecord(out, "NAME", make_u32(0x801u).bytes);
        fo4::test::write_subrecord(out, "DATA", make_data_placement(10.0f, 20.0f, 30.0f, 0.0f, 0.0f, 1.5f).bytes);
        fo4::test::write_subrecord(out, "XPRM", make_xprm(64.0f, 32.0f, 48.0f, 1u).bytes);
        ByteWriter navc;
        navc.f32(-10.0f); navc.f32(-20.0f); navc.f32(0.0f);
        navc.f32(30.0f); navc.f32(60.0f); navc.f32(40.0f);
        fo4::test::write_subrecord(out, "NAVC", navc.bytes);
        fo4::test::end_record(out, r);
      }
      {
        const auto r = fo4::test::begin_record(out, "REFR", 0u, 0x841u);
        fo4::test::write_subrecord(out, "NAME", make_u32(0x802u).bytes);
        fo4::test::write_subrecord(out, "DATA", make_data_placement(100.0f, 200.0f, 0.0f, 0.0f, 0.0f, 0.0f).bytes);
        fo4::test::write_subrecord(out, "XPRM", make_xprm(256.0f, 256.0f, 128.0f, 1u).bytes);
        ByteWriter xrmr;
        xrmr.u8(1u); xrmr.u8(0xC0u); xrmr.u16(0u);
        fo4::test::write_subrecord(out, "XRMR", xrmr.bytes);
        fo4::test::write_subrecord(out, "LNAM", make_u32(0x845u).bytes);
        fo4::test::write_subrecord(out, "INAM", make_u32(0x846u).bytes);
        fo4::test::write_subrecord(out, "XLRM", make_u32(0x847u).bytes);
        fo4::test::write_subrecord(out, "XRMG", make_u32(0x848u).bytes);
        fo4::test::end_record(out, r);
      }
      {
        const auto r = fo4::test::begin_record(out, "REFR", 0u, 0x842u);
        fo4::test::write_subrecord(out, "NAME", make_u32(0x802u).bytes);
        fo4::test::write_subrecord(out, "DATA", make_data_placement(5.0f, 6.0f, 7.0f, 0.0f, 0.0f, 0.0f).bytes);
        ByteWriter xptl;
        xptl.f32(96.0f); xptl.f32(192.0f);
        xptl.f32(1.0f); xptl.f32(2.0f); xptl.f32(3.0f);
        xptl.f32(0.0f); xptl.f32(0.0f); xptl.f32(0.0f); xptl.f32(1.0f);
        fo4::test::write_subrecord(out, "XPTL", xptl.bytes);
        ByteWriter xpod;
        xpod.u32(0x841u); xpod.u32(0x847u);
        fo4::test::write_subrecord(out, "XPOD", xpod.bytes);
        ByteWriter xpwr;
        xpwr.u32(0x849u); xpwr.u32(0x00000003u);
        fo4::test::write_subrecord(out, "XPWR", xpwr.bytes);
        ByteWriter xplk;
        xplk.u32(0x84Au); xplk.u32(0x00000005u);
        fo4::test::write_subrecord(out, "XPLK", xplk.bytes);
        fo4::test::end_record(out, r);
      }
      {
        const auto r = fo4::test::begin_record(out, "REFR", 0u, 0x850u);
        fo4::test::write_subrecord(out, "NAME", make_u32(0x810u).bytes);
        fo4::test::write_subrecord(out, "DATA", make_data_placement(50.0f, 60.0f, 70.0f, 0.0f, 0.0f, 0.0f).bytes);
        ByteWriter xbsd;
        xbsd.f32(0.35f);
        xbsd.f32(1.5f);
        xbsd.f32(10.0f); xbsd.f32(20.0f); xbsd.f32(5.0f);
        xbsd.u8(1u);
        fo4::test::write_subrecord(out, "XBSD", xbsd.bytes);
        ByteWriter xlkr;
        xlkr.u32(0x851u); xlkr.u32(0x852u);
        fo4::test::write_subrecord(out, "XLKR", xlkr.bytes);
        ByteWriter xwpn;
        xwpn.u32(0x850u); xwpn.u32(0x853u); xwpn.u32(0x854u);
        fo4::test::write_subrecord(out, "XWPN", xwpn.bytes);
        fo4::test::end_record(out, r);
      }
      {
        const auto r = fo4::test::begin_record(out, "REFR", 0u, 0x860u);
        fo4::test::write_subrecord(out, "NAME", make_u32(0x820u).bytes);
        fo4::test::write_subrecord(out, "DATA", make_data_placement(12.0f, 24.0f, 36.0f, 0.0f, 0.0f, 0.0f).bytes);
        fo4::test::write_subrecord(out, "XLRL", make_u32(0x865u).bytes);
        ByteWriter xlkr;
        xlkr.u32(0x861u); xlkr.u32(0x862u);
        fo4::test::write_subrecord(out, "XLKR", xlkr.bytes);
        ByteWriter xpri;
        xpri.u32(0x862u); xpri.u32(0x863u);
        fo4::test::write_subrecord(out, "XPRI", xpri.bytes);
        fo4::test::end_record(out, r);
      }
      {
        const auto r = fo4::test::begin_record(out, "REFR", 0u, 0x862u);
        fo4::test::write_subrecord(out, "NAME", make_u32(0x802u).bytes);
        fo4::test::write_subrecord(out, "DATA", make_data_placement(500.0f, 600.0f, 100.0f, 0.0f, 0.0f, 0.0f).bytes);
        fo4::test::write_subrecord(out, "XPRM", make_xprm(1024.0f, 1024.0f, 512.0f, 1u).bytes);
        fo4::test::end_record(out, r);
      }
      fo4::test::end_group(out, temp);
      fo4::test::end_group(out, cell_children);
      fo4::test::end_group(out, sub_block);
      fo4::test::end_group(out, block);
      fo4::test::end_group(out, cell_top);
    }
    return out;
  }
  radicle_form_key c_key(std::uint32_t local_id) const { return {"WorldParity.esm", local_id}; }
  std::filesystem::path root_;
  std::filesystem::path plugin_path_;
};
TEST_F(WorldNavWorkshopFixture, StaticNavmeshAndNavcutVolumesDecodeViaCppAndCAbi) {
  write_plugin_bytes(build_full_fixture_plugin());
  const auto path_str = plugin_path_.string();
  const char* paths[] = {path_str.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);
  const radicle_record* stat_rec = nullptr;
  ASSERT_EQ(radicle_env_winner(env, c_key(0x801u), &stat_rec), RADICLE_STATUS_OK);
  const radicle_static_navmesh* mesh = nullptr;
  ASSERT_EQ(radicle_static_navmesh_decode(env, stat_rec, &mesh), RADICLE_STATUS_OK);
  ASSERT_NE(mesh, nullptr);
  EXPECT_EQ(mesh->version, 15u);
  EXPECT_EQ(mesh->magic, 0x11223344u);
  ASSERT_EQ(mesh->vertex_count, 3u);
  EXPECT_FLOAT_EQ(mesh->vertices[2].z, 16.0f);
  ASSERT_EQ(mesh->triangle_count, 1u);
  EXPECT_FLOAT_EQ(mesh->triangles[0].clearance, 64.0f);
  ASSERT_EQ(mesh->edge_count, 1u);
  EXPECT_EQ(mesh->edges[0].navmesh.local_id, 0x801u);
  EXPECT_EQ(mesh->edges[0].triangle, 3);
  EXPECT_EQ(mesh->edges[0].edge, 1u);
  EXPECT_EQ(mesh->grid_divisor, 1u);
  EXPECT_FLOAT_EQ(mesh->grid_max[2], 16.0f);
  radicle_static_navmesh_free(mesh);
  const radicle_navmesh_covers* stat_covers = nullptr;
  ASSERT_EQ(radicle_navmesh_covers_decode(env, stat_rec, &stat_covers), RADICLE_STATUS_OK);
  EXPECT_EQ(stat_covers->cover_count, 0u);
  EXPECT_EQ(stat_covers->link_count, 0u);
  radicle_navmesh_covers_free(stat_covers);
  for (const auto id : {0x804u, 0x805u}) {
    SCOPED_TRACE(id);
    const radicle_record* object = nullptr;
    ASSERT_EQ(radicle_env_winner(env, c_key(id), &object), RADICLE_STATUS_OK);
    const radicle_static_navmesh* object_mesh = nullptr;
    ASSERT_EQ(radicle_static_navmesh_decode(env, object, &object_mesh), RADICLE_STATUS_OK);
    EXPECT_EQ(object_mesh->vertex_count, 3u);
    EXPECT_EQ(object_mesh->triangle_count, 1u);
    radicle_static_navmesh_free(object_mesh);
  }
  const radicle_record* empty_stat = nullptr;
  ASSERT_EQ(radicle_env_winner(env, c_key(0x802u), &empty_stat), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_static_navmesh_decode(env, empty_stat, &mesh), RADICLE_STATUS_NOT_FOUND);
  const radicle_record* bad_stat = nullptr;
  ASSERT_EQ(radicle_env_winner(env, c_key(0x803u), &bad_stat), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_static_navmesh_decode(env, bad_stat, &mesh), RADICLE_STATUS_PARSE_ERROR);
  const radicle_record* navcut_rec = nullptr;
  ASSERT_EQ(radicle_env_winner(env, c_key(0x840u), &navcut_rec), RADICLE_STATUS_OK);
  radicle_navcut_volume volume{};
  ASSERT_EQ(radicle_navcut_volume_decode(env, navcut_rec, &volume), RADICLE_STATUS_OK);
  EXPECT_EQ(volume.has_navc, 1);
  EXPECT_EQ(volume.has_xprm, 1);
  EXPECT_EQ(volume.is_collision_box, 1);
  EXPECT_EQ(volume.is_collision_filter, 1);
  EXPECT_FLOAT_EQ(volume.center_offset[0], 10.0f);
  EXPECT_FLOAT_EQ(volume.bounds[0], 20.0f);
  EXPECT_FLOAT_EQ(volume.bounds[1], 40.0f);
  EXPECT_FLOAT_EQ(volume.bounds[2], 20.0f);
  radicle_navcut_volume* cell_volumes = nullptr;
  std::size_t cell_volume_count = 0;
  ASSERT_EQ(radicle_env_cell_navcut_volumes(env, c_key(0x830u), &cell_volumes, &cell_volume_count), RADICLE_STATUS_OK);
  EXPECT_GE(cell_volume_count, 3u);
  radicle_free_navcut_volumes(cell_volumes);
  radicle_env_destroy(env);
}
TEST_F(WorldNavWorkshopFixture, RoomboundsAndPortalsDecodeViaCAbi) {
  write_plugin_bytes(build_full_fixture_plugin());
  const auto path_str = plugin_path_.string();
  const char* paths[] = {path_str.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);
  const radicle_record* room_rec = nullptr;
  ASSERT_EQ(radicle_env_winner(env, c_key(0x841u), &room_rec), RADICLE_STATUS_OK);
  radicle_roombound* room = nullptr;
  ASSERT_EQ(radicle_roombound_decode(env, room_rec, &room), RADICLE_STATUS_OK);
  ASSERT_NE(room, nullptr);
  EXPECT_EQ(room->has_primitive, 1);
  EXPECT_FLOAT_EQ(room->primitive_bounds[0], 256.0f);
  EXPECT_EQ(room->has_room, 1);
  EXPECT_EQ(room->room_flags, 0xC0u);
  EXPECT_EQ(room->lighting_template.local_id, 0x845u);
  EXPECT_EQ(room->image_space.local_id, 0x846u);
  ASSERT_EQ(room->linked_rooms_size, 1u);
  EXPECT_EQ(room->linked_rooms[0].local_id, 0x847u);
  EXPECT_EQ(room->has_room_group, 1);
  EXPECT_EQ(room->room_group.local_id, 0x848u);
  radicle_roombound_free(room);
  radicle_roombound_list* rooms = nullptr;
  ASSERT_EQ(radicle_env_cell_roombounds(env, c_key(0x830u), &rooms), RADICLE_STATUS_OK);
  ASSERT_NE(rooms, nullptr);
  ASSERT_EQ(rooms->count, 1u);
  EXPECT_EQ(rooms->items[0].reference.local_id, 0x841u);
  radicle_roombound_list_free(rooms);
  const radicle_record* portal_rec = nullptr;
  ASSERT_EQ(radicle_env_winner(env, c_key(0x842u), &portal_rec), RADICLE_STATUS_OK);
  radicle_portal_data* portal = nullptr;
  ASSERT_EQ(radicle_portal_decode(env, portal_rec, &portal), RADICLE_STATUS_OK);
  ASSERT_NE(portal, nullptr);
  EXPECT_EQ(portal->has_portal_rect, 1);
  EXPECT_FLOAT_EQ(portal->portal_size[0], 96.0f);
  EXPECT_FLOAT_EQ(portal->portal_size[1], 192.0f);
  ASSERT_EQ(portal->room_pair_count, 1u);
  EXPECT_EQ(portal->room_pairs[0].origin.local_id, 0x841u);
  EXPECT_EQ(portal->room_pairs[0].destination.local_id, 0x847u);
  ASSERT_EQ(portal->reflection_ref_count, 1u);
  EXPECT_EQ(portal->reflection_refs[0].reference.local_id, 0x849u);
  EXPECT_EQ(portal->reflection_refs[0].flags, 3u);
  ASSERT_EQ(portal->portal_link_count, 1u);
  EXPECT_EQ(portal->portal_links[0].reference.local_id, 0x84Au);
  EXPECT_EQ(portal->portal_links[0].flags, 5u);
  radicle_portal_free(portal);
  radicle_portal_list* portals = nullptr;
  ASSERT_EQ(radicle_env_cell_portals(env, c_key(0x830u), &portals), RADICLE_STATUS_OK);
  ASSERT_NE(portals, nullptr);
  ASSERT_EQ(portals->count, 1u);
  EXPECT_EQ(portals->items[0].reference.local_id, 0x842u);
  radicle_portal_list_free(portals);
  radicle_env_destroy(env);
}
TEST_F(WorldNavWorkshopFixture, PowerSplineWorkshopBoundsAndActivatorMetadataDecodeViaCAbi) {
  write_plugin_bytes(build_full_fixture_plugin());
  const auto path_str = plugin_path_.string();
  const char* paths[] = {path_str.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);
  const radicle_record* spline_rec = nullptr;
  ASSERT_EQ(radicle_env_winner(env, c_key(0x850u), &spline_rec), RADICLE_STATUS_OK);
  radicle_power_spline* spline = nullptr;
  ASSERT_EQ(radicle_power_spline_decode(env, spline_rec, &spline), RADICLE_STATUS_OK);
  ASSERT_NE(spline, nullptr);
  EXPECT_EQ(spline->has_spline, 1);
  EXPECT_FLOAT_EQ(spline->slack, 0.35f);
  EXPECT_FLOAT_EQ(spline->thickness, 1.5f);
  EXPECT_EQ(spline->has_wind_detached_end, 1);
  EXPECT_EQ(spline->wind_detached_end, 1);
  EXPECT_EQ(spline->has_endpoints, 1);
  EXPECT_FLOAT_EQ(spline->start_point[0], 40.0f);
  EXPECT_FLOAT_EQ(spline->end_point[0], 60.0f);
  EXPECT_EQ(spline->has_base_spline, 1);
  EXPECT_EQ(spline->base_spline.default_slices, 6u);
  EXPECT_EQ(spline->base_spline.texture.local_id, 0x811u);
  ASSERT_EQ(spline->linked_ref_count, 1u);
  EXPECT_EQ(spline->linked_refs[0].reference.local_id, 0x852u);
  ASSERT_EQ(spline->power_link_count, 1u);
  EXPECT_EQ(spline->power_links[0].ref_b.local_id, 0x853u);
  EXPECT_EQ(spline->power_links[0].ref_c.local_id, 0x854u);
  radicle_power_spline_free(spline);
  const radicle_record* workshop_rec = nullptr;
  ASSERT_EQ(radicle_env_winner(env, c_key(0x860u), &workshop_rec), RADICLE_STATUS_OK);
  radicle_workshop_bounds* bounds = nullptr;
  ASSERT_EQ(radicle_workshop_bounds_decode(env, workshop_rec, &bounds), RADICLE_STATUS_OK);
  ASSERT_NE(bounds, nullptr);
  EXPECT_EQ(bounds->location_reference.local_id, 0x865u);
  ASSERT_EQ(bounds->xpri_ref_count, 2u);
  EXPECT_EQ(bounds->xpri_refs[0].local_id, 0x862u);
  EXPECT_EQ(bounds->xpri_refs[1].local_id, 0x863u);
  EXPECT_EQ(bounds->has_linked_build_bounds, 1);
  EXPECT_EQ(bounds->linked_build_ref.local_id, 0x862u);
  EXPECT_FLOAT_EQ(bounds->linked_build_bounds[0], 1024.0f);
  EXPECT_FLOAT_EQ(bounds->linked_build_position[0], 500.0f);
  radicle_workshop_bounds_free(bounds);
  const radicle_record* acti_rec = nullptr;
  ASSERT_EQ(radicle_env_winner(env, c_key(0x820u), &acti_rec), RADICLE_STATUS_OK);
  radicle_activator_metadata* meta = nullptr;
  ASSERT_EQ(radicle_activator_metadata_decode(env, acti_rec, &meta), RADICLE_STATUS_OK);
  ASSERT_NE(meta, nullptr);
  EXPECT_EQ(meta->has_flags, 1);
  EXPECT_EQ(meta->flags, 0x0003u);
  EXPECT_EQ(meta->has_marker_color, 1);
  EXPECT_EQ(meta->marker_color.red, 255u);
  EXPECT_EQ(meta->water_type.local_id, 0x821u);
  EXPECT_EQ(meta->looping_sound.local_id, 0x822u);
  EXPECT_EQ(meta->activate_sound.local_id, 0x823u);
  EXPECT_EQ(meta->keyword.local_id, 0x824u);
  ASSERT_NE(meta->activate_text, nullptr);
  EXPECT_STREQ(meta->activate_text, "Toggle Power");
  ASSERT_NE(meta->model, nullptr);
  EXPECT_STREQ(meta->model, "Meshes\\SetDressing\\Generator.nif");
  ASSERT_EQ(meta->keyword_count, 2u);
  EXPECT_EQ(meta->keywords[0].local_id, 0x825u);
  EXPECT_EQ(meta->keywords[1].local_id, 0x826u);
  ASSERT_EQ(meta->property_count, 2u);
  EXPECT_EQ(meta->properties[0].actor_value.local_id, 0x827u);
  EXPECT_FLOAT_EQ(meta->properties[0].value, 10.0f);
  EXPECT_FLOAT_EQ(meta->properties[1].value, 2.5f);
  radicle_activator_metadata_free(meta);
  radicle_env_destroy(env);
}
}  // namespace
}  // namespace sec_test_world_nav_workshop

namespace sec_test_cell_cleanup {
namespace {
using namespace fo4::test::envnode;
using fo4::FormKey;
using fo4::forms::apply_cell_cleanup;
using fo4::forms::CleanupApplyStatus;
using fo4::forms::CleanupMode;
using fo4::forms::CleanupPlan;
using fo4::forms::CleanupPlanStatus;
using fo4::forms::CleanupReason;
using fo4::forms::DeleteStatus;
using fo4::forms::plan_cell_cleanup;
constexpr std::uint32_t k_cell = 0x810;
using Planned = std::map<FormKey, std::pair<FormKey, CleanupReason>>;
Node statics() {
  return top("STAT", {rec("STAT", 0x900, {{"EDID", zstring("Crate")}, {"MODL", zstring("Props\\Crate.nif")}}),
                      rec("STAT", 0x901, {{"EDID", zstring("CrateAlt")}, {"MODL", zstring("Props\\Crate.nif")}}),
                      rec("STAT", 0x902, {{"EDID", zstring("Barrel")}, {"MODL", zstring("Props\\Barrel.nif")}}),
                      rec("STAT", 0x903, {{"EDID", zstring("Lamp")}}), rec("STAT", 0x904, {{"EDID", zstring("LampB")}})});
}
Node placed(std::uint32_t id, std::uint32_t base, float x, float y, float z, std::uint32_t flags = 0, std::vector<Sub> extra = {}) {
  extra.push_back({"NAME", bytes_of({base})});
  extra.push_back({"DATA", floats({x, y, z, 0.0f, 0.0f, 0.0f})});
  return rec("REFR", id, std::move(extra), flags);
}
std::vector<Node> cell_nodes(std::uint32_t id, std::vector<Node> temporary, std::vector<Node> persistent = {}) {
  std::vector<Node> groups;
  if (!persistent.empty()) groups.push_back(grp(id, 8, std::move(persistent)));
  groups.push_back(grp(id, 9, std::move(temporary)));
  return {rec("CELL", id, {{"DATA", {std::byte{0x01}, std::byte{0}}}}), grp(id, 6, std::move(groups))};
}
Node cell_block(std::vector<Node> cells) {
  return top("CELL", {grp(0, 2, {grp(0, 3, std::move(cells))})});
}
std::vector<std::byte> base_plugin(std::vector<Node> temporary, std::vector<Node> persistent = {}) {
  return make_plugin({}, {statics(), cell_block(cell_nodes(k_cell, std::move(temporary), std::move(persistent)))});
}
std::vector<std::byte> patch_bytes() {
  return make_plugin({"Base.esm"}, {cell_block(cell_nodes(k_cell, {placed(0x01000813, 0x900, 500, 0, 0), placed(0x01000814, 0x900, 500, 0, 0)}))});
}
void write_patched_base(fo4::test::TempDataDir& dir) {
  dir.write("Base.esm", base_plugin({placed(0x811, 0x900, 100, 200, 0), placed(0x812, 0x900, 100, 200, 0, 0, {{"EDID", zstring("Gate")}})}), 0);
  dir.write("Patch.esp", patch_bytes(), 1);
}
fo4::env::Environment load(fo4::test::TempDataDir& dir, const std::vector<std::string>& names) {
  std::vector<std::filesystem::path> paths;
  for (const auto& name : names) paths.push_back(dir.path() / name);
  return fo4::env::Environment::load(paths);
}
std::set<FormKey> survivors(const fo4::env::Environment& env, const FormKey& cell) {
  std::set<FormKey> keys;
  for (const auto& child : env.cell_children(cell)) keys.insert(child.ref->record->form_key);
  return keys;
}
void expect_plan(const CleanupPlan& plan, const Planned& expected) {
  EXPECT_EQ(plan.status, CleanupPlanStatus::planned);
  EXPECT_EQ(plan.entries.size(), expected.size());
  Planned actual;
  for (const auto& entry : plan.entries) actual[entry.reference] = {entry.kept, entry.reason};
  EXPECT_EQ(actual, expected);
}
}  // namespace
TEST(CellCleanup, DedupeKeepsSpecialAndRemovesPlainDuplicates) {
  fo4::test::TempDataDir dir;
  dir.write("Base.esm", base_plugin({placed(0x811, 0x900, 100, 200, 0), placed(0x812, 0x900, 100, 200, 0, 0, {{"EDID", zstring("Gate")}}),
                         placed(0x813, 0x900, 100.4f, 199.6f, 0), placed(0x814, 0x900, 300, 0, 0, 0, {{"EDID", zstring("Lever")}}),
                         placed(0x815, 0x900, 300, 0, 0, 0, {{"EDID", zstring("Lever2")}}), placed(0x816, 0x900, 500, 0, 0), placed(0x817, 0x900, 500, 0, 0)}),
            0);
  const auto env = load(dir, {"Base.esm"});
  const auto plan = plan_cell_cleanup(env, FormKey::parse("000810:Base.esm"), CleanupMode::dedupe, 0, false);
  expect_plan(plan, {
      {FormKey::parse("000811:Base.esm"), {FormKey::parse("000812:Base.esm"), CleanupReason::duplicate_of_special}},
      {FormKey::parse("000813:Base.esm"), {FormKey::parse("000812:Base.esm"), CleanupReason::duplicate_of_special}},
      {FormKey::parse("000817:Base.esm"), {FormKey::parse("000816:Base.esm"), CleanupReason::duplicate}}, });
}
TEST(CellCleanup, DedupeByModelTreatsDifferentBasesWithSameModelAsDuplicates) {
  fo4::test::TempDataDir dir;
  dir.write("Base.esm", base_plugin({placed(0x821, 0x900, 100, 200, 0), placed(0x822, 0x901, 100, 200, 0), placed(0x823, 0x902, 100, 200, 0)}), 0);
  const auto env = load(dir, {"Base.esm"});
  const auto cell = FormKey::parse("000810:Base.esm");
  expect_plan(plan_cell_cleanup(env, cell, CleanupMode::dedupe, 0, false), {});
  expect_plan(plan_cell_cleanup(env, cell, CleanupMode::dedupe, 0, true),
              {{FormKey::parse("000822:Base.esm"), {FormKey::parse("000821:Base.esm"), CleanupReason::duplicate}}});
}
TEST(CellCleanup, ByModelFallsBackToEditorIdWithoutModel) {
  fo4::test::TempDataDir dir;
  dir.write("Base.esm", base_plugin({placed(0x831, 0x903, 100, 200, 0), placed(0x832, 0x904, 100, 200, 0), placed(0x833, 0x903, 100, 200, 0)}), 0);
  const auto env = load(dir, {"Base.esm"});
  expect_plan(plan_cell_cleanup(env, FormKey::parse("000810:Base.esm"), CleanupMode::dedupe, 0, true),
              {{FormKey::parse("000833:Base.esm"), {FormKey::parse("000831:Base.esm"), CleanupReason::duplicate}}});
}
TEST(CellCleanup, ExcessCapsNonPersistentReferences) {
  fo4::test::TempDataDir dir;
  dir.write("Base.esm", base_plugin({placed(0x831, 0x900, 20, 0, 0), placed(0x832, 0x900, 40, 0, 0),
                         placed(0x833, 0x900, 60, 0, 0), placed(0x834, 0x900, 80, 0, 0)},
                        {placed(0x821, 0x900, 0, 0, 0, 0x400), placed(0x822, 0x900, 10, 0, 0, 0x400)}), 0);
  const auto env = load(dir, {"Base.esm"});
  const auto cell = FormKey::parse("000810:Base.esm");
  expect_plan(plan_cell_cleanup(env, cell, CleanupMode::excess, 2, false), {{FormKey::parse("000833:Base.esm"), {FormKey{}, CleanupReason::excess}},
               {FormKey::parse("000834:Base.esm"), {FormKey{}, CleanupReason::excess}}});
  expect_plan(plan_cell_cleanup(env, cell, CleanupMode::excess, 4, false), {});
}
TEST(CellCleanup, NonPlannedCellStatusesPlanNothing) {
  fo4::test::TempDataDir dir;
  dir.write("Base.esm", make_plugin({}, {statics(), cell_block({rec("CELL", 0x820, {{"DATA", {std::byte{0x01}, std::byte{0}}}}, 0x20)})}), 0);
  const auto env = load(dir, {"Base.esm"});
  const auto missing = plan_cell_cleanup(env, FormKey::parse("000990:Base.esm"), CleanupMode::dedupe, 0, false);
  const auto deleted = plan_cell_cleanup(env, FormKey::parse("000820:Base.esm"), CleanupMode::dedupe, 0, false);
  const auto not_cell = plan_cell_cleanup(env, FormKey::parse("000900:Base.esm"), CleanupMode::dedupe, 0, false);
  EXPECT_EQ(missing.status, CleanupPlanStatus::cell_missing);
  EXPECT_EQ(deleted.status, CleanupPlanStatus::cell_deleted);
  EXPECT_EQ(not_cell.status, CleanupPlanStatus::not_a_cell);
  EXPECT_TRUE(missing.entries.empty());
  EXPECT_TRUE(deleted.entries.empty());
  EXPECT_TRUE(not_cell.entries.empty());
  auto base = env.plugin(0);
  const auto applied = apply_cell_cleanup(base, env, missing);
  EXPECT_EQ(applied.status, CleanupApplyStatus::refused);
  EXPECT_TRUE(applied.entry_status.empty());
}
TEST(CellCleanup, ApplyRefusalLeavesPatchByteIdentical) {
  fo4::test::TempDataDir dir;
  write_patched_base(dir);
  const auto env = load(dir, {"Base.esm", "Patch.esp"});
  auto patch = env.plugin(*env.find_plugin("Patch.esp"));
  const auto before = fo4::write_plugin(patch);
  CleanupPlan plan;
  plan.status = CleanupPlanStatus::planned;
  plan.cell = FormKey::parse("000810:Base.esm");
  plan.entries = {{FormKey::parse("000811:Base.esm"), {}, CleanupReason::duplicate}, {FormKey::parse("000999:Base.esm"), {}, CleanupReason::duplicate}};
  const auto applied = apply_cell_cleanup(patch, env, plan);
  EXPECT_EQ(applied.status, CleanupApplyStatus::refused);
  EXPECT_EQ(applied.entry_status, (std::vector<DeleteStatus>{DeleteStatus::marked_deleted, DeleteStatus::reference_missing}));
  EXPECT_EQ(fo4::write_plugin(patch), before);
}
TEST(CellCleanup, DryRunPlanMatchesApply) {
  fo4::test::TempDataDir dir;
  write_patched_base(dir);
  const auto env = load(dir, {"Base.esm", "Patch.esp"});
  const auto cell = FormKey::parse("000810:Base.esm");
  const auto plan = plan_cell_cleanup(env, cell, CleanupMode::dedupe, 0, false);
  expect_plan(plan, {
      {FormKey::parse("000811:Base.esm"), {FormKey::parse("000812:Base.esm"), CleanupReason::duplicate_of_special}},
      {FormKey::parse("000814:Patch.esp"), {FormKey::parse("000813:Patch.esp"), CleanupReason::duplicate}}, });
  auto patch = env.plugin(*env.find_plugin("Patch.esp"));
  const auto applied = apply_cell_cleanup(patch, env, plan);
  EXPECT_EQ(applied.status, CleanupApplyStatus::applied);
  EXPECT_EQ(applied.entry_status, (std::vector<DeleteStatus>{DeleteStatus::marked_deleted, DeleteStatus::deleted}));
  dir.write("Readback.esp", fo4::write_plugin(patch), 2);
  const auto after_env = load(dir, {"Base.esm", "Readback.esp"});
  const auto before = survivors(env, cell);
  const auto after = survivors(after_env, cell);
  EXPECT_EQ(before.size(), 4u);
  EXPECT_EQ(after, (std::set<FormKey>{FormKey::parse("000812:Base.esm"), FormKey::parse("000813:Readback.esp")}));
  EXPECT_EQ(before.size() - after.size(), plan.entries.size());
  expect_plan(plan_cell_cleanup(after_env, cell, CleanupMode::dedupe, 0, false), {});
}
}  // namespace sec_test_cell_cleanup

namespace sec_test_world_misc_records {
using fo4::test::esm::u32; using fo4::test::esm::zeros; using fo4::test::esm::Bytes; using fo4::test::esm::zstr;
namespace {
struct Sub {
  std::string_view signature;
  Bytes data;
};
Bytes rotation(int min, int max) {
  fo4::test::ByteWriter out;
  out.u16(static_cast<std::uint16_t>(min));
  out.u16(static_cast<std::uint16_t>(max));
  return out.bytes;
}
Bytes zoom(float min, float max) {
  fo4::test::ByteWriter out;
  out.f32(min);
  out.f32(max);
  return out.bytes;
}
fo4::FormKey key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Patch.esp"), fo4::LocalFormId{local}};
}
void write_record(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t form_id, const std::vector<Sub>& subrecords) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, form_id);
  for (const auto& subrecord : subrecords) {
    fo4::test::write_subrecord(out, subrecord.signature, std::span<const std::byte>{subrecord.data});
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
std::vector<std::byte> make_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 2304, 1.0f, 0u);
  write_record(out, "STAT", 3001, {{"EDID", zstr("RadicleStatic")}});
  write_record(out, "STAT", 3002, {{"EDID", zstr("RadicleStaticTwo")}});
  write_record(out, "TRNS", 3003, {{"EDID", zstr("RadicleTransform")}});
  write_record(out, "QUST", 3004, {{"EDID", zstr("RadicleQuest")}});
  write_record(out, "PKIN", 3005, {{"EDID", zstr("RadiclePackIn")}});
  write_record(out, "REFR", 3006, {{"EDID", zstr("RadicleRef")}});
  write_record(out, "REFR", 3007, {{"EDID", zstr("RadicleRefTwo")}});
  write_record(out, "QUST", 3016, {{"EDID", zstr("RadicleQuestTwo")}});
  write_record(out, "LSCR", 3010, {{"EDID", zstr("RadicleLoad")}, {"DESC", u32(1)}, {"NNAM", u32(3001)}, {"TNAM", u32(3003)}, {"ONAM", rotation(-180, 180)}, {"ZNAM", zoom(-1.0f, 1.0f)}, {"MOD2", zstr("old")}});
  write_record(out, "OVIS", 3011, {{"INDX", u32(3001)}, {"DATA", zeros(24)}});
  write_record(out, "NOCM", 3012, {{"INDX", u32(0)}, {"DATA", zeros(8)}, {"INTV", u32(0)}, {"NAM1", zstr("Model.nif")}});
  write_record(out, "DEBR", 3013, {{"EDID", zstr("RadicleDebris")}, {"DATA", zeros(33)}, {"MODT", zeros(8)}});
  write_record(out, "RFGP", 3014, {{"EDID", zstr("RadicleGroup")}, {"NNAM", zstr("old")}, {"RNAM", u32(3006)}, {"PNAM", u32(3005)}});
  write_record(out, "MESG", 3015, {{"EDID", zstr("RadicleMessage")}, {"DESC", u32(2)}, {"FULL", u32(3)}, {"INAM", u32(0)}, {"QNAM", u32(3004)}, {"DNAM", u32(1)}, {"TNAM", u32(2)}, {"SNAM", zstr("old")}, {"NNAM", u32(4)}, {"ITXT", u32(5)}});
  write_record(out, "MESG", 3017, {{"EDID", zstr("RadicleChoice")}, {"DESC", zstr("Pick one")}, {"INAM", u32(0)}, {"DNAM", u32(1)}, {"ITXT", zstr("Yes")}, {"CTDA", zeros(32)}, {"ITXT", zstr("No")}});
  write_record(out, "BOOK", 3018, {{"EDID", zstr("RadicleBook")}, {"OBND", zeros(12)}, {"DESC", zstr("<p>Page</p>")}, {"DATA", zeros(8)}, {"CNAM", zstr("A book")}});
  return out.bytes;
}
fo4::Plugin load() { return fo4::read_plugin(make_plugin(), "Patch.esp"); }
fo4::schema::ScalarFieldDescriptor scalar(std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(path);
  EXPECT_TRUE(field.has_value()) << path;
  return *field;
}
fo4::schema::FormLinkFieldDescriptor link(std::string_view path) {
  const auto field = fo4::schema::formlink_field_descriptor(path);
  EXPECT_TRUE(field.has_value()) << path;
  return *field;
}
Bytes payload(const fo4::Plugin& plugin, std::uint32_t local, std::string_view signature) {
  const auto* record = fo4::find_record(plugin, key(local));
  if (record == nullptr) return {};
  for (const auto& subrecord : record->subrecords) { if (subrecord.signature == fo4::Signature::from_string(signature)) return subrecord.data; }
  return {};
}
}  // namespace
TEST(WorldMiscRecordsSynthetic, LoadingScreenRowsWriteTheirPayloads) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3010), scalar("LSCR\\RotationMin"), 0, "-90"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3010), scalar("LSCR\\ZoomMax"), 0, "1.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key(3010), "LSCR\\CameraPath", 0, "edited"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(3010), link("LSCR\\LoadingScreenNif"), key(3002)), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 3010, "ONAM"), rotation(-90, 180));
  EXPECT_EQ(payload(reread, 3010, "ZNAM"), zoom(-1.0f, 1.5f));
  EXPECT_EQ(payload(reread, 3010, "MOD2"), zstr("edited"));
  EXPECT_EQ(payload(reread, 3010, "NNAM"), u32(3002));
  EXPECT_EQ(payload(reread, 3010, "TNAM"), u32(3003));
}
TEST(WorldMiscRecordsSynthetic, ReferenceGroupAndMessageRowsWriteTheirPayloads) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_string(plugin, key(3014), "RFGP\\Name", 0, "edited"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(3014), link("RFGP\\Reference"), key(3007)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3015), scalar("MESG\\Flags"), 0, "3"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3015), scalar("MESG\\DisplayTime"), 0, "5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key(3015), "MESG\\SWF", 0, "edited"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(3015), link("MESG\\OwnerQuest"), key(3016)), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 3014, "NNAM"), zstr("edited"));
  EXPECT_EQ(payload(reread, 3014, "RNAM"), u32(3007));
  EXPECT_EQ(payload(reread, 3014, "PNAM"), u32(3005));
  EXPECT_EQ(payload(reread, 3015, "DNAM"), u32(3));
  EXPECT_EQ(payload(reread, 3015, "TNAM"), u32(5));
  EXPECT_EQ(payload(reread, 3015, "SNAM"), zstr("edited"));
  EXPECT_EQ(payload(reread, 3015, "QNAM"), u32(3016));
  EXPECT_EQ(payload(reread, 3015, "INAM"), u32(0));
}
// Constraint: detects the message text, button text, book text or book description row writing the wrong subrecord, a button edit moving its CTDA, or a missing button being created.
TEST(WorldMiscRecordsSynthetic, MessageAndBookTextRowsWriteInPlace) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_string(plugin, key(3017), "MESG\\Description", 0, "Choose"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key(3017), "MESG\\ButtonText", 1, "Never"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key(3017), "MESG\\ButtonText", 2, "Later"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_string(plugin, key(3018), "BOOK\\BookText", 0, "<p align=\"center\">Two</p>"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key(3018), "BOOK\\Description", 0, "A tome"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 3017, "DESC"), zstr("Choose"));
  const auto* message = fo4::find_record(reread, key(3017));
  ASSERT_NE(message, nullptr);
  std::vector<std::string> order;
  for (const auto& subrecord : message->subrecords) order.push_back(subrecord.signature.to_string());
  EXPECT_EQ(order, (std::vector<std::string>{"EDID", "DESC", "INAM", "DNAM", "ITXT", "CTDA", "ITXT"}));
  EXPECT_EQ(message->subrecords[4].data, zstr("Yes"));
  EXPECT_EQ(message->subrecords[6].data, zstr("Never"));
  EXPECT_EQ(payload(reread, 3018, "DESC"), zstr("<p align=\"center\">Two</p>"));
  EXPECT_EQ(payload(reread, 3018, "CNAM"), zstr("A tome"));
}
TEST(WorldMiscRecordsSynthetic, DebrisExposesOnlyItsModelInfoRows) {
  const auto debr = fo4::Signature::from_string("DEBR");
  const auto rows = fo4::schema::scalar_fields(debr);
  EXPECT_FALSE(rows.empty());
  for (const auto& row : rows) {
    const std::string path(row.path);
    EXPECT_TRUE(path.find("DebrisModelInfo") != std::string::npos || path == "DEBR\\Percentage" || path == "DEBR\\Model") << path;
  }
  EXPECT_TRUE(fo4::schema::formlink_fields(debr).empty());
}
TEST(WorldMiscRecordsSynthetic, NavmeshObstacleIndexAndModelRowsWriteTheirPayloads) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3012), scalar("NOCM\\Index"), 0, "7"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key(3012), "NOCM\\Model", 0, "edited.nif"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3012), scalar("NOCM\\Index"), 1, "0"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 3012, "INDX"), u32(7));
  EXPECT_EQ(payload(reread, 3012, "NAM1"), zstr("edited.nif"));
  EXPECT_EQ(payload(reread, 3012, "DATA"), zeros(8));
  EXPECT_EQ(payload(reread, 3012, "INTV"), u32(0));
}
}  // namespace sec_test_world_misc_records
