#include "core_test_common.hpp"
#include "fo4/checks/plugin_validation.hpp"
#include "fo4/plugin/plugin_delta.hpp"
#include <nlohmann/json.hpp>
namespace sec_test_check_errors_record_lists {
namespace {
void write_header(fo4::test::ByteWriter& out, std::string_view master) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (!master.empty()) {
    std::vector<std::byte> name;
    for (const char ch : master) name.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    name.push_back(std::byte{0});
    fo4::test::write_subrecord(out, "MAST", name);
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
}
void write_empty_record(fo4::test::ByteWriter& out, std::string_view signature,
                        std::uint32_t form_id) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, form_id);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
void write_lvlo(fo4::test::ByteWriter& out, std::uint32_t target) {
  fo4::test::ByteWriter lvlo;
  lvlo.u16(1);
  lvlo.u16(0);
  lvlo.u32(target);
  lvlo.u16(1);
  lvlo.u8(0);
  lvlo.u8(0);
  fo4::test::write_subrecord(out, "LVLO", lvlo.bytes);
}
void write_llct(fo4::test::ByteWriter& out, std::uint8_t count) {
  fo4::test::ByteWriter llct;
  llct.u8(count);
  fo4::test::write_subrecord(out, "LLCT", llct.bytes);
}
fo4::Plugin leveled_list_plugin(const char* name, std::uint32_t form_id, bool with_count,
                                std::uint8_t declared,
                                std::initializer_list<std::uint32_t> entries) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  write_empty_record(out, "KYWD", 0x000800);
  const auto group = fo4::test::begin_group(out, "LVLI", 0);
  const auto record = fo4::test::begin_record(out, "LVLI", 0, form_id);
  if (with_count) write_llct(out, declared);
  for (const auto entry : entries) write_lvlo(out, entry);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, name);
}
fo4::Plugin form_list_plugin(const char* name, std::initializer_list<std::uint32_t> members) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  write_empty_record(out, "KYWD", 0x000800);
  const auto group = fo4::test::begin_group(out, "FLST", 0);
  const auto record = fo4::test::begin_record(out, "FLST", 0, 0x000801);
  fo4::test::write_subrecord(out, "EDID", std::string_view("DupList\0", 8));
  for (const auto member : members) {
    fo4::test::ByteWriter lnam;
    lnam.u32(member);
    fo4::test::write_subrecord(out, "LNAM", lnam.bytes);
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, name);
}
fo4::Plugin outfit_plugin(const char* name, std::uint32_t entry) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  write_empty_record(out, "WEAP", 0x000800);
  const auto group = fo4::test::begin_group(out, "OTFT", 0);
  const auto record = fo4::test::begin_record(out, "OTFT", 0, 0x000801);
  fo4::test::write_subrecord(out, "EDID", std::string_view("Outfit\0", 7));
  fo4::test::ByteWriter inam;
  inam.u32(entry);
  fo4::test::write_subrecord(out, "INAM", inam.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, name);
}
std::vector<fo4::CheckFinding> of_code(const std::vector<fo4::CheckFinding>& findings,
                                       fo4::CheckCode code) {
  std::vector<fo4::CheckFinding> out;
  std::copy_if(findings.begin(), findings.end(), std::back_inserter(out),
               [&](const fo4::CheckFinding& finding) { return finding.code == code; });
  return out;
}
fo4::Plugin misc_with_keyword_count(const char* name, bool with_count, std::uint32_t declared,
                                     std::initializer_list<std::uint32_t> keywords) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  write_empty_record(out, "KYWD", 0x000800);
  write_empty_record(out, "KYWD", 0x000801);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  const auto record = fo4::test::begin_record(out, "MISC", 0, 0x000802);
  if (with_count) {
    fo4::test::ByteWriter ksiz;
    ksiz.u32(declared);
    fo4::test::write_subrecord(out, "KSIZ", ksiz.bytes);
  }
  fo4::test::ByteWriter kwda;
  for (const auto keyword : keywords) kwda.u32(keyword);
  fo4::test::write_subrecord(out, "KWDA", kwda.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, name);
}
fo4::Plugin leveled_list_with_duplicate_count(const char* name) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  write_empty_record(out, "KYWD", 0x000800);
  const auto group = fo4::test::begin_group(out, "LVLI", 0);
  const auto record = fo4::test::begin_record(out, "LVLI", 0, 0x000801);
  write_llct(out, 1);
  write_llct(out, 1);
  write_lvlo(out, 0x000800);
  write_lvlo(out, 0x000800);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, name);
}
fo4::Plugin leveled_list_with_raw_llct(const char* name, std::vector<std::byte> payload) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  write_empty_record(out, "KYWD", 0x000800);
  const auto group = fo4::test::begin_group(out, "LVLI", 0);
  const auto record = fo4::test::begin_record(out, "LVLI", 0, 0x000801);
  fo4::test::write_subrecord(out, "LLCT", payload);
  write_lvlo(out, 0x000800);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, name);
}
fo4::Plugin misc_with_duplicate_counts(const char* name) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  write_empty_record(out, "KYWD", 0x000800);
  write_empty_record(out, "KYWD", 0x000801);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  const auto record = fo4::test::begin_record(out, "MISC", 0, 0x000802);
  fo4::test::ByteWriter first;
  first.u32(1);
  fo4::test::write_subrecord(out, "KSIZ", first.bytes);
  fo4::test::ByteWriter second;
  second.u32(1);
  fo4::test::write_subrecord(out, "KSIZ", second.bytes);
  fo4::test::ByteWriter kwda;
  kwda.u32(0x000800);
  kwda.u32(0x000801);
  fo4::test::write_subrecord(out, "KWDA", kwda.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, name);
}
fo4::Plugin leveled_list_with_global(const char* name, std::uint32_t form_id, std::uint32_t global) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  write_empty_record(out, "KYWD", 0x000800);
  const auto group = fo4::test::begin_group(out, "LVLI", 0);
  const auto record = fo4::test::begin_record(out, "LVLI", 0, form_id);
  fo4::test::ByteWriter lvlg;
  lvlg.u32(global);
  fo4::test::write_subrecord(out, "LVLG", lvlg.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, name);
}
fo4::Plugin cell_with_region(const char* name, std::uint32_t region) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  write_empty_record(out, "KYWD", 0x000800);
  const auto group = fo4::test::begin_group(out, "CELL", 0);
  const auto record = fo4::test::begin_record(out, "CELL", 0, 0x000801);
  fo4::test::ByteWriter xclr;
  xclr.u32(region);
  fo4::test::write_subrecord(out, "XCLR", xclr.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, name);
}
std::vector<fo4::CheckFinding> of_detail(const std::vector<fo4::CheckFinding>& findings,
                                         fo4::CheckCode code, std::string_view detail) {
  std::vector<fo4::CheckFinding> out;
  std::copy_if(findings.begin(), findings.end(), std::back_inserter(out),
               [&](const fo4::CheckFinding& finding) {
                 return finding.code == code && finding.detail == detail;
               });
  return out;
}
}  // namespace
TEST(CheckErrorsRecordLists, StaleLeveledListCountIsAnError) {
  const auto plugin = leveled_list_plugin("Stale.esp", 0x000801, true, 2, {0x000800});
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = of_detail(fo4::check_load_order(load_order),
                                  fo4::CheckCode::schema_preflight, "leveled_list_count_mismatch");
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000801:Stale.esp"));
  EXPECT_EQ(findings[0].message, "LVLI\\LLCT: LVLI LLCT declares 2 but holds 1 LVLO entries");
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
}
TEST(CheckErrorsRecordLists, MissingLeveledListCountIsAnError) {
  const auto plugin = leveled_list_plugin("NoCount.esp", 0x000801, false, 0, {0x000800});
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = of_detail(fo4::check_load_order(load_order),
                                  fo4::CheckCode::schema_preflight, "leveled_list_count_mismatch");
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000801:NoCount.esp"));
  EXPECT_EQ(findings[0].message, "LVLI\\LLCT: LVLI holds 1 LVLO entries but has no LLCT subrecord");
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
}
TEST(CheckErrorsRecordLists, MatchingLeveledListCountIsValid) {
  const auto plugin = leveled_list_plugin("Clean.esp", 0x000801, true, 1, {0x000800});
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  EXPECT_TRUE(of_detail(fo4::check_load_order(load_order), fo4::CheckCode::schema_preflight,
                        "leveled_list_count_mismatch")
                  .empty());
  EXPECT_TRUE(of_detail(fo4::check_load_order(load_order), fo4::CheckCode::schema_preflight,
                        "leveled_list_null_entry")
                  .empty());
}
TEST(CheckErrorsRecordLists, DuplicateLeveledListCountIsAnError) {
  const auto plugin = leveled_list_with_duplicate_count("DupCount.esp");
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = of_detail(fo4::check_load_order(load_order),
                                  fo4::CheckCode::schema_preflight, "leveled_list_count_mismatch");
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000801:DupCount.esp"));
  EXPECT_EQ(findings[0].message,
            "LVLI\\LLCT: LVLI holds 2 LLCT subrecords but the decoder requires exactly one");
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
}
TEST(CheckErrorsRecordLists, EmptyLeveledListCountIsAnError) {
  const auto plugin = leveled_list_with_raw_llct("EmptyCount.esp", {});
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = of_detail(fo4::check_load_order(load_order),
                                  fo4::CheckCode::schema_preflight, "leveled_list_count_mismatch");
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000801:EmptyCount.esp"));
  EXPECT_EQ(findings[0].message,
            "LVLI\\LLCT: LVLI LLCT holds 0 bytes but the decoder requires exactly one");
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
}
TEST(CheckErrorsRecordLists, OversizedLeveledListCountIsAnError) {
  const auto plugin = leveled_list_with_raw_llct(
      "WideCount.esp", {std::byte{1}, std::byte{0}});
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = of_detail(fo4::check_load_order(load_order),
                                  fo4::CheckCode::schema_preflight, "leveled_list_count_mismatch");
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000801:WideCount.esp"));
  EXPECT_EQ(findings[0].message,
            "LVLI\\LLCT: LVLI LLCT holds 2 bytes but the decoder requires exactly one");
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
}
TEST(CheckErrorsRecordLists, BareLeveledListWithMatchingCountIsValid) {
  const auto plugin = leveled_list_plugin("Bare.esp", 0x000801, true, 1, {0x000800});
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  EXPECT_TRUE(of_code(fo4::check_load_order(load_order), fo4::CheckCode::schema_preflight)
                  .empty());
}
fo4::Plugin misc_with_split_keywords(const char* name) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  write_empty_record(out, "KYWD", 0x000800);
  write_empty_record(out, "KYWD", 0x000801);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  const auto record = fo4::test::begin_record(out, "MISC", 0, 0x000802);
  fo4::test::ByteWriter ksiz;
  ksiz.u32(2);
  fo4::test::write_subrecord(out, "KSIZ", ksiz.bytes);
  fo4::test::ByteWriter first;
  first.u32(0x000800);
  fo4::test::write_subrecord(out, "KWDA", first.bytes);
  fo4::test::ByteWriter second;
  second.u32(0x000801);
  fo4::test::write_subrecord(out, "KWDA", second.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, name);
}
TEST(CheckErrorsRecordLists, MultiCounterKeywordListsAreAnError) {
  const auto plugin = misc_with_duplicate_counts("MultiCount.esp");
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = of_detail(fo4::check_load_order(load_order),
                                  fo4::CheckCode::schema_preflight, "keyword_count_mismatch");
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000802:MultiCount.esp"));
  EXPECT_EQ(findings[0].message,
            "MISC\\KSIZ: MISC holds 2 KSIZ subrecords but the schema allows a single counter");
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
}
TEST(CheckErrorsRecordLists, SplitKeywordArraysAreAnError) {
  const auto plugin = misc_with_split_keywords("Split.esp");
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = of_detail(fo4::check_load_order(load_order),
                                  fo4::CheckCode::schema_preflight, "keyword_count_mismatch");
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000802:Split.esp"));
  EXPECT_EQ(findings[0].message,
            "MISC\\KWDA: MISC holds 2 KWDA subrecords but the schema allows a single packed array");
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
}
TEST(CheckErrorsRecordLists, NullLeveledListEntryIsAnError) {
  const auto plugin = leveled_list_plugin("NullEntry.esp", 0x000801, true, 1, {0});
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = of_detail(fo4::check_load_order(load_order),
                                  fo4::CheckCode::schema_preflight, "leveled_list_null_entry");
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000801:NullEntry.esp"));
  EXPECT_EQ(findings[0].message, "LVLI\\LVLO[0]: LVLI LVLO entry 0 names no item");
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
}
TEST(CheckErrorsRecordLists, DuplicateFormListEntryIsAWarning) {
  const auto plugin = form_list_plugin("Dup.esp", {0x000800, 0x000800});
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = of_detail(fo4::check_load_order(load_order),
                                  fo4::CheckCode::schema_preflight, "duplicate_formlink_list_entry");
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000801:Dup.esp"));
  EXPECT_EQ(findings[0].message, "FLST\\LNAM[1]: FLST repeats LNAM entry 00000800");
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::warning);
  const auto clean = form_list_plugin("Clean.esp", {0x000800});
  const std::vector<const fo4::Plugin*> clean_order{&clean};
  EXPECT_TRUE(of_detail(fo4::check_load_order(clean_order), fo4::CheckCode::schema_preflight,
                        "duplicate_formlink_list_entry")
                  .empty());
}
TEST(CheckErrorsRecordLists, KeywordCountMismatchIsAnError) {
  const auto plugin = misc_with_keyword_count("Stale.esp", true, 1, {0x000800, 0x000801});
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = of_detail(fo4::check_load_order(load_order),
                                  fo4::CheckCode::schema_preflight, "keyword_count_mismatch");
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000802:Stale.esp"));
  EXPECT_EQ(findings[0].message, "MISC\\KSIZ: MISC KSIZ declares 1 but holds 2 KWDA entries");
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
}
TEST(CheckErrorsRecordLists, MissingKeywordCountIsAnError) {
  const auto plugin = misc_with_keyword_count("NoCount.esp", false, 0, {0x000800});
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = of_detail(fo4::check_load_order(load_order),
                                  fo4::CheckCode::schema_preflight, "keyword_count_mismatch");
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000802:NoCount.esp"));
  EXPECT_EQ(findings[0].message, "MISC\\KSIZ: MISC holds 1 KWDA entries but has no KSIZ subrecord");
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
}
TEST(CheckErrorsRecordLists, MatchingKeywordCountIsValid) {
  const auto plugin = misc_with_keyword_count("Clean.esp", true, 2, {0x000800, 0x000801});
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  EXPECT_TRUE(of_detail(fo4::check_load_order(load_order), fo4::CheckCode::schema_preflight,
                        "keyword_count_mismatch")
                  .empty());
}
TEST(CheckErrorsRecordLists, UseGlobalOfTheWrongTypeIsReported) {
  const auto plugin = leveled_list_with_global("BadGlobal.esp", 0x000801, 0x000800);
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = of_code(fo4::check_load_order(load_order), fo4::CheckCode::wrong_target_type);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000801:BadGlobal.esp"));
  EXPECT_EQ(findings[0].target, fo4::FormKey::parse("000800:BadGlobal.esp"));
  EXPECT_EQ(findings[0].subrecord.to_string(), "LVLG");
  EXPECT_EQ(findings[0].message,
            "LVLG target 000800:BadGlobal.esp is KYWD, expected one of GLOB");
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
}
TEST(CheckErrorsRecordLists, CellRegionOfTheWrongTypeIsReported) {
  const auto plugin = cell_with_region("BadRegion.esp", 0x000800);
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = of_code(fo4::check_load_order(load_order), fo4::CheckCode::wrong_target_type);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000801:BadRegion.esp"));
  EXPECT_EQ(findings[0].target, fo4::FormKey::parse("000800:BadRegion.esp"));
  EXPECT_EQ(findings[0].subrecord.to_string(), "XCLR");
  EXPECT_EQ(findings[0].message,
            "XCLR target 000800:BadRegion.esp is KYWD, expected one of REGN");
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
}
TEST(CheckErrorsRecordLists, OutfitItemOfTheWrongTypeIsAlreadyReported) {
  const auto plugin = outfit_plugin("WrongType.esp", 0x000800);
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = of_code(fo4::check_load_order(load_order), fo4::CheckCode::wrong_target_type);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000801:WrongType.esp"));
  EXPECT_EQ(findings[0].target, fo4::FormKey::parse("000800:WrongType.esp"));
  EXPECT_EQ(findings[0].subrecord.to_string(), "INAM");
  EXPECT_EQ(findings[0].message,
            "INAM target 000800:WrongType.esp is WEAP, expected one of ARMO, LVLI");
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
}
}  // namespace sec_test_check_errors_record_lists
namespace sec_test_innr_merge {
namespace {
struct RuleSpec {
  std::string text;
  std::vector<std::uint32_t> keywords;
  std::optional<float> property_value;
  std::optional<std::uint16_t> name_index;
};
struct RecordSpec {
  std::uint32_t form_id{0x800};
  std::string editor_id{"WeaponNaming"};
  std::vector<std::vector<RuleSpec>> rulesets;
  bool unknown_subrecord{false};
};
std::string zstr(std::string_view text) {
  std::string out{text};
  out.push_back('\0');
  return out;
}
void write_u32(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t value) {
  fo4::test::ByteWriter data;
  data.u32(value);
  fo4::test::write_subrecord(out, signature, data.bytes);
}
std::vector<std::byte> make_plugin(const std::vector<std::string>& masters, const std::vector<RecordSpec>& records,
                                   std::uint32_t tes4_flags = 0) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", tes4_flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(records.size()));
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto& master : masters) {
    fo4::test::write_subrecord(out, "MAST", std::string_view{zstr(master)});
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "INNR", 0);
  for (const auto& spec : records) {
    const auto record = fo4::test::begin_record(out, "INNR", 0, spec.form_id);
    fo4::test::write_subrecord(out, "EDID", std::string_view{zstr(spec.editor_id)});
    write_u32(out, "UNAM", 29);
    for (const auto& ruleset : spec.rulesets) {
      write_u32(out, "VNAM", static_cast<std::uint32_t>(ruleset.size()));
      for (const auto& rule : ruleset) {
        fo4::test::write_subrecord(out, "WNAM", std::string_view{zstr(rule.text)});
        if (!rule.keywords.empty()) {
          write_u32(out, "KSIZ", static_cast<std::uint32_t>(rule.keywords.size()));
          fo4::test::ByteWriter kwda;
          for (const auto id : rule.keywords) kwda.u32(id);
          fo4::test::write_subrecord(out, "KWDA", kwda.bytes);
        }
        if (rule.property_value) {
          fo4::test::ByteWriter xnam;
          xnam.f32(*rule.property_value);
          xnam.u8(4);
          xnam.u8(0);
          fo4::test::write_subrecord(out, "XNAM", xnam.bytes);
        }
        if (rule.name_index) {
          fo4::test::ByteWriter ynam;
          ynam.u16(*rule.name_index);
          fo4::test::write_subrecord(out, "YNAM", ynam.bytes);
        }
      }
    }
    if (spec.unknown_subrecord) write_u32(out, "ZZZZ", 1);
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
  return out.bytes;
}
const fo4::FormKey k_innr = fo4::FormKey::parse("000800:Base.esm");
RuleSpec rule(std::string text, std::vector<std::uint32_t> keywords, std::optional<float> property = 1.5F,
              std::optional<std::uint16_t> index = std::nullopt) {
  return {std::move(text), std::move(keywords), property, index};
}
fo4::Plugin load(const std::vector<std::string>& masters, const std::vector<RecordSpec>& records, const char* name,
                 std::uint32_t tes4_flags = 0) {
  return fo4::read_plugin(make_plugin(masters, records, tes4_flags), name);
}
fo4::InnrHost test_host() {
  return {[](fo4::Plugin& plugin, const fo4::PluginKey& owner) {
    for (const auto& master : plugin.header.masters) {
      if (master.key == owner) return;
    }
    std::vector<fo4::MasterDescriptor> masters;
    for (const auto& master : plugin.header.masters) masters.push_back({master.key, master.kind});
    masters.push_back({owner, fo4::PluginKind::full});
    plugin = fo4::remap_plugin_masters(std::move(plugin), std::move(masters));
  }};
}
fo4::InnrHost base_only_host() {
  const auto inner = test_host();
  return {[inner](fo4::Plugin& plugin, const fo4::PluginKey& owner) {
    if (owner.filename() == "Base.esm") inner.ensure_master(plugin, owner);
  }};
}
std::vector<std::string> texts(const fo4::InnrRecord& record, std::size_t ruleset = 0) {
  std::vector<std::string> out;
  for (const auto& item : record.rulesets.at(ruleset).rules) out.push_back(item.text);
  return out;
}
fo4::InnrRecord read_from(const fo4::Plugin& plugin, const fo4::FormKey& key) {
  const auto* record = fo4::find_record(plugin, key);
  EXPECT_NE(record, nullptr);
  auto parsed = fo4::read_innr_record(plugin, *record);
  EXPECT_TRUE(parsed.has_value()) << (parsed ? "" : parsed.error());
  return parsed.value_or(fo4::InnrRecord{});
}
const std::vector<std::string> k_a_masters{"Base.esm"};
const std::vector<std::string> k_b_masters{"Base.esm", "Other.esm"};
}  // namespace
TEST(InnrMerge, UnionKeepsTheFirstOrderAndInsertsNewRulesAfterTheirSharedNeighbour) {
  const auto a = load(k_a_masters, {{0x800, "N", {{rule("Alpha", {0x900}), rule("Beta", {0x901})}}}}, "A.esp");
  const auto b = load(k_b_masters, {{0x800, "N", {{rule("Alpha", {0x900}), rule("Gamma", {0x01000902})}}}}, "B.esp");
  const std::vector<fo4::InnrRecord> versions{read_from(a, k_innr), read_from(b, k_innr)};
  fo4::InnrMergeCounts counts;
  const auto merged = fo4::merge_innr_records(versions, &counts);
  EXPECT_EQ(texts(merged), (std::vector<std::string>{"Alpha", "Gamma", "Beta"}))
      << "regression: the later plugin's new rule must not be dropped or sorted away";
  EXPECT_EQ(counts.added, 1u);
  EXPECT_EQ(counts.replaced, 0u);
}
TEST(InnrMerge, LaterPluginWinsAConflictingRuleWithTheSameIdentity) {
  const auto a = load(k_a_masters, {{0x800, "N", {{rule("Old", {0x900}, 1.5F, 1)}}}}, "A.esp");
  const auto b = load(k_a_masters, {{0x800, "N", {{rule("New", {0x900}, 1.5F, 2)}}}}, "B.esp");
  const std::vector<fo4::InnrRecord> versions{read_from(a, k_innr), read_from(b, k_innr)};
  fo4::InnrMergeCounts counts;
  const auto merged = fo4::merge_innr_records(versions, &counts);
  ASSERT_EQ(merged.rulesets[0].rules.size(), 1u);
  EXPECT_EQ(merged.rulesets[0].rules[0].text, "New") << "regression: the earlier plugin won a conflict";
  EXPECT_EQ(merged.rulesets[0].rules[0].name_index, 2u);
  EXPECT_EQ(counts.replaced, 1u);
}
TEST(InnrMerge, RulesSharingAnIdentityPairOffOneToOne) {
  const auto a = load(k_a_masters, {{0x800, "N", {{rule("One", {0x900}), rule("Two", {0x900})}}}}, "A.esp");
  const auto b = load(k_a_masters, {{0x800, "N", {{rule("OneB", {0x900}), rule("TwoB", {0x900})}}}}, "B.esp");
  const std::vector<fo4::InnrRecord> versions{read_from(a, k_innr), read_from(b, k_innr)};
  fo4::InnrMergeCounts counts;
  const auto merged = fo4::merge_innr_records(versions, &counts);
  EXPECT_EQ(texts(merged), (std::vector<std::string>{"OneB", "TwoB"}))
      << "regression: every rule of the later plugin matched the first rule with that identity";
  EXPECT_EQ(counts.replaced, 2u);
  EXPECT_EQ(counts.added, 0u);
}
TEST(InnrMerge, ALaterRuleWithATakenIdentityIsAddedNotMergedOverAnEarlierOne) {
  const auto a = load(k_a_masters, {{0x800, "N", {{rule("One", {0x900}), rule("Two", {0x900})}}}}, "A.esp");
  const auto b =
      load(k_a_masters, {{0x800, "N", {{rule("One", {0x900}), rule("Two", {0x900}), rule("Three", {0x900})}}}}, "B.esp");
  const std::vector<fo4::InnrRecord> versions{read_from(a, k_innr), read_from(b, k_innr)};
  fo4::InnrMergeCounts counts;
  const auto merged = fo4::merge_innr_records(versions, &counts);
  EXPECT_EQ(texts(merged), (std::vector<std::string>{"One", "Two", "Three"}))
      << "regression: the third rule overwrote the first and a rule was dropped";
  EXPECT_EQ(counts.added, 1u);
  EXPECT_EQ(counts.replaced, 0u);
}
TEST(InnrMerge, ADifferentPropertyValueIsADifferentRule) {
  const auto a = load(k_a_masters, {{0x800, "N", {{rule("Light", {0x900}, 1.0F)}}}}, "A.esp");
  const auto b = load(k_a_masters, {{0x800, "N", {{rule("Heavy", {0x900}, 9.0F)}}}}, "B.esp");
  const std::vector<fo4::InnrRecord> versions{read_from(a, k_innr), read_from(b, k_innr)};
  const auto merged = fo4::merge_innr_records(versions);
  EXPECT_EQ(texts(merged), (std::vector<std::string>{"Light", "Heavy"}))
      << "regression: two thresholds on the same keyword collapsed into one rule";
}
TEST(InnrMerge, PatchHoldsTheUnionAfterApplyAndReloads) {
  const auto a = load(k_a_masters, {{0x800, "N", {{rule("Alpha", {0x900}), rule("Beta", {0x901})}}}}, "A.esp");
  const auto b = load(k_b_masters, {{0x800, "N", {{rule("Alpha", {0x900}), rule("Gamma", {0x01000902})}}}}, "B.esp");
  auto patch = fo4::make_empty_plugin("Patch.esp");
  const std::vector<const fo4::Plugin*> sources{&a, &b};
  const auto report = fo4::merge_innr_into_patch(patch, sources, true, test_host());
  ASSERT_EQ(report.status, fo4::InnrStatus::ok) << report.message;
  EXPECT_EQ(report.written, 1u);
  ASSERT_EQ(report.entries.size(), 1u);
  EXPECT_EQ(report.entries[0].rules_added, 1u);
  EXPECT_EQ(report.entries[0].rules_total, 3u);
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(patch), "Patch.esp");
  const auto record = read_from(reloaded, k_innr);
  EXPECT_EQ(texts(record), (std::vector<std::string>{"Alpha", "Gamma", "Beta"}));
  ASSERT_EQ(record.rulesets[0].rules[1].keywords.size(), 1u);
  EXPECT_EQ(record.rulesets[0].rules[1].keywords[0], fo4::FormKey::parse("000902:Other.esm"))
      << "regression: a keyword from a plugin only the later source masters was written against the wrong master";
  EXPECT_EQ(record.rulesets[0].rules[0].keywords[0], fo4::FormKey::parse("000900:Base.esm"));
  EXPECT_TRUE(record.has_target);
  EXPECT_EQ(record.target, 29u);
}
TEST(InnrMerge, PreviewLeavesThePatchByteIdentical) {
  const auto a = load(k_a_masters, {{0x800, "N", {{rule("Alpha", {0x900})}}}}, "A.esp");
  const auto b = load(k_a_masters, {{0x800, "N", {{rule("Beta", {0x901})}}}}, "B.esp");
  auto patch = fo4::make_empty_plugin("Patch.esp");
  const auto before = fo4::write_plugin(patch);
  const std::vector<const fo4::Plugin*> sources{&a, &b};
  const auto report = fo4::merge_innr_into_patch(patch, sources, false, test_host());
  ASSERT_EQ(report.status, fo4::InnrStatus::ok) << report.message;
  EXPECT_EQ(report.written, 1u);
  EXPECT_EQ(fo4::write_plugin(patch), before) << "regression: the dry run wrote into the patch";
}
TEST(InnrMerge, ASourceThatAlreadyHoldsTheUnionIsNotRewritten) {
  const auto a = load(k_a_masters, {{0x800, "N", {{rule("Alpha", {0x900})}}}}, "A.esp");
  const auto b = load(k_a_masters, {{0x800, "N", {{rule("Alpha", {0x900}), rule("Beta", {0x901})}}}}, "B.esp");
  auto patch = fo4::make_empty_plugin("Patch.esp");
  const std::vector<const fo4::Plugin*> sources{&a, &b};
  const auto report = fo4::merge_innr_into_patch(patch, sources, true, test_host());
  ASSERT_EQ(report.status, fo4::InnrStatus::ok) << report.message;
  EXPECT_EQ(report.written, 0u) << "regression: a redundant override was added for a record that already wins";
  ASSERT_EQ(report.entries.size(), 1u);
  EXPECT_TRUE(report.entries[0].winner_complete);
}
TEST(InnrMerge, RecordsHeldByOnePluginAreCountedAndLeftAlone) {
  const auto a = load(k_a_masters, {{0x800, "N", {{rule("Alpha", {0x900})}}}, {0x801, "M", {{rule("Solo", {0x900})}}}},
                      "A.esp");
  const auto b = load(k_a_masters, {{0x800, "N", {{rule("Beta", {0x901})}}}}, "B.esp");
  auto patch = fo4::make_empty_plugin("Patch.esp");
  const std::vector<const fo4::Plugin*> sources{&a, &b};
  const auto report = fo4::merge_innr_into_patch(patch, sources, true, test_host());
  EXPECT_EQ(report.single_source, 1u);
  EXPECT_EQ(fo4::find_record(patch, fo4::FormKey::parse("000801:Base.esm")), nullptr);
}
TEST(InnrMerge, ALocalizedOrUnreadableVersionSkipsTheWholeRecordInsteadOfDroppingRules) {
  const auto plain = load(k_a_masters, {{0x800, "N", {{rule("Alpha", {0x900})}}}}, "A.esp");
  const auto localized = load(k_a_masters, {{0x800, "N", {{rule("Beta", {0x901})}}}}, "B.esp", 0x80);
  const auto odd = load(k_a_masters, {{0x800, "N", {{rule("Gamma", {0x901})}}, true}}, "C.esp");
  auto patch = fo4::make_empty_plugin("Patch.esp");
  const auto before = fo4::write_plugin(patch);
  const std::vector<const fo4::Plugin*> with_localized{&plain, &localized};
  const auto first = fo4::merge_innr_into_patch(patch, with_localized, true, test_host());
  const std::vector<const fo4::Plugin*> with_unknown{&plain, &odd};
  const auto second = fo4::merge_innr_into_patch(patch, with_unknown, true, test_host());
  ASSERT_EQ(first.skipped.size(), 1u);
  EXPECT_NE(first.skipped[0].reason.find("localized"), std::string::npos);
  ASSERT_EQ(second.skipped.size(), 1u);
  EXPECT_NE(second.skipped[0].reason.find("ZZZZ"), std::string::npos);
  EXPECT_EQ(fo4::write_plugin(patch), before) << "regression: a partial INNR was written after a refused read";
}
TEST(InnrMerge, AKeywordFromAnUnloadedPluginSkipsThatRecordAndKeepsTheRest) {
  const auto a = load(k_a_masters,
                      {{0x800, "N", {{rule("Alpha", {0x900}), rule("Delta", {0x903})}}},
                       {0x801, "M", {{rule("Alpha", {0x900}), rule("Delta", {0x903})}}}},
                      "A.esp");
  const auto b = load(k_b_masters,
                      {{0x800, "N", {{rule("Alpha", {0x900}), rule("Gamma", {0x01000902})}}},
                       {0x801, "M", {{rule("Alpha", {0x900}), rule("Beta", {0x901})}}}},
                      "B.esp");
  auto patch = fo4::make_empty_plugin("Patch.esp");
  const std::vector<const fo4::Plugin*> sources{&a, &b};
  const auto report = fo4::merge_innr_into_patch(patch, sources, true, base_only_host());
  ASSERT_EQ(report.status, fo4::InnrStatus::ok) << report.message;
  EXPECT_EQ(report.written, 1u) << "regression: one unwritable record aborted the whole merge";
  ASSERT_EQ(report.skipped.size(), 1u);
  EXPECT_EQ(report.skipped[0].key, k_innr);
  EXPECT_EQ(fo4::find_record(patch, k_innr), nullptr) << "regression: a half-written record stayed in the patch";
  EXPECT_NE(fo4::find_record(patch, fo4::FormKey::parse("000801:Base.esm")), nullptr);
}
TEST(InnrJson, AKeywordFromAnUnloadedPluginSkipsThatRecordAndKeepsTheRest) {
  const auto base = load({}, {{0x800, "N", {{rule("Old", {})}}}, {0x801, "M", {{rule("Old", {})}}}}, "Base.esm");
  const auto document = nlohmann::json::parse(R"({"format":"innr","version":1,"records":[
    {"key":"000800:Base.esm","rulesets":[{"rules":[{"text":"Alpha","keywords":["000902:Other.esm"]}]}]},
    {"key":"000801:Base.esm","rulesets":[{"rules":[{"text":"Fine","keywords":["000900:Base.esm"]}]}]}]})");
  auto patch = fo4::make_empty_plugin("Patch.esp");
  const std::vector<const fo4::Plugin*> load_order{&base};
  const auto report = fo4::import_innr_json(patch, load_order, document.dump(), true, base_only_host());
  ASSERT_EQ(report.status, fo4::InnrStatus::ok) << report.message;
  EXPECT_EQ(report.written, 1u) << "regression: one unwritable record aborted the whole import";
  ASSERT_EQ(report.skipped.size(), 1u);
  EXPECT_EQ(report.skipped[0].key, k_innr);
  EXPECT_EQ(fo4::find_record(patch, k_innr), nullptr);
  EXPECT_NE(fo4::find_record(patch, fo4::FormKey::parse("000801:Base.esm")), nullptr);
}
TEST(InnrJson, ExportThenImportRoundTripsRulesThroughAPatch) {
  const auto base = load({}, {{0x800, "N", {{rule("Old", {})}}}}, "Base.esm");
  const auto a = load(k_a_masters, {{0x800, "N", {{rule("Alpha", {0x900}, 2.5F, 3), rule("Plain", {})}}}}, "A.esp");
  const std::vector<const fo4::Plugin*> plugins{&a};
  const auto exported = fo4::export_innr_json(plugins);
  ASSERT_EQ(exported.status, fo4::InnrStatus::ok) << exported.message;
  EXPECT_EQ(exported.records, 1u);
  auto document = nlohmann::json::parse(exported.json);
  ASSERT_EQ(document["records"].size(), 1u);
  EXPECT_EQ(document["records"][0]["key"], "000800:Base.esm");
  document["records"][0]["rulesets"][0]["rules"][1]["text"] = "Edited";
  document["records"].push_back({{"key", "000FFF:Nowhere.esm"}, {"rulesets", nlohmann::json::array()}});
  auto patch = fo4::make_empty_plugin("Patch.esp");
  const std::vector<const fo4::Plugin*> load_order{&base, &a};
  const auto report = fo4::import_innr_json(patch, load_order, document.dump(), true, test_host());
  ASSERT_EQ(report.status, fo4::InnrStatus::ok) << report.message;
  EXPECT_EQ(report.written, 1u);
  ASSERT_EQ(report.skipped.size(), 1u) << "regression: a key no loaded plugin holds must be reported, not invented";
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(patch), "Patch.esp");
  const auto record = read_from(reloaded, k_innr);
  EXPECT_EQ(texts(record), (std::vector<std::string>{"Alpha", "Edited"}));
  EXPECT_TRUE(record.rulesets[0].rules[0].has_name_index);
  EXPECT_EQ(record.rulesets[0].rules[0].name_index, 3u);
  EXPECT_FLOAT_EQ(record.rulesets[0].rules[0].property_value, 2.5F);
}
TEST(InnrJson, ImportWithoutEditorIdOrTargetKeepsTheExistingOnes) {
  const auto base = load({}, {{0x800, "N", {{rule("Old", {})}}}}, "Base.esm");
  const nlohmann::json document = {
      {"format", "innr"},
      {"version", 1},
      {"records", {{{"key", "000800:Base.esm"}, {"rulesets", {{{"rules", {{{"text", "Fresh"}}}}}}}}}}};
  auto patch = fo4::make_empty_plugin("Patch.esp");
  const std::vector<const fo4::Plugin*> load_order{&base};
  const auto report = fo4::import_innr_json(patch, load_order, document.dump(), true, test_host());
  ASSERT_EQ(report.status, fo4::InnrStatus::ok) << report.message;
  ASSERT_EQ(report.written, 1u) << (report.skipped.empty() ? std::string{} : report.skipped[0].reason);
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(patch), "Patch.esp");
  const auto record = read_from(reloaded, k_innr);
  EXPECT_EQ(record.editor_id, "N") << "regression: a JSON record without editorId wrote an empty EDID";
  EXPECT_TRUE(record.has_target) << "regression: a JSON record without target dropped UNAM";
  EXPECT_EQ(record.target, 29u);
  EXPECT_EQ(texts(record), (std::vector<std::string>{"Fresh"}));
}
TEST(InnrJson, ImportMatchingTheWinningOverrideIsUnchanged) {
  const auto base = load({}, {{0x800, "N", {{rule("Old", {})}}}}, "Base.esm");
  const auto a = load(k_a_masters, {{0x800, "N", {{rule("Alpha", {0x900}), rule("Beta", {0x901})}}}}, "A.esp");
  const std::vector<const fo4::Plugin*> winner_only{&a};
  const auto exported = fo4::export_innr_json(winner_only);
  ASSERT_EQ(exported.status, fo4::InnrStatus::ok) << exported.message;
  auto patch = fo4::make_empty_plugin("Patch.esp");
  const auto before = fo4::write_plugin(patch);
  const std::vector<const fo4::Plugin*> load_order{&base, &a};
  const auto report = fo4::import_innr_json(patch, load_order, exported.json, true, test_host());
  ASSERT_EQ(report.status, fo4::InnrStatus::ok) << report.message;
  ASSERT_EQ(report.entries.size(), 1u);
  EXPECT_TRUE(report.entries[0].unchanged)
      << "regression: the import was compared with the master record instead of the winning override";
  EXPECT_EQ(report.written, 0u);
  EXPECT_EQ(fo4::write_plugin(patch), before);
}
TEST(InnrJson, ImportMatchingOnlyTheMasterIsAppliedOverTheWinningOverride) {
  const auto base = load({}, {{0x800, "N", {{rule("Old", {})}}}}, "Base.esm");
  const auto a = load(k_a_masters, {{0x800, "N", {{rule("Alpha", {0x900}), rule("Beta", {0x901})}}}}, "A.esp");
  const std::vector<const fo4::Plugin*> master_only{&base};
  const auto exported = fo4::export_innr_json(master_only);
  ASSERT_EQ(exported.status, fo4::InnrStatus::ok) << exported.message;
  auto patch = fo4::make_empty_plugin("Patch.esp");
  const std::vector<const fo4::Plugin*> load_order{&base, &a};
  const auto report = fo4::import_innr_json(patch, load_order, exported.json, true, test_host());
  ASSERT_EQ(report.status, fo4::InnrStatus::ok) << report.message;
  ASSERT_EQ(report.entries.size(), 1u);
  EXPECT_FALSE(report.entries[0].unchanged)
      << "regression: an import equal to the master was skipped although an override wins in game";
  EXPECT_EQ(report.written, 1u);
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(patch), "Patch.esp");
  EXPECT_EQ(texts(read_from(reloaded, k_innr)), (std::vector<std::string>{"Old"}));
}
TEST(InnrJson, ImportRefusesBadDocumentsWithoutTouchingThePatch) {
  auto patch = fo4::make_empty_plugin("Patch.esp");
  const auto before = fo4::write_plugin(patch);
  const std::vector<const fo4::Plugin*> none;
  const auto garbage = fo4::import_innr_json(patch, none, "not json", true, test_host());
  const auto wrong = fo4::import_innr_json(patch, none, R"({"format":"other","version":1,"records":[]})", true,
                                           test_host());
  const auto no_text = fo4::import_innr_json(
      patch, none,
      R"({"format":"innr","version":1,"records":[{"key":"000800:Base.esm","rulesets":[{"rules":[{"keywords":[]}]}]}]})",
      true, test_host());
  EXPECT_EQ(garbage.status, fo4::InnrStatus::invalid_input);
  EXPECT_EQ(wrong.status, fo4::InnrStatus::invalid_input);
  ASSERT_EQ(no_text.skipped.size(), 1u) << "regression: a rule without text was imported as an empty name";
  EXPECT_EQ(no_text.written, 0u);
  EXPECT_EQ(fo4::write_plugin(patch), before);
}
}  // namespace sec_test_innr_merge
