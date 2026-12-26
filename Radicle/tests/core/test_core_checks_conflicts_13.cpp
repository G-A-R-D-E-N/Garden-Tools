#include "core_test_common.hpp"
#include "fo4/checks/plugin_validation.hpp"
#include "fo4/plugin/semantic_fields.hpp"
#include "fo4/checks/conflict_kind.hpp"
namespace sec_test_plugin_validation {
namespace {
using fo4::checks::PluginValidationOptions;
using fo4::checks::ValidationContract;
using fo4::checks::ValidationFinding;
using fo4::checks::ValidationProfileEntry;
using fo4::checks::ValidationReport;
using fo4::checks::ValidationSeverity;
using fo4::test::ByteWriter;
bool has_code(const ValidationReport& report, std::string_view code) {
  return std::any_of(report.findings.begin(), report.findings.end(),
                     [code](const ValidationFinding& finding) { return finding.code == code; });
}
fo4::Plugin build_glob_plugin(std::uint32_t hedr_records,
                              std::uint32_t next_form_id,
                              bool include_master,
                              char fnam_type) {
  ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(hedr_records);
  hedr.u32(next_form_id);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (include_master) {
    fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
    fo4::test::write_subrecord(out, "DATA", std::vector<std::byte>(8));
  }
  fo4::test::end_record(out, tes4);
  const std::uint32_t glob_form_id = include_master ? 0x01000801u : 0x00000801u;
  const auto group = fo4::test::begin_group(out, "GLOB", 0);
  const auto rec = fo4::test::begin_record(out, "GLOB", 0, glob_form_id, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"TestGlobal\0", 11});
  std::vector<std::byte> fnam{static_cast<std::byte>(fnam_type)};
  fo4::test::write_subrecord(out, "FNAM", fnam);
  ByteWriter fltv;
  fltv.f32(1.0f);
  fo4::test::write_subrecord(out, "FLTV", fltv.bytes);
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, group);
  auto plugin = fo4::read_plugin(out.bytes, "Validated.esp");
  plugin.original_range.clear();
  plugin.tes4.original_range.clear();
  return plugin;
}
}  // namespace
TEST(PluginValidation, CleanPluginReportsNoErrors) {
  const auto plugin = build_glob_plugin(2, 0x802, false, 'f');
  PluginValidationOptions options;
  options.plugin = &plugin;
  const auto report = fo4::checks::validate_plugin(options);
  EXPECT_TRUE(report.clean());
  EXPECT_EQ(report.errors, 0u);
  EXPECT_FALSE(has_code(report, "HEDR_RECORD_COUNT_MISMATCH"));
  EXPECT_FALSE(has_code(report, "HEDR_NEXT_OBJECT_ID"));
  EXPECT_TRUE(has_code(report, "MASTER_CHECK_SKIPPED"));
}
TEST(PluginValidation, DetectsHedrMismatchAndNextObjectIdCollision) {
  const auto plugin = build_glob_plugin(99, 0x801, false, 'f');
  PluginValidationOptions options;
  options.plugin = &plugin;
  const auto report = fo4::checks::validate_plugin(options);
  EXPECT_FALSE(report.clean());
  EXPECT_TRUE(has_code(report, "HEDR_RECORD_COUNT_MISMATCH"));
  EXPECT_TRUE(has_code(report, "HEDR_NEXT_OBJECT_ID"));
}
TEST(PluginValidation, DetectsMissingAndOutOfOrderMasters) {
  const auto plugin = build_glob_plugin(2, 0x802, true, 'f');
  std::vector<ValidationProfileEntry> missing_profile{{"Validated.esp", {}}};
  PluginValidationOptions options;
  options.plugin = &plugin;
  options.profile = &missing_profile;
  const auto missing = fo4::checks::validate_plugin(options);
  EXPECT_TRUE(has_code(missing, "MASTER_MISSING"));
  std::vector<ValidationProfileEntry> reversed_profile{
      {"Validated.esp", {}},
      {"Fallout4.esm", {}},
  };
  options.profile = &reversed_profile;
  const auto reversed = fo4::checks::validate_plugin(options);
  EXPECT_TRUE(has_code(reversed, "MASTER_ORDER"));
}
TEST(PluginValidation, ValidatesTypedContractAssertions) {
  const auto plugin = build_glob_plugin(2, 0x802, false, 'f');
  ValidationContract contract;
  contract.records.push_back({"000801:Validated.esp", "TestGlobal", "QUST", {}});
  contract.records.push_back({"00FFFF:Validated.esp", {}, {}, {}});
  contract.globals.push_back({"000801:Validated.esp", {}, "short", {}});
  contract.required_fields.push_back({"000801:Validated.esp", {}, "FULL", {}});
  contract.required_fields.push_back({"000801:Validated.esp", {}, "EYES\\Full", {}});
  PluginValidationOptions options;
  options.plugin = &plugin;
  options.contract = &contract;
  options.minimum = ValidationSeverity::error;
  const auto report = fo4::checks::validate_plugin(options);
  EXPECT_TRUE(has_code(report, "CONTRACT_RECORD_TYPE_MISMATCH"));
  EXPECT_TRUE(has_code(report, "CONTRACT_RECORD_MISSING"));
  EXPECT_TRUE(has_code(report, "CONTRACT_GLOB_TYPE_MISMATCH"));
  EXPECT_TRUE(has_code(report, "CONTRACT_REQUIRED_FIELD_UNSET"));
  EXPECT_TRUE(has_code(report, "CONTRACT_FIELD_UNSUPPORTED"));
  EXPECT_EQ(report.warnings, 0u);
  EXPECT_EQ(report.infos, 0u);
}
TEST(PluginValidation, ParsesAndFormatsSeverityNames) {
  ValidationSeverity parsed = ValidationSeverity::info;
  EXPECT_TRUE(fo4::checks::parse_validation_severity("ERROR", parsed));
  EXPECT_EQ(parsed, ValidationSeverity::error);
  EXPECT_EQ(fo4::checks::validation_severity_name(parsed), "error");
  EXPECT_TRUE(fo4::checks::parse_validation_severity("warning", parsed));
  EXPECT_EQ(parsed, ValidationSeverity::warning);
  EXPECT_FALSE(fo4::checks::parse_validation_severity("critical", parsed));
}
namespace {
enum class NvnmTriLayout {
  vanilla_21_byte,
  truncated_20_byte,
  shifted_flags_early,
};
std::vector<std::byte> build_stat_nvnm_bytes(NvnmTriLayout layout) {
  ByteWriter nvnm;
  nvnm.u32(15u);
  nvnm.u32(0xA5E9A03Cu);
  nvnm.u32(0u);
  nvnm.u32(0x25u);
  nvnm.u32(4u);
  const float verts[4][3] = {
      {-128.0f, -128.0f, 0.0f},
      {128.0f, -128.0f, 0.0f},
      {128.0f, 128.0f, 0.0f},
      {-128.0f, 128.0f, 0.0f},
  };
  for (const auto& v : verts) {
    nvnm.f32(v[0]);
    nvnm.f32(v[1]);
    nvnm.f32(v[2]);
  }
  nvnm.u32(2u);
  const std::uint16_t tris[2][3] = {{0u, 1u, 2u}, {0u, 2u, 3u}};
  const std::uint16_t edges[2][3] = {{0xFFFFu, 0xFFFFu, 1u}, {0u, 0xFFFFu, 0xFFFFu}};
  for (std::size_t i = 0; i < 2; ++i) {
    for (const auto v : tris[i]) nvnm.u16(v);
    for (const auto e : edges[i]) nvnm.u16(e);
    nvnm.f32(170.0f);
    if (layout == NvnmTriLayout::vanilla_21_byte) {
      nvnm.u8(0u);
      nvnm.u32(0x00000800u);
    } else if (layout == NvnmTriLayout::truncated_20_byte) {
      nvnm.u32(0x00000800u);
    } else {
      nvnm.u8(0u);
      nvnm.u32(0x00000008u);
    }
  }
  for (int i = 0; i < 5; ++i) nvnm.u32(0u);
  nvnm.u32(1u);
  nvnm.f32(256.0f);
  nvnm.f32(256.0f);
  nvnm.f32(-128.0f);
  nvnm.f32(-128.0f);
  nvnm.f32(0.0f);
  nvnm.f32(128.0f);
  nvnm.f32(128.0f);
  nvnm.f32(170.0f);
  nvnm.u32(2u);
  nvnm.u16(0u);
  nvnm.u16(1u);
  return nvnm.bytes;
}
fo4::Plugin build_stat_nvnm_plugin(const std::vector<std::byte>& nvnm_bytes) {
  ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2u);
  hedr.u32(0x802u);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "STAT", 0);
  const auto rec = fo4::test::begin_record(out, "STAT", 0, 0x00000801u, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"TestFloorStat\0", 14});
  fo4::test::write_subrecord(out, "NVNM", nvnm_bytes);
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, group);
  auto plugin = fo4::read_plugin(out.bytes, "StatNvnm.esp");
  plugin.original_range.clear();
  plugin.tes4.original_range.clear();
  return plugin;
}
std::string find_cell(const std::vector<fo4::SemanticFieldCell>& cells, std::string_view path) {
  for (const auto& cell : cells) {
    if (cell.path == path) return cell.value;
  }
  return {};
}
}
TEST(PluginValidation, ValidStatNvnmPassesValidationAndDecodesFields) {
  const auto plugin = build_stat_nvnm_plugin(build_stat_nvnm_bytes(NvnmTriLayout::vanilla_21_byte));
  PluginValidationOptions options;
  options.plugin = &plugin;
  const auto report = fo4::checks::validate_plugin(options);
  EXPECT_TRUE(report.clean());
  EXPECT_EQ(report.errors, 0u);
  EXPECT_FALSE(has_code(report, "NVNM_MALFORMED"));
  EXPECT_FALSE(has_code(report, "NVNM_TRIANGLE_FLAGS"));
  EXPECT_FALSE(has_code(report, "NVNM_INVALID_INDEX"));
  const auto* stat = fo4::find_record(plugin, fo4::FormKey::parse("000801:StatNvnm.esp"));
  ASSERT_NE(stat, nullptr);
  const auto cells = fo4::semantic_field_cells(plugin, *stat);
  ASSERT_TRUE(cells.has_value());
  EXPECT_EQ(find_cell(*cells, "STAT\\NVNM\\Version"), "15");
  EXPECT_EQ(find_cell(*cells, "STAT\\NVNM\\Vertices\\Count"), "4");
  EXPECT_EQ(find_cell(*cells, "STAT\\NVNM\\Triangles\\Count"), "2");
  EXPECT_NE(find_cell(*cells, "STAT\\NVNM\\Triangles[0]").find("flags=0x00000800"), std::string::npos);
  EXPECT_NE(find_cell(*cells, "STAT\\NVNM\\Triangles[0]").find("edges=(-1,-1,1)"), std::string::npos);
  EXPECT_EQ(find_cell(*cells, "STAT\\NVNM\\Grid\\Divisor"), "1");
  EXPECT_EQ(find_cell(*cells, "STAT\\NVNM\\Grid\\Cells"), "1");
  EXPECT_EQ(find_cell(*cells, "STAT\\NVNM\\Grid\\TriangleRefs"), "2");
  EXPECT_FALSE(find_cell(*cells, "STAT\\NVNM\\Grid\\Bounds").empty());
}
TEST(PluginValidation, DetectsTruncatedAndMisalignedStatNvnmTriangles) {
  const auto truncated = build_stat_nvnm_plugin(build_stat_nvnm_bytes(NvnmTriLayout::truncated_20_byte));
  PluginValidationOptions options;
  options.plugin = &truncated;
  const auto trunc_report = fo4::checks::validate_plugin(options);
  EXPECT_FALSE(trunc_report.clean());
  EXPECT_TRUE(has_code(trunc_report, "NVNM_MALFORMED"));
  const auto* bad_stat = fo4::find_record(truncated, fo4::FormKey::parse("000801:StatNvnm.esp"));
  ASSERT_NE(bad_stat, nullptr);
  const auto bad_cells = fo4::semantic_field_cells(truncated, *bad_stat);
  ASSERT_TRUE(bad_cells.has_value());
  EXPECT_FALSE(find_cell(*bad_cells, "STAT\\NVNM\\Error").empty());
  const auto shifted = build_stat_nvnm_plugin(build_stat_nvnm_bytes(NvnmTriLayout::shifted_flags_early));
  options.plugin = &shifted;
  const auto shift_report = fo4::checks::validate_plugin(options);
  EXPECT_FALSE(shift_report.clean());
  EXPECT_TRUE(has_code(shift_report, "NVNM_TRIANGLE_FLAGS"));
}
namespace {
fo4::Plugin build_navm_plugin(std::uint32_t navm_flags,
                              bool include_navi,
                              std::optional<std::uint32_t> nvmi_navm_id) {
  ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(include_navi ? 4u : 2u);
  hedr.u32(0x805u);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto navm_group = fo4::test::begin_group(out, "NAVM", 0);
  const auto navm_rec = fo4::test::begin_record(out, "NAVM", navm_flags, 0x00000801u, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"TestNavmesh\0", 12});
  fo4::test::end_record(out, navm_rec);
  fo4::test::end_group(out, navm_group);
  if (include_navi) {
    const auto navi_group = fo4::test::begin_group(out, "NAVI", 0);
    const auto navi_rec = fo4::test::begin_record(out, "NAVI", 0, 0x00000802u, 131);
    ByteWriter nver;
    nver.u32(15u);
    fo4::test::write_subrecord(out, "NVER", nver.bytes);
    if (nvmi_navm_id.has_value()) {
      ByteWriter nvmi;
      nvmi.u32(*nvmi_navm_id);
      nvmi.u32(0u);
      fo4::test::write_subrecord(out, "NVMI", nvmi.bytes);
    }
    fo4::test::end_record(out, navi_rec);
    fo4::test::end_group(out, navi_group);
  }
  auto plugin = fo4::read_plugin(out.bytes, "NavmCheck.esp");
  plugin.original_range.clear();
  plugin.tes4.original_range.clear();
  return plugin;
}
}  // namespace
TEST(PluginValidation, FlagsNavmWithoutNaviOrMatchingNvmi) {
  const auto no_navi = build_navm_plugin(0u, false, std::nullopt);
  PluginValidationOptions options;
  options.plugin = &no_navi;
  const auto no_navi_report = fo4::checks::validate_plugin(options);
  EXPECT_TRUE(no_navi_report.clean());
  EXPECT_TRUE(has_code(no_navi_report, "NAVM_MISSING_NAVI"));
  const auto wrong_nvmi = build_navm_plugin(0u, true, 0x00000999u);
  options.plugin = &wrong_nvmi;
  const auto wrong_report = fo4::checks::validate_plugin(options);
  EXPECT_TRUE(wrong_report.clean());
  EXPECT_FALSE(has_code(wrong_report, "NAVM_MISSING_NAVI"));
  EXPECT_TRUE(has_code(wrong_report, "NAVM_MISSING_NVMI"));
  const auto indexed = build_navm_plugin(0u, true, 0x00000801u);
  options.plugin = &indexed;
  const auto indexed_report = fo4::checks::validate_plugin(options);
  EXPECT_TRUE(indexed_report.clean());
  EXPECT_FALSE(has_code(indexed_report, "NAVM_MISSING_NAVI"));
  EXPECT_FALSE(has_code(indexed_report, "NAVM_MISSING_NVMI"));
  const auto deleted_navm = build_navm_plugin(0x00000020u, false, std::nullopt);
  options.plugin = &deleted_navm;
  const auto deleted_report = fo4::checks::validate_plugin(options);
  EXPECT_FALSE(has_code(deleted_report, "NAVM_MISSING_NAVI"));
  EXPECT_FALSE(has_code(deleted_report, "NAVM_MISSING_NVMI"));
}
}  // namespace sec_test_plugin_validation
namespace sec_test_check_errors_group1 {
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
void write_empty_record(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t form_id) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, form_id);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
void write_misc_with_keywords(fo4::test::ByteWriter& out, std::uint32_t form_id,
                              std::initializer_list<std::uint32_t> keywords) {
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  const auto record = fo4::test::begin_record(out, "MISC", 0, form_id);
  fo4::test::ByteWriter ksiz;
  ksiz.u32(static_cast<std::uint32_t>(keywords.size()));
  fo4::test::write_subrecord(out, "KSIZ", ksiz.bytes);
  fo4::test::ByteWriter kwda;
  for (const auto keyword : keywords) kwda.u32(keyword);
  fo4::test::write_subrecord(out, "KWDA", kwda.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
void write_dlbr_with_snam(fo4::test::ByteWriter& out, std::uint32_t form_id, std::uint32_t snam) {
  const auto group = fo4::test::begin_group(out, "DLBR", 0);
  const auto record = fo4::test::begin_record(out, "DLBR", 0, form_id);
  fo4::test::ByteWriter value;
  value.u32(snam);
  fo4::test::write_subrecord(out, "SNAM", value.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
std::size_t child_group(fo4::test::ByteWriter& out, std::uint32_t parent, std::int32_t type) {
  const auto at = fo4::test::begin_group(out, "QUST", type);
  out.patch_u32(at + 8, parent);
  return at;
}
void wstring(fo4::test::ByteWriter& out, std::string_view text) {
  out.u16(static_cast<std::uint16_t>(text.size()));
  out.raw(text);
}
std::vector<fo4::CheckFinding> of_code(const std::vector<fo4::CheckFinding>& findings,
                                       fo4::CheckCode code) {
  std::vector<fo4::CheckFinding> out;
  std::copy_if(findings.begin(), findings.end(), std::back_inserter(out),
               [&](const fo4::CheckFinding& finding) { return finding.code == code; });
  return out;
}
}  // namespace
TEST(CheckErrorsGroup1, CreatedFormIdIsAnInvalidMasterIndex) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  write_empty_record(out, "KYWD", 0x000800);
  write_misc_with_keywords(out, 0x000801, {0xFF000800});
  const auto plugin = fo4::read_plugin(out.bytes, "Save.esp");
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = of_code(fo4::check_load_order(load_order), fo4::CheckCode::invalid_master_index);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::warning);
  EXPECT_EQ(findings[0].subrecord.to_string(), "KWDA");
  EXPECT_TRUE(of_code(fo4::check_load_order(load_order), fo4::CheckCode::unresolved_link).empty());
}
TEST(CheckErrorsGroup1, DlbrSnamPointingAtLoadedNonDialReportsOnce) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  write_empty_record(out, "KYWD", 0x000830);
  write_dlbr_with_snam(out, 0x000820, 0x000830);
  const auto plugin = fo4::read_plugin(out.bytes, "Branch.esp");
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = fo4::check_load_order(load_order);
  const auto starting = of_code(findings, fo4::CheckCode::branch_starting_topic_not_dial);
  ASSERT_EQ(starting.size(), 1u);
  EXPECT_EQ(starting[0].target, fo4::FormKey::parse("000830:Branch.esp"));
  EXPECT_TRUE(of_code(findings, fo4::CheckCode::wrong_target_type).empty());
}
TEST(CheckErrorsGroup1, NullDlbrSnamIsReported) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  write_dlbr_with_snam(out, 0x000820, 0x00000000);
  const auto plugin = fo4::read_plugin(out.bytes, "Branch.esp");
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = of_code(fo4::check_load_order(load_order), fo4::CheckCode::branch_starting_topic_not_dial);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
  EXPECT_EQ(findings[0].subrecord.to_string(), "SNAM");
}
TEST(CheckErrorsGroup1, TopicChildrenLabelPastMasterTableIsChecked) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  const auto group = child_group(out, 0x05000850, 7);
  const auto record = fo4::test::begin_record(out, "INFO", 0, 0x000900);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  const auto plugin = fo4::read_plugin(out.bytes, "Topics.esp");
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = of_code(fo4::check_load_order(load_order), fo4::CheckCode::topic_children_not_dial);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].target, fo4::FormKey::parse("000850:Topics.esp"));
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::warning);
}
TEST(CheckErrorsGroup1, HardcodedPlayerRefIsTypeCheckedAgainstTheGameMaster) {
  fo4::test::ByteWriter game;
  write_header(game, {});
  write_empty_record(game, "PLYR", 0x000014);
  const auto master = fo4::read_plugin(game.bytes, "Fallout4.esm");
  fo4::test::ByteWriter middle;
  write_header(middle, {});
  const auto other = fo4::read_plugin(middle.bytes, "Other.esm");
  fo4::test::ByteWriter out;
  write_header(out, "Other.esm");
  write_misc_with_keywords(out, 0x01000801, {0x00000014});
  const auto group = fo4::test::begin_group(out, "REFR", 0);
  const auto record = fo4::test::begin_record(out, "REFR", 0, 0x01000802);
  fo4::test::ByteWriter xlkr;
  xlkr.u32(0x00000014);
  fo4::test::write_subrecord(out, "XLKR", xlkr.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  const auto plugin = fo4::read_plugin(out.bytes, "Mod.esp");
  const std::vector<const fo4::Plugin*> load_order{&master, &other, &plugin};
  const auto findings = fo4::check_load_order(load_order);
  const auto wrong = of_code(findings, fo4::CheckCode::wrong_target_type);
  ASSERT_EQ(wrong.size(), 1u);
  EXPECT_EQ(wrong[0].target, fo4::FormKey::parse("000014:Fallout4.esm"));
  EXPECT_TRUE(wrong[0].message.starts_with("KWDA target 000014:Fallout4.esm is PLYR, expected one of "))
      << wrong[0].message;
  EXPECT_EQ(wrong[0].record, fo4::FormKey::parse("000801:Mod.esp"));
  EXPECT_TRUE(of_code(findings, fo4::CheckCode::unresolved_link).empty());
}
TEST(CheckErrorsGroup1, UnsupportedVmadPropertyKeepsEarlierLinksAndReports) {
  fo4::test::ByteWriter vmad;
  vmad.u16(5);
  vmad.u16(2);
  vmad.u16(1);
  wstring(vmad, "DemoScript");
  vmad.u8(0);
  vmad.u16(2);
  wstring(vmad, "Target");
  vmad.u8(1);
  vmad.u8(1);
  vmad.u16(0);
  vmad.u16(0xFFFF);
  vmad.u32(0x00000900);
  wstring(vmad, "Anything");
  vmad.u8(6);
  vmad.u8(1);
  vmad.u32(1);
  fo4::test::ByteWriter out;
  write_header(out, {});
  write_empty_record(out, "KYWD", 0x000800);
  const auto group = fo4::test::begin_group(out, "ACTI", 0);
  const auto record = fo4::test::begin_record(out, "ACTI", 0, 0x000801);
  fo4::test::write_subrecord(out, "VMAD", vmad.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  const auto plugin = fo4::read_plugin(out.bytes, "Scripted.esp");
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = fo4::check_load_order(load_order);
  const auto unsupported = of_code(findings, fo4::CheckCode::unsupported_vmad_property);
  ASSERT_EQ(unsupported.size(), 1u);
  EXPECT_EQ(unsupported[0].severity, fo4::CheckSeverity::warning);
  EXPECT_EQ(unsupported[0].record, fo4::FormKey::parse("000801:Scripted.esp"));
  const auto unresolved = of_code(findings, fo4::CheckCode::unresolved_link);
  ASSERT_EQ(unresolved.size(), 1u);
  EXPECT_EQ(unresolved[0].target, fo4::FormKey::parse("000900:Scripted.esp"));
}
TEST(CheckErrorsGroup1, LimitTruncationFlagAndCycleSurvival) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  const auto group = fo4::test::begin_group(out, "LVLI", 0);
  for (const auto& [form_id, entry] : {std::pair{0x810u, 0x811u}, {0x811u, 0x810u}}) {
    const auto record = fo4::test::begin_record(out, "LVLI", 0, form_id);
    fo4::test::ByteWriter lvlo;
    lvlo.u16(1);
    lvlo.u16(0);
    lvlo.u32(entry);
    lvlo.u16(1);
    lvlo.u8(0);
    lvlo.u8(0);
    fo4::test::write_subrecord(out, "LVLO", lvlo.bytes);
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
  write_misc_with_keywords(out, 0x000801, {0x000803});
  const auto plugin = fo4::read_plugin(out.bytes, "Capped.esp");
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  fo4::CheckOptions limited;
  limited.limit = 1;
  fo4::CheckRunSummary summary;
  const auto findings = fo4::check_load_order(load_order, limited, &summary);
  ASSERT_EQ(findings.size(), 2u);
  EXPECT_EQ(findings[0].code, fo4::CheckCode::circular_leveled_list);
  EXPECT_EQ(findings[1].code, fo4::CheckCode::results_truncated);
  EXPECT_TRUE(summary.truncated);
}
TEST(CheckErrorsGroup1, NewCodeNamesAreStable) {
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::unsupported_vmad_property), "unsupported_vmad_property");
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::results_truncated), "results_truncated");
  EXPECT_EQ(fo4::check_severity_name(fo4::CheckSeverity::warning), "warning");
}
}  // namespace sec_test_check_errors_group1
namespace sec_test_conflict_compare {
namespace {
constexpr std::string_view k_value_a{"\xAA\xBB\0\0", 4};
constexpr std::string_view k_value_b{"\xCC\xDD\0\0", 4};
constexpr std::string_view k_value_c{"\x11\x22\0\0", 4};
const auto k_data = fo4::Signature::from_string("DATA");
const auto k_edid = fo4::Signature::from_string("EDID");
const auto k_misc = fo4::Signature::from_string("MISC");
struct Sub {
  std::string_view signature;
  std::string_view data;
};
struct Rec {
  std::string_view signature;
  std::uint32_t form_id;
  std::string_view editor_id;
  std::vector<Sub> subs;
  std::uint32_t flags{0};
};
std::vector<std::byte> make_plugin(const std::vector<Rec>& records, bool with_master) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(records.size()));
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (with_master) {
    fo4::test::write_subrecord(out, "MAST", std::string_view{"Master.esm\0", 11});
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  for (const auto& spec : records) {
    const auto group = fo4::test::begin_group(out, spec.signature, 0);
    const auto record = fo4::test::begin_record(out, spec.signature, spec.flags, spec.form_id);
    std::vector<std::byte> edid;
    for (const char ch : spec.editor_id) {
      edid.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    }
    edid.push_back(std::byte{0});
    fo4::test::write_subrecord(out, "EDID", edid);
    for (const auto& sub : spec.subs) {
      fo4::test::write_subrecord(out, sub.signature, sub.data);
    }
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
fo4::Plugin base_plugin(std::vector<Rec> records) {
  return fo4::read_plugin(make_plugin(records, false), "Master.esm");
}
fo4::Plugin override_plugin(std::string_view name, std::vector<Rec> records) {
  return fo4::read_plugin(make_plugin(records, true), name);
}
Rec misc(std::uint32_t form_id, std::string_view editor_id, std::vector<Sub> subs) {
  return Rec{"MISC", form_id, editor_id, std::move(subs), 0};
}
fo4::FormKey master_key() { return fo4::FormKey::parse("000800:Master.esm"); }
fo4::FormKey second_key() { return fo4::FormKey::parse("000801:Master.esm"); }
fo4::FormKey quest_key() { return fo4::FormKey::parse("000900:Master.esm"); }
std::vector<std::string> names(const fo4::FieldValueGroup& group) {
  std::vector<std::string> out;
  for (const auto& plugin : group.plugins) {
    out.push_back(std::string(plugin.filename()));
  }
  return out;
}
fo4::RecordComparison compare(std::span<const fo4::Plugin* const> order,
                              const fo4::FormKey& key,
                              std::span<const fo4::ConflictPriorityRule> rules = {}) {
  const auto graph = fo4::ConflictGraph::build(order);
  return fo4::compare_record_across_plugins(graph, order, key, rules);
}
const fo4::FieldComparison* field_of(const fo4::RecordComparison& comparison,
                                     fo4::Signature signature,
                                     std::size_t ordinal = 0) {
  for (const auto& field : comparison.fields) {
    if (field.signature == signature && field.ordinal == ordinal) return &field;
  }
  return nullptr;
}
}  // namespace
TEST(ConflictCompare, GroupsThePluginsThatAgreePerField) {
  const auto base = base_plugin({misc(0x800, "Thing", {{"DATA", k_value_a}})});
  const auto same = override_plugin("Same.esp", {misc(0x800, "Thing", {{"DATA", k_value_a}})});
  const auto other = override_plugin("Other.esp", {misc(0x800, "Thing", {{"DATA", k_value_b}})});
  const std::vector<const fo4::Plugin*> order{&base, &same, &other};
  const auto result = compare(order, master_key());
  ASSERT_EQ(result.record_groups.size(), 2u);
  EXPECT_EQ(names(result.record_groups[0]), (std::vector<std::string>{"Master.esm", "Same.esp"}));
  EXPECT_EQ(names(result.record_groups[1]), (std::vector<std::string>{"Other.esp"}));
  const auto* edid = field_of(result, k_edid);
  ASSERT_NE(edid, nullptr);
  ASSERT_EQ(edid->groups.size(), 1u);
  EXPECT_EQ(names(edid->groups[0]),
            (std::vector<std::string>{"Master.esm", "Same.esp", "Other.esp"}));
  const auto* data = field_of(result, k_data);
  ASSERT_NE(data, nullptr);
  ASSERT_EQ(data->groups.size(), 2u);
  EXPECT_EQ(names(data->groups[0]), (std::vector<std::string>{"Master.esm", "Same.esp"}));
  EXPECT_EQ(names(data->groups[1]), (std::vector<std::string>{"Other.esp"}));
}
TEST(ConflictCompare, EveryPluginDiffersGetsItsOwnGroup) {
  const auto base = base_plugin({misc(0x800, "Thing", {{"DATA", k_value_a}})});
  const auto second = override_plugin("Second.esp", {misc(0x800, "Thing", {{"DATA", k_value_b}})});
  const auto third = override_plugin("Third.esp", {misc(0x800, "Thing", {{"DATA", k_value_c}})});
  const std::vector<const fo4::Plugin*> order{&base, &second, &third};
  const auto result = compare(order, master_key());
  ASSERT_EQ(result.record_groups.size(), 3u);
  const auto* data = field_of(result, k_data);
  ASSERT_NE(data, nullptr);
  ASSERT_EQ(data->groups.size(), 3u);
  EXPECT_EQ(names(data->groups[0]), (std::vector<std::string>{"Master.esm"}));
  EXPECT_EQ(names(data->groups[1]), (std::vector<std::string>{"Second.esp"}));
  EXPECT_EQ(names(data->groups[2]), (std::vector<std::string>{"Third.esp"}));
}
TEST(ConflictCompare, RepeatedSubrecordsAreComparedPerOrdinal) {
  const auto base =
      base_plugin({misc(0x800, "Thing", {{"DATA", k_value_a}, {"DATA", k_value_b}})});
  const auto patch = override_plugin(
      "Patch.esp", {misc(0x800, "Thing", {{"DATA", k_value_a}, {"DATA", k_value_c}})});
  const std::vector<const fo4::Plugin*> order{&base, &patch};
  const auto result = compare(order, master_key());
  const auto* first = field_of(result, k_data, 0);
  ASSERT_NE(first, nullptr);
  ASSERT_EQ(first->groups.size(), 1u);
  EXPECT_EQ(names(first->groups[0]), (std::vector<std::string>{"Master.esm", "Patch.esp"}));
  const auto* second = field_of(result, k_data, 1);
  ASSERT_NE(second, nullptr);
  ASSERT_EQ(second->groups.size(), 2u);
  EXPECT_EQ(names(second->groups[0]), (std::vector<std::string>{"Master.esm"}));
  EXPECT_EQ(names(second->groups[1]), (std::vector<std::string>{"Patch.esp"}));
}
TEST(ConflictCompare, AnIgnoredFieldDropsOutOfTheFieldRows) {
  const auto base = base_plugin({misc(0x800, "Thing", {{"DATA", k_value_a}})});
  const auto patch = override_plugin("Patch.esp", {misc(0x800, "Thing", {{"DATA", k_value_b}})});
  const std::vector<const fo4::Plugin*> order{&base, &patch};
  const std::vector<fo4::ConflictPriorityRule> rules{{k_misc, k_data, fo4::ConflictPriority::ignore}};
  const auto result = compare(order, master_key(), rules);
  EXPECT_EQ(field_of(result, k_data), nullptr);
  ASSERT_EQ(result.fields.size(), 1u);
  EXPECT_EQ(result.fields[0].signature, k_edid);
  ASSERT_EQ(result.record_groups.size(), 1u);
  EXPECT_EQ(names(result.record_groups[0]), (std::vector<std::string>{"Master.esm", "Patch.esp"}));
}
TEST(ConflictCompare, GroupsListOnlyThePluginsThatCarryTheVersion) {
  const auto base = base_plugin({misc(0x800, "Thing", {{"DATA", k_value_a}})});
  const auto other = override_plugin("Other.esp", {misc(0x800, "Thing", {{"DATA", k_value_b}})});
  const auto partial = override_plugin(
      "Partial.esp", {{"QUST", 0x800, "Thing", {{"DATA", k_value_c}}, 0x4000}});
  const std::vector<const fo4::Plugin*> order{&base, &other, &partial};
  const auto result = compare(order, master_key());
  ASSERT_EQ(result.record_groups.size(), 2u);
  EXPECT_EQ(names(result.record_groups[0]), (std::vector<std::string>{"Master.esm"}));
  EXPECT_EQ(names(result.record_groups[1]), (std::vector<std::string>{"Other.esp"}));
  const auto* data = field_of(result, k_data);
  ASSERT_NE(data, nullptr);
  ASSERT_EQ(data->groups.size(), 2u);
  EXPECT_EQ(names(data->groups[0]), (std::vector<std::string>{"Master.esm"}));
  EXPECT_EQ(names(data->groups[1]), (std::vector<std::string>{"Other.esp"}));
}
TEST(ConflictCompare, AKeyNoPluginCarriesHasNoGroups) {
  const auto base = base_plugin({misc(0x800, "Thing", {{"DATA", k_value_a}})});
  const std::vector<const fo4::Plugin*> order{&base};
  const auto result = compare(order, quest_key());
  EXPECT_EQ(result.key, quest_key());
  EXPECT_TRUE(result.record_groups.empty());
  EXPECT_TRUE(result.fields.empty());
}
TEST(ConflictCompare, ComparesEveryConflictingKeyOfAnOrder) {
  const auto base = base_plugin({misc(0x800, "Thing", {{"DATA", k_value_a}}),
                                 misc(0x801, "Untouched", {{"DATA", k_value_a}})});
  const auto patch = override_plugin("Patch.esp", {misc(0x800, "Thing", {{"DATA", k_value_b}})});
  const std::vector<const fo4::Plugin*> order{&base, &patch};
  const auto graph = fo4::ConflictGraph::build(order);
  const auto result = fo4::compare_conflicts_across_plugins(graph, order);
  ASSERT_EQ(result.size(), 1u);
  EXPECT_EQ(result[0].key, master_key());
  const auto* data = field_of(result[0], k_data);
  ASSERT_NE(data, nullptr);
  ASSERT_EQ(data->groups.size(), 2u);
  EXPECT_EQ(names(data->groups[0]), (std::vector<std::string>{"Master.esm"}));
  EXPECT_EQ(names(data->groups[1]), (std::vector<std::string>{"Patch.esp"}));
  const auto untouched = compare(order, second_key());
  ASSERT_EQ(untouched.record_groups.size(), 1u);
  EXPECT_EQ(names(untouched.record_groups[0]), (std::vector<std::string>{"Master.esm"}));
}
}  // namespace sec_test_conflict_compare
