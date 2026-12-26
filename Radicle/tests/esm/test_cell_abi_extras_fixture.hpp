#pragma once
#include "esm_test_helpers.hpp"
#include "env_node_fixture.hpp"
#include "fo4/c_api_cell.h"
#include "fo4/c_api_cell_edit.h"
#include "esm_cell_world_fixture.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>

namespace test_cell_abi_extras_shared {
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
using namespace fo4::test::envnode;
using fo4::test::xcll_bytes;
inline std::vector<std::byte> make_extras() {
  fo4::test::ByteWriter lod;
  lod.u32(0xC00);
  lod.f32(1.5f);
  lod.f32(-2.5f);
  lod.f32(3.5f);
  const auto cell = rec("CELL", 0x800, {{"EDID", zstring("Extras")}, {"DATA", {std::byte{0x01}, std::byte{0}}}, {"VISI", {std::byte{0x34}, std::byte{0x12}}},
                         {"PCMB", {std::byte{0x78}, std::byte{0x56}}}, {"XCLL", xcll_bytes(136)}, {"XCLR", bytes_of({0x900, 0x901})},
                         {"XPRI", bytes_of({0x910})}, {"XOWN", bytes_of({0xA00, 0, 0})}, {"XRNK", bytes_of({3})}, {"XILL", bytes_of({0xB00})},
                         {"XILW", lod.bytes}, {"XWCN", bytes_of({2})}, {"XWCU", floats({1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f})},
                         {"XWEM", zstring("water/current.dds")}, {"XCCM", bytes_of({0xD00})}, {"XCAS", bytes_of({0xE00})}, {"XCMO", bytes_of({0xF00})},
                         {"XGDR", bytes_of({0x1000})}});
  const auto short_tail = rec("CELL", 0x801, {{"XCLL", xcll_bytes(135)}});
  const auto bad_regions = rec("CELL", 0x802, {{"XCLR", {std::byte{0}, std::byte{0}}}});
  const auto world = rec("WRLD", 0x803, {{"EDID", zstring("NotACell")}});
  const auto stat = rec("STAT", 0x2100, {{"EDID", zstring("TableStat")}, {"MODL", zstring("Props\\Table.nif")}});
  const auto scol = rec("SCOL", 0x2200, {{"EDID", zstring("TableCollection")}, {"ONAM", bytes_of({0x2100})},
                         {"DATA", floats({1.0f, 2.0f, 3.0f, 0.0f, 0.0f, 0.0f, 1.0f, 4.0f, 5.0f, 6.0f, 0.0f, 0.0f, 0.0f, 1.0f})}});
  const auto merged = rec("CELL", 0x804, {{"EDID", zstring("Merged")}, {"DATA", {std::byte{0x01}, std::byte{0}}}});
  const auto merged_refs = grp(0x804, 6, {grp(0x804, 9, {rec("REFR", 0x2001, {{"NAME", bytes_of({0x2100})},
                                          {"DATA", floats({10.0f, 20.0f, 30.0f, 0.0f, 0.0f, 0.0f})}, {"XTEL", bytes_of({0x2100, 0, 0, 0, 0, 0, 0, 0})}}),
                                     rec("REFR", 0x2002, {{"NAME", bytes_of({0x2200})}, {"DATA", floats({40.0f, 50.0f, 60.0f, 0.0f, 0.0f, 0.0f})}})})});
  const auto marker = rec("STAT", 0x2300, {{"EDID", zstring("TriggerMarker")}, {"MODL", zstring("Markers\\Trigger.nif")}});
  const auto decal = rec("TXST", 0x2400, {{"EDID", zstring("ScorchDecal")}, {"TX00", zstring("Decals\\Scorch.dds")}, {"DODT", floats({64.0f, 0.0f, 32.0f})}});
  const auto field = rec("CELL", 0x810, {{"EDID", zstring("Field")}, {"FULL", zstring("Field Name")}, {"DATA", {std::byte{0}, std::byte{0}}},
                          {"XCLC", bytes_of({1, 2})}});
  const auto field_persistent = grp(0x810, 8, {rec("REFR", 0x2401, {{"NAME", bytes_of({0x2400})}, {"DATA", floats({100.0f, 200.0f, 0.0f, 0.0f, 0.0f, 0.0f})}},
                                         0x800)});
  const auto field_temporary = grp(0x810, 9, {rec("REFR", 0x2402, {{"NAME", bytes_of({0x2300})}, {"DATA", floats({300.0f, 400.0f, 0.0f, 0.0f, 0.0f, 0.0f})}}),
                                    rec("REFR", 0x2403, {{"DATA", floats({500.0f, 600.0f, 0.0f, 0.0f, 0.0f, 0.0f})}})});
  const auto field_children = grp(0x810, 6, {field_persistent, field_temporary});
  const auto world_children = grp(0x803, 1, {grp(0, 4, {grp(0, 5, {field, field_children})})});
  return make_plugin({}, {top("CELL", {grp(0, 2, {grp(0, 3, {cell, short_tail, bad_regions, merged, merged_refs})})}),
                          top("WRLD", {world, world_children}), top("STAT", {stat, marker}), top("SCOL", {scol}), top("TXST", {decal}),
                          top("LGTM", {rec("LGTM", 0x3001, {{"EDID", zstring("TestLighting")}})}),
                          top("WATR", {rec("WATR", 0x3002, {{"EDID", zstring("TestWater")}})}),
                          top("IMGS", {rec("IMGS", 0x3003, {{"EDID", zstring("TestImageSpace")}})}),
                          top("ECZN", {rec("ECZN", 0x3004, {{"EDID", zstring("TestZone")}})}),
                          top("LCTN", {rec("LCTN", 0x3005, {{"EDID", zstring("TestLocation")}})}),
                          top("ASPC", {rec("ASPC", 0x3006, {{"EDID", zstring("TestAcoustic")}})}),
                          top("MUSC", {rec("MUSC", 0x3007, {{"EDID", zstring("TestMusic")}})}),
                          top("REGN", {rec("REGN", 0x3008, {{"EDID", zstring("TestRegionA")}}), rec("REGN", 0x3009, {{"EDID", zstring("TestRegionB")}})}),
                          top("GDRY", {rec("GDRY", 0x300A, {{"EDID", zstring("TestRays")}})}),
                          top("FACT", {rec("FACT", 0x300B, {{"EDID", zstring("TestFaction")}})}),
                          top("FLST", {rec("FLST", 0x300C, {{"EDID", zstring("TestList")}})})});
}
inline std::vector<std::byte> make_patch() {
  const auto merged = rec("CELL", 0x804, {{"EDID", zstring("Merged")}, {"DATA", {std::byte{0x01}, std::byte{0}}}});
  const auto refs = grp(0x804, 6, {grp(0x804, 9, {rec("REFR", 0x2002, {{"NAME", bytes_of({0x2200})}, {"DATA", floats({70.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f})}}),
                              rec("REFR", 0x01000003, {{"NAME", bytes_of({0x2100})}, {"DATA", floats({80.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f})}})})});
  const auto world = rec("WRLD", 0x803, {{"EDID", zstring("NotACell")}});
  const auto field = rec("CELL", 0x810, {{"EDID", zstring("Field")}, {"FULL", zstring("Patch Name")}, {"DATA", {std::byte{0}, std::byte{0}}},
                          {"XCLC", bytes_of({1, 2})}});
  return make_plugin({"Extras.esp"}, {top("CELL", {grp(0, 2, {grp(0, 3, {merged, refs})})}),
                                      top("WRLD", {world, grp(0x803, 1, {grp(0, 4, {grp(0, 5, {field})})})})});
}
inline void write_file(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
  std::ofstream stream(path, std::ios::binary | std::ios::trunc);
  stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
inline std::string utf8_text(const std::filesystem::path& path) {
  const auto text = path.u8string();
  return std::string(text.begin(), text.end());
}
using PluginHandle = std::unique_ptr<radicle_plugin, void (*)(radicle_plugin*)>;
inline std::vector<std::uint8_t> patch_bytes(const radicle_plugin* patch) {
  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_plugin_write_bytes(patch, &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  std::vector<std::uint8_t> copy(bytes, bytes + size);
  radicle_free_bytes(bytes);
  return copy;
}
inline bool find_reference(const radicle_cell_view* view, std::string_view plugin, std::uint32_t local_id, radicle_cell_reference& out) {
  const auto count = radicle_cell_view_reference_count(view);
  for (size_t index = 0; index < count; ++index) {
    radicle_cell_reference reference{};
    if (radicle_cell_view_reference(view, index, &reference) != RADICLE_STATUS_OK) return false;
    if (reference.key.local_id == local_id && plugin == reference.key.plugin) {
      out = reference;
      return true;
    }
  }
  return false;
}
class CellAbiTest : public ::testing::Test {
protected:
  void SetUp() override {
    const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
    const std::string test_name = info != nullptr ? info->name() : "test";
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto salt = std::random_device{}();
    root_ = std::filesystem::temp_directory_path() / ("radicle_cell_abi_" + test_name + "_" + std::to_string(id) + "_" + std::to_string(salt));
    std::filesystem::create_directories(root_);
    write_file(root_ / "Extras.esp", make_extras());
    write_file(root_ / "Patch.esp", make_patch());
    load_env();
  }
  void TearDown() override {
    if (env_ != nullptr) radicle_env_destroy(env_);
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }
  void load_env() {
    const auto base = utf8_text(root_ / "Extras.esp");
    const auto patch = utf8_text(root_ / "Patch.esp");
    const char* raw[] = {base.c_str(), patch.c_str()};
    ASSERT_EQ(radicle_env_load(raw, 2, &env_), RADICLE_STATUS_OK) << radicle_last_error();
  }
  void open_patch(PluginHandle& handle) {
    radicle_plugin* patch = nullptr;
    ASSERT_EQ(radicle_plugin_read_file(utf8_text(root_ / "Patch.esp").c_str(), &patch), RADICLE_STATUS_OK) << radicle_last_error();
    handle.reset(patch);
  }
  void reload_env(radicle_plugin* patch) {
    radicle_env_destroy(env_);
    env_ = nullptr;
    ASSERT_EQ(radicle_plugin_write_file(patch, utf8_text(root_ / "Patch.esp").c_str()), RADICLE_STATUS_OK) << radicle_last_error();
    load_env();
  }
  const radicle_record* winner(std::uint32_t local_id) {
    const radicle_record* record = nullptr;
    EXPECT_EQ(radicle_env_winner(env_, {"Extras.esp", local_id}, &record), RADICLE_STATUS_OK) << radicle_last_error();
    return record;
  }
  std::filesystem::path root_;
  radicle_env* env_{nullptr};
};
}  // namespace test_cell_abi_extras_shared
