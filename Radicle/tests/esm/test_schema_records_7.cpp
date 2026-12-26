#include "esm_test_helpers.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/plugin/semantic_fields.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/form_links.hpp"
#include "esm_record_schema_fixture.hpp"

namespace sec_test_kwda_formlink_lists {
namespace {
const fo4::Subrecord* find(const fo4::Record& record, std::string_view signature) {
  const auto sig = fo4::Signature::from_string(signature);
  for (const auto& subrecord : record.subrecords) { if (subrecord.signature == sig) return &subrecord; }
  return nullptr;
}
std::size_t index_of(const fo4::Record& record, std::string_view signature) {
  const auto sig = fo4::Signature::from_string(signature);
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) { if (record.subrecords[i].signature == sig) return i; }
  return record.subrecords.size();
}
std::uint32_t ksiz_value(const fo4::Record& record) {
  const auto* ksiz = find(record, "KSIZ");
  EXPECT_NE(ksiz, nullptr);
  EXPECT_EQ(ksiz->data.size(), 4u);
  std::uint32_t value = 0;
  if (ksiz != nullptr && ksiz->data.size() == 4) { std::memcpy(&value, ksiz->data.data(), sizeof(value)); }
  return value;
}
std::vector<std::uint32_t> kwda_values(const fo4::Record& record) {
  std::vector<std::uint32_t> out;
  const auto* kwda = find(record, "KWDA");
  if (kwda == nullptr) return out;
  EXPECT_EQ(kwda->data.size() % 4, 0u);
  for (std::size_t offset = 0; offset + 4 <= kwda->data.size(); offset += 4) {
    std::uint32_t value = 0;
    std::memcpy(&value, kwda->data.data() + offset, sizeof(value));
    out.push_back(value);
  }
  return out;
}
std::vector<std::byte> plugin_with_keywords() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 6, 0x804, 1.0f, 0, 131);
  const auto kywd_group = fo4::test::begin_group(out, "KYWD", 0);
  for (const std::uint32_t id : {0x00000801u, 0x00000802u, 0x00000803u}) {
    const auto kywd = fo4::test::begin_record(out, "KYWD", 0, id, 131);
    fo4::test::end_record(out, kywd);
  }
  fo4::test::end_group(out, kywd_group);
  const auto misc_group = fo4::test::begin_group(out, "MISC", 0);
  const auto misc = fo4::test::begin_record(out, "MISC", 0, 0x00000800, 131);
  fo4::test::end_record(out, misc);
  fo4::test::end_group(out, misc_group);
  const auto weap_group = fo4::test::begin_group(out, "WEAP", 0);
  auto full = fo4::test::begin_record(out, "WEAP", 0, 0x00000900, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("KeyedGun"));
  fo4::test::ByteWriter znam;
  znam.u32(0);
  fo4::test::write_subrecord(out, "ZNAM", znam.bytes);
  fo4::test::ByteWriter ksiz;
  ksiz.u32(2);
  fo4::test::write_subrecord(out, "KSIZ", ksiz.bytes);
  fo4::test::ByteWriter kwda;
  kwda.u32(0x00000801);
  kwda.u32(0x00000802);
  fo4::test::write_subrecord(out, "KWDA", kwda.bytes);
  fo4::test::end_record(out, full);
  auto empty = fo4::test::begin_record(out, "WEAP", 0, 0x00000901, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("BareGun"));
  fo4::test::ByteWriter znam2;
  znam2.u32(0);
  fo4::test::write_subrecord(out, "ZNAM", znam2.bytes);
  fo4::test::end_record(out, empty);
  fo4::test::end_group(out, weap_group);
  return out.bytes;
}
fo4::schema::FormLinkListDescriptor keywords_descriptor() {
  const auto descriptor = fo4::schema::formlink_list_descriptor_by_field( fo4::Signature::from_string("WEAP"), "Keywords");
  EXPECT_TRUE(descriptor.has_value());
  return descriptor.value_or(fo4::schema::FormLinkListDescriptor{});
}
std::vector<std::byte> plugin_with_bare_record( std::string_view record_sig, const std::vector<std::string_view>& subrecords) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 2, 0x200, 1.0f, 0, 131);
  const auto kywd_group = fo4::test::begin_group(out, "KYWD", 0);
  const auto kywd = fo4::test::begin_record(out, "KYWD", 0, 0x00000001, 131);
  fo4::test::end_record(out, kywd);
  fo4::test::end_group(out, kywd_group);
  const auto group = fo4::test::begin_group(out, record_sig, 0);
  auto rec = fo4::test::begin_record(out, record_sig, 0, 0x00000100, 131);
  for (const auto sub : subrecords) {
    fo4::test::ByteWriter payload;
    payload.u32(0);
    fo4::test::write_subrecord(out, sub, payload.bytes);
  }
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, group);
  return out.bytes;
}
}  // namespace
TEST(KwdaFormLinkList, ResolvesKeywordsByFieldAlias) {
  const auto descriptor = fo4::schema::formlink_list_descriptor_by_field( fo4::Signature::from_string("WEAP"), "Keywords");
  ASSERT_TRUE(descriptor.has_value());
  EXPECT_EQ(descriptor->record, fo4::Signature::from_string("WEAP"));
  EXPECT_EQ(descriptor->subrecord, fo4::Signature::from_string("KWDA"));
  EXPECT_EQ(descriptor->counter, fo4::Signature::from_string("KSIZ"));
  EXPECT_EQ(descriptor->storage, fo4::schema::FormLinkListStorage::packed_array);
  EXPECT_EQ(descriptor->path, "WEAP\\Keywords");
  EXPECT_TRUE(descriptor->can_insert);
  EXPECT_FALSE(descriptor->wildcard_target);
  EXPECT_FALSE(descriptor->nullable);
}
TEST(KwdaFormLinkList, TypedTargetAcceptsOnlyKeyword) {
  const auto descriptor = keywords_descriptor();
  EXPECT_TRUE(fo4::schema::formlink_list_target_allowed( descriptor, fo4::Signature::from_string("KYWD")));
  EXPECT_FALSE(fo4::schema::formlink_list_target_allowed( descriptor, fo4::Signature::from_string("MISC")));
  EXPECT_FALSE(fo4::schema::formlink_list_target_allowed( descriptor, fo4::Signature::from_string("WEAP")));
}
TEST(KwdaFormLinkList, CountsPackedElements) {
  auto plugin = fo4::read_plugin(plugin_with_keywords(), "Guns.esp");
  const auto descriptor = keywords_descriptor();
  EXPECT_EQ(fo4::schema::record_formlink_list_size( plugin, fo4::FormKey::parse("000900:Guns.esp"), descriptor), 2u);
  EXPECT_EQ(fo4::schema::record_formlink_list_size( plugin, fo4::FormKey::parse("000901:Guns.esp"), descriptor), 0u);
}
TEST(KwdaFormLinkList, AppendsIntoPackedArrayAndBumpsCounter) {
  auto plugin = fo4::read_plugin(plugin_with_keywords(), "Guns.esp");
  const auto key = fo4::FormKey::parse("000900:Guns.esp");
  const auto target = fo4::FormKey::parse("000803:Guns.esp");
  const auto descriptor = keywords_descriptor();
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, key, descriptor, 2, target), fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Guns.esp");
  const auto* weap = fo4::find_record(reread, key);
  ASSERT_NE(weap, nullptr);
  EXPECT_EQ(ksiz_value(*weap), 3u);
  const auto values = kwda_values(*weap);
  ASSERT_EQ(values.size(), 3u);
  EXPECT_EQ(values[0], 0x00000801u);
  EXPECT_EQ(values[1], 0x00000802u);
  EXPECT_EQ(values[2], 0x00000803u);
}
TEST(KwdaFormLinkList, RemovesMatchingValueAndDecrementsCounter) {
  auto plugin = fo4::read_plugin(plugin_with_keywords(), "Guns.esp");
  const auto key = fo4::FormKey::parse("000900:Guns.esp");
  const auto target = fo4::FormKey::parse("000801:Guns.esp");
  const auto descriptor = keywords_descriptor();
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_elements_matching( plugin, key, descriptor, target), 1u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Guns.esp");
  const auto* weap = fo4::find_record(reread, key);
  ASSERT_NE(weap, nullptr);
  EXPECT_EQ(ksiz_value(*weap), 1u);
  const auto values = kwda_values(*weap);
  ASSERT_EQ(values.size(), 1u);
  EXPECT_EQ(values[0], 0x00000802u);
}
TEST(KwdaFormLinkList, RemovingLastElementDropsKsizAndKwda) {
  auto plugin = fo4::read_plugin(plugin_with_keywords(), "Guns.esp");
  const auto key = fo4::FormKey::parse("000900:Guns.esp");
  const auto descriptor = keywords_descriptor();
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_elements_matching( plugin, key, descriptor, fo4::FormKey::parse("000801:Guns.esp")), 1u);
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_elements_matching( plugin, key, descriptor, fo4::FormKey::parse("000802:Guns.esp")), 1u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Guns.esp");
  const auto* weap = fo4::find_record(reread, key);
  ASSERT_NE(weap, nullptr);
  EXPECT_EQ(find(*weap, "KWDA"), nullptr);
  EXPECT_EQ(find(*weap, "KSIZ"), nullptr);
  EXPECT_EQ(fo4::schema::record_formlink_list_size(reread, key, descriptor), 0u);
}
TEST(KwdaFormLinkList, CreatesKeywordBlockAfterAnchorWhenEmpty) {
  auto plugin = fo4::read_plugin(plugin_with_keywords(), "Guns.esp");
  const auto key = fo4::FormKey::parse("000901:Guns.esp");
  const auto target = fo4::FormKey::parse("000801:Guns.esp");
  const auto descriptor = keywords_descriptor();
  ASSERT_EQ(fo4::schema::record_formlink_list_size(plugin, key, descriptor), 0u);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, key, descriptor, 0, target), fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Guns.esp");
  const auto* weap = fo4::find_record(reread, key);
  ASSERT_NE(weap, nullptr);
  EXPECT_EQ(ksiz_value(*weap), 1u);
  const auto values = kwda_values(*weap);
  ASSERT_EQ(values.size(), 1u);
  EXPECT_EQ(values[0], 0x00000801u);
  const auto znam = index_of(*weap, "ZNAM");
  const auto ksiz = index_of(*weap, "KSIZ");
  const auto kwda = index_of(*weap, "KWDA");
  EXPECT_EQ(ksiz, znam + 1);
  EXPECT_EQ(kwda, ksiz + 1);
}
TEST(KwdaFormLinkList, RejectsNonKeywordLocalTarget) {
  auto plugin = fo4::read_plugin(plugin_with_keywords(), "Guns.esp");
  const auto key = fo4::FormKey::parse("000900:Guns.esp");
  const auto misc = fo4::FormKey::parse("000800:Guns.esp");
  const auto descriptor = keywords_descriptor();
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, key, descriptor, 2, misc), fo4::schema::FormLinkListMutationStatus::target_type_mismatch);
}
TEST(KwdaFormLinkList, OverwritesElementInPlace) {
  auto plugin = fo4::read_plugin(plugin_with_keywords(), "Guns.esp");
  const auto key = fo4::FormKey::parse("000900:Guns.esp");
  const auto descriptor = keywords_descriptor();
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element( plugin, key, descriptor, 0, fo4::FormKey::parse("000803:Guns.esp")),
            fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Guns.esp");
  const auto* weap = fo4::find_record(reread, key);
  ASSERT_NE(weap, nullptr);
  EXPECT_EQ(ksiz_value(*weap), 2u);
  const auto values = kwda_values(*weap);
  ASSERT_EQ(values.size(), 2u);
  EXPECT_EQ(values[0], 0x00000803u);
  EXPECT_EQ(values[1], 0x00000802u);
}
TEST(KwdaFormLinkList, SetRejectsNonKeywordLocalTarget) {
  auto plugin = fo4::read_plugin(plugin_with_keywords(), "Guns.esp");
  const auto key = fo4::FormKey::parse("000900:Guns.esp");
  const auto descriptor = keywords_descriptor();
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element( plugin, key, descriptor, 0, fo4::FormKey::parse("000800:Guns.esp")),
            fo4::schema::FormLinkListMutationStatus::target_type_mismatch);
}
TEST(KwdaFormLinkList, RemovesElementByIndex) {
  auto plugin = fo4::read_plugin(plugin_with_keywords(), "Guns.esp");
  const auto key = fo4::FormKey::parse("000900:Guns.esp");
  const auto descriptor = keywords_descriptor();
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, key, descriptor, 0), fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Guns.esp");
  const auto* weap = fo4::find_record(reread, key);
  ASSERT_NE(weap, nullptr);
  EXPECT_EQ(ksiz_value(*weap), 1u);
  const auto values = kwda_values(*weap);
  ASSERT_EQ(values.size(), 1u);
  EXPECT_EQ(values[0], 0x00000802u);
}
TEST(KwdaFormLinkList, MovesElementWithinArray) {
  auto plugin = fo4::read_plugin(plugin_with_keywords(), "Guns.esp");
  const auto key = fo4::FormKey::parse("000900:Guns.esp");
  const auto descriptor = keywords_descriptor();
  EXPECT_EQ(fo4::schema::move_record_formlink_list_element(plugin, key, descriptor, 0, 1), fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Guns.esp");
  const auto* weap = fo4::find_record(reread, key);
  ASSERT_NE(weap, nullptr);
  EXPECT_EQ(ksiz_value(*weap), 2u);
  const auto values = kwda_values(*weap);
  ASSERT_EQ(values.size(), 2u);
  EXPECT_EQ(values[0], 0x00000802u);
  EXPECT_EQ(values[1], 0x00000801u);
}
TEST(KwdaFormLinkList, ClearsAllKeywords) {
  auto plugin = fo4::read_plugin(plugin_with_keywords(), "Guns.esp");
  const auto key = fo4::FormKey::parse("000900:Guns.esp");
  const auto descriptor = keywords_descriptor();
  EXPECT_EQ(fo4::schema::clear_record_formlink_list(plugin, key, descriptor), fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Guns.esp");
  const auto* weap = fo4::find_record(reread, key);
  ASSERT_NE(weap, nullptr);
  EXPECT_EQ(find(*weap, "KWDA"), nullptr);
  EXPECT_EQ(find(*weap, "KSIZ"), nullptr);
  EXPECT_EQ(fo4::schema::record_formlink_list_size(reread, key, descriptor), 0u);
}
TEST(KwdaFormLinkList, SparseWeapPlacesKeywordsCanonicallyNotAtEnd) {
  auto plugin = fo4::read_plugin( plugin_with_bare_record("WEAP", {"OBND", "DNAM"}), "Guns.esp");
  const auto key = fo4::FormKey::parse("000100:Guns.esp");
  const auto target = fo4::FormKey::parse("000001:Guns.esp");
  const auto descriptor = keywords_descriptor();
  ASSERT_EQ(fo4::schema::record_formlink_list_size(plugin, key, descriptor), 0u);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, key, descriptor, 0, target), fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Guns.esp");
  const auto* weap = fo4::find_record(reread, key);
  ASSERT_NE(weap, nullptr);
  const auto obnd = index_of(*weap, "OBND");
  const auto ksiz = index_of(*weap, "KSIZ");
  const auto kwda = index_of(*weap, "KWDA");
  const auto dnam = index_of(*weap, "DNAM");
  EXPECT_EQ(ksiz, obnd + 1);
  EXPECT_EQ(kwda, ksiz + 1);
  EXPECT_LT(kwda, dnam);
}
TEST(KwdaFormLinkList, EveryKeywordRecordAnchorsBeforeItsSuccessor) {
  struct Case {
    std::string_view record;
    std::string_view successor;
  };
  static constexpr Case kCases[] = {
    {"ACTI", "PRPS"}, {"ALCH", "MODL"}, {"AMMO", "DATA"}, {"ARMO", "DESC"}, {"ARTO", "MODL"}, {"BOOK", "FIMD"}, {"CONT", "FTYP"}, {"DOOR", "NTRM"},
    {"FLOR", "PRPS"}, {"FURN", "PRPS"}, {"IDLM", "IDLF"}, {"INGR", "MODL"}, {"KEYM", "DATA"}, {"LCTN", "PNAM"}, {"LIGH", "DEST"}, {"MGEF", "DATA"},
    {"MISC", "FIMD"}, {"MSTT", "PRPS"}, {"NPC_", "APPR"}, {"RACE", "PRPS"}, {"SCEN", "NNAM"}, {"SPEL", "ETYP"}, {"TACT", "PNAM"}, {"TERM", "PRPS"},
    {"WEAP", "DESC"}, };
  ASSERT_EQ(std::size(kCases), 25u);
  for (const auto& test_case : kCases) {
    SCOPED_TRACE(std::string(test_case.record));
    const auto descriptor = fo4::schema::formlink_list_descriptor_by_field( fo4::Signature::from_string(test_case.record), "Keywords");
    ASSERT_TRUE(descriptor.has_value());
    auto plugin = fo4::read_plugin( plugin_with_bare_record(test_case.record, {test_case.successor}), "Kw.esp");
    const auto key = fo4::FormKey::parse("000100:Kw.esp");
    const auto target = fo4::FormKey::parse("000001:Kw.esp");
    ASSERT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, key, *descriptor, 0, target), fo4::schema::FormLinkListMutationStatus::updated);
    const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Kw.esp");
    const auto* record = fo4::find_record(reread, key);
    ASSERT_NE(record, nullptr);
    const auto ksiz = index_of(*record, "KSIZ");
    const auto kwda = index_of(*record, "KWDA");
    const auto succ = index_of(*record, test_case.successor);
    EXPECT_EQ(kwda, ksiz + 1);
    EXPECT_LT(kwda, succ);
  }
}
TEST(KwdaFormLinkList, AnchorsAfterEditorIdWhenItIsTheOnlyField) {
  auto plugin = fo4::read_plugin( plugin_with_bare_record("WEAP", {"EDID"}), "Kw.esp");
  const auto key = fo4::FormKey::parse("000100:Kw.esp");
  const auto target = fo4::FormKey::parse("000001:Kw.esp");
  const auto descriptor = keywords_descriptor();
  ASSERT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, key, descriptor, 0, target), fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Kw.esp");
  const auto* weap = fo4::find_record(reread, key);
  ASSERT_NE(weap, nullptr);
  const auto edid = index_of(*weap, "EDID");
  const auto ksiz = index_of(*weap, "KSIZ");
  const auto kwda = index_of(*weap, "KWDA");
  EXPECT_EQ(ksiz, edid + 1);
  EXPECT_EQ(kwda, ksiz + 1);
}
TEST(KwdaFormLinkList, InnrIsNotAFlatKeywordRecord) {
  EXPECT_FALSE(fo4::schema::formlink_list_descriptor_by_field( fo4::Signature::from_string("INNR"), "Keywords").has_value());
  EXPECT_FALSE(fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("INNR"), "INNR\\Keywords").has_value());
}
TEST(SigBaseObjects, MatchesXeditUnionAndRejectsNonBaseRecords) {
  EXPECT_TRUE(fo4::schema::is_sig_base_object(fo4::Signature::from_string("ACTI")));
  EXPECT_TRUE(fo4::schema::is_sig_base_object(fo4::Signature::from_string("NPC_")));
  EXPECT_TRUE(fo4::schema::is_sig_base_object(fo4::Signature::from_string("STAT")));
  EXPECT_TRUE(fo4::schema::is_sig_base_object(fo4::Signature::from_string("FLST")));
  EXPECT_TRUE(fo4::schema::is_sig_base_object(fo4::Signature::from_string("LVSP")));
  EXPECT_FALSE(fo4::schema::is_sig_base_object(fo4::Signature::from_string("QUST")));
  EXPECT_FALSE(fo4::schema::is_sig_base_object(fo4::Signature::from_string("KYWD")));
  EXPECT_FALSE(fo4::schema::is_sig_base_object(fo4::Signature::from_string("FACT")));
  EXPECT_TRUE(fo4::schema::is_sig_base_object(fo4::Signature::from_string("ENCH")));
}
TEST(KwdaFormLinkList, ReadsPackedValuesAndDistinguishesEmptyFromMissingRecord) {
  auto plugin = fo4::read_plugin(plugin_with_keywords(), "Guns.esp");
  const auto descriptor = keywords_descriptor();
  const auto values = fo4::schema::record_formlink_list_values( plugin, fo4::FormKey::parse("000900:Guns.esp"), descriptor);
  ASSERT_TRUE(values.has_value());
  ASSERT_EQ(values->size(), 2u);
  EXPECT_EQ((*values)[0], fo4::FormKey::parse("000801:Guns.esp"));
  EXPECT_EQ((*values)[1], fo4::FormKey::parse("000802:Guns.esp"));
  const auto empty = fo4::schema::record_formlink_list_values( plugin, fo4::FormKey::parse("000901:Guns.esp"), descriptor);
  ASSERT_TRUE(empty.has_value());
  EXPECT_TRUE(empty->empty());
  EXPECT_FALSE(fo4::schema::record_formlink_list_values( plugin, fo4::FormKey::parse("000999:Guns.esp"), descriptor));
}
}  // namespace sec_test_kwda_formlink_lists

