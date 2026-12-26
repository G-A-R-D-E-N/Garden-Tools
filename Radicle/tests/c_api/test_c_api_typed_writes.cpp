#include "c_api_test_common.hpp"
#include "fo4/archive/ba2.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_plugin_ops.h"
#include "fo4/localization/strings.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

namespace {

using json = nlohmann::json;
using fo4::test::ByteWriter;

struct Sub {
  const char* signature;
  std::string data;
};

struct Rec {
  const char* signature;
  std::uint32_t form_id;
  std::vector<Sub> subs;
};

std::string le(std::uint32_t value, int size = 4) {
  std::string out;
  for (int index = 0; index < size; ++index) out.push_back(static_cast<char>(value >> (8 * index)));
  return out;
}

std::string f32(float value) {
  std::string out(sizeof(value), '\0');
  std::memcpy(out.data(), &value, sizeof(value));
  return out;
}

std::string zstr(std::string text) {
  text.push_back('\0');
  return text;
}

std::string condition(float comparison) {
  return le(0) + f32(comparison) + le(0) + le(0) + le(0) + le(0) + le(0) + le(0xFFFFFFFF);
}

std::vector<std::byte> plugin_bytes(const std::vector<std::string>& masters, const std::vector<Rec>& records,
                                    std::uint32_t flags = 0) {
  auto bytes = fo4::test::make_tes4_plugin(flags, 1.0f, masters);
  for (std::size_t at = 0; at < records.size();) {
    const std::string_view type = records[at].signature;
    ByteWriter out;
    const auto group = fo4::test::begin_group(out, type, 0);
    for (; at < records.size() && records[at].signature == type; ++at) {
      const auto record = fo4::test::begin_record(out, type, 0, records[at].form_id);
      for (const auto& sub : records[at].subs) fo4::test::write_subrecord(out, sub.signature, sub.data);
      fo4::test::end_record(out, record);
    }
    fo4::test::end_group(out, group);
    bytes.insert(bytes.end(), out.bytes.begin(), out.bytes.end());
  }
  return bytes;
}

std::filesystem::path test_root() {
  const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
  const auto root = std::filesystem::temp_directory_path() / (std::string("radicle_typed_writes_") + info->name());
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root);
  return root;
}

radicle_env* load_env(const std::vector<std::filesystem::path>& files) {
  std::vector<std::string> names;
  for (const auto& file : files) names.push_back(file.string());
  std::vector<const char*> paths;
  for (const auto& name : names) paths.push_back(name.c_str());
  radicle_env* env = nullptr;
  EXPECT_EQ(radicle_env_load(paths.data(), paths.size(), &env), RADICLE_STATUS_OK);
  return env;
}

std::vector<Rec> typed_records() {
  const auto edid = [](const char* name) { return Sub{"EDID", zstr(name)}; };
  const auto list_entry = le(1, 2) + le(0, 2) + le(0x801) + le(1, 2) + le(0, 2);
  const auto owned_by_base_faction = le(0x800) + le(1) + f32(1.0f);
  return {
      {"LVLI", 0x01000800, {edid("List"), {"LVLD", le(0, 1)}, {"LVLM", le(0, 1)}, {"LVLF", le(0, 1)},
                            {"LLCT", le(1, 1)}, {"LVLO", list_entry}, {"COED", owned_by_base_faction}}},
      {"NPC_", 0x01000801, {edid("Npc"), {"ACBS", std::string(20, '\0')}}},
      {"MGEF", 0x01000802, {edid("Effect")}},
      {"SPEL", 0x01000803, {edid("Spell"), {"SPIT", std::string(36, '\0')}, {"EFID", le(0x01000802)},
                            {"EFIT", f32(1.0f) + le(0) + le(0)}}},
      {"FACT", 0x01000804, {edid("Faction"), {"DATA", le(0)}}},
      {"MESG", 0x01000805, {edid("Message"), {"DESC", zstr("Body")}, {"DNAM", le(0)}}},
      {"TERM", 0x01000806, {edid("Terminal"), {"BSIZ", le(1)}, {"BTXT", zstr("Old")}, {"CTDA", condition(2.0f)},
                            {"ISIZ", le(1)}, {"ITXT", zstr("Item")}, {"ANAM", le(0, 1)}, {"ITID", le(1, 2)},
                            {"CTDA", condition(3.0f)}}},
  };
}

