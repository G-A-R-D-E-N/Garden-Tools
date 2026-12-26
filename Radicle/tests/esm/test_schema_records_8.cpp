#include "esm_test_helpers.hpp"
#include "fo4/forms/settlement_blueprint.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include <limits>

namespace sec_test_wp9_scol {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes; using fo4::test::esm::zstr;
namespace {
using fo4::forms::StaticCollectionError;
using fo4::forms::StaticPlacementView;
using Subrecords = std::vector<std::pair<std::string_view, Bytes>>;
Bytes i16_bytes(std::initializer_list<std::int16_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u16(static_cast<std::uint16_t>(value));
  return out.bytes;
}
Bytes placement_bytes(std::initializer_list<float> bases) {
  ByteWriter out;
  for (const float base : bases) { for (int field = 0; field < 7; ++field) out.f32(base + static_cast<float>(field)); }
  return out.bytes;
}
StaticPlacementView placement(float base) {
  StaticPlacementView view;
  view.x = base;
  view.y = base + 1.0f;
  view.z = base + 2.0f;
  view.rx = base + 3.0f;
  view.ry = base + 4.0f;
  view.rz = base + 5.0f;
  view.scale = base + 6.0f;
  return view;
}
void add_record(ByteWriter& out, std::string_view signature, std::uint32_t local, const Subrecords& subrecords) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, 0x02000000u | local);
  for (const auto& [name, data] : subrecords) fo4::test::write_subrecord(out, name, data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
ByteWriter make_plugin() {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 4, 0x900, 1.0f, 0);
  add_record(out, "STAT", 0xE10, {{"EDID", zstr("ScolPartA")}});
  add_record(out, "ARMO", 0xE11, {{"EDID", zstr("ScolArmor")}});
  add_record(out, "SCOL", 0xE01, {{"EDID", zstr("ScolTwoParts")}, {"OBND", i16_bytes({-1, -2, -3, 4, 5, 6})}, {"PTRN", u32_bytes(0x01000E30u)},
              {"MODL", zstr("Scol\\Old.nif")}, {"FLTR", zstr("OldFilter")}, {"ONAM", u32_bytes(0x02000E10u)}, {"DATA", placement_bytes({1.0f, 10.0f})},
              {"ONAM", u32_bytes(0x01000E21u)}, {"DATA", placement_bytes({20.0f})}});
  add_record(out, "SCOL", 0xE02, {{"EDID", zstr("ScolOnePart")}, {"OBND", i16_bytes({-1, -2, -3, 4, 5, 6})}, {"ONAM", u32_bytes(0x02000E10u)},
              {"DATA", placement_bytes({30.0f})}});
  add_record(out, "SCOL", 0xE03, {{"EDID", zstr("ScolNoData")}, {"OBND", i16_bytes({-1, -2, -3, 4, 5, 6})}, {"ONAM", u32_bytes(0x02000E10u)},
              {"ONAM", u32_bytes(0x02000E10u)}, {"DATA", placement_bytes({40.0f})}});
  return out;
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
std::vector<std::string> signatures_of(const fo4::Plugin& plugin, std::string_view key) {
  std::vector<std::string> names;
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return names;
  }
  for (const auto& sub : record->subrecords) names.push_back(sub.signature.to_string());
  return names;
}
std::vector<fo4::forms::StaticCollectionPartView> parts_of(const fo4::Plugin& plugin, std::string_view key) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return {};
  }
  return fo4::forms::decode_static_collection_parts(plugin, *record);
}
fo4::Plugin fixture() {
  const auto out = make_plugin();
  return fo4::read_plugin(out.bytes, "Patch.esp");
}
fo4::Plugin reread(const fo4::Plugin& plugin) { return fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp"); }
}  // namespace
TEST(WP9Scol, BoundsModelFilterAndPreviewRowsReadAndWrite) {
  auto plugin = fixture();
  const auto key = fo4::FormKey::parse("000E01:Patch.esp");
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("SCOL"), "SCOL\\BoundMaxZ");
  ASSERT_TRUE(field.has_value());
  EXPECT_EQ(field->scalar.subrecord, fo4::Signature::from_string("OBND"));
  EXPECT_EQ(field->scalar.offset, 10u);
  EXPECT_EQ(field->scalar.payload_size, 12u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *field, "-7"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key, "SCOL\\Model", 0, "Scol\\New.nif"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key, "SCOL\\Filter", 0, "NewFilter"), fo4::ScalarMutationStatus::updated);
  const auto preview = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("SCOL"), "SCOL\\PreviewTransform");
  ASSERT_TRUE(preview.has_value());
  EXPECT_EQ(preview->subrecord, fo4::Signature::from_string("PTRN"));
  EXPECT_FALSE(preview->nullable);
  EXPECT_EQ(preview->payload_sizes[0], 4u);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *preview, fo4::FormKey::parse("000E20:Objects.esp")), fo4::FormLinkFieldMutationStatus::updated);
  const auto after = reread(plugin);
  const auto expected_bounds = i16_bytes({-1, -2, -3, 4, 5, -7});
  EXPECT_EQ(subrecord_data(after, "000E01:Patch.esp", "OBND"), expected_bounds);
  EXPECT_EQ(subrecord_data(after, "000E01:Patch.esp", "MODL"), zstr("Scol\\New.nif"));
  EXPECT_EQ(subrecord_data(after, "000E01:Patch.esp", "FLTR"), zstr("NewFilter"));
  EXPECT_EQ(subrecord_data(after, "000E01:Patch.esp", "PTRN"), u32_bytes(0x01000E20u));
}
TEST(WP9Scol, PartStaticRowIsRepeatedNonNullableOnam) {
  const auto field = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("SCOL"), "SCOL\\PartStatic");
  ASSERT_TRUE(field.has_value());
  EXPECT_EQ(field->subrecord, fo4::Signature::from_string("ONAM"));
  EXPECT_FALSE(field->nullable);
  EXPECT_EQ(field->payload_sizes[0], 4u);
  const auto targets = fo4::schema::formlink_field_targets(*field);
  EXPECT_EQ(targets.size(), 13u);
  const auto has = [&](std::string_view name) {
    return std::any_of(targets.begin(), targets.end(), [&](const fo4::Signature& target) { return target.to_string() == name; });
  };
  EXPECT_TRUE(has("STAT"));
  EXPECT_TRUE(has("FLOR"));
  EXPECT_FALSE(has("ARMO"));
  EXPECT_FALSE(has("TRNS"));
}
TEST(WP9Scol, AddPartAppendsAfterExistingParts) {
  auto plugin = fixture();
  const auto key = fo4::FormKey::parse("000E01:Patch.esp");
  const auto stat = fo4::FormKey::parse("000E10:Patch.esp");
  std::vector<StaticPlacementView> placements;
  placements.push_back(placement(50.0f));
  placements.push_back(placement(60.0f));
  EXPECT_TRUE(fo4::forms::add_static_collection_part(plugin, key, stat, placements));
  const auto after = reread(plugin);
  const auto parts = parts_of(after, "000E01:Patch.esp");
  ASSERT_EQ(parts.size(), 3u);
  EXPECT_EQ(parts[0].static_record.to_string(), "000E10:Patch.esp");
  EXPECT_EQ(parts[1].static_record.to_string(), "000E21:Objects.esp");
  EXPECT_EQ(parts[2].static_record.to_string(), "000E10:Patch.esp");
  ASSERT_EQ(parts[2].placements.size(), 2u);
  EXPECT_FLOAT_EQ(parts[2].placements[0].x, 50.0f);
  EXPECT_FLOAT_EQ(parts[2].placements[0].scale, 56.0f);
  EXPECT_FLOAT_EQ(parts[2].placements[1].rz, 65.0f);
  const auto names = signatures_of(after, "000E01:Patch.esp");
  ASSERT_GE(names.size(), 2u);
  EXPECT_EQ(names[names.size() - 2], "ONAM");
  EXPECT_EQ(names.back(), "DATA");
}
TEST(WP9Scol, AddPartRefusesEmptyPlacements) {
  auto plugin = fixture();
  const std::span<const StaticPlacementView> none;
  EXPECT_THROW(fo4::forms::add_static_collection_part(plugin, fo4::FormKey::parse("000E02:Patch.esp"), fo4::FormKey::parse("000E10:Patch.esp"), none),
               StaticCollectionError);
  EXPECT_EQ(parts_of(plugin, "000E02:Patch.esp").size(), 1u);
}
TEST(WP9Scol, AddPartRefusesWrongAndUnresolvedTargets) {
  auto plugin = fixture();
  const auto key = fo4::FormKey::parse("000E01:Patch.esp");
  std::vector<StaticPlacementView> one;
  one.push_back(placement(10.0f));
  EXPECT_THROW(fo4::forms::add_static_collection_part(plugin, key, fo4::FormKey::parse("000E11:Patch.esp"), one), StaticCollectionError);
  EXPECT_THROW(fo4::forms::add_static_collection_part(plugin, key, fo4::FormKey::parse("000E99:Patch.esp"), one), StaticCollectionError);
  EXPECT_FALSE(fo4::forms::add_static_collection_part(plugin, fo4::FormKey::parse("000EEE:Patch.esp"), fo4::FormKey::parse("000E10:Patch.esp"), one));
  EXPECT_EQ(parts_of(plugin, "000E01:Patch.esp").size(), 2u);
}
TEST(WP9Scol, AddPartEncodesMasterOwnedStaticThroughMasterIndex) {
  auto plugin = fixture();
  const auto key = fo4::FormKey::parse("000E01:Patch.esp");
  std::vector<StaticPlacementView> one;
  one.push_back(placement(15.0f));
  EXPECT_TRUE(fo4::forms::add_static_collection_part(plugin, key, fo4::FormKey::parse("000E30:Fallout4.esm"), one));
  const auto after = reread(plugin);
  const auto parts = parts_of(after, "000E01:Patch.esp");
  ASSERT_EQ(parts.size(), 3u);
  EXPECT_EQ(parts[2].static_record.to_string(), "000E30:Fallout4.esm");
  const auto* record = fo4::find_record(after, key);
  ASSERT_NE(record, nullptr);
  ASSERT_GE(record->subrecords.size(), 2u);
  EXPECT_EQ(record->subrecords[record->subrecords.size() - 2].data, u32_bytes(0x00000E30u));
}
TEST(WP9Scol, AddPartRefusesStaticOwnedByNonMasterPlugin) {
  auto plugin = fixture();
  const auto key = fo4::FormKey::parse("000E01:Patch.esp");
  const auto before = signatures_of(plugin, "000E01:Patch.esp");
  std::vector<StaticPlacementView> one;
  one.push_back(placement(15.0f));
  EXPECT_THROW(fo4::forms::add_static_collection_part(plugin, key, fo4::FormKey::parse("000E30:Unrelated.esp"), one), StaticCollectionError);
  EXPECT_EQ(signatures_of(plugin, "000E01:Patch.esp"), before);
  EXPECT_EQ(parts_of(plugin, "000E01:Patch.esp").size(), 2u);
}
TEST(WP9Scol, SetPlacementsInsertsReplacesAndRemovesDataInPlace) {
  auto plugin = fixture();
  const auto key = fo4::FormKey::parse("000E03:Patch.esp");
  std::vector<StaticPlacementView> one;
  one.push_back(placement(70.0f));
  EXPECT_TRUE(fo4::forms::set_static_collection_part_placements(plugin, key, 0, one));
  const std::vector<std::string> inserted = {"EDID", "OBND", "ONAM", "DATA", "ONAM", "DATA"};
  EXPECT_EQ(signatures_of(reread(plugin), "000E03:Patch.esp"), inserted);
  std::vector<StaticPlacementView> two;
  two.push_back(placement(80.0f));
  two.push_back(placement(90.0f));
  EXPECT_TRUE(fo4::forms::set_static_collection_part_placements(plugin, key, 1, two));
  const auto after = reread(plugin);
  const auto parts = parts_of(after, "000E03:Patch.esp");
  ASSERT_EQ(parts.size(), 2u);
  ASSERT_EQ(parts[0].placements.size(), 1u);
  EXPECT_FLOAT_EQ(parts[0].placements[0].x, 70.0f);
  ASSERT_EQ(parts[1].placements.size(), 2u);
  EXPECT_FLOAT_EQ(parts[1].placements[1].scale, 96.0f);
  const std::span<const StaticPlacementView> none;
  EXPECT_THROW(fo4::forms::set_static_collection_part_placements(plugin, key, 1, none), StaticCollectionError);
  EXPECT_EQ(signatures_of(reread(plugin), "000E03:Patch.esp"), inserted);
  EXPECT_EQ(parts_of(reread(plugin), "000E03:Patch.esp")[1].placements.size(), 2u);
  EXPECT_THROW(fo4::forms::set_static_collection_part_placements(plugin, key, 2, one), StaticCollectionError);
}
TEST(WP9Scol, RemovePartKeepsOthersAndRefusesTheLastPart) {
  auto plugin = fixture();
  const auto two_parts =fo4::FormKey::parse("000E01:Patch.esp");
  EXPECT_THROW(fo4::forms::remove_static_collection_part(plugin, two_parts, 2), StaticCollectionError);
  EXPECT_TRUE(fo4::forms::remove_static_collection_part(plugin, two_parts, 0));
  const auto after = reread(plugin);
  const auto parts = parts_of(after, "000E01:Patch.esp");
  ASSERT_EQ(parts.size(), 1u);
  EXPECT_EQ(parts[0].static_record.to_string(), "000E21:Objects.esp");
  ASSERT_EQ(parts[0].placements.size(), 1u);
  EXPECT_FLOAT_EQ(parts[0].placements[0].x, 20.0f);
  EXPECT_THROW(fo4::forms::remove_static_collection_part(plugin, two_parts, 0), StaticCollectionError);
  const auto one_part = fo4::FormKey::parse("000E02:Patch.esp");
  EXPECT_THROW(fo4::forms::remove_static_collection_part(plugin, one_part, 0), StaticCollectionError);
  EXPECT_THROW(fo4::forms::remove_static_collection_part(plugin, fo4::FormKey::parse("000E10:Patch.esp"), 0), StaticCollectionError);
  EXPECT_FALSE(fo4::forms::remove_static_collection_part(plugin, fo4::FormKey::parse("000EEE:Patch.esp"), 0));
  EXPECT_EQ(parts_of(plugin, "000E02:Patch.esp").size(), 1u);
}
TEST(WP9Scol, RemovePartWithoutDataDropsOnlyItsOnam) {
  auto plugin = fixture();
  const auto key = fo4::FormKey::parse("000E03:Patch.esp");
  const std::vector<std::string> before = {"EDID", "OBND", "ONAM", "ONAM", "DATA"};
  ASSERT_EQ(signatures_of(plugin, "000E03:Patch.esp"), before);
  EXPECT_TRUE(fo4::forms::remove_static_collection_part(plugin, key, 0));
  const auto after = reread(plugin);
  const std::vector<std::string> expected = {"EDID", "OBND", "ONAM", "DATA"};
  EXPECT_EQ(signatures_of(after, "000E03:Patch.esp"), expected);
  EXPECT_EQ(subrecord_data(after, "000E03:Patch.esp", "ONAM"), u32_bytes(0x02000E10u));
  const auto data = placement_bytes({40.0f});
  EXPECT_EQ(subrecord_data(after, "000E03:Patch.esp", "DATA"), data);
  EXPECT_EQ(parts_of(after, "000E03:Patch.esp").size(), 1u);
}
TEST(WP9Scol, AddPartRefusesUndecodableCollectionAndKeepsItSavable) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 4, 0x900, 1.0f, 0);
  const auto stat_group = fo4::test::begin_group(out, "STAT", 0);
  const auto stat = fo4::test::begin_record(out, "STAT", 0, 0x00000E10u);
  fo4::test::write_subrecord(out, "EDID", zstr("ScolPartA"));
  fo4::test::end_record(out, stat);
  fo4::test::end_group(out, stat_group);
  const auto grup = fo4::test::begin_group(out, "SCOL", 0);
  const auto rec = fo4::test::begin_record(out, "SCOL", fo4::RecordFlags::compressed, 0x00000E01u);
  out.u32(32);
  out.raw(std::string_view{"not-zlib-data-at-all"});
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grup);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000E01:Patch.esp"));
  ASSERT_NE(record, nullptr);
  ASSERT_TRUE(record->undecodable);
  const auto before = fo4::write_plugin(plugin);
  std::vector<StaticPlacementView> one;
  one.push_back(placement(10.0f));
  EXPECT_THROW(fo4::forms::add_static_collection_part(plugin, fo4::FormKey::parse("000E01:Patch.esp"), fo4::FormKey::parse("000E10:Patch.esp"), one),
               StaticCollectionError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(WP9Scol, NonFinitePlacementsAreRefusedForAddAndReplace) {
  const float values[] = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()};
  for (const float value : values) {
    for (int field = 0; field < 7; ++field) {
      auto plugin = fixture();
      const auto before = signatures_of(plugin, "000E01:Patch.esp");
      StaticPlacementView view = placement(10.0f);
      switch (field) {
        case 0: view.x = value; break;
        case 1: view.y = value; break;
        case 2: view.z = value; break;
        case 3: view.rx = value; break;
        case 4: view.ry = value; break;
        case 5: view.rz = value; break;
        default: view.scale = value; break;
      }
      std::vector<StaticPlacementView> placements{view};
      EXPECT_THROW(fo4::forms::add_static_collection_part(plugin, fo4::FormKey::parse("000E01:Patch.esp"), fo4::FormKey::parse("000E10:Patch.esp"), placements),
                   StaticCollectionError) << "field " << field;
      EXPECT_EQ(signatures_of(plugin, "000E01:Patch.esp"), before) << "field " << field;
      EXPECT_THROW(fo4::forms::set_static_collection_part_placements( plugin, fo4::FormKey::parse("000E01:Patch.esp"), 0, placements), StaticCollectionError)
          << "field " << field;
      EXPECT_EQ(signatures_of(plugin, "000E01:Patch.esp"), before) << "field " << field;
    }
  }
}
TEST(WP9Scol, AddPartValidatesMasterOwnedTargetsWhenResolvingThem) {
  auto master = fixture();
  auto plugin = fixture();
  const auto key = fo4::FormKey::parse("000E01:Patch.esp");
  std::vector<StaticPlacementView> one;
  one.push_back(placement(15.0f));
  const auto missing = [&](const fo4::FormKey&) -> const fo4::Record* { return nullptr; };
  EXPECT_THROW(fo4::forms::add_static_collection_part(plugin, key, fo4::FormKey::parse("000E30:Fallout4.esm"), one, missing), StaticCollectionError);
  const auto wrong = [&](const fo4::FormKey&) -> const fo4::Record* {
    return fo4::find_record(master, fo4::FormKey::parse("000E11:Patch.esp"));
  };
  EXPECT_THROW(fo4::forms::add_static_collection_part(plugin, key, fo4::FormKey::parse("000E30:Fallout4.esm"), one, wrong), StaticCollectionError);
  const auto valid = [&](const fo4::FormKey&) -> const fo4::Record* {
    return fo4::find_record(master, fo4::FormKey::parse("000E10:Patch.esp"));
  };
  EXPECT_TRUE(fo4::forms::add_static_collection_part(plugin, key, fo4::FormKey::parse("000E30:Fallout4.esm"), one, valid));
  EXPECT_EQ(parts_of(reread(plugin), "000E01:Patch.esp").size(), 3u);
}
TEST(WP9Scol, GenericAuthoringRefusesPartSubrecordsAndCreate) {
  auto plugin = fixture();
  const auto key = fo4::FormKey::parse("000E01:Patch.esp");
  EXPECT_EQ(fo4::create_record(plugin, fo4::Signature::from_string("SCOL"), "NewCollection").status, fo4::RecordCreateStatus::not_authorable);
  EXPECT_EQ(fo4::add_record_subrecord(plugin, key, fo4::Signature::from_string("ONAM")), fo4::SubrecordAddStatus::not_authorable);
  EXPECT_EQ(fo4::add_record_subrecord(plugin, key, fo4::Signature::from_string("DATA")), fo4::SubrecordAddStatus::not_authorable);
  EXPECT_EQ(fo4::add_record_subrecord(plugin, key, fo4::Signature::from_string("FULL")), fo4::SubrecordAddStatus::no_default);
  EXPECT_EQ(fo4::remove_record_subrecord(plugin, key, fo4::Signature::from_string("ONAM"), 0), fo4::SubrecordRemoveStatus::not_authorable);
  EXPECT_EQ(fo4::remove_record_subrecord(plugin, key, fo4::Signature::from_string("OBND"), 0), fo4::SubrecordRemoveStatus::below_minimum);
  EXPECT_EQ(fo4::remove_record_subrecord(plugin, key, fo4::Signature::from_string("FLTR"), 0), fo4::SubrecordRemoveStatus::removed);
}
}  // namespace sec_test_wp9_scol

