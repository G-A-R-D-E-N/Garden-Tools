#include "c_api_test_common.hpp"
#include "fo4/c_api_conflict.h"
#include "fo4/c_api_env.h"
#include "fo4/environment/environment.hpp"
#include "plugin_bytes.hpp"

#include <atomic>
#include <limits>

#include <nlohmann/json.hpp>

namespace part_test_c_api_load_order_tools {
namespace {

using fo4::capi_test::take_text;
using nlohmann::json;

std::vector<std::byte> misc_plugin(bool with_master, std::string_view payload) {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(
      0, 1.0f, with_master ? std::vector<std::string>{"Base.esm"} : std::vector<std::string>{});
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  const auto record = fo4::test::begin_record(out, "MISC", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Thing\0", 6});
  fo4::test::write_subrecord(out, "DEST", payload);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}

class Session {
public:
  Session() {
    root_ = std::filesystem::temp_directory_path() /
            ("radicle_c_load_order_tools_" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    base_ = (root_ / "Base.esm").string();
    patch_ = (root_ / "Patch.esp").string();
    fo4::capi_test::write_bytes_file(base_, misc_plugin(false, std::string_view{"\x64\0\0\0\x01\0\0\0", 8}));
    fo4::capi_test::write_bytes_file(patch_, misc_plugin(true, std::string_view{"\xC8\0\0\0\x01\0\0\0", 8}));
  }
  ~Session() {
    radicle_env_destroy(env);
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }
  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;

  void load() {
    const char* paths[] = {base_.c_str(), patch_.c_str()};
    ASSERT_EQ(radicle_env_load(paths, 2, &env), RADICLE_STATUS_OK) << radicle_last_error();
  }

  const std::filesystem::path& root() const { return root_; }
  const std::string& base_path() const { return base_; }
  const std::string& patch_path() const { return patch_; }

  radicle_env* env = nullptr;

private:
  std::filesystem::path root_;
  std::string base_;
  std::string patch_;
};

json worklist(radicle_env* env, size_t plugin, const char* kind, const char* signature, size_t limit = 0,
              size_t offset = 0) {
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  const radicle_worklist_query query{kind, signature, limit, offset};
  EXPECT_EQ(radicle_env_plugin_worklist(env, plugin, &query, &bytes, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  return json::parse(take_text(bytes, size));
}

}  // namespace

TEST(CApiEnvCancel, SetFlagCancelsBeforeAnyPluginIsRead) {
  Session session;
  const char* paths[] = {session.base_path().c_str(), session.patch_path().c_str()};
  std::int32_t cancel = 1;
  radicle_env* env = reinterpret_cast<radicle_env*>(0x1);
  EXPECT_EQ(radicle_env_load_cancellable(paths, 2, &cancel, &env), RADICLE_STATUS_CANCELLED);
  EXPECT_EQ(env, nullptr);
  EXPECT_NE(std::string(radicle_last_error()).find("cancel"), std::string::npos);
}

TEST(CApiEnvCancel, CancelBetweenPluginsThrowsBeforeIndexing) {
  Session session;
  const std::filesystem::path paths[] = {session.base_path(), session.patch_path()};
  int polls = 0;
  EXPECT_THROW(fo4::env::Environment::load(paths, [&] { return ++polls > 1; }), fo4::env::EnvironmentCancelled);
  EXPECT_EQ(polls, 2);
}

TEST(CApiEnvCancel, ClearedOrMissingFlagLoadsNormally) {
  Session session;
  const char* paths[] = {session.base_path().c_str(), session.patch_path().c_str()};
  std::int32_t cancel = 0;
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load_cancellable(paths, 2, &cancel, &env), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_env_destroy(env);
  env = nullptr;
  ASSERT_EQ(radicle_env_load_cancellable(paths, 2, nullptr, &env), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_env_destroy(env);
  EXPECT_EQ(radicle_env_load_cancellable(paths, 2, &cancel, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiPluginWorklist, FiltersCountsAndPagesRows) {
  Session session;
  session.load();
  ASSERT_NE(session.env, nullptr);

  const auto patch = worklist(session.env, 1, "overrides", "");
  EXPECT_EQ(patch["Plugin"], "Patch.esp");
  EXPECT_EQ(patch["Total"], 1u);
  EXPECT_EQ(patch["Counts"]["Overrides"], 1u);
  EXPECT_EQ(patch["Counts"]["Added"], 0u);
  EXPECT_EQ(patch["Counts"]["Winning"], 1u);
  EXPECT_EQ(patch["Counts"]["Conflicted"], 1u);
  ASSERT_EQ(patch["Rows"].size(), 1u);
  const auto& row = patch["Rows"][0];
  EXPECT_EQ(row["FormKey"], "000800:Base.esm");
  EXPECT_EQ(row["EditorID"], "Thing");
  EXPECT_EQ(row["Type"], "MISC");
  EXPECT_EQ(row["Kind"], "Override");
  EXPECT_EQ(row["OverrideDepth"], 1u);
  EXPECT_EQ(row["Origin"], "Base.esm");
  EXPECT_TRUE(row["OriginLoaded"].get<bool>());
  EXPECT_EQ(row["Winner"], "Patch.esp");
  EXPECT_TRUE(row["IsWinner"].get<bool>());
  EXPECT_TRUE(row["OverriddenBy"].empty());
  EXPECT_EQ(row["Plugins"], (json::array({"Base.esm", "Patch.esp"})));

  const auto base = worklist(session.env, 0, "losing", "misc");
  EXPECT_EQ(base["Total"], 1u);
  EXPECT_EQ(base["Counts"]["Added"], 1u);
  EXPECT_EQ(base["Counts"]["Losing"], 1u);
  EXPECT_EQ(base["Rows"][0]["Kind"], "Added");
  EXPECT_EQ(base["Rows"][0]["OverriddenBy"], (json::array({"Patch.esp"})));
  EXPECT_FALSE(base["Rows"][0]["IsWinner"].get<bool>());

  EXPECT_EQ(worklist(session.env, 0, "winning", "")["Total"], 0u);
  EXPECT_EQ(worklist(session.env, 0, "added", "MISC", 1, 5)["Offset"], 1u);
  EXPECT_TRUE(worklist(session.env, 0, "added", "MISC", 1, 5)["Rows"].empty());
  EXPECT_EQ(worklist(session.env, 0, "all", "STAT")["Total"], 0u);
  EXPECT_EQ(worklist(session.env, 0, nullptr, nullptr)["Total"], 1u);
}

TEST(CApiPluginWorklist, RejectsBadArgumentsAndZeroesOutputs) {
  Session session;
  session.load();
  std::uint8_t* bytes = reinterpret_cast<std::uint8_t*>(0x1);
  size_t size = 9;
  const radicle_worklist_query sideways{"sideways", nullptr, 0, 0};
  const radicle_worklist_query short_signature{"all", "ABC", 0, 0};
  EXPECT_EQ(radicle_env_plugin_worklist(session.env, 0, &sideways, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bytes, nullptr);
  EXPECT_EQ(size, 0u);
  EXPECT_EQ(radicle_env_plugin_worklist(session.env, 0, &short_signature, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_plugin_worklist(session.env, 2, nullptr, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_plugin_worklist(nullptr, 0, nullptr, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_plugin_worklist(session.env, 0, nullptr, nullptr, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiLoadOrderHealth, ReportsRowsTotalsAndHonoursTheWritableMask) {
  Session session;
  session.load();
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_env_load_order_health(session.env, nullptr, &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto all = json::parse(take_text(bytes, size));
  ASSERT_EQ(all["Plugins"].size(), 2u);
  EXPECT_EQ(all["Plugins"][0]["Name"], "Base.esm");
  EXPECT_EQ(all["Plugins"][0]["Kind"], "ESM");
  EXPECT_EQ(all["Plugins"][1]["Name"], "Patch.esp");
  EXPECT_EQ(all["Plugins"][1]["LoadOrder"], 1u);
  EXPECT_TRUE(all["Plugins"][0]["Writable"].get<bool>());
  EXPECT_TRUE(all["Plugins"][0]["Itm"].is_number());
  EXPECT_EQ(all["Totals"]["Plugins"], 2u);
  EXPECT_EQ(all["Totals"]["Full"], 2u);
  EXPECT_EQ(all["Totals"]["AlreadyLight"], 0u);
  EXPECT_EQ(all["Totals"]["Itm"], all["Plugins"][0]["Itm"].get<size_t>() + all["Plugins"][1]["Itm"].get<size_t>());

  const std::int32_t mask[] = {0, 1};
  ASSERT_EQ(radicle_env_load_order_health(session.env, mask, &bytes, &size), RADICLE_STATUS_OK);
  const auto masked = json::parse(take_text(bytes, size));
  EXPECT_FALSE(masked["Plugins"][0]["Writable"].get<bool>());
  EXPECT_NE(masked["Plugins"][0]["WriteNote"].get<std::string>().find("read-only"), std::string::npos);
  EXPECT_TRUE(masked["Plugins"][0]["Itm"].is_null());
  EXPECT_TRUE(masked["Plugins"][1]["Itm"].is_number());
  EXPECT_EQ(masked["Totals"]["Itm"], masked["Plugins"][1]["Itm"]);

  EXPECT_EQ(radicle_env_load_order_health(nullptr, nullptr, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_load_order_health(session.env, nullptr, nullptr, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiModGroups, DescribeMergesFileGroupsWithStoredOnesAndChecksThem) {
  Session session;
  {
    std::ofstream file(session.root() / "Patch.modgroups", std::ios::binary);
    file << "[FromFile]\nBase.esm\nPatch.esp\n";
  }
  session.load();
  const char* stored =
      R"([{"name":"Mine","enabled":true,"items":[{"file":"Base.esm"},{"file":"Absent.esp"}]}])";
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_env_describe_mod_groups(session.env, stored, &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto described = json::parse(take_text(bytes, size));
  ASSERT_EQ(described["groups"].size(), 2u);
  const auto& file_group = described["groups"][0];
  EXPECT_EQ(file_group["name"], "FromFile");
  EXPECT_EQ(file_group["source"], "file");
  EXPECT_TRUE(file_group["valid"].get<bool>());
  EXPECT_TRUE(file_group["active"].get<bool>());
  EXPECT_EQ(file_group["present"], 2u);
  EXPECT_TRUE(file_group["items"][0]["loaded"].get<bool>());
  EXPECT_TRUE(file_group["items"][0]["currentCrc"].is_string());
  const auto& mine = described["groups"][1];
  EXPECT_EQ(mine["source"], "profile");
  EXPECT_FALSE(mine["valid"].get<bool>());
  EXPECT_FALSE(mine["items"][1]["loaded"].get<bool>());
  EXPECT_TRUE(mine["items"][1]["currentCrc"].is_null());
  EXPECT_FALSE(mine["messages"].empty());
  EXPECT_NE(described["text"].get<std::string>().find("[FromFile]"), std::string::npos);

  ASSERT_EQ(radicle_env_describe_mod_groups(session.env, nullptr, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(json::parse(take_text(bytes, size))["groups"].size(), 1u);
  EXPECT_EQ(radicle_env_describe_mod_groups(nullptr, nullptr, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiModGroups, StoredRowsKeepFileGroupsAsDisabledMarkersAndRefuseBadInput) {
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  const char* rows =
      R"([{"name":"FromFile","enabled":false,"source":"file","items":[{"file":"A.esp"}]},
          {"name":"FileOn","enabled":true,"source":"file","items":[{"file":"A.esp"}]},
          {"name":"Mine","enabled":true,"source":"profile","items":[{"file":"A.esp","crcs":["DEADBEEF"],"forbidden":true}]}])";
  ASSERT_EQ(radicle_mod_groups_stored_from_rows(rows, &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto stored = json::parse(take_text(bytes, size));
  ASSERT_EQ(stored.size(), 2u);
  EXPECT_EQ(stored[0]["name"], "FromFile");
  EXPECT_FALSE(stored[0]["enabled"].get<bool>());
  EXPECT_TRUE(stored[0]["items"].empty());
  EXPECT_EQ(stored[1]["name"], "Mine");
  EXPECT_EQ(stored[1]["items"][0]["crcs"], (json::array({"DEADBEEF"})));
  EXPECT_FALSE(stored[1]["items"][0]["target"].get<bool>());

  const char* bad_rows[] = {
      R"([{"name":"Dup","items":[]},{"name":"dup","items":[]}])",
      R"([{"name":"Bad]","items":[]}])",
      R"([{"name":"X","items":[{"file":"dir/A.esp"}]}])",
      R"([{"name":"X","items":[{"file":"+A.esp"}]}])",
      R"([{"name":"X","items":[{"file":";A.esp"}]}])",
      R"([{"name":"X","items":[{"file":" A.esp"}]}])",
      R"([{"name":"X","items":[{"file":"A.esp "}]}])",
      R"([{"name":"X","items":[{"file":"A.esp","crcs":["xyz"]}]}])",
      "not json",
  };
  for (const auto* bad : bad_rows) {
    EXPECT_EQ(radicle_mod_groups_stored_from_rows(bad, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT) << bad;
    EXPECT_EQ(bytes, nullptr);
    EXPECT_NE(std::string(radicle_last_error()), "");
  }
}

TEST(CApiModGroups, ImportMergesOrReplacesAndKeepsEnabledFlags) {
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  size_t imported = 0;
  const char* stored =
      R"([{"name":"Pair","enabled":false,"items":[{"file":"Old.esp"}]},{"name":"Keep","enabled":true,"items":[{"file":"K.esp"}]}])";
  ASSERT_EQ(radicle_mod_groups_import("[pair]\nOne.esp\nTwo.esp\n[New]\nN.esp\n", 0, stored, &bytes, &size,
                                      &imported),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(imported, 2u);
  const auto merged = json::parse(take_text(bytes, size));
  ASSERT_EQ(merged.size(), 3u);
  EXPECT_EQ(merged[0]["name"], "pair");
  EXPECT_FALSE(merged[0]["enabled"].get<bool>());
  EXPECT_EQ(merged[0]["items"].size(), 2u);
  EXPECT_EQ(merged[1]["name"], "Keep");
  EXPECT_EQ(merged[2]["name"], "New");

  ASSERT_EQ(radicle_mod_groups_import("[Only]\nO.esp\n", 1, stored, &bytes, &size, &imported), RADICLE_STATUS_OK);
  const auto replaced = json::parse(take_text(bytes, size));
  ASSERT_EQ(replaced.size(), 1u);
  EXPECT_EQ(replaced[0]["name"], "Only");

  EXPECT_EQ(radicle_mod_groups_import("no sections here", 0, stored, &bytes, &size, &imported),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(imported, 0u);
  EXPECT_EQ(radicle_mod_groups_import("[A]\nA.esp\n", 0, "{broken", &bytes, &size, &imported),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_mod_groups_import("[A]\nA.esp\n", 0, R"({"name":"x"})", &bytes, &size, &imported),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_mod_groups_import(nullptr, 0, stored, &bytes, &size, &imported),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiModGroups, UpdateCrcsPinsLoadedPluginsOfStoredGroupsOnly) {
  Session session;
  {
    std::ofstream file(session.root() / "Patch.modgroups", std::ios::binary);
    file << "[FromFile]\nBase.esm\n";
  }
  session.load();
  const char* stored =
      R"([{"name":"Mine","enabled":true,"items":[{"file":"Base.esm"},{"file":"Absent.esp"}]}])";
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  size_t changed = 99;
  ASSERT_EQ(radicle_env_update_mod_group_crcs(session.env, stored, nullptr, RADICLE_MOD_GROUP_CRC_ADD, &bytes, &size, &changed),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(changed, 1u);
  const auto pinned = json::parse(take_text(bytes, size));
  ASSERT_EQ(pinned.size(), 1u);
  EXPECT_EQ(pinned[0]["items"][0]["crcs"].size(), 1u);
  EXPECT_TRUE(pinned[0]["items"][1]["crcs"].empty());

  const auto pinned_text = pinned.dump();
  ASSERT_EQ(radicle_env_update_mod_group_crcs(session.env, pinned_text.c_str(), "Mine", RADICLE_MOD_GROUP_CRC_ADD | RADICLE_MOD_GROUP_CRC_UPDATE, &bytes, &size,
                                              &changed),
            RADICLE_STATUS_OK);
  EXPECT_EQ(changed, 0u);
  EXPECT_EQ(json::parse(take_text(bytes, size)), pinned);

  EXPECT_EQ(radicle_env_update_mod_group_crcs(session.env, stored, "FromFile", RADICLE_MOD_GROUP_CRC_ADD | RADICLE_MOD_GROUP_CRC_UPDATE, &bytes, &size, &changed),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_update_mod_group_crcs(session.env, stored, "Nope", RADICLE_MOD_GROUP_CRC_ADD | RADICLE_MOD_GROUP_CRC_UPDATE, &bytes, &size, &changed),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(changed, 0u);
}

void add_asset_record(fo4::test::ByteWriter& out, const char* signature, std::uint32_t id, std::string_view editor_id,
                      std::string_view model) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, id);
  fo4::test::write_subrecord(out, "EDID", std::string(editor_id) + std::string(1, '\0'));
  if (!model.empty()) fo4::test::write_subrecord(out, "MODL", std::string(model) + std::string(1, '\0'));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}

class CApiAssetBrowser : public ::testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() /
            ("radicle_c_asset_browser_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    fo4::test::ByteWriter base;
    base.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {});
    add_asset_record(base, "STAT", 0x800, "WallA", "Architecture\\Walls\\wall_a.nif");
    add_asset_record(base, "STAT", 0x801, "WallB", "Meshes\\Architecture\\Walls\\wall_b.nif");
    add_asset_record(base, "STAT", 0x802, "FloorA", "Architecture\\Floors\\floor_a.nif");
    add_asset_record(base, "ACTI", 0x803, "LeverA", "");
    base_ = (root_ / "Base.esm").string();
    fo4::capi_test::write_bytes_file(base_, base.bytes);
    const char* paths[] = {base_.c_str()};
    ASSERT_EQ(radicle_env_load(paths, 1, &env_), RADICLE_STATUS_OK) << radicle_last_error();
  }
  void TearDown() override {
    radicle_env_destroy(env_);
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }

  json search(const char* text, const char* group = nullptr, const char* folder = nullptr, int32_t has_model = -1,
              size_t limit = 0, size_t offset = 0, const char* field = nullptr, const char* match = nullptr,
              const char* sort = nullptr) {
    std::uint8_t* bytes = nullptr;
    size_t size = 0;
    EXPECT_EQ(radicle_env_search_assets(env_, nullptr, text, group, folder, nullptr, match, field, has_model, sort, limit,
                                        offset, &bytes, &size),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    return json::parse(take_text(bytes, size));
  }

  std::filesystem::path root_;
  std::string base_;
  radicle_env* env_ = nullptr;
};

TEST_F(CApiAssetBrowser, SearchFiltersSortsAndPages) {
  const auto all = search(nullptr);
  EXPECT_EQ(all["total"], 4u);
  EXPECT_EQ(all["items"][0]["editorId"], "FloorA");
  EXPECT_EQ(all["items"][0]["typeName"], "Static");
  EXPECT_EQ(all["items"][0]["plugin"], "Base.esm");
  EXPECT_TRUE(all["nextOffset"].is_null());
  EXPECT_FALSE(all.contains("hint"));

  const auto walls = search("wall");
  EXPECT_EQ(walls["total"], 2u);
  EXPECT_EQ(search("WALLA", nullptr, nullptr, -1, 0, 0, "editorId")["total"], 1u);
  EXPECT_EQ(search("lever", "Activators")["items"][0]["group"], "Activators");
  EXPECT_EQ(search(nullptr, nullptr, nullptr, 1)["total"], 3u);
  EXPECT_EQ(search(nullptr, nullptr, nullptr, 0)["total"], 1u);
  EXPECT_EQ(search(nullptr, nullptr, "architecture\\walls")["total"], 2u);
  EXPECT_EQ(search("wall_b", nullptr, nullptr, -1, 0, 0, "modelPath")["total"], 1u);
  EXPECT_EQ(search("all", nullptr, nullptr, -1, 0, 0, "editorId")["total"], 2u);
  EXPECT_EQ(search("all", nullptr, nullptr, -1, 0, 0, "editorId", "startsWith")["total"], 0u);
  EXPECT_EQ(search("WallB", nullptr, nullptr, -1, 0, 0, "editorId", "exact")["total"], 1u);
  EXPECT_EQ(search(nullptr, nullptr, nullptr, -1, 0, 0, nullptr, nullptr, "modelPath")["items"][0]["editorId"], "LeverA");

  const auto page = search(nullptr, nullptr, nullptr, -1, 2, 0);
  EXPECT_EQ(page["items"].size(), 2u);
  EXPECT_EQ(page["nextOffset"], 2u);
  EXPECT_TRUE(search(nullptr, nullptr, nullptr, -1, 2, 2)["nextOffset"].is_null());
  const auto beyond = search(nullptr, nullptr, nullptr, -1, 2, std::numeric_limits<size_t>::max() - 1);
  EXPECT_TRUE(beyond["items"].empty());
  EXPECT_TRUE(beyond["nextOffset"].is_null());

  const auto none = search("zzz");
  EXPECT_EQ(none["total"], 0u);
  EXPECT_TRUE(none.contains("hint"));
}

TEST_F(CApiAssetBrowser, CategoriesAndFoldersCountTheWinningObjects) {
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_env_browse_asset_categories(env_, nullptr, &bytes, &size), RADICLE_STATUS_OK);
  const auto categories = json::parse(take_text(bytes, size));
  EXPECT_EQ(categories["total"], 4u);
  EXPECT_EQ(categories["groups"][0], (json{{"name", "Statics"}, {"count", 3u}}));
  EXPECT_EQ(categories["plugins"][0], (json{{"name", "Base.esm"}, {"count", 4u}}));

  ASSERT_EQ(radicle_env_browse_asset_folder(env_, "", "statics", 1, &bytes, &size), RADICLE_STATUS_OK);
  const auto root = json::parse(take_text(bytes, size));
  EXPECT_EQ(root["group"], "Statics");
  EXPECT_EQ(root["total"], 3u);
  ASSERT_EQ(root["folders"].size(), 1u);
  EXPECT_EQ(root["folders"][0]["name"], "Architecture");
  EXPECT_EQ(root["folders"][0]["count"], 3u);

  ASSERT_EQ(radicle_env_browse_asset_folder(env_, "Architecture", nullptr, 1, &bytes, &size), RADICLE_STATUS_OK);
  const auto sub = json::parse(take_text(bytes, size));
  ASSERT_EQ(sub["folders"].size(), 2u);
  EXPECT_EQ(sub["folders"][0]["path"], "Architecture\\Floors");
  EXPECT_EQ(sub["folders"][1]["count"], 2u);
  EXPECT_EQ(sub["folders"][1]["samples"].size(), 2u);
}

TEST_F(CApiAssetBrowser, RejectsBadArgumentsAndZeroesOutputs) {
  std::uint8_t* bytes = reinterpret_cast<std::uint8_t*>(0x1);
  size_t size = 9;
  EXPECT_EQ(radicle_env_search_assets(env_, nullptr, nullptr, "Nope", nullptr, nullptr, nullptr, nullptr, -1, nullptr, 0, 0,
                                      &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bytes, nullptr);
  EXPECT_EQ(size, 0u);
  EXPECT_EQ(radicle_env_search_assets(env_, nullptr, nullptr, nullptr, nullptr, nullptr, "like", nullptr, -1, nullptr, 0, 0,
                                      &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_search_assets(env_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, "color", -1, nullptr, 0, 0,
                                      &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_search_assets(env_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, -1, "size", 0, 0,
                                      &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_browse_asset_folder(env_, "", "Nope", 1, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_browse_asset_categories(nullptr, nullptr, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_browse_asset_categories(env_, nullptr, nullptr, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

}  // namespace part_test_c_api_load_order_tools