class TypedWrites : public ::testing::Test {
 protected:
  void SetUp() override {
    root_ = test_root();
    const std::string flat(6, '\0');
    const auto base = root_ / "Base.esp";
    const auto extra = root_ / "Extra.esp";
    const auto typed = root_ / "Typed.esp";
    fo4::capi_test::write_bytes_file(
        base.string(), plugin_bytes({}, {{"FACT", 0x800, {{"EDID", zstr("BaseFaction")}, {"DATA", le(0)}}},
                                         {"MISC", 0x801, {{"EDID", zstr("BaseItem")}}}}));
    fo4::capi_test::write_bytes_file(
        extra.string(),
        plugin_bytes({}, {{"MISC", 0x800, {{"EDID", zstr("ExtraItem")}}},
                          {"IDLE", 0x810, {{"EDID", zstr("IdleA")}, {"ANAM", le(0) + le(0)}, {"DATA", flat}}},
                          {"IDLE", 0x811, {{"EDID", zstr("IdleB")}, {"ANAM", le(0) + le(0x810)}, {"DATA", flat}}}}));
    fo4::capi_test::write_bytes_file(typed.string(), plugin_bytes({"Base.esp"}, typed_records()));
    env_ = load_env({base, extra, typed});
    ASSERT_EQ(radicle_plugin_read_file(typed.string().c_str(), &plugin_), RADICLE_STATUS_OK);
  }

  void TearDown() override {
    radicle_plugin_destroy(plugin_);
    radicle_env_destroy(env_);
    std::error_code ignored;
    std::filesystem::remove_all(root_, ignored);
  }

  void apply(const char* method, const json& args) {
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    const auto text = json{{"method", method}, {"args", args}}.dump();
    ASSERT_EQ(radicle_plugin_typed_edit_json(plugin_, env_, text.c_str(), &bytes, &size), RADICLE_STATUS_OK);
    const auto reply = json::parse(fo4::capi_test::take_text(bytes, size), nullptr, false);
    ASSERT_TRUE(reply.contains("result")) << method << ": " << reply.dump();
    EXPECT_EQ(reply.at("changed"), true) << method;
  }

  std::vector<std::string> masters() {
    char** names = nullptr;
    std::size_t count = 0;
    EXPECT_EQ(radicle_plugin_masters(plugin_, &names, &count), RADICLE_STATUS_OK);
    std::vector<std::string> out(names, names + count);
    radicle_free_string_array(names, count);
    return out;
  }

  std::string saved() {
    const auto path = root_ / "Saved.esp";
    EXPECT_EQ(radicle_plugin_write_file(plugin_, path.string().c_str()), RADICLE_STATUS_OK);
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  }

  std::filesystem::path root_;
  radicle_env* env_{nullptr};
  radicle_plugin* plugin_{nullptr};
};

const std::vector<std::string> k_both_masters{"Base.esp", "Extra.esp"};

TEST_F(TypedWrites, AddsAMasterToAPluginWithOwnedEntries) {
  apply("AddMaster", json::array({"Extra.esp"}));
  EXPECT_EQ(masters(), k_both_masters);
}

TEST_F(TypedWrites, LinkingANewMasterRetypesOwnedEntries) {
  const json entry = {{"level", 1}, {"item", "000800:Extra.esp"}, {"count", 1}, {"chanceNone", 0}};
  apply("EditLeveledListEntry", {"Typed.esp", "000800:Typed.esp", "add", 0, entry});
  EXPECT_EQ(masters(), k_both_masters);
}