namespace sec_test_image_fx_records {
using fo4::test::esm::f32; using fo4::test::esm::u32; using fo4::test::esm::zeros; using fo4::test::esm::zstr;
namespace {
using Bytes = std::vector<std::byte>;
constexpr std::string_view k_hdr_mult_iad{"\x00IAD", 4};
struct Sub {
  std::string_view signature;
  Bytes data;
};
void put(Bytes& data, std::size_t offset, const Bytes& value) { std::copy(value.begin(), value.end(), data.begin() + static_cast<std::ptrdiff_t>(offset)); }
Bytes slice(const Bytes& data, std::size_t offset, std::size_t size) {
  return Bytes(data.begin() + static_cast<std::ptrdiff_t>(offset), data.begin() + static_cast<std::ptrdiff_t>(offset + size));
}
fo4::FormKey key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Patch.esp"), fo4::LocalFormId{local}};
}
void write_record(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t form_id,
                  const std::vector<Sub>& subrecords, std::uint16_t form_version = 131) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, form_id, form_version);
  for (const auto& subrecord : subrecords) {
    fo4::test::write_subrecord(out, subrecord.signature, std::span<const std::byte>{subrecord.data});
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
std::vector<std::byte> make_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 3100, 1.0f, 0u);
  Bytes imad_full = zeros(252);
  put(imad_full, 0, u32(1));
  put(imad_full, 4, f32(1.0f));
  Bytes imad_tnam = zeros(40);
  put(imad_tnam, 0, f32(0.5f));
  put(imad_tnam, 16, f32(1.0f));
  put(imad_tnam, 20, f32(2.5f));
  Bytes imad_nam3 = zeros(20);
  put(imad_nam3, 0, f32(1.5f));
  Bytes imad_bnam = zeros(16);
  put(imad_bnam, 0, f32(0.25f));
  put(imad_bnam, 4, f32(2.5f));
  put(imad_bnam, 8, f32(0.75f));
  put(imad_bnam, 12, f32(-4.0f));
  Bytes imad_iad = zeros(16);
  put(imad_iad, 0, f32(0.5f));
  put(imad_iad, 4, f32(6.0f));
  put(imad_iad, 8, f32(0.75f));
  put(imad_iad, 12, f32(1.5f));
  Bytes imad_mult = zeros(16);
  put(imad_mult, 0, f32(0.125f));
  put(imad_mult, 4, f32(3.5f));
  put(imad_mult, 8, f32(1.25f));
  put(imad_mult, 12, f32(-2.5f));
  Bytes imad_nam5 = zeros(8);
  put(imad_nam5, 0, f32(0.5f));
  put(imad_nam5, 4, f32(1.5f));
  Bytes imad_nam6 = zeros(8);
  put(imad_nam6, 0, f32(0.125f));
  put(imad_nam6, 4, f32(0.5f));
  write_record(out, "IMAD", 3001, {{"EDID", zstr("RadicleImageAdapter")}, {"DNAM", imad_full}, {"BNAM", imad_bnam},
                {"TNAM", imad_tnam}, {"NAM3", imad_nam3}, {k_hdr_mult_iad, imad_mult}, {"@IAD", imad_iad}, {"NAM5", imad_nam5}, {"NAM6", imad_nam6}});
  write_record(out, "IMAD", 3002, {{"EDID", zstr("RadicleImageAdapterTwo")}, {"DNAM", zeros(244)}, {"NAM6", zeros(8)}}, 113);
  Bytes zoom = zeros(24);
  put(zoom, 0, f32(1.0f));
  put(zoom, 4, u32(2));
  put(zoom, 8, u32(3001));
  write_record(out, "ZOOM", 3003, {{"EDID", zstr("RadicleZoom")}, {"GNAM", zoom}});
  Bytes camera = zeros(64);
  put(camera, 0, u32(2));
  put(camera, 4, u32(2));
  put(camera, 12, u32(5));
  put(camera, 24, f32(1.0f));
  put(camera, 52, f32(4.0f));
  put(camera, 60, f32(-2.0f));
  write_record(out, "CAMS", 3004, {{"EDID", zstr("RadicleCameraShot")}, {"DATA", camera}, {"MNAM", u32(3001)}});
  Bytes camera_short = zeros(44);
  put(camera_short, 0, u32(1));
  write_record(out, "CAMS", 3005, {{"EDID", zstr("RadicleCameraShotShort")}, {"DATA", camera_short}});
  Bytes spgd = zeros(96);
  put(spgd, 0, f32(9.0f));
  put(spgd, 80, u32(4096));
  put(spgd, 88, f32(7.5f));
  write_record(out, "SPGD", 3006, {{"EDID", zstr("RadicleParticleGeometry")}, {"DATA", spgd}, {"MNAM", zstr("particle.dds")}});
  Bytes gdry = zeros(60);
  put(gdry, 24, f32(1.5f));
  write_record(out, "GDRY", 3007, {{"EDID", zstr("RadicleGodRays")}, {"DATA", gdry}});
  Bytes dnam = zeros(24);
  put(dnam, 14, Bytes{std::byte{0x00}, std::byte{0x40}});
  put(dnam, 16, f32(0.5f));
  put(dnam, 20, f32(0.25f));
  write_record(out, "IMGS", 3008, {{"EDID", zstr("RadicleImageSpace")}, {"ENAM", zeros(56)}, {"HNAM", zeros(36)}, {"CNAM", zeros(12)},
                {"TNAM", zeros(16)}, {"DNAM", dnam}, {"TX00", zstr("lut.dds")}});
  write_record(out, "IMGS", 3009, {{"EDID", zstr("RadicleImageSpaceShort")}, {"DNAM", zeros(16)}});
  Bytes efsh_dnam = zeros(157);
  put(efsh_dnam, 0, u32(5));
  put(efsh_dnam, 48, f32(1.5f));
  put(efsh_dnam, 54, Bytes{std::byte{9}});
  put(efsh_dnam, 145, u32(0x8001));
  put(efsh_dnam, 153, f32(2.5f));
  write_record(out, "EFSH", 3010, {{"EDID", zstr("RadicleEffectShader")}, {"ICON", zstr("fill.dds")}, {"NAM7", zstr("holes.dds")},
                {"NAM8", zstr("membrane.dds")}, {"DATA", Bytes{}}, {"DNAM", efsh_dnam}});
  write_record(out, "EFSH", 3011, {{"EDID", zstr("RadicleEffectShaderOld")}, {"ICON", zstr("fill.dds")}, {"NAM7", zstr("holes.dds")},
                {"NAM8", zstr("membrane.dds")}, {"DATA", Bytes{}}, {"DNAM", zeros(395)}}, 105);
  return out.bytes;
}
fo4::Plugin load() { return fo4::read_plugin(make_plugin(), "Patch.esp"); }
fo4::schema::ScalarFieldDescriptor scalar(std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(path);
  if (!field) throw std::invalid_argument("unknown scalar row " + std::string(path));
  return *field;
}
fo4::schema::FormLinkFieldDescriptor link(std::string_view path) {
  const auto field = fo4::schema::formlink_field_descriptor(path);
  if (!field) throw std::invalid_argument("unknown FormLink row " + std::string(path));
  return *field;
}
Bytes payload(const fo4::Plugin& plugin, std::uint32_t local, std::string_view signature) {
  const auto* record = fo4::find_record(plugin, key(local));
  if (record == nullptr) return {};
  for (const auto& subrecord : record->subrecords) { if (subrecord.signature == fo4::Signature::from_string(signature)) return subrecord.data; }
  return {};
}
std::string decoded_value(const fo4::Plugin& plugin, std::uint32_t local, std::string_view path) {
  const auto field = scalar(path);
  const auto data = payload(plugin, local, field.scalar.subrecord.to_string());
  return fo4::schema::decode_scalar(fo4::schema::scalar_field_bytes(data, field.scalar), field.scalar);
}
constexpr std::pair<std::uint32_t, std::string_view> k_records[] = {
    {3001, "IMAD"}, {3002, "IMAD"}, {3003, "ZOOM"}, {3004, "CAMS"}, {3005, "CAMS"}, {3006, "SPGD"},
    {3007, "GDRY"}, {3008, "IMGS"}, {3009, "IMGS"}, {3010, "EFSH"}};
}  // namespace
TEST(ImageFxSynthetic, EveryNewRowReadsItsFixturePayload) {
  auto plugin = load();
  std::size_t decoded = 0;
  for (const auto& [local, signature] : k_records) {
    const auto record = fo4::Signature::from_string(signature);
    for (const auto& field : fo4::schema::scalar_fields(record)) {
      if (fo4::record_field_count(plugin, key(local), field.path) != 1u) continue;
      const auto data = payload(plugin, local, field.scalar.subrecord.to_string());
      const auto bytes = fo4::schema::scalar_field_bytes(data, field.scalar);
      if (bytes.empty()) continue;
      static_cast<void>(fo4::schema::decode_scalar(bytes, field.scalar));
      ++decoded;
    }
  }
  EXPECT_GT(decoded, 0u);
  EXPECT_EQ(decoded_value(plugin, 3006, "SPGD\\GravityVelocity"), "9");
  EXPECT_EQ(decoded_value(plugin, 3004, "CAMS\\RotationOffsetZ"), "-2");
}
TEST(ImageFxSynthetic, RowsWithMinimumPayloadStayAbsentOnShortSubrecords) {
  auto plugin = load();
  EXPECT_EQ(fo4::record_field_count(plugin, key(3004), "CAMS\\RotationOffsetZ"), 1u);
  EXPECT_EQ(fo4::record_field_count(plugin, key(3005), "CAMS\\NearTargetDistance"), 1u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3005), scalar("CAMS\\LocationSpring"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3005), scalar("CAMS\\RotationOffsetX"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::record_field_count(plugin, key(3006), "SPGD\\BoxSize"), 1u);
  EXPECT_EQ(fo4::record_field_count(plugin, key(3008), "IMGS\\VignetteStrength"), 1u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3009), scalar("IMGS\\VignetteRadius"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
}
TEST(ImageFxSynthetic, InterpolatorMembersEditOneStrideElement) {
  auto plugin = load();
  EXPECT_EQ(fo4::record_field_count(plugin, key(3001), "IMAD\\TintColorTime"), 2u);
  EXPECT_EQ(fo4::record_field_count(plugin, key(3001), "IMAD\\FadeColorAlpha"), 1u);
  EXPECT_EQ(fo4::record_field_count(plugin, key(3002), "IMAD\\TintColorTime"), 0u);
  EXPECT_EQ(decoded_value(plugin, 3001, "IMAD\\TintColorTime"), "0.5");
  EXPECT_EQ(decoded_value(plugin, 3001, "IMAD\\TintColorAlpha"), "1");
  EXPECT_EQ(decoded_value(plugin, 3001, "IMAD\\FadeColorTime"), "1.5");
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3001), scalar("IMAD\\TintColorTime"), 1, "3.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3001), scalar("IMAD\\FadeColorTime"), 0, "4.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3001), scalar("IMAD\\TintColorTime"), 2, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3002), scalar("IMAD\\FadeColorTime"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 3001, "TNAM").size(), 40u);
  EXPECT_EQ(slice(payload(reread, 3001, "TNAM"), 0, 4), f32(0.5f));
  EXPECT_EQ(slice(payload(reread, 3001, "TNAM"), 16, 4), f32(1.0f));
  EXPECT_EQ(slice(payload(reread, 3001, "TNAM"), 20, 4), f32(3.5f));
  EXPECT_EQ(payload(reread, 3001, "NAM3").size(), 20u);
  EXPECT_EQ(slice(payload(reread, 3001, "NAM3"), 0, 4), f32(4.5f));
}
TEST(ImageFxSynthetic, TimeInterpolatorArraysDecodeAndEditOneStrideElement) {
  auto plugin = load();
  EXPECT_EQ(fo4::record_field_count(plugin, key(3001), "IMAD\\BlurRadiusTime"), 2u);
  EXPECT_EQ(fo4::record_field_count(plugin, key(3001), "IMAD\\HDREyeAdaptSpeedAddValue"), 2u);
  EXPECT_EQ(fo4::record_field_count(plugin, key(3002), "IMAD\\BlurRadiusTime"), 0u);
  EXPECT_EQ(decoded_value(plugin, 3001, "IMAD\\BlurRadiusTime"), "0.25");
  EXPECT_EQ(decoded_value(plugin, 3001, "IMAD\\BlurRadiusValue"), "2.5");
  EXPECT_EQ(decoded_value(plugin, 3001, "IMAD\\HDREyeAdaptSpeedAddTime"), "0.5");
  EXPECT_EQ(decoded_value(plugin, 3001, "IMAD\\HDREyeAdaptSpeedAddValue"), "6");
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3001), scalar("IMAD\\BlurRadiusValue"), 1, "7.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3001), scalar("IMAD\\HDREyeAdaptSpeedAddValue"), 1, "8.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3001), scalar("IMAD\\BlurRadiusTime"), 2, "9"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3002), scalar("IMAD\\BlurRadiusTime"), 0, "9"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 3001, "BNAM").size(), 16u);
  EXPECT_EQ(slice(payload(reread, 3001, "BNAM"), 0, 4), f32(0.25f));
  EXPECT_EQ(slice(payload(reread, 3001, "BNAM"), 4, 4), f32(2.5f));
  EXPECT_EQ(slice(payload(reread, 3001, "BNAM"), 8, 4), f32(0.75f));
  EXPECT_EQ(slice(payload(reread, 3001, "BNAM"), 12, 4), f32(7.5f));
  EXPECT_EQ(slice(payload(reread, 3001, "@IAD"), 4, 4), f32(6.0f));
  EXPECT_EQ(slice(payload(reread, 3001, "@IAD"), 12, 4), f32(8.5f));
}
TEST(ImageFxSynthetic, InterpolatorInsertAndRemoveKeepTheDnamKeyCount) {
  auto plugin = load();
  EXPECT_EQ(fo4::insert_record_list_element(plugin, key(3001), "IMAD\\BlurRadiusInterpolators", 2, nullptr), fo4::FieldStatus::ok);
  EXPECT_EQ(fo4::insert_record_list_element(plugin, key(3001), "IMAD\\HDREyeAdaptSpeedAddInterpolators", 2, nullptr), fo4::FieldStatus::ok);
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 3001, "BNAM").size(), 24u);
  EXPECT_EQ(slice(payload(reread, 3001, "DNAM"), 180, 4), u32(3));
  EXPECT_EQ(slice(payload(reread, 3001, "DNAM"), 12, 4), u32(3));
  EXPECT_EQ(fo4::remove_record_list_element(plugin, key(3001), "IMAD\\BlurRadiusInterpolators", 0), fo4::FieldStatus::ok);
  reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 3001, "BNAM").size(), 16u);
  EXPECT_EQ(slice(payload(reread, 3001, "DNAM"), 180, 4), u32(2));
  EXPECT_EQ(slice(payload(reread, 3001, "BNAM"), 0, 4), f32(0.75f));
}
TEST(ImageFxSynthetic, InterpolatorCountRowsRefuseDirectWrites) {
  auto plugin = load();
  EXPECT_THROW(fo4::set_record_scalar(plugin, key(3001), scalar("IMAD\\BlurRadius"), 0, "5"), fo4::schema::ScalarError);
  EXPECT_TRUE(fo4::schema::is_counted_array_count_field(fo4::Signature::from_string("IMAD"), "IMAD\\DoFStrength"));
  EXPECT_FALSE(fo4::schema::is_counted_array_count_field(fo4::Signature::from_string("IMAD"), "IMAD\\DoFFlags"));
}
TEST(ImageFxSynthetic, HdrMultInterpolatorRowsDecodeAndEditOneStrideElement) {
  auto plugin = load();
  EXPECT_EQ(fo4::record_field_count(plugin, key(3001), "IMAD\\HDREyeAdaptSpeedMultTime"), 2u);
  EXPECT_EQ(fo4::record_field_count(plugin, key(3001), "IMAD\\HDREyeAdaptSpeedMultValue"), 2u);
  EXPECT_EQ(fo4::record_field_count(plugin, key(3002), "IMAD\\HDREyeAdaptSpeedMultTime"), 0u);
  EXPECT_EQ(decoded_value(plugin, 3001, "IMAD\\HDREyeAdaptSpeedMultTime"), "0.125");
  EXPECT_EQ(decoded_value(plugin, 3001, "IMAD\\HDREyeAdaptSpeedMultValue"), "3.5");
  EXPECT_EQ(decoded_value(plugin, 3001, "IMAD\\HDREyeAdaptSpeedAddValue"), "6");
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3001), scalar("IMAD\\HDREyeAdaptSpeedMultValue"), 1, "9.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3001), scalar("IMAD\\HDREyeAdaptSpeedMultTime"), 2, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3002), scalar("IMAD\\HDREyeAdaptSpeedMultTime"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto mult = payload(reread, 3001, k_hdr_mult_iad);
  EXPECT_EQ(mult.size(), 16u);
  EXPECT_EQ(slice(mult, 0, 4), f32(0.125f));
  EXPECT_EQ(slice(mult, 4, 4), f32(3.5f));
  EXPECT_EQ(slice(mult, 8, 4), f32(1.25f));
  EXPECT_EQ(slice(mult, 12, 4), f32(9.5f));
  EXPECT_EQ(slice(payload(reread, 3001, "@IAD"), 4, 4), f32(6.0f));
  EXPECT_EQ(slice(payload(reread, 3001, "@IAD"), 12, 4), f32(1.5f));
}
TEST(ImageFxSynthetic, DepthOfFieldVignetteInterpolatorsAreGatedByFormVersion118) {
  auto plugin = load();
  EXPECT_EQ(fo4::record_field_count(plugin, key(3001), "IMAD\\DepthOfFieldVignetteRadiusTime"), 1u);
  EXPECT_EQ(fo4::record_field_count(plugin, key(3001), "IMAD\\DepthOfFieldVignetteStrengthValue"), 1u);
  EXPECT_EQ(decoded_value(plugin, 3001, "IMAD\\DepthOfFieldVignetteRadiusValue"), "1.5");
  EXPECT_EQ(decoded_value(plugin, 3001, "IMAD\\DepthOfFieldVignetteStrengthValue"), "0.5");
  EXPECT_EQ(fo4::record_field_count(plugin, key(3002), "IMAD\\DepthOfFieldVignetteStrengthTime"), 1u);
  EXPECT_EQ(fo4::record_field_count(plugin, key(3002), "IMAD\\DepthOfFieldVignetteRadiusTime"), 0u);
  const auto before = payload(plugin, 3002, "NAM6");
  EXPECT_EQ(before.size(), 8u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3002), scalar("IMAD\\DepthOfFieldVignetteStrengthTime"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(payload(plugin, 3002, "NAM6"), before);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3001), scalar("IMAD\\DepthOfFieldVignetteStrengthTime"), 0, "4"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 3001, "NAM5").size(), 8u);
  EXPECT_EQ(slice(payload(reread, 3001, "NAM5"), 0, 4), f32(0.5f));
  EXPECT_EQ(slice(payload(reread, 3001, "NAM5"), 4, 4), f32(1.5f));
  EXPECT_EQ(slice(payload(reread, 3001, "NAM6"), 0, 4), f32(4.0f));
  EXPECT_EQ(slice(payload(reread, 3001, "NAM6"), 4, 4), f32(0.5f));
}
TEST(ImageFxSynthetic, EditsOneRowPerRecordAndRereads) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3004), scalar("CAMS\\Flags"), 0, "3"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3006), scalar("SPGD\\Type"), 0, "1"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3007), scalar("GDRY\\Intensity"), 0, "2.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3008), scalar("IMGS\\SkyBlurRadius"), 0, "16672"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3003), scalar("ZOOM\\Overlay"), 0, "5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3001), scalar("IMAD\\DoFFlags"), 0, "6"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key(3010), "EFSH\\FillTexture", 0, "edited.dds"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key(3008), "IMGS\\LUT", 0, "edited_lut.dds"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(slice(payload(reread, 3004, "DATA"), 12, 4), u32(3));
  EXPECT_EQ(slice(payload(reread, 3006, "DATA"), 72, 4), u32(1));
  EXPECT_EQ(slice(payload(reread, 3007, "DATA"), 24, 4), f32(2.5f));
  EXPECT_EQ(slice(payload(reread, 3008, "DNAM"), 14, 2), (Bytes{std::byte{0x20}, std::byte{0x41}}));
  EXPECT_EQ(slice(payload(reread, 3003, "GNAM"), 4, 4), u32(5));
  EXPECT_EQ(slice(payload(reread, 3001, "DNAM"), 225, 1), Bytes{std::byte{6}});
  EXPECT_EQ(payload(reread, 3010, "ICON"), zstr("edited.dds"));
  EXPECT_EQ(payload(reread, 3008, "TX00"), zstr("edited_lut.dds"));
  EXPECT_EQ(fo4::record_field_count(reread, key(3008), "IMGS\\VignetteRadius"), 1u);
}
TEST(ImageFxSynthetic, EffectShaderDnamRowsStartAtFormVersion106) {
  auto plugin = load();
  EXPECT_EQ(decoded_value(plugin, 3010, "EFSH\\MembraneSourceBlendMode"), "5");
  EXPECT_EQ(decoded_value(plugin, 3010, "EFSH\\EdgeFallOff"), "1.5");
  EXPECT_EQ(decoded_value(plugin, 3010, "EFSH\\EdgeColorBlue"), "9");
  EXPECT_EQ(decoded_value(plugin, 3010, "EFSH\\Flags"), "32769");
  EXPECT_EQ(decoded_value(plugin, 3010, "EFSH\\FillTextureScaleV"), "2.5");
  const auto* old_record = fo4::find_record(plugin, key(3011));
  ASSERT_NE(old_record, nullptr);
  EXPECT_FALSE(fo4::record_scalar_text(plugin, *old_record, scalar("EFSH\\EdgeFallOff"), 0).has_value());
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3011), scalar("EFSH\\EdgeFallOff"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3010), scalar("EFSH\\HolesEndValue"), 0, "3.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3010), scalar("EFSH\\FillColorKey3Red"), 0, "200"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 3010, "DNAM").size(), 157u);
  EXPECT_EQ(slice(payload(reread, 3010, "DNAM"), 104, 4), f32(3.5f));
  EXPECT_EQ(slice(payload(reread, 3010, "DNAM"), 116, 1), Bytes{std::byte{200}});
  EXPECT_EQ(slice(payload(reread, 3010, "DNAM"), 0, 4), u32(5));
}
TEST(ImageFxSynthetic, RetargetsFormLinksToSecondRecord) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(3003), link("ZOOM\\ImageSpaceModifier"), key(3002)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(3004), link("CAMS\\ImageSpaceModifier"), key(3002)), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(slice(payload(reread, 3003, "GNAM"), 8, 4), u32(3002));
  EXPECT_EQ(payload(reread, 3004, "MNAM"), u32(3002));
  EXPECT_EQ(fo4::record_field_count(reread, key(3004), "CAMS\\ImageSpaceModifier"), 1u);
}
TEST(ImageFxSynthetic, ShortPayloadRowsRejectWritesWithoutTouchingPlugin) {
  auto plugin = load();
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3005), scalar("CAMS\\RotationOffsetX"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3005), scalar("CAMS\\LocationSpring"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3009), scalar("IMGS\\VignetteRadius"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
}  // namespace sec_test_image_fx_records