namespace sec_test_ipds_movt_rows {
using fo4::test::esm::floats; using fo4::test::esm::ByteWriter; using fo4::test::esm::zstr;
namespace {
using Bytes = std::vector<std::byte>;
struct ScalarRow {
  std::string_view path;
  std::size_t offset;
};
struct PnamRow {
  std::string_view path;
  std::size_t offset;
  std::string_view target;
};
constexpr auto f32 = fo4::schema::ScalarStorage::f32;
constexpr std::size_t k_sped_floor = 112;
constexpr ScalarRow k_sped_rows[] = {
    {"MOVT\\LeftStanding", 0},    {"MOVT\\LeftWalk", 4},     {"MOVT\\LeftRun", 8},
    {"MOVT\\LeftSprint", 12},     {"MOVT\\RightStanding", 16}, {"MOVT\\RightWalk", 20},
    {"MOVT\\RightRun", 24},       {"MOVT\\RightSprint", 28}, {"MOVT\\ForwardStanding", 32},
    {"MOVT\\ForwardWalk", 36},    {"MOVT\\ForwardRun", 40},  {"MOVT\\ForwardSprint", 44},
    {"MOVT\\BackStanding", 48},   {"MOVT\\BackWalk", 52},    {"MOVT\\BackRun", 56},
    {"MOVT\\BackSprint", 60},     {"MOVT\\PitchStanding", 64}, {"MOVT\\PitchWalk", 68},
    {"MOVT\\PitchRun", 72},       {"MOVT\\PitchSprint", 76}, {"MOVT\\RollStanding", 80},
    {"MOVT\\RollWalk", 84},       {"MOVT\\RollRun", 88},     {"MOVT\\RollSprint", 92},
    {"MOVT\\YawStanding", 96},    {"MOVT\\YawWalk", 100},    {"MOVT\\YawRun", 104}, {"MOVT\\YawSprint", 108}, };
constexpr std::uint32_t raw_id(std::uint32_t local_id) { return 0x02000000u | local_id; }
Bytes link_pair(std::uint32_t material, std::uint32_t impact) {
  ByteWriter out;
  out.u32(material);
  out.u32(impact);
  return out.bytes;
}
Bytes ramp(std::size_t count) {
  ByteWriter out;
  for (std::size_t i = 0; i < count; ++i) out.f32(static_cast<float>(i + 1));
  return out.bytes;
}
void write_header(ByteWriter& out) {
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 2, 0x900, 1.0f, 0);
}
std::vector<std::byte> make_impact_plugin() {
  ByteWriter out;
  write_header(out);
  const auto group = fo4::test::begin_group(out, "IPDS", 0);
  const auto record = fo4::test::begin_record(out, "IPDS", 0, raw_id(0x0C01));
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleImpact"));
  fo4::test::write_subrecord(out, "PNAM", link_pair(0x00000A10, 0x00000A11));
  fo4::test::write_subrecord(out, "PNAM", link_pair(0x01000A20, 0x01000A21));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::vector<std::byte> make_movt_plugin(const Bytes& sped, std::uint16_t form_version = 131) {
  ByteWriter out;
  write_header(out);
  const auto group = fo4::test::begin_group(out, "MOVT", 0);
  const auto record = fo4::test::begin_record(out, "MOVT", 0, raw_id(0x0C02), form_version);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleMovement"));
  fo4::test::write_subrecord(out, "SPED", sped);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
Bytes subrecord_at(const fo4::Plugin& plugin, std::string_view key, std::string_view subrecord, std::size_t ordinal) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return {};
  }
  std::size_t seen = 0;
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() != subrecord) continue;
    if (seen++ == ordinal) return sub.data;
  }
  ADD_FAILURE() << subrecord << ' ' << ordinal;
  return {};
}
Bytes scalar_bytes(const fo4::Plugin& plugin, std::string_view key, std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("MOVT"), path);
  if (!field.has_value()) {
    ADD_FAILURE() << path;
    return {};
  }
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return {};
  }
  const auto resolved = fo4::schema::resolve_field_slots( *record, fo4::schema::scalar_field_shape(field->scalar), field->scalar.address);
  if (resolved.slots.empty() || !resolved.slots[0].valid) return {};
  const auto slot = resolved.slots[0];
  const auto bytes = fo4::schema::scalar_slot_bytes(record->subrecords[slot.subrecord].data, slot, field->scalar);
  return Bytes(bytes.begin(), bytes.end());
}
std::uint32_t pnam_link_raw(const fo4::Plugin& plugin, std::string_view key, std::size_t offset, std::size_t ordinal) {
  const auto record = fo4::FormKey::parse(key);
  for (const auto& hit : fo4::collect_form_links(plugin)) {
    if (hit.record == record && hit.subrecord.to_string() == "PNAM" && hit.offset == offset && hit.subrecord_ordinal == ordinal) { return hit.raw.value(); }
  }
  ADD_FAILURE() << key << ' ' << offset << ' ' << ordinal;
  return 0;
}
fo4::schema::SubrecordGroupDescriptor pnam_group() {
  const auto group = fo4::schema::subrecord_group_descriptor( fo4::Signature::from_string("IPDS"), "IPDS\\Data");
  EXPECT_TRUE(group.has_value());
  return group.value_or(fo4::schema::SubrecordGroupDescriptor{});
}
}  // namespace
TEST(IPDSRows, FormLinkRowsNameTheirPnamOffsetsAndTargets) {
  constexpr PnamRow rows[] = {{"IPDS\\Material", 0, "MATT"}, {"IPDS\\Impact", 4, "IPCT"}};
  for (const auto& row : rows) {
    SCOPED_TRACE(row.path);
    const auto field = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("IPDS"), row.path);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->subrecord, fo4::Signature::from_string("PNAM"));
    EXPECT_EQ(field->offset, row.offset);
    EXPECT_TRUE(field->address.repeated);
    EXPECT_FALSE(field->nullable);
    EXPECT_EQ(field->payload_sizes[0], 8u);
    const auto targets = fo4::schema::formlink_field_targets(*field);
    ASSERT_EQ(targets.size(), 1u);
    EXPECT_EQ(targets[0], fo4::Signature::from_string(row.target));
  }
}
TEST(IPDSRows, ReadsAndSetsPairsByOccurrenceThenRereads) {
  constexpr std::string_view key = "000C01:Patch.esp";
  auto plugin = fo4::read_plugin(make_impact_plugin(), "Patch.esp");
  EXPECT_EQ(pnam_link_raw(plugin, key, 0, 0), 0x00000A10u);
  EXPECT_EQ(pnam_link_raw(plugin, key, 4, 0), 0x00000A11u);
  EXPECT_EQ(pnam_link_raw(plugin, key, 0, 1), 0x01000A20u);
  EXPECT_EQ(pnam_link_raw(plugin, key, 4, 1), 0x01000A21u);
  const auto material = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("IPDS"), "IPDS\\Material");
  const auto impact = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("IPDS"), "IPDS\\Impact");
  ASSERT_TRUE(material.has_value());
  ASSERT_TRUE(impact.has_value());
  const auto record = fo4::FormKey::parse(key);
  EXPECT_EQ(fo4::record_field_count(plugin, record, *material), std::optional<std::size_t>{2});
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, record, *material, 1, fo4::FormKey::parse("000A30:Objects.esp")), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, record, *impact, 0, fo4::FormKey::parse("000A40:Objects.esp")), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, record, *material, 2, fo4::FormKey::parse("000A30:Objects.esp")),
            fo4::FormLinkFieldMutationStatus::subrecord_missing);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_at(reread, key, "PNAM", 0), link_pair(0x00000A10, 0x01000A40));
  EXPECT_EQ(subrecord_at(reread, key, "PNAM", 1), link_pair(0x01000A30, 0x01000A21));
  EXPECT_EQ(pnam_link_raw(reread, key, 4, 0), 0x01000A40u);
  EXPECT_EQ(pnam_link_raw(reread, key, 0, 1), 0x01000A30u);
}
TEST(IPDSRows, DataGroupHoldsOneEightBytePnamPerSpan) {
  const auto group = pnam_group();
  EXPECT_EQ(group.record, fo4::Signature::from_string("IPDS"));
  EXPECT_EQ(group.path, "IPDS\\Data");
  EXPECT_EQ(group.count_subrecord, fo4::Signature{});
  ASSERT_EQ(group.members.size(), 1u);
  EXPECT_EQ(group.members[0].subrecord, fo4::Signature::from_string("PNAM"));
  EXPECT_TRUE(group.members[0].required);
  EXPECT_FALSE(group.members[0].repeatable);
  EXPECT_EQ(group.members[0].payload_size, 8u);
  EXPECT_TRUE(group.members[0].default_payload.empty());
  constexpr std::string_view key = "000C01:Patch.esp";
  auto plugin = fo4::read_plugin(make_impact_plugin(), "Patch.esp");
  const auto spans = fo4::subrecord_group_spans(plugin, fo4::FormKey::parse(key), group);
  ASSERT_TRUE(spans.has_value());
  ASSERT_EQ(spans->size(), 2u);
  EXPECT_EQ((*spans)[0].first, 1u);
  EXPECT_EQ((*spans)[0].end, 2u);
  EXPECT_EQ((*spans)[1].first, 2u);
  EXPECT_EQ((*spans)[1].end, 3u);
}
TEST(IPDSRows, InsertsAPairFillsItThroughTheRowsAndRemovesIt) {
  constexpr std::string_view key = "000C01:Patch.esp";
  const auto record = fo4::FormKey::parse(key);
  const auto material = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("IPDS"), "IPDS\\Material");
  const auto impact = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("IPDS"), "IPDS\\Impact");
  ASSERT_TRUE(material.has_value());
  ASSERT_TRUE(impact.has_value());
  auto plugin = fo4::read_plugin(make_impact_plugin(), "Patch.esp");
  EXPECT_EQ(fo4::insert_record_subrecord_group(plugin, record, pnam_group(), 1), fo4::SubrecordGroupMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, record, *material, 1, fo4::FormKey::parse("000A50:Objects.esp")), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, record, *impact, 1, fo4::FormKey::parse("000A51:Objects.esp")), fo4::FormLinkFieldMutationStatus::updated);
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(fo4::record_field_count(reread, record, *material), std::optional<std::size_t>{3});
  EXPECT_EQ(subrecord_at(reread, key, "PNAM", 0), link_pair(0x00000A10, 0x00000A11));
  EXPECT_EQ(subrecord_at(reread, key, "PNAM", 1), link_pair(0x01000A50, 0x01000A51));
  EXPECT_EQ(subrecord_at(reread, key, "PNAM", 2), link_pair(0x01000A20, 0x01000A21));
  EXPECT_EQ(pnam_link_raw(reread, key, 0, 1), 0x01000A50u);
  auto trimmed = fo4::read_plugin(fo4::write_plugin(reread), "Patch.esp");
  EXPECT_EQ(fo4::remove_record_subrecord_group(trimmed, record, pnam_group(), 1), fo4::SubrecordGroupMutationStatus::updated);
  EXPECT_EQ(fo4::remove_record_subrecord_group(trimmed, record, pnam_group(), 2), fo4::SubrecordGroupMutationStatus::index_out_of_range);
  auto after = fo4::read_plugin(fo4::write_plugin(trimmed), "Patch.esp");
  EXPECT_EQ(fo4::record_field_count(after, record, *material), std::optional<std::size_t>{2});
  EXPECT_EQ(subrecord_at(after, key, "PNAM", 0), link_pair(0x00000A10, 0x00000A11));
  EXPECT_EQ(subrecord_at(after, key, "PNAM", 1), link_pair(0x01000A20, 0x01000A21));
}
TEST(IPDSRows, ShortPnamFailsThePairRowsAndTheGroupClosed) {
  ByteWriter out;
  write_header(out);
  const auto group = fo4::test::begin_group(out, "IPDS", 0);
  const auto record = fo4::test::begin_record(out, "IPDS", 0, raw_id(0x0C01));
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleShortPnam"));
  fo4::test::write_subrecord(out, "PNAM", Bytes(4));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000C01:Patch.esp");
  const auto material = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("IPDS"), "IPDS\\Material");
  ASSERT_TRUE(material.has_value());
  EXPECT_THROW(static_cast<void>(fo4::record_field_count(plugin, key, *material)), fo4::schema::FormLinkFieldError);
  EXPECT_THROW(static_cast<void>(fo4::subrecord_group_spans(plugin, key, pnam_group())), fo4::schema::SubrecordGroupError);
  EXPECT_THROW(static_cast<void>(fo4::insert_record_subrecord_group(plugin, key, pnam_group(), 0)), fo4::schema::SubrecordGroupError);
}
TEST(MOVTRows, ScalarRowsHaveXEditOffsetsStorageAndTheSpedFloor) {
  for (const auto& row : k_sped_rows) {
    SCOPED_TRACE(row.path);
    const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("MOVT"), row.path);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->scalar.subrecord, fo4::Signature::from_string("SPED"));
    EXPECT_EQ(field->scalar.offset, row.offset);
    EXPECT_EQ(field->scalar.storage, f32);
    EXPECT_EQ(field->scalar.minimum_payload_size, k_sped_floor);
    EXPECT_TRUE(field->scalar.embedded);
  }
}
TEST(MOVTRows, ReadsStandingWalkRunAndSprintFromA112ByteSped) {
  auto plugin = fo4::read_plugin(make_movt_plugin(ramp(28)), "Patch.esp");
  const std::string_view key = "000C02:Patch.esp";
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\LeftStanding"), floats({1.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\LeftSprint"), floats({4.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\RightWalk"), floats({6.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\BackRun"), floats({15.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\YawSprint"), floats({28.0f}));
}
TEST(MOVTRows, ShorterSpedPayloadsHideTheSpeedRows) {
  constexpr std::size_t sizes[] = {40, 44, 68};
  constexpr std::string_view key = "000C02:Patch.esp";
  for (const auto size : sizes) {
    SCOPED_TRACE(size);
    auto plugin = fo4::read_plugin(make_movt_plugin(ramp(size / 4)), "Patch.esp");
    for (const auto& row : k_sped_rows) {
      SCOPED_TRACE(row.path);
      EXPECT_TRUE(scalar_bytes(plugin, key, row.path).empty());
    }
  }
}
TEST(MOVTRows, SpedBelowFormVersion104StaysHidden) {
  auto plugin = fo4::read_plugin(make_movt_plugin(ramp(28), 100), "Patch.esp");
  const auto left = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("MOVT"), "MOVT\\LeftStanding");
  ASSERT_TRUE(left.has_value());
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse("000C02:Patch.esp"), *left, "9"), fo4::ScalarMutationStatus::subrecord_missing);
}
TEST(MOVTRows, WritesSpeedRowAndRereads) {
  auto plugin = fo4::read_plugin(make_movt_plugin(ramp(28)), "Patch.esp");
  const auto run = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("MOVT"), "MOVT\\RightRun");
  ASSERT_TRUE(run.has_value());
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse("000C02:Patch.esp"), *run, "7.25"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const std::string_view key = "000C02:Patch.esp";
  EXPECT_EQ(scalar_bytes(reread, key, "MOVT\\RightRun"), floats({7.25f}));
  EXPECT_EQ(scalar_bytes(reread, key, "MOVT\\RightWalk"), floats({6.0f}));
  EXPECT_EQ(scalar_bytes(reread, key, "MOVT\\RightSprint"), floats({8.0f}));
  EXPECT_EQ(subrecord_at(reread, key, "SPED", 0).size(), k_sped_floor);
}
TEST(MOVTRows, LegacySpeedRowsCoverThe40And44ByteLayouts) {
  constexpr std::string_view key = "000C02:Patch.esp";
  const auto forty = fo4::read_plugin(make_movt_plugin(ramp(10), 24), "Patch.esp");
  EXPECT_EQ(scalar_bytes(forty, key, "MOVT\\LeftWalkBelow60"), floats({1.0f}));
  EXPECT_EQ(scalar_bytes(forty, key, "MOVT\\LeftRunBelow60"), floats({2.0f}));
  EXPECT_EQ(scalar_bytes(forty, key, "MOVT\\RightWalkBelow60"), floats({3.0f}));
  EXPECT_EQ(scalar_bytes(forty, key, "MOVT\\RightRunBelow60"), floats({4.0f}));
  EXPECT_EQ(scalar_bytes(forty, key, "MOVT\\ForwardWalkBelow60"), floats({5.0f}));
  EXPECT_EQ(scalar_bytes(forty, key, "MOVT\\ForwardRunBelow60"), floats({6.0f}));
  EXPECT_EQ(scalar_bytes(forty, key, "MOVT\\BackWalkBelow60"), floats({7.0f}));
  EXPECT_EQ(scalar_bytes(forty, key, "MOVT\\BackRunBelow60"), floats({8.0f}));
  EXPECT_EQ(scalar_bytes(forty, key, "MOVT\\PitchRollYawWalkBelow60"), floats({9.0f}));
  EXPECT_EQ(scalar_bytes(forty, key, "MOVT\\PitchRollYawRunBelow60"), floats({10.0f}));
  EXPECT_TRUE(scalar_bytes(forty, key, "MOVT\\Unknown40Below60").empty());
  EXPECT_TRUE(scalar_bytes(forty, key, "MOVT\\LeftStanding").empty());
  const auto forty_four = fo4::read_plugin(make_movt_plugin(ramp(11), 31), "Patch.esp");
  EXPECT_EQ(scalar_bytes(forty_four, key, "MOVT\\PitchRollYawRunBelow60"), floats({10.0f}));
  EXPECT_EQ(scalar_bytes(forty_four, key, "MOVT\\Unknown40Below60"), floats({11.0f}));
}
TEST(MOVTRows, MiddleSpeedRowsCoverThe68ByteLayout) {
  constexpr std::string_view key = "000C02:Patch.esp";
  auto plugin = fo4::read_plugin(make_movt_plugin(ramp(17), 90), "Patch.esp");
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\LeftWalkFrom60"), floats({1.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\LeftRunFrom60"), floats({2.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\RightWalkFrom60"), floats({3.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\RightRunFrom60"), floats({4.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\ForwardWalkFrom60"), floats({5.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\ForwardRunFrom60"), floats({6.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\BackWalkFrom60"), floats({7.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\BackRunFrom60"), floats({8.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\PitchWalkFrom60"), floats({9.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\PitchRunFrom60"), floats({10.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\RollWalkFrom60"), floats({11.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\RollRunFrom60"), floats({12.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\YawWalkFrom60"), floats({13.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\YawRunFrom60"), floats({14.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\Unknown56From60"), floats({15.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\Unknown60From60"), floats({16.0f}));
  EXPECT_EQ(scalar_bytes(plugin, key, "MOVT\\Unknown64From60"), floats({17.0f}));
  EXPECT_TRUE(scalar_bytes(plugin, key, "MOVT\\LeftWalkBelow60").empty());
  EXPECT_TRUE(scalar_bytes(plugin, key, "MOVT\\LeftStanding").empty());
}
TEST(MOVTRows, EachSpeedLayoutHidesOutsideItsFormVersionWindow) {
  constexpr std::string_view key = "000C02:Patch.esp";
  const auto late = fo4::read_plugin(make_movt_plugin(ramp(28), 131), "Patch.esp");
  EXPECT_EQ(scalar_bytes(late, key, "MOVT\\LeftStanding"), floats({1.0f}));
  EXPECT_TRUE(scalar_bytes(late, key, "MOVT\\LeftWalkBelow60").empty());
  EXPECT_TRUE(scalar_bytes(late, key, "MOVT\\LeftWalkFrom60").empty());
  const auto at104 = fo4::read_plugin(make_movt_plugin(ramp(28), 104), "Patch.esp");
  EXPECT_EQ(scalar_bytes(at104, key, "MOVT\\LeftStanding"), floats({1.0f}));
  EXPECT_TRUE(scalar_bytes(at104, key, "MOVT\\LeftWalkFrom60").empty());
  const auto at60 = fo4::read_plugin(make_movt_plugin(ramp(17), 60), "Patch.esp");
  EXPECT_EQ(scalar_bytes(at60, key, "MOVT\\LeftWalkFrom60"), floats({1.0f}));
  EXPECT_TRUE(scalar_bytes(at60, key, "MOVT\\LeftWalkBelow60").empty());
  const auto at59 = fo4::read_plugin(make_movt_plugin(ramp(11), 59), "Patch.esp");
  EXPECT_EQ(scalar_bytes(at59, key, "MOVT\\LeftWalkBelow60"), floats({1.0f}));
  EXPECT_TRUE(scalar_bytes(at59, key, "MOVT\\LeftWalkFrom60").empty());
  const auto oversized = fo4::read_plugin(make_movt_plugin(ramp(17), 24), "Patch.esp");
  EXPECT_EQ(scalar_bytes(oversized, key, "MOVT\\LeftWalkBelow60"), floats({1.0f}));
  EXPECT_TRUE(scalar_bytes(oversized, key, "MOVT\\LeftWalkFrom60").empty());
}
TEST(MOVTRows, WritesALegacySpeedRowAndRefusesTheOtherLayouts) {
  auto plugin = fo4::read_plugin(make_movt_plugin(ramp(10), 27), "Patch.esp");
  const auto key = fo4::FormKey::parse("000C02:Patch.esp");
  const auto from60 = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("MOVT"), "MOVT\\LeftWalkFrom60");
  const auto below60 = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("MOVT"), "MOVT\\LeftWalkBelow60");
  ASSERT_TRUE(from60.has_value());
  ASSERT_TRUE(below60.has_value());
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *from60, "3"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *below60, "3"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(scalar_bytes(reread, "000C02:Patch.esp", "MOVT\\LeftWalkBelow60"), floats({3.0f}));
  EXPECT_EQ(scalar_bytes(reread, "000C02:Patch.esp", "MOVT\\LeftRunBelow60"), floats({2.0f}));
  EXPECT_EQ(subrecord_at(reread, "000C02:Patch.esp", "SPED", 0).size(), std::size_t{40});
}
}  // namespace sec_test_ipds_movt_rows

namespace sec_test_manager_rows {
using fo4::test::esm::words;
using namespace object_base_fixture;
namespace {
const fo4::FormKey k_record = fo4::FormKey::parse("000840:Patch.esp");
Bytes sound_tag(std::uint32_t sound, std::string_view action) {
  auto out = words({sound});
  const auto text = zstr(action);
  out.insert(out.end(), text.begin(), text.end());
  return out;
}
Bytes bounds(std::initializer_list<float> values) {
  ByteWriter out;
  for (const auto value : values) out.f32(value);
  return out.bytes;
}
fo4::Plugin plugin_of(std::string_view signature, const std::vector<Sub>& subs, std::uint16_t form_version = 131) {
  return template_record_plugin(signature, 0x840, subs, form_version);
}
std::string field(const fo4::Plugin& plugin, std::string_view path, std::size_t index = 0) {
  const auto* record = fo4::find_record(plugin, k_record);
  if (record == nullptr) return "<no record>";
  std::string text;
  if (fo4::read_record_field(plugin, *record, path, index, text) != fo4::FieldStatus::ok) return "<none>";
  return text;
}
}  // namespace
TEST(ManagerRecordRows, DamageTypeReadsLinksFromFormVersion78) {
  const auto plugin = plugin_of("DMGT", {{"DNAM", words({0xA01u, 0xA02u})}}, 129);
  EXPECT_EQ(field(plugin, "DMGT\\ActorValue"), "000A01:Patch.esp");
  EXPECT_EQ(field(plugin, "DMGT\\Spell"), "000A02:Patch.esp");
  EXPECT_EQ(field(plugin, "DMGT\\ActorValueIndex"), "<none>");
}
TEST(ManagerRecordRows, OldDamageTypeReadsActorValueIndexes) {
  const auto plugin = plugin_of("DMGT", {{"DNAM", words({39u, 41u})}}, 71);
  EXPECT_EQ(field(plugin, "DMGT\\ActorValueIndex", 0), "39");
  EXPECT_EQ(field(plugin, "DMGT\\ActorValueIndex", 1), "41");
  EXPECT_EQ(field(plugin, "DMGT\\ActorValue"), "<none>");
}
TEST(ManagerRecordRows, BatchCellsOfferNoLinkBeforeItsFormVersion) {
  const auto available_links = [](std::uint16_t form_version) -> long {
    const auto plugin = plugin_of("DMGT", {{"DNAM", words({0xA01u, 0xA02u})}}, form_version);
    const auto* record = fo4::find_record(plugin, k_record);
    if (record == nullptr) return -1;
    const auto cells = fo4::semantic_field_cells(plugin, *record);
    if (!cells) return -1;
    return static_cast<long>(std::count_if(cells->begin(), cells->end(), [](const auto& cell) {
      return cell.reference && cell.available;
    }));
  };
  EXPECT_EQ(available_links(71), 0);
  EXPECT_EQ(available_links(129), 2);
}
TEST(ManagerRecordRows, DefaultObjectsReadEveryPair) {
  const auto plugin = plugin_of("DOBJ", {{"DNAM", words({four_cc("GOLD"), 0xA01u, four_cc("LKPK"), 0u})}});
  EXPECT_EQ(field(plugin, "DOBJ\\Use", 0), std::to_string(four_cc("GOLD")));
  EXPECT_EQ(field(plugin, "DOBJ\\Object", 0), "000A01:Patch.esp");
  EXPECT_EQ(field(plugin, "DOBJ\\Use", 1), std::to_string(four_cc("LKPK")));
  EXPECT_EQ(field(plugin, "DOBJ\\Object", 1), "");
  const auto object = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("DOBJ"), "DOBJ\\Object");
  ASSERT_TRUE(object.has_value());
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(*object, fo4::Signature::from_string("WEAP")));
}
TEST(ManagerRecordRows, SoundTagSetReadsSoundAndActionPerEntry) {
  const auto plugin = plugin_of("STAG", {{"TNAM", sound_tag(0xA01u, "WarningBark")}, {"TNAM", sound_tag(0u, "Bark")}});
  EXPECT_EQ(field(plugin, "STAG\\Sound", 0), "000A01:Patch.esp");
  EXPECT_EQ(field(plugin, "STAG\\Action", 0), "WarningBark");
  EXPECT_EQ(field(plugin, "STAG\\Action", 1), "Bark");
}
TEST(ManagerRecordRows, ObjectVisibilityReadsObjectAndBounds) {
  const auto plugin = plugin_of("OVIS", {{"INDX", words({0xA01u})}, {"DATA", bounds({1.5f, 2.5f, 3.5f, 4.5f, 5.5f, 6.5f})}, {"INDX", words({0xA02u})},
                                         {"DATA", bounds({7.5f, 0.0f, 0.0f, 0.0f, 0.0f, 8.5f})}});
  EXPECT_EQ(field(plugin, "OVIS\\Object", 1), "000A02:Patch.esp");
  EXPECT_EQ(field(plugin, "OVIS\\BoundsX1", 0), "1.5");
  EXPECT_EQ(field(plugin, "OVIS\\BoundsZ2", 0), "6.5");
  EXPECT_EQ(field(plugin, "OVIS\\BoundsX1", 1), "7.5");
}
TEST(ManagerRecordRows, PlayerReferenceAndDialogViewRead) {
  EXPECT_EQ(field(plugin_of("PLYR", {{"PLYR", words({0xA01u})}}), "PLYR\\Player"), "000A01:Patch.esp");
  const auto view = plugin_of("DLVW", {{"ENAM", words({3u})}, {"DNAM", u8_bytes(1)}});
  EXPECT_EQ(field(view, "DLVW\\UnusedEnam"), "3");
  EXPECT_EQ(field(view, "DLVW\\UnusedDnam"), "1");
}
}  // namespace sec_test_manager_rows
