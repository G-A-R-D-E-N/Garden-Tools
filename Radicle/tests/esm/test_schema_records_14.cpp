#include "esm_test_helpers.hpp"
#include "esm_record_schema_fixture.hpp"
#include "fo4/forms/ui_records.hpp"
#include "fo4/forms/settlement_blueprint.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/schema/form_links.hpp"
#include <limits>

namespace sec_test_wp9_link_rows {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes;
namespace {
struct Item {
  std::string_view record;
  std::string_view key;
  std::uint32_t self_raw;
  std::string_view path;
  std::string_view subrecord;
  std::uint32_t initial_raw;
  std::uint32_t remapped_raw;
};
constexpr std::uint32_t k_retarget_raw = 0x01000A20;
constexpr Item k_items[] = {
    {"NPC_", "000A01:Patch.esp", 0x02000A01, "NPC_\\Race", "RNAM", 0x00000A10, 0x01000A10},
    {"WEAP", "000B01:Patch.esp", 0x02000B01, "WEAP\\ImpactDataSet", "INAM", 0x00000B10, 0x01000B10},
    {"RACE", "000C01:Patch.esp", 0x02000C01, "RACE\\UnarmedWeapon", "UNWP", 0x00000C10, 0x01000C10},
    {"HAZD", "000D01:Patch.esp", 0x02000D01, "HAZD\\ImageSpaceModifier", "MNAM", 0x00000D10, 0x01000D10}, };
ByteWriter make_plugin() {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 4, 0x900, 1.0f, 0);
  for (const auto& item : k_items) {
    const auto group = fo4::test::begin_group(out, item.record, 0);
    const auto record = fo4::test::begin_record(out, item.record, 0, item.self_raw);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"Radicle\0", 8});
    fo4::test::write_subrecord(out, item.subrecord, u32_bytes(item.initial_raw));
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
  }
  return out;
}
std::uint32_t link_raw(const fo4::Plugin& plugin, std::string_view key, std::string_view subrecord) {
  const auto record = fo4::FormKey::parse(key);
  for (const auto& hit : fo4::collect_form_links(plugin)) {
    if (hit.record == record && hit.subrecord.to_string() == subrecord) { return hit.raw.value(); }
  }
  ADD_FAILURE() << key << ' ' << subrecord;
  return 0;
}
Bytes subrecord_data(const fo4::Plugin& plugin, std::string_view key, std::string_view subrecord) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return {};
  }
  for (const auto& sub : record->subrecords) { if (sub.signature.to_string() == subrecord) return sub.data; }
  ADD_FAILURE() << subrecord;
  return {};
}
std::size_t link_index(const fo4::Record& record, std::string_view subrecord) {
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) { if (record.subrecords[i].signature.to_string() == subrecord) return i; }
  ADD_FAILURE() << subrecord;
  return 0;
}
}  // namespace
TEST(WP9LinkRows, NewRowsReadAndRetargetThroughFieldApi) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  for (const auto& item : k_items) {
    SCOPED_TRACE(item.path);
    const auto field = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string(item.record), item.path);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->subrecord, fo4::Signature::from_string(item.subrecord));
    EXPECT_EQ(field->offset, 0u);
    EXPECT_EQ(field->payload_sizes[0], 4u);
    EXPECT_EQ(link_raw(plugin, item.key, item.subrecord), item.initial_raw);
    EXPECT_EQ(fo4::set_record_formlink_field(plugin, fo4::FormKey::parse(item.key), *field, fo4::FormKey::parse("000A20:Objects.esp")),
              fo4::FormLinkFieldMutationStatus::updated);
  }
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  for (const auto& item : k_items) {
    SCOPED_TRACE(item.path);
    EXPECT_EQ(link_raw(reread, item.key, item.subrecord), k_retarget_raw);
  }
}
TEST(WP9LinkRows, NewRowsFollowMasterReorder) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  for (const auto& item : k_items) {
    SCOPED_TRACE(item.path);
    const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(item.key));
    ASSERT_NE(record, nullptr);
    const auto offsets = fo4::schema::schema_formlink_offsets(*record);
    ASSERT_EQ(offsets.size(), record->subrecords.size());
    EXPECT_EQ(offsets[link_index(*record, item.subrecord)], std::vector<std::size_t>{0});
  }
  const std::vector<fo4::PluginKey> masters{fo4::PluginKey::from_filename("Objects.esp"), fo4::PluginKey::from_filename("Fallout4.esm")};
  plugin = fo4::remap_plugin_masters(std::move(plugin), masters);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  for (const auto& item : k_items) {
    SCOPED_TRACE(item.path);
    EXPECT_EQ(link_raw(reread, item.key, item.subrecord), item.remapped_raw);
  }
}
TEST(WP9LinkRows, NullTargetFollowsXEditNullability) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto required = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("NPC_"), "NPC_\\Race");
  ASSERT_TRUE(required.has_value());
  EXPECT_FALSE(required->nullable);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, fo4::FormKey::parse("000A01:Patch.esp"), *required, fo4::FormKey{}), fo4::schema::FormLinkFieldError);
  EXPECT_EQ(subrecord_data(plugin, "000A01:Patch.esp", "RNAM"), u32_bytes(0x00000A10));
  const auto optional = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("HAZD"), "HAZD\\ImageSpaceModifier");
  ASSERT_TRUE(optional.has_value());
  EXPECT_TRUE(optional->nullable);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, fo4::FormKey::parse("000D01:Patch.esp"), *optional, fo4::FormKey{}),
            fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_data(reread, "000D01:Patch.esp", "MNAM"), u32_bytes(0));
  EXPECT_EQ(subrecord_data(reread, "000A01:Patch.esp", "RNAM"), u32_bytes(0x00000A10));
}
}  // namespace sec_test_wp9_link_rows

