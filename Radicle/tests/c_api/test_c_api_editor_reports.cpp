#include "c_api_test_common.hpp"
#include "env_node_fixture.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_maintenance.h"
#include "fo4/core/signature.hpp"
#include "fo4/pex/pex.hpp"
#include "temp_data_dir.hpp"

#include <nlohmann/json.hpp>

#include <set>

namespace {

nlohmann::json report(const char* method, const nlohmann::json& args) {
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_editor_report(nullptr, nullptr, nullptr, method, args.dump().c_str(), &bytes, &size),
            RADICLE_STATUS_OK);
  return nlohmann::json::parse(fo4::capi_test::take_text(bytes, size));
}

std::string refusal(const char* method, const nlohmann::json& args) {
  return report(method, args)["error"].value("code", "");
}

}  // namespace

TEST(CApiEditorReports, PatcherIniRefusalsKeepTheirCodes) {
  EXPECT_EQ(refusal("PatcherIniValidate", {"nope", "x", nullptr}), "PatcherIniFormatMissing");
  EXPECT_EQ(refusal("PatcherIniValidate", {"robco", nullptr, nullptr}), "PatcherIniInputMissing");
  EXPECT_EQ(refusal("PatcherIniPreview", {"robco", "", nullptr}), "NoPluginsLoaded");
  EXPECT_EQ(refusal("PatcherIniAddEntry", {"robco", "", "no"}), "PatcherIniFieldsInvalid");
}

TEST(CApiEditorReports, PatcherIniValidateRepliesWithJsonText) {
  const auto reply = report("PatcherIniValidate", {"spid", "", nullptr});
  const auto body = nlohmann::json::parse(reply.at("result").get<std::string>());
  EXPECT_EQ(body.at("Format"), "spid");
  EXPECT_FALSE(body.at("EnvironmentLoaded").get<bool>());
}

TEST(CApiEditorReports, LootReportNeedsANameAndALoadedPlugin) {
  EXPECT_EQ(refusal("LootCleaningReport", {""}), "PluginMissing");
  EXPECT_EQ(refusal("LootCleaningReport", {"Missing.esp"}), "PluginNotLoaded");
}

TEST(CApiEditorReports, PapyrusLogReportsKeepTheirRefusals) {
  EXPECT_EQ(refusal("AnalyzeLog", {"", ""}), "PapyrusLogMissing");
  EXPECT_EQ(refusal("ScriptShadows", nlohmann::json::array()), "ScriptShadowsFailed");
  const auto reply = report("AnalyzeLog", {"", "[01/01/2026 - 10:00:00AM] error: Cannot call Foo() on a None object"});
  EXPECT_EQ(reply.at("result").at("lines"), 1);
  EXPECT_FALSE(reply.at("result").at("truncated").get<bool>());
}

TEST(CApiEditorReports, PatchRulesRefusalsKeepTheirCodes) {
  EXPECT_EQ(refusal("PatchRulesPreview", {"", "", "", 0}), "InvalidLimit");
  EXPECT_EQ(refusal("PatchRulesPreview", {"", "", "", nullptr}), "RulesMissing");
  EXPECT_EQ(refusal("PatchRulesPreview", {"", "Missing.json", "", nullptr}), "RulesFileUnreadable");
  EXPECT_EQ(refusal("PatchRulesApply", {" ", "{}", ""}), "PatchPluginMissing");
}

TEST(CApiEditorReports, DebugNifVerifyNeedsChecksThatAgreeWithTheCount) {
  const nlohmann::json context{{"resolved", {{"Found", true}, {"Winner", {{"Kind", "loose"}}}}}};
  const auto status = [&](const nlohmann::json& reply) {
    return report("DebugToolVerdict", {"nif.verify", reply, context}).at("result").at("status").get<std::string>();
  };
  const nlohmann::json passing{{{"name", "a"}, {"failure", ""}}};
  EXPECT_EQ(status({{"failed", 0}, {"checks", nlohmann::json::array()}}), "error");
  EXPECT_EQ(status({{"failed", 1}, {"checks", passing}}), "error");
  EXPECT_EQ(status({{"failed", 0}, {"checks", passing}}), "pass");
}