TEST_F(TypedWrites, MovesAnIdleUnderAnAddedMaster) {
  apply("MoveIdle", {"Typed.esp", "000810:Extra.esp", "000811:Extra.esp", ""});
  EXPECT_EQ(masters(), k_both_masters);
  const auto bytes = saved();
  EXPECT_NE(bytes.find("IdleA"), std::string::npos);
  EXPECT_NE(bytes.find("IdleB"), std::string::npos);
}

TEST_F(TypedWrites, WritesNpcAndFactionEntries) {
  apply("EditNpcEntries", {"Typed.esp", "000801:Typed.esp", "factions", "add", nullptr,
                           {{"faction", "000800:Base.esp"}, {"rank", 1}}});
  apply("EditFactionEntries", {"Typed.esp", "000804:Typed.esp", "relations", "add", nullptr,
                               {{"faction", "000800:Base.esp"}, {"modifier", 5}, {"reaction", "ally"}}});
  apply("EditFactionEntries", {"Typed.esp", "000804:Typed.esp", "ranks", "add", nullptr,
                               {{"number", 0}, {"maleTitle", "Se\xC3\xB1or"}}});
  EXPECT_NE(saved().find("Se\xF1or"), std::string::npos);
}

TEST_F(TypedWrites, WritesMagicEffects) {
  apply("SetMagicEffect", {"Typed.esp", "000803:Typed.esp", 0, "000802:Typed.esp", 7.5, 2, 3});
  apply("AddMagicEffect", {"Typed.esp", "000803:Typed.esp", "000802:Typed.esp", 9.5, 4, 5});
  const auto bytes = saved();
  EXPECT_NE(bytes.find(f32(7.5f) + le(2) + le(3)), std::string::npos);
  EXPECT_NE(bytes.find(f32(9.5f) + le(4) + le(5)), std::string::npos);
}

TEST_F(TypedWrites, WritesMessageButtonsAsWindows1252) {
  apply("SetMessageButtons", {"Typed.esp", "000805:Typed.esp", json::array({"Caf\xC3\xA9"})});
  EXPECT_NE(saved().find(zstr("Caf\xE9")), std::string::npos);
}

TEST_F(TypedWrites, TerminalEditKeepsConditions) {
  const json entries = {
      {"header", "Caf\xC3\xA9"},
      {"body", json::array({{{"text", "New"}, {"from", 0}}})},
      {"items", json::array({{{"text", "Item"}, {"type", 0}, {"id", 1}, {"from", 0}}})}};
  apply("SetTerminalEntries", {"Typed.esp", "000806:Typed.esp", entries});
  const auto bytes = saved();
  EXPECT_NE(bytes.find(zstr("Caf\xE9")), std::string::npos);
  EXPECT_NE(bytes.find(condition(2.0f)), std::string::npos);
  EXPECT_NE(bytes.find(condition(3.0f)), std::string::npos);
}

class LocalizedTerminal : public ::testing::Test {
 protected:
  void SetUp() override {
    root_ = test_root();
    mod_ = root_ / "Mod";
    std::filesystem::create_directories(mod_);
    std::filesystem::create_directories(root_ / "Strings");
    fo4::capi_test::write_bytes_file((root_ / "Base.esp").string(), plugin_bytes({}, {}));
    const auto terminal = plugin_bytes(
        {}, {{"TERM", 0x800, {{"EDID", zstr("Terminal")}, {"NAM0", le(1)}, {"WNAM", le(2)}}}}, 0x80);
    fo4::capi_test::write_bytes_file((mod_ / "Loc.esp").string(), terminal);
  }

  void TearDown() override {
    std::error_code ignored;
    std::filesystem::remove_all(root_, ignored);
  }

  static fo4::localization::LocalizedStringTable strings() {
    const auto bytes = [](std::string_view text) {
      const auto raw = std::as_bytes(std::span(text));
      return std::vector<std::byte>(raw.begin(), raw.end());
    };
    return {fo4::localization::StringTableKind::strings, {{1, bytes("Header")}, {2, bytes("Welcome")}}};
  }

