#include "esm_test_helpers.hpp"
#include "esm_env_weather_water_fixture.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_authoring.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_records.h"
#include "fo4/environment/placed.hpp"
#include "fo4/forms/weather.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>

namespace sec_test_environment_placed {
using fo4::test::esm::words; using fo4::test::esm::floats; using fo4::test::esm::zstr;
namespace {
struct Sub {
  std::string signature;
  std::vector<std::byte> data;
};
struct Rec {
  std::string signature;
  std::uint32_t form_id{0};
  std::vector<Sub> subrecords;
};
std::vector<std::byte> bytes(std::initializer_list<std::uint8_t> values) {
  std::vector<std::byte> out;
  for (const auto value : values) out.push_back(std::byte{value});
  return out;
}
std::vector<std::byte> concat(std::initializer_list<std::vector<std::byte>> parts) {
  std::vector<std::byte> out;
  for (const auto& part : parts) out.insert(out.end(), part.begin(), part.end());
  return out;
}
void wstring(fo4::test::ByteWriter& out, std::string_view text) {
  out.u16(static_cast<std::uint16_t>(text.size()));
  out.raw(text);
}
std::vector<std::byte> make_vmad(bool with_variable, std::uint16_t format = 2, std::uint16_t word = 0) {
  fo4::test::ByteWriter out;
  out.u16(6);
  out.u16(format);
  out.u16(1);
  wstring(out, "DoorScript");
  out.u8(0);
  out.u16(with_variable ? 2 : 5);
  wstring(out, "Target");
  out.u8(1);
  out.u8(1);
  if (format == 2) out.u16(word);
  if (format == 1) out.u32(0x00000805);
  out.u16(0xFFFF);
  if (format == 1) out.u16(word);
  if (format == 2) out.u32(0x00000805);
  if (with_variable) {
    wstring(out, "Anything");
    out.u8(6);
    out.u8(1);
    return out.bytes;
  }
  wstring(out, "Caf\xE9");
  out.u8(2);
  out.u8(1);
  wstring(out, "Caf\xC3\xA9");
  wstring(out, "Count");
  out.u8(3);
  out.u8(1);
  out.u32(7);
  wstring(out, "EmptyVariableArray");
  out.u8(16);
  out.u8(1);
  out.u32(0);
  wstring(out, "Values");
  out.u8(13);
  out.u8(1);
  out.u32(2);
  out.u32(10);
  out.u32(20);
  return out.bytes;
}
std::vector<std::byte> make_plugin(std::uint32_t tes4_flags, const std::vector<Rec>& records) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x900, 1.0f, tes4_flags);
  for (const auto& record : records) {
    const auto group = fo4::test::begin_group(out, record.signature, 0);
    const auto header = fo4::test::begin_record(out, record.signature, 0, record.form_id);
    for (const auto& sub : record.subrecords) fo4::test::write_subrecord(out, sub.signature, sub.data);
    fo4::test::end_record(out, header);
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
std::vector<Rec> fixture_records() {
  return {
      {"REFR", 0x800, {{"EDID", zstr("DoorRef")}, {"VMAD", make_vmad(false)}, {"NAME", words({0x900})},
        {"XPRM", concat({floats({1.0f, 2.0f, 3.0f, 0.5f, 0.25f, 0.125f, 9.0f}), words({1})})}, {"XPOD", words({0x901, 0x902})},
        {"XPTL", floats({10.0f, 20.0f, 1.0f, 2.0f, 3.0f, 0.0f, 0.0f, 0.0f, 1.0f})}, {"XRMR", bytes({2, 0xC0, 1, 0})}, {"LNAM", words({0x903})},
        {"INAM", words({0x904})}, {"XLRM", words({0x905})}, {"XLRM", words({0x906})},
        {"XTEL", concat({words({0x907}), floats({1, 2, 3, 0.1f, 0.2f, 0.3f}), words({2, 0x908})})}, {"XLYR", words({0x909})},
        {"XBSD", concat({floats({0.5f, 2.0f, 4.0f, 5.0f, 6.0f}), bytes({1})})}, {"XAPD", bytes({1})}, {"XAPR", concat({words({0x90A}), floats({1.5f})})},
        {"XEZN", words({0x90B})}, {"XEMI", words({0x917})}, {"XRDS", floats({365.5f})}, {"XLIG", floats({10.0f, 2.5f, 30.0f, 4.5f, 5.5f, 6.5f})},
        {"XLRL", words({0x90C})}, {"XLRT", words({0x90D, 0x90E})}, {"XIS2", {}}, {"XOWN", concat({words({0x90F, 0}), bytes({1, 0, 0, 0})})},
        {"XRNK", words({3})}, {"XCNT", words({5})}, {"XESP", concat({words({0x910}), bytes({1, 0, 0, 0})})}, {"XLKR", words({0x911, 0x912})},
        {"XLKR", words({0x913})}, {"XPRD", floats({12.0f})}, {"XPPA", {}}, {"INAM", words({0x914})}, {"PDTO", words({0, 0x915})},
        {"PDTO", concat({words({1}), bytes({'H', 'E', 'L', 'O'})})}, {"ONAM", {}}, {"XLKT", {}}, {"XMRK", {}}, {"FNAM", bytes({3})},
        {"FULL", zstr("Sanctuary")}, {"TNAM", bytes({12, 0})}, {"MNAM", zstr("placed by test")}, {"XATR", words({0x916})},
        {"DATA", floats({100.0f, 200.0f, 300.0f, 0.0f, 0.0f, 1.5f})}, {"XSCL", floats({2.0f})}}}, {"ACHR", 0x801, {{"NAME", words({0x920})},
        {"XPRD", floats({3.0f})}, {"XPPA", {}}, {"INAM", words({0x921})}, {"TNAM", words({0x922})}, {"XLCM", words({2})},
        {"DATA", floats({1, 2, 3, 0, 0, 0})}}}, {"PHZD", 0x802, {{"NAME", words({0x930})}, {"DATA", floats({0, 0, 0, 0, 0, 0})}}},
      {"REFR", 0x803, {{"NAME", words({0x900})}, {"TNAM", bytes({1, 0})}}}, {"REFR", 0x804, {{"NAME", words({0x900})}, {"VMAD", make_vmad(true)}}},
      {"ARMO", 0x805, {{"MODL", words({0x940})}, {"MOD4", zstr("Armor\\Female.nif")}}}, {"SCOL", 0x806, {{"MODL", zstr("Scol\\Combined.nif")}}},
      {"STAT", 0x807, {{"MODL", zstr(std::string_view{"Rock.nif\0junk", 13})}}}, {"REFR", 0x808, {{"NAME", words({0x900})}, {"XTEL", words({1, 2})}}},
      {"REFR", 0x809, {{"NAME", words({0x900})}, {"DATA", floats({0, 0, 0, 0, 0, 0})}}}, {"REFR", 0x80A, {{"XLIG", floats({90.0f, 1.0f, 2048.0f, 0.5f})}}},
      {"REFR", 0x80B, {{"XLIG", floats({90.0f, 1.0f, 2048.0f, 0.5f, 10.0f})}}}, {"REFR", 0x80C, {{"XLIG", floats({90.0f, 1.0f, 2048.0f})}}},
      {"REFR", 0x80D, {{"XRDS", floats({4.5f, 1.0f})}}}, {"REFR", 0x80E, {{"XRDS", floats({1.0f})}, {"XRDS", floats({2.0f})}}},
      {"REFR", 0x80F, {{"XLIG", floats({90.0f, 1.0f, 2048.0f, 0.5f})}, {"XLIG", floats({90.0f, 1.0f, 2048.0f, 0.5f})}}}, };
}
class PlacedEnvironmentTest : public ::testing::Test {
protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_placed_" + std::to_string(id));
    std::filesystem::create_directories(root_);
    path_ = root_ / "Placed.esp";
    const auto data = make_plugin(0, fixture_records());
    std::ofstream stream(path_, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }
  std::filesystem::path root_;
  std::filesystem::path path_;
};
fo4::FormKey key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Placed.esp"), fo4::LocalFormId{local}};
}
}  // namespace
TEST_F(PlacedEnvironmentTest, DecodesObjectReferenceFields) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  const auto d = fo4::env::decode_placed_reference(env, *env.winner(key(0x800)));
  EXPECT_EQ(d.base, key(0x900));
  ASSERT_TRUE(d.position.has_value());
  EXPECT_EQ((*d.position)[2], 300.0f);
  EXPECT_EQ((*d.rotation)[2], 1.5f);
  EXPECT_EQ(d.scale, 2.0f);
  EXPECT_EQ(d.layer, key(0x909));
  EXPECT_EQ(d.encounter_zone, key(0x90B));
  EXPECT_EQ(d.emittance, key(0x917));
  EXPECT_EQ(d.radius, std::optional<float>{365.5f});
  ASSERT_TRUE(d.light_data.has_value());
  EXPECT_EQ(d.light_data->fov, 10.0f);
  EXPECT_EQ(d.light_data->fade, 2.5f);
  EXPECT_EQ(d.light_data->end_distance_cap, 30.0f);
  EXPECT_EQ(d.light_data->shadow_depth_bias, 4.5f);
  EXPECT_EQ(d.light_data->near_clip, std::optional<float>{5.5f});
  EXPECT_EQ(d.light_data->volumetric_intensity, std::optional<float>{6.5f});
  EXPECT_EQ(d.location_reference, key(0x90C));
  ASSERT_EQ(d.location_ref_types.size(), 2u);
  EXPECT_EQ(d.location_ref_types[1], key(0x90E));
  ASSERT_TRUE(d.enable_parent.has_value());
  EXPECT_EQ(d.enable_parent->reference, key(0x910));
  EXPECT_EQ(d.enable_parent->flags, std::optional<std::uint8_t>{1});
  ASSERT_TRUE(d.ownership.has_value());
  EXPECT_EQ(d.ownership->owner, key(0x90F));
  EXPECT_EQ(d.ownership->no_crime, std::optional<bool>{true});
  EXPECT_EQ(d.faction_rank, 3);
  ASSERT_EQ(d.linked_references.size(), 2u);
  EXPECT_EQ(d.linked_references[0].keyword, key(0x911));
  EXPECT_EQ(d.linked_references[0].reference, key(0x912));
  EXPECT_EQ(d.linked_references[1].keyword, key(0x913));
  EXPECT_TRUE(d.linked_references[1].reference.owner().empty());
  EXPECT_EQ(d.activate_parent_flags, std::optional<std::uint8_t>{1});
  ASSERT_EQ(d.activate_parents.size(), 1u);
  EXPECT_EQ(d.activate_parents[0].delay, 1.5f);
  EXPECT_EQ(d.comments, "placed by test");
  EXPECT_TRUE(d.ignored_by_sandbox);
  EXPECT_TRUE(d.open_by_default);
  EXPECT_TRUE(d.linked_ref_transient);
  EXPECT_EQ(d.attach_ref, key(0x916));
  EXPECT_EQ(d.count, 5);
  ASSERT_TRUE(d.map_marker.has_value());
  EXPECT_EQ(d.map_marker->flags, std::optional<std::uint8_t>{3});
  EXPECT_EQ(d.map_marker->name.text, "Sanctuary");
  EXPECT_EQ(d.map_marker->type, std::optional<std::uint8_t>{12});
  EXPECT_TRUE(d.map_marker->visible());
  EXPECT_TRUE(d.map_marker->can_travel_to());
  EXPECT_FALSE(d.map_marker->show_all_hidden());
  EXPECT_FALSE(d.map_marker->use_location_name());
  ASSERT_TRUE(d.teleport.has_value());
  EXPECT_EQ(d.teleport->door, key(0x907));
  EXPECT_EQ(d.teleport->rotation[1], 0.2f);
  EXPECT_EQ(d.teleport->flags, 2u);
  EXPECT_EQ(d.teleport->transition_interior, key(0x908));
  ASSERT_TRUE(d.primitive.has_value());
  EXPECT_EQ(d.primitive->bounds[1], 2.0f);
  EXPECT_EQ(d.primitive->color[3], 9.0f);
  EXPECT_EQ(d.primitive->type, 1u);
  ASSERT_TRUE(d.spline.has_value());
  EXPECT_EQ(d.spline->half_extents[2], 6.0f);
  EXPECT_EQ(d.spline->wind_detached_end, std::optional<bool>{true});
  ASSERT_EQ(d.portals.size(), 1u);
  EXPECT_EQ(d.portals[0].destination, key(0x902));
  ASSERT_TRUE(d.room_portal.has_value());
  EXPECT_EQ(d.room_portal->height, 20.0f);
  EXPECT_EQ(d.room_portal->rotation[3], 1.0f);
  ASSERT_TRUE(d.room.has_value());
  EXPECT_EQ(d.room->linked_room_count, 2);
  EXPECT_EQ(d.room->flags, 0xC0);
  EXPECT_EQ(d.room->link_flags, 1);
  EXPECT_EQ(d.room->lighting_template, key(0x903));
  EXPECT_EQ(d.room->image_space, key(0x904));
  ASSERT_EQ(d.room->linked_rooms.size(), 2u);
  ASSERT_EQ(d.patrols.size(), 1u);
  EXPECT_EQ(d.patrols[0].idle_time, 12.0f);
  EXPECT_EQ(d.patrols[0].idle, key(0x914));
  ASSERT_EQ(d.patrols[0].topics.size(), 2u);
  EXPECT_EQ(d.patrols[0].topics[0].topic, key(0x915));
  EXPECT_EQ(d.patrols[0].topics[1].type, 1u);
  ASSERT_TRUE(d.scripts.has_value());
  EXPECT_FALSE(d.scripts->raw.unsupported);
  ASSERT_EQ(d.scripts->scripts.size(), 1u);
  const auto& script = d.scripts->scripts[0];
  EXPECT_EQ(script.name, "DoorScript");
  ASSERT_EQ(script.properties.size(), 5u);
  EXPECT_EQ(script.properties[0].object, key(0x805));
  EXPECT_EQ(script.properties[0].alias, std::optional<std::int16_t>{-1});
  EXPECT_EQ(script.properties[1].name, "Caf\xE9");
  EXPECT_EQ(script.properties[1].text, std::optional<std::string>{"Caf\xC3\xA9"});
  EXPECT_EQ(script.properties[2].integer, 7);
  EXPECT_EQ(script.properties[3].type, 16);
  EXPECT_EQ(script.properties[3].element_count, std::optional<std::uint32_t>{0});
  EXPECT_EQ(script.properties[4].element_count, std::optional<std::uint32_t>{2});
  std::optional<fo4::env::PlacedReferenceData> original{d};
  const auto copy = *original;
  original.reset();
  EXPECT_EQ(copy.scripts->scripts[0].name, "DoorScript");
  EXPECT_EQ(copy.scripts->scripts[0].properties[0].name, d.scripts->scripts[0].properties[0].name);
}
TEST_F(PlacedEnvironmentTest, EmittanceStaysEmptyForAReferenceWithoutXemi) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  EXPECT_FALSE(fo4::env::decode_placed_reference(env, *env.winner(key(0x809))).emittance.has_value());
}
// Regression: a placed reference with neither XRDS nor XLIG must report no radius and no light data.
TEST_F(PlacedEnvironmentTest, RadiusAndLightDataStayEmptyForAReferenceWithoutThem) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  const auto d = fo4::env::decode_placed_reference(env, *env.winner(key(0x809)));
  EXPECT_FALSE(d.radius.has_value());
  EXPECT_FALSE(d.light_data.has_value());
}
// Invariant: a 16-byte XLIG has no near clip and a 20-byte XLIG has no volumetric intensity.
TEST_F(PlacedEnvironmentTest, ShortXligStopsAtTheLastStoredMember) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  const auto sixteen = fo4::env::decode_placed_reference(env, *env.winner(key(0x80A)));
  ASSERT_TRUE(sixteen.light_data.has_value());
  EXPECT_EQ(sixteen.light_data->fov, 90.0f);
  EXPECT_EQ(sixteen.light_data->fade, 1.0f);
  EXPECT_EQ(sixteen.light_data->end_distance_cap, 2048.0f);
  EXPECT_EQ(sixteen.light_data->shadow_depth_bias, 0.5f);
  EXPECT_FALSE(sixteen.light_data->near_clip.has_value());
  EXPECT_FALSE(sixteen.light_data->volumetric_intensity.has_value());
  EXPECT_FALSE(sixteen.radius.has_value());
  const auto twenty = fo4::env::decode_placed_reference(env, *env.winner(key(0x80B)));
  ASSERT_TRUE(twenty.light_data.has_value());
  EXPECT_EQ(twenty.light_data->near_clip, std::optional<float>{10.0f});
  EXPECT_FALSE(twenty.light_data->volumetric_intensity.has_value());
}
// Regression: a wrong-size XRDS or XLIG must fail the decode instead of reading past the stored members.
TEST_F(PlacedEnvironmentTest, FailsClosedOnWrongSizeXrdsAndXlig) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  EXPECT_THROW(fo4::env::decode_placed_reference(env, *env.winner(key(0x80C))), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_placed_reference(env, *env.winner(key(0x80D))), fo4::env::WorldDecodeError);
}
// Invariant: a second XRDS or XLIG must fail the decode instead of silently overwriting the first value.
TEST_F(PlacedEnvironmentTest, RejectsASecondXrdsAndASecondXlig) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  EXPECT_THROW(fo4::env::decode_placed_reference(env, *env.winner(key(0x80E))), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_placed_reference(env, *env.winner(key(0x80F))), fo4::env::WorldDecodeError);
}
TEST_F(PlacedEnvironmentTest, DecodesActorAndTrapReferences) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  const auto actor = fo4::env::decode_placed_reference(env, *env.winner(key(0x801)));
  EXPECT_EQ(actor.signature, fo4::Signature::from_string("ACHR"));
  EXPECT_EQ(actor.level_modifier, 2);
  ASSERT_EQ(actor.patrols.size(), 1u);
  EXPECT_EQ(actor.patrols[0].idle, key(0x921));
  EXPECT_EQ(actor.patrols[0].topic, key(0x922));
  EXPECT_FALSE(actor.map_marker.has_value());
  const auto hazard = fo4::env::decode_placed_reference(env, *env.winner(key(0x802)));
  EXPECT_EQ(hazard.base, key(0x930));
  EXPECT_TRUE(hazard.position.has_value());
}
TEST_F(PlacedEnvironmentTest, LinkPastTheMasterTableResolvesToTheOwningPlugin) {
  const auto path = root_ / "Dangling.esp";
  const auto data = make_plugin(0, {{"REFR", 0x810, {{"NAME", words({0x900})}, {"XLYR", words({0x02006FCB})},
                                      {"DATA", floats({0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f})}}}});
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  const std::vector<std::filesystem::path> paths{path};
  const auto env = fo4::env::Environment::load(paths);
  const fo4::FormKey ref{fo4::PluginKey::from_filename("Dangling.esp"), fo4::LocalFormId{0x810}};
  const auto d = fo4::env::decode_placed_reference(env, *env.winner(ref));
  EXPECT_EQ(d.layer, (fo4::FormKey{fo4::PluginKey::from_filename("Dangling.esp"), fo4::LocalFormId{0x006FCB}}));
}
TEST_F(PlacedEnvironmentTest, FailsClosedOnSectionAndSizeErrors) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  EXPECT_THROW(fo4::env::decode_placed_reference(env, *env.winner(key(0x803))), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_placed_reference(env, *env.winner(key(0x808))), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_placed_reference(env, *env.winner(key(0x805))), fo4::env::WorldDecodeError);
  const auto variable = fo4::env::decode_placed_reference(env, *env.winner(key(0x804)));
  ASSERT_TRUE(variable.scripts.has_value());
  EXPECT_TRUE(variable.scripts->raw.unsupported);
  ASSERT_EQ(variable.scripts->scripts.size(), 1u);
  EXPECT_EQ(variable.scripts->scripts[0].properties.size(), 1u);
}
TEST_F(PlacedEnvironmentTest, PrimaryModelPathMatchesModelPathResolver) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  EXPECT_EQ(fo4::env::primary_model_path(*env.winner(key(0x805))), "Armor\\Female.nif");
  EXPECT_FALSE(fo4::env::primary_model_path(*env.winner(key(0x806))).has_value());
  EXPECT_EQ(fo4::env::primary_model_path(*env.winner(key(0x807))), "Rock.nif");
  EXPECT_FALSE(fo4::env::primary_model_path(*env.winner(key(0x800))).has_value());
  EXPECT_EQ(env.metadata(*env.winner(key(0x805))).model, "Armor\\Female.nif");
}
TEST_F(PlacedEnvironmentTest, PrimaryModelPathIgnoresModlOnRecordsWithoutAModel) {
  const auto path = root_ / "Unmodeled.esp";
  const auto data = make_plugin(0, {{"RACE", 0x810, {{"MODL", zstr("Actors\\Character\\Body.egt")}}}, {"ARMA", 0x811, {{"MODL", words({0x900})}}},
                                    {"WTHR", 0x812, {{"MODL", zstr("Sky\\Storm.nif")}}}, {"LIGH", 0x813, {{"MODL", zstr("Lights\\Bulb.nif")}}}});
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  const std::vector<std::filesystem::path> paths{path};
  const auto env = fo4::env::Environment::load(paths);
  const auto model = [&](std::uint32_t id) {
    return fo4::env::primary_model_path( *env.winner(fo4::FormKey{fo4::PluginKey::from_filename("Unmodeled.esp"), fo4::LocalFormId{id}}));
  };
  EXPECT_FALSE(model(0x810).has_value());
  EXPECT_FALSE(model(0x811).has_value());
  EXPECT_FALSE(model(0x812).has_value());
  EXPECT_EQ(model(0x813), "Lights\\Bulb.nif");
}
TEST_F(PlacedEnvironmentTest, CApiReportsUnexposedScalarObjectWords) {
  for (const auto format : {std::uint16_t{1}, std::uint16_t{2}}) {
    for (const auto word : {std::uint16_t{0}, std::uint16_t{1}, std::uint16_t{0xFFFF}}) {
      SCOPED_TRACE("format=" + std::to_string(format) + " word=" + std::to_string(word));
      const auto bytes = make_plugin(0, {{"REFR", 0x800, {{"VMAD", make_vmad(false, format, word)}}}});
      {
        std::ofstream file(path_, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
      }
      const auto utf8 = path_.u8string();
      const std::string path(utf8.begin(), utf8.end());
      const char* raw[] = {path.c_str()};
      radicle_env* pointer = nullptr;
      ASSERT_EQ(radicle_env_load(raw, 1, &pointer), RADICLE_STATUS_OK) << radicle_last_error();
      const std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> env(pointer, radicle_env_destroy);
      const radicle_record* record = nullptr;
      ASSERT_EQ(radicle_env_winner(env.get(), {"Placed.esp", 0x800}, &record), RADICLE_STATUS_OK);
      radicle_placed_ref* decoded = nullptr;
      ASSERT_EQ(radicle_placed_ref_decode(env.get(), record, &decoded), RADICLE_STATUS_OK) << radicle_last_error();
      const std::unique_ptr<radicle_placed_ref, decltype(&radicle_placed_ref_free)> ref(decoded, radicle_placed_ref_free);
      EXPECT_EQ(ref->script_object_format, format);
      EXPECT_EQ(ref->scripts_unsupported, word == 0 ? 0 : 1);
      ASSERT_EQ(ref->script_count, 1u);
      EXPECT_EQ(ref->scripts[0].property_count, word == 0 ? 5u : 0u);
      if (word == 0) {
        ASSERT_EQ(ref->scripts[0].property_count, 5u);
        EXPECT_EQ(ref->scripts[0].properties[0].object.local_id, 0x805u);
        EXPECT_EQ(ref->scripts[0].properties[0].alias, -1);
      }
    }
  }
}
TEST_F(PlacedEnvironmentTest, CApiDecodesPlacedReferences) {
  const auto utf8 = path_.u8string();
  const std::string path(utf8.begin(), utf8.end());
  const char* raw[] = {path.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(raw, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_record* record = nullptr;
  ASSERT_EQ(radicle_env_winner(env, {"Placed.esp", 0x800}, &record), RADICLE_STATUS_OK);
  radicle_placed_ref* ref = nullptr;
  ASSERT_EQ(radicle_placed_ref_decode(env, record, &ref), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_STREQ(ref->signature, "REFR");
  EXPECT_STREQ(ref->base.plugin, "Placed.esp");
  EXPECT_EQ(ref->base.local_id, 0x900u);
  EXPECT_EQ(ref->has_placement, 1);
  EXPECT_EQ(ref->position[0], 100.0f);
  EXPECT_EQ(ref->has_scale, 1);
  EXPECT_EQ(ref->location_ref_type_count, 2u);
  EXPECT_EQ(ref->has_emittance, 1);
  EXPECT_STREQ(ref->emittance.plugin, "Placed.esp");
  EXPECT_EQ(ref->emittance.local_id, 0x917u);
  EXPECT_EQ(ref->has_radius, 1);
  EXPECT_EQ(ref->radius, 365.5f);
  EXPECT_EQ(ref->has_light_data, 1);
  EXPECT_EQ(ref->light_fov, 10.0f);
  EXPECT_EQ(ref->light_fade, 2.5f);
  EXPECT_EQ(ref->light_end_distance_cap, 30.0f);
  EXPECT_EQ(ref->light_shadow_depth_bias, 4.5f);
  EXPECT_EQ(ref->has_light_near_clip, 1);
  EXPECT_EQ(ref->light_near_clip, 5.5f);
  EXPECT_EQ(ref->has_light_volumetric_intensity, 1);
  EXPECT_EQ(ref->light_volumetric_intensity, 6.5f);
  EXPECT_EQ(ref->linked_ref_count, 2u);
  EXPECT_EQ(ref->linked_refs[1].keyword.local_id, 0x913u);
  EXPECT_EQ(ref->linked_refs[1].reference.plugin, nullptr);
  EXPECT_EQ(ref->has_no_crime, 1);
  EXPECT_EQ(ref->no_crime, 1);
  EXPECT_STREQ(ref->comments, "placed by test");
  EXPECT_EQ(ref->map_marker_name_kind, RADICLE_NAME_INLINE);
  EXPECT_STREQ(ref->map_marker_name_text, "Sanctuary");
  EXPECT_EQ(ref->teleport_transition_interior.local_id, 0x908u);
  EXPECT_EQ(ref->linked_room_count, 2u);
  EXPECT_EQ(ref->room_link_flags, 1);
  EXPECT_EQ(ref->room_image_space.local_id, 0x904u);
  ASSERT_EQ(ref->patrol_count, 1u);
  ASSERT_EQ(ref->patrols[0].topic_count, 2u);
  EXPECT_EQ(ref->patrols[0].topics[0].topic.local_id, 0x915u);
  ASSERT_EQ(ref->script_count, 1u);
  EXPECT_STREQ(ref->scripts[0].name, "DoorScript");
  EXPECT_EQ(ref->scripts_unsupported, 0);
  ASSERT_EQ(ref->scripts[0].property_count, 5u);
  EXPECT_EQ(ref->scripts[0].properties[0].object.local_id, 0x805u);
  EXPECT_STREQ(ref->scripts[0].properties[1].name, "Caf\xC3\xA9");
  EXPECT_STREQ(ref->scripts[0].properties[1].text, "Caf\xC3\xA9");
  EXPECT_EQ(ref->scripts[0].properties[2].has_integer, 1);
  EXPECT_EQ(ref->scripts[0].properties[3].type, 16);
  EXPECT_EQ(ref->scripts[0].properties[3].has_element_count, 1);
  EXPECT_EQ(ref->scripts[0].properties[3].element_count, 0u);
  EXPECT_EQ(ref->scripts[0].properties[4].element_count, 2u);
  radicle_placed_ref_free(ref);
  ASSERT_EQ(radicle_env_winner(env, {"Placed.esp", 0x803}, &record), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_placed_ref_decode(env, record, &ref), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(ref, nullptr);
  ASSERT_EQ(radicle_env_winner(env, {"Placed.esp", 0x80A}, &record), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_placed_ref_decode(env, record, &ref), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(ref->has_light_data, 1);
  EXPECT_EQ(ref->has_light_near_clip, 0);
  EXPECT_EQ(ref->has_light_volumetric_intensity, 0);
  EXPECT_EQ(ref->has_radius, 0);
  radicle_placed_ref_free(ref);
  ASSERT_EQ(radicle_env_winner(env, {"Placed.esp", 0x80B}, &record), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_placed_ref_decode(env, record, &ref), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(ref->has_light_near_clip, 1);
  EXPECT_EQ(ref->light_near_clip, 10.0f);
  EXPECT_EQ(ref->has_light_volumetric_intensity, 0);
  radicle_placed_ref_free(ref);
  ASSERT_EQ(radicle_env_winner(env, {"Placed.esp", 0x809}, &record), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_placed_ref_decode(env, record, &ref), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(ref->has_radius, 0);
  EXPECT_EQ(ref->has_light_data, 0);
  radicle_placed_ref_free(ref);
  const char* model = nullptr;
  ASSERT_EQ(radicle_env_winner(env, {"Placed.esp", 0x805}, &record), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_record_primary_model_path(env, record, &model), RADICLE_STATUS_OK);
  EXPECT_STREQ(model, "Armor\\Female.nif");
  ASSERT_EQ(radicle_env_winner(env, {"Placed.esp", 0x806}, &record), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_record_primary_model_path(env, record, &model), RADICLE_STATUS_NOT_FOUND);
  radicle_placed_ref_free(nullptr);
  radicle_env_destroy(env);
}
TEST_F(PlacedEnvironmentTest, DecodesMultiBoundPrimitiveMarkerPresenceAbsenceAndRejectsNonEmptyPayload) {
  const auto path = root_ / "Xmbp.esp";
  const auto data = make_plugin(0, {
      {"REFR", 0x810, {{"NAME", words({0x900})}, {"XMBP", {}}}}, {"REFR", 0x811, {{"NAME", words({0x900})}}},
      {"REFR", 0x812, {{"NAME", words({0x900})}, {"XMBP", {std::byte{1}}}}}, });
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  const std::vector<std::filesystem::path> paths{path};
  const auto env = fo4::env::Environment::load(paths);
  const auto k = [](std::uint32_t id) {
    return fo4::FormKey{fo4::PluginKey::from_filename("Xmbp.esp"), fo4::LocalFormId{id}};
  };
  EXPECT_TRUE(fo4::env::decode_placed_reference(env, *env.winner(k(0x810))).multi_bound_primitive);
  EXPECT_FALSE(fo4::env::decode_placed_reference(env, *env.winner(k(0x811))).multi_bound_primitive);
  EXPECT_THROW(fo4::env::decode_placed_reference(env, *env.winner(k(0x812))), fo4::env::WorldDecodeError);
  const auto utf8 = path.u8string();
  const std::string path_str(utf8.begin(), utf8.end());
  const char* raw[] = {path_str.c_str()};
  radicle_env* c_env = nullptr;
  ASSERT_EQ(radicle_env_load(raw, 1, &c_env), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> guard(c_env, radicle_env_destroy);
  const radicle_record* record = nullptr;
  radicle_placed_ref* decoded = nullptr;
  ASSERT_EQ(radicle_env_winner(c_env, {"Xmbp.esp", 0x810}, &record), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_placed_ref_decode(c_env, record, &decoded), RADICLE_STATUS_OK);
  EXPECT_EQ(decoded->multi_bound_primitive, 1);
  radicle_placed_ref_free(decoded);
  ASSERT_EQ(radicle_env_winner(c_env, {"Xmbp.esp", 0x811}, &record), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_placed_ref_decode(c_env, record, &decoded), RADICLE_STATUS_OK);
  EXPECT_EQ(decoded->multi_bound_primitive, 0);
  radicle_placed_ref_free(decoded);
  ASSERT_EQ(radicle_env_winner(c_env, {"Xmbp.esp", 0x812}, &record), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_placed_ref_decode(c_env, record, &decoded), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(decoded, nullptr);
}
}  // namespace sec_test_environment_placed

namespace sec_test_climate_weather_c_api {
namespace {
using namespace fo4::test::sky;
class ClimateWeatherCApi : public testing::Test {
protected:
  void SetUp() override {
    root = std::filesystem::temp_directory_path() / ("radicle_sky_capi_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root / "out");
    path = root / k_plugin;
    const auto bytes = build(fixture(false), false);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  void TearDown() override { std::error_code error; std::filesystem::remove_all(root, error); }
  std::filesystem::path root;
  std::filesystem::path path;
};
radicle_form_key rkey(std::uint32_t id) { return radicle_form_key{k_plugin, id}; }
}
TEST_F(ClimateWeatherCApi, FieldLinkAuthoringAndCreateStatusesMapAndSurviveReload) {
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK);
  const radicle_form_key weather = rkey(k_wthr), old = rkey(k_wthr_old), climate = rkey(k_clmt), bare = rkey(k_clmt_bare);
  const radicle_form_key glob = rkey(k_glob), stat = rkey(k_stat), misc = rkey(k_misc), imgs = rkey(k_imgs), lens = rkey(k_lens);
  const radicle_form_key unknown_master{"Other.esm", 1};
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, climate, "CLMT\\SunriseBegin", 0, "36"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, climate, "CLMT\\WeatherChance", 1, "-7"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, climate, "CLMT\\WeatherChance", 2, "1"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, climate, "CLMT\\Volatility", 0, "256"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, weather, "CLMT\\Volatility", 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, climate, "CLMT\\NoSuchField", 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, rkey(0x999), "CLMT\\Volatility", 0, "1"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, weather, "WTHR\\CloudSpeedY", 3, "200"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, old, "WTHR\\CloudAlphaDay", 0, "0.5"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, weather, "WTHR\\WindSpeed", 0, "40"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, old, "WTHR\\WindTurbulence", 0, "4"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, old, "WTHR\\AmbientSpecularGreen", 1, "8"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin, climate, "CLMT\\SunGlareTexture", 0, "sky\\gl\xC3\xA4re.dds"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin, weather, "WTHR\\CloudTexture0", 0, "sky\\\xE4"), RADICLE_STATUS_INVALID_ARGUMENT);
  size_t count = 0;
  EXPECT_EQ(radicle_plugin_record_field_count(plugin, weather, "WTHR\\ImageSpace", &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 8u);
  EXPECT_EQ(radicle_plugin_record_field_count(plugin, old, "WTHR\\ImageSpace", &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 4u);
  EXPECT_EQ(radicle_plugin_record_field_count(plugin, climate, "CLMT\\Weather", &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 2u);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, climate, "CLMT\\WeatherGlobal", 0, &glob), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, climate, "CLMT\\Weather", 1, nullptr), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, climate, "CLMT\\Weather", 0, &misc), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, climate, "CLMT\\Weather", 0, &unknown_master), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, weather, "WTHR\\SkyStatic", 1, &stat), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, weather, "WTHR\\SkyStatic", 2, &stat), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, old, "WTHR\\ImageSpace", 4, &imgs), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, weather, "WTHR\\ImageSpace", 5, &imgs), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, weather, "WTHR\\SunGlareLensFlare", 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, old, "WTHR\\SunGlareLensFlare", 0, &lens), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, bare, "WLST"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, bare, "WLST"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, bare, "MODL"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, rkey(0x999), "WLST"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, bare, "CLMT\\Weather", 0, &weather), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_remove_subrecord(plugin, bare, "TNAM", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_remove_subrecord(plugin, weather, "DALC", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_remove_subrecord(plugin, weather, "VNAM", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, old, "SNAM"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, old, "WTHR\\SoundType", 0, "2"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, weather, "TNAM"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_remove_subrecord(plugin, weather, "TNAM", 0), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_remove_subrecord(plugin, weather, "TNAM", 9), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, weather, "GNAM"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_remove_subrecord(plugin, weather, "GNAM", 0), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, weather, "GNAM"), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_form_key created{}, refused_key{};
  EXPECT_EQ(radicle_plugin_create_record(plugin, "WTHR", "CWeather", &refused_key), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_create_record(plugin, "CLMT", "CClimate", &created), RADICLE_STATUS_OK);
  const auto created_id = created.local_id;
  EXPECT_EQ(created_id, 0x900u);
  ASSERT_EQ(radicle_plugin_add_subrecord(plugin, created, "WLST"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_record_formlink(plugin, created, "CLMT\\Weather", 0, &old), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_record_scalar_at(plugin, created, "CLMT\\WeatherChance", 0, "100"), RADICLE_STATUS_OK);
  const radicle_climate_timing_edit timing{30, 54, 102, 126, 5, 68};
  ASSERT_EQ(radicle_plugin_set_climate_timing(plugin, created, &timing), RADICLE_STATUS_OK);
  const auto saved = (root / "out" / k_plugin).string();
  ASSERT_EQ(radicle_plugin_write_file(plugin, saved.c_str()), RADICLE_STATUS_OK);
  radicle_plugin_destroy(plugin);
  const char* paths[] = {saved.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_record* handle = nullptr;
  radicle_climate* decoded = nullptr;
  ASSERT_EQ(radicle_env_winner(env, climate, &handle), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_climate_decode(env, handle, &decoded), RADICLE_STATUS_OK);
  EXPECT_EQ(decoded->timing.sunrise_begin, 36);
  ASSERT_EQ(decoded->weather_count, 2u);
  EXPECT_EQ(decoded->weathers[0].global.local_id, k_glob);
  EXPECT_EQ(decoded->weathers[1].chance, -7);
  EXPECT_EQ(decoded->weathers[1].weather.plugin, nullptr);
  EXPECT_STREQ(decoded->sun_glare_texture, "sky\\gl\xC3\xA4re.dds");
  radicle_climate_free(decoded);
  ASSERT_EQ(radicle_env_winner(env, rkey(created_id), &handle), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_climate_decode(env, handle, &decoded), RADICLE_STATUS_OK);
  ASSERT_EQ(decoded->weather_count, 1u);
  EXPECT_EQ(decoded->weathers[0].weather.local_id, k_wthr_old);
  EXPECT_EQ(decoded->weathers[0].chance, 100);
  EXPECT_EQ(decoded->timing.volatility, 5);
  radicle_climate_free(decoded);
  radicle_weather_info* info = nullptr;
  ASSERT_EQ(radicle_env_winner(env, weather, &handle), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_weather_decode(env, handle, &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info->parameters.wind_speed, 40);
  radicle_weather_free(info);
  radicle_env_destroy(env);
  const auto reread = read([&] {
    std::ifstream file(saved, std::ios::binary);
    std::vector<char> chars{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    Bytes out(chars.size());
    std::memcpy(out.data(), chars.data(), chars.size());
    return out;
  }());
  const auto model = fo4::forms::decode_weather(reread, key(k_wthr));
  EXPECT_EQ(model.cloud_speed_y[3], 200);
  EXPECT_EQ(model.imsp[5], key(k_imgs));
  ASSERT_EQ(model.tnam.size(), 2u);
  EXPECT_EQ(model.tnam[0], key(k_stat));
  EXPECT_EQ(model.tnam[1], std::nullopt);
  EXPECT_EQ(model.gnam, std::nullopt);
  EXPECT_EQ(fo4::forms::decode_weather(reread, key(k_wthr_old)).snam.at(0).type, 2u);
  EXPECT_EQ(payloads(reread, key(k_wthr_old), "DALC").at(1)[25], std::byte{8});
  for (const auto id : {k_clmt, k_clmt_bare, k_wthr, k_wthr_old, created_id}) { EXPECT_TRUE(authoring_clean(reread, key(id))) << id; }
}
TEST(ClimateDerivedHelpersCApi, DerivedTimingHelpersFollowTheirFixtures) {
  int32_t has_phase = 0;
  uint8_t phase = 0xFF;
  ASSERT_EQ(radicle_climate_moon_phase(0xC3, 10, &has_phase, &phase), RADICLE_STATUS_OK);
  EXPECT_EQ(has_phase, 1);
  EXPECT_EQ(phase, 3);
  ASSERT_EQ(radicle_climate_moon_phase(0x00, 10, &has_phase, &phase), RADICLE_STATUS_OK);
  EXPECT_EQ(has_phase, 0);
  ASSERT_EQ(radicle_climate_moon_phase(0x3F, 63, &has_phase, &phase), RADICLE_STATUS_OK);
  EXPECT_EQ(phase, 1);
  EXPECT_EQ(radicle_climate_moon_phase(0x3F, 0, nullptr, &phase), RADICLE_STATUS_INVALID_ARGUMENT);
  float hours = 0.0f;
  ASSERT_EQ(radicle_climate_volatility_hold_hours(255, 1.0f, 1.0f, 23.0f, &hours), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(hours, 1.0f);
  ASSERT_EQ(radicle_climate_volatility_hold_hours(0, 1.0f, 1.0f, 23.0f, &hours), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(hours, 23.0f);
  ASSERT_EQ(radicle_climate_volatility_hold_hours(128, 1.0f, 1.0f, 23.0f, &hours), RADICLE_STATUS_OK);
  EXPECT_NEAR(hours, 11.9569f, 1e-4f);
  EXPECT_EQ(radicle_climate_volatility_hold_hours(128, 1.0f, 1.0f, 23.0f, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_weather_transition_hours(0, 0.01f, 1.0f, &hours), RADICLE_STATUS_OK);
  EXPECT_NEAR(hours, 0.01f, 1e-6f);
  ASSERT_EQ(radicle_weather_transition_hours(128, 0.01f, 3.0f, &hours), RADICLE_STATUS_OK);
  EXPECT_NEAR(hours, 1.5108628f, 1e-6f);
  ASSERT_EQ(radicle_weather_transition_hours(255, 0.01f, 3.0f, &hours), RADICLE_STATUS_OK);
  EXPECT_NEAR(hours, 3.0f, 1e-6f);
  EXPECT_EQ(radicle_weather_transition_hours(255, 0.01f, 3.0f, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}
}  // namespace sec_test_climate_weather_c_api