TEST(CApiEditorReports, DebugEnvironmentToolsSkipWithoutLoadedPlugins) {
  for (const auto* tool : {"plugin.validate", "assets.audit", "previs.plan", "previs.dryRunGenerate"}) {
    const auto row = report("DebugToolEnvironment", {tool, {{"plugin", "A.esp"}}}).at("result");
    EXPECT_EQ(row.at("status"), "skip") << tool;
    EXPECT_TRUE(row.at("evidence").empty()) << tool;
  }
}

namespace {

namespace en = fo4::test::envnode;

// Mod.esm has one interior cell with one placed static; Patch.esp overrides that static with a missing mesh.
struct DebugEnvironment {
  fo4::test::TempDataDir dir;
  radicle_env* env{nullptr};

  DebugEnvironment() {
    const auto stat = [](const char* model) {
      return en::top("STAT", {en::rec("STAT", 0x810u, {{"MODL", en::zstring(model)}})});
    };
    const auto children = static_cast<std::int32_t>(fo4::GroupType::cell_children);
    const auto temporary = static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children);
    const auto placed =
        en::rec("REFR", 0x820u, {{"NAME", en::bytes_of({0x810u})}, {"DATA", en::floats({0, 0, 0, 0, 0, 0})}});
    auto interior = en::grp(3u, 2, {en::grp(0u, 3, {
        en::rec("CELL", 0x801u, {{"DATA", {std::byte{1}}}}),
        en::grp(0x801u, children, {en::grp(0x801u, temporary, {placed})})})});
    dir.write("Mod.esm", en::make_plugin({}, {stat("Meshes\\Rock.nif"), en::top("CELL", {std::move(interior)})}), 0);
    dir.write("Patch.esp", en::make_plugin({"Mod.esm"}, {stat("Meshes\\Gone.nif")}), 1);
    const auto master = (dir.path() / "Mod.esm").string();
    const auto patch = (dir.path() / "Patch.esp").string();
    const char* paths[] = {master.c_str(), patch.c_str()};
    EXPECT_EQ(radicle_env_load(paths, 2, &env), RADICLE_STATUS_OK) << radicle_last_error();
  }
  ~DebugEnvironment() { radicle_env_destroy(env); }

  nlohmann::json row(const char* tool, const nlohmann::json& context) const {
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    const auto args = nlohmann::json{tool, context}.dump();
    EXPECT_EQ(radicle_editor_report(env, nullptr, dir.path().string().c_str(), "DebugToolEnvironment", args.c_str(),
                                    &bytes, &size),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    return nlohmann::json::parse(fo4::capi_test::take_text(bytes, size)).at("result");
  }
};

bool mentions(const nlohmann::json& row, const char* text) {
  return row.at("detail").get<std::string>().find(text) != std::string::npos;
}

}  // namespace

TEST(CApiEditorReports, DebugAssetsAuditChecksOverriddenRecords) {
  const DebugEnvironment loaded;
  const nlohmann::json context{{"plugin", "Patch.esp"},
                               {"roots", nlohmann::json::array({loaded.dir.path().string()})},
                               {"archives", nlohmann::json::array()}};
  EXPECT_EQ(loaded.row("assets.audit", context).at("status"), "fail");
}

TEST(CApiEditorReports, DebugEnvironmentRowsSayWhatWasNotChecked) {
  const DebugEnvironment loaded;
  const nlohmann::json cell{{"plugin", "Mod.esm"}, {"cell", "000801:Mod.esm"}};
  EXPECT_EQ(loaded.row("previs.plan", cell).at("status"), "skip");
  EXPECT_TRUE(mentions(loaded.row("previs.dryRunGenerate", cell), "No mesh was read"));
  const auto validated =
      loaded.row("plugin.validate", {{"plugin", "Mod.esm"}, {"unsaved", nlohmann::json::array({"Patch.esp"})}});
  EXPECT_TRUE(mentions(validated, "No Scripts folder"));
  EXPECT_TRUE(mentions(validated, "Patch.esp has unsaved edits"));
}