  void write_archive() {
    fo4::archive::Ba2GeneralEntry entry;
    entry.path = "Strings\\Loc_en.STRINGS";
    entry.chunks.push_back(fo4::archive::make_stored_ba2_chunk(fo4::localization::write_string_table(strings())));
    fo4::archive::Ba2GeneralArchive archive;
    archive.entries.push_back(std::move(entry));
    fo4::archive::write_ba2_general_file(archive, mod_ / "Loc - Main.ba2");
  }

  static void expect_texts(radicle_env* env, radicle_env* base_env, const json& request) {
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    const auto text = request.dump();
    ASSERT_EQ(radicle_env_typed_read_json(env, base_env, text.c_str(), &bytes, &size), RADICLE_STATUS_OK);
    const auto reply = json::parse(fo4::capi_test::take_text(bytes, size), nullptr, false);
    ASSERT_TRUE(reply.contains("result")) << reply.dump();
    EXPECT_EQ(reply.at("result").at("header").at("text"), "Header");
    EXPECT_EQ(reply.at("result").at("welcome").at("text"), "Welcome");
  }

  void expect_texts_in_load_order() {
    auto* env = load_env({root_ / "Base.esp", mod_ / "Loc.esp"});
    expect_texts(env, nullptr, {{"method", "GetTerminalEntries"}, {"args", {"Loc.esp", "000800:Loc.esp"}}});
    radicle_env_destroy(env);
  }

  std::filesystem::path root_;
  std::filesystem::path mod_;
};

TEST_F(LocalizedTerminal, ReadsLooseStringsFromData) {
  fo4::localization::write_string_table_file(strings(), root_ / "Strings" / "Loc_en.STRINGS");
  expect_texts_in_load_order();
}

TEST_F(LocalizedTerminal, ReadsArchivedStringsBesideThePlugin) {
  write_archive();
  expect_texts_in_load_order();
}

TEST_F(LocalizedTerminal, UsesTheRealFolderOfAPluginOutsideTheLoadOrder) {
  write_archive();
  const auto copy = root_ / "session";
  std::filesystem::create_directories(copy);
  std::filesystem::copy_file(mod_ / "Loc.esp", copy / "Loc.esp");
  auto* view = load_env({root_ / "Base.esp", copy / "Loc.esp"});
  auto* base = load_env({root_ / "Base.esp"});
  expect_texts(view, base,
               {{"method", "GetTerminalEntries"},
                {"args", {"Loc.esp", "000800:Loc.esp"}},
                {"pluginDir", mod_.string()}});
  radicle_env_destroy(base);
  radicle_env_destroy(view);
}

class TypedPluginTools : public ::testing::Test {
 protected:
  void SetUp() override {
    root_ = test_root();
    const auto edid = [](const char* name) { return Sub{"EDID", zstr(name)}; };
    const auto body = Sub{"BOD2", le(8) + le(0)};
    const auto human = Sub{"RNAM", le(0x800)};
    const auto rules = [&](const char* text, float property) {
      return Rec{"INNR", 0x810,
                 {edid("Naming"), {"VNAM", le(1)}, {"WNAM", zstr(text)}, {"XNAM", f32(property) + le(0, 2)}}};
    };
    write("Base.esp", {},
          {{"ARMA", 0x803, {edid("BodyAA"), body, human, {"MOD2", zstr("Armor\\Test\\BodyM.nif")},
                            {"MOD3", zstr("Armor\\Test\\BodyF.nif")}, {"MODL", le(0x805)}}},
           {"ARMO", 0x802, {edid("Armor"), body, human, {"INDX", le(0, 2)}, {"MODL", le(0x803)}}},
           rules("Base", 0.0f),
           {"MSWP", 0x820, {edid("Swap"), {"FNAM", zstr("Props")}, {"BNAM", zstr("Props\\Box.BGSM")},
                            {"SNAM", zstr("Props\\BoxRust.BGSM")}, {"CNAM", f32(0.5f)},
                            {"BNAM", zstr("Props\\Lid.BGSM")}}},
           {"NPC_", 0x804, {edid("Settler"), {"ACBS", le(1) + std::string(16, '\0')}, human, {"WNAM", le(0x802)}}},
           {"RACE", 0x800, {edid("HumanRace")}},
           {"RACE", 0x805, {edid("MutantRace")}}});
    write("A.esp", {"Base.esp"}, {rules("A", 1.0f)});
    write("B.esp", {"Base.esp"}, {rules("B", 2.0f)});
    write("Patch.esp", {}, {});
    env_ = load_env({root_ / "Base.esp", root_ / "A.esp", root_ / "B.esp"});
    open("Patch.esp");
  }

