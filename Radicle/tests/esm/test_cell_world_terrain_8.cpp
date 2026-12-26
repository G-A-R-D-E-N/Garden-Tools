#include "esm_test_helpers.hpp"
#include "env_node_fixture.hpp"
#include "fo4/environment/base_records.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/preflight.hpp"
#include "esm_env_weather_water_fixture.hpp"

namespace sec_test_regn_rows {
using fo4::test::esm::f32_bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes;
namespace {
using Bytes = std::vector<std::byte>;
using fo4::test::envnode::bytes_of;
using fo4::test::envnode::rec;
using fo4::test::envnode::top;
constexpr auto f32 = fo4::schema::ScalarStorage::f32;
constexpr auto u8 = fo4::schema::ScalarStorage::u8;
constexpr auto u32 = fo4::schema::ScalarStorage::u32;
Bytes u8_bytes(std::uint8_t value) { return Bytes{std::byte{value}}; }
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
Bytes f32_list(std::initializer_list<float> values) {
  ByteWriter out;
  for (const float value : values) out.f32(value);
  return out.bytes;
}
Bytes rdot_bytes(std::uint32_t object, std::uint16_t parent_index, float density) {
  ByteWriter out;
  out.u32(object);
  out.u16(parent_index);
  out.u16(0);
  out.f32(density);
  out.bytes.resize(52);
  return out.bytes;
}
Bytes rdwt_bytes(std::uint32_t weather, std::uint32_t chance, std::uint32_t global) {
  ByteWriter out;
  out.u32(weather);
  out.u32(chance);
  out.u32(global);
  return out.bytes;
}
Bytes rdgs_bytes(std::uint32_t object) {
  ByteWriter out;
  out.u32(object);
  out.u32(0);
  return out.bytes;
}
Bytes rdsa_bytes(std::uint32_t sound, std::uint32_t flags, float chance) {
  ByteWriter out;
  out.u32(sound);
  out.u32(flags);
  out.f32(chance);
  return out.bytes;
}
Bytes concat(Bytes first, const Bytes& second) {
  first.insert(first.end(), second.begin(), second.end());
  return first;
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
std::vector<std::byte> make_plugin() {
  ByteWriter out;
  write_header(out);
  write_grouped_record(out, "REGN", 0x0D10, {{"EDID", text_bytes("TestRegion")}, {"RCLR", Bytes{std::byte{0x11}, std::byte{0x22}, std::byte{0x33},
                                       std::byte{0x00}}}, {"WNAM", u32_bytes(0x00000D20)}, {"RPLI", u32_bytes(80)}, {"RPLI", u32_bytes(120)},
                        {"RDAT", rdat_bytes(7, 1, 40)}, {"RDMO", u32_bytes(0x00000D21)}, {"ANAM", f32_bytes(0.5f)}, {"RDAT", rdat_bytes(5, 0, 60)},
                        {"RLDM", f32_bytes(2.5f)}});
  write_grouped_record(out, "WRLD", 0x0D30, {{"EDID", text_bytes("TestWorldspace")}});
  return out.bytes;
}
Bytes sub_bytes(const fo4::Plugin& plugin, std::string_view key, std::string_view subrecord, std::size_t occurrence = 0) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return {};
  }
  std::size_t seen = 0;
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() != subrecord) continue;
    if (seen++ == occurrence) return sub.data;
  }
  return {};
}
std::optional<fo4::schema::ScalarFieldDescriptor> scalar_row(std::string_view path) {
  const auto found = fo4::schema::scalar_field_descriptor( fo4::Signature::from_string("REGN"), path);
  if (!found.has_value()) ADD_FAILURE() << path;
  return found;
}
Bytes field_bytes(const fo4::Plugin& plugin, std::string_view key, std::string_view path, std::size_t occurrence = 0) {
  const auto field = scalar_row(path);
  if (!field.has_value()) return {};
  const auto data = sub_bytes(plugin, key, field->scalar.subrecord.to_string(), occurrence);
  if (data.empty()) return {};
  const auto bytes = fo4::schema::scalar_field_bytes(data, field->scalar);
  return Bytes(bytes.begin(), bytes.end());
}
std::uint32_t link_raw(const fo4::Plugin& plugin, std::string_view key, std::string_view path, std::size_t occurrence = 0) {
  const auto field = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("REGN"), path);
  if (!field.has_value()) {
    ADD_FAILURE() << path;
    return 0;
  }
  const auto data = sub_bytes(plugin, key, field->subrecord.to_string(), occurrence);
  if (data.size() < 4) return 0;
  std::uint32_t value = 0;
  std::memcpy(&value, data.data(), sizeof(value));
  return value;
}
TEST(RegnRows, DeclaresColorsDataEntryFieldsAndLinks) {
  const auto color = scalar_row("REGN\\MapColorRed");
  ASSERT_TRUE(color.has_value());
  EXPECT_EQ(color->scalar.subrecord, fo4::Signature::from_string("RCLR"));
  EXPECT_EQ(color->scalar.storage, u8);
  const auto type = scalar_row("REGN\\RegionDataType");
  ASSERT_TRUE(type.has_value());
  EXPECT_EQ(type->scalar.subrecord, fo4::Signature::from_string("RDAT"));
  EXPECT_EQ(type->scalar.storage, u32);
  EXPECT_EQ(type->scalar.presentation, fo4::schema::ScalarPresentation::enumeration);
  EXPECT_EQ(type->scalar.names.size(), 6u);
  EXPECT_EQ(fo4::schema::scalar_value_name(type->scalar, 3), std::string_view("Weather"));
  EXPECT_FALSE(fo4::schema::scalar_value_name(type->scalar, 1).has_value());
  const auto override_value = scalar_row("REGN\\RegionDataOverride");
  ASSERT_TRUE(override_value.has_value());
  EXPECT_EQ(override_value->scalar.presentation, fo4::schema::ScalarPresentation::enumeration);
  EXPECT_EQ(fo4::schema::scalar_value_name(override_value->scalar, 1), std::string_view("True"));
  EXPECT_FALSE(fo4::schema::scalar_value_name(override_value->scalar, 2).has_value());
  const auto priority = scalar_row("REGN\\RegionDataPriority");
  ASSERT_TRUE(priority.has_value());
  EXPECT_EQ(priority->scalar.offset, 5u);
  const auto multiplier = scalar_row("REGN\\LodDisplayDistanceMultiplier");
  ASSERT_TRUE(multiplier.has_value());
  EXPECT_EQ(multiplier->scalar.storage, f32);
  const auto dist = scalar_row("REGN\\OcclusionAccuracyDist");
  ASSERT_TRUE(dist.has_value());
  EXPECT_EQ(dist->scalar.subrecord, fo4::Signature::from_string("ANAM"));
  const auto falloff = scalar_row("REGN\\RegionAreaEdgeFalloff");
  ASSERT_TRUE(falloff.has_value());
  EXPECT_EQ(falloff->scalar.subrecord, fo4::Signature::from_string("RPLI"));
  EXPECT_EQ(falloff->scalar.storage, u32);
  EXPECT_FALSE(falloff->scalar.embedded);
  EXPECT_TRUE(falloff->scalar.address.repeated);
  const auto worldspace = fo4::schema::formlink_field_descriptor( fo4::Signature::from_string("REGN"), "REGN\\Worldspace");
  ASSERT_TRUE(worldspace.has_value());
  EXPECT_EQ(worldspace->subrecord, fo4::Signature::from_string("WNAM"));
  EXPECT_FALSE(worldspace->nullable);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed( *worldspace, fo4::Signature::from_string("WRLD")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed( *worldspace, fo4::Signature::from_string("REGN")));
  const auto music = fo4::schema::formlink_field_descriptor( fo4::Signature::from_string("REGN"), "REGN\\Music");
  ASSERT_TRUE(music.has_value());
  EXPECT_EQ(music->subrecord, fo4::Signature::from_string("RDMO"));
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed( *music, fo4::Signature::from_string("MUSC")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed( *music, fo4::Signature::from_string("WRLD")));
}
TEST(RegnRows, ReadsColorsDataEntriesAndLinks) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = "000D10:Patch.esp";
  EXPECT_EQ(field_bytes(plugin, key, "REGN\\MapColorRed"), u8_bytes(0x11));
  EXPECT_EQ(field_bytes(plugin, key, "REGN\\MapColorGreen"), u8_bytes(0x22));
  EXPECT_EQ(field_bytes(plugin, key, "REGN\\MapColorBlue"), u8_bytes(0x33));
  EXPECT_EQ(field_bytes(plugin, key, "REGN\\RegionDataType"), u32_bytes(7));
  EXPECT_EQ(field_bytes(plugin, key, "REGN\\RegionDataType", 1), u32_bytes(5));
  EXPECT_EQ(field_bytes(plugin, key, "REGN\\RegionDataOverride"), u8_bytes(1));
  EXPECT_EQ(field_bytes(plugin, key, "REGN\\RegionDataPriority"), u8_bytes(40));
  EXPECT_EQ(field_bytes(plugin, key, "REGN\\RegionDataPriority", 1), u8_bytes(60));
  EXPECT_EQ(field_bytes(plugin, key, "REGN\\OcclusionAccuracyDist"), f32_bytes(0.5f));
  EXPECT_EQ(field_bytes(plugin, key, "REGN\\LodDisplayDistanceMultiplier"), f32_bytes(2.5f));
  EXPECT_EQ(field_bytes(plugin, key, "REGN\\RegionAreaEdgeFalloff"), u32_bytes(80));
  EXPECT_EQ(field_bytes(plugin, key, "REGN\\RegionAreaEdgeFalloff", 1), u32_bytes(120));
  EXPECT_EQ(link_raw(plugin, key, "REGN\\Worldspace"), 0x00000D20u);
  EXPECT_EQ(link_raw(plugin, key, "REGN\\Music"), 0x00000D21u);
}
TEST(RegnRows, CountsRepeatedDataEntries) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = fo4::FormKey::parse("000D10:Patch.esp");
  const auto type = scalar_row("REGN\\RegionDataType");
  const auto color = scalar_row("REGN\\MapColorRed");
  const auto worldspace = fo4::schema::formlink_field_descriptor( fo4::Signature::from_string("REGN"), "REGN\\Worldspace");
  ASSERT_TRUE(type.has_value());
  ASSERT_TRUE(color.has_value());
  ASSERT_TRUE(worldspace.has_value());
  const auto entries = fo4::record_field_count(plugin, key, *type);
  ASSERT_TRUE(entries.has_value());
  EXPECT_EQ(*entries, 2u);
  const auto colors = fo4::record_field_count(plugin, key, *color);
  ASSERT_TRUE(colors.has_value());
  EXPECT_EQ(*colors, 1u);
  const auto links = fo4::record_field_count(plugin, key, *worldspace);
  ASSERT_TRUE(links.has_value());
  EXPECT_EQ(*links, 1u);
  const auto falloff = scalar_row("REGN\\RegionAreaEdgeFalloff");
  ASSERT_TRUE(falloff.has_value());
  const auto areas = fo4::record_field_count(plugin, key, *falloff);
  ASSERT_TRUE(areas.has_value());
  EXPECT_EQ(*areas, 2u);
}
TEST(RegnRows, WritesColorsDataEntryFieldsAndLinksThenRereads) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = fo4::FormKey::parse("000D10:Patch.esp");
  const auto blue = scalar_row("REGN\\MapColorBlue");
  const auto priority = scalar_row("REGN\\RegionDataPriority");
  const auto dist = scalar_row("REGN\\OcclusionAccuracyDist");
  const auto falloff = scalar_row("REGN\\RegionAreaEdgeFalloff");
  const auto worldspace = fo4::schema::formlink_field_descriptor( fo4::Signature::from_string("REGN"), "REGN\\Worldspace");
  ASSERT_TRUE(blue.has_value());
  ASSERT_TRUE(priority.has_value());
  ASSERT_TRUE(dist.has_value());
  ASSERT_TRUE(falloff.has_value());
  ASSERT_TRUE(worldspace.has_value());
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *blue, "200"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *priority, 1, "90"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *dist, "1.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *falloff, 1, "121"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *falloff, 2, "9"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *priority, 4, "10"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *blue, "200"), fo4::ScalarMutationStatus::unchanged);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *worldspace, fo4::FormKey::parse("000D30:Patch.esp")), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto reread_key = "000D10:Patch.esp";
  EXPECT_EQ(sub_bytes(reread, reread_key, "RCLR"), (Bytes{std::byte{0x11}, std::byte{0x22}, std::byte{200}, std::byte{0x00}}));
  EXPECT_EQ(field_bytes(reread, reread_key, "REGN\\RegionDataPriority"), u8_bytes(40));
  EXPECT_EQ(field_bytes(reread, reread_key, "REGN\\RegionDataPriority", 1), u8_bytes(90));
  EXPECT_EQ(sub_bytes(reread, reread_key, "ANAM"), f32_bytes(1.5f));
  EXPECT_EQ(sub_bytes(reread, reread_key, "RLDM"), f32_bytes(2.5f));
  EXPECT_EQ(sub_bytes(reread, reread_key, "RDAT", 1), rdat_bytes(5, 0, 90));
  EXPECT_EQ(sub_bytes(reread, reread_key, "RPLI"), u32_bytes(80));
  EXPECT_EQ(sub_bytes(reread, reread_key, "RPLI", 1), u32_bytes(121));
  EXPECT_EQ(link_raw(reread, reread_key, "REGN\\Worldspace"), 0x02000D30u);
  EXPECT_EQ(link_raw(reread, reread_key, "REGN\\Music"), 0x00000D21u);
}
TEST(RegnRows, MalformedPayloadsHideOrRefuseRows) {
  ByteWriter out;
  write_header(out);
  write_grouped_record(out, "REGN", 0x0D40, {{"RCLR", Bytes{std::byte{0x11}, std::byte{0x22}}}, {"RDAT", u32_bytes(3)},
                        {"ANAM", Bytes{std::byte{0x00}, std::byte{0x00}}}});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = "000D40:Patch.esp";
  EXPECT_EQ(field_bytes(plugin, key, "REGN\\MapColorRed"), u8_bytes(0x11));
  EXPECT_TRUE(field_bytes(plugin, key, "REGN\\MapColorBlue").empty());
  EXPECT_EQ(field_bytes(plugin, key, "REGN\\RegionDataType"), u32_bytes(3));
  EXPECT_TRUE(field_bytes(plugin, key, "REGN\\RegionDataPriority").empty());
  EXPECT_THROW(static_cast<void>(field_bytes(plugin, key, "REGN\\OcclusionAccuracyDist")), fo4::schema::ScalarError);
  const auto priority = scalar_row("REGN\\RegionDataPriority");
  const auto dist = scalar_row("REGN\\OcclusionAccuracyDist");
  ASSERT_TRUE(priority.has_value());
  ASSERT_TRUE(dist.has_value());
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse(key), *priority, "5"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_THROW(fo4::set_record_scalar(plugin, fo4::FormKey::parse(key), *dist, "1.0"), fo4::schema::ScalarError);
  EXPECT_EQ(sub_bytes(plugin, key, "ANAM"), (Bytes{std::byte{0x00}, std::byte{0x00}}));
  ByteWriter short_area;
  write_header(short_area);
  write_grouped_record(short_area, "REGN", 0x0D41, {{"RPLI", Bytes{std::byte{0x50}, std::byte{0x00}}}});
  auto short_plugin = fo4::read_plugin(short_area.bytes, "Patch.esp");
  const auto short_key = "000D41:Patch.esp";
  const auto falloff = scalar_row("REGN\\RegionAreaEdgeFalloff");
  ASSERT_TRUE(falloff.has_value());
  EXPECT_THROW(static_cast<void>(field_bytes(short_plugin, short_key, "REGN\\RegionAreaEdgeFalloff")), fo4::schema::ScalarError);
  EXPECT_THROW( fo4::set_record_scalar(short_plugin, fo4::FormKey::parse(short_key), *falloff, "3"), fo4::schema::ScalarError);
  EXPECT_EQ(sub_bytes(short_plugin, short_key, "RPLI"), (Bytes{std::byte{0x50}, std::byte{0x00}}));
}
TEST(RegnRows, CreatesARegionInAuthoringOrder) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto created = fo4::create_record(plugin, fo4::Signature::from_string("REGN"), "RadicleNewRegion");
  ASSERT_EQ(created.status, fo4::RecordCreateStatus::created);
  const auto* record = fo4::find_record(plugin, created.key);
  ASSERT_NE(record, nullptr);
  ASSERT_EQ(record->subrecords.size(), 2u);
  EXPECT_EQ(record->subrecords[0].signature, fo4::Signature::from_string("EDID"));
  EXPECT_EQ(record->subrecords[1].signature, fo4::Signature::from_string("RCLR"));
  EXPECT_EQ(record->subrecords[1].data, (Bytes{std::byte{0}, std::byte{0}, std::byte{0}, std::byte{0}}));
  EXPECT_TRUE(fo4::schema::preflight_authoring_record(plugin, created.key).empty());
  const auto stored = created.key.to_string();
  EXPECT_EQ(field_bytes(plugin, stored, "REGN\\MapColorRed"), u8_bytes(0));
  EXPECT_EQ(fo4::add_record_subrecord(plugin, created.key, fo4::Signature::from_string("ANAM")), fo4::SubrecordAddStatus::not_authorable);
  EXPECT_EQ( fo4::remove_record_subrecord(plugin, created.key, fo4::Signature::from_string("RCLR"), 0), fo4::SubrecordRemoveStatus::below_minimum);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  ASSERT_NE(fo4::find_record(reread, created.key), nullptr);
  EXPECT_TRUE(fo4::schema::preflight_authoring_record(reread, created.key).empty());
}
TEST(RegnRows, EntryArraysAndEntryPayloadsEditInPlace) {
  const auto sound_flags = scalar_row("REGN\\SoundFlags");
  const auto sound_chance = scalar_row("REGN\\SoundChance");
  const auto weather_chance = scalar_row("REGN\\WeatherChance");
  ASSERT_TRUE(sound_flags.has_value());
  ASSERT_TRUE(sound_chance.has_value());
  ASSERT_TRUE(weather_chance.has_value());
  EXPECT_EQ(sound_flags->scalar.address.stride, 12u);
  EXPECT_EQ(sound_flags->scalar.offset, 4u);
  EXPECT_EQ(sound_flags->scalar.presentation, fo4::schema::ScalarPresentation::flags);
  EXPECT_EQ(sound_flags->scalar.names.size(), 4u);
  ASSERT_TRUE(fo4::schema::scalar_value_name(sound_flags->scalar, 4).has_value());
  EXPECT_EQ(*fo4::schema::scalar_value_name(sound_flags->scalar, 4), "Rainy");
  EXPECT_FALSE(fo4::schema::scalar_value_name(sound_flags->scalar, 16).has_value());
  EXPECT_EQ(sound_chance->scalar.offset, 8u);
  EXPECT_EQ(weather_chance->scalar.subrecord, fo4::Signature::from_string("RDWT"));
  EXPECT_EQ(weather_chance->scalar.storage, u32);
  const auto object = fo4::schema::formlink_field_descriptor( fo4::Signature::from_string("REGN"), "REGN\\Object");
  const auto grass = fo4::schema::formlink_field_descriptor( fo4::Signature::from_string("REGN"), "REGN\\Grass");
  const auto weather = fo4::schema::formlink_field_descriptor( fo4::Signature::from_string("REGN"), "REGN\\Weather");
  const auto weather_global = fo4::schema::formlink_field_descriptor( fo4::Signature::from_string("REGN"), "REGN\\WeatherGlobal");
  const auto sound = fo4::schema::formlink_field_descriptor( fo4::Signature::from_string("REGN"), "REGN\\Sound");
  ASSERT_TRUE(object.has_value());
  ASSERT_TRUE(grass.has_value());
  ASSERT_TRUE(weather.has_value());
  ASSERT_TRUE(weather_global.has_value());
  ASSERT_TRUE(sound.has_value());
  EXPECT_EQ(object->address.stride, 52u);
  EXPECT_EQ(grass->address.stride, 8u);
  EXPECT_EQ(weather->address.stride, 12u);
  EXPECT_EQ(weather_global->offset, 8u);
  EXPECT_TRUE(weather_global->nullable);
  EXPECT_FALSE(weather->nullable);
  EXPECT_TRUE(sound->nullable);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed( *object, fo4::Signature::from_string("SCOL")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed( *object, fo4::Signature::from_string("REGN")));
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed( *sound, fo4::Signature::from_string("SOUN")));
  ByteWriter out;
  write_header(out);
  write_grouped_record(out, "REGN", 0x0F10, {{"EDID", text_bytes("EntryRegion")}, {"RCLR", Bytes{std::byte{0x01}, std::byte{0x02}, std::byte{0x03},
                                       std::byte{0x00}}}, {"ICON", text_bytes("Icons\\Region.dds")}, {"RPLI", u32_bytes(64)},
                        {"RPLD", f32_list({1.5f, -2.5f, 3.5f, 4.5f})}, {"RDAT", rdat_bytes(2, 0, 10)}, {"RDOT", rdot_bytes(0x00000F40, 3, 0.25f)},
                        {"RDGS", rdgs_bytes(0x00000F41)}, {"RDWT", concat(rdwt_bytes(0x00000F42, 100, 0x00000F43), rdwt_bytes(0x00000F4A, 50, 0x00000F4B))},
                        {"RDSA", rdsa_bytes(0x00000F44, 4, 0.5f)}, {"RDAT", rdat_bytes(2, 1, 20)}, {"RDOT", rdot_bytes(0x00000F47, 5, 0.75f)},
                        {"RDWT", rdwt_bytes(0x00000F48, 200, 0x00000F49)}});
  write_grouped_record(out, "GLOB", 0x0F45, {{"EDID", text_bytes("TestGlobal")}});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = "000F10:Patch.esp";
  const auto record_key = fo4::FormKey::parse(key);
  EXPECT_EQ(field_bytes(plugin, key, "REGN\\Icon"), text_bytes("Icons\\Region.dds"));
  EXPECT_EQ(link_raw(plugin, key, "REGN\\Object"), 0x00000F40u);
  EXPECT_EQ(link_raw(plugin, key, "REGN\\Object", 1), 0x00000F47u);
  EXPECT_EQ(link_raw(plugin, key, "REGN\\Grass"), 0x00000F41u);
  EXPECT_EQ(link_raw(plugin, key, "REGN\\Weather"), 0x00000F42u);
  EXPECT_EQ(sub_bytes(plugin, key, "RDWT"), concat(rdwt_bytes(0x00000F42, 100, 0x00000F43), rdwt_bytes(0x00000F4A, 50, 0x00000F4B)));
  EXPECT_EQ(sub_bytes(plugin, key, "RDWT", 1), rdwt_bytes(0x00000F48, 200, 0x00000F49));
  EXPECT_EQ(link_raw(plugin, key, "REGN\\Sound"), 0x00000F44u);
  EXPECT_EQ(fo4::record_field_count(plugin, record_key, "REGN\\Grass"), 1u);
  EXPECT_EQ(fo4::record_field_count(plugin, record_key, "REGN\\SoundChance"), 1u);
  EXPECT_EQ(fo4::record_field_count(plugin, record_key, "REGN\\Object"), 2u);
  EXPECT_EQ(fo4::record_field_count(plugin, record_key, "REGN\\WeatherChance"), 3u);
  EXPECT_EQ(fo4::record_field_count(plugin, record_key, "REGN\\Weather"), 3u);
  EXPECT_EQ(fo4::record_field_count(plugin, record_key, "REGN\\WeatherGlobal"), 3u);
  for (const auto& issue : fo4::schema::preflight_plugin(plugin)) { EXPECT_NE(issue.code, "duplicate_scalar_subrecord") << issue.path; }
  EXPECT_EQ(fo4::set_record_scalar(plugin, record_key, *sound_flags, "16"), fo4::ScalarMutationStatus::updated);
  EXPECT_THROW(fo4::set_record_scalar(plugin, record_key, *weather_chance, "-1"), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::set_record_scalar(plugin, record_key, *weather_chance, "4000000000"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, record_key, *weather_global, fo4::FormKey::parse("00000F45:Patch.esp")),
            fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, record_key, *weather_chance, 1, "250"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, record_key, *weather_chance, 2, "250"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, record_key, *weather_chance, 3, "250"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(sub_bytes(reread, key, "RPLD"), f32_list({1.5f, -2.5f, 3.5f, 4.5f}));
  EXPECT_EQ(sub_bytes(reread, key, "RDSA"), rdsa_bytes(0x00000F44, 16, 0.5f));
  EXPECT_EQ(sub_bytes(reread, key, "RDWT"), concat(rdwt_bytes(0x00000F42, 4000000000u, 0x02000F45), rdwt_bytes(0x00000F4A, 250, 0x00000F4B)));
  EXPECT_EQ(sub_bytes(reread, key, "RDOT"), rdot_bytes(0x00000F40, 3, 0.25f));
  EXPECT_EQ(sub_bytes(reread, key, "RDWT", 1), rdwt_bytes(0x00000F48, 250, 0x00000F49));
}
TEST(RegnRows, RefusesEntryArrayRowsOnAMisalignedPayload) {
  ByteWriter out;
  write_header(out);
  write_grouped_record(out, "REGN", 0x0F20, {{"RDAT", rdat_bytes(3, 0, 0)}, {"RDWT", Bytes(13)}, {"RDSA", Bytes(11)}});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000F20:Patch.esp");
  const auto weather_chance = scalar_row("REGN\\WeatherChance");
  const auto weather = fo4::schema::formlink_field_descriptor( fo4::Signature::from_string("REGN"), "REGN\\Weather");
  ASSERT_TRUE(weather_chance.has_value());
  ASSERT_TRUE(weather.has_value());
  EXPECT_EQ(fo4::record_field_count(plugin, key, "REGN\\WeatherChance"), 0u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *weather_chance, "5"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *weather, fo4::FormKey::parse("00000F46:Fallout4.esm")),
            fo4::FormLinkFieldMutationStatus::subrecord_missing);
  EXPECT_EQ(sub_bytes(plugin, "000F20:Patch.esp", "RDWT"), Bytes(13));
}
TEST(RegnRows, RefusesTwoPayloadsInsideOneEntry) {
  const auto bytes = fo4::test::envnode::make_plugin( {}, {top("REGN", {rec("REGN", 0x0F51, {{"RDAT", bytes_of({3, 0})}, {"RDWT", Bytes(12)},
                                              {"RDWT", Bytes(12)}})})});
  auto plugin = fo4::read_plugin(bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000F51:Patch.esp");
  const auto weather = fo4::schema::formlink_field_descriptor( fo4::Signature::from_string("REGN"), "REGN\\Weather");
  const auto chance = scalar_row("REGN\\WeatherChance");
  ASSERT_TRUE(weather.has_value() && chance.has_value());
  std::vector<std::string> duplicates;
  for (const auto& issue : fo4::schema::preflight_plugin(plugin)) { if (issue.code == "duplicate_scalar_subrecord") duplicates.push_back(issue.path); }
  ASSERT_EQ(duplicates.size(), 1u) << (duplicates.empty() ? std::string{} : duplicates[0]);
  EXPECT_THROW(fo4::set_record_scalar(plugin, key, *chance, 0, "5"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, key, *weather, 0, fo4::FormKey::parse("00000F49:Fallout4.esm")), fo4::schema::FormLinkFieldError);
}
TEST(RegnRows, PayloadsWithoutAnyDataHeaderStillFailClosed) {
  const auto bytes = fo4::test::envnode::make_plugin( {}, {top("REGN", {rec("REGN", 0x0F71, {{"RDWT", Bytes(12)}, {"RDWT", Bytes(12)}})})});
  auto plugin = fo4::read_plugin(bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000F71:Patch.esp");
  const auto chance = scalar_row("REGN\\WeatherChance");
  const auto weather = fo4::schema::formlink_field_descriptor( fo4::Signature::from_string("REGN"), "REGN\\Weather");
  ASSERT_TRUE(chance.has_value() && weather.has_value());
  std::vector<std::string> duplicates;
  for (const auto& issue : fo4::schema::preflight_plugin(plugin)) { if (issue.code == "duplicate_scalar_subrecord") duplicates.push_back(issue.path); }
  ASSERT_EQ(duplicates.size(), 1u) << (duplicates.empty() ? std::string{} : duplicates[0]);
  EXPECT_EQ(duplicates[0], "REGN\\WeatherChance");
  EXPECT_THROW(fo4::record_field_count(plugin, key, "REGN\\WeatherChance"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_scalar(plugin, key, *chance, 0, "5"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, key, *weather, 0, fo4::FormKey::parse("00000F49:Fallout4.esm")), fo4::schema::FormLinkFieldError);
}
TEST(RegnRows, PayloadBeforeTheFirstDataHeaderGetsNoSlot) {
  const auto bytes = fo4::test::envnode::make_plugin( {}, {top("REGN", {rec("REGN", 0x0F61, {{"RDWT", Bytes(12)}, {"RDAT", bytes_of({3, 0})},
                                              {"RDWT", Bytes(12)}})})});
  auto plugin = fo4::read_plugin(bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000F61:Patch.esp");
  const auto chance = scalar_row("REGN\\WeatherChance");
  const auto weather = fo4::schema::formlink_field_descriptor( fo4::Signature::from_string("REGN"), "REGN\\Weather");
  ASSERT_TRUE(chance.has_value());
  ASSERT_TRUE(weather.has_value());
  EXPECT_EQ(fo4::record_field_count(plugin, key, "REGN\\WeatherChance"), 1u);
  EXPECT_EQ(fo4::record_field_count(plugin, key, "REGN\\Weather"), 1u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *chance, 1, "5"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *weather, 1, fo4::FormKey::parse("00000F49:Fallout4.esm")),
            fo4::FormLinkFieldMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *chance, 0, "5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(sub_bytes(plugin, "000F61:Patch.esp", "RDWT"), Bytes(12));
  ByteWriter expected;
  expected.u32(0);
  expected.u32(5);
  expected.u32(0);
  EXPECT_EQ(sub_bytes(plugin, "000F61:Patch.esp", "RDWT", 1), expected.bytes);
}
TEST(RegnRows, AreaAnamIsNotTheOcclusionRow) {
  ByteWriter out;
  write_header(out);
  write_grouped_record(out, "REGN", 0x0F81, {{"RPLI", u32_bytes(80)}, {"RPLD", f32_list({0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f})}, {"ANAM", f32_bytes(7.0f)},
                        {"RDAT", rdat_bytes(5, 0, 60)}, {"ANAM", f32_bytes(0.5f)}});
  write_grouped_record(out, "REGN", 0x0F82, {{"RPLI", u32_bytes(80)}, {"RPLD", f32_list({0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f})}, {"ANAM", f32_bytes(7.0f)}});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000F81:Patch.esp");
  const auto dist = scalar_row("REGN\\OcclusionAccuracyDist");
  ASSERT_TRUE(dist.has_value());
  EXPECT_EQ(fo4::record_field_count(plugin, key, "REGN\\OcclusionAccuracyDist"), 1u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *dist, 0, "1.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *dist, 1, "2.5"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(sub_bytes(plugin, "000F81:Patch.esp", "ANAM"), f32_bytes(7.0f));
  EXPECT_EQ(sub_bytes(plugin, "000F81:Patch.esp", "ANAM", 1), f32_bytes(1.5f));
  EXPECT_EQ(fo4::record_field_count(plugin, fo4::FormKey::parse("000F82:Patch.esp"), "REGN\\OcclusionAccuracyDist"), 0u);
}
}  // namespace
}  // namespace sec_test_regn_rows

namespace sec_test_water_authoring {
namespace {
using namespace fo4::test::water;
constexpr auto k_updated = fo4::ScalarMutationStatus::updated;
constexpr auto k_missing = fo4::ScalarMutationStatus::subrecord_missing;
constexpr auto k_link_updated = fo4::FormLinkFieldMutationStatus::updated;
constexpr auto k_link_missing = fo4::FormLinkFieldMutationStatus::subrecord_missing;
fo4::ScalarMutationStatus text(fo4::Plugin& plugin, std::uint32_t id, const char* path, const char* value) {
  return fo4::set_record_string(plugin, key(id), path, 0, value);
}
bool scalar_refused(fo4::Plugin& plugin, std::uint32_t id, const char* path, const char* value) {
  return refused(plugin, [&] { scalar(plugin, id, path, value); });
}
bool link_refused(fo4::Plugin& plugin, std::uint32_t id, const char* path, const fo4::FormKey& target) {
  return refused(plugin, [&] { link(plugin, id, path, target); });
}
}
TEST(WaterAuthoring, VisualFloatsAndColorBytesWriteOnlyTheirBytes) {
  auto plugin = read(build(fixture()));
  const auto before = snapshot(plugin);
  auto want = visual(201);
  EXPECT_EQ(scalar(plugin, k_full, "WATR\\DepthAmount", "4096"), k_updated);
  put_f32(want, 0, 4096.0f);
  EXPECT_EQ(scalar(plugin, k_full, "WATR\\ShallowColorGreen", "200"), k_updated);
  want[5] = std::byte{200};
  EXPECT_EQ(scalar(plugin, k_full, "WATR\\UnderwaterColorBlue", "7"), k_updated);
  want[38] = std::byte{7};
  EXPECT_EQ(scalar(plugin, k_full, "WATR\\ReflectionColorRed", "0"), k_updated);
  want[96] = std::byte{0};
  EXPECT_EQ(scalar(plugin, k_full, "WATR\\DisplacementStartingSize", "0.05"), k_updated);
  put_f32(want, 92, 0.05f);
  EXPECT_EQ(scalar(plugin, k_full, "WATR\\Layer2UVScale", "50"), k_updated);
  put_f32(want, 168, 50.0f);
  EXPECT_EQ(scalar(plugin, k_full, "WATR\\Layer3NoiseFalloff", "250"), k_updated);
  put_f32(want, 184, 250.0f);
  EXPECT_EQ(scalar(plugin, k_full, "WATR\\SiltAmount", "0.75"), k_updated);
  put_f32(want, 188, 0.75f);
  EXPECT_EQ(scalar(plugin, k_full, "WATR\\LightColorBlue", "9"), k_updated);
  want[194] = std::byte{9};
  EXPECT_EQ(scalar(plugin, k_full, "WATR\\DarkColorRed", "11"), k_updated);
  want[196] = std::byte{11};
  EXPECT_EQ(scalar(plugin, k_full, "WATR\\ScreenSpaceReflections", "0"), k_updated);
  want[200] = std::byte{0};
  EXPECT_EQ(payload(plugin, k_full, "DNAM"), want);
  EXPECT_TRUE(scalar_refused(plugin, k_full, "WATR\\ShallowColorRed", "256"));
  EXPECT_TRUE(scalar_refused(plugin, k_full, "WATR\\ScreenSpaceReflections", "2"));
  EXPECT_TRUE(scalar_refused(plugin, k_full, "WATR\\DepthAmount", "2000000000"));
  EXPECT_TRUE(scalar_refused(plugin, k_full, "WATR\\Flags", "256"));
  EXPECT_EQ(scalar(plugin, k_full, "WATR\\Flags", "5"), k_updated);
  EXPECT_EQ(scalar(plugin, k_full, "WATR\\OpacityUnused", "100"), k_updated);
  EXPECT_EQ(scalar(plugin, k_full, "WATR\\LinearVelocityZ", "-3.5"), k_updated);
  EXPECT_EQ(scalar(plugin, k_full, "WATR\\AngularVelocityX", "0.25"), k_updated);
  EXPECT_EQ(scalar(plugin, k_bare, "WATR\\OpacityUnused", "1"), k_missing);
  EXPECT_EQ(scalar(plugin, k_bare, "WATR\\LinearVelocityX", "1"), k_missing);
  EXPECT_EQ(payload(plugin, k_full, "FNAM"), hex("05"));
  EXPECT_EQ(payload(plugin, k_full, "ANAM"), hex("64"));
  EXPECT_EQ(payload(plugin, k_full, "NAM0"), f32s({1.0f, 2.0f, -3.5f}));
  EXPECT_EQ(payload(plugin, k_full, "NAM1"), f32s({0.25f, 5.0f, 6.0f}));
  const auto reloaded = reload(plugin);
  for (const auto& [record, bytes] : snapshot(reloaded)) {
    if (record != key(k_full)) { EXPECT_EQ(before.at(record), bytes) << record.to_string(); }
  }
  EXPECT_EQ(order(reloaded, k_full), order(read(build(fixture())), k_full));
  EXPECT_EQ(payload(reloaded, k_full, "GNAM"), filled(12, 0xAB));
  EXPECT_TRUE(authoring_clean(reloaded, key(k_full)));
  with_saved_water(reloaded, k_full, [](const fo4::env::WaterData& water) {
    ASSERT_TRUE(water.visual.has_value());
    EXPECT_FLOAT_EQ(water.visual->fog_depth_amount, 4096.0f);
    EXPECT_EQ(water.visual->fog_shallow_color.green, 200);
    EXPECT_EQ(water.visual->fog_underwater_color.blue, 7);
    EXPECT_FLOAT_EQ(water.visual->noise[1].uv_scale, 50.0f);
    EXPECT_FLOAT_EQ(water.visual->silt_amount.value_or(0.0f), 0.75f);
    EXPECT_EQ(water.visual->silt_light_color->blue, 9);
    EXPECT_EQ(water.visual->silt_dark_color->red, 11);
    EXPECT_EQ(water.visual->screen_space_reflections, std::optional<bool>{false});
    EXPECT_EQ(water.flags, std::optional<std::uint8_t>{5});
    EXPECT_FLOAT_EQ((*water.linear_velocity)[2], -3.5f);
  });
}
TEST(WaterAuthoring, TailFieldsFollowThePrefixRuleOnA188ByteVisualBlock) {
  auto plugin = read(build(fixture()));
  const auto original = payload(plugin, k_short, "DNAM");
  for (const char* path : {"WATR\\SiltAmount", "WATR\\LightColorRed", "WATR\\LightColorBlue", "WATR\\DarkColorRed",
                           "WATR\\DarkColorBlue", "WATR\\ScreenSpaceReflections"}) { EXPECT_EQ(scalar(plugin, k_short, path, "1"), k_missing) << path; }
  EXPECT_EQ(payload(plugin, k_short, "DNAM"), original);
  EXPECT_EQ(scalar(plugin, k_short, "WATR\\Layer3NoiseFalloff", "123"), k_updated);
  EXPECT_EQ(scalar(plugin, k_short, "WATR\\DepthAmount", "1"), k_updated);
  auto want = original;
  put_f32(want, 184, 123.0f);
  put_f32(want, 0, 1.0f);
  EXPECT_EQ(payload(plugin, k_short, "DNAM"), want);
  EXPECT_EQ(payload(plugin, k_short, "DNAM").size(), 188u);
}
TEST(WaterAuthoring, ScreenSpaceReflectionsIsRefusedBelow201BytesAndEditableAt201) {
  for (std::size_t size = 189; size <= 200; ++size) {
    auto entries = fixture();
    for (auto& [name, data] : entries[2].subs) {
      if (name == "DNAM") { data = visual(size); }
    }
    auto plugin = read(build(entries));
    const auto original = fo4::write_plugin(plugin);
    SCOPED_TRACE(std::to_string(size));
    EXPECT_EQ(scalar(plugin, k_bare, "WATR\\ScreenSpaceReflections", "0"), k_missing);
    EXPECT_EQ(fo4::write_plugin(plugin), original);
    EXPECT_EQ(payload(plugin, k_bare, "DNAM"), visual(size));
  }
  auto plugin = read(build(fixture()));
  EXPECT_EQ(scalar(plugin, k_bare, "WATR\\ScreenSpaceReflections", "0"), k_updated);
  auto want = visual(201);
  want[200] = std::byte{0};
  EXPECT_EQ(payload(plugin, k_bare, "DNAM"), want);
}
TEST(WaterAuthoring, SiltFieldsRequireTheCompleteOptionalStruct) {
  for (std::size_t size = 188; size <= 201; ++size) {
    auto entries = fixture();
    for (auto& [name, data] : entries[2].subs) {
      if (name == "DNAM") { data = visual(size); }
    }
    auto plugin = read(build(entries));
    const auto original = fo4::write_plugin(plugin);
    for (const char* path : {"WATR\\SiltAmount", "WATR\\LightColorRed", "WATR\\LightColorGreen",
                            "WATR\\LightColorBlue", "WATR\\DarkColorRed", "WATR\\DarkColorGreen", "WATR\\DarkColorBlue"}) {
      SCOPED_TRACE(std::to_string(size) + ' ' + path);
      EXPECT_EQ(scalar(plugin, k_bare, path, "1"), size < 200 ? k_missing : k_updated);
      const auto field = fo4::schema::scalar_field_descriptor(path);
      ASSERT_TRUE(field.has_value());
      EXPECT_EQ(fo4::schema::scalar_field_bytes(payload(plugin, k_bare, "DNAM"), field->scalar).empty(), size < 200);
      if (size < 200) {
        EXPECT_EQ(fo4::write_plugin(plugin), original);
        auto raw = payload(plugin, k_bare, "DNAM");
        const auto before = raw;
        EXPECT_THROW(fo4::schema::patch_scalar_field(raw, field->scalar, fo4::schema::encode_scalar("1", field->scalar)), fo4::schema::ScalarError);
        EXPECT_EQ(raw, before);
      }
    }
  }
}
TEST(WaterAuthoring, StringsWriteAndTheLocalizedNameIsRefusedInALocalizedPlugin) {
  auto plugin = read(build(fixture()));
  EXPECT_EQ(text(plugin, k_full, "WATR\\Layer1NoiseTexture", "water\\new.dds"), k_updated);
  EXPECT_EQ(text(plugin, k_full, "WATR\\Layer3NoiseTexture", ""), k_updated);
  EXPECT_EQ(text(plugin, k_full, "WATR\\Name", "Pond"), k_updated);
  EXPECT_EQ(text(plugin, k_bare, "WATR\\Layer2NoiseTexture", "x.dds"), k_missing);
  EXPECT_EQ(text(plugin, k_bare, "WATR\\Name", "x"), k_missing);
  EXPECT_EQ(payload(plugin, k_full, "NAM2"), zstr("water\\new.dds"));
  EXPECT_EQ(payload(plugin, k_full, "NAM4"), zstr(""));
  EXPECT_EQ(payload(plugin, k_full, "FULL"), zstr("Pond"));
  EXPECT_TRUE(refused(plugin, [&] { scalar(plugin, k_full, "WATR\\Name", "x"); }));
  auto localized = read(build(fixture(), k_tes4_localized));
  EXPECT_TRUE(refused(localized, [&] { text(localized, k_full, "WATR\\Name", "Pond"); }));
  EXPECT_EQ(text(localized, k_full, "WATR\\Layer2NoiseTexture", "water\\l.dds"), k_updated);
  EXPECT_EQ(fo4::add_record_subrecord(localized, key(k_bare), sig("FULL")), fo4::SubrecordAddStatus::no_default);
}
TEST(WaterAuthoring, LinksCheckTargetTypesAndNullability) {
  auto plugin = read(build(fixture()));
  EXPECT_EQ(link(plugin, k_full, "WATR\\MaterialUnused", key(k_matt)), fo4::FormLinkFieldMutationStatus::unchanged);
  EXPECT_EQ(link(plugin, k_full, "WATR\\OpenSound", fo4::FormKey{}), k_link_updated);
  EXPECT_EQ(link(plugin, k_full, "WATR\\ConsumeSpell", key(k_spel)), fo4::FormLinkFieldMutationStatus::unchanged);
  EXPECT_EQ(link(plugin, k_short, "WATR\\ContactSpell", key(k_spel)), k_link_missing);
  EXPECT_EQ(link(plugin, k_short, "WATR\\OpenSound", key(k_sndr)), k_link_missing);
  EXPECT_EQ(payload(plugin, k_full, "SNAM"), words({0}));
  EXPECT_EQ(link(plugin, k_full, "WATR\\OpenSound", key(k_sndr)), k_link_updated);
  for (const char* path : {"WATR\\MaterialUnused", "WATR\\ConsumeSpell", "WATR\\ContactSpell", "WATR\\ImageSpace"}) {
    EXPECT_TRUE(link_refused(plugin, k_full, path, fo4::FormKey{})) << path;
    EXPECT_TRUE(link_refused(plugin, k_full, path, key(k_misc))) << path;
  }
  EXPECT_TRUE(link_refused(plugin, k_full, "WATR\\OpenSound", key(k_spel)));
  EXPECT_TRUE(link_refused(plugin, k_full, "WATR\\ImageSpace", key(k_spel)));
  EXPECT_TRUE(link_refused(plugin, k_full, "WATR\\ImageSpace", fo4::FormKey{fo4::PluginKey::from_filename("Other.esm"), fo4::LocalFormId{0x900}}));
  EXPECT_EQ(link(plugin, k_short, "WATR\\ImageSpace", key(k_imgs)), fo4::FormLinkFieldMutationStatus::unchanged);
  EXPECT_TRUE(authoring_clean(reload(plugin), key(k_full)));
}
TEST(WaterAuthoring, OptionalSubrecordsAddAndRemoveAtTheirSchemaPosition) {
  auto plugin = read(build(fixture()));
  for (const char* name : {"NAM4", "SNAM", "NAM0", "FULL", "ANAM", "NAM2", "NAM1", "NAM3"}) {
    EXPECT_EQ(fo4::add_record_subrecord(plugin, key(k_bare), sig(name)), fo4::SubrecordAddStatus::added) << name;
  }
  EXPECT_EQ(order(plugin, k_bare), (Order{"EDID", "FULL", "ANAM", "FNAM", "SNAM", "DNAM", "NAM0", "NAM1", "NAM2", "NAM3", "NAM4"}));
  EXPECT_EQ(payload(plugin, k_bare, "SNAM"), words({0}));
  EXPECT_EQ(payload(plugin, k_bare, "NAM0"), filled(12, 0));
  EXPECT_EQ(payload(plugin, k_bare, "ANAM"), hex("00"));
  EXPECT_EQ(payload(plugin, k_bare, "FULL"), zstr(""));
  EXPECT_EQ(fo4::add_record_subrecord(plugin, key(k_bare), sig("SNAM")), fo4::SubrecordAddStatus::already_present);
  for (const char* name : {"TNAM", "XNAM", "YNAM", "INAM", "DATA", "GNAM"}) {
    EXPECT_EQ(fo4::add_record_subrecord(plugin, key(k_bare), sig(name)), fo4::SubrecordAddStatus::no_default) << name;
  }
  EXPECT_EQ(fo4::add_record_subrecord(plugin, key(k_bare), sig("XXXX")), fo4::SubrecordAddStatus::not_authorable);
  EXPECT_EQ(link(plugin, k_bare, "WATR\\OpenSound", key(k_sndr)), k_link_updated);
  EXPECT_EQ(scalar(plugin, k_bare, "WATR\\LinearVelocityY", "2"), k_updated);
  EXPECT_EQ(text(plugin, k_bare, "WATR\\Layer3NoiseTexture", "n.dds"), k_updated);
  for (const char* required : {"FNAM", "DNAM"}) {
    EXPECT_EQ(fo4::remove_record_subrecord(plugin, key(k_bare), sig(required), 0), fo4::SubrecordRemoveStatus::below_minimum) << required;
  }
  for (const char* name : {"FULL", "ANAM", "TNAM", "SNAM", "XNAM", "YNAM", "INAM", "DATA", "GNAM", "NAM0", "NAM1", "NAM2", "NAM3", "NAM4"}) {
    EXPECT_EQ(fo4::remove_record_subrecord(plugin, key(k_full), sig(name), 0), fo4::SubrecordRemoveStatus::removed) << name;
  }
  EXPECT_EQ(fo4::remove_record_subrecord(plugin, key(k_full), sig("NAM4"), 0), fo4::SubrecordRemoveStatus::absent);
  EXPECT_EQ(order(plugin, k_full), (Order{"EDID", "FNAM", "DNAM"}));
  EXPECT_EQ(fo4::add_record_subrecord(plugin, key(k_short), sig("SNAM")), fo4::SubrecordAddStatus::added);
  EXPECT_EQ(order(plugin, k_short), (Order{"EDID", "ANAM", "FNAM", "SNAM", "XNAM", "INAM", "DATA", "DNAM", "GNAM", "NAM0", "NAM1", "NAM2", "NAM3", "NAM4"}));
  const auto reloaded = reload(plugin);
  for (const auto id : {k_full, k_short, k_bare}) { EXPECT_TRUE(authoring_clean(reloaded, key(id))) << id; }
  with_saved_water(reloaded, k_bare, [](const fo4::env::WaterData& water) {
    EXPECT_EQ(water.noise_textures[0], std::optional<std::string_view>{""});
    EXPECT_EQ(water.noise_textures[2], std::optional<std::string_view>{"n.dds"});
    EXPECT_FLOAT_EQ((*water.linear_velocity)[1], 2.0f);
  });
}
TEST(WaterAuthoring, UnknownSubrecordsBlockAddButKeepFieldEdits) {
  auto entries = fixture();
  entries[2].subs.push_back({"XUNK", filled(3, 9)});
  auto plugin = read(build(entries));
  EXPECT_EQ(fo4::add_record_subrecord(plugin, key(k_bare), sig("NAM2")), fo4::SubrecordAddStatus::unknown_order);
  EXPECT_EQ(scalar(plugin, k_bare, "WATR\\DepthAmount", "60"), k_updated);
  EXPECT_EQ(payload(reload(plugin), k_bare, "XUNK"), filled(3, 9));
}
TEST(WaterAuthoring, CreatesFromTheXEditDefaults) {
  for (const std::uint32_t flags : {0u, k_tes4_localized}) {
    auto plugin = read(build({}, flags));
    const auto created = fo4::create_record(plugin, sig("WATR"), "NewWater");
    ASSERT_EQ(created.status, fo4::RecordCreateStatus::created) << flags;
    const auto id = created.key.local().value();
    EXPECT_EQ(order(plugin, id), (Order{"EDID", "FNAM", "DNAM"}));
    EXPECT_EQ(payload(plugin, id, "FNAM"), hex("00"));
    const auto dnam = payload(plugin, id, "DNAM");
    ASSERT_EQ(dnam.size(), 201u);
    EXPECT_TRUE(authoring_clean(plugin, created.key));
    ASSERT_EQ(fo4::add_record_subrecord(plugin, created.key, sig("NAM2")), fo4::SubrecordAddStatus::added);
    ASSERT_EQ(fo4::set_record_string(plugin, created.key, "WATR\\Layer1NoiseTexture", 0, "water\\c.dds"), k_updated);
    EXPECT_EQ(fo4::add_record_subrecord(plugin, created.key, sig("FULL")), flags == 0 ? fo4::SubrecordAddStatus::added : fo4::SubrecordAddStatus::no_default);
    with_saved_water(plugin, id, [](const fo4::env::WaterData& water) {
      ASSERT_TRUE(water.visual.has_value());
      const auto& v = *water.visual;
      EXPECT_FLOAT_EQ(v.fog_depth_amount, 8192.0f);
      EXPECT_FLOAT_EQ(v.fog_color_shallow_range, 0.6f);
      EXPECT_FLOAT_EQ(v.fog_color_deep_range, 0.3f);
      EXPECT_FLOAT_EQ(v.fog_shallow_alpha, 0.0f);
      EXPECT_FLOAT_EQ(v.fog_deep_alpha, 1.0f);
      EXPECT_FLOAT_EQ(v.fog_alpha_deep_range, 0.5f);
      EXPECT_FLOAT_EQ(v.fog_underwater_far, 1000.0f);
      EXPECT_FLOAT_EQ(v.deep_normal_falloff, 0.75f);
      EXPECT_FLOAT_EQ(v.fresnel_amount, 0.025f);
      EXPECT_FLOAT_EQ(v.displacement_falloff, 0.985f);
      EXPECT_FLOAT_EQ(v.displacement_dampener, 10.0f);
      EXPECT_FLOAT_EQ(v.displacement_starting_size, 0.05f);
      EXPECT_FLOAT_EQ(v.sun_specular_power, 50.0f);
      EXPECT_FLOAT_EQ(v.interior_specular_radius, 100000.0f);
      EXPECT_FLOAT_EQ(v.interior_specular_power, 100.0f);
      for (const auto& layer : v.noise) {
        EXPECT_FLOAT_EQ(layer.wind_speed, 0.0f);
        EXPECT_FLOAT_EQ(layer.uv_scale, 100.0f);
        EXPECT_FLOAT_EQ(layer.noise_falloff, 300.0f);
      }
      EXPECT_EQ(v.fog_shallow_color.red + v.fog_deep_color.green + v.reflection_color.blue, 0);
      EXPECT_FLOAT_EQ(v.silt_amount.value_or(-1.0f), 0.0f);
      ASSERT_TRUE(v.silt_dark_color.has_value());
      EXPECT_EQ(v.silt_dark_color->red, 0);
      EXPECT_EQ(v.screen_space_reflections, std::optional<bool>{true});
      EXPECT_EQ(water.flags, std::optional<std::uint8_t>{0});
      EXPECT_EQ(water.noise_textures[0], std::optional<std::string_view>{"water\\c.dds"});
    });
  }
}
TEST(WaterReader, SiltIsAllOrNothingLikeXEdit) {
  for (const std::size_t size : {188u, 192u, 196u, 199u, 200u, 201u}) {
    auto entries = fixture();
    for (auto& [name, data] : entries[2].subs) {
      if (name == "DNAM") { data = visual(size); }
    }
    with_saved_water(read(build(entries)), k_bare, [size](const fo4::env::WaterData& water) {
      ASSERT_TRUE(water.visual.has_value()) << size;
      const auto& v = *water.visual;
      EXPECT_FLOAT_EQ(v.noise[2].noise_falloff, 184.5f) << size;
      EXPECT_EQ(v.silt_amount.has_value(), size >= 200) << size;
      EXPECT_EQ(v.silt_light_color.has_value(), size >= 200) << size;
      EXPECT_EQ(v.silt_dark_color.has_value(), size >= 200) << size;
      EXPECT_EQ(v.screen_space_reflections.has_value(), size == 201) << size;
      if (size >= 200) {
        EXPECT_FLOAT_EQ(*v.silt_amount, 188.5f);
        EXPECT_EQ(v.silt_light_color->green, 0x20);
      }
    });
  }
  for (const std::size_t size : {187u, 202u}) {
    auto entries = fixture();
    for (auto& [name, data] : entries[2].subs) {
      if (name == "DNAM") { data = visual(size); }
    }
    EXPECT_THROW(with_saved_water(read(build(entries)), k_bare, [](const fo4::env::WaterData&) {}), fo4::env::WorldDecodeError) << size;
  }
}
TEST(WaterAuthoring, UnmodifiedWaterRecordsRoundTripByteIdentical) {
  const auto original = build({{"WATR", k_full, full_water(), 131}, {"WATR", k_short, short_water(), 122}});
  auto plugin = read(original);
  EXPECT_EQ(payload(plugin, k_full, "DNAM").size(), 201u);
  EXPECT_EQ(payload(plugin, k_short, "DNAM").size(), 188u);
  plugin.original_range.clear();
  fo4::visit_records(plugin, [](auto& record) { record.original_range.clear(); });
  const auto bytes = fo4::write_plugin(plugin);
  ASSERT_EQ(bytes.size(), original.size());
  EXPECT_EQ(std::memcmp(bytes.data(), original.data(), bytes.size()), 0);
  EXPECT_EQ(order(read(bytes), k_full), order(plugin, k_full));
}
}  // namespace sec_test_water_authoring