namespace sec_test_wp9_bounds_model_rows {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes; using fo4::test::esm::zstr;
namespace {
constexpr std::string_view k_bounds_records[] = {
    "ADDN", "ASPC", "BNDS", "CMPO", "DUAL", "ENCH", "EXPL", "FLOR", "GRAS", "HAZD", "LIGH",
    "LVLI", "LVLN", "LVSP", "NOTE", "PKIN", "PROJ", "SOUN", "SPEL", "STAT", "TREE", "TXST"};
constexpr std::string_view k_bound_names[] = {"BoundMinX", "BoundMinY", "BoundMinZ", "BoundMaxX", "BoundMaxY", "BoundMaxZ"};
constexpr std::size_t k_bound_offsets[] = {0, 2, 4, 6, 8, 10};
Bytes i16_bytes(std::initializer_list<std::int16_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u16(static_cast<std::uint16_t>(value));
  return out.bytes;
}
void add_record(ByteWriter& out, std::string_view signature, std::uint32_t local, std::string_view subrecord, const Bytes& data) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, 0x02000000u | local);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Radicle\0", 8});
  fo4::test::write_subrecord(out, subrecord, data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
ByteWriter make_plugin() {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 4, 0x900, 1.0f, 0);
  add_record(out, "ADDN", 0xE01, "OBND", i16_bytes({-1, -2, -3, 4, 5, 6}));
  add_record(out, "SOUN", 0xE02, "OBND", i16_bytes({-1, -2, -3, 4, 5, 6}));
  add_record(out, "ANIO", 0xE03, "MODL", zstr("Meshes\\Old.nif"));
  add_record(out, "FLOR", 0xE04, "MODS", u32_bytes(0x00000E10));
  return out;
}
std::uint32_t link_raw(const fo4::Plugin& plugin, std::string_view key, std::string_view subrecord) {
  const auto record = fo4::FormKey::parse(key);
  for (const auto& hit : fo4::collect_form_links(plugin)) {
    if (hit.record == record && hit.subrecord.to_string() == subrecord) { return hit.raw.value(); }
  }
  ADD_FAILURE() << key << ' ' << subrecord;
  return 0;
}
Bytes subrecord_data(const fo4::Plugin& plugin, std::string_view key, std::string_view subrecord) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return {};
  }
  for (const auto& sub : record->subrecords) { if (sub.signature.to_string() == subrecord) return sub.data; }
  ADD_FAILURE() << subrecord;
  return {};
}
}  // namespace
TEST(WP9BoundsModelRows, OBNDBoundReadsAndWritesOnTwoNewRecords) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const std::string_view paths[] = {"ADDN\\BoundMaxY", "SOUN\\BoundMinZ"};
  const std::string_view keys[] = {"000E01:Patch.esp", "000E02:Patch.esp"};
  const std::string_view initial[] = {"5", "-3"};
  for (std::size_t i = 0; i < 2; ++i) {
    SCOPED_TRACE(paths[i]);
    const auto field = fo4::schema::scalar_field_descriptor(paths[i]);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->scalar.subrecord, fo4::Signature::from_string("OBND"));
    EXPECT_TRUE(field->scalar.embedded);
    EXPECT_EQ(field->scalar.payload_size, 12u);
    const auto data = subrecord_data(plugin, keys[i], "OBND");
    EXPECT_EQ(fo4::schema::decode_scalar(fo4::schema::scalar_field_bytes(data, field->scalar), field->scalar), initial[i]);
    EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse(keys[i]), *field, "-7"), fo4::ScalarMutationStatus::updated);
  }
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_data(reread, "000E01:Patch.esp", "OBND"), i16_bytes({-1, -2, -3, 4, -7, 6}));
  EXPECT_EQ(subrecord_data(reread, "000E02:Patch.esp", "OBND"), i16_bytes({-1, -2, -7, 4, 5, 6}));
}
TEST(WP9BoundsModelRows, ModelPathReadsAndWritesOnOneRecord) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("ANIO"), "ANIO\\Model");
  ASSERT_TRUE(field.has_value());
  EXPECT_EQ(field->scalar.subrecord, fo4::Signature::from_string("MODL"));
  const auto data = subrecord_data(plugin, "000E03:Patch.esp", "MODL");
  EXPECT_EQ(fo4::schema::decode_scalar(fo4::schema::scalar_field_bytes(data, field->scalar), field->scalar), "Meshes\\Old.nif");
  EXPECT_EQ(fo4::set_record_string(plugin, fo4::FormKey::parse("000E03:Patch.esp"), "ANIO\\Model", 0, "Meshes\\New.nif"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_data(reread, "000E03:Patch.esp", "MODL"), zstr("Meshes\\New.nif"));
}
TEST(WP9BoundsModelRows, MaterialSwapRetargetsOnOneRecord) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto field = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("FLOR"), "FLOR\\MaterialSwap");
  ASSERT_TRUE(field.has_value());
  EXPECT_EQ(field->subrecord, fo4::Signature::from_string("MODS"));
  EXPECT_EQ(field->offset, 0u);
  EXPECT_FALSE(field->nullable);
  EXPECT_EQ(field->payload_sizes[0], 4u);
  EXPECT_EQ(link_raw(plugin, "000E04:Patch.esp", "MODS"), 0x00000E10u);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, fo4::FormKey::parse("000E04:Patch.esp"), *field, fo4::FormKey::parse("000E20:Objects.esp")),
            fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(link_raw(reread, "000E04:Patch.esp", "MODS"), 0x01000E20u);
}
TEST(WP9BoundsModelRows, EveryListedRecordHasSixBoundPaths) {
  for (const auto record : k_bounds_records) {
    for (std::size_t i = 0; i < 6; ++i) {
      const std::string path = std::string(record) + "\\" + std::string(k_bound_names[i]);
      SCOPED_TRACE(path);
      const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string(record), path);
      ASSERT_TRUE(field.has_value());
      EXPECT_EQ(field->scalar.subrecord, fo4::Signature::from_string("OBND"));
      EXPECT_EQ(field->scalar.offset, k_bound_offsets[i]);
      EXPECT_EQ(field->scalar.payload_size, 12u);
    }
  }
}
}  // namespace sec_test_wp9_bounds_model_rows

