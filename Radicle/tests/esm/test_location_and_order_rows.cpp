#include "object_base_fixture.hpp"

#include <cstring>
#include <optional>

using namespace object_base_fixture;

namespace {

Bytes words(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}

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
  EXPECT_EQ(fo4::schema::record_formlink_list_values(plugin, k_dial, *all),
            (std::vector<fo4::FormKey>{fo4::FormKey::parse("000A01:Patch.esp"),
                                       fo4::FormKey::parse("000A02:Patch.esp")}));
  EXPECT_EQ(fo4::schema::record_formlink_list_values(plugin, k_dial, *masters),
            (std::vector<fo4::FormKey>{fo4::FormKey::parse("000A03:Patch.esp")}));
  EXPECT_TRUE(fo4::schema::formlink_list_target_allowed(*all, fo4::Signature::from_string("INFO")));
  EXPECT_FALSE(fo4::schema::formlink_list_target_allowed(*all, fo4::Signature::from_string("QUST")));
}