  void TearDown() override {
    radicle_plugin_destroy(plugin_);
    radicle_env_destroy(env_);
    std::error_code ignored;
    std::filesystem::remove_all(root_, ignored);
  }

  void write(const char* name, const std::vector<std::string>& masters, const std::vector<Rec>& records) {
    fo4::capi_test::write_bytes_file((root_ / name).string(), plugin_bytes(masters, records));
  }

  void open(const char* name) {
    radicle_plugin_destroy(plugin_);
    plugin_ = nullptr;
    ASSERT_EQ(radicle_plugin_read_file((root_ / name).string().c_str(), &plugin_), RADICLE_STATUS_OK);
  }

  json read(const char* method, const json& args) {
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    const auto text = json{{"method", method}, {"args", args}}.dump();
    EXPECT_EQ(radicle_env_typed_read_json(env_, nullptr, text.c_str(), &bytes, &size), RADICLE_STATUS_OK);
    return json::parse(fo4::capi_test::take_text(bytes, size), nullptr, false);
  }

  json edit(const char* method, const json& args) {
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    const auto text = json{{"method", method}, {"args", args}}.dump();
    EXPECT_EQ(radicle_plugin_typed_edit_json(plugin_, env_, text.c_str(), &bytes, &size), RADICLE_STATUS_OK);
    return json::parse(fo4::capi_test::take_text(bytes, size), nullptr, false);
  }

  std::size_t master_count() {
    char** names = nullptr;
    std::size_t count = 0;
    EXPECT_EQ(radicle_plugin_masters(plugin_, &names, &count), RADICLE_STATUS_OK);
    radicle_free_string_array(names, count);
    return count;
  }

  std::filesystem::path root_;
  radicle_env* env_{nullptr};
  radicle_plugin* plugin_{nullptr};
};

TEST_F(TypedPluginTools, FormVisualListsAddonRacesAndWornModels) {
  const auto worn = read("GetFormVisual", {"000802:Base.esp", "", ""}).at("result");
  EXPECT_EQ(worn.at("kind"), "ARMO");
  EXPECT_EQ(worn.at("race").at("editorId"), "HumanRace");
  EXPECT_EQ(worn.at("races").size(), 2U);
  EXPECT_EQ(worn.at("models"), json::array({"armor\\test\\bodym.nif"}));

  const auto female = read("GetFormVisual", {"000802:Base.esp", "000805:Base.esp", "female"}).at("result");
  EXPECT_EQ(female.at("models"), json::array({"armor\\test\\bodyf.nif"}));

  const auto actor = read("GetFormVisual", {"000804:Base.esp", "000805:Base.esp", "male"}).at("result");
  EXPECT_EQ(actor.at("kind"), "NPC_");
  EXPECT_EQ(actor.at("race").at("formKey"), "000800:Base.esp");
  EXPECT_EQ(actor.at("female"), true);

  EXPECT_EQ(read("GetFormVisual", {"000800:Base.esp", "", ""}).at("error").at("code"), "WrongRecordType");
  EXPECT_EQ(read("GetFormVisual", {"000802:Base.esp", "", "other"}).at("error").at("code"), "InvalidArgument");
}

