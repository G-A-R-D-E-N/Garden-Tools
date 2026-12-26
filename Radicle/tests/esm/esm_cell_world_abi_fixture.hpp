#pragma once

#include "esm_cell_world_fixture.hpp"
#include "esm_test_helpers.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_cell_edit.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_navmesh.h"
#include "fo4/c_api_terrain.h"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <cstring>
#include <fstream>
#include <memory>
#include <string>

namespace fo4::test::cell_world_abi {

using namespace fo4::test::cell_edit;

inline radicle_form_key key_of(const char* plugin, std::uint32_t id) { return {plugin, id}; }

inline fo4::FormKey native_key(radicle_form_key key) {
  return fo4::FormKey{fo4::PluginKey::from_filename(key.plugin), fo4::LocalFormId{key.local_id}};
}

inline std::vector<std::byte> read_bytes(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  std::vector<std::byte> out(raw.size());
  std::memcpy(out.data(), raw.data(), raw.size());
  return out;
}

inline void write_bytes(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

class CellWorldAbi : public CellEditTest {
protected:
  void SetUp() override {
    CellEditTest::SetUp();
    dir_.write("Edit.esp", make_plugin({"Base.esm"}, {}), 2);
    load(dir_, "Base.esm");
  }

  void TearDown() override {
    radicle_plugin_destroy(patch_);
    radicle_env_destroy(env_);
  }

  void load(fo4::test::TempDataDir& dir, const char* master) {
    const auto master_path = (dir.path() / master).string();
    const char* paths[] = {master_path.c_str()};
    ASSERT_EQ(radicle_env_load(paths, 1, &env_), RADICLE_STATUS_OK) << radicle_last_error();
    const auto edit_path = (dir.path() / "Edit.esp").string();
    ASSERT_EQ(radicle_plugin_read_file(edit_path.c_str(), &patch_), RADICLE_STATUS_OK) << radicle_last_error();
  }

  std::vector<std::byte> patch_bytes() const {
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    EXPECT_EQ(radicle_plugin_write_bytes(patch_, &bytes, &size), RADICLE_STATUS_OK);
    std::vector<std::byte> out(size);
    if (size != 0) std::memcpy(out.data(), bytes, size);
    radicle_free_bytes(bytes);
    return out;
  }

  fo4::Plugin snapshot() const { return fo4::read_plugin(patch_bytes(), "Edit.esp"); }

  radicle_env* env_{nullptr};
  radicle_plugin* patch_{nullptr};
};

inline std::vector<std::byte> kitchen_master() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 2, 0x800, 1.0f, 0, 131);
  auto plugin = fo4::read_plugin(out.bytes, "Kitchen.esm");
  const auto cell = fo4::forms::create_interior_cell(plugin, "Kitchen");
  const auto base = fo4::create_local_record(plugin, fo4::sig_misc);
  fo4::forms::create_placed_reference(plugin, {.cell = cell, .base = base, .persistent = true});
  fo4::forms::create_placed_reference(plugin, {.cell = cell, .base = base, .persistent = false});
  return fo4::write_plugin(plugin);
}

class KitchenAbi : public CellWorldAbi {
protected:
  void SetUp() override {
    dir_.write("Kitchen.esm", kitchen_master(), 0);
    dir_.write("Edit.esp", make_plugin({"Kitchen.esm"}, {}), 1);
    load(dir_, "Kitchen.esm");
  }
};

inline std::vector<std::byte> vhgt(float offset, bool ramp) {
  fo4::test::ByteWriter out;
  out.f32(offset);
  for (std::size_t row = 0; row < 33; ++row) {
    for (std::size_t column = 0; column < 33; ++column) out.u8(ramp && column != 0 ? 1 : 0);
  }
  out.u8(0);
  out.u8(0);
  out.u8(0);
  return out.bytes;
}

inline std::vector<std::byte> world_bounds(float x, float y) {
  fo4::test::ByteWriter out;
  out.f32(x);
  out.f32(y);
  return out.bytes;
}

inline std::vector<std::byte> land_world() {
  const std::vector<Node> cells{
      rec("CELL", 0x802, {{"XCLC", bytes_of({0, 0, 0})}}),
      grp(0x802, 6, {grp(0x802, 9, {rec("LAND", 0x812, {{"VHGT", vhgt(10.0f, false)}})})}),
      rec("CELL", 0x803, {{"XCLC", bytes_of({1, 0, 0})}}),
      grp(0x803, 6, {grp(0x803, 9, {rec("LAND", 0x813, {{"VHGT", vhgt(10.0f, true)}})})})};
  return make_plugin({}, {top("WRLD", {rec("WRLD", 0x800, {{"EDID", zstr("TestWorld")}, {"NAM0", world_bounds(0.0f, 0.0f)}, {"NAM9", world_bounds(8000.0f, 4000.0f)}}),
                                      grp(0x800, 1, {grp(0, 4, {grp(0, 5, cells)})})})});
}

class HeightmapAbi : public CellWorldAbi {
protected:
  void SetUp() override {
    dir_.write("Test.esp", land_world(), 0);
    dir_.write("Edit.esp", make_plugin({"Test.esp"}, {}), 1);
    load(dir_, "Test.esp");
  }
};

}  // namespace fo4::test::cell_world_abi
