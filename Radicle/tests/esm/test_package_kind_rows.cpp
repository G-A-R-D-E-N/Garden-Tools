#include "object_base_fixture.hpp"

using namespace object_base_fixture;

namespace {

Bytes words(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}

const fo4::FormKey k_pack = fo4::FormKey::parse("000850:Patch.esp");

const fo4::Subrecord* only_sub(const fo4::Plugin& plugin, std::string_view signature) {
  const auto* record = fo4::find_record(plugin, k_pack);
  return record == nullptr ? nullptr : find_subrecord(*record, fo4::Signature::from_string(signature));
}

}  // namespace

TEST(PackageKindRows, LocationAndTargetKindReadAndWriteLeaveTheRestOfTheStructAlone) {
  auto plugin = template_record_plugin(
      "PACK", 0x850,
      {{"EDID", zstr("RadiclePack")}, {"PLDT", words({3, 0xAABBCCDDu, 25, 2})}, {"PTDA", words({7, 0xA01u, 4})}});
  EXPECT_EQ(read_row(plugin, k_pack, "PACK\\LocationType", 0), "3");
  EXPECT_EQ(read_row(plugin, k_pack, "PACK\\TargetType", 0), "7");

  const auto location = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("PACK"), "PACK\\LocationType");
  const auto target = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("PACK"), "PACK\\TargetType");
  ASSERT_TRUE(location.has_value());
  ASSERT_TRUE(target.has_value());
  EXPECT_EQ(fo4::set_record_scalar(plugin, k_pack, *location, 0, "1"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, k_pack, *target, 0, "2"), fo4::ScalarMutationStatus::updated);

  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  ASSERT_NE(only_sub(reread, "PLDT"), nullptr);
  ASSERT_NE(only_sub(reread, "PTDA"), nullptr);
  EXPECT_EQ(only_sub(reread, "PLDT")->data, words({1, 0xAABBCCDDu, 25, 2}));
  EXPECT_EQ(only_sub(reread, "PTDA")->data, words({2, 0xA01u, 4}));
}