namespace {

std::vector<std::byte> quest_vmad(std::uint8_t fragment_version) {
  fo4::test::ByteWriter out;
  const auto text = [&out](std::string_view value) {
    out.u16(static_cast<std::uint16_t>(value.size()));
    out.raw(value);
  };
  out.u16(6);
  out.u16(2);
  out.u16(0);
  out.u8(fragment_version);
  out.u16(1);
  text("Frag");
  out.u8(0);
  out.u16(0);
  out.u16(10);
  out.u16(0);
  out.i32(0);
  out.u8(1);
  text("Frag");
  text("Fragment_Stage_0010_Item_00");
  out.u16(0);
  return out.bytes;
}

std::vector<std::byte> empty_fragment_script() {
  fo4::pex::PexFunction function;
  function.name = "Fragment_Stage_0010_Item_00";
  fo4::pex::PexState state;
  state.functions.push_back(function);
  fo4::pex::PexObject object;
  object.name = "Frag";
  object.parentClassName = "Quest";
  object.states.push_back(state);
  fo4::pex::PexFile pex;
  pex.majorVersion = 3;
  pex.minorVersion = 9;
  pex.gameId = 2;
  pex.objects.push_back(object);
  pex.rebuildStringTable();
  const auto bytes = pex.toBytes();
  std::vector<std::byte> out(bytes.size());
  std::memcpy(out.data(), bytes.data(), bytes.size());
  return out;
}

en::Node leveled_list(std::uint32_t id, std::size_t entries, std::uint32_t target) {
  std::vector<en::Sub> subrecords(entries, en::Sub{"LVLO", en::bytes_of({1u, target, 1u})});
  return en::rec("LVLI", id, std::move(subrecords));
}

struct HazardEnvironment {
  fo4::test::TempDataDir dir;
  radicle_env* env{nullptr};

  HazardEnvironment() {
    const auto quest = [](std::uint32_t id, const char* name, std::uint32_t flags, std::uint8_t version) {
      std::vector<en::Sub> subrecords{{"EDID", en::zstring(name)}};
      if (version != 0) subrecords.push_back({"VMAD", quest_vmad(version)});
      subrecords.push_back({"DNAM", en::bytes_of({flags, 0u, 0u})});
      return en::rec("QUST", id, std::move(subrecords));
    };
    const auto location = [](std::uint32_t id, std::uint32_t parent) {
      return en::rec("LCTN", id, {{"PNAM", en::bytes_of({parent})}});
    };
    dir.write("Mod.esm",
              en::make_plugin(
                  {}, {en::top("LVLI", {leveled_list(0x820u, 256, 0u), leveled_list(0x821u, 255, 0u),
                                        leveled_list(0x830u, 1, 0x831u), leveled_list(0x831u, 1, 0x830u)}),
                       en::top("LCTN", {location(0x840u, 0x841u), location(0x841u, 0x840u)}),
                       en::top("QUST", {quest(0x810u, "Startup", 1u, 3), quest(0x811u, "Unlisted", 1u, 0),
                                        quest(0x812u, "OldBlock", 0u, 1), quest(0x813u, "BareName", 0u, 2)})}),
              0);
    dir.write("Scripts/Frag.pex", empty_fragment_script(), 1);
    dir.write("Seq/Mod.seq", en::bytes_of({0x810u}), 2);
    const auto plugin = (dir.path() / "Mod.esm").string();
    const char* paths[] = {plugin.c_str()};
    EXPECT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  }
  ~HazardEnvironment() { radicle_env_destroy(env); }

  nlohmann::json report(const char* method, const nlohmann::json& args) const {
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    EXPECT_EQ(radicle_editor_report(env, nullptr, dir.path().string().c_str(), method, args.dump().c_str(), &bytes,
                                    &size),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    return nlohmann::json::parse(fo4::capi_test::take_text(bytes, size));
  }
};

// One broken record per layout and link rule, beside clean or older-version twins that must stay quiet.
struct RecordHazardEnvironment {
  fo4::test::TempDataDir dir;
  radicle_env* env{nullptr};