namespace sec_test_wp9_misc_rows_a {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes;
namespace {
struct Sub {
  std::string_view signature;
  Bytes data;
};
struct ColorItem {
  std::string_view record;
  std::string_view path;
  std::size_t offset;
  std::string_view initial;
};
constexpr ColorItem k_colors[] = {
    {"ACTI", "ACTI\\MarkerColorRed", 0, "1"}, {"ACTI", "ACTI\\MarkerColorGreen", 1, "2"}, {"ACTI", "ACTI\\MarkerColorBlue", 2, "3"},
    {"FLOR", "FLOR\\MarkerColorRed", 0, "1"}, {"FLOR", "FLOR\\MarkerColorGreen", 1, "2"}, {"FLOR", "FLOR\\MarkerColorBlue", 2, "3"}, };
Bytes marker_color() {
  return {std::byte{1}, std::byte{2}, std::byte{3}, std::byte{0}};
}
void add_record(ByteWriter& out, std::string_view signature, std::uint32_t local, const std::vector<Sub>& subs) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, 0x02000000u | local);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Radicle\0", 8});
  for (const auto& sub : subs) fo4::test::write_subrecord(out, sub.signature, sub.data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
ByteWriter make_plugin() {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 4, 0x900, 1.0f, 0);
  add_record(out, "ACTI", 0xF01, {{"PNAM", marker_color()}, {"STCP", u32_bytes(0x00000F30)}});
  add_record(out, "FLOR", 0xF02, {{"PNAM", marker_color()}, {"PTRN", u32_bytes(0x00000F31)}});
  return out;
}
std::uint32_t link_raw(const fo4::Plugin& plugin, std::string_view key, std::string_view subrecord) {
  const auto record = fo4::FormKey::parse(key);
  for (const auto& hit : fo4::collect_form_links(plugin)) {
    if (hit.record == record && hit.subrecord.to_string() == subrecord) { return hit.raw.value(); }
  }
  ADD_FAILURE() << key << ' ' << subrecord;
  return 0;
}
Bytes subrecord_data(const fo4::Plugin& plugin, std::string_view key, std::string_view subrecord) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return {};
  }
  for (const auto& sub : record->subrecords) { if (sub.signature.to_string() == subrecord) return sub.data; }
  ADD_FAILURE() << subrecord;
  return {};
}
}  // namespace
TEST(WP9MiscRowsA, MarkerColorRowsDecodeAndWriteOnActiAndFlor) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto edited = Bytes{std::byte{9}, std::byte{9}, std::byte{9}, std::byte{0}};
  for (const auto& item : k_colors) {
    SCOPED_TRACE(item.path);
    const auto record = fo4::Signature::from_string(item.record);
    const auto field = fo4::schema::scalar_field_descriptor(record, item.path);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->scalar.subrecord, fo4::Signature::from_string("PNAM"));
    EXPECT_EQ(field->scalar.offset, item.offset);
    EXPECT_EQ(field->scalar.payload_size, 4u);
    const auto key = std::string(item.record == "ACTI" ? "000F01:Patch.esp" : "000F02:Patch.esp");
    const auto data = subrecord_data(plugin, key, "PNAM");
    EXPECT_EQ(fo4::schema::decode_scalar(fo4::schema::scalar_field_bytes(data, field->scalar), field->scalar), item.initial);
    EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse(key), *field, "9"), fo4::ScalarMutationStatus::updated);
  }
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_data(reread, "000F01:Patch.esp", "PNAM"), edited);
  EXPECT_EQ(subrecord_data(reread, "000F02:Patch.esp", "PNAM"), edited);
}
TEST(WP9MiscRowsA, AnimationSoundAndPreviewTransformRetargetOnOneRecordEach) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto null_target = fo4::FormKey{};
  const auto retarget = fo4::FormKey::parse("000F20:Objects.esp");
  const auto sound = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("ACTI"), "ACTI\\AnimationSound");
  ASSERT_TRUE(sound.has_value());
  EXPECT_EQ(sound->subrecord, fo4::Signature::from_string("STCP"));
  EXPECT_EQ(sound->offset, 0u);
  EXPECT_FALSE(sound->nullable);
  EXPECT_EQ(sound->payload_sizes[0], 4u);
  const auto stag = fo4::Signature::from_string("STAG");
  const auto wthr = fo4::Signature::from_string("WTHR");
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(*sound, stag));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(*sound, wthr));
  EXPECT_EQ(link_raw(plugin, "000F01:Patch.esp", "STCP"), 0x00000F30u);
  EXPECT_THROW(static_cast<void>(fo4::set_record_formlink_field( plugin, fo4::FormKey::parse("000F01:Patch.esp"), *sound, null_target)),
               fo4::schema::FormLinkFieldError);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, fo4::FormKey::parse("000F01:Patch.esp"), *sound, retarget), fo4::FormLinkFieldMutationStatus::updated);
  const auto preview = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("FLOR"), "FLOR\\PreviewTransform");
  ASSERT_TRUE(preview.has_value());
  EXPECT_EQ(preview->subrecord, fo4::Signature::from_string("PTRN"));
  EXPECT_FALSE(preview->nullable);
  EXPECT_EQ(preview->payload_sizes[0], 4u);
  const auto trns = fo4::Signature::from_string("TRNS");
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(*preview, trns));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(*preview, stag));
  EXPECT_EQ(link_raw(plugin, "000F02:Patch.esp", "PTRN"), 0x00000F31u);
  EXPECT_THROW(static_cast<void>(fo4::set_record_formlink_field( plugin, fo4::FormKey::parse("000F02:Patch.esp"), *preview, null_target)),
               fo4::schema::FormLinkFieldError);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, fo4::FormKey::parse("000F02:Patch.esp"), *preview, retarget), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(link_raw(reread, "000F01:Patch.esp", "STCP"), 0x01000F20u);
  EXPECT_EQ(link_raw(reread, "000F02:Patch.esp", "PTRN"), 0x01000F20u);
}
}  // namespace sec_test_wp9_misc_rows_a

