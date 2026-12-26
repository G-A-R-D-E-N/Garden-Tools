#include "esm_test_helpers.hpp"
#include "env_node_fixture.hpp"
#include "fo4/c_api_cell.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_vegetation.h"
#include "fo4/environment/region.hpp"
#include "fo4/environment/world.hpp"
#include "temp_data_dir.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <tuple>

namespace sec_test_vegetation_edit {
using fo4::test::esm::Bytes;
namespace {
using Sub = std::pair<std::string, Bytes>;
struct Rec { std::string signature; std::uint32_t id; std::vector<Sub> subs; };
struct Case { std::string path; std::uint32_t id; std::string value; std::function<void(const fo4::env::Environment&, const fo4::env::RecordRef&)> check; };
constexpr std::uint32_t k_gras = 0x800, k_tree = 0x801, k_flor = 0x802;
constexpr std::uint8_t k_sentinel = 0xA5;
Bytes grass_data() {
  fo4::test::ByteWriter b;
  b.u8(0xFE); b.u8(4); b.u8(90); b.u8(k_sentinel); b.u16(500); b.u8(k_sentinel); b.u8(k_sentinel); b.u32(3);
  b.f32(32); b.f32(0.2f); b.f32(0.5f); b.f32(10); b.u8(0x81);
  for (int i = 0; i < 7; ++i) b.u8(k_sentinel);
  return b.bytes;
}
Bytes tree_cnam() {
  fo4::test::ByteWriter b;
  for (int i = 1; i <= 12; ++i) b.f32(static_cast<float>(i));
  return b.bytes;
}
Bytes sized(std::size_t size, std::uint8_t fill = 1) { return Bytes(size, std::byte{fill}); }
Bytes seasons() { return {std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}}; }
std::vector<Rec> defaults() {
  const Sub unknown{"XUNK", sized(9, k_sentinel)};
  return {{"GRAS", k_gras, {{"EDID", {std::byte{'g'}, std::byte{0}}}, {"DATA", grass_data()}, unknown}},
          {"TREE", k_tree, {{"CNAM", tree_cnam()}, {"PFPC", seasons()}, unknown}},
          {"FLOR", k_flor, {{"FNAM", {std::byte{0x34}, std::byte{0x80}}}, {"PFPC", seasons()}, unknown}}};
}
Rec& rec(std::vector<Rec>& records, std::uint32_t id) {
  return *std::find_if(records.begin(), records.end(), [&](const Rec& r) { return r.id == id; });
}
Sub& sub(std::vector<Rec>& records, std::uint32_t id, const std::string& tag) {
  auto& subs = rec(records, id).subs;
  return *std::find_if(subs.begin(), subs.end(), [&](const Sub& s) { return s.first == tag; });
}
void drop(std::vector<Rec>& records, std::uint32_t id, const std::string& tag) {
  auto& subs = rec(records, id).subs;
  subs.erase(std::find_if(subs.begin(), subs.end(), [&](const Sub& s) { return s.first == tag; }));
}
void duplicate(std::vector<Rec>& records, std::uint32_t id, const std::string& tag) { rec(records, id).subs.push_back(sub(records, id, tag)); }
class VegetationEdit : public testing::Test {
protected:
  void SetUp() override {
    root = std::filesystem::temp_directory_path() / ("radicle_vegetation_edit_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    path = root / "Vegetation.esm";
  }
  void TearDown() override { std::error_code error; std::filesystem::remove_all(root, error); }
  void write(const std::vector<Rec>& records) {
    fo4::test::ByteWriter out;
    const auto h = fo4::test::begin_record(out, "TES4", 1, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1); hedr.u32(static_cast<std::uint32_t>(records.size())); hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, h);
    for (const auto& record : records) {
      const auto group = fo4::test::begin_group(out, record.signature, 0);
      const auto rec = fo4::test::begin_record(out, record.signature, 0, record.id, 131);
      for (const auto& [tag, bytes] : record.subs) fo4::test::write_subrecord(out, tag, bytes);
      fo4::test::end_record(out, rec); fo4::test::end_group(out, group);
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  }
  fo4::env::Environment load() { const std::filesystem::path paths[] = {path}; return fo4::env::Environment::load(paths); }
  static fo4::FormKey key(std::uint32_t id) { return {fo4::PluginKey::from_filename("Vegetation.esm"), fo4::LocalFormId{id}}; }
  static const fo4::env::RecordRef& record(const fo4::env::Environment& env, std::uint32_t id) { return *env.winner(key(id)); }
  static std::vector<Case> cases() {
    std::vector<Case> out;
    const auto grass = [&](const char* name, const char* value, std::function<void(const fo4::env::GrassData&)> check) {
      out.push_back({std::string("GRAS\\") + name, k_gras, value, [check](const auto& env, const auto& ref) {
        const auto data = fo4::env::decode_grass(env, ref);
        ASSERT_TRUE(data);
        check(*data);
      }});
    };
    grass("Density", "17", [](const auto& g) { EXPECT_EQ(g.density, 17); });
    grass("MinSlope", "18", [](const auto& g) { EXPECT_EQ(g.min_slope, 18); });
    grass("MaxSlope", "19", [](const auto& g) { EXPECT_EQ(g.max_slope, 19); });
    grass("UnitsFromWater", "65535", [](const auto& g) { EXPECT_EQ(g.units_from_water, 65535); });
    grass("UnitsFromWaterType", "4294967295", [](const auto& g) { EXPECT_EQ(g.water_type, 4294967295u); });
    grass("PositionRange", "-1e10", [](const auto& g) { EXPECT_FLOAT_EQ(g.position_range, -1e10f); });
    grass("HeightRange", "3.25", [](const auto& g) { EXPECT_FLOAT_EQ(g.height_range, 3.25f); });
    grass("ColorRange", "0.75", [](const auto& g) { EXPECT_FLOAT_EQ(g.color_range, 0.75f); });
    grass("WavePeriod", "99.5", [](const auto& g) { EXPECT_FLOAT_EQ(g.wave_period, 99.5f); });
    grass("Flags", "255", [](const auto& g) { EXPECT_EQ(g.flags, 255); });
    const char* wind[] = {"TrunkFlexibility", "BranchFlexibility", "TrunkAmplitude", "FrontAmplitude", "BackAmplitude", "SideAmplitude",
                          "FrontFrequency", "BackFrequency", "SideFrequency", "LeafFlexibility", "LeafAmplitude", "LeafFrequency"};
    for (std::size_t i = 0; i < 12; ++i) {
      out.push_back({std::string("TREE\\") + wind[i], k_tree, std::to_string(100 + i), [i](const auto& env, const auto& ref) {
        const auto data = fo4::env::decode_tree(env, ref);
        ASSERT_TRUE(data.wind);
        for (std::size_t j = 0; j < 12; ++j) { EXPECT_FLOAT_EQ((*data.wind)[j], j == i ? static_cast<float>(100 + i) : static_cast<float>(j + 1)); }
      }});
    }
    const char* season[] = {"Spring", "Summer", "Fall", "Winter"};
    for (std::size_t i = 0; i < 4; ++i) {
      const auto check = [i](const std::array<std::uint8_t, 4>& values) {
        for (std::size_t j = 0; j < 4; ++j) { EXPECT_EQ(values[j], j == i ? 200 + i : j + 1); }
      };
      out.push_back({std::string("TREE\\") + season[i], k_tree, std::to_string(200 + i), [check](const auto& env, const auto& ref) {
        const auto data = fo4::env::decode_tree(env, ref);
        ASSERT_TRUE(data.harvest.seasons);
        check(*data.harvest.seasons);
      }});
      out.push_back({std::string("FLOR\\") + season[i], k_flor, std::to_string(200 + i), [check](const auto& env, const auto& ref) {
        const auto data = fo4::env::decode_flora(env, ref);
        ASSERT_TRUE(data.harvest.seasons);
        check(*data.harvest.seasons);
      }});
    }
    out.push_back({"FLOR\\Flags", k_flor, "65535", [](const auto& env, const auto& ref) {
      EXPECT_EQ(fo4::env::decode_flora(env, ref).flags, 0xFFFF);
    }});
    return out;
  }
  std::filesystem::path root, path;
};
const fo4::Record& stored(const fo4::Plugin& plugin, std::uint32_t id) {
  const auto* found = fo4::find_record(plugin, {fo4::PluginKey::from_filename("Vegetation.esm"), fo4::LocalFormId{id}});
  EXPECT_NE(found, nullptr);
  return *found;
}
TEST_F(VegetationEdit, EveryPathChangesOnlyItsFieldBytes) {
  const auto all = cases();
  ASSERT_EQ(all.size(), 10u + 12u + 8u + 1u);
  for (const auto& c : all) {
    SCOPED_TRACE(c.path);
    write(defaults());
    auto plugin = fo4::read_plugin_file(path);
    const auto before_bytes = fo4::write_plugin(plugin);
    const auto before = stored(plugin, c.id);
    const auto field = fo4::schema::scalar_field_descriptor(c.path);
    ASSERT_TRUE(field);
    const auto width = fo4::schema::scalar_storage_size(field->scalar.storage);
    ASSERT_EQ(fo4::set_record_scalar(plugin, key(c.id), *field, c.value), fo4::ScalarMutationStatus::updated);
    const auto& after = stored(plugin, c.id);
    ASSERT_EQ(after.subrecords.size(), before.subrecords.size());
    for (std::size_t i = 0; i < before.subrecords.size(); ++i) {
      ASSERT_EQ(after.subrecords[i].signature, before.subrecords[i].signature);
      ASSERT_EQ(after.subrecords[i].data.size(), before.subrecords[i].data.size());
      for (std::size_t b = 0; b < before.subrecords[i].data.size(); ++b) {
        const bool inside = before.subrecords[i].signature == field->scalar.subrecord && b >= field->scalar.offset && b < field->scalar.offset + width;
        if (!inside) { EXPECT_EQ(after.subrecords[i].data[b], before.subrecords[i].data[b]) << "byte " << b; }
      }
    }
    fo4::write_plugin_file(plugin, path);
    const auto after_bytes = fo4::write_plugin(fo4::read_plugin_file(path));
    ASSERT_EQ(after_bytes.size(), before_bytes.size());
    std::size_t changed = 0;
    for (std::size_t i = 0; i < before_bytes.size(); ++i) { changed += before_bytes[i] != after_bytes[i]; }
    EXPECT_GE(changed, 1u);
    EXPECT_LE(changed, width);
    const auto env = load();
    c.check(env, record(env, c.id));
  }
}
TEST_F(VegetationEdit, UnchangedValueLeavesTheWholeFileIdentical) {
  for (const auto& c : cases()) {
    SCOPED_TRACE(c.path);
    write(defaults());
    auto plugin = fo4::read_plugin_file(path);
    const auto before = fo4::write_plugin(plugin);
    const auto field = fo4::schema::scalar_field_descriptor(c.path);
    ASSERT_TRUE(field);
    const auto& data = std::find_if(stored(plugin, c.id).subrecords.begin(), stored(plugin, c.id).subrecords.end(),
        [&](const fo4::Subrecord& s) { return s.signature == field->scalar.subrecord; })->data;
    const auto current = fo4::schema::decode_scalar(fo4::schema::scalar_field_bytes(data, field->scalar), field->scalar);
    EXPECT_EQ(fo4::set_record_scalar(plugin, key(c.id), *field, current), fo4::ScalarMutationStatus::unchanged);
    EXPECT_EQ(fo4::write_plugin(plugin), before);
  }
}
TEST_F(VegetationEdit, ShortGrassDataExposesOnlyItsPrefix) {
  for (const std::size_t size : {0u, 3u, 4u, 5u, 12u, 28u, 29u}) {
    SCOPED_TRACE(size);
    auto records = defaults();
    sub(records, k_gras, "DATA").second.resize(size);
    write(records);
    auto plugin = fo4::read_plugin_file(path);
    for (const auto& field : fo4::schema::scalar_fields(fo4::Signature::from_string("GRAS"))) {
      const auto before = fo4::write_plugin(plugin);
      if (field.scalar.offset + fo4::schema::scalar_storage_size(field.scalar.storage) > size) {
        EXPECT_EQ(fo4::set_record_scalar(plugin, key(k_gras), field, "1"), fo4::ScalarMutationStatus::subrecord_missing) << field.path;
        EXPECT_EQ(fo4::write_plugin(plugin), before);
      }
    }
  }
}
TEST_F(VegetationEdit, RefusesUnknownLayoutsAndBadValuesBeforeAnyByteChanges) {
  const auto refuse = [&](const std::vector<Rec>& records, std::uint32_t id, const char* path_name, const char* value) {
    write(records);
    auto plugin = fo4::read_plugin_file(path);
    const auto before = fo4::write_plugin(plugin);
    const auto field = fo4::schema::scalar_field_descriptor(path_name);
    ASSERT_TRUE(field);
    EXPECT_THROW(fo4::set_record_scalar(plugin, key(id), *field, value), fo4::schema::ScalarError) << path_name << '=' << value;
    EXPECT_EQ(fo4::write_plugin(plugin), before);
  };
  const auto absent = [&](const std::vector<Rec>& records, std::uint32_t id, const char* path_name) {
    write(records);
    auto plugin = fo4::read_plugin_file(path);
    const auto before = fo4::write_plugin(plugin);
    const auto field = fo4::schema::scalar_field_descriptor(path_name);
    ASSERT_TRUE(field);
    EXPECT_EQ(fo4::set_record_scalar(plugin, key(id), *field, "9"), fo4::ScalarMutationStatus::subrecord_missing) << path_name;
    EXPECT_EQ(fo4::write_plugin(plugin), before);
  };
  for (const std::size_t size : {44u, 52u}) {
    auto records = defaults();
    sub(records, k_tree, "CNAM").second = sized(size, 0);
    absent(records, k_tree, "TREE\\TrunkFlexibility");
    absent(records, k_tree, "TREE\\LeafFrequency");
  }
  for (const std::size_t size : {3u, 5u}) {
    auto records = defaults();
    sub(records, k_tree, "PFPC").second = sized(size);
    sub(records, k_flor, "PFPC").second = sized(size);
    absent(records, k_tree, "TREE\\Spring");
    absent(records, k_flor, "FLOR\\Winter");
  }
  for (const std::size_t size : {1u, 3u}) {
    auto records = defaults();
    sub(records, k_flor, "FNAM").second = sized(size);
    absent(records, k_flor, "FLOR\\Flags");
  }
  for (const auto& [id, tag, path_name] : {std::tuple{k_gras, "DATA", "GRAS\\Density"}, std::tuple{k_tree, "CNAM", "TREE\\TrunkAmplitude"},
                                           std::tuple{k_tree, "PFPC", "TREE\\Fall"}, std::tuple{k_flor, "FNAM", "FLOR\\Flags"},
                                           std::tuple{k_flor, "PFPC", "FLOR\\Fall"}}) {
    auto records = defaults();
    duplicate(records, id, tag);
    refuse(records, id, path_name, "1");
  }
  const auto records = defaults();
  refuse(records, k_tree, "GRAS\\Density", "1");
  refuse(records, k_gras, "TREE\\Spring", "1");
  refuse(records, k_flor, "TREE\\Spring", "1");
  for (const char* value : {"256", "-1", "abc", "", "1.5", "1e2"}) { refuse(records, k_gras, "GRAS\\Density", value); }
  refuse(records, k_gras, "GRAS\\UnitsFromWater", "65536");
  refuse(records, k_gras, "GRAS\\UnitsFromWaterType", "4294967296");
  refuse(records, k_gras, "GRAS\\Flags", "256");
  refuse(records, k_tree, "TREE\\Winter", "256");
  refuse(records, k_flor, "FLOR\\Flags", "65536");
  for (const char* value : {"nan", "inf", "-inf", "abc", "", "1e39", "-1e39"}) {
    refuse(records, k_gras, "GRAS\\PositionRange", value);
    refuse(records, k_tree, "TREE\\SideFrequency", value);
  }
}
TEST(VegetationEditSchema, PayloadSizeMismatchReadsAsAbsentWithoutThrowing) {
  const auto field = fo4::schema::scalar_field_descriptor("TREE\\Spring");
  ASSERT_TRUE(field);
  for (const std::size_t size : {0u, 3u, 5u}) {
    const Bytes payload(size);
    EXPECT_TRUE(fo4::schema::scalar_field_bytes(payload, field->scalar).empty()) << size;
  }
  const Bytes exact(4);
  EXPECT_EQ(fo4::schema::scalar_field_bytes(exact, field->scalar).size(), 1u);
}
TEST_F(VegetationEdit, MissingRecordAndSubrecordAreReportedWithoutInsertion) {
  auto records = defaults();
  drop(records, k_gras, "DATA");
  drop(records, k_tree, "CNAM");
  drop(records, k_tree, "PFPC");
  drop(records, k_flor, "FNAM");
  drop(records, k_flor, "PFPC");
  write(records);
  auto plugin = fo4::read_plugin_file(path);
  const auto before = fo4::write_plugin(plugin);
  const std::pair<std::uint32_t, const char*> targets[] = {{k_gras, "GRAS\\Density"}, {k_tree, "TREE\\TrunkFlexibility"}, {k_tree, "TREE\\Spring"},
                                                           {k_flor, "FLOR\\Flags"}, {k_flor, "FLOR\\Spring"}};
  for (const auto& [id, path_name] : targets) {
    EXPECT_EQ(fo4::set_record_scalar(plugin, key(id), *fo4::schema::scalar_field_descriptor(path_name), "1"),
              fo4::ScalarMutationStatus::subrecord_missing) << path_name;
  }
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(0x999), *fo4::schema::scalar_field_descriptor("GRAS\\Density"), "1"), fo4::ScalarMutationStatus::record_missing);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST_F(VegetationEdit, CompressedRecordEditRoundTrips) {
  write(defaults());
  auto seed = fo4::read_plugin_file(path);
  for (auto& group : seed.groups) {
    auto& target = std::get<fo4::Record>(group.children.front());
    target.compressed = true;
    target.header.flags = fo4::RecordFlags{target.header.flags.value() | fo4::RecordFlags::compressed};
    target.original_range.clear();
  }
  seed.original_range.clear();
  fo4::write_plugin_file(seed, path);
  auto plugin = fo4::read_plugin_file(path);
  const auto before = fo4::write_plugin(plugin);
  ASSERT_EQ(fo4::set_record_scalar(plugin, key(k_tree), *fo4::schema::scalar_field_descriptor("TREE\\Summer"), "2"), fo4::ScalarMutationStatus::unchanged);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
  ASSERT_EQ(fo4::set_record_scalar(plugin, key(k_tree), *fo4::schema::scalar_field_descriptor("TREE\\Summer"), "77"), fo4::ScalarMutationStatus::updated);
  ASSERT_EQ(fo4::set_record_scalar(plugin, key(k_gras), *fo4::schema::scalar_field_descriptor("GRAS\\WavePeriod"), "12.5"), fo4::ScalarMutationStatus::updated);
  fo4::write_plugin_file(plugin, path);
  const auto env = load();
  EXPECT_TRUE(record(env, k_tree).record->compressed);
  EXPECT_TRUE(record(env, k_gras).record->compressed);
  const auto tree = fo4::env::decode_tree(env, record(env, k_tree));
  ASSERT_TRUE(tree.harvest.seasons);
  EXPECT_EQ(*tree.harvest.seasons, (std::array<std::uint8_t, 4>{1, 77, 3, 4}));
  ASSERT_TRUE(tree.wind);
  EXPECT_FLOAT_EQ((*tree.wind)[11], 12.f);
  const auto grass = fo4::env::decode_grass(env, record(env, k_gras));
  ASSERT_TRUE(grass);
  EXPECT_FLOAT_EQ(grass->wave_period, 12.5f);
  const auto& subs = record(env, k_gras).record->subrecords;
  const auto data = std::find_if(subs.begin(), subs.end(), [](const fo4::Subrecord& s) { return s.signature == fo4::Signature::from_string("DATA"); });
  ASSERT_NE(data, subs.end());
  auto expected = grass_data();
  const float wave = 12.5f;
  std::memcpy(expected.data() + 24, &wave, 4);
  EXPECT_EQ(data->data, expected);
}
TEST_F(VegetationEdit, CAbiMapsStatusesAndSavesRequestedValues) {
  write(defaults());
  const auto name = path.string();
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(name.c_str(), &plugin), RADICLE_STATUS_OK);
  const radicle_form_key gras{"Vegetation.esm", k_gras}, tree{"Vegetation.esm", k_tree}, flor{"Vegetation.esm", k_flor};
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(nullptr, gras, "GRAS\\Density", 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, {nullptr, k_gras}, "GRAS\\Density", 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, gras, nullptr, 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, gras, "GRAS\\Density", 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, gras, "GRAS\\Nope", 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, tree, "GRAS\\Density", 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, gras, "GRAS\\Density", 0, "256"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, gras, "GRAS\\PositionRange", 0, "nan"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, gras, "GRAS\\Density", 0, "abc"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, {"Vegetation.esm", 0x999}, "GRAS\\Density", 0, "1"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_STREQ(radicle_last_error(), "plugin has no such record");
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, gras, "GRAS\\Density", 0, "254"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_record_scalar_at(plugin, gras, "GRAS\\Density", 0, "21"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_record_scalar_at(plugin, gras, "GRAS\\UnitsFromWaterType", 0, "6"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_record_scalar_at(plugin, tree, "TREE\\LeafFrequency", 0, "-3.5"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_record_scalar_at(plugin, tree, "TREE\\Winter", 0, "250"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_record_scalar_at(plugin, flor, "FLOR\\Flags", 0, "513"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_record_scalar_at(plugin, flor, "FLOR\\Spring", 0, "9"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_write_file(plugin, name.c_str()), RADICLE_STATUS_OK);
  radicle_plugin_destroy(plugin);
  const char* paths[] = {name.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);
  const radicle_record* handle = nullptr;
  ASSERT_EQ(radicle_env_winner(env, gras, &handle), RADICLE_STATUS_OK);
  radicle_grass_info grass{};
  ASSERT_EQ(radicle_grass_get_info(env, handle, &grass), RADICLE_STATUS_OK);
  EXPECT_EQ(grass.density, 21);
  EXPECT_EQ(grass.water_type, 6u);
  EXPECT_EQ(grass.units_from_water, 500);
  ASSERT_EQ(radicle_env_winner(env, tree, &handle), RADICLE_STATUS_OK);
  radicle_tree_info tree_info{};
  ASSERT_EQ(radicle_tree_get_info(env, handle, &tree_info), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(tree_info.wind[11], -3.5f);
  EXPECT_EQ(tree_info.harvest.seasons[3], 250);
  EXPECT_EQ(tree_info.harvest.seasons[0], 1);
  ASSERT_EQ(radicle_env_winner(env, flor, &handle), RADICLE_STATUS_OK);
  radicle_flora_info flora{};
  ASSERT_EQ(radicle_flora_get_info(env, handle, &flora), RADICLE_STATUS_OK);
  EXPECT_EQ(flora.flags, 513);
  EXPECT_EQ(flora.harvest.seasons[0], 9);
  radicle_env_destroy(env);
  auto missing = defaults();
  drop(missing, k_gras, "DATA");
  sub(missing, k_tree, "CNAM").second = sized(44);
  duplicate(missing, k_flor, "FNAM");
  write(missing);
  ASSERT_EQ(radicle_plugin_read_file(name.c_str(), &plugin), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, gras, "GRAS\\Density", 0, "1"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_STREQ(radicle_last_error(), "record has no such field occurrence, or the field is outside its supported payload layout");
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, tree, "TREE\\TrunkFlexibility", 0, "1"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, flor, "FLOR\\Flags", 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_plugin_destroy(plugin);
}
}
}  // namespace sec_test_vegetation_edit

namespace sec_test_environment_region {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes;
namespace {
using fo4::test::envnode::bytes_of;
using fo4::test::envnode::floats;
using fo4::test::envnode::rec;
using fo4::test::envnode::top;
Bytes text_bytes(std::string_view text) {
  Bytes bytes;
  for (const char ch : text) bytes.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  bytes.push_back(std::byte{0});
  return bytes;
}
Bytes rdat_bytes(std::uint32_t type, std::uint8_t override_value, std::uint8_t priority) {
  ByteWriter out;
  out.u32(type);
  out.u8(override_value);
  out.u8(priority);
  out.u8(0);
  out.u8(0);
  return out.bytes;
}
void write_header(ByteWriter& out) {
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 2, 0x900, 1.0f, 0);
}
void write_grouped_record(ByteWriter& out, std::string_view signature, std::uint32_t local_id, std::initializer_list<std::pair<std::string_view, Bytes>> subs) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, 0x02000000u | local_id);
  for (const auto& sub : subs) fo4::test::write_subrecord(out, sub.first, sub.second);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
Bytes point_bytes(std::initializer_list<float> values) {
  ByteWriter out;
  for (const auto value : values) out.f32(value);
  return out.bytes;
}
Bytes rdot_bytes() {
  ByteWriter out;
  out.u32(0x02000D40);
  out.u16(3);
  out.u16(0);
  out.f32(0.25f);
  out.u8(1);
  out.u8(2);
  out.u8(3);
  out.u8(0x81);
  out.u16(7);
  out.u16(9);
  out.f32(-10.0f);
  out.f32(20.0f);
  out.f32(0.5f);
  out.f32(0.75f);
  out.f32(1.25f);
  out.u16(11);
  out.u16(12);
  out.u16(13);
  out.u16(0);
  out.u32(0);
  return out.bytes;
}
Bytes rdwt_bytes() {
  ByteWriter out;
  out.u32(0x02000D50);
  out.u32(100);
  out.u32(0x02000D51);
  out.u32(0x02000D52);
  out.u32(0);
  out.u32(0);
  return out.bytes;
}
Bytes rdgs_bytes(std::uint32_t object) {
  ByteWriter out;
  out.u32(object);
  out.u32(0);
  return out.bytes;
}
Bytes rdsa_bytes() {
  ByteWriter out;
  out.u32(0x02000D70);
  out.u32(3);
  out.f32(0.5f);
  return out.bytes;
}
Bytes typed_region_plugin() {
  ByteWriter out;
  write_header(out);
  write_grouped_record( out, "REGN", 0x0D10, {{"EDID", text_bytes("TypedRegion")},
       {"RCLR", Bytes{std::byte{0x11}, std::byte{0x22}, std::byte{0x33}, std::byte{0x00}}}, {"WNAM", u32_bytes(0x00000D20)}, {"RPLI", u32_bytes(80)},
       {"RPLD", point_bytes({1.5f, -2.5f, 3.5f, 4.5f})}, {"RPLI", u32_bytes(120)}, {"RPLD", point_bytes({6.5f, 7.5f})}, {"RDAT", rdat_bytes(3, 1, 40)},
       {"RDWT", rdwt_bytes()}, {"RDAT", rdat_bytes(2, 0, 50)}, {"RDOT", rdot_bytes()}, {"RDAT", rdat_bytes(6, 0, 60)}, {"RDGS", rdgs_bytes(0x02000D60)},
       {"RDAT", rdat_bytes(7, 1, 70)}, {"RDMO", u32_bytes(0x02000D21)}, {"RDSA", rdsa_bytes()}, {"RDAT", rdat_bytes(4, 0, 80)},
       {"RDMP", text_bytes("Map Name")}, {"RDAT", rdat_bytes(5, 0, 90)}});
  return out.bytes;
}
TEST(RegionEnvironmentTest, DecodesTypedRegionAreasEntriesAndPayloads) {
  fo4::test::TempDataDir dir;
  dir.write("Regions.esp", typed_region_plugin(), 0);
  const std::vector<std::filesystem::path> ordered{dir.path() / "Regions.esp"};
  const auto env = fo4::env::Environment::load(ordered);
  const auto* ref = env.winner(fo4::FormKey::parse("000D10:Regions.esp"));
  ASSERT_NE(ref, nullptr);
  const auto region = fo4::env::decode_region(env, *ref);
  ASSERT_TRUE(region.map_color.has_value());
  EXPECT_EQ(region.map_color->red, 0x11);
  EXPECT_EQ(region.map_color->green, 0x22);
  EXPECT_EQ(region.map_color->blue, 0x33);
  EXPECT_EQ(region.worldspace, fo4::FormKey::parse("000D20:Fallout4.esm"));
  ASSERT_EQ(region.areas.size(), 2u);
  EXPECT_EQ(region.areas[0].edge_falloff, 80u);
  ASSERT_EQ(region.areas[0].points.size(), 2u);
  EXPECT_EQ(region.areas[0].points[0].x, 1.5f);
  EXPECT_EQ(region.areas[0].points[0].y, -2.5f);
  EXPECT_EQ(region.areas[0].points[1].x, 3.5f);
  EXPECT_EQ(region.areas[0].points[1].y, 4.5f);
  EXPECT_EQ(region.areas[1].edge_falloff, 120u);
  ASSERT_EQ(region.areas[1].points.size(), 1u);
  EXPECT_EQ(region.areas[1].points[0].x, 6.5f);
  ASSERT_EQ(region.entries.size(), 6u);
  EXPECT_EQ(region.entries[0].type, 3u);
  EXPECT_EQ(region.entries[0].override_value, 1);
  EXPECT_EQ(region.entries[0].priority, 40);
  ASSERT_EQ(region.entries[0].weathers.size(), 2u);
  EXPECT_EQ(region.entries[0].weathers[0].weather, fo4::FormKey::parse("000D50:Regions.esp"));
  EXPECT_EQ(region.entries[0].weathers[0].chance, 100u);
  EXPECT_EQ(region.entries[0].weathers[0].global, fo4::FormKey::parse("000D51:Regions.esp"));
  EXPECT_EQ(region.entries[0].weathers[1].weather, fo4::FormKey::parse("000D52:Regions.esp"));
  EXPECT_EQ(region.entries[0].weathers[1].chance, 0u);
  EXPECT_FALSE(region.entries[0].weathers[1].global.has_value());
  ASSERT_EQ(region.entries[1].objects.size(), 1u);
  const auto& object = region.entries[1].objects[0];
  EXPECT_EQ(object.object, fo4::FormKey::parse("000D40:Regions.esp"));
  EXPECT_EQ(object.parent_index, 3);
  EXPECT_EQ(object.density, 0.25f);
  EXPECT_EQ(object.clustering, 1);
  EXPECT_EQ(object.min_slope, 2);
  EXPECT_EQ(object.max_slope, 3);
  EXPECT_EQ(object.flags, 0x81);
  EXPECT_EQ(object.radius_with_parent, 7);
  EXPECT_EQ(object.radius, 9);
  EXPECT_EQ(object.min_height, -10.0f);
  EXPECT_EQ(object.max_height, 20.0f);
  EXPECT_EQ(object.sink, 0.5f);
  EXPECT_EQ(object.sink_variance, 0.75f);
  EXPECT_EQ(object.size_variance, 1.25f);
  EXPECT_EQ(object.angle_variance[0], 11);
  EXPECT_EQ(object.angle_variance[1], 12);
  EXPECT_EQ(object.angle_variance[2], 13);
  ASSERT_EQ(region.entries[2].grasses.size(), 1u);
  EXPECT_EQ(region.entries[2].grasses[0], fo4::FormKey::parse("000D60:Regions.esp"));
  ASSERT_EQ(region.entries[3].sounds.size(), 1u);
  EXPECT_EQ(region.entries[3].sounds[0].sound, fo4::FormKey::parse("000D70:Regions.esp"));
  EXPECT_EQ(region.entries[3].sounds[0].flags, 3u);
  EXPECT_EQ(region.entries[3].sounds[0].chance, 0.5f);
  EXPECT_EQ(region.entries[3].music, fo4::FormKey::parse("000D21:Regions.esp"));
  EXPECT_EQ(region.entries[4].type, 4u);
  EXPECT_EQ(region.entries[4].map_name.kind, fo4::env::NameKind::inline_text);
  EXPECT_EQ(region.entries[4].map_name.text, "Map Name");
  EXPECT_EQ(region.entries[5].type, 5u);
  EXPECT_TRUE(region.entries[5].objects.empty());
  EXPECT_TRUE(region.entries[5].grasses.empty());
  EXPECT_TRUE(region.entries[5].weathers.empty());
  EXPECT_TRUE(region.entries[5].sounds.empty());
}
TEST(RegionEnvironmentTest, CApiListsRegionWeathersAcrossEntriesWithPriorities) {
  const auto bytes = fo4::test::envnode::make_plugin( {}, {top("REGN",
               {rec("REGN", 0x0F01, {{"RDAT", bytes_of({3, 0})}, {"RDWT", bytes_of({0x0D50, 40, 0x0D51, 0x0D52, 0, 0})}, {"RDAT", bytes_of({2, 0})},
                                     {"RDAT", bytes_of({3, 0x0A01})}, {"RDWT", bytes_of({0x0D53, 7, 0})}}), rec("REGN", 0x0F02, {{"RDAT", bytes_of({2, 0})}}),
                rec("REGN", 0x0F03, {{"RDAT", bytes_of({3, 0})}, {"RDWT", Bytes(13)}}), rec("REGN", 0x0F04, {})}), top("CELL", {rec("CELL", 0x0F05, {})})});
  fo4::test::TempDataDir dir;
  dir.write("Weathers.esp", bytes, 0);
  const std::string path = (dir.path() / "Weathers.esp").string();
  const char* raw[] = {path.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(raw, 1, &env), RADICLE_STATUS_OK);
  const auto record = [&](std::uint32_t local) {
    const radicle_record* out = nullptr;
    EXPECT_EQ(radicle_env_winner(env, {"Weathers.esp", local}, &out), RADICLE_STATUS_OK);
    return out;
  };
  radicle_region_weather* rows = nullptr;
  size_t count = 99;
  ASSERT_EQ(radicle_region_get_weathers(env, record(0x0F01), &rows, &count), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(count, 3u);
  EXPECT_STREQ(rows[0].weather.plugin, "Weathers.esp");
  EXPECT_EQ(rows[0].weather.local_id, 0x0D50u);
  EXPECT_EQ(rows[0].chance, 40u);
  EXPECT_STREQ(rows[0].global.plugin, "Weathers.esp");
  EXPECT_EQ(rows[0].global.local_id, 0x0D51u);
  EXPECT_EQ(rows[0].override_value, 0);
  EXPECT_EQ(rows[0].priority, 0);
  EXPECT_EQ(rows[1].weather.local_id, 0x0D52u);
  EXPECT_EQ(rows[1].chance, 0u);
  EXPECT_EQ(rows[1].global.plugin, nullptr);
  EXPECT_EQ(rows[1].global.local_id, 0u);
  EXPECT_EQ(rows[2].weather.local_id, 0x0D53u);
  EXPECT_EQ(rows[2].chance, 7u);
  EXPECT_EQ(rows[2].override_value, 1);
  EXPECT_EQ(rows[2].priority, 0x0A);
  radicle_free_region_weathers(rows);
  ASSERT_EQ(radicle_region_get_weathers(env, record(0x0F02), &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(rows, nullptr);
  EXPECT_EQ(count, 0u);
  ASSERT_EQ(radicle_region_get_weathers(env, record(0x0F04), &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_region_get_weathers(env, record(0x0F03), &rows, &count), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(rows, nullptr);
  EXPECT_EQ(radicle_region_get_weathers(env, record(0x0F05), &rows, &count), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_region_get_weathers(env, nullptr, &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_region_get_weathers(env, record(0x0F01), nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(env);
}
using fo4::test::envnode::Node;
using fo4::test::envnode::Sub;
std::vector<Sub> square_area(float x0, float y0, float x1, float y1) {
  return {{"RPLI", bytes_of({0})}, {"RPLD", floats({x0, y0, x1, y0, x1, y1, x0, y1})}};
}
Node region_with(std::uint32_t local, std::uint32_t world, std::vector<std::vector<Sub>> areas, std::optional<std::uint32_t> weather_priority) {
  std::vector<Sub> subs{{"WNAM", bytes_of({world})}};
  for (const auto& area : areas) subs.insert(subs.end(), area.begin(), area.end());
  if (weather_priority) {
    subs.push_back({"RDAT", bytes_of({3, *weather_priority << 8})});
    subs.push_back({"RDWT", bytes_of({0x0D50, 100, 0})});
  } else {
    subs.push_back({"RDAT", bytes_of({2, 0})});
  }
  return rec("REGN", local, std::move(subs));
}
std::vector<std::byte> position_plugin() {
  return fo4::test::envnode::make_plugin( {}, {top("REGN", {region_with(0x2001, 0x1000, {square_area(0, 0, 10, 10)}, 5),
                region_with(0x2002, 0x1000, {square_area(5, 5, 15, 15)}, 9), region_with(0x2003, 0x1001, {square_area(0, 0, 10, 10)}, 20),
                region_with(0x2004, 0x1000, {square_area(0, 0, 10, 10)}, std::nullopt),
                rec("REGN", 0x2005, {{"WNAM", bytes_of({0x1000})}, {"RPLI", bytes_of({0})}, {"RPLD", floats({0, 0, 10, 10})}}), region_with(0x2006, 0x1000,
                            {square_area(100, 100, 110, 110), square_area(8, 8, 12, 12)}, 5)})});
}
TEST(RegionEnvironmentTest, RegionsAtFollowsAreaPolygonsAndWeatherPriority) {
  fo4::test::TempDataDir dir;
  dir.write("Regions.esp", position_plugin(), 0);
  const std::vector<std::filesystem::path> ordered{dir.path() / "Regions.esp"};
  const auto env = fo4::env::Environment::load(ordered);
  const auto r = [](const char* local) { return fo4::FormKey::parse(std::string(local) + ":Regions.esp"); };
  const auto world = r("001000");
  using Keys = std::vector<fo4::FormKey>;
  EXPECT_EQ(fo4::env::regions_at(env, world, 3, 3), (Keys{r("002001"), r("002004")}));
  EXPECT_EQ(fo4::env::regions_at(env, world, 7, 7), (Keys{r("002002"), r("002001"), r("002004")}));
  EXPECT_EQ(fo4::env::regions_at(env, world, 5, 5), (Keys{r("002002"), r("002001"), r("002004")}));
  EXPECT_EQ(fo4::env::regions_at(env, world, 15, 10), (Keys{r("002002")}));
  EXPECT_EQ(fo4::env::regions_at(env, world, 9, 9), (Keys{r("002002"), r("002001"), r("002006"), r("002004")}));
  EXPECT_EQ(fo4::env::regions_at(env, world, 11, 11), (Keys{r("002002"), r("002006")}));
  EXPECT_EQ(fo4::env::regions_at(env, world, 12, 12), (Keys{r("002002"), r("002006")}));
  EXPECT_EQ(fo4::env::regions_at(env, world, 105, 105), (Keys{r("002006")}));
  EXPECT_TRUE(fo4::env::regions_at(env, world, -1, 5).empty());
  EXPECT_TRUE(fo4::env::regions_at(env, world, 10.5f, 0).empty());
  EXPECT_EQ(fo4::env::regions_at(env, r("001001"), 3, 3), (Keys{r("002003")}));
  EXPECT_TRUE(fo4::env::regions_at(env, r("001FFF"), 3, 3).empty());
}
TEST(RegionEnvironmentTest, CApiRegionsAtReturnsPriorityOrderedKeys) {
  fo4::test::TempDataDir dir;
  dir.write("Regions.esp", position_plugin(), 0);
  const std::string path = (dir.path() / "Regions.esp").string();
  const char* raw[] = {path.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(raw, 1, &env), RADICLE_STATUS_OK);
  radicle_form_key* keys = nullptr;
  size_t count = 99;
  ASSERT_EQ(radicle_env_regions_at(env, {"Regions.esp", 0x1000}, 9.0f, 9.0f, &keys, &count), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(count, 4u);
  EXPECT_STREQ(keys[0].plugin, "Regions.esp");
  EXPECT_EQ(keys[0].local_id, 0x2002u);
  EXPECT_EQ(keys[1].local_id, 0x2001u);
  EXPECT_EQ(keys[2].local_id, 0x2006u);
  EXPECT_EQ(keys[3].local_id, 0x2004u);
  radicle_free_form_keys(keys);
  ASSERT_EQ(radicle_env_regions_at(env, {"Regions.esp", 0x1000}, -1.0f, 5.0f, &keys, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(keys, nullptr);
  EXPECT_EQ(count, 0u);
  ASSERT_EQ(radicle_env_regions_at(env, {"Regions.esp", 0x1FFF}, 3.0f, 3.0f, &keys, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_env_regions_at(nullptr, {"Regions.esp", 0x1000}, 3.0f, 3.0f, &keys, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_regions_at(env, {"Regions.esp", 0x1000}, 3.0f, 3.0f, nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(env);
}
std::vector<Sub> polygon_area(std::initializer_list<float> xy) {
  return {{"RPLI", bytes_of({0})}, {"RPLD", floats(xy)}};
}
TEST(RegionEnvironmentTest, RegionsAtTiesFollowTheLaterPluginAndTheOverrideWins) {
  fo4::test::TempDataDir dir;
  dir.write("Tie.esp", fo4::test::envnode::make_plugin( {}, {top("REGN", {region_with(0x3001, 0x1000, {square_area(0, 0, 10, 10)}, 5),
                                  region_with(0x3002, 0x1000, {square_area(0, 0, 10, 10)}, 5), region_with(0x3003, 0x1000, {square_area(0, 0, 10, 10)}, 2)})}),
            0);
  dir.write("TieOverride.esp", fo4::test::envnode::make_plugin( {"Tie.esp"}, {top("REGN", {region_with(0x3003, 0x1000, {square_area(0, 0, 10, 10)}, 5),
                                           region_with(0x3002, 0x1000, {square_area(100, 100, 110, 110)}, 5)})}), 1);
  const std::vector<std::filesystem::path> ordered{dir.path() / "Tie.esp", dir.path() / "TieOverride.esp"};
  const auto env = fo4::env::Environment::load(ordered);
  const auto k = [](const char* local) { return fo4::FormKey::parse(std::string(local) + ":Tie.esp"); };
  using Keys = std::vector<fo4::FormKey>;
  EXPECT_EQ(fo4::env::regions_at(env, k("001000"), 3, 3), (Keys{k("003003"), k("003001")}));
  EXPECT_EQ(fo4::env::regions_at(env, k("001000"), 105, 105), (Keys{k("003002")}));
}
TEST(RegionEnvironmentTest, RegionsAtHandlesSlantedEdgesAndConcavePolygons) {
  fo4::test::TempDataDir dir;
  dir.write("Shapes.esp", fo4::test::envnode::make_plugin( {}, {top("REGN", {region_with(0x4001, 0x1000, {polygon_area({0, 0, 10, 10, 0, 10})}, 5),
                                  region_with(0x4002, 0x1000, {polygon_area({0, 0, 10, 0, 10, 10, 5, 4, 0, 10})}, 5)})}), 0);
  const std::vector<std::filesystem::path> ordered{dir.path() / "Shapes.esp"};
  const auto env = fo4::env::Environment::load(ordered);
  const auto world = fo4::FormKey::parse("001000:Shapes.esp");
  const auto triangle = fo4::FormKey::parse("004001:Shapes.esp");
  const auto concave = fo4::FormKey::parse("004002:Shapes.esp");
  const auto in = [&](const fo4::FormKey& region, float x, float y) {
    const auto keys = fo4::env::regions_at(env, world, x, y);
    return std::find(keys.begin(), keys.end(), region) != keys.end();
  };
  EXPECT_TRUE(in(triangle, 5, 5));
  EXPECT_TRUE(in(triangle, 4, 6));
  EXPECT_FALSE(in(triangle, 6, 4));
  EXPECT_TRUE(in(triangle, 5, 5.001f));
  EXPECT_FALSE(in(triangle, 5, 4.999f));
  EXPECT_TRUE(in(triangle, 0, 5));
  EXPECT_FALSE(in(triangle, -0.001f, 5));
  EXPECT_TRUE(in(concave, 5, 2));
  EXPECT_TRUE(in(concave, 2, 7));
  EXPECT_TRUE(in(concave, 8, 7));
  EXPECT_TRUE(in(concave, 5, 4));
  EXPECT_TRUE(in(concave, 2.5f, 7));
  EXPECT_FALSE(in(concave, 5, 6));
  EXPECT_FALSE(in(concave, 2, 8));
  EXPECT_FALSE(in(concave, 8, 8));
  EXPECT_FALSE(in(concave, 2.5f, 7.5f));
}
TEST(RegionEnvironmentTest, RegionsAtFailsOnAMalformedRegion) {
  const auto bytes = fo4::test::envnode::make_plugin( {}, {top("REGN", {region_with(0x2101, 0x1000, {square_area(0, 0, 10, 10)}, 5),
                        rec("REGN", 0x2102, {{"RPLD", floats({1.0f, 2.0f})}})})});
  fo4::test::TempDataDir dir;
  dir.write("BadAt.esp", bytes, 0);
  const std::string path = (dir.path() / "BadAt.esp").string();
  const char* raw[] = {path.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(raw, 1, &env), RADICLE_STATUS_OK);
  radicle_form_key* keys = nullptr;
  size_t count = 99;
  EXPECT_EQ(radicle_env_regions_at(env, {"BadAt.esp", 0x1000}, 3.0f, 3.0f, &keys, &count), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(keys, nullptr);
  EXPECT_EQ(count, 0u);
  radicle_env_destroy(env);
}
TEST(RegionEnvironmentTest, RejectsMalformedTypedRegionPayloads) {
  const auto bytes = fo4::test::envnode::make_plugin( {}, {top("REGN", {rec("REGN", 0x0E01, {{"RPLD", floats({1.0f, 2.0f})}}),
                rec("REGN", 0x0E02, {{"RPLI", bytes_of({80})}, {"RPLD", floats({1.0f, 2.0f, 3.0f})}}),
                rec("REGN", 0x0E03, {{"RPLI", {std::byte{0x50}, std::byte{0}}}}), rec("REGN", 0x0E04, {{"RDAT", bytes_of({3})}}),
                rec("REGN", 0x0E05, {{"RDAT", bytes_of({2, 0})}, {"RDOT", Bytes(51)}}), rec("REGN", 0x0E06, {{"RDAT", bytes_of({3, 0})}, {"RDWT", Bytes(13)}}),
                rec("REGN", 0x0E07, {{"RDAT", bytes_of({6, 0})}, {"RDGS", Bytes(7)}}), rec("REGN", 0x0E08, {{"RDAT", bytes_of({7, 0})}, {"RDSA", Bytes(11)}}),
                rec("REGN", 0x0E09, {{"RDGS", Bytes(8)}}), rec("REGN", 0x0E0A, {{"RDAT", bytes_of({4, 0})}, {"RDMP", Bytes(2)}}),
                rec("REGN", 0x0E0B, {{"WNAM", Bytes(2)}})}), top("CELL", {rec("CELL", 0x0E0C, {})})});
  fo4::test::TempDataDir dir;
  dir.write("Bad.esp", bytes, 0);
  const std::vector<std::filesystem::path> ordered{dir.path() / "Bad.esp"};
  const auto env = fo4::env::Environment::load(ordered);
  for (const auto* local : {"000E01", "000E02", "000E03", "000E04", "000E05", "000E06", "000E07", "000E08", "000E09", "000E0A", "000E0B", "000E0C"}) {
    const auto* ref = env.winner(fo4::FormKey::parse(std::string(local) + ":Bad.esp"));
    ASSERT_NE(ref, nullptr) << local;
    EXPECT_THROW(fo4::env::decode_region(env, *ref), fo4::env::WorldDecodeError) << local;
  }
}
}  // namespace
}  // namespace sec_test_environment_region
