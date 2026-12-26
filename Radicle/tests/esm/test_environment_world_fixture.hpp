#pragma once
#include "esm_test_helpers.hpp"
#include "env_node_fixture.hpp"
#include "fo4/c_api_cell.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_pet_write.h"
#include "fo4/c_api_records.h"
#include "fo4/environment/world.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "esm_cell_world_fixture.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#include <variant>

namespace test_environment_world_shared {
using namespace fo4::test::envnode;
using fo4::test::xcll_bytes;
inline std::vector<std::byte> make_base() {
  const auto wrld = rec("WRLD", 0x800, {{"EDID", zstring("TestWorld")}, {"WNAM", bytes_of({0x805})}, {"PNAM", {std::byte{0x10}, std::byte{0}}},
                         {"CNAM", bytes_of({0x806})}, {"DNAM", floats({-2048.0f, 0.0f})}, {"NAM0", floats({-4096.0f, -8192.0f})},
                         {"NAM9", floats({4096.0f, 8192.0f})}, {"DATA", {std::byte{0x01}}}});
  const auto top_cell = rec("CELL", 0x801, {{"DATA", {std::byte{0x02}, std::byte{0}}}}, 0x400);
  const auto exterior = rec("CELL", 0x802, {{"EDID", zstring("Exterior12")}, {"DATA", {std::byte{0x02}}}, {"XCLC", bytes_of({1, 2, 0x3})},
                             {"LTMP", bytes_of({0x807})}, {"XCLW", floats({-100.0f})}});
  const auto interior = rec("CELL", 0x803, {{"EDID", zstring("Vault")}, {"DATA", {std::byte{0x01}, std::byte{0}}}, {"XCLL", xcll_bytes(92)}});
  return make_plugin( {}, {top("CELL", {grp(0, 2, {grp(0, 3, {interior})})}), top("WRLD", {wrld, grp(0x800, 1, {top_cell,
                 grp(0x801, 6, {grp(0x801, 8, {rec("REFR", 0x810, {{"NAME", bytes_of({0x820})}})})}), grp(0x00000000, 4, {grp(0x00000000, 5, {exterior,
                           grp(0x802, 6, {grp(0x802, 9, {rec("REFR", 0x811), rec("REFR", 0x812), rec("LAND", 0x813)})})})})})})});
}
inline std::vector<std::byte> make_patch() {
  const auto exterior = rec("CELL", 0x802, {{"DATA", {std::byte{0x02}}}, {"XCLC", bytes_of({1, 2})}});
  return make_plugin( {"Base.esm"}, {top("WRLD", {rec("WRLD", 0x800, {{"EDID", zstring("TestWorld")}}), grp(0x800, 1, {grp(0, 4, {grp(0, 5, {exterior,
                           grp(0x802, 6, {grp(0x802, 9, {rec("REFR", 0x811, {}, 0x20), rec("REFR", 0x812),
                                     rec("REFR", 0x01000900), rec("LAND", 0x813)})})})})})})});
}
class WorldEnvironmentTest : public ::testing::Test {
protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_world_" + std::to_string(id));
    std::filesystem::create_directories(root_);
    paths_ = {write("Base.esm", make_base()), write("Patch.esp", make_patch())};
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }
  std::filesystem::path write(std::string_view name, const std::vector<std::byte>& bytes) {
    const auto path = root_ / std::string(name);
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return path;
  }
  std::filesystem::path root_;
  std::vector<std::filesystem::path> paths_;
};
inline fo4::FormKey key(std::string_view text) { return fo4::FormKey::parse(text); }
class EnvironmentBorrow : public WorldEnvironmentTest {};
inline std::vector<fo4::Plugin> read_stamped(const std::vector<std::filesystem::path>& paths) {
  std::vector<fo4::Plugin> plugins;
  for (const auto& path : paths) plugins.push_back(fo4::read_plugin_file(path));
  for (std::size_t i = 1; i < plugins.size(); ++i) { fo4::stamp_master_kinds(plugins[i], std::span<const fo4::Plugin>(plugins).first(i)); }
  return plugins;
}
inline Node parented_world(std::uint32_t id, std::uint32_t parent, std::uint8_t flags, std::vector<Sub> subrecords = {}) {
  std::vector<Sub> all{{"WNAM", bytes_of({parent})}, {"PNAM", {std::byte{flags}, std::byte{0}}}};
  all.insert(all.end(), subrecords.begin(), subrecords.end());
  return rec("WRLD", id, std::move(all));
}
inline std::vector<std::byte> world_edit_bytes(std::initializer_list<float> values) {
  std::vector<std::byte> out;
  for (const auto value : values) {
    const auto* bytes = reinterpret_cast<const std::byte*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(value));
  }
  return out;
}
inline std::vector<std::byte> world_edit_id(std::uint32_t value) {
  std::vector<std::byte> out(4);
  std::memcpy(out.data(), &value, sizeof(value));
  return out;
}
inline std::vector<std::byte> world_edit_base() {
  const auto world = rec("WRLD", 0x800, {{"EDID", zstring("TestWorld")}, {"CNAM", world_edit_id(0x900)}, {"DNAM", world_edit_bytes({10.0f, 20.0f})},
                                         {"DATA", {std::byte{0x01}}}});
  const auto second = rec("WRLD", 0x902, {{"EDID", zstring("OtherWorld")}});
  const auto climate = rec("CLMT", 0x900, {{"EDID", zstring("TestClimate")}});
  const auto water = rec("WATR", 0x901, {{"EDID", zstring("TestWater")}});
  return make_plugin({}, {top("WRLD", {world, second}), top("CLMT", {climate}), top("WATR", {water})});
}
inline std::vector<std::byte> world_edit_patch() { return make_plugin({"Base.esm"}, {}); }
inline const fo4::Subrecord* world_subrecord(const fo4::Record& record, const char* signature) {
  const auto wanted = fo4::Signature::from_string(signature);
  for (const auto& sub : record.subrecords) { if (sub.signature == wanted) return &sub; }
  return nullptr;
}
inline std::vector<std::byte> world_map_payload() {
  std::vector<std::byte> out(20, std::byte{0});
  const std::int32_t usable[2] = {5, 6};
  const std::int16_t cells[4] = {-3, 4, 5, -6};
  std::memcpy(out.data(), usable, sizeof(usable));
  std::memcpy(out.data() + 8, cells, sizeof(cells));
  out[16] = std::byte{0xAB};
  out[19] = std::byte{0xCD};
  return out;
}
inline std::vector<std::byte> world_map_base() {
  const auto world = rec("WRLD", 0x800, {{"EDID", zstring("MapWorld")}, {"MNAM", world_map_payload()}, {"ONAM", world_edit_bytes({1.0f, 2.0f, 3.0f, 4.0f})},
                                         {"NAMA", world_edit_bytes({2.0f})}, {"ICON", zstring("Textures\\Map.dds")}});
  const auto music = rec("MUSC", 0x910, {{"EDID", zstring("TestMusic")}});
  const auto zone = rec("ECZN", 0x911, {{"EDID", zstring("TestZone")}});
  const auto place = rec("LCTN", 0x912, {{"EDID", zstring("TestPlace")}});
  return make_plugin({}, {top("WRLD", {world}), top("MUSC", {music}), top("ECZN", {zone}), top("LCTN", {place})});
}
// Detects: parent flags edited alone, which must keep the WNAM link instead of erasing it and refusing.
// Detects: NaN or infinite bounds, which must be refused like every other scalar instead of reaching NAM0 and NAM9.
// Detects: a WRLD already in the patch that is deleted or undecodable, which must be refused like the copy path does.
inline std::vector<std::byte> world_order_base(bool with_unranked) {
  std::vector<Sub> subs{{"EDID", zstring("OrderWorld")}, {"RNAM", bytes_of({0, 0})}, {"RNAM", bytes_of({0, 0})},
                        {"MHDT", world_edit_id(3)},      {"FULL", world_edit_id(4)}, {"WCTR", world_edit_id(5)},
                        {"XLCN", world_edit_id(6)},      {"MNAM", world_edit_id(7)}, {"ONAM", world_edit_id(8)},
                        {"NAMA", world_edit_id(9)},      {"ZNAM", world_edit_id(10)}, {"XWEM", world_edit_id(11)},
                        {"WLEV", world_edit_id(12)},     {"WLEV", world_edit_id(13)}, {"OFST", world_edit_id(14)}, {"CLSZ", world_edit_id(15)}};
  if (with_unranked) subs.insert(subs.begin() + 7, Sub{"QQQQ", world_edit_id(16)});
  return make_plugin({}, {top("WRLD", {rec("WRLD", 0x800, std::move(subs)), rec("WRLD", 0x902, {{"EDID", zstring("Parent")}})}),
                          top("CLMT", {rec("CLMT", 0x900, {})}), top("WATR", {rec("WATR", 0x901, {})}), top("LGTM", {rec("LGTM", 0x903, {})})});
}
inline std::vector<std::string> world_signatures(const fo4::Plugin& patch) {
  std::vector<std::string> out;
  const auto* record = fo4::find_record(patch, fo4::FormKey::parse("000800:Base.esm"));
  if (record == nullptr) return out;
  for (const auto& sub : record->subrecords) out.push_back(sub.signature.to_string());
  return out;
}
inline fo4::forms::WorldEdit every_world_property() {
  fo4::forms::WorldEdit edit;
  edit.parent = std::optional<fo4::FormKey>(fo4::FormKey::parse("000902:Base.esm"));
  edit.parent_flags = 0x01;
  edit.climate = std::optional<fo4::FormKey>(fo4::FormKey::parse("000900:Base.esm"));
  edit.water = std::optional<fo4::FormKey>(fo4::FormKey::parse("000901:Base.esm"));
  edit.lighting_template = std::optional<fo4::FormKey>(fo4::FormKey::parse("000903:Base.esm"));
  edit.default_land_height = 1.0f;
  edit.bounds_min = std::array<float, 2>{-1.0f, -2.0f};
  edit.bounds_max = std::array<float, 2>{1.0f, 2.0f};
  edit.flags = 0x01;
  edit.lod_water = std::optional<fo4::FormKey>(fo4::FormKey::parse("000901:Base.esm"));
  edit.lod_water_height = 3.0f;
  return edit;
}
inline fo4::test::envnode::Node map_marker(std::uint32_t id, std::string_view name) {
  return rec("REFR", id, {{"NAME", bytes_of({0x820})}, {"XMRK", {}}, {"FNAM", {std::byte{0x03}}}, {"FULL", zstring(name)},
              {"TNAM", {std::byte{12}, std::byte{0}}}});
}
inline std::vector<std::string> marker_keys(const radicle_env* env, radicle_form_key world, radicle_status expected = RADICLE_STATUS_OK) {
  const radicle_record** records = nullptr;
  size_t count = 99;
  EXPECT_EQ(radicle_env_worldspace_map_markers(env, world, &records, &count), expected);
  std::vector<std::string> keys;
  for (size_t i = 0; i < count; ++i) {
    radicle_record_info info{};
    EXPECT_EQ(radicle_record_get_info(env, records[i], &info), RADICLE_STATUS_OK);
    EXPECT_STREQ(info.signature, "REFR");
    keys.push_back(std::string(info.owner_plugin) + ":" + std::to_string(info.local_id));
  }
  radicle_free_record_array(records);
  return keys;
}
// Constraint: detects a worldspace marker scan that reads only the persistent cell, keeps a deleted or XMRK-less override, mixes worldspaces, or lists plain references.
// Constraint: detects a WRLD map-data row that drifts from xEdit wbWorldMapData and wbWorldMapOffset, which would give the Pip-Boy a wrong map frame.
}  // namespace test_environment_world_shared