namespace sec_test_static_collection {
using fo4::test::esm::u32_bytes;
namespace {
std::vector<std::byte> make_scol(bool malformed = false) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Base.esm"}, 0, 0x900, 1.0f, 0);
  const auto top = fo4::test::begin_group(out, "SCOL", 0);
  const auto scol = fo4::test::begin_record(out, "SCOL", 0, 0x01000800u);
  fo4::test::ByteWriter first_static;
  first_static.u32(0x00000810u);
  fo4::test::write_subrecord(out, "ONAM", first_static.bytes);
  fo4::test::ByteWriter first_placements;
  for (int placement = 0; placement < 2; ++placement) {
    const auto base = placement == 0 ? 1.0f : 10.0f;
    for (int field = 0; field < 7; ++field) { first_placements.f32(base + static_cast<float>(field)); }
  }
  if (malformed) first_placements.bytes.pop_back();
  fo4::test::write_subrecord(out, "DATA", first_placements.bytes);
  fo4::test::ByteWriter second_static;
  second_static.u32(0x00000811u);
  fo4::test::write_subrecord(out, "ONAM", second_static.bytes);
  fo4::test::ByteWriter second_placements;
  for (int field = 0; field < 7; ++field) { second_placements.f32(20.0f + static_cast<float>(field)); }
  fo4::test::write_subrecord(out, "DATA", second_placements.bytes);
  fo4::test::end_record(out, scol);
  fo4::test::end_group(out, top);
  return out.bytes;
}
std::vector<std::byte> scol_plugin( const std::vector<std::pair<std::string, std::vector<std::byte>>>& subrecords, std::string_view record_signature = "SCOL") {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Base.esm"}, 0, 0x900, 1.0f, 0);
  const auto top = fo4::test::begin_group(out, record_signature, 0);
  const auto scol = fo4::test::begin_record(out, record_signature, 0, 0x01000800u);
  for (const auto& [signature, data] : subrecords) fo4::test::write_subrecord(out, signature, data);
  fo4::test::end_record(out, scol);
  fo4::test::end_group(out, top);
  return out.bytes;
}
std::vector<std::byte> placements(int count) {
  fo4::test::ByteWriter out;
  for (int placement = 0; placement < count; ++placement) {
    for (int field = 0; field < 7; ++field) { out.f32(static_cast<float>(placement * 10 + field)); }
  }
  return out.bytes;
}
}  // namespace
TEST(StaticCollection, DecodesPartTargetsAndFixedSizePlacements) {
  auto plugin = fo4::read_plugin(make_scol(), "Collection.esp");
  const auto key = fo4::FormKey::parse("000800:Collection.esp");
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  const auto parts = fo4::forms::decode_static_collection_parts(plugin, *record);
  ASSERT_EQ(parts.size(), 2u);
  EXPECT_EQ(parts[0].static_record.to_string(), "000810:Base.esm");
  ASSERT_EQ(parts[0].placements.size(), 2u);
  EXPECT_FLOAT_EQ(parts[0].placements[0].x, 1.0f);
  EXPECT_FLOAT_EQ(parts[0].placements[0].rz, 6.0f);
  EXPECT_FLOAT_EQ(parts[0].placements[0].scale, 7.0f);
  EXPECT_FLOAT_EQ(parts[0].placements[1].x, 10.0f);
  EXPECT_FLOAT_EQ(parts[0].placements[1].scale, 16.0f);
  EXPECT_EQ(parts[1].static_record.to_string(), "000811:Base.esm");
  ASSERT_EQ(parts[1].placements.size(), 1u);
  EXPECT_FLOAT_EQ(parts[1].placements[0].x, 20.0f);
  EXPECT_FLOAT_EQ(parts[1].placements[0].scale, 26.0f);
}
TEST(StaticCollection, RejectsMalformedPlacementPayload) {
  auto plugin = fo4::read_plugin(make_scol(true), "Collection.esp");
  const auto* record = fo4::find_record( plugin, fo4::FormKey::parse("000800:Collection.esp"));
  ASSERT_NE(record, nullptr);
  EXPECT_THROW( fo4::forms::decode_static_collection_parts(plugin, *record), fo4::forms::StaticCollectionError);
}
TEST(StaticCollection, RejectsDuplicateDataArraysInOnePart) {
  auto plugin = fo4::read_plugin( scol_plugin({{"ONAM", u32_bytes(0x00000810u)}, {"DATA", placements(1)}, {"DATA", placements(1)}}), "Collection.esp");
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000800:Collection.esp"));
  ASSERT_NE(record, nullptr);
  EXPECT_THROW(static_cast<void>(fo4::forms::decode_static_collection_parts(plugin, *record)), fo4::forms::StaticCollectionError);
}
TEST(StaticCollection, DataBeforeAnyOnamIsDropped) {
  auto plugin = fo4::read_plugin( scol_plugin({{"DATA", placements(1)}, {"ONAM", u32_bytes(0x00000810u)}, {"DATA", placements(2)}}), "Collection.esp");
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000800:Collection.esp"));
  ASSERT_NE(record, nullptr);
  const auto parts = fo4::forms::decode_static_collection_parts(plugin, *record);
  ASSERT_EQ(parts.size(), 1u);
  EXPECT_EQ(parts[0].static_record.to_string(), "000810:Base.esm");
  EXPECT_EQ(parts[0].placements.size(), 2u);
}
TEST(StaticCollection, OnamWithoutDataKeepsAnEmptyPart) {
  auto plugin = fo4::read_plugin( scol_plugin({{"ONAM", u32_bytes(0x00000810u)}, {"ONAM", u32_bytes(0x00000811u)}, {"DATA", placements(1)}}), "Collection.esp");
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000800:Collection.esp"));
  ASSERT_NE(record, nullptr);
  const auto parts = fo4::forms::decode_static_collection_parts(plugin, *record);
  ASSERT_EQ(parts.size(), 2u);
  EXPECT_TRUE(parts[0].placements.empty());
  EXPECT_EQ(parts[1].placements.size(), 1u);
}
TEST(StaticCollection, RejectsBadOnamSizeAndNonScolRecord) {
  const auto bad_onam = fo4::read_plugin( scol_plugin({{"ONAM", std::vector<std::byte>(3, std::byte{0})}}), "Collection.esp");
  const auto* bad_record = fo4::find_record(bad_onam, fo4::FormKey::parse("000800:Collection.esp"));
  ASSERT_NE(bad_record, nullptr);
  EXPECT_THROW(static_cast<void>(fo4::forms::decode_static_collection_parts(bad_onam, *bad_record)), fo4::forms::StaticCollectionError);
  const auto stat = fo4::read_plugin( scol_plugin({{"ONAM", u32_bytes(0x00000810u)}}, "STAT"), "Collection.esp");
  const auto* stat_record = fo4::find_record(stat, fo4::FormKey::parse("000800:Collection.esp"));
  ASSERT_NE(stat_record, nullptr);
  EXPECT_THROW(static_cast<void>(fo4::forms::decode_static_collection_parts(stat, *stat_record)), fo4::forms::StaticCollectionError);
}
}  // namespace sec_test_static_collection