TEST_F(TypedPluginTools, MaterialSwapReadsFoldersAndReplacesTheList) {
  const auto before = read("GetMaterialSwap", {"", "000820:Base.esp"}).at("result");
  EXPECT_EQ(before.at("treeFolder"), "Props");
  EXPECT_EQ(before.at("substitutions").size(), 2U);
  EXPECT_EQ(before.at("substitutions").at(0).at("colorRemappingIndex"), 0.5);
  EXPECT_TRUE(before.at("substitutions").at(1).at("replacement").is_null());

  open("Base.esp");
  const json entry = {{"original", "Props\\Crate.BGSM"}, {"folder", "Green"}};
  const auto set = [&](const json& list) {
    const json swap = {{"treeFolder", nullptr}, {"substitutions", list}};
    return edit("SetMaterialSwap", {"Base.esp", "000820:Base.esp", swap.dump()});
  };
  EXPECT_EQ(set(json::array({entry, entry})).at("error").at("code"), "MaterialSwapDuplicate");
  EXPECT_EQ(set(json::array({{{"original", ""}}})).at("error").at("code"), "InvalidMaterialSwap");
  EXPECT_EQ(set(json::array({entry})).at("changed"), true);

  std::filesystem::create_directories(root_ / "out");
  const auto saved = root_ / "out" / "Base.esp";
  ASSERT_EQ(radicle_plugin_write_file(plugin_, saved.string().c_str()), RADICLE_STATUS_OK);
  radicle_env_destroy(env_);
  env_ = load_env({saved});
  const auto after = read("GetMaterialSwap", {"Base.esp", "000820:Base.esp"}).at("result");
  EXPECT_TRUE(after.at("treeFolder").is_null());
  EXPECT_EQ(after.at("substitutions").size(), 1U);
  EXPECT_EQ(after.at("substitutions").at(0).at("folder"), "Green");
}

TEST_F(TypedPluginTools, MergesNamingRulesOnlyWhenApplied) {
  const auto merge = [&](bool apply) { return edit("MergeInnr", {"B.esp,A.esp", "Patch.esp", apply}); };
  EXPECT_EQ(edit("MergeInnr", {"A.esp", "Patch.esp", true}).at("error").at("code"), "InnrNeedsSources");

  const auto preview = merge(false);
  EXPECT_EQ(preview.at("changed"), false);
  EXPECT_EQ(preview.at("result").get<std::string>().rfind("DRY RUN: would merge 1 INNR record(s)", 0), 0U)
      << preview.dump();
  EXPECT_EQ(master_count(), 0U);

  EXPECT_EQ(merge(true).at("changed"), true);
  EXPECT_EQ(master_count(), 1U);
}

TEST_F(TypedPluginTools, ImportsNamingRulesOnlyWhenApplied) {
  const json rule = {{"text", "Imported"}, {"keywords", json::array()}};
  const json ruleset = {{"rules", json::array({rule})}};
  const json record = {{"key", "000810:Base.esp"}, {"rulesets", json::array({ruleset})}};
  const auto document = json{{"format", "innr"}, {"version", 1}, {"records", json::array({record})}}.dump();
  EXPECT_EQ(edit("ImportInnr", {"not json", "Patch.esp", true}).at("error").at("code"), "ImportInnrFailed");

  const auto preview = edit("ImportInnr", {document, "Patch.esp", false});
  EXPECT_EQ(preview.at("changed"), false);
  EXPECT_EQ(preview.at("result").get<std::string>().rfind("DRY RUN: would import 1 INNR record(s)", 0), 0U)
      << preview.dump();
  EXPECT_EQ(master_count(), 0U);

  EXPECT_EQ(edit("ImportInnr", {document, "Patch.esp", true}).at("changed"), true);
  EXPECT_EQ(master_count(), 1U);
}

}  // namespace