  RecordHazardEnvironment() {
    const auto word = [](std::uint32_t value) { return en::bytes_of({value}); };
    const auto light = [](float near_clip) {
      auto data = en::bytes_of({0u, 0u, 0u, 0x400u, 0u, 0u});
      const auto tail = en::floats({near_clip});
      data.insert(data.end(), tail.begin(), tail.end());
      return data;
    };
    const auto head_part = [&](std::uint32_t id, bool tri) {
      std::vector<en::Sub> subrecords{{"PNAM", word(1u)}, {"MODL", en::zstring("Head.nif")}};
      if (tri) {
        subrecords.push_back({"NAM0", word(1u)});
        subrecords.push_back({"NAM1", en::zstring("Head.tri")});
      }
      return en::rec("HDPT", id, std::move(subrecords));
    };
    const auto descriptor = [&](std::uint32_t id, std::uint32_t controls, std::size_t files) {
      std::vector<en::Sub> subrecords{{"CNAM", word(0x1EEF540Au)}};
      for (std::size_t i = 0; i < files; ++i) subrecords.push_back({"ANAM", en::zstring("Shot.xwm")});
      subrecords.push_back({"LNAM", word(controls)});
      return en::rec("SNDR", id, std::move(subrecords));
    };
    const auto package = [&](std::uint32_t id, const char* procedure, std::uint32_t source) {
      std::vector<en::Sub> subrecords{{"PKCU", en::bytes_of({0u, source, 1u})}};
      if (procedure != nullptr) {
        subrecords.push_back({"ANAM", en::zstring("Procedure")});
        subrecords.push_back({"PNAM", en::zstring(procedure)});
      }
      return en::rec("PACK", id, std::move(subrecords));
    };
    const auto quest = [&](std::uint32_t id, const char* event) {
      return en::rec("QUST", id, {{"ALFE", word(fo4::sig(event).packed())}});
    };
    std::vector<std::byte> image_header(252);
    image_header[176] = std::byte{2};

    dir.write("Base.esm",
              en::make_plugin({}, {en::top("SMEN", {en::rec("SMEN", 0x910u, {{"ENAM", word(fo4::sig("KILL").packed())}})}),
                                   en::top("NAVI", {en::rec("NAVI", 0x900u, {{"NVER", word(15u)}})})}),
              0);
    dir.write(
        "Mod.esm",
        en::make_plugin(
            {"Base.esm"},
            {en::top("MISC", {en::rec("MISC", 0x01000810u, {{"DATA", en::bytes_of({0u, 0u, 0u})}}),
                              en::rec("MISC", 0x01000811u, {{"DATA", en::bytes_of({0u, 0u})}})}),
             en::top("TERM", {en::rec("TERM", 0x01000812u, {{"SNAM", std::vector<std::byte>(25)}})}),
             en::top("PROJ", {en::rec("PROJ", 0x01000813u, {{"DATA", {}}, {"NAM2", word(4u)}})}),
             en::top("STAT", {en::rec("STAT", 0x01000814u, {{"MODT", en::bytes_of({4u, 2u, 0u, 0u, 0u, 0u, 0u, 0u})}}),
                              en::rec("STAT", 0x01000815u, {{"MODT", en::bytes_of({4u, 1u, 0u, 0u, 0u, 0u, 0u, 0u})}})}),
             en::top("LIGH", {en::rec("LIGH", 0x01000816u, {{"DATA", light(0.5f)}}),
                              en::rec("LIGH", 0x01000817u, {{"DATA", light(1.0f)}})}),
             en::top("WTHR", {en::rec("WTHR", 0x01000818u), en::rec("WTHR", 0x01000819u, {}, 0, 105)}),
             en::top("EFSH", {en::rec("EFSH", 0x0100081Au, {{"ICON", word(0x41414141u)}})}),
             en::top("NPC_", {en::rec("NPC_", 0x01000820u, {{"PNAM", word(0x01000821u)},
                                                            {"PNAM", word(0x01000822u)},
                                                            {"TPTA", en::bytes_of({0u, 0x01000820u})}}),
                              en::rec("NPC_", 0x01000870u, {{"PKID", word(0x01000872u)}}),
                              en::rec("NPC_", 0x01000871u, {{"PKID", word(0x01000873u)}})}),
             en::top("PACK", {package(0x01000874u, "HoldPosition", 0u), package(0x01000872u, nullptr, 0x01000874u),
                              package(0x01000873u, "Travel", 0u)}),
             en::top("ACTI", {en::rec("ACTI", 0x01000875u, {{"MNAM", word(0u)}})}),
             en::top("CAMS", {en::rec("CAMS", 0x01000876u, {{"MNAM", std::vector<std::byte>(1040)}})}),
             en::top("RACE", {en::rec("RACE", 0x01000877u, {{"MNAM", {}}})}),
             en::top("HDPT", {head_part(0x01000821u, false), head_part(0x01000822u, true)}),
             en::top("QUST", {quest(0x01000824u, "NOPE"), quest(0x01000825u, "KILL")}),
             en::top("SNDR", {descriptor(0x01000830u, 0x800u, 2), descriptor(0x01000831u, 0u, 2),
                              descriptor(0x01000832u, 0x800u, 1)}),
             en::top("KSSM", {en::rec("KSSM", 0x01000840u, {{"DNAM", word(0x01000830u)}}),
                              en::rec("KSSM", 0x01000841u, {{"RNAM", en::bytes_of({0u, 0x01000832u})},
                                                            {"DNAM", word(0x01000831u)}})}),
             en::top("NAVM", {en::rec("NAVM", 0x01000850u, {{"NVNM", en::bytes_of({15u, 1u})}})}),
             en::top("IMAD", {en::rec("IMAD", 0x01000860u,
                                      {{"DNAM", image_header}, {"TNAM", std::vector<std::byte>(20)}})}),
             en::top("NAVI", {en::rec("NAVI", 0x900u, {{"NVER", word(14u)}}),
                              en::rec("NAVI", 0x01000901u, {{"NVER", word(15u)}})})}),
        1);
    const auto base = (dir.path() / "Base.esm").string();
    const auto plugin = (dir.path() / "Mod.esm").string();
    const char* paths[] = {base.c_str(), plugin.c_str()};
    EXPECT_EQ(radicle_env_load(paths, 2, &env), RADICLE_STATUS_OK) << radicle_last_error();
  }
  ~RecordHazardEnvironment() { radicle_env_destroy(env); }
};

}  // namespace

// Catches a layout or link rule that stops firing, fires on the clean twin, or ignores the form version gate.
TEST(CApiEditorReports, RuntimeHazardsCheckRecordLayoutsAndLinks) {
  const RecordHazardEnvironment loaded;
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_editor_report(loaded.env, nullptr, loaded.dir.path().string().c_str(), "RuntimeHazards",
                                  R"(["Mod.esm"])", &bytes, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto reply = nlohmann::json::parse(fo4::capi_test::take_text(bytes, size)).at("result");
  std::set<std::string> found;
  for (const auto& row : reply.at("rows")) {
    found.insert(row.at("code").get<std::string>() + " " + row.at("formKey").get<std::string>());
  }
  EXPECT_EQ(found, (std::set<std::string>{
                       "SUBRECORD_SIZE 000810:Mod.esm", "SUBRECORD_ROWS 000812:Mod.esm",
                       "SUBRECORD_MISSING 000813:Mod.esm", "MODEL_INFO_INVALID 000813:Mod.esm",
                       "MODEL_INFO_INVALID 000814:Mod.esm",
                       "SHADOW_NEAR_CLIP 000816:Mod.esm", "SUBRECORD_MISSING 000818:Mod.esm",
                       "SUBRECORD_ROWS 000818:Mod.esm", "STRING_NOT_TERMINATED 00081A:Mod.esm",
                       "SUBRECORD_MISSING 00081A:Mod.esm", "TEMPLATE_SELF_REFERENCE 000820:Mod.esm",
                       "FACE_PART_NO_TRI 000821:Mod.esm", "ALIAS_EVENT_UNKNOWN 000824:Mod.esm",
                       "SOUND_LOOP_ALTERNATIVES 000840:Mod.esm", "SOUND_LOOPING_TAIL 000841:Mod.esm",
                       "NAVMESH_CRC 000850:Mod.esm", "ARRAY_COUNT_MISMATCH 000860:Mod.esm",
                       "SUBRECORD_MISSING 000860:Mod.esm", "NAVI_SHAPE 000900:Base.esm",
                       "NAVI_SHAPE 000901:Mod.esm", "COMBAT_ONLY_PACKAGE 000870:Mod.esm",
                       "MNAM_UNEXPECTED 000875:Mod.esm", "MNAM_DISTANT_LOD 000876:Mod.esm"}));
}

// Catches an off-by-one in the 255 limit, a lost cycle walk, or a dropped fragment version gate.
TEST(CApiEditorReports, RuntimeHazardsReportOnlyTheUnsafeRecords) {
  const HazardEnvironment loaded;
  const auto reply = loaded.report("RuntimeHazards", nlohmann::json::array({"Mod.esm"})).at("result");
  std::set<std::string> found;
  for (const auto& row : reply.at("rows")) {
    found.insert(row.at("code").get<std::string>() + " " + row.at("formKey").get<std::string>());
  }
  EXPECT_EQ(found, (std::set<std::string>{"LEVELED_LIST_OVER_255 000820:Mod.esm", "LEVELED_LIST_CYCLE 000830:Mod.esm",
                                          "LOCATION_PARENT_CYCLE 000840:Mod.esm",
                                          "SCRIPT_FRAGMENTS_UNREAD 000812:Mod.esm",
                                          "SCRIPT_FRAGMENTS_UNBOUND 000813:Mod.esm"}));
}

// Catches a start-enabled quest passing without its SEQ entry, and an empty fragment read as wired.
TEST(CApiEditorReports, QuestStatusChecksSeqEntriesAndFragmentBodies) {
  const HazardEnvironment loaded;
  const auto listed = loaded.report("QuestStatus", {"Mod.esm", "startup"}).at("result").at("rows");
  ASSERT_EQ(listed.size(), 1u);
  EXPECT_EQ(listed[0].at("start"), "startGameEnabled");
  EXPECT_EQ(listed[0].at("seq"), "listed");
  EXPECT_EQ(listed[0].at("fragments")[0].at("status"), "empty");
  EXPECT_EQ(listed[0].at("issues"), nlohmann::json::array({"FRAGMENT_FUNCTION_EMPTY"}));
  const auto unlisted = loaded.report("QuestStatus", {"Mod.esm", "000811:Mod.esm"}).at("result").at("rows");
  ASSERT_EQ(unlisted.size(), 1u);
  EXPECT_EQ(unlisted[0].at("issues"), nlohmann::json::array({"SEQ_MISSING"}));
  EXPECT_EQ(loaded.report("QuestStatus", {"Mod.esm", "Nope"}).at("error").at("code"), "QuestNotFound");
  EXPECT_EQ(loaded.report("QuestStatus", nlohmann::json::array({"Missing.esp"})).at("error").at("code"), "PluginNotLoaded");
}

// Catches explain losing a followed link or script, or looping forever on a reference cycle.
TEST(CApiEditorReports, ExplainRecordFollowsLinksAndScripts) {
  const HazardEnvironment loaded;
  const auto list = loaded.report("ExplainRecord", {"", "000830:Mod.esm", 4}).at("result");
  std::vector<std::string> references;
  for (const auto& row : list.at("rows")) {
    if (row.at("kind") == "reference") references.push_back(row.at("formKey").get<std::string>());
  }
  EXPECT_EQ(references, (std::vector<std::string>{"000831:Mod.esm", "000830:Mod.esm"}));
  const auto quest = loaded.report("ExplainRecord", {"Mod.esm", "Startup"}).at("result");
  ASSERT_EQ(quest.at("rows").size(), 1u);
  EXPECT_EQ(quest.at("rows")[0].at("kind"), "script");
  EXPECT_EQ(quest.at("rows")[0].at("status"), "loose");
  EXPECT_EQ(loaded.report("ExplainRecord", {"", "NoSuchRecord"}).at("error").at("code"), "RecordNotFound");
  EXPECT_EQ(loaded.report("ExplainRecord", {"", "Startup", 9}).at("error").at("code"), "InvalidDepth");
}

TEST(CApiEditorReports, UnknownReportIsRefused) {
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_editor_report(nullptr, nullptr, nullptr, "Nope", "[]", &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bytes, nullptr);
}
