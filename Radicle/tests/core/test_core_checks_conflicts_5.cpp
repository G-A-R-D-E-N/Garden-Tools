#include "core_test_common.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/diagnostics/crash_log.hpp"
#include "fo4/diagnostics/crash_log_resolve.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/text/encoding.hpp"
#include "env_node_fixture.hpp"
#include "temp_dir.hpp"
#include <cstdio>
#include "fo4/checks/plugin_validation.hpp"
#include "fo4/localization/strings.hpp"
namespace sec_test_crash_log {
namespace {
using namespace fo4::test::envnode;
namespace diag = fo4::diagnostics;
const std::string k_log_full_and_light =
    "Fallout 4 v1.10.163\n"
    "Buffout 4 v1.26.2\n"
    "Mon Jan 01 00:00:00 2024\n"
    "\n"
    "Unhandled exception \"EXCEPTION_ACCESS_VIOLATION\" at 0x7FF700D35930 Fallout4.exe+0D35930\n"
    "\tTried to read memory at 0x0\n"
    "\n"
    "SYSTEM SPECS:\n"
    "\tOS: Test OS\n"
    "\tCPU: Test CPU\n"
    "\n"
    "PROBABLE CALL STACK:\n"
    "\t[0] 0x7FF700D35930 Fallout4.exe+0D35930\n"
    "\t[1] 0x7FF7000056AB ExampleMod.dll+00056AB\n"
    "\t[2] 0x7FFA00001111 KERNELBASE.dll+0001111\n"
    "\t[3] 0x7FF7000099AA (Unknown)\n"
    "\n"
    "REGISTERS:\n"
    "\tRAX 0x0                    (size_t)\n"
    "\tRCX 0x1ECDBF9E6D0          (TESObjectREFR*)\n"
    "\t\tName: \"Test Crate\"\n"
    "\t\tFile: \"Mod.esp\"\n"
    "\t\tFormID: 0x01000801\n"
    "\t\tFlags: 0x00000020\n"
    "\tRDX 0x1ECDBF9E700          (BSFadeNode*)\n"
    "\t\tName: \"Meshes\\Test\\Crate01.nif\"\n"
    "\tRSI 0x7FF700002000         (Foo*)\n"
    "\t\tScript: \"TestQuestScript\"\n"
    "\n"
    "STACK:\n"
    "\t[RSP+0  ] 0x1ECDBF9E6D0 (void*)\n"
    "\t[RSP+8  ] 0x01000802 (uint32)\n"
    "\t[RSP+10 ] 0x7FF700003000 (void*)\n"
    "\t\tName: \"Textures\\Test\\Crate_d.dds\"\n"
    "\t[RSP+18 ] 0x1ECDBF9E800 (TESForm*)\n"
    "\t\tFormID: 0xFE000800\n"
    "\t[RSP+20 ] 0x1ECDBF9E900 (TESForm*)\n"
    "\t\tFormID: 0x03000800\n"
    "\t[RSP+28 ] 0x1ECDBF9EA00 (TESForm*)\n"
    "\t\tFormID: 0x01000999\n"
    "\t[RSP+30 ] 0x1ECDBF9EB00 (TESForm*)\n"
    "\t\tFormID: 0x09000801\n"
    "\n"
    "MODULES:\n"
    "\tFallout4.exe\n"
    "\n"
    "F4SE PLUGINS:\n"
    "\tExampleMod.dll v1.2.3\n"
    "\tBuffout4.dll v1.26.2\n"
    "\n"
    "PLUGINS:\n"
    "\t[00]     Base.esm\n"
    "\t[01]     Mod.esp\n"
    "\t[02]     Other.esp\n"
    "\t[03]     Gone.esp\n"
    "\t[FE:000] Light.esl\n";
const std::string k_log_crlf_light =
    "Fallout 4 v1.11.191\r\n"
    "Buffout 4 NG v1.0.0\r\n"
    "\r\n"
    "Unhandled exception \"EXCEPTION_ACCESS_VIOLATION\" at 0x7FF700D35930 Mod.dll+0000800\r\n"
    "    Tried to write memory at 0x10\r\n"
    "\r\n"
    "PROBABLE CALL STACK:\r\n"
    "    [0] 0x7FF700D35930 Mod.dll+0000800\r\n"
    "\r\n"
    "REGISTERS:\r\n"
    "    RCX 0x1ECDBF9E6D0 (TESObjectREFR*)\r\n"
    "        FormID: 0xFE00A800\r\n"
    "\r\n"
    "PLUGINS:\r\n"
    "    [00] Base.esm\r\n"
    "    [FE:00a] Light.esl\r\n";
const std::string k_log_old_gen =
    "Fallout 4 v1.10.163\n"
    "Buffout 4 v1.26.2\n"
    "\n"
    "Unhandled exception \"EXCEPTION_ACCESS_VIOLATION\" at 0x7FF6A1B2C3D4 Fallout4.exe+0B2C3D4\n"
    "\n"
    "\t[Compatibility]\n"
    "\t\tF4EE: false\n"
    "\n"
    "SYSTEM SPECS:\n"
    "\tOS: Test Windows 10 Pro v10.0.19045\n"
    "\tCPU: TestVendor Test CPU 8-Core Processor\n"
    "\tGPU #1: TestVendor Test GPU A\n"
    "\tGPU #2: TestVendor Test GPU B\n"
    "\tPHYSICAL MEMORY: 12.10 GB/31.93 GB\n"
    "\n"
    "PROBABLE CALL STACK:\n"
    "\t[0] 0x7FF6A1B2C3D4 Fallout4.exe+0B2C3D4\n"
    "\t[1] 0x7FF6A1000100 Fallout4.exe+0000100\n"
    "\n"
    "REGISTERS:\n"
    "\tRAX 0x0                (size_t)\n"
    "\tRCX 0x1F2E3D4C5B0      (TESObjectREFR*)\n"
    "\t\tFlags: 0x00000408\n"
    "\t\tName: \"Workbench\"\n"
    "\t\tFormID: 0x0100F99C\n"
    "\t\tFormType: Reference (61)\n"
    "\t\tRTTIName: TESObjectREFR\n"
    "\t\tFile: \"SampleMod.esp\"\n"
    "\t\tModified by: SampleMod.esp -> SamplePatch.esp\n"
    "\t\tParent Cell:\n"
    "\t\t\tFlags: 0x00040009\n"
    "\t\t\tName: \"Sample Cell\"\n"
    "\t\t\tFormID: 0x0100A001\n"
    "\t\t\tFile: \"SampleMod.esp\"\n"
    "\t\tObject Reference:\n"
    "\t\t\tFile: \"SampleMod.esp\"\n"
    "\t\t\tFormID: 0x0100B002\n"
    "\t\t\tFormType: Furniture (40)\n"
    "\tRDX 0x1F2E3D4C600      (BSFadeNode*)\n"
    "\t\tName: \"Meshes\\Sample\\Workbench.nif\"\n"
    "\t\tRTTIName: BSFadeNode\n"
    "\n"
    "STACK:\n"
    "\t[RSP+0  ] 0x1F2E3D4C5B0      (TESObjectREFR*)\n"
    "\t\tName: \"Workbench\"\n"
    "\t\tFormID: 0x0100F99C\n"
    "\t\tFile: \"SampleMod.esp\"\n"
    "\t[RSP+8  ] 0x10                 (size_t)\n"
    "\n"
    "MODULES:\n"
    "\tXINPUT1_3.dll          0x000000400000\n"
    "\tFallout4.exe           0x7FF6A1000000\n"
    "\td3d11.dll              0x7FFB00000000\n"
    "\n"
    "F4SE PLUGINS:\n"
    "\tBuffout4.dll v1.26.2\n"
    "\tSampleTool.dll v1\n"
    "\n"
    "PLUGINS:\n"
    "\t[00]     Base.esm\n"
    "\t[01]     SampleMod.esp\n"
    "\t[02]     SamplePatch.esp\n"
    "\t[FE:000] SampleLight.esl\n";
const std::string k_log_next_gen =
    "Fallout 4 v1.10.984\n"
    "Buffout 4 NG v1.0.0\n"
    "\n"
    "Unhandled exception \"EXCEPTION_ACCESS_VIOLATION\" at 0x7FFB20001234 d3d11.dll+0001234\n"
    "    Exception Flags: 0x00000000\n"
    "    Tried to read memory at 0x00000018\n"
    "\n"
    "SYSTEM SPECS:\n"
    "    OS: Test Windows 11 v10.0.22631\n"
    "    CPU: TestVendor Test CPU\n"
    "    GPU #1: TestVendor Test GPU\n"
    "    GPU MEMORY: 3.10/8.00 GB\n"
    "    PHYSICAL MEMORY: 20.00 GB/63.90 GB\n"
    "\n"
    "PROBABLE CALL STACK:\n"
    "    [ 0] 0x7FFB20001234 d3d11.dll+0001234\n"
    "    [ 1] 0x7FFB10005678 dxgi.dll+0005678\n"
    "    [ 2] 0x7FF6A1000200 Fallout4.exe+0000200\n"
    "\n"
    "REGISTERS:\n"
    "    RBX 0x2A0B0C0D0E0      (TESObjectREFR*)\n"
    "        Flags: 0x00000000\n"
    "        FormID: 0xFE000801\n"
    "        FormType: Reference (64)\n"
    "        File: \"SampleLight.esl\"\n"
    "        Modified by: SampleLight.esl\n"
    "        Object Reference: \n"
    "            File: \"Caf\xE9 Mod.esp\"\n"
    "            FormID: 0x01000900\n"
    "\n"
    "MODULES:\n"
    "    dxgi.dll           0x7FFB10000000  C:\\Windows\\System32\\dxgi.dll\n"
    "    d3d11.dll          0x7FFB20000000  D:\\Games\\Fallout 4\\d3d11.dll\n"
    "    f4se_1_10_984.dll  0x7FFB30000000\n"
    "\n"
    "F4SE PLUGINS:\n"
    "    Buffout4.dll v1.0.0\n"
    "\n"
    "PLUGINS:\n"
    "    [00]     Base.esm\n"
    "    [01]     Caf\xE9 Mod.esp\n"
    "    [FE:000] SampleLight.esl\n";
fo4::env::Environment make_environment(const std::vector<std::string>& order) {
  std::vector<fo4::Plugin> plugins;
  for (const auto& name : order) {
    std::vector<std::string> masters;
    std::vector<Node> records;
    if (name == "Base.esm") {
      records = {rec("MISC", 0x800, {{"EDID", zstring("BaseThing")}})};
    } else if (name == "Mod.esp") {
      records = {rec("MISC", 0x801, {{"EDID", zstring("TestCrate")}}),
                 rec("MISC", 0x802, {{"EDID", zstring("Gone")}}, fo4::RecordFlags::deleted)};
    } else if (name == "Other.esp") {
      masters = {"Mod.esp"};
      records = {rec("MISC", 0x801, {{"EDID", zstring("TestCrate")}})};
    } else if (name == "Light.esl") {
      records = {rec("MISC", 0x800, {{"EDID", zstring("LightThing")}})};
    } else if (name == "Legacy.esm") {
      records = {rec("MISC", 0x800, {{"EDID", zstring("Caf\xE9Thing")}})};
    } else {
      records = {rec("MISC", 0x800, {{"EDID", zstring("Thing")}})};
    }
    plugins.push_back(fo4::read_plugin(make_plugin(masters, {top("MISC", std::move(records))}), name));
  }
  return fo4::env::Environment::from_plugins(std::move(plugins));
}
const diag::ResolvedFormId* find_form_id(const diag::CrashAnalysis& analysis, std::uint32_t raw) {
  for (const auto& row : analysis.form_ids) {
    if (row.raw == raw) return &row;
  }
  return nullptr;
}
std::size_t count_findings(const diag::CrashAnalysis& analysis, std::string_view key) {
  return static_cast<std::size_t>(std::ranges::count_if(analysis.findings, [&](const auto& f) { return f.heuristic == key; }));
}
std::vector<std::string> signature_keys(const std::string& text) {
  const auto env = make_environment({"Base.esm"});
  const auto analysis = diag::analyze_crash_log(diag::parse_crash_log(text), env, nullptr);
  std::vector<std::string> keys;
  for (const auto& hit : analysis.signatures) keys.push_back(hit.heuristic);
  return keys;
}
bool has_key(const std::vector<std::string>& keys, std::string_view key) { return std::ranges::find(keys, key) != keys.end(); }
std::string crash_in(std::string_view module) {
  return "Unhandled exception \"EXCEPTION_ACCESS_VIOLATION\" at 0x7FF700001000 " + std::string(module) + "+0001000\n"
         "PLUGINS:\n\t[00] Base.esm\n";
}
}  // namespace
TEST(CrashLogParse, ReadsHeaderExceptionStackAndLists) {
  const auto log = diag::parse_crash_log(k_log_full_and_light);
  EXPECT_TRUE(log.recognized);
  EXPECT_EQ(log.game_version, "1.10.163");
  EXPECT_EQ(log.logger, "Buffout 4");
  EXPECT_EQ(log.logger_version, "1.26.2");
  EXPECT_EQ(log.exception, "EXCEPTION_ACCESS_VIOLATION");
  EXPECT_EQ(log.crash_address, "0x7FF700D35930");
  EXPECT_EQ(log.crash_module, "Fallout4.exe");
  EXPECT_EQ(log.crash_offset, "0D35930");
  EXPECT_EQ(log.access_detail, "Tried to read memory at 0x0");
  ASSERT_EQ(log.call_stack.size(), 4u);
  EXPECT_EQ(log.call_stack[1].module, "ExampleMod.dll");
  EXPECT_EQ(log.call_stack[1].offset, "00056AB");
  EXPECT_TRUE(log.call_stack[3].module.empty());
  ASSERT_EQ(log.plugins.size(), 5u);
  EXPECT_EQ(log.plugins[1].slot, "01");
  EXPECT_FALSE(log.plugins[1].light);
  EXPECT_EQ(log.plugins[4].slot, "FE:000");
  EXPECT_TRUE(log.plugins[4].light);
  EXPECT_EQ(log.plugins[4].name, "Light.esl");
  ASSERT_EQ(log.f4se_plugins.size(), 2u);
  EXPECT_EQ(log.f4se_plugins[0].name, "ExampleMod.dll");
  EXPECT_EQ(log.f4se_plugins[0].version, "v1.2.3");
}
TEST(CrashLogParse, AttachesLabelRowsToTheirObject) {
  const auto log = diag::parse_crash_log(k_log_full_and_light);
  ASSERT_GE(log.objects.size(), 4u);
  const auto& crate = log.objects[0];
  EXPECT_EQ(crate.location, "RCX");
  EXPECT_EQ(crate.type_name, "TESObjectREFR*");
  EXPECT_EQ(crate.name, "Test Crate");
  EXPECT_EQ(crate.file, "Mod.esp");
  EXPECT_EQ(crate.flags, "0x00000020");
  ASSERT_TRUE(crate.form_id.has_value());
  EXPECT_EQ(*crate.form_id, 0x01000801u);
  EXPECT_TRUE(crate.form_id_labelled);
  EXPECT_EQ(log.objects[1].paths, std::vector<std::string>{"Meshes\\Test\\Crate01.nif"});
  EXPECT_EQ(log.objects[2].scripts, std::vector<std::string>{"TestQuestScript"});
  ASSERT_TRUE(log.objects[3].form_id.has_value());
  EXPECT_EQ(*log.objects[3].form_id, 0x01000802u);
  EXPECT_FALSE(log.objects[3].form_id_labelled);
}
TEST(CrashLogParse, ReadsCrlfLogWithLightSlotAndNgHeader) {
  const auto log = diag::parse_crash_log(k_log_crlf_light);
  EXPECT_TRUE(log.recognized);
  EXPECT_EQ(log.game_version, "1.11.191");
  EXPECT_EQ(log.logger, "Buffout 4 NG");
  EXPECT_EQ(log.crash_module, "Mod.dll");
  EXPECT_EQ(log.access_detail, "Tried to write memory at 0x10");
  ASSERT_EQ(log.plugins.size(), 2u);
  EXPECT_EQ(log.plugins[1].slot, "FE:00A");
  EXPECT_EQ(log.plugins[1].index, 0x00Au);
  ASSERT_EQ(log.objects.size(), 1u);
  EXPECT_EQ(*log.objects[0].form_id, 0xFE00A800u);
}
TEST(CrashLogParse, MalformedLogIsNotRecognisedAndDoesNotThrow) {
  for (const std::string& text : {std::string{}, std::string("not a crash log\nsome: value\n\xFF\xFE binary \0 junk", 40),
                                 std::string("PLUGINS:\n[zz] Broken.esp\n[FE:xyz] Bad.esl\n[1FF] TooBig.esp\n")}) {
    diag::CrashLog log;
    ASSERT_NO_THROW(log = diag::parse_crash_log(text));
    EXPECT_FALSE(log.recognized);
    EXPECT_TRUE(log.plugins.empty());
    EXPECT_FALSE(log.warnings.empty());
  }
}
TEST(CrashLogParse, TruncatedLogKeepsTheExceptionAndWarnsAboutPlugins) {
  const auto log = diag::parse_crash_log("Unhandled exception \"EXCEPTION_STACK_OVERFLOW\" at 0x7FF700D35930 Fallout4.exe+0D35930\n");
  EXPECT_TRUE(log.recognized);
  EXPECT_EQ(log.exception, "EXCEPTION_STACK_OVERFLOW");
  ASSERT_EQ(log.warnings.size(), 1u);
  EXPECT_NE(log.warnings[0].find("PLUGINS"), std::string::npos);
}
TEST(CrashLogParse, MapsFullAndLightFormIdsThroughTheLogPluginList) {
  const auto log = diag::parse_crash_log(k_log_full_and_light);
  const auto full = diag::resolve_log_form_id(log, 0x01000801u);
  ASSERT_TRUE(full.has_value());
  EXPECT_EQ(full->plugin, "Mod.esp");
  EXPECT_EQ(full->local, 0x000801u);
  EXPECT_FALSE(full->light);
  const auto light = diag::resolve_log_form_id(log, 0xFE000800u);
  ASSERT_TRUE(light.has_value());
  EXPECT_EQ(light->plugin, "Light.esl");
  EXPECT_EQ(light->local, 0x800u);
  EXPECT_TRUE(light->light);
  EXPECT_FALSE(diag::resolve_log_form_id(log, 0xFE001800u).has_value());
  EXPECT_FALSE(diag::resolve_log_form_id(log, 0x09000801u).has_value());
  EXPECT_FALSE(diag::resolve_log_form_id(log, 0xFF000001u).has_value());
  EXPECT_FALSE(diag::resolve_log_form_id(log, 0u).has_value());
}
TEST(CrashLogResolve, ResolvesFormIdsAgainstTheLoadedEnvironment) {
  const auto env = make_environment({"Base.esm", "Mod.esp", "Other.esp", "Light.esl", "New.esp"});
  const auto analysis = diag::analyze_crash_log(diag::parse_crash_log(k_log_full_and_light), env, nullptr);
  const auto* crate = find_form_id(analysis, 0x01000801u);
  ASSERT_NE(crate, nullptr);
  EXPECT_EQ(crate->status, diag::FormIdStatus::resolved);
  EXPECT_EQ(crate->form_key, "000801:Mod.esp");
  EXPECT_EQ(crate->signature, "MISC");
  EXPECT_EQ(crate->editor_id, "TestCrate");
  EXPECT_EQ(crate->winner_plugin, "Other.esp");
  EXPECT_EQ(crate->override_count, 1u);
  EXPECT_TRUE(crate->labelled);
  const auto* gone = find_form_id(analysis, 0x01000802u);
  ASSERT_NE(gone, nullptr);
  EXPECT_TRUE(gone->deleted);
  EXPECT_FALSE(gone->labelled);
  const auto* light = find_form_id(analysis, 0xFE000800u);
  ASSERT_NE(light, nullptr);
  EXPECT_EQ(light->status, diag::FormIdStatus::resolved);
  EXPECT_EQ(light->editor_id, "LightThing");
  ASSERT_NE(find_form_id(analysis, 0x03000800u), nullptr);
  EXPECT_EQ(find_form_id(analysis, 0x03000800u)->status, diag::FormIdStatus::plugin_not_loaded);
  ASSERT_NE(find_form_id(analysis, 0x01000999u), nullptr);
  EXPECT_EQ(find_form_id(analysis, 0x01000999u)->status, diag::FormIdStatus::record_missing);
  ASSERT_NE(find_form_id(analysis, 0x09000801u), nullptr);
  EXPECT_EQ(find_form_id(analysis, 0x09000801u)->status, diag::FormIdStatus::slot_not_in_log);
}
TEST(CrashLogResolve, DropsUnlabelledValuesThatDoNotResolve) {
  const auto env = make_environment({"Base.esm"});
  const auto log = diag::parse_crash_log(
      "PLUGINS:\n\t[00] Base.esm\nSTACK:\n\t[RSP+0 ] 0x00000805 (uint32)\n\t[RSP+8 ] 0x00000800 (uint32)\n");
  const auto analysis = diag::analyze_crash_log(log, env, nullptr);
  ASSERT_EQ(analysis.form_ids.size(), 1u);
  EXPECT_EQ(analysis.form_ids[0].raw, 0x800u);
  EXPECT_EQ(analysis.form_ids[0].editor_id, "BaseThing");
}
TEST(CrashLogResolve, ComparesPluginListsAndFlagsMissingOnes) {
  const auto env = make_environment({"Base.esm", "Mod.esp", "Other.esp", "Light.esl", "New.esp"});
  const auto analysis = diag::analyze_crash_log(diag::parse_crash_log(k_log_full_and_light), env, nullptr);
  EXPECT_EQ(analysis.plugins.missing_now, std::vector<std::string>{"Gone.esp"});
  EXPECT_EQ(analysis.plugins.added_since, std::vector<std::string>{"New.esp"});
  EXPECT_TRUE(analysis.plugins.reordered.empty());
  const auto moved_env = make_environment({"Base.esm", "Mod.esp", "Light.esl", "Other.esp"});
  const auto moved = diag::analyze_crash_log(diag::parse_crash_log(k_log_full_and_light), moved_env, nullptr);
  EXPECT_FALSE(moved.plugins.reordered.empty());
  EXPECT_EQ(count_findings(moved, "load_order_changed"), 1u);
}
TEST(CrashLogResolve, RaisesTheKnownRiskyPatternsFromTheHeuristicTable) {
  const auto env = make_environment({"Base.esm", "Mod.esp", "Other.esp", "Light.esl", "New.esp"});
  const auto analysis = diag::analyze_crash_log(diag::parse_crash_log(k_log_full_and_light), env, nullptr);
  EXPECT_EQ(count_findings(analysis, "record_plugin_not_loaded"), 1u);
  EXPECT_EQ(count_findings(analysis, "plugin_missing_now"), 1u);
  EXPECT_EQ(count_findings(analysis, "record_missing"), 1u);
  EXPECT_EQ(count_findings(analysis, "record_deleted"), 1u);
  EXPECT_EQ(count_findings(analysis, "slot_not_in_log"), 1u);
  EXPECT_EQ(count_findings(analysis, "f4se_plugin_in_stack"), 1u);
  EXPECT_EQ(count_findings(analysis, "asset_unresolved"), 0u);
  EXPECT_FALSE(analysis.assets_checked);
  for (const auto& finding : analysis.findings) {
    EXPECT_FALSE(finding.title.empty()) << finding.heuristic;
    EXPECT_FALSE(finding.explanation.empty()) << finding.heuristic;
  }
  EXPECT_TRUE(std::ranges::is_sorted(analysis.findings, [](const auto& a, const auto& b) { return a.severity > b.severity; }));
  ASSERT_EQ(analysis.modules.size(), 3u);
  EXPECT_EQ(analysis.modules[0].name, "Fallout4.exe");
  EXPECT_TRUE(analysis.modules[0].crash_module);
  EXPECT_EQ(analysis.modules[0].kind, diag::ModuleKind::game);
  EXPECT_EQ(analysis.modules[1].kind, diag::ModuleKind::f4se_plugin);
  EXPECT_EQ(analysis.modules[2].kind, diag::ModuleKind::system);
}
TEST(CrashLogResolve, HeuristicTableMatchesTheEnum) {
  const auto table = diag::crash_heuristics();
  ASSERT_FALSE(table.empty());
  for (const auto& info : table) {
    EXPECT_EQ(&diag::heuristic_info(info.id), &info);
    EXPECT_FALSE(info.key.empty());
    EXPECT_FALSE(info.explanation.empty());
  }
}
TEST(CrashLogResolve, ChecksDumpPathsAgainstTheAssetResolver) {
  fo4::test::TempDir root("crash_log_assets");
  const auto mesh = root.path / "meshes" / "test" / "crate01.nif";
  std::filesystem::create_directories(mesh.parent_path());
  std::ofstream(mesh, std::ios::binary) << "nif";
  const std::vector<std::filesystem::path> roots{root.path};
  const auto resolver = fo4::archive::AssetResolver::open_roots(roots, {});
  const auto env = make_environment({"Base.esm", "Mod.esp", "Other.esp", "Light.esl"});
  const auto analysis = diag::analyze_crash_log(diag::parse_crash_log(k_log_full_and_light), env, &resolver);
  ASSERT_TRUE(analysis.assets_checked);
  ASSERT_EQ(analysis.assets.size(), 2u);
  EXPECT_EQ(analysis.assets[0].path, "Meshes\\Test\\Crate01.nif");
  EXPECT_EQ(analysis.assets[0].status, diag::AssetStatus::resolved);
  EXPECT_EQ(analysis.assets[1].status, diag::AssetStatus::missing);
  EXPECT_EQ(count_findings(analysis, "asset_unresolved"), 1u);
}
TEST(CrashLogResolve, EmptyResolverLeavesPathsUnchecked) {
  const auto resolver = fo4::archive::AssetResolver::open_roots({}, {});
  const auto env = make_environment({"Base.esm", "Mod.esp", "Other.esp", "Light.esl"});
  const auto analysis = diag::analyze_crash_log(diag::parse_crash_log(k_log_full_and_light), env, &resolver);
  EXPECT_FALSE(analysis.assets_checked);
  for (const auto& asset : analysis.assets) EXPECT_EQ(asset.status, diag::AssetStatus::unchecked);
  EXPECT_EQ(count_findings(analysis, "asset_unresolved"), 0u);
}
TEST(CrashLogRead, ReadsFileAndRefusesOversizeOrMissing) {
  fo4::test::TempDir root("crash_log_read");
  const auto path = root.path / "crash.log";
  std::ofstream(path, std::ios::binary) << "Fallout 4 v1.0\n";
  EXPECT_EQ(diag::read_crash_log_text(path), "Fallout 4 v1.0\n");
  EXPECT_THROW(diag::read_crash_log_text(path, 4), std::runtime_error);
  EXPECT_THROW(diag::read_crash_log_text(root.path / "missing.log"), std::runtime_error);
}
TEST(CrashLogParse, KeepsUnknownDetailLinesOnTheirObjectAndSplitsNestedBlocks) {
  const auto log = diag::parse_crash_log(k_log_old_gen);
  ASSERT_EQ(log.objects.size(), 5u);
  const auto& ref = log.objects[0];
  EXPECT_EQ(ref.location, "RCX");
  EXPECT_EQ(ref.type_name, "TESObjectREFR*");
  EXPECT_EQ(ref.name, "Workbench");
  EXPECT_EQ(ref.file, "SampleMod.esp");
  EXPECT_EQ(ref.flags, "0x00000408");
  ASSERT_TRUE(ref.form_id.has_value());
  EXPECT_EQ(*ref.form_id, 0x0100F99Cu);
  EXPECT_TRUE(ref.form_id_labelled);
  EXPECT_EQ(ref.modified_by, (std::vector<std::string>{"SampleMod.esp", "SamplePatch.esp"}));
  const auto& cell = log.objects[1];
  EXPECT_EQ(cell.location, "RCX > Parent Cell");
  EXPECT_EQ(cell.name, "Sample Cell");
  EXPECT_EQ(cell.file, "SampleMod.esp");
  EXPECT_EQ(*cell.form_id, 0x0100A001u);
  const auto& base = log.objects[2];
  EXPECT_EQ(base.location, "RCX > Object Reference");
  EXPECT_EQ(*base.form_id, 0x0100B002u);
  EXPECT_EQ(log.objects[3].location, "RDX");
  EXPECT_EQ(log.objects[3].paths, std::vector<std::string>{"Meshes\\Sample\\Workbench.nif"});
  EXPECT_EQ(log.objects[4].location, "[RSP+0 ]");
  EXPECT_EQ(log.objects[4].file, "SampleMod.esp");
  EXPECT_EQ(*log.objects[4].form_id, 0x0100F99Cu);
}
TEST(CrashLogParse, ReadsSystemSpecsAndModules) {
  const auto log = diag::parse_crash_log(k_log_old_gen);
  EXPECT_EQ(log.system.os, "Test Windows 10 Pro v10.0.19045");
  EXPECT_EQ(log.system.cpu, "TestVendor Test CPU 8-Core Processor");
  EXPECT_EQ(log.system.gpus, (std::vector<std::string>{"TestVendor Test GPU A", "TestVendor Test GPU B"}));
  EXPECT_EQ(log.system.memory, "12.10 GB/31.93 GB");
  EXPECT_EQ(log.system.entries.size(), 5u);
  ASSERT_EQ(log.modules.size(), 3u);
  EXPECT_EQ(log.modules[0].name, "XINPUT1_3.dll");
  EXPECT_EQ(log.modules[0].base, "0x000000400000");
  EXPECT_TRUE(log.modules[0].path.empty());
  const auto next = diag::parse_crash_log(k_log_next_gen);
  EXPECT_EQ(next.system.memory, "20.00 GB/63.90 GB");
  EXPECT_EQ(next.system.gpus, std::vector<std::string>{"TestVendor Test GPU"});
  ASSERT_EQ(next.modules.size(), 3u);
  EXPECT_EQ(next.modules[1].name, "d3d11.dll");
  EXPECT_EQ(next.modules[1].path, "D:\\Games\\Fallout 4\\d3d11.dll");
  EXPECT_EQ(next.modules[2].name, "f4se_1_10_984.dll");
}
TEST(CrashLogParse, ReadsANextGenLogWithLightSlotsAndAWindows1252PluginName) {
  const auto log = diag::parse_crash_log(k_log_next_gen);
  EXPECT_TRUE(log.recognized);
  EXPECT_EQ(log.logger, "Buffout 4 NG");
  EXPECT_EQ(log.game_version, "1.10.984");
  EXPECT_EQ(log.crash_module, "d3d11.dll");
  ASSERT_EQ(log.call_stack.size(), 3u);
  EXPECT_EQ(log.call_stack[1].module, "dxgi.dll");
  ASSERT_EQ(log.plugins.size(), 3u);
  EXPECT_EQ(log.plugins[1].name, "Caf\xC3\xA9 Mod.esp");
  ASSERT_EQ(log.objects.size(), 2u);
  EXPECT_EQ(log.objects[0].file, "SampleLight.esl");
  EXPECT_EQ(log.objects[0].modified_by, std::vector<std::string>{"SampleLight.esl"});
  EXPECT_EQ(*log.objects[0].form_id, 0xFE000801u);
  EXPECT_EQ(log.objects[1].location, "RBX > Object Reference");
  EXPECT_EQ(log.objects[1].file, "Caf\xC3\xA9 Mod.esp");
  for (const auto& plugin : log.plugins) EXPECT_TRUE(fo4::text::is_valid_utf8(plugin.name));
  for (const auto& object : log.objects) EXPECT_TRUE(fo4::text::is_valid_utf8(object.file));
  const auto mapped = diag::resolve_log_form_id(log, 0x01000900u);
  ASSERT_TRUE(mapped.has_value());
  EXPECT_EQ(mapped->plugin, "Caf\xC3\xA9 Mod.esp");
}
TEST(CrashLogParse, TruncatedOrGarbledLogsNeverThrow) {
  for (const auto* fixture : {&k_log_old_gen, &k_log_next_gen, &k_log_full_and_light}) {
    for (std::size_t cut = 0; cut <= fixture->size(); cut += 7) {
      diag::CrashLog log;
      ASSERT_NO_THROW(log = diag::parse_crash_log(std::string_view(*fixture).substr(0, cut))) << cut;
    }
    std::uint32_t seed = 12345;
    for (int round = 0; round < 50; ++round) {
      std::string garbled = *fixture;
      for (int flips = 0; flips < 40; ++flips) {
        seed = seed * 1664525u + 1013904223u;
        garbled[(seed >> 8u) % garbled.size()] = static_cast<char>(seed >> 24u);
      }
      diag::CrashLog log;
      ASSERT_NO_THROW(log = diag::parse_crash_log(garbled)) << round;
      for (const auto& plugin : log.plugins) EXPECT_TRUE(fo4::text::is_valid_utf8(plugin.name));
      const auto env = make_environment({"Base.esm"});
      ASSERT_NO_THROW((void)diag::analyze_crash_log(log, env, nullptr)) << round;
    }
  }
}
TEST(CrashLogResolve, TellsGraphicsWrappersInTheGameFolderFromSystemModules) {
  const auto env = make_environment({"Base.esm", "SampleLight.esl"});
  const auto analysis = diag::analyze_crash_log(diag::parse_crash_log(k_log_next_gen), env, nullptr);
  ASSERT_GE(analysis.modules.size(), 2u);
  EXPECT_EQ(analysis.modules[0].name, "d3d11.dll");
  EXPECT_EQ(analysis.modules[0].kind, diag::ModuleKind::graphics_wrapper);
  EXPECT_EQ(analysis.modules[1].name, "dxgi.dll");
  EXPECT_EQ(analysis.modules[1].kind, diag::ModuleKind::system);
  ASSERT_FALSE(analysis.signatures.empty());
  const auto d3d = std::ranges::find_if(analysis.signatures, [](const auto& hit) { return hit.heuristic == "d3d11_dxgi"; });
  ASSERT_NE(d3d, analysis.signatures.end());
  EXPECT_NE(d3d->subject.find("outside the Windows folder"), std::string::npos);
  EXPECT_FALSE(has_key(signature_keys(k_log_next_gen), "version_mismatch"));
}
TEST(CrashLogResolve, EmptyLoadOrderGivesOneWarningInsteadOfAFindingPerPlugin) {
  const auto env = fo4::env::Environment::from_plugins({});
  const auto analysis = diag::analyze_crash_log(diag::parse_crash_log(k_log_full_and_light), env, nullptr);
  EXPECT_FALSE(analysis.load_order_loaded);
  EXPECT_EQ(count_findings(analysis, "plugin_missing_now"), 0u);
  EXPECT_EQ(count_findings(analysis, "record_plugin_not_loaded"), 0u);
  EXPECT_TRUE(analysis.plugins.missing_now.empty());
  EXPECT_EQ(std::ranges::count(analysis.log.warnings, std::string("load a load order to resolve plugins and FormIDs")), 1);
}
TEST(CrashLogSignatures, TableMatchesTheEnumAndEveryRuleSaysItIsNotProof) {
  const auto table = diag::crash_signatures();
  ASSERT_EQ(table.size(), 9u);
  for (const auto& info : table) {
    EXPECT_EQ(&diag::signature_info(info.id), &info);
    EXPECT_FALSE(info.key.empty());
    EXPECT_FALSE(info.title.empty());
    EXPECT_NE(info.explanation.find("likely cause"), std::string_view::npos) << info.key;
  }
  EXPECT_TRUE(signature_keys(k_log_full_and_light).empty());
  EXPECT_TRUE(signature_keys(k_log_old_gen).empty());
}
TEST(CrashLogSignatures, StackOverflow) {
  const auto keys = signature_keys("Unhandled exception \"EXCEPTION_STACK_OVERFLOW\" at 0x7FF700001000 Fallout4.exe+0001000\n");
  EXPECT_EQ(keys, std::vector<std::string>{"stack_overflow"});
}
TEST(CrashLogSignatures, GpuDriverModules) {
  for (const auto* module : {"nvwgf2umx.dll", "atidxx64.dll", "amdxx64.dll", "igd10iumd64.dll"}) {
    EXPECT_EQ(signature_keys(crash_in(module)), std::vector<std::string>{"gpu_driver"}) << module;
  }
  const auto in_stack = signature_keys(crash_in("Fallout4.exe") + "PROBABLE CALL STACK:\n\t[0] 0x7FF700001000 nvwgf2umx.dll+0001000\n");
  EXPECT_TRUE(has_key(in_stack, "gpu_driver"));
  EXPECT_TRUE(signature_keys(crash_in("igdummy.exe")).empty());
}
TEST(CrashLogSignatures, XAudio) {
  EXPECT_EQ(signature_keys(crash_in("XAudio2_7.dll")), std::vector<std::string>{"audio_xaudio"});
}
TEST(CrashLogSignatures, D3d11AndDxgi) {
  EXPECT_EQ(signature_keys(crash_in("d3d11.dll")), std::vector<std::string>{"d3d11_dxgi"});
  EXPECT_EQ(signature_keys(crash_in("DXGI.dll")), std::vector<std::string>{"d3d11_dxgi"});
}
TEST(CrashLogSignatures, ArchiveTextureAndPrecombineCode) {
  const auto stack = [](std::string_view frame) {
    return crash_in("Fallout4.exe") + "PROBABLE CALL STACK:\n\t[0] 0x7FF700001000 Fallout4.exe+0001000 " + std::string(frame) + "\n";
  };
  EXPECT_EQ(signature_keys(stack("BSResource::SampleStream")), std::vector<std::string>{"archive_read"});
  EXPECT_EQ(signature_keys(stack("BSArchive")), std::vector<std::string>{"archive_read"});
  EXPECT_EQ(signature_keys(stack("BSTextureStreamer::Sample")), std::vector<std::string>{"texture_streaming"});
  EXPECT_EQ(signature_keys(stack("textures\\sample.dds")), std::vector<std::string>{"texture_streaming"});
  EXPECT_EQ(signature_keys(stack("BSCombinedTriShape")), std::vector<std::string>{"precombines"});
  EXPECT_EQ(signature_keys(crash_in("Fallout4.exe") + "REGISTERS:\n\tRCX 0x1F2E3D4C5B0 (NiTexture*)\n\t\tName: \"x\"\n"),
            std::vector<std::string>{"texture_streaming"});
  EXPECT_EQ(signature_keys(crash_in("Fallout4.exe") + "REGISTERS:\n\tRCX 0x1F2E3D4C5B0 (BSPackedCombinedSample*)\n\t\tName: \"x\"\n"),
            std::vector<std::string>{"precombines"});
}
TEST(CrashLogSignatures, PluginCountOverTheSlotLimit) {
  std::string full = crash_in("Fallout4.exe");
  for (int i = 1; i <= 253; ++i) {
    char row[64];
    std::snprintf(row, sizeof(row), "\t[%02X] P%d.esp\n", i, i);
    full += row;
  }
  EXPECT_TRUE(signature_keys(full).empty());
  EXPECT_EQ(signature_keys(full + "\t[FE] Extra.esp\n"), std::vector<std::string>{"plugin_limit"});
  std::string light = crash_in("Fallout4.exe");
  for (int i = 0; i <= 4096; ++i) {
    char row[64];
    std::snprintf(row, sizeof(row), "\t[FE:%03X] L%d.esl\n", i % 4096, i);
    light += row;
  }
  EXPECT_EQ(signature_keys(light), std::vector<std::string>{"plugin_limit"});
}
TEST(CrashLogSignatures, F4seRuntimeBuiltForAnotherGameVersion) {
  const std::string head = "Fallout 4 v1.10.984\n" + crash_in("Fallout4.exe");
  EXPECT_EQ(signature_keys(head + "MODULES:\n\tf4se_1_10_163.dll 0x7FFB30000000\n"), std::vector<std::string>{"version_mismatch"});
  EXPECT_TRUE(signature_keys(head + "MODULES:\n\tf4se_1_10_984.dll 0x7FFB30000000\n").empty());
  EXPECT_TRUE(signature_keys(crash_in("Fallout4.exe") + "MODULES:\n\tf4se_1_10_163.dll 0x7FFB30000000\n").empty());
}
TEST(CrashLogResolve, RecordTextFromTheLoadOrderComesBackAsValidUtf8) {
  const auto env = make_environment({"Legacy.esm"});
  const auto analysis = diag::analyze_crash_log(
      diag::parse_crash_log("PLUGINS:\n\t[00] Legacy.esm\nREGISTERS:\n\tRCX 0x1ECDBF9E6D0 (TESForm*)\n\t\tFormID: 0x00000800\n"), env,
      nullptr);
  const auto* row = find_form_id(analysis, 0x800u);
  ASSERT_NE(row, nullptr);
  EXPECT_EQ(row->status, diag::FormIdStatus::resolved);
  EXPECT_EQ(row->editor_id, "Caf\xC3\xA9Thing");
  EXPECT_TRUE(fo4::text::is_valid_utf8(row->winner_plugin));
}
}  // namespace sec_test_crash_log
namespace sec_test_check_errors_localized {
namespace {
constexpr std::uint32_t k_localized_flag = 0x80;
void write_header(fo4::test::ByteWriter& out, std::uint32_t flags) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
}
std::vector<std::byte> id_payload(std::uint32_t id) {
  fo4::test::ByteWriter bytes;
  bytes.u32(id);
  return bytes.bytes;
}
void write_misc_full(fo4::test::ByteWriter& out, std::uint32_t form_id,
                     const std::vector<std::byte>& full) {
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  const auto record = fo4::test::begin_record(out, "MISC", 0, form_id);
  fo4::test::write_subrecord(out, "FULL", full);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
fo4::Plugin string_id_plugin(std::uint32_t flags, std::string_view name) {
  fo4::test::ByteWriter out;
  write_header(out, flags);
  write_misc_full(out, 0x000800, id_payload(5));
  write_misc_full(out, 0x000801, id_payload(0));
  write_misc_full(out, 0x000802, id_payload(1));
  return fo4::read_plugin(out.bytes, std::string{name});
}
fo4::Plugin string_id_plugin(std::uint32_t flags) { return string_id_plugin(flags, "Loc.esp"); }
fo4::localization::LocalizationTables sample_tables() {
  fo4::localization::LocalizationTables tables;
  fo4::localization::insert_string(tables.strings, 1, "Sword");
  return tables;
}
std::vector<fo4::CheckFinding> string_id_findings(
    const fo4::Plugin& plugin, const fo4::localization::LocalizationTables* tables) {
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  fo4::CheckOptions options;
  options.localization_tables = tables;
  const auto findings = fo4::check_load_order(load_order, options);
  std::vector<fo4::CheckFinding> out;
  std::copy_if(findings.begin(), findings.end(), std::back_inserter(out),
               [](const fo4::CheckFinding& finding) {
                 return finding.code == fo4::CheckCode::unresolved_string_id;
               });
  return out;
}
}  // namespace
TEST(CheckErrorsLocalized, NullTablesReportNothing) {
  const auto plugin = string_id_plugin(k_localized_flag);
  EXPECT_TRUE(string_id_findings(plugin, nullptr).empty());
}
TEST(CheckErrorsLocalized, UnresolvedStringIdIsAnErrorAndZeroIsEmpty) {
  const auto plugin = string_id_plugin(k_localized_flag);
  const auto tables = sample_tables();
  const auto findings = string_id_findings(plugin, &tables);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000800:Loc.esp"));
  EXPECT_EQ(findings[0].subrecord, fo4::Signature::from_string("FULL"));
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
  EXPECT_EQ(findings[0].message, "FULL string ID 5 is not in the .STRINGS table");
}
TEST(CheckErrorsLocalized, NonLocalizedPluginIgnoresStringIds) {
  const auto plugin = string_id_plugin(0);
  const auto tables = sample_tables();
  EXPECT_TRUE(string_id_findings(plugin, &tables).empty());
}
// Detects: one table set must not be applied to several localized plugins.
TEST(CheckErrorsLocalized, OneTableSetIsNotAppliedToSeveralLocalizedPlugins) {
  const auto first = string_id_plugin(k_localized_flag, "LocA.esp");
  const auto second = string_id_plugin(k_localized_flag, "LocB.esp");
  const auto tables = sample_tables();
  const std::vector<const fo4::Plugin*> load_order{&first, &second};
  fo4::CheckOptions options;
  options.localization_tables = &tables;
  const auto findings = fo4::check_load_order(load_order, options);
  EXPECT_TRUE(std::none_of(findings.begin(), findings.end(), [](const fo4::CheckFinding& finding) {
    return finding.code == fo4::CheckCode::unresolved_string_id;
  }));
}
// Detects: narrowing the scope to one plugin must still run the string-ID check.
TEST(CheckErrorsLocalized, SingleSelectedLocalizedPluginStillChecksStringIds) {
  const auto plugin = string_id_plugin(k_localized_flag);
  const auto tables = sample_tables();
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  fo4::CheckOptions options;
  options.plugins = {plugin.key};
  options.localization_tables = &tables;
  const auto findings = fo4::check_load_order(load_order, options);
  EXPECT_EQ(std::count_if(findings.begin(), findings.end(), [](const fo4::CheckFinding& finding) {
    return finding.code == fo4::CheckCode::unresolved_string_id;
  }), 1);
}
}  // namespace sec_test_check_errors_localized
