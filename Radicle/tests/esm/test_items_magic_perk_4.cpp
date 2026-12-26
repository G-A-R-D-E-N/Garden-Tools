#include "esm_test_helpers.hpp"
#include "fo4/plugin/placed_decode.hpp"
#include "fo4/schema/field_address.hpp"
#include "test_omod_rows_fixture.hpp"

namespace sec_test_omod_rows_p1 {
using namespace test_omod_rows_shared;
TEST(OmodRows, ScalarRowsNameTheirOffsetsStorageAndMinimumPayload) {
  for (const auto& row : k_scalar_rows) {
    SCOPED_TRACE(row.path);
    const auto field = scalar_field(row.path);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->record, fo4::Signature::from_string(k_omod));
    EXPECT_EQ(field->scalar.subrecord, fo4::Signature::from_string(row.subrecord));
    EXPECT_EQ(field->scalar.offset, row.offset);
    EXPECT_EQ(field->scalar.storage, row.storage);
    EXPECT_EQ(field->scalar.minimum_payload_size, row.minimum_payload_size);
    EXPECT_EQ(field->scalar.payload_size, 0u);
    EXPECT_TRUE(field->scalar.embedded);
  }
  const auto form_type = scalar_field("OMOD\\FormType");
  ASSERT_TRUE(form_type.has_value());
  const auto armor = fo4::schema::scalar_value_name(form_type->scalar, 1330467393);
  const auto npc = fo4::schema::scalar_value_name(form_type->scalar, 1598246990);
  const auto weapon = fo4::schema::scalar_value_name(form_type->scalar, 1346454871);
  const auto none = fo4::schema::scalar_value_name(form_type->scalar, 1162760014);
  ASSERT_TRUE(armor.has_value());
  ASSERT_TRUE(npc.has_value());
  ASSERT_TRUE(weapon.has_value());
  ASSERT_TRUE(none.has_value());
  EXPECT_EQ(*armor, "Armor");
  EXPECT_EQ(*npc, "Non-player character");
  EXPECT_EQ(*weapon, "Weapon");
  EXPECT_EQ(*none, "None");
  EXPECT_FALSE(fo4::schema::scalar_value_name(form_type->scalar, 0).has_value());
}
TEST(OmodRows, DataScalarsReadAndWriteAtTheirOffsets) {
  auto plugin = fo4::read_plugin(make_plugin(omod_data()), "Patch.esp");
  const auto key = fo4::FormKey::parse(k_key);
  EXPECT_EQ(scalar_bytes(plugin, "OMOD\\IncludeCount"), u32_bytes(1));
  EXPECT_EQ(scalar_bytes(plugin, "OMOD\\PropertyCount"), u32_bytes(0));
  EXPECT_EQ(scalar_bytes(plugin, "OMOD\\UnknownBool1"), Bytes{std::byte{1}});
  EXPECT_EQ(scalar_bytes(plugin, "OMOD\\UnknownBool2"), Bytes{std::byte{0}});
  EXPECT_EQ(scalar_bytes(plugin, "OMOD\\FormType"), u32_bytes(1330467393u));
  EXPECT_EQ(scalar_bytes(plugin, "OMOD\\MaxRank"), Bytes{std::byte{3}});
  EXPECT_EQ(scalar_bytes(plugin, "OMOD\\LevelTierScaledOffset"), Bytes{std::byte{2}});
  const auto rank = scalar_field("OMOD\\MaxRank");
  const auto type = scalar_field("OMOD\\FormType");
  const auto tier = scalar_field("OMOD\\LevelTierScaledOffset");
  ASSERT_TRUE(rank.has_value());
  ASSERT_TRUE(type.has_value());
  ASSERT_TRUE(tier.has_value());
  EXPECT_THROW(fo4::set_record_scalar(plugin, key, *rank, 0, "999"), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *rank, 0, "9"), fo4::ScalarMutationStatus::updated);
  const auto weapon_value = fo4::schema::scalar_name_value(type->scalar, "Weapon");
  ASSERT_TRUE(weapon_value.has_value());
  const auto weapon = std::to_string(*weapon_value);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *type, 0, weapon), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *tier, 0, "2"), fo4::ScalarMutationStatus::unchanged);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto data = sub_bytes(reread, "DATA");
  ASSERT_EQ(data.size(), k_data_size);
  EXPECT_EQ(data[0], std::byte{1});
  EXPECT_EQ(raw_at(data, 10), 1346454871u);
  EXPECT_EQ(data[14], std::byte{9});
  EXPECT_EQ(data[15], std::byte{2});
  EXPECT_EQ(raw_at(data, 16), 0x00000A10u);
  EXPECT_EQ(raw_at(data, 24), 0x00000A11u);
  EXPECT_EQ(raw_at(data, 40), 0x00000A12u);
}
TEST(OmodRows, IncludeAndPropertyCountRowsRefuseWrites) {
  auto plugin = fo4::read_plugin(make_plugin(omod_data()), "Patch.esp");
  const auto key = fo4::FormKey::parse(k_key);
  const auto before = fo4::test::plugin_state(plugin);
  for (const auto* path : {"OMOD\\IncludeCount", "OMOD\\PropertyCount"}) {
    const auto row = scalar_field(path);
    ASSERT_TRUE(row.has_value()) << path;
    EXPECT_TRUE(fo4::schema::is_object_template_count_row(*row)) << path;
    EXPECT_THROW(fo4::set_record_scalar(plugin, key, *row, 0, "3"), fo4::schema::ScalarError) << path;
  }
  EXPECT_EQ(fo4::test::plugin_state(plugin), before);
  const auto rank = scalar_field("OMOD\\MaxRank");
  ASSERT_TRUE(rank.has_value());
  EXPECT_FALSE(fo4::schema::is_object_template_count_row(*rank));
}
TEST(OmodRows, PriorityAndFilterRowsOwnTheirWholeSubrecord) {
  auto plugin = fo4::read_plugin(make_plugin(omod_data()), "Patch.esp");
  const auto key = fo4::FormKey::parse(k_key);
  const auto priority = scalar_field("OMOD\\Priority");
  const auto filter = scalar_field("OMOD\\Filter");
  ASSERT_TRUE(priority.has_value());
  ASSERT_TRUE(filter.has_value());
  EXPECT_EQ(priority->scalar.subrecord, fo4::Signature::from_string("NAM1"));
  EXPECT_EQ(priority->scalar.storage, fo4::schema::ScalarStorage::u8);
  EXPECT_EQ(priority->scalar.payload_size, 0u);
  EXPECT_FALSE(priority->scalar.embedded);
  EXPECT_EQ(filter->scalar.subrecord, fo4::Signature::from_string("FLTR"));
  EXPECT_EQ(filter->scalar.storage, fo4::schema::ScalarStorage::zstring);
  EXPECT_FALSE(filter->scalar.embedded);
  EXPECT_EQ(scalar_bytes(plugin, "OMOD\\Priority"), Bytes{std::byte{7}});
  EXPECT_EQ(scalar_bytes(plugin, "OMOD\\Filter"), zstr("FilterText"));
  EXPECT_THROW(fo4::set_record_scalar(plugin, key, *priority, 0, "256"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_scalar(plugin, key, *filter, 0, "Other"), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *priority, 1, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *priority, 0, "9"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *priority, 0, "9"), fo4::ScalarMutationStatus::unchanged);
  EXPECT_EQ(fo4::set_record_string(plugin, key, *filter, 0, "FilterText"), fo4::ScalarMutationStatus::unchanged);
  EXPECT_EQ(fo4::set_record_string(plugin, key, *filter, 0, "NewFilter"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(sub_bytes(reread, "NAM1"), Bytes{std::byte{9}});
  EXPECT_EQ(sub_bytes(reread, "FLTR"), zstr("NewFilter"));
  EXPECT_EQ(sub_bytes(reread, "DATA").size(), k_data_size);
}
TEST(OmodRows, ShortDataPayloadRefusesEveryHeaderScalar) {
  auto plugin = fo4::read_plugin(make_plugin(short_omod_data()), "Patch.esp");
  const auto key = fo4::FormKey::parse(k_key);
  const auto data = sub_bytes(plugin, "DATA");
  ASSERT_EQ(data.size(), 16u);
  for (const auto& row : k_scalar_rows) {
    SCOPED_TRACE(row.path);
    const auto field = scalar_field(row.path);
    ASSERT_TRUE(field.has_value());
    EXPECT_TRUE(fo4::schema::scalar_field_bytes(data, field->scalar).empty());
    if (fo4::schema::is_object_template_count_row(*field)) {
      EXPECT_THROW(fo4::set_record_scalar(plugin, key, *field, 0, "1"), fo4::schema::ScalarError);
      continue;
    }
    EXPECT_EQ(fo4::set_record_scalar(plugin, key, *field, 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  }
  const auto attach = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string(k_omod), "OMOD\\AttachPoint");
  ASSERT_TRUE(attach.has_value());
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, key, *attach, 0, fo4::FormKey::parse(k_keyword_key)), fo4::schema::FormLinkFieldError);
}
TEST(OmodRows, AttachPointAndLooseModWriteTheirFormIds) {
  auto plugin = fo4::read_plugin(make_plugin(omod_data()), "Patch.esp");
  const auto key = fo4::FormKey::parse(k_key);
  const auto attach = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string(k_omod), "OMOD\\AttachPoint");
  const auto loose = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string(k_omod), "OMOD\\LooseMod");
  ASSERT_TRUE(attach.has_value());
  ASSERT_TRUE(loose.has_value());
  EXPECT_EQ(attach->subrecord, fo4::Signature::from_string("DATA"));
  EXPECT_EQ(attach->offset, 16u);
  EXPECT_TRUE(attach->nullable);
  EXPECT_EQ(attach->payload_sizes[0], 0u);
  EXPECT_EQ(loose->subrecord, fo4::Signature::from_string("LNAM"));
  EXPECT_EQ(loose->offset, 0u);
  EXPECT_TRUE(loose->nullable);
  EXPECT_EQ(loose->payload_sizes[0], 4u);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(*attach, fo4::Signature::from_string("KYWD")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(*attach, fo4::Signature::from_string("STAT")));
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(*loose, fo4::Signature::from_string("STAT")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(*loose, fo4::Signature::from_string("KYWD")));
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *attach, 0, fo4::FormKey::parse(k_keyword_key)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, key, *attach, 0, fo4::FormKey::parse(k_static_key)), fo4::schema::FormLinkFieldError);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *loose, 0, fo4::FormKey::parse(k_static_key)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, key, *loose, 0, fo4::FormKey::parse(k_keyword_key)), fo4::schema::FormLinkFieldError);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto data = sub_bytes(reread, "DATA");
  ASSERT_EQ(data.size(), k_data_size);
  EXPECT_EQ(raw_at(data, 16), 0x01000D02u);
  EXPECT_EQ(raw_at(data, 24), 0x00000A11u);
  EXPECT_EQ(sub_bytes(reread, "LNAM"), u32_bytes(0x01000D03u));
  EXPECT_EQ(link_raw(reread, "LNAM"), 0x01000D03u);
  EXPECT_EQ(link_raw(reread, "DATA"), 0x01000D02u);
}
TEST(OmodRows, PackedKeywordListsInsertAndRemoveElements) {
  auto plugin = fo4::read_plugin(make_plugin(omod_data()), "Patch.esp");
  const auto key = fo4::FormKey::parse(k_key);
  const auto mnam = fo4::schema::formlink_list_descriptor(fo4::Signature::from_string(k_omod), "OMOD\\TargetOMODKeywords");
  const auto fnam = fo4::schema::formlink_list_descriptor(fo4::Signature::from_string(k_omod), "OMOD\\FilterKeywords");
  ASSERT_TRUE(mnam.has_value());
  ASSERT_TRUE(fnam.has_value());
  EXPECT_EQ(mnam->subrecord, fo4::Signature::from_string("MNAM"));
  EXPECT_EQ(fnam->subrecord, fo4::Signature::from_string("FNAM"));
  EXPECT_EQ(mnam->storage, fo4::schema::FormLinkListStorage::packed_array);
  EXPECT_EQ(fnam->storage, fo4::schema::FormLinkListStorage::packed_array);
  EXPECT_TRUE(mnam->can_insert);
  EXPECT_TRUE(fnam->can_insert);
  EXPECT_FALSE(mnam->nullable);
  EXPECT_FALSE(fnam->nullable);
  EXPECT_TRUE( fo4::schema::formlink_list_target_allowed(*mnam, fo4::Signature::from_string("KYWD")));
  EXPECT_FALSE( fo4::schema::formlink_list_target_allowed(*mnam, fo4::Signature::from_string("STAT")));
  EXPECT_EQ(fo4::schema::record_formlink_list_size(plugin, key, *mnam), 1u);
  EXPECT_EQ(fo4::schema::record_formlink_list_size(plugin, key, *fnam), 1u);
  const auto keyword = fo4::FormKey::parse(k_keyword_key);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, key, *mnam, 1, keyword), fo4::schema::FormLinkListMutationStatus::updated);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, key, *mnam, 2, fo4::FormKey::parse(k_static_key)),
            fo4::schema::FormLinkListMutationStatus::target_type_mismatch);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, key, *mnam, 3, keyword), fo4::schema::FormLinkListMutationStatus::index_out_of_range);
  EXPECT_EQ(fo4::schema::record_formlink_list_size(plugin, key, *mnam), 2u);
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, key, *mnam, 0), fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(sub_bytes(reread, "MNAM"), u32_bytes(0x01000D02u));
  EXPECT_EQ(sub_bytes(reread, "FNAM"), u32_bytes(0x00000A21u));
  const auto data = sub_bytes(reread, "DATA");
  ASSERT_EQ(data.size(), k_data_size);
  EXPECT_EQ(raw_at(data, 40), 0x00000A12u);
}
TEST(OmodRows, AuthoringMatchesTheXEditSubrecordOrder) {
  const auto constraint = fo4::schema::record_authoring_constraint(fo4::Signature::from_string(k_omod));
  ASSERT_TRUE(constraint.has_value());
  EXPECT_EQ(constraint->placement, fo4::schema::RecordPlacement::top_level);
  constexpr std::string_view k_order[] = {"EDID", "FULL", "DESC", "MODL", "MODT", "MODC", "MODS", "MODF", "DATA", "MNAM", "FNAM", "LNAM", "NAM1", "FLTR"};
  const auto rules = fo4::schema::authoring_subrecords(*constraint);
  ASSERT_EQ(rules.size(), 14u);
  for (std::size_t index = 0; index < rules.size(); ++index) {
    SCOPED_TRACE(index);
    EXPECT_EQ(rules[index].signature, fo4::Signature::from_string(k_order[index]));
    EXPECT_EQ(rules[index].minimum, 0);
    EXPECT_EQ(rules[index].maximum, 1);
  }
  EXPECT_TRUE(rules[3].coupled);
  EXPECT_FALSE(rules[3].has_default());
  auto plugin = fo4::read_plugin(make_plugin(omod_data()), "Patch.esp");
  const auto created = fo4::create_record(plugin, fo4::Signature::from_string(k_omod), "RadicleNewOmod");
  EXPECT_EQ(created.status, fo4::RecordCreateStatus::created);
  const auto* record = fo4::find_record(plugin, created.key);
  ASSERT_NE(record, nullptr);
  ASSERT_EQ(record->subrecords.size(), 1u);
  EXPECT_EQ(record->subrecords[0].signature, fo4::Signature::from_string("EDID"));
}
TEST(ObtsTemplate, PropertyRowUnusedBytesSurviveARewriteOfEveryRow) {
  auto stored = obts_payload();
  const auto row = stored.size() - 24;
  for (const std::size_t at : {1u, 2u, 3u, 5u, 6u, 7u, 10u, 11u}) { stored[row + at] = static_cast<std::byte>(0xA0 + at); }
  auto plugin = fo4::read_plugin(make_object_template_plugin(stored), "Patch.esp");
  EXPECT_EQ(furn_row(plugin, "PropertyProperty"), "322");
  EXPECT_EQ(rewrite_object_template_rows(plugin), 16u);
  EXPECT_EQ(sub_bytes(plugin, "OBTS"), stored);
}
TEST(ObtsTemplate, RowsDecodeKeywordsIncludesAndProperties) {
  const auto plugin = fo4::read_plugin(make_object_template_plugin(obts_payload()), "Patch.esp");
  const auto context = fo4::plugin_form_id_context(plugin);
  EXPECT_EQ(furn_row(plugin, "LevelMin"), "1");
  EXPECT_EQ(furn_row(plugin, "LevelMax"), "2");
  EXPECT_EQ(furn_row(plugin, "ParentCombinationIndex"), "3");
  EXPECT_EQ(furn_row_count(plugin, "Keyword"), 1u);
  EXPECT_EQ(furn_row(plugin, "Keyword"), "2608");
  EXPECT_EQ(fo4::resolve_plugin_form_id(fo4::RawFormId{2608}, context), fo4::FormKey::parse("000A30:Fallout4.esm"));
  EXPECT_EQ(furn_row(plugin, "MinLevelForRanks"), "7");
  EXPECT_EQ(furn_row(plugin, "AltLevelsPerTier"), "3");
  EXPECT_EQ(furn_row_count(plugin, "IncludeMod"), 1u);
  EXPECT_EQ(fo4::resolve_plugin_form_id( fo4::RawFormId{static_cast<std::uint32_t>(std::stoul(*furn_row(plugin, "IncludeMod")))}, context),
            fo4::FormKey::parse("000A31:Fallout4.esm"));
  EXPECT_EQ(furn_row(plugin, "IncludeAttachPointIndex"), "5");
  EXPECT_EQ(furn_row(plugin, "IncludeOptional"), "1");
  EXPECT_EQ(furn_row(plugin, "IncludeDontUseAll"), "0");
  EXPECT_EQ(furn_row_count(plugin, "PropertyValue1"), 1u);
  EXPECT_EQ(furn_row(plugin, "PropertyValueType"), "4");
  EXPECT_EQ(furn_row(plugin, "PropertyProperty"), "322");
  EXPECT_EQ(furn_row(plugin, "PropertyValue1"), "2611");
  EXPECT_EQ(furn_row(plugin, "PropertyValue2"), "1073741824");
}
TEST(ObtsTemplate, VanillaFallout4EsmTemplatesReadAndRewriteUnchangedThroughRows) {
  {
    auto plugin = fo4::read_plugin(make_object_template_plugin(vanilla_armo_obts()), "Patch.esp");
    EXPECT_EQ(furn_row_count(plugin, "Keyword"), 1u);
    EXPECT_EQ(furn_row(plugin, "Keyword"), "2154051");
    EXPECT_EQ(furn_row(plugin, "MinLevelForRanks"), "0");
    EXPECT_EQ(furn_row_count(plugin, "IncludeMod"), 1u);
    EXPECT_EQ(furn_row(plugin, "IncludeMod"), "2154047");
    EXPECT_EQ(furn_row(plugin, "IncludeDontUseAll"), "1");
    EXPECT_EQ(furn_row_count(plugin, "PropertyValue1"), 1u);
    EXPECT_EQ(furn_row(plugin, "PropertyValueType"), "4");
    EXPECT_EQ(furn_row(plugin, "PropertyFunctionType"), "2");
    EXPECT_EQ(furn_row(plugin, "PropertyProperty"), "13");
    EXPECT_EQ(furn_row(plugin, "PropertyValue1"), "2345635");
    EXPECT_EQ(rewrite_object_template_rows(plugin), 16u);
    EXPECT_EQ(sub_bytes(plugin, "OBTS"), vanilla_armo_obts());
  }
  {
    auto plugin = fo4::read_plugin(make_object_template_plugin(vanilla_weap_obts()), "Patch.esp");
    EXPECT_EQ(furn_row_count(plugin, "Keyword"), 0u);
    EXPECT_EQ(furn_row(plugin, "MinLevelForRanks"), "23");
    EXPECT_EQ(furn_row(plugin, "AltLevelsPerTier"), "0");
    EXPECT_EQ(furn_row_count(plugin, "IncludeMod"), 5u);
    EXPECT_EQ(furn_row_count(plugin, "PropertyValue1"), 0u);
    EXPECT_EQ(rewrite_object_template_rows(plugin), 3u + 2u + 5u * 4u);
    EXPECT_EQ(sub_bytes(plugin, "OBTS"), vanilla_weap_obts());
  }
}
TEST(ObtsTemplate, RowsRefuseMalformedTemplates) {
  const auto count_rows = [](Bytes payload) {
    const auto plugin = fo4::read_plugin(make_object_template_plugin(std::move(payload)), "Patch.esp");
    return furn_row_count(plugin, "IncludeMod");
  };
  EXPECT_EQ(count_rows(obts_payload()), 1u);
  EXPECT_THROW(count_rows(Bytes(10)), fo4::schema::ScalarError);
  EXPECT_THROW(count_rows(Bytes(0x10)), fo4::schema::ScalarError);
  {
    auto miscounted = obts_payload();
    miscounted[4] = std::byte{2};
    EXPECT_THROW(count_rows(std::move(miscounted)), fo4::schema::ScalarError);
  }
  {
    auto keywords = obts_payload();
    keywords[0x0F] = std::byte{2};
    EXPECT_THROW(count_rows(std::move(keywords)), fo4::schema::ScalarError);
  }
  {
    auto no_trailer = obts_payload();
    no_trailer.erase(no_trailer.begin() + 0x14, no_trailer.begin() + 0x16);
    EXPECT_THROW(count_rows(std::move(no_trailer)), fo4::schema::ScalarError);
  }
}
TEST(OmodFixture, WrittenPluginReloadsWithTheSameRows) {
  const auto path = std::filesystem::temp_directory_path() / "Omod.esp";
  const auto bytes = make_plugin(omod_data());
  {
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    ASSERT_TRUE(file.good());
  }
  const auto plugin = fo4::read_plugin_file(path);
  const auto key = fo4::FormKey::parse("000D01:Omod.esp");
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  const auto max_rank = scalar_field("OMOD\\MaxRank");
  const auto include = scalar_field("OMOD\\IncludeMod");
  ASSERT_TRUE(max_rank.has_value());
  ASSERT_TRUE(include.has_value());
  EXPECT_EQ(fo4::record_scalar_text(plugin, *record, *max_rank, 0), "3");
  EXPECT_EQ(fo4::record_field_count(plugin, key, *include), 1u);
  EXPECT_EQ(fo4::record_scalar_text(plugin, *record, *include, 0), "2578");
}
TEST(OmodRows, IncludeAndPropertyRowsReadPastTheInlineCountedSlotAndItemSections) {
  const auto plugin = fo4::read_plugin(make_plugin(omod_payload(OmodSpec{})), "Patch.esp");
  EXPECT_EQ(row_count(plugin, "OMOD\\IncludeOptional"), 1u);
  EXPECT_EQ(row_count(plugin, "OMOD\\PropertyStep"), 2u);
  EXPECT_EQ(row_count(plugin, "OMOD\\IncludeMod"), 1u);
  EXPECT_EQ(row_text(plugin, "OMOD\\IncludeMod", 0), "2578");
  EXPECT_EQ(row_text(plugin, "OMOD\\IncludeMinimumLevel", 0), "5");
  EXPECT_EQ(row_text(plugin, "OMOD\\IncludeOptional", 0), "1");
  EXPECT_EQ(row_text(plugin, "OMOD\\IncludeDontUseAll", 0), "0");
  EXPECT_FALSE(row_text(plugin, "OMOD\\IncludeOptional", 1).has_value());
  EXPECT_EQ(row_text(plugin, "OMOD\\PropertyValueType", 0), "1");
  EXPECT_EQ(row_text(plugin, "OMOD\\PropertyValueType", 1), "4");
  EXPECT_EQ(row_text(plugin, "OMOD\\PropertyFunctionType", 0), "2");
  EXPECT_EQ(row_text(plugin, "OMOD\\PropertyProperty", 0), "258");
  EXPECT_EQ(row_text(plugin, "OMOD\\PropertyProperty", 1), "49");
  EXPECT_EQ(row_text(plugin, "OMOD\\PropertyValue1", 0), "1065353216");
  EXPECT_EQ(row_text(plugin, "OMOD\\PropertyValue1", 1), "2579");
  EXPECT_EQ(row_text(plugin, "OMOD\\PropertyValue2", 1), "77");
  const auto step = row_text(plugin, "OMOD\\PropertyStep", 1);
  ASSERT_TRUE(step.has_value());
  EXPECT_FLOAT_EQ(std::stof(*step), -2.0f);
  const auto data = sub_bytes(plugin, "DATA");
  const auto includes = fo4::schema::run_span(data, scalar_field("OMOD\\IncludeOptional")->scalar.address.run);
  const auto properties = fo4::schema::run_span(data, scalar_field("OMOD\\PropertyStep")->scalar.address.run);
  ASSERT_TRUE(includes.has_value());
  ASSERT_TRUE(properties.has_value());
  EXPECT_EQ(includes->base, 40u);
  EXPECT_EQ(includes->count, 1u);
  EXPECT_EQ(properties->base, 47u);
  EXPECT_EQ(properties->count, 2u);
  OmodSpec bare;
  bare.slots.clear();
  bare.items.clear();
  bare.includes.clear();
  bare.properties = {{2, 1, 9, 1, 0, 1.0f}};
  const auto bare_plugin = fo4::read_plugin(make_plugin(omod_payload(bare)), "Patch.esp");
  EXPECT_EQ(row_count(bare_plugin, "OMOD\\IncludeOptional"), 0u);
  EXPECT_EQ(row_count(bare_plugin, "OMOD\\PropertyStep"), 1u);
  EXPECT_EQ(row_text(bare_plugin, "OMOD\\PropertyProperty", 0), "9");
}
TEST(OmodRows, IncludeAndPropertyRowWritesLandOnTheirBytesAndNothingElseMoves) {
  auto plugin = fo4::read_plugin(make_plugin(omod_payload(OmodSpec{})), "Patch.esp");
  EXPECT_EQ(set_row(plugin, "OMOD\\IncludeMod", 0, "2579"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(set_row(plugin, "OMOD\\IncludeOptional", 0, "0"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(set_row(plugin, "OMOD\\IncludeMinimumLevel", 0, "9"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(set_row(plugin, "OMOD\\PropertyFunctionType", 1, "2"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(set_row(plugin, "OMOD\\PropertyValue2", 1, "100"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(set_row(plugin, "OMOD\\PropertyStep", 0, "1.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(set_row(plugin, "OMOD\\PropertyProperty", 0, "258"), fo4::ScalarMutationStatus::unchanged);
  OmodSpec edited;
  edited.includes[0].mod = 0x00000A13;
  edited.includes[0].optional = 0;
  edited.includes[0].minimum_level = 9;
  edited.properties[1].function_type = 2;
  edited.properties[1].value2 = 100;
  edited.properties[0].step = 1.5f;
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(sub_bytes(reread, "DATA"), omod_payload(edited));
}
TEST(OmodRows, IncludeAndPropertyOutOfRangeIndexAndBadValuesDoNotTouchTheRecord) {
  auto plugin = fo4::read_plugin(make_plugin(omod_payload(OmodSpec{})), "Patch.esp");
  const auto before = fo4::test::plugin_state(plugin);
  EXPECT_EQ(set_row(plugin, "OMOD\\IncludeOptional", 1, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(set_row(plugin, "OMOD\\PropertyStep", 2, "1.0"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_THROW(set_row(plugin, "OMOD\\IncludeOptional", 0, "2"), fo4::schema::ScalarError);
  EXPECT_THROW(set_row(plugin, "OMOD\\PropertyFunctionType", 0, "3"), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::test::plugin_state(plugin), before);
}
TEST(OmodRows, IncludeAndPropertyRowsFailClosedWhenTheSectionsDoNotEndAtThePayloadEnd) {
  const auto good = omod_payload(OmodSpec{});
  std::vector<Bytes> bad;
  bad.push_back(good);
  bad.back().push_back(std::byte{0});
  bad.push_back(good);
  std::memcpy(bad.back().data() + 20, u32_bytes(9).data(), 4);
  bad.push_back(good);
  std::memcpy(bad.back().data() + 4, u32_bytes(3).data(), 4);
  bad.push_back(Bytes(good.begin(), good.end() - 1));
  for (const auto& payload : bad) {
    auto plugin = fo4::read_plugin(make_plugin(payload), "Patch.esp");
    EXPECT_THROW(row_count(plugin, "OMOD\\PropertyStep"), fo4::schema::ScalarError);
    EXPECT_THROW(row_text(plugin, "OMOD\\IncludeOptional", 0), fo4::schema::ScalarError);
    EXPECT_THROW(row_count(plugin, "OMOD\\IncludeMod"), fo4::schema::ScalarError);
    const auto before = fo4::test::plugin_state(plugin);
    EXPECT_THROW(set_row(plugin, "OMOD\\PropertyStep", 0, "9"), fo4::schema::ScalarError);
    EXPECT_EQ(fo4::test::plugin_state(plugin), before);
    EXPECT_EQ(row_text(plugin, "OMOD\\MaxRank", 0), "3");
  }
}
TEST(OmodRows, MalformedCountedDataDoesNotHideFixedOffsetAttachPoint) {
  const auto attach_point = fo4::schema::formlink_field_descriptor("OMOD\\AttachPoint");
  const auto include_mod = fo4::schema::scalar_field_descriptor("OMOD\\IncludeMod");
  ASSERT_TRUE(attach_point && include_mod);
  fo4::Record record;
  record.header.signature = fo4::Signature::from_string("OMOD");
  record.header.form_version = 131;
  std::vector<std::byte> data(29);
  data[10] = std::byte{0x41};
  data[11] = std::byte{0x52};
  data[12] = std::byte{0x4D};
  data[13] = std::byte{0x4F};
  data[16] = std::byte{0x02};
  data[17] = std::byte{0x08};
  data[28] = std::byte{0xFF};
  record.subrecords.push_back({fo4::Signature::from_string("DATA"), std::move(data)});
  try {
    fo4::record_field_count(record, *include_mod);
    FAIL() << "malformed counted DATA must not decode";
  } catch (const fo4::schema::ScalarError& error) { EXPECT_NE(std::string(error.what()).find("unexpected binary width"), std::string::npos) << error.what(); }
  const auto point = fo4::record_formlink_field_raw(record, *attach_point, 0);
  ASSERT_TRUE(point.has_value());
  EXPECT_FALSE(point->is_null() || point->is_none());
}
TEST(OmodRows, IncludeWordRowsRefuseADataPayloadShorterThanItsHeader) {
  const auto plugin = fo4::read_plugin(make_plugin(short_omod_data()), "Patch.esp");
  EXPECT_THROW(row_count(plugin, "OMOD\\IncludeMod"), fo4::schema::ScalarError);
  EXPECT_THROW(row_count(plugin, "OMOD\\PropertyValueType"), fo4::schema::ScalarError);
}
TEST(OmodRows, AttachParentSlotRowsReadAndWriteTheInlineCountedSlots) {
  const auto field = scalar_field("OMOD\\AttachParentSlot");
  ASSERT_TRUE(field.has_value());
  EXPECT_EQ(field->scalar.subrecord, fo4::Signature::from_string("DATA"));
  EXPECT_EQ(field->scalar.address.run.start, 20u);
  EXPECT_EQ(static_cast<unsigned>(field->scalar.address.run.count), 4u);
  EXPECT_EQ(static_cast<unsigned>(field->scalar.address.run.index), 0u);
  for (const auto& slots : {std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{0x00000A11},
                            std::vector<std::uint32_t>{0x00000A11, 0x00000A22, 0x00000A33}}) {
    SCOPED_TRACE(slots.size());
    OmodSpec spec;
    spec.slots = slots;
    const auto plugin = fo4::read_plugin(make_plugin(omod_payload(spec)), "Patch.esp");
    EXPECT_EQ(row_count(plugin, "OMOD\\AttachParentSlot"), slots.size());
    for (std::size_t i = 0; i < slots.size(); ++i) { EXPECT_EQ(row_text(plugin, "OMOD\\AttachParentSlot", i), std::to_string(slots[i])); }
    EXPECT_FALSE(row_text(plugin, "OMOD\\AttachParentSlot", slots.size()).has_value());
    EXPECT_EQ(row_text(plugin, "OMOD\\IncludeMod", 0), "2578");
    EXPECT_EQ(row_text(plugin, "OMOD\\PropertyValue1", 1), "2579");
  }
  OmodSpec three;
  three.slots = {0x00000A11, 0x00000A22, 0x00000A33};
  auto plugin = fo4::read_plugin(make_plugin(omod_payload(three)), "Patch.esp");
  const auto before = fo4::test::plugin_state(plugin);
  EXPECT_EQ(set_row(plugin, "OMOD\\AttachParentSlot", 3, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::test::plugin_state(plugin), before);
  EXPECT_EQ(set_row(plugin, "OMOD\\AttachParentSlot", 1, "4660"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(set_row(plugin, "OMOD\\AttachParentSlot", 2, "2611"), fo4::ScalarMutationStatus::unchanged);
  three.slots[1] = 4660;
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(sub_bytes(reread, "DATA"), omod_payload(three));
}
TEST(OmodRows, AttachParentSlotRowsFailClosedWhenTheSectionsDoNotEndAtThePayloadEnd) {
  const auto good = omod_payload(OmodSpec{});
  std::vector<Bytes> bad;
  bad.push_back(good);
  bad.back().push_back(std::byte{0});
  bad.push_back(good);
  std::memcpy(bad.back().data() + 20, u32_bytes(9).data(), 4);
  bad.push_back(Bytes(good.begin(), good.end() - 1));
  for (const auto& payload : bad) {
    auto plugin = fo4::read_plugin(make_plugin(payload), "Patch.esp");
    EXPECT_THROW(row_count(plugin, "OMOD\\AttachParentSlot"), fo4::schema::ScalarError);
    EXPECT_THROW(row_text(plugin, "OMOD\\AttachParentSlot", 0), fo4::schema::ScalarError);
    const auto before = fo4::test::plugin_state(plugin);
    EXPECT_THROW(set_row(plugin, "OMOD\\AttachParentSlot", 0, "9"), fo4::schema::ScalarError);
    EXPECT_EQ(fo4::test::plugin_state(plugin), before);
  }
  const auto stub = fo4::read_plugin(make_plugin(short_omod_data()), "Patch.esp");
  EXPECT_THROW(row_count(stub, "OMOD\\AttachParentSlot"), fo4::schema::ScalarError);
}
TEST(OmodRows, RawByteReaderReturnsTheStoredPropertyWordsAndANonFiniteStep) {
  auto stored = omod_data_with_property(6, 0x00000A13u);
  const auto nan = u32_bytes(0x7FC00001u);
  std::memcpy(stored.data() + stored.size() - 4, nan.data(), 4);
  const auto plugin = fo4::read_plugin(make_plugin(stored), "Patch.esp");
  const auto* record = omod_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto step = scalar_field("OMOD\\PropertyStep");
  const auto value2 = scalar_field("OMOD\\PropertyValue2");
  ASSERT_TRUE(step.has_value());
  ASSERT_TRUE(value2.has_value());
  EXPECT_THROW(fo4::record_scalar_text(plugin, *record, *step, 0), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::record_scalar_bytes(*record, *step, 0), (std::optional<Bytes>{nan}));
  EXPECT_EQ(fo4::record_scalar_bytes(*record, *value2, 0), (std::optional<Bytes>{u32_bytes(0x40000000u)}));
  EXPECT_FALSE(fo4::record_scalar_bytes(*record, *step, 1).has_value());
}
}  // namespace sec_test_omod_rows_p1

namespace sec_test_destructible_header {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter;
namespace {
fo4::FormKey bare_key() { return fo4::FormKey::parse("000C01:Patch.esp"); }
Bytes dest_payload() {
  ByteWriter out;
  out.i32(100);
  out.u8(0);
  out.u8(0);
  out.u16(0);
  return out.bytes;
}
Bytes make_plugin() {
  ByteWriter out;
  out.raw(fo4::test::make_tes4_plugin(0, 1.0f, {"Fallout4.esm"}));
  const auto acti_group = fo4::test::begin_group(out, "ACTI", 0);
  const auto bare = fo4::test::begin_record(out, "ACTI", 0, 0x01000C01);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Bare\0", 5});
  fo4::test::end_record(out, bare);
  const auto modelled = fo4::test::begin_record(out, "ACTI", 0, 0x01000C02);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Modelled\0", 9});
  fo4::test::write_subrecord(out, "OBND", Bytes(12));
  fo4::test::write_subrecord(out, "MODL", std::string_view{"a.nif\0", 6});
  fo4::test::write_subrecord(out, "MODT", Bytes(12));
  fo4::test::write_subrecord(out, "KSIZ", Bytes{std::byte{1}, std::byte{0}, std::byte{0}, std::byte{0}});
  fo4::test::write_subrecord(out, "KWDA", Bytes(4));
  fo4::test::end_record(out, modelled);
  const auto navmeshed = fo4::test::begin_record(out, "ACTI", 0, 0x01000C03);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Navmeshed\0", 10});
  fo4::test::write_subrecord(out, "NVNM", Bytes(4));
  fo4::test::end_record(out, navmeshed);
  const auto staged = fo4::test::begin_record(out, "ACTI", 0, 0x01000C07);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Staged\0", 7});
  fo4::test::write_subrecord(out, "DSTD", Bytes(20));
  fo4::test::write_subrecord(out, "DSTD", Bytes(20));
  fo4::test::end_record(out, staged);
  const auto damaged = fo4::test::begin_record(out, "ACTI", 0, 0x01000C08);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Damaged\0", 8});
  fo4::test::write_subrecord(out, "DAMC", Bytes(8));
  fo4::test::end_record(out, damaged);
  const auto crowded = fo4::test::begin_record(out, "ACTI", 0, 0x01000C09);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Crowded\0", 8});
  for (int i = 0; i < 256; ++i) fo4::test::write_subrecord(out, "DSTD", Bytes(20));
  fo4::test::end_record(out, crowded);
  const auto headerless = fo4::test::begin_record(out, "ACTI", 0, 0x01000C0B);
  fo4::test::write_subrecord(out, "VMAD", Bytes(6));
  fo4::test::write_subrecord(out, "OBND", Bytes(12));
  fo4::test::write_subrecord(out, "MODL", std::string_view{"h.nif\0", 6});
  fo4::test::write_subrecord(out, "MODT", Bytes(12));
  fo4::test::write_subrecord(out, "KSIZ", Bytes{std::byte{1}, std::byte{0}, std::byte{0}, std::byte{0}});
  fo4::test::end_record(out, headerless);
  const auto crossed = fo4::test::begin_record(out, "ACTI", 0, 0x01000C0C);
  fo4::test::write_subrecord(out, "KSIZ", Bytes{std::byte{1}, std::byte{0}, std::byte{0}, std::byte{0}});
  fo4::test::write_subrecord(out, "OBND", Bytes(12));
  fo4::test::end_record(out, crossed);
  fo4::test::end_group(out, acti_group);
  const auto door_group = fo4::test::begin_group(out, "DOOR", 0);
  const auto door = fo4::test::begin_record(out, "DOOR", 0, 0x01000C04);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Plain\0", 6});
  fo4::test::end_record(out, door);
  fo4::test::end_group(out, door_group);
  const auto stat_group = fo4::test::begin_group(out, "STAT", 0);
  const auto stat = fo4::test::begin_record(out, "STAT", 0, 0x01000C05);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Prop\0", 5});
  fo4::test::end_record(out, stat);
  fo4::test::end_group(out, stat_group);
  const auto armo_group = fo4::test::begin_group(out, "ARMO", 0);
  const auto twice = fo4::test::begin_record(out, "ARMO", 0, 0x01000C06);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Twice\0", 6});
  fo4::test::write_subrecord(out, "DEST", dest_payload());
  fo4::test::write_subrecord(out, "DEST", dest_payload());
  fo4::test::write_subrecord(out, "DATA", Bytes(12));
  fo4::test::end_record(out, twice);
  fo4::test::end_group(out, armo_group);
  const auto furn_group = fo4::test::begin_group(out, "FURN", 0);
  const auto marker = fo4::test::begin_record(out, "FURN", 0, 0x01000C0A);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"MarkerFurn\0", 11});
  fo4::test::write_subrecord(out, "ENAM", Bytes(4));
  fo4::test::write_subrecord(out, "NAM0", Bytes(4));
  fo4::test::write_subrecord(out, "FNPR", Bytes(4));
  fo4::test::write_subrecord(out, "XMRK", std::string_view{"Marker.nif\0", 11});
  fo4::test::write_subrecord(out, "SNAM", Bytes(24));
  fo4::test::write_subrecord(out, "NVNM", Bytes(4));
  fo4::test::end_record(out, marker);
  fo4::test::end_group(out, furn_group);
  return out.bytes;
}
std::vector<std::string> signatures_at(const fo4::Plugin& plugin, std::string_view key) {
  std::vector<std::string> out;
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) return out;
  for (const auto& subrecord : record->subrecords) out.push_back(subrecord.signature.to_string());
  return out;
}
const fo4::Subrecord* subrecord_at(const fo4::Plugin& plugin, std::string_view key, std::string_view signature, std::size_t ordinal) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) return nullptr;
  std::size_t seen = 0;
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature.to_string() != signature) continue;
    if (seen == ordinal) return &subrecord;
    ++seen;
  }
  return nullptr;
}
std::uint8_t byte_at(const Bytes& data, std::size_t offset) { return std::to_integer<std::uint8_t>(data[offset]); }
std::uint32_t u32_at(const Bytes& data, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) { value |= static_cast<std::uint32_t>(byte_at(data, offset + i)) << (8 * i); }
  return value;
}
std::int32_t i32_at(const Bytes& data, std::size_t offset) { return static_cast<std::int32_t>(u32_at(data, offset)); }
fo4::schema::ScalarFieldDescriptor scalar_row(std::string_view signature, std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor( fo4::Signature::from_string(signature), path);
  if (!field.has_value()) throw std::runtime_error(std::string(path));
  return *field;
}
std::string read_row(const fo4::Plugin& plugin, const fo4::FormKey& key, const fo4::schema::ScalarFieldDescriptor& field, std::size_t index) {
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) return {};
  const auto resolved = fo4::schema::resolve_field_slots( *record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
  if (index >= resolved.slots.size()) return {};
  const auto slot = resolved.slots[index];
  return fo4::schema::decode_scalar( fo4::schema::scalar_slot_bytes(record->subrecords[slot.subrecord].data, slot, field.scalar), field.scalar);
}
}  // namespace
TEST(DestructibleHeader, InsertAndRemoveCreateAndDropTheWholeGroup) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto bare = bare_key();
  const auto modelled = fo4::FormKey::parse("000C02:Patch.esp");
  const auto door = fo4::FormKey::parse("000C04:Patch.esp");
  const auto stat = fo4::FormKey::parse("000C05:Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_EQ(fo4::insert_destructible_header(plugin, fo4::FormKey::parse("000C99:Patch.esp")), fo4::DestructibleHeaderStatus::record_missing);
  EXPECT_EQ(fo4::insert_destructible_header(plugin, stat), fo4::DestructibleHeaderStatus::record_mismatch);
  EXPECT_EQ(fo4::insert_destructible_header(plugin, bare), fo4::DestructibleHeaderStatus::updated);
  EXPECT_EQ(fo4::insert_destructible_header(plugin, bare), fo4::DestructibleHeaderStatus::header_present);
  EXPECT_EQ(fo4::insert_destructible_header(plugin, modelled), fo4::DestructibleHeaderStatus::updated);
  EXPECT_EQ(fo4::insert_destructible_header(plugin, door), fo4::DestructibleHeaderStatus::updated);
  const auto health = scalar_row("ACTI", "ACTI\\DestructionHealth");
  const auto value = scalar_row("ACTI", "ACTI\\DestructionResistanceValue");
  EXPECT_EQ(fo4::set_record_scalar(plugin, bare, health, 0, "800"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::insert_destructible_stage(plugin, bare, 0), fo4::DestructibleStageMutationStatus::updated);
  const auto built = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signatures_at(built, "000C01:Patch.esp"), (std::vector<std::string>{"EDID", "DEST", "DSTD", "DSTF"}));
  EXPECT_EQ(signatures_at(built, "000C02:Patch.esp"), (std::vector<std::string>{"EDID", "OBND", "MODL", "MODT", "DEST", "KSIZ", "KWDA"}));
  EXPECT_EQ(signatures_at(built, "000C04:Patch.esp"), (std::vector<std::string>{"EDID", "DEST"}));
  const auto* dest = subrecord_at(built, "000C01:Patch.esp", "DEST", 0);
  ASSERT_NE(dest, nullptr);
  ASSERT_EQ(dest->data.size(), 8u);
  EXPECT_EQ(i32_at(dest->data, 0), 800);
  EXPECT_EQ(byte_at(dest->data, 4), 1u);
  EXPECT_EQ(byte_at(dest->data, 5), 0u);
  EXPECT_EQ(byte_at(dest->data, 6), 0u);
  EXPECT_EQ(byte_at(dest->data, 7), 0u);
  const auto* dstd = subrecord_at(built, "000C01:Patch.esp", "DSTD", 0);
  ASSERT_NE(dstd, nullptr);
  EXPECT_EQ(dstd->data.size(), 20u);
  EXPECT_EQ(u32_at(dstd->data, 0), 0u);
  const auto* dstf = subrecord_at(built, "000C01:Patch.esp", "DSTF", 0);
  ASSERT_NE(dstf, nullptr);
  EXPECT_EQ(dstf->data.size(), 0u);
  const auto* modelled_dest = subrecord_at(built, "000C02:Patch.esp", "DEST", 0);
  ASSERT_NE(modelled_dest, nullptr);
  EXPECT_EQ(i32_at(modelled_dest->data, 0), 0);
  EXPECT_EQ(byte_at(modelled_dest->data, 4), 0u);
  EXPECT_EQ(read_row(built, bare, health, 0), "800");
  EXPECT_EQ(read_row(built, bare, value, 0), "");
  EXPECT_EQ(fo4::remove_destructible_header(plugin, bare), fo4::DestructibleHeaderStatus::updated);
  EXPECT_EQ(fo4::remove_destructible_header(plugin, bare), fo4::DestructibleHeaderStatus::header_missing);
  EXPECT_EQ(fo4::remove_destructible_header(plugin, stat), fo4::DestructibleHeaderStatus::record_mismatch);
  EXPECT_EQ(fo4::remove_destructible_header(plugin, fo4::FormKey::parse("000C99:Patch.esp")), fo4::DestructibleHeaderStatus::record_missing);
  EXPECT_EQ(fo4::remove_destructible_header(plugin, modelled), fo4::DestructibleHeaderStatus::updated);
  EXPECT_EQ(fo4::remove_destructible_header(plugin, door), fo4::DestructibleHeaderStatus::updated);
  const auto cleared = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signatures_at(cleared, "000C01:Patch.esp"), (std::vector<std::string>{"EDID"}));
  EXPECT_EQ(signatures_at(cleared, "000C02:Patch.esp"), (std::vector<std::string>{"EDID", "OBND", "MODL", "MODT", "KSIZ", "KWDA"}));
  EXPECT_EQ(signatures_at(cleared, "000C04:Patch.esp"), (std::vector<std::string>{"EDID"}));
  EXPECT_EQ(fo4::write_plugin(plugin), original);
}
TEST(DestructibleHeader, InsertOrdersTheHeaderWithoutEdidAndRefusesACrossedRecord) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  const auto headerless = fo4::FormKey::parse("000C0B:Patch.esp");
  const auto crossed = fo4::FormKey::parse("000C0C:Patch.esp");
  EXPECT_EQ(fo4::insert_destructible_header(plugin, crossed), fo4::DestructibleHeaderStatus::unknown_order);
  EXPECT_EQ(fo4::write_plugin(plugin), original);
  EXPECT_EQ(fo4::insert_destructible_header(plugin, headerless), fo4::DestructibleHeaderStatus::updated);
  const auto built = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signatures_at(built, "000C0B:Patch.esp"), (std::vector<std::string>{"VMAD", "OBND", "MODL", "MODT", "DEST", "KSIZ"}));
  EXPECT_EQ(signatures_at(built, "000C0C:Patch.esp"), (std::vector<std::string>{"KSIZ", "OBND"}));
  EXPECT_EQ(fo4::remove_destructible_header(plugin, headerless), fo4::DestructibleHeaderStatus::updated);
  EXPECT_EQ(fo4::write_plugin(plugin), original);
}
TEST(DestructibleHeader, InsertRefusesARecordWithASubrecordOutsideItsRules) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_EQ(fo4::insert_destructible_header(plugin, fo4::FormKey::parse("000C03:Patch.esp")), fo4::DestructibleHeaderStatus::unknown_order);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(DestructibleHeader, InsertRefusesAStageCountThatDoesNotFitTheByte) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_EQ(fo4::insert_destructible_header(plugin, fo4::FormKey::parse("000C09:Patch.esp")), fo4::DestructibleHeaderStatus::too_many_stages);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(DestructibleHeader, DuplicatedHeaderIsPresentToInsertAndRemovable) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto twice = fo4::FormKey::parse("000C06:Patch.esp");
  EXPECT_EQ(fo4::insert_destructible_header(plugin, twice), fo4::DestructibleHeaderStatus::header_present);
  EXPECT_EQ(fo4::remove_destructible_header(plugin, twice), fo4::DestructibleHeaderStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signatures_at(reread, "000C06:Patch.esp"), (std::vector<std::string>{"EDID", "DATA"}));
  EXPECT_EQ(fo4::remove_destructible_header(plugin, twice), fo4::DestructibleHeaderStatus::header_missing);
}
TEST(DestructibleHeader, InsertSeedsTheStageCountAndRemoveDropsStagesWithoutADestHeader) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto staged = fo4::FormKey::parse("000C07:Patch.esp");
  EXPECT_EQ(fo4::insert_destructible_header(plugin, staged), fo4::DestructibleHeaderStatus::updated);
  const auto built = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signatures_at(built, "000C07:Patch.esp"), (std::vector<std::string>{"EDID", "DEST", "DSTD", "DSTD"}));
  const auto* dest = subrecord_at(built, "000C07:Patch.esp", "DEST", 0);
  ASSERT_NE(dest, nullptr);
  ASSERT_EQ(dest->data.size(), 8u);
  EXPECT_EQ(byte_at(dest->data, 4), 2u);
  EXPECT_EQ(fo4::remove_destructible_header(plugin, staged), fo4::DestructibleHeaderStatus::updated);
  const auto cleared = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signatures_at(cleared, "000C07:Patch.esp"), (std::vector<std::string>{"EDID"}));
  EXPECT_EQ(fo4::remove_destructible_header(plugin, staged), fo4::DestructibleHeaderStatus::header_missing);
}
TEST(DestructibleHeader, DamcWithoutDestIsRefusedOnInsertAndCleanedByRemove) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto damaged = fo4::FormKey::parse("000C08:Patch.esp");
  EXPECT_EQ(fo4::insert_destructible_header(plugin, damaged), fo4::DestructibleHeaderStatus::header_present);
  EXPECT_EQ(signatures_at(plugin, "000C08:Patch.esp"), (std::vector<std::string>{"EDID", "DAMC"}));
  EXPECT_EQ(fo4::remove_destructible_header(plugin, damaged), fo4::DestructibleHeaderStatus::updated);
  const auto cleared = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signatures_at(cleared, "000C08:Patch.esp"), (std::vector<std::string>{"EDID"}));
  EXPECT_EQ(fo4::remove_destructible_header(plugin, damaged), fo4::DestructibleHeaderStatus::header_missing);
}
TEST(DestructibleHeader, AFreshHeaderGainsItsFirstResistanceDirectlyAfterDest) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto bare = bare_key();
  const auto modelled = fo4::FormKey::parse("000C02:Patch.esp");
  const auto resistances = fo4::schema::counted_array_descriptor( fo4::Signature::from_string("ACTI"), "ACTI\\DestructionResistances") .value();
  EXPECT_EQ(fo4::insert_record_counted_element(plugin, bare, resistances, 0), fo4::CountedArrayMutationStatus::subrecord_missing);
  ASSERT_EQ(fo4::insert_destructible_header(plugin, bare), fo4::DestructibleHeaderStatus::updated);
  ASSERT_EQ(fo4::insert_destructible_stage(plugin, bare, 0), fo4::DestructibleStageMutationStatus::updated);
  EXPECT_EQ(fo4::insert_record_counted_element(plugin, bare, resistances, 1), fo4::CountedArrayMutationStatus::index_out_of_range);
  ASSERT_EQ(fo4::insert_record_counted_element(plugin, bare, resistances, 0), fo4::CountedArrayMutationStatus::updated);
  EXPECT_EQ(fo4::set_destructible_resistance_value(plugin, bare, 0, 25), fo4::DestructibleEditStatus::updated);
  EXPECT_EQ(fo4::set_destructible_resistance_damage_type(plugin, bare, 0, "000800:Fallout4.esm"), fo4::DestructibleEditStatus::updated);
  ASSERT_EQ(fo4::insert_destructible_header(plugin, modelled), fo4::DestructibleHeaderStatus::updated);
  EXPECT_EQ(fo4::set_record_counted_element_hex(plugin, modelled, resistances, 1, "0008000019000000"), fo4::CountedArrayMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_counted_element_hex(plugin, modelled, resistances, 0, "0008000019000000"), fo4::CountedArrayMutationStatus::updated);
  const auto built = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signatures_at(built, "000C01:Patch.esp"), (std::vector<std::string>{"EDID", "DEST", "DAMC", "DSTD", "DSTF"}));
  EXPECT_EQ(signatures_at(built, "000C02:Patch.esp"), (std::vector<std::string>{"EDID", "OBND", "MODL", "MODT", "DEST", "DAMC", "KSIZ", "KWDA"}));
  const auto* damc = subrecord_at(built, "000C01:Patch.esp", "DAMC", 0);
  ASSERT_NE(damc, nullptr);
  ASSERT_EQ(damc->data.size(), 8u);
  EXPECT_EQ(u32_at(damc->data, 0), 0x800u);
  EXPECT_EQ(u32_at(damc->data, 4), 25u);
}
TEST(DestructibleHeader, InsertAcceptsAFurnRecordThatCarriesMarkerData) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = fo4::FormKey::parse("000C0A:Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_EQ(fo4::insert_destructible_header(plugin, key), fo4::DestructibleHeaderStatus::updated);
  const auto built = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signatures_at(built, "000C0A:Patch.esp"), (std::vector<std::string>{"EDID", "DEST", "ENAM", "NAM0", "FNPR", "XMRK", "SNAM", "NVNM"}));
  EXPECT_EQ(fo4::remove_destructible_header(plugin, key), fo4::DestructibleHeaderStatus::updated);
  EXPECT_EQ(fo4::write_plugin(plugin), original);
}
}  // namespace sec_test_destructible_header