namespace sec_test_stat_lod_rows {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::zstr;
namespace {
constexpr std::string_view k_key = "000800:Patch.esp";
constexpr std::size_t k_slot = 260;
Bytes mesh_slot(std::string_view text) {
  Bytes out = zstr(text);
  out.resize(k_slot, std::byte{0});
  return out;
}
Bytes mnam(std::initializer_list<std::string_view> meshes) {
  ByteWriter out;
  for (const auto mesh : meshes) {
    const auto slot = mesh_slot(mesh);
    out.raw(std::span<const std::byte>(slot));
  }
  return out.bytes;
}
Bytes make_plugin(std::span<const std::byte> payload) {
  ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {"Fallout4.esm"});
  const auto group = fo4::test::begin_group(out, "STAT", 0);
  const auto record = fo4::test::begin_record(out, "STAT", 0, 0x01000800u);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleLod"));
  fo4::test::write_subrecord(out, "MNAM", payload);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
fo4::schema::ScalarFieldDescriptor row(std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("STAT"), path);
  EXPECT_TRUE(field.has_value()) << path;
  return field.value_or(fo4::schema::ScalarFieldDescriptor{});
}
}  // namespace
TEST(StatLodRows, RowsUseTheXEditForwardStringLayout) {
  const std::array<std::string_view, 4> paths{
      "STAT\\DistantLodLevel0", "STAT\\DistantLodLevel1", "STAT\\DistantLodLevel2", "STAT\\DistantLodLevel3"};
  const std::array<std::size_t, 4> offsets{0, 260, 520, 780};
  const std::array<std::size_t, 4> floors{260, 520, 780, 1040};
  for (std::size_t level = 0; level < paths.size(); ++level) {
    const auto field = row(paths[level]);
    EXPECT_EQ(field.scalar.subrecord, fo4::Signature::from_string("MNAM")) << paths[level];
    EXPECT_EQ(field.scalar.storage, fo4::schema::ScalarStorage::zstring) << paths[level];
    EXPECT_TRUE(field.scalar.embedded) << paths[level];
    EXPECT_EQ(field.scalar.offset, offsets[level]) << paths[level];
    EXPECT_EQ(field.scalar.minimum_payload_size, floors[level]) << paths[level];
    EXPECT_EQ(field.scalar.payload_size, std::size_t{0}) << paths[level];
    EXPECT_FALSE(field.scalar.address.repeated) << paths[level];
  }
  EXPECT_FALSE(fo4::schema::scalar_descriptor(fo4::Signature::from_string("MNAM")).has_value());
}
TEST(StatLodRows, ReadsEachSlotUpToItsTerminator) {
  auto plugin = fo4::read_plugin( make_plugin(mnam({"meshes\\lod\\first.nif", "meshes\\lod\\second.nif"})), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  const auto* found = fo4::find_record(plugin, record);
  ASSERT_NE(found, nullptr);
  ASSERT_EQ(found->subrecords.size(), std::size_t{2});
  const auto& payload = found->subrecords[1].data;
  ASSERT_EQ(payload.size(), k_slot * 2);
  const std::array<std::pair<std::string_view, std::string_view>, 2> decoded{{
      {"STAT\\DistantLodLevel0", "meshes\\lod\\first.nif"}, {"STAT\\DistantLodLevel1", "meshes\\lod\\second.nif"}, }};
  for (const auto& [path, mesh] : decoded) {
    const auto field = row(path);
    const auto bytes = fo4::schema::scalar_field_bytes(payload, field.scalar);
    ASSERT_FALSE(bytes.empty()) << path;
    EXPECT_EQ(fo4::schema::decode_scalar(bytes, field.scalar), mesh) << path;
    EXPECT_EQ(fo4::record_field_count(plugin, record, field), std::optional<std::size_t>{1}) << path;
  }
  for (const char* path : {"STAT\\DistantLodLevel2", "STAT\\DistantLodLevel3"}) {
    const auto field = row(path);
    EXPECT_TRUE(fo4::schema::scalar_field_bytes(payload, field.scalar).empty()) << path;
  }
}
TEST(StatLodRows, OneSlotExposesOnlyTheFirstLevel) {
  const auto payload = mnam({"meshes\\lod\\only.nif"});
  ASSERT_EQ(payload.size(), k_slot);
  const auto first = row("STAT\\DistantLodLevel0");
  EXPECT_EQ(fo4::schema::decode_scalar(fo4::schema::scalar_field_bytes(payload, first.scalar), first.scalar), "meshes\\lod\\only.nif");
  for (const char* path : {"STAT\\DistantLodLevel1", "STAT\\DistantLodLevel2", "STAT\\DistantLodLevel3"}) {
    const auto field = row(path);
    EXPECT_TRUE(fo4::schema::scalar_field_bytes(payload, field.scalar).empty()) << path;
  }
  const Bytes short_payload(payload.begin(), payload.begin() + k_slot - 1);
  EXPECT_TRUE(fo4::schema::scalar_field_bytes(short_payload, first.scalar).empty());
}
TEST(StatLodRows, ASlotWithoutATerminatorFailsClosed) {
  auto payload = mnam({"meshes\\lod\\unterminated.nif"});
  ASSERT_EQ(payload.size(), k_slot);
  payload.assign(k_slot, std::byte{'x'});
  const auto first = row("STAT\\DistantLodLevel0");
  EXPECT_THROW(fo4::schema::scalar_field_bytes(payload, first.scalar), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::schema::decode_scalar(payload, first.scalar), fo4::schema::ScalarError);
}
TEST(StatLodRows, SlotSearchStopsAtTheSlotEnd) {
  Bytes payload(k_slot, std::byte{'x'});
  const auto tail = zstr("abc");
  payload.insert(payload.end(), tail.begin(), tail.end());
  payload.resize(k_slot * 2, std::byte{0});
  ASSERT_EQ(payload.size(), k_slot * 2);
  const auto first = row("STAT\\DistantLodLevel0");
  EXPECT_THROW(fo4::schema::scalar_field_bytes(payload, first.scalar), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::schema::decode_scalar(payload, first.scalar), fo4::schema::ScalarError);
  const auto second = row("STAT\\DistantLodLevel1");
  const auto bytes = fo4::schema::scalar_field_bytes(payload, second.scalar);
  ASSERT_EQ(bytes.size(), std::size_t{4});
  EXPECT_EQ(fo4::schema::decode_scalar(bytes, second.scalar), "abc");
}
TEST(StatLodRows, RefusesGenericWritesAndKeepsTheBytes) {
  auto plugin = fo4::read_plugin( make_plugin(mnam({"meshes\\lod\\first.nif", "meshes\\lod\\second.nif"})), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW( fo4::set_record_string(plugin, record, row("STAT\\DistantLodLevel0"), 0, "meshes\\other.nif"), fo4::schema::ScalarError);
  EXPECT_THROW( fo4::set_record_string(plugin, record, row("STAT\\DistantLodLevel1"), 0, "meshes\\other.nif"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_scalar(plugin, record, row("STAT\\DistantLodLevel0"), 0, "1"), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
}  // namespace sec_test_stat_lod_rows