namespace sec_test_material_swap_edit {
using fo4::test::esm::f32_bytes; using fo4::test::esm::Bytes;
namespace {
using fo4::forms::MaterialSwapContents;
using fo4::forms::MaterialSwapEntry;
using fo4::forms::MaterialSwapWrite;
using fo4::test::scope::Body;
using fo4::test::scope::zstring;
fo4::FormKey swap_key() { return fo4::FormKey::parse("000800:Cond.esp"); }
fo4::Plugin reparse(const fo4::Plugin& plugin) { return fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp"); }
std::vector<std::string> signatures(const fo4::Plugin& plugin) {
  std::vector<std::string> out;
  for (const auto& subrecord : fo4::find_record(plugin, swap_key())->subrecords) out.push_back(subrecord.signature.to_string());
  return out;
}
Body two_substitutions() {
  return {{"FNAM", zstring("Props")}, {"BNAM", zstring("Props\\Box.BGSM")}, {"SNAM", zstring("Props\\BoxRust.BGSM")}, {"CNAM", f32_bytes(0.5f)},
          {"BNAM", zstring("Props\\Lid.BGSM")}, {"FNAM", zstring("Old")}};
}
}  // namespace
// Detects: the reader must group SNAM, FNAM and CNAM under the BNAM before them and keep the record FNAM apart.
TEST(MaterialSwapEdit, ReadsSubstitutionsWithOptionalMembersAndTheTreeFolder) {
  const auto plugin = fo4::test::scope::make_plugin("MSWP", two_substitutions());
  const auto read = fo4::forms::read_material_swap(*fo4::find_record(plugin, swap_key()));
  ASSERT_TRUE(read.has_value());
  EXPECT_EQ(read->tree_folder, std::optional<std::string>{"Props"});
  ASSERT_EQ(read->substitutions.size(), 2u);
  EXPECT_EQ(read->substitutions[0].original, "Props\\Box.BGSM");
  EXPECT_EQ(read->substitutions[0].replacement, std::optional<std::string>{"Props\\BoxRust.BGSM"});
  EXPECT_EQ(read->substitutions[0].color_remapping_index, std::optional<float>{0.5f});
  EXPECT_FALSE(read->substitutions[0].folder.has_value());
  EXPECT_FALSE(read->substitutions[1].replacement.has_value());
  EXPECT_EQ(read->substitutions[1].folder, std::optional<std::string>{"Old"});
}
// Detects: a repeated member inside one substitution or a stray subrecord after the first BNAM must not read as a valid list.
TEST(MaterialSwapEdit, RefusesToReadAnUnexpectedLayout) {
  const auto repeated = fo4::test::scope::make_plugin( "MSWP", {{"BNAM", zstring("a")}, {"SNAM", zstring("b")}, {"SNAM", zstring("c")}});
  EXPECT_FALSE(fo4::forms::read_material_swap(*fo4::find_record(repeated, swap_key())).has_value());
  const auto stray = fo4::test::scope::make_plugin("MSWP", {{"BNAM", zstring("a")}, {"DATA", Bytes(4)}});
  EXPECT_FALSE(fo4::forms::read_material_swap(*fo4::find_record(stray, swap_key())).has_value());
}
// Detects: the writer must replace every substitution and the tree folder, keep EDID first and survive a save round trip.
TEST(MaterialSwapEdit, ReplacesTheWholeListAndTheTreeFolder) {
  auto plugin = fo4::test::scope::make_plugin("MSWP", two_substitutions());
  MaterialSwapContents contents;
  contents.tree_folder = "Props\\New";
  contents.substitutions.push_back(MaterialSwapEntry{"Props\\Crate.BGSM", "Props\\CrateGreen.BGSM", std::nullopt, 1.0f});
  EXPECT_EQ(fo4::forms::set_material_swap(plugin, swap_key(), contents), MaterialSwapWrite::written);
  const auto after = reparse(plugin);
  EXPECT_EQ(signatures(after), (std::vector<std::string>{"EDID", "FNAM", "BNAM", "SNAM", "CNAM"}));
  const auto read = fo4::forms::read_material_swap(*fo4::find_record(after, swap_key()));
  ASSERT_TRUE(read.has_value());
  EXPECT_EQ(read->tree_folder, std::optional<std::string>{"Props\\New"});
  ASSERT_EQ(read->substitutions.size(), 1u);
  EXPECT_EQ(read->substitutions[0].replacement, std::optional<std::string>{"Props\\CrateGreen.BGSM"});
  EXPECT_EQ(read->substitutions[0].color_remapping_index, std::optional<float>{1.0f});
}
// Detects: an absent tree folder must drop the record FNAM, and a new one must go after EDID when there was none.
TEST(MaterialSwapEdit, AddsAndRemovesTheTreeFolder) {
  auto plugin = fo4::test::scope::make_plugin("MSWP", {{"BNAM", zstring("a")}});
  MaterialSwapContents contents;
  contents.tree_folder = "Folder";
  contents.substitutions.push_back(MaterialSwapEntry{"a", std::nullopt, std::nullopt, std::nullopt});
  ASSERT_EQ(fo4::forms::set_material_swap(plugin, swap_key(), contents), MaterialSwapWrite::written);
  EXPECT_EQ(signatures(plugin), (std::vector<std::string>{"EDID", "FNAM", "BNAM"}));
  contents.tree_folder.reset();
  contents.substitutions.clear();
  ASSERT_EQ(fo4::forms::set_material_swap(plugin, swap_key(), contents), MaterialSwapWrite::written);
  EXPECT_EQ(signatures(reparse(plugin)), (std::vector<std::string>{"EDID"}));
}
// Detects: bad input and other record types must be refused without changing the record.
TEST(MaterialSwapEdit, RefusesBadInputWithoutChangingTheRecord) {
  auto plugin = fo4::test::scope::make_plugin("MSWP", two_substitutions());
  const auto before = signatures(plugin);
  MaterialSwapContents duplicate;
  duplicate.substitutions = {MaterialSwapEntry{"Props\\Box.BGSM", std::nullopt, std::nullopt, std::nullopt},
                             MaterialSwapEntry{"props/box.bgsm", std::nullopt, std::nullopt, std::nullopt}};
  EXPECT_EQ(fo4::forms::set_material_swap(plugin, swap_key(), duplicate), MaterialSwapWrite::duplicate_original);
  MaterialSwapContents empty;
  empty.substitutions = {MaterialSwapEntry{"", std::nullopt, std::nullopt, std::nullopt}};
  EXPECT_EQ(fo4::forms::set_material_swap(plugin, swap_key(), empty), MaterialSwapWrite::invalid_path);
  MaterialSwapContents remap;
  remap.substitutions = {MaterialSwapEntry{"a", std::nullopt, std::nullopt, std::numeric_limits<float>::infinity()}};
  EXPECT_EQ(fo4::forms::set_material_swap(plugin, swap_key(), remap), MaterialSwapWrite::invalid_color_remap);
  EXPECT_EQ(signatures(plugin), before);
  auto stray = fo4::test::scope::make_plugin("MSWP", {{"BNAM", zstring("a")}, {"DATA", Bytes(4)}});
  EXPECT_EQ(fo4::forms::set_material_swap(stray, swap_key(), MaterialSwapContents{}), MaterialSwapWrite::unexpected_layout);
  auto other = fo4::test::scope::make_plugin("MESG", {});
  EXPECT_EQ(fo4::forms::set_material_swap(other, swap_key(), MaterialSwapContents{}), MaterialSwapWrite::unsupported_record);
  EXPECT_EQ(fo4::forms::set_material_swap(other, fo4::FormKey::parse("000999:Cond.esp"), MaterialSwapContents{}), MaterialSwapWrite::record_missing);
}
}  // namespace sec_test_material_swap_edit

namespace sec_test_remaining_rows {
using fo4::test::esm::words; using fo4::test::esm::floats;
using namespace object_base_fixture;
namespace {
Bytes half(std::uint16_t value) {
  ByteWriter out;
  out.u16(value);
  return out.bytes;
}
void expect_row(std::string_view signature, std::string_view subrecord, const Bytes& data,
                std::string_view path, std::string_view expected, std::size_t index = 0) {
  SCOPED_TRACE(std::string(path));
  const auto plugin = template_record_plugin(signature, 0x840, {{subrecord, data}});
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000840:Patch.esp"));
  ASSERT_NE(record, nullptr);
  std::string text;
  ASSERT_EQ(fo4::read_record_field(plugin, *record, path, index, text), fo4::FieldStatus::ok);
  EXPECT_EQ(text, expected);
}
}  // namespace
TEST(RemainingRows, TextRowsRead) {
  const auto text = zstr("Radicle text");
  expect_row("DOOR", "ONAM", text, "DOOR\\AlternateTextOpen", "Radicle text");
  expect_row("AMMO", "ONAM", text, "AMMO\\ShortName", "Radicle text");
  expect_row("FLOR", "ATTX", text, "FLOR\\ActivateText", "Radicle text");
  expect_row("ALCH", "DNAM", text, "ALCH\\AddictionName", "Radicle text");
  expect_row("REGN", "RDMP", text, "REGN\\MapName", "Radicle text");
  expect_row("AVIF", "ANAM", text, "AVIF\\Abbreviation", "Radicle text");
  expect_row("MESG", "NNAM", text, "MESG\\ShortTitle", "Radicle text");
  expect_row("RACE", "FMRN", text, "RACE\\FaceMorphName", "Radicle text");
  expect_row("WEAP", "MOD4", text, "WEAP\\FirstPersonModel", "Radicle text");
}
TEST(RemainingRows, NumberRowsRead) {
  expect_row("LVLN", "LLCT", u8_bytes(4), "LVLN\\ListSize", "4");
  expect_row("TERM", "BSIZ", words({3u}), "TERM\\BodyTextCount", "3");
  expect_row("TACT", "FNAM", half(7), "TACT\\UnknownFnam", "7");
  expect_row("INFO", "INTV", words({2u}), "INFO\\UnknownIntv", "2");
  expect_row("SMQN", "QNAM", words({6u}), "SMQN\\QuestCount", "6");
  expect_row("SNDR", "ITMC", words({8u}), "SNDR\\ItemCount", "8");
  expect_row("COBJ", "NAM2", words({9u}), "COBJ\\UnusedNam2", "9");
  expect_row("SCCO", "VNAM", words({1u}), "SCCO\\UnknownVnam", "1");
  expect_row("WATR", "GNAM", words({1u, 2u, 3u}), "WATR\\Unused3", "3");
  expect_row("ANIO", "MODC", floats({0.5f}), "ANIO\\ColorRemappingIndex", "0.5");
  expect_row("MSTT", "MODC", floats({0.25f}), "MSTT\\ColorRemappingIndex", "0.25");
  expect_row("FURN", "PNAM", words({4u}), "FURN\\MarkerColor", "4");
}
TEST(RemainingRows, ArrayRowsReadEachEntry) {
  const auto placements = floats({1.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 2.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 3.5f});
  expect_row("SCOL", "DATA", placements, "SCOL\\PlacementPositionX", "2.5", 1);
  expect_row("SCOL", "DATA", placements, "SCOL\\PlacementScale", "3.5", 1);
  expect_row("REGN", "RPLD", floats({1.5f, 2.5f, 3.5f, 4.5f}), "REGN\\AreaPointY", "4.5", 1);
}
TEST(RemainingRows, NavmeshArrayRowsRead) {
  ByteWriter vertices;
  vertices.u16(2);
  vertices.u16(513);
  expect_row("NAVM", "PNAM", vertices.bytes, "NAVM\\PreferredConnectorVertex", "2");
  expect_row("NAVM", "NNAM", vertices.bytes, "NAVM\\NonConnectorVertex", "513", 1);
  expect_row("NAVM", "ONAM", words({0xA01u, 0xA02u}), "NAVM\\BaseObjects", "000A02:Patch.esp", 1);
}
TEST(RemainingRows, LinkRowsRead) {
  const auto one = words({0xA01u});
  const auto link = "000A01:Patch.esp";
  expect_row("REFR", "LNAM", one, "REFR\\LightingTemplate", link);
  expect_row("EXPL", "MNAM", one, "EXPL\\ImageSpaceModifier", link);
  expect_row("BPTD", "CNAM", one, "BPTD\\MeatCapTextureSet", link);
  expect_row("MISC", "MODS", one, "MISC\\MaterialSwap", link);
  expect_row("OMOD", "MODS", one, "OMOD\\MaterialSwap", link);
  expect_row("NPC_", "PRKR", Bytes{std::byte{1}, std::byte{0}, std::byte{0}, std::byte{0}, std::byte{3}}, "NPC_\\PerkRank", "3");
  expect_row("LVLI", "COED", words({0xA01u, 0u, 0u}), "LVLI\\EntryOwner", link);
  expect_row("ACTI", "RADR", words({0xA01u, 0u, 0u}), "ACTI\\RadioSoundModel", link);
  expect_row("MGEF", "SNDD", words({3u, 0xA01u}), "MGEF\\Sound", link);
  expect_row("KSSM", "RNAM", words({5u, 0xA01u}), "KSSM\\SoundDescriptor", link);
  expect_row("PERK", "EPFB", half(12), "PERK\\EntryId", "12");
  expect_row("IDLM", "IDLA", words({0xA01u, 0xA02u}), "IDLM\\Animations", "000A02:Patch.esp", 1);
  expect_row("PHZD", "XLRT", words({0xA01u, 0xA02u}), "PHZD\\LocationRefTypes", "000A02:Patch.esp", 1);
}
TEST(RemainingRows, PackageIdleAndDebrisRowsRead) {
  expect_row("PACK", "IDLF", u8_bytes(8), "PACK\\IdleFlags", "8");
  expect_row("PACK", "IDLC", u8_bytes(2), "PACK\\IdleAnimationCount", "2");
  expect_row("PACK", "IDLT", floats({1.5f}), "PACK\\IdleTimer", "1.5");
  expect_row("PACK", "IDLA", words({0xA01u, 0xA02u}), "PACK\\IdleAnimations", "000A02:Patch.esp", 1);
  auto debris = u8_bytes(10);
  const auto model = zstr("Radicle.nif");
  debris.insert(debris.end(), model.begin(), model.end());
  debris.push_back(std::byte{1});
  expect_row("DEBR", "DATA", debris, "DEBR\\Percentage", "10");
  expect_row("DEBR", "DATA", debris, "DEBR\\Model", "Radicle.nif");
}
}  // namespace sec_test_remaining_rows

namespace sec_test_location_and_order_rows {
using fo4::test::esm::words;
using namespace object_base_fixture;
namespace {
const fo4::FormKey k_fact = fo4::FormKey::parse("000840:Patch.esp");
const fo4::FormKey k_dial = fo4::FormKey::parse("000841:Patch.esp");
fo4::Plugin faction_with_location(std::initializer_list<std::uint32_t> plvd) {
  return template_record_plugin("FACT", 0x840, {{"EDID", zstr("RadicleFaction")}, {"PLVD", words(plvd)}});
}
std::optional<std::uint32_t> link_value(const fo4::Record& record, std::string_view path) {
  const auto field = fo4::schema::formlink_field_descriptor(record.header.signature, path);
  if (!field) return std::nullopt;
  fo4::schema::FieldShape shape;
  shape.subrecord = field->subrecord;
  shape.offset = field->offset;
  shape.width = sizeof(std::uint32_t);
  const auto resolved = fo4::schema::resolve_field_slots(record, shape, field->address);
  if (resolved.slots.empty() || !resolved.slots[0].valid) return std::nullopt;
  const auto& data = record.subrecords[resolved.slots[0].subrecord].data;
  std::uint32_t value = 0;
  std::memcpy(&value, data.data() + resolved.slots[0].offset, sizeof(value));
  return value;
}
}  // namespace
TEST(FactionLocationRows, TypeThreeReadsTheEditorLocationWordAndSharedTail) {
  const auto plugin = faction_with_location({3, 0xAABBCCDDu, 25, 2});
  EXPECT_EQ(read_row(plugin, k_fact, "FACT\\LocationType", 0), "3");
  EXPECT_EQ(read_row(plugin, k_fact, "FACT\\LocationNearEditor", 0), "2864434397");
  EXPECT_EQ(read_row(plugin, k_fact, "FACT\\LocationRadius", 0), "25");
  EXPECT_EQ(read_row(plugin, k_fact, "FACT\\LocationCollectionIndex", 0), "2");
  EXPECT_EQ(read_row(plugin, k_fact, "FACT\\LocationNearPackageStart", 0), "absent");
  EXPECT_EQ(read_row(plugin, k_fact, "FACT\\LocationUnknown", 0), "absent");
}
TEST(FactionLocationRows, TypeFiveAndEightPickTheirOwnRows) {
  const auto object_type = faction_with_location({5, 9, 0, 0});
  EXPECT_EQ(read_row(object_type, k_fact, "FACT\\LocationObjectType", 0), "9");
  EXPECT_EQ(read_row(object_type, k_fact, "FACT\\LocationReferenceAlias", 0), "absent");
  const auto alias = faction_with_location({8, 0xFFFFFFFFu, 0, 0});
  EXPECT_EQ(read_row(alias, k_fact, "FACT\\LocationReferenceAlias", 0), "-1");
}
TEST(FactionLocationRows, ReferenceLinkOnlyAppliesToTypeZero) {
  const auto reference = faction_with_location({0, 0x00000A01u, 0, 0});
  const auto* record = fo4::find_record(reference, k_fact);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(link_value(*record, "FACT\\LocationReference"), 0x00000A01u);
  EXPECT_FALSE(link_value(*record, "FACT\\LocationCell").has_value());
  const auto cell = faction_with_location({1, 0x00000A02u, 0, 0});
  const auto* cell_record = fo4::find_record(cell, k_fact);
  ASSERT_NE(cell_record, nullptr);
  EXPECT_EQ(link_value(*cell_record, "FACT\\LocationCell"), 0x00000A02u);
  EXPECT_FALSE(link_value(*cell_record, "FACT\\LocationReference").has_value());
}
TEST(DialogueInfoOrderLists, BothListsReadEveryInfoFormId) {
  const auto plugin = template_record_plugin(
      "DIAL", 0x841, {{"EDID", zstr("RadicleDial")}, {"INOA", words({0x00000A01u, 0x00000A02u})}, {"INOM", words({0x00000A03u})}});
  const auto all = fo4::schema::formlink_list_descriptor(fo4::Signature::from_string("DIAL"), "DIAL\\InfoOrderAll");
  const auto masters = fo4::schema::formlink_list_descriptor(fo4::Signature::from_string("DIAL"), "DIAL\\InfoOrderMasters");
  ASSERT_TRUE(all.has_value() && masters.has_value());
  EXPECT_EQ(fo4::schema::record_formlink_list_values(plugin, k_dial, *all), (std::vector<fo4::FormKey>{fo4::FormKey::parse("000A01:Patch.esp"),
                                       fo4::FormKey::parse("000A02:Patch.esp")}));
  EXPECT_EQ(fo4::schema::record_formlink_list_values(plugin, k_dial, *masters), (std::vector<fo4::FormKey>{fo4::FormKey::parse("000A03:Patch.esp")}));
  EXPECT_TRUE(fo4::schema::formlink_list_target_allowed(*all, fo4::Signature::from_string("INFO")));
  EXPECT_FALSE(fo4::schema::formlink_list_target_allowed(*all, fo4::Signature::from_string("QUST")));
}
}  // namespace sec_test_location_and_order_rows

namespace sec_test_repeated_model_info {
using namespace object_base_fixture;
namespace {
constexpr ModelTexture k_stage_one_texture{0x01020304, "dds", 0x05060708};
constexpr ModelTexture k_stage_two_textures[] = {{0x11121314, "dds", 0x15161718}, {0x21222324, "dds", 0x25262728}};
constexpr ModelTexture k_stage_two_material{0x31323334, "bgsm", 0x35363738};
constexpr std::uint32_t k_stage_one_addon = 7;
}  // namespace
TEST(RepeatedModelInfo, EveryDestructionStageDecodesItsOwnModelInfo) {
  const auto plugin = destructible_acti_plugin( {{"DEST", zeros(8)}, {"DSTD", zeros(20)}, {"DMDL", zstr("Stage1.nif")},
       {"DMDT", modt_data({k_stage_one_texture}, {k_stage_one_addon}, {}, 1)}, {"DSTF", Bytes{}}, {"DSTD", zeros(20)}, {"DMDL", zstr("Stage2.nif")},
       {"DMDT", modt_data({k_stage_two_textures[0], k_stage_two_textures[1]}, {}, {k_stage_two_material}, 1)}, {"DSTF", Bytes{}}});
  const auto* acti = only_acti(plugin);
  ASSERT_NE(acti, nullptr);
  EXPECT_EQ(decoded_slots(*acti, "ACTI\\DestructionModelInfoTextureFileHash"), model_values({k_stage_one_texture.file_hash, k_stage_two_textures[0].file_hash,
                          k_stage_two_textures[1].file_hash}));
  EXPECT_EQ(decoded_slots(*acti, "ACTI\\DestructionModelInfoTextureFolderHash"),
            model_values({k_stage_one_texture.folder_hash, k_stage_two_textures[0].folder_hash, k_stage_two_textures[1].folder_hash}));
  EXPECT_EQ(decoded_slots(*acti, "ACTI\\DestructionModelInfoAddonNode"), model_values({k_stage_one_addon}));
  EXPECT_EQ(decoded_slots(*acti, "ACTI\\DestructionModelInfoMaterialFileHash"), model_values({k_stage_two_material.file_hash}));
  EXPECT_EQ(decoded_slots(*acti, "ACTI\\DestructionModelInfoMaterialExtension"), model_values({four_cc(k_stage_two_material.extension)}));
}
TEST(RepeatedModelInfo, AMalformedStageDoesNotHideTheNextStage) {
  ByteWriter overrun;
  overrun.bytes = modt_data({k_stage_one_texture}, {}, {}, 1);
  overrun.patch_u32(4, 5);
  const auto plugin = destructible_acti_plugin( {{"DEST", zeros(8)}, {"DSTD", zeros(20)}, {"DMDL", zstr("Stage1.nif")}, {"DMDT", overrun.bytes},
       {"DSTF", Bytes{}}, {"DSTD", zeros(20)}, {"DMDL", zstr("Stage2.nif")}, {"DMDT", modt_data({k_stage_two_textures[0]}, {}, {}, 1)}, {"DSTF", Bytes{}}});
  const auto* acti = only_acti(plugin);
  ASSERT_NE(acti, nullptr);
  EXPECT_EQ(decoded_slots(*acti, "ACTI\\DestructionModelInfoTextureFileHash"), model_values({k_stage_two_textures[0].file_hash}));
}
TEST(RepeatedModelInfo, StaticAndActivatorRecordsDecodeEveryDestructionStage) {
  for (const char* signature : {"MSTT", "TACT"}) {
    const auto plugin = template_record_plugin( signature, 0x832, {{"EDID", zstr("RadicleDestructible")}, {"DEST", zeros(8)}, {"DSTD", zeros(20)},
         {"DMDL", zstr("Stage1.nif")}, {"DMDT", modt_data({k_stage_one_texture}, {k_stage_one_addon}, {}, 1)}, {"DSTF", Bytes{}}, {"DSTD", zeros(20)},
         {"DMDL", zstr("Stage2.nif")}, {"DMDT", modt_data({k_stage_two_textures[0]}, {}, {k_stage_two_material}, 1)}, {"DSTF", Bytes{}}});
    const auto* record = only_record(plugin, signature);
    ASSERT_NE(record, nullptr) << signature;
    const std::string prefix = std::string(signature) + "\\" + "DestructionModelInfo";
    EXPECT_EQ(decoded_slots(*record, prefix + "TextureFileHash"), model_values({k_stage_one_texture.file_hash, k_stage_two_textures[0].file_hash}));
    EXPECT_EQ(decoded_slots(*record, prefix + "AddonNode"), model_values({k_stage_one_addon}));
    EXPECT_EQ(decoded_slots(*record, prefix + "MaterialFileHash"), model_values({k_stage_two_material.file_hash}));
  }
}
TEST(RepeatedModelInfo, DebrisModelsDecodeEveryRepeatedModt) {
  const auto plugin = template_record_plugin( "DEBR", 0x831, {{"EDID", zstr("RadicleDebr")},
       {"DATA", Bytes{std::byte{50}, std::byte{'a'}, std::byte{0}, std::byte{0}}}, {"MODT", modt_data({k_stage_one_texture}, {}, {}, 1)},
       {"DATA", Bytes{std::byte{50}, std::byte{'b'}, std::byte{0}, std::byte{0}}},
       {"MODT", modt_data({k_stage_two_textures[0], k_stage_two_textures[1]}, {}, {}, 1)}});
  const auto* debr = only_record(plugin, "DEBR");
  ASSERT_NE(debr, nullptr);
  EXPECT_EQ(decoded_slots(*debr, "DEBR\\DebrisModelInfoTextureFileHash"), model_values({k_stage_one_texture.file_hash, k_stage_two_textures[0].file_hash,
                          k_stage_two_textures[1].file_hash}));
}
}  // namespace sec_test_repeated_model_info
