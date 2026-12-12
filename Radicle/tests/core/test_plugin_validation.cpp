#include "fo4/checks/plugin_validation.hpp"
#include "fo4/plugin/semantic_fields.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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
