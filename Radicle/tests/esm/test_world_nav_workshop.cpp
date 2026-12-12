#include "fo4/c_api_cell.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_navmesh.h"
#include "fo4/c_api_records.h"
#include "fo4/environment/world_nav_workshop.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using fo4::test::ByteWriter;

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
    root_ = std::filesystem::temp_directory_path() /
            ("radicle_world_nav_workshop_" +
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
    out.write(reinterpret_cast<const char*>(writer.bytes.data()),
              static_cast<std::streamsize>(writer.bytes.size()));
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

      const auto cell_children = fo4::test::begin_group(
          out, form_id_label(0x830u), static_cast<std::int32_t>(fo4::GroupType::cell_children));
      const auto temp = fo4::test::begin_group(
          out, form_id_label(0x830u), static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children));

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
