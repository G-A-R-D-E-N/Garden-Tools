#include "fo4/checks/plugin_validation.hpp"
#include "fo4/pex/pex.hpp"
#include "fo4/pex_analysis/plugin_script_validation.hpp"
#include "fo4/plugin/vmad_writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using fo4::checks::ValidationFinding;
using fo4::checks::ValidationReport;
using fo4::checks::ValidationSeverity;
using fo4::test::ByteWriter;

struct TempDir {
  std::filesystem::path root;
  TempDir() {
    static std::atomic<unsigned> counter{0};
    root = std::filesystem::temp_directory_path() /
           ("radicle_validate_scripts_" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" +
            std::to_string(counter++));
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root, ec);
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
  }
};

void write_pex(const std::filesystem::path& path,
               const std::string& object_name,
               const std::vector<fo4::pex::PexProperty>& properties,
               const std::string& parent_name = {}) {
  fo4::pex::PexFile file;
  file.majorVersion = 3;
  file.minorVersion = 9;
  file.gameId = 2;
  fo4::pex::PexObject object;
  object.name = object_name;
  object.parentClassName = parent_name;
  object.properties = properties;
  file.objects.push_back(std::move(object));
  file.rebuildStringTable();
  const auto bytes = file.toBytes();
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  ASSERT_TRUE(out.good());
  out.write(reinterpret_cast<const char*>(bytes.data()),
            static_cast<std::streamsize>(bytes.size()));
  ASSERT_TRUE(out.good());
}

fo4::Plugin quest_plugin_with_script(const std::string& script_name,
                                     const std::vector<fo4::VmadProperty>& properties) {
  ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x802);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);

  const auto group = fo4::test::begin_group(out, "QUST", 0);
  const auto rec = fo4::test::begin_record(out, "QUST", 0, 0x00000801u, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"ScriptQuest\0", 12});
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, group);

  auto plugin = fo4::read_plugin(out.bytes, "Scripted.esp");
  const auto key = fo4::FormKey::parse("000801:Scripted.esp");
  EXPECT_EQ(fo4::add_vmad(plugin, key), fo4::VmadStructureMutationStatus::updated);
  EXPECT_EQ(fo4::add_vmad_script(plugin, key, 0, script_name, 0),
            fo4::VmadStructureMutationStatus::updated);
  for (std::size_t index = 0; index < properties.size(); ++index) {
    EXPECT_EQ(fo4::add_vmad_property(plugin, key, 0, index, properties[index]),
              fo4::VmadStructureMutationStatus::updated);
  }
  return plugin;
}

bool has_code(const ValidationReport& report, std::string_view code) {
  return std::any_of(report.findings.begin(), report.findings.end(),
                     [code](const ValidationFinding& finding) { return finding.code == code; });
}

}  // namespace

TEST(PluginScriptValidation, ReportsSkippedWhenNoScriptsDirectorySupplied) {
  const auto plugin = quest_plugin_with_script("MissingScript", {});
  ValidationReport report;
  fo4::pex_analysis::validate_plugin_scripts(plugin, {}, ValidationSeverity::info, report);
  EXPECT_TRUE(has_code(report, "SCRIPT_CHECK_SKIPPED"));
  EXPECT_EQ(report.errors, 0u);
}

TEST(PluginScriptValidation, DetectsMissingPropertyTypeMismatchAndUnboundObject) {
  TempDir dir;
  fo4::pex::PexProperty count_prop;
  count_prop.name = "Count";
  count_prop.type = "Int";
  count_prop.flags = 0x04;
  count_prop.autoVarName = "Count";

  fo4::pex::PexProperty target_prop;
  target_prop.name = "Target";
  target_prop.type = "ObjectReference";
  target_prop.flags = 0x04;
  target_prop.autoVarName = "Target";

  write_pex(dir.root / "DemoScript.pex", "DemoScript", {count_prop, target_prop}, "Quest");

  fo4::VmadProperty wrong_type;
  wrong_type.name = "Count";
  wrong_type.type = 4;
  wrong_type.flags = 1;
  wrong_type.real = 2.0f;

  fo4::VmadProperty missing_prop;
  missing_prop.name = "DoesNotExist";
  missing_prop.type = 3;
  missing_prop.flags = 1;
  missing_prop.integer = 1;

  fo4::VmadProperty unbound_obj;
  unbound_obj.name = "Target";
  unbound_obj.type = 1;
  unbound_obj.flags = 1;
  unbound_obj.object = fo4::RawFormId{0};
  unbound_obj.alias = -1;

  const auto plugin = quest_plugin_with_script("DemoScript", {wrong_type, missing_prop, unbound_obj});
  ValidationReport report;
  fo4::pex_analysis::validate_plugin_scripts(
      plugin, {dir.root}, ValidationSeverity::info, report);

  EXPECT_TRUE(has_code(report, "SCRIPT_PROPERTY_TYPE_MISMATCH"));
  EXPECT_TRUE(has_code(report, "SCRIPT_PROPERTY_MISSING"));
  EXPECT_TRUE(has_code(report, "SCRIPT_PROPERTY_UNBOUND"));
}

TEST(PluginScriptValidation, RejectsScriptNamesAttemptingPathTraversal) {
  TempDir parent;
  const auto root = parent.root / "scripts";
  std::filesystem::create_directories(root);
  write_pex(parent.root / "Outside.pex", "Outside", {}, "Quest");

  for (const auto* bad_name : {"../Outside", "..:Outside", "/Outside", "..\\Outside"}) {
    const auto plugin = quest_plugin_with_script(bad_name, {});
    ValidationReport report;
    fo4::pex_analysis::validate_plugin_scripts(
        plugin, {root}, ValidationSeverity::info, report);
    EXPECT_TRUE(has_code(report, "SCRIPT_UNREADABLE")) << bad_name;
    EXPECT_FALSE(has_code(report, "SCRIPT_OBJECT_MISSING")) << bad_name;
  }
}
