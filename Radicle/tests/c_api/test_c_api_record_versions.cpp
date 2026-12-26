#include "c_api_test_common.hpp"
#include "fo4/c_api_conflict.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_plugin_ops.h"
#include "fo4/c_api_search.h"
#include "plugin_bytes.hpp"
#include "temp_data_dir.hpp"

#include <nlohmann/json.hpp>

namespace part_test_c_api_record_versions {
namespace {

using fo4::test::TempDataDir;

constexpr std::string_view k_health_100{"\x64\0\0\0\x01\0\0\0", 8};
constexpr std::string_view k_health_200{"\xC8\0\0\0\x01\0\0\0", 8};

struct TopGroup {
  std::string_view signature;
  std::vector<std::uint32_t> ids;
  std::string_view dest;
};

std::vector<std::byte> make_plugin(const std::vector<std::string>& masters, const std::vector<TopGroup>& groups) {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, masters);
  for (const auto& top : groups) {
    const auto group = fo4::test::begin_group(out, top.signature, 0);
    for (const auto id : top.ids) {
      const auto record = fo4::test::begin_record(out, top.signature, 0, id);
      fo4::test::write_subrecord(out, "EDID", std::string_view{"Thing\0", 6});
      if (!top.dest.empty()) fo4::test::write_subrecord(out, "DEST", top.dest);
      fo4::test::end_record(out, record);
    }
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}

std::string text(const nlohmann::json& value) { return value.get<std::string>(); }

std::vector<std::string> take_strings(char** strings, std::size_t count) {
  std::vector<std::string> out;
  for (std::size_t i = 0; i < count; ++i) out.emplace_back(strings[i]);
  radicle_free_string_array(strings, count);
  return out;
}

class RecordVersionsEnv : public ::testing::Test {
protected:
  void SetUp() override {
    data_.write("Base.esm", make_plugin({}, {{"MISC", {0x800, 0x801}, k_health_100}, {"STAT", {0x802}, {}}}), 1);
    data_.write("One.esp", make_plugin({"Base.esm"}, {{"MISC", {0x800}, k_health_200}}), 2);
    data_.write("Two.esp", make_plugin({"Base.esm"}, {{"MISC", {0x800}, k_health_100}}), 3);
    for (const char* name : {"Base.esm", "One.esp", "Two.esp"}) paths_.push_back((data_.path() / name).string());
    std::vector<const char*> raw;
    for (const auto& path : paths_) raw.push_back(path.c_str());
    ASSERT_EQ(radicle_env_load(raw.data(), raw.size(), &env_), RADICLE_STATUS_OK) << radicle_last_error();
  }

  void TearDown() override { radicle_env_destroy(env_); }

  std::vector<std::string> stack(const char* plugin, std::uint32_t local_id) {
    char** rows = nullptr;
    std::size_t count = 0;
    EXPECT_EQ(radicle_env_version_stack(env_, {plugin, local_id}, &rows, &count), RADICLE_STATUS_OK);
    return take_strings(rows, count);
  }

  TempDataDir data_;
  std::vector<std::string> paths_;
  radicle_env* env_{nullptr};
};

TEST_F(RecordVersionsEnv, VersionStackLabelsMasterOverrideAndWinner) {
  EXPECT_EQ(stack("Base.esm", 0x800),
            (std::vector<std::string>{"Base.esm\t0\tmaster", "One.esp\t1\toverride", "Two.esp\t2\twinner"}));
  EXPECT_EQ(stack("Base.esm", 0x801), (std::vector<std::string>{"Base.esm\t0\tmaster"}));
  EXPECT_TRUE(stack("Base.esm", 0x999).empty());
}

TEST_F(RecordVersionsEnv, VersionStackRejectsBadArguments) {
  char** rows = nullptr;
  std::size_t count = 7;
  EXPECT_EQ(radicle_env_version_stack(nullptr, {"Base.esm", 0x800}, &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_version_stack(env_, {nullptr, 0x800}, &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(rows, nullptr);
  EXPECT_EQ(count, 0u);
}

TEST_F(RecordVersionsEnv, OverrideCheckListsLaterPluginsAndReportsLoss) {
  char** rows = nullptr;
  std::size_t count = 0;
  std::int32_t loses = -1;
  ASSERT_EQ(radicle_env_override_check(env_, "One.esp", {"Base.esm", 0x800}, &loses, &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(loses, 1);
  EXPECT_EQ(take_strings(rows, count), (std::vector<std::string>{"Two.esp"}));

  ASSERT_EQ(radicle_env_override_check(env_, "base.ESM", {"Base.esm", 0x800}, &loses, &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(loses, 1);
  EXPECT_EQ(take_strings(rows, count), (std::vector<std::string>{"One.esp", "Two.esp"}));

  ASSERT_EQ(radicle_env_override_check(env_, "Two.esp", {"Base.esm", 0x800}, &loses, &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(loses, 0);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(rows, nullptr);

  ASSERT_EQ(radicle_env_override_check(env_, "One.esp", {"Base.esm", 0x801}, &loses, &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(loses, 0);
  EXPECT_EQ(count, 0u);
}

TEST_F(RecordVersionsEnv, OverrideCheckForAnUnloadedTargetDoesNotLose) {
  char** rows = nullptr;
  std::size_t count = 5;
  std::int32_t loses = 9;
  ASSERT_EQ(radicle_env_override_check(env_, "New.esp", {"Base.esm", 0x800}, &loses, &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(loses, 0);
  EXPECT_EQ(count, 0u);
}

TEST_F(RecordVersionsEnv, OverrideCheckRejectsBadArguments) {
  char** rows = nullptr;
  std::size_t count = 0;
  std::int32_t loses = 0;
  EXPECT_EQ(radicle_env_override_check(env_, nullptr, {"Base.esm", 0x800}, &loses, &rows, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_override_check(env_, "One.esp", {"Base.esm", 0x800}, nullptr, &rows, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_override_check(env_, "One.esp", {"", 0x800}, &loses, &rows, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(RecordVersionsEnv, RecordDiffFlagsOnlyTheFieldsThatDiffer) {
  char** rows = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_env_record_diff(env_, {"Base.esm", 0x800}, 1, &rows, &count), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(count, 1u);
  const auto diff = nlohmann::json::parse(take_strings(rows, count).front());

  EXPECT_EQ(text(diff["formKey"]), "000800:Base.esm");
  ASSERT_EQ(diff["versions"].size(), 3u);
  EXPECT_EQ(text(diff["versions"][0]["role"]), "master");
  EXPECT_EQ(text(diff["versions"][1]["plugin"]), "One.esp");
  EXPECT_EQ(diff["versions"][1]["pluginIndex"].get<int>(), 1);
  EXPECT_EQ(text(diff["versions"][2]["role"]), "winner");

  const auto& sections = diff["sections"];
  ASSERT_FALSE(sections.empty());
  EXPECT_EQ(text(sections[0]["title"]), "Identity & Flags");
  bool saw_signature = false;
  bool saw_difference = false;
  for (const auto& section : sections) {
    for (const auto& row : section["rows"]) {
      ASSERT_EQ(row["values"].size(), 3u);
      if (text(row["path"]) == "signature") {
        saw_signature = true;
        EXPECT_EQ(text(row["values"][0]), "MISC");
        EXPECT_FALSE(row["differs"].get<bool>());
      }
      if (row["differs"].get<bool>()) {
        saw_difference = true;
        EXPECT_NE(row["values"][0], row["values"][1]) << row.dump();
        EXPECT_EQ(row["values"][0], row["values"][2]) << row.dump();
      }
    }
  }
  EXPECT_TRUE(saw_signature);
  EXPECT_TRUE(saw_difference);
}

TEST_F(RecordVersionsEnv, RecordDiffOfAnUnknownRecordIsNotFound) {
  char** rows = nullptr;
  std::size_t count = 3;
  EXPECT_EQ(radicle_env_record_diff(env_, {"Base.esm", 0x999}, 0, &rows, &count), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(rows, nullptr);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_env_record_diff(env_, {"Base.esm", 0x800}, 0, nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(RecordVersionsEnv, PluginSignatureCountsGroupBySignatureAndSkipTheHeader) {
  char** rows = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_env_plugin_signature_counts(env_, "Base.esm", &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_strings(rows, count), (std::vector<std::string>{"MISC\t2", "STAT\t1"}));
  ASSERT_EQ(radicle_env_plugin_signature_counts(env_, "one.esp", &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_strings(rows, count), (std::vector<std::string>{"MISC\t1"}));
  EXPECT_EQ(radicle_env_plugin_signature_counts(env_, "Nope.esp", &rows, &count), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(count, 0u);
}

TEST_F(RecordVersionsEnv, PluginRecordKeysListOneSignatureWithTheirOwners) {
  char** rows = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_env_plugin_record_keys(env_, "Base.esm", "MISC", &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_strings(rows, count), (std::vector<std::string>{"000800:Base.esm", "000801:Base.esm"}));
  ASSERT_EQ(radicle_env_plugin_record_keys(env_, "One.esp", "MISC", &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_strings(rows, count), (std::vector<std::string>{"000800:Base.esm"}));
  ASSERT_EQ(radicle_env_plugin_record_keys(env_, "One.esp", "STAT", &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_env_plugin_record_keys(env_, "One.esp", "MIS", &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_plugin_record_keys(env_, "Nope.esp", "MISC", &rows, &count), RADICLE_STATUS_NOT_FOUND);
}

TEST_F(RecordVersionsEnv, ConflictRowsCarryTheOwnerPluginAsASixthColumn) {
  char** plain = nullptr;
  std::size_t plain_count = 0;
  ASSERT_EQ(radicle_env_classify_conflicts(env_, &plain, &plain_count), RADICLE_STATUS_OK);
  const auto plain_rows = take_strings(plain, plain_count);

  char** owned = nullptr;
  std::size_t owned_count = 0;
  ASSERT_EQ(radicle_env_classify_conflicts_with_owner(env_, nullptr, &owned, &owned_count), RADICLE_STATUS_OK);
  const auto owned_rows = take_strings(owned, owned_count);

  ASSERT_FALSE(plain_rows.empty());
  ASSERT_EQ(owned_rows.size(), plain_rows.size());
  for (std::size_t i = 0; i < plain_rows.size(); ++i) {
    EXPECT_EQ(owned_rows[i], plain_rows[i] + "\tBase.esm");
  }
}

TEST_F(RecordVersionsEnv, SetRecordFlagBitSetsClearsAndRefusesProtectedBits) {
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(paths_[0].c_str(), &plugin), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_form_key stat{"Base.esm", 0x802};
  radicle_record_flag_bit_status status = RADICLE_RECORD_FLAG_BIT_RECORD_MISSING;
  std::int32_t editable = -1;

  ASSERT_EQ(radicle_plugin_set_record_flag_bit(plugin, env_, stat, 23, 1, &status, &editable), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_RECORD_FLAG_BIT_CHANGED);
  EXPECT_EQ(editable, 1);
  ASSERT_EQ(radicle_plugin_set_record_flag_bit(plugin, env_, stat, 23, 1, &status, &editable), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_RECORD_FLAG_BIT_UNCHANGED);
  ASSERT_EQ(radicle_plugin_set_record_flag_bit(plugin, nullptr, stat, 23, 0, &status, &editable), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_RECORD_FLAG_BIT_CHANGED);

  ASSERT_EQ(radicle_plugin_set_record_flag_bit(plugin, env_, stat, 5, 1, &status, &editable), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_RECORD_FLAG_BIT_DELETED_BIT);
  EXPECT_EQ(editable, 0);
  ASSERT_EQ(radicle_plugin_set_record_flag_bit(plugin, env_, stat, 18, 1, &status, &editable), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_RECORD_FLAG_BIT_STORAGE_BIT);
  EXPECT_EQ(editable, 0);
  ASSERT_EQ(radicle_plugin_set_record_flag_bit(plugin, env_, stat, 3, 1, &status, &editable), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_RECORD_FLAG_BIT_NOT_A_NAMED_FLAG);
  EXPECT_EQ(editable, 1);
  ASSERT_EQ(radicle_plugin_set_record_flag_bit(plugin, env_, {"Base.esm", 0x999}, 23, 1, &status, &editable), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_RECORD_FLAG_BIT_RECORD_MISSING);
  EXPECT_EQ(editable, 0);

  EXPECT_EQ(radicle_plugin_set_record_flag_bit(plugin, env_, stat, 32, 1, &status, &editable), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_flag_bit(nullptr, env_, stat, 23, 1, &status, &editable), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_plugin_destroy(plugin);
}

TEST_F(RecordVersionsEnv, ReorderMastersRequiresTheSameSetInANewOrder) {
  data_.write("Three.esp", make_plugin({"Base.esm", "One.esp"}, {{"MISC", {0x800}, k_health_100}}), 4);
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file((data_.path() / "Three.esp").string().c_str(), &plugin), RADICLE_STATUS_OK);
  radicle_master_reorder_status status = RADICLE_MASTER_REORDERED;

  const char* swapped[] = {"One.esp", "Base.esm"};
  ASSERT_EQ(radicle_plugin_reorder_masters(plugin, env_, swapped, 2, &status), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_MASTER_REORDERED);
  char** names = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_plugin_masters(plugin, &names, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_strings(names, count), (std::vector<std::string>{"One.esp", "Base.esm"}));

  const char* short_list[] = {"One.esp"};
  ASSERT_EQ(radicle_plugin_reorder_masters(plugin, nullptr, short_list, 1, &status), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_MASTER_REORDER_WRONG_COUNT);
  const char* repeated[] = {"One.esp", "one.ESP"};
  ASSERT_EQ(radicle_plugin_reorder_masters(plugin, env_, repeated, 2, &status), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_MASTER_REORDER_DUPLICATE);
  const char* unknown[] = {"One.esp", "Other.esp"};
  ASSERT_EQ(radicle_plugin_reorder_masters(plugin, env_, unknown, 2, &status), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_MASTER_REORDER_UNKNOWN_MASTER);
  const char* blank[] = {"One.esp", ""};
  ASSERT_EQ(radicle_plugin_reorder_masters(plugin, env_, blank, 2, &status), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_MASTER_REORDER_EMPTY_NAME);
  ASSERT_EQ(radicle_plugin_masters(plugin, &names, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_strings(names, count), (std::vector<std::string>{"One.esp", "Base.esm"}));

  EXPECT_EQ(radicle_plugin_reorder_masters(plugin, env_, nullptr, 2, &status), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_plugin_destroy(plugin);
}

TEST_F(RecordVersionsEnv, DiffPluginFileComparesAFileAgainstALoadedPlugin) {
  char** rows = nullptr;
  std::size_t count = 0;
  const auto one = (data_.path() / "One.esp").string();
  ASSERT_EQ(radicle_env_diff_plugin_file(env_, "Two.esp", one.c_str(), &rows, &count), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(take_strings(rows, count), (std::vector<std::string>{"000800:Base.esm\tchanged\tMISC\t0\t0\tDEST"}));

  ASSERT_EQ(radicle_env_diff_plugin_file(env_, "One.esp", one.c_str(), &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_env_diff_plugin_file(env_, "Nope.esp", one.c_str(), &rows, &count), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_diff_plugin_file(env_, "Two.esp", "One.txt", &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_diff_plugin_file(env_, "Two.esp", (data_.path() / "Missing.esp").string().c_str(), &rows, &count),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_env_diff_plugin_file(env_, nullptr, one.c_str(), &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(RecordVersionsEnv, RecordHistoryLabelsEachVersionAndCountsChangedSubrecords) {
  char** rows = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_env_record_history(env_, {"Base.esm", 0x800}, &rows, &count), RADICLE_STATUS_OK);
  const auto out = take_strings(rows, count);
  ASSERT_EQ(out.size(), 1u);
  const auto history = nlohmann::json::parse(out[0]);
  ASSERT_EQ(history.size(), 3u);
  EXPECT_EQ(text(history[0]["Plugin"]), "Base.esm");
  EXPECT_EQ(text(history[0]["Action"]), "Origin");
  EXPECT_EQ(history[0]["ChangedFields"].get<int>(), 0);
  EXPECT_EQ(text(history[1]["Action"]), "Override");
  EXPECT_EQ(history[1]["ChangedFields"].get<int>(), 1);
  EXPECT_EQ(text(history[2]["Plugin"]), "Two.esp");
  EXPECT_EQ(text(history[2]["Action"]), "Winning override");
  EXPECT_EQ(history[2]["LoadOrder"].get<int>(), 2);
  EXPECT_FALSE(text(history[2]["LastModified"]).empty());

  EXPECT_EQ(radicle_env_record_history(env_, {"Base.esm", 0x999}, &rows, &count), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_record_history(nullptr, {"Base.esm", 0x800}, &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(RecordVersionsEnv, DependenciesAndUseInfoAreEmptyForAnUnlinkedRecord) {
  char** rows = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_env_record_dependencies(env_, {"Base.esm", 0x800}, &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_strings(rows, count), (std::vector<std::string>{"[]"}));
  ASSERT_EQ(radicle_env_record_use_info(env_, {"Base.esm", 0x800}, &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_strings(rows, count), (std::vector<std::string>{"[]"}));
  ASSERT_EQ(radicle_env_record_use_info(env_, {"Base.esm", 0x999}, &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_strings(rows, count), (std::vector<std::string>{"[]"}));
  EXPECT_EQ(radicle_env_record_dependencies(env_, {"Base.esm", 0x999}, &rows, &count), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_record_use_info(env_, {nullptr, 0x800}, &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
}

std::vector<std::byte> make_records(const std::vector<std::string>& masters, std::string_view signature,
                                    std::uint32_t form_id, std::string_view editor_id,
                                    const std::vector<std::pair<std::string_view, std::string_view>>& subs) {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, masters);
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, form_id);
  fo4::test::write_subrecord(out, "EDID", std::string{editor_id} + '\0');
  for (const auto& [sig, data] : subs) fo4::test::write_subrecord(out, sig, data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}

radicle_env* load_env(const TempDataDir& data, const std::vector<std::string>& names) {
  std::vector<std::string> paths;
  for (const auto& name : names) paths.push_back((data.path() / name).string());
  std::vector<const char*> raw;
  for (const auto& path : paths) raw.push_back(path.c_str());
  radicle_env* env = nullptr;
  EXPECT_EQ(radicle_env_load(raw.data(), raw.size(), &env), RADICLE_STATUS_OK) << radicle_last_error();
  return env;
}

TEST(RecordVersions, ReorderMastersTypesAnOwnerThatANonMasterOverrides) {
  TempDataDir data;
  data.write("Owner.esm", make_records({}, "NPC_", 0x810, "Owner", {}), 1);
  data.write("Extra.esm", make_records({}, "MISC", 0x801, "Extra", {}), 2);
  data.write("Other.esp", make_records({"Owner.esm"}, "NPC_", 0x810, "Owner", {}), 3);
  constexpr std::string_view k_owned{"\x10\x08\0\0\x02\x08\0\0\0\0\x80\x3F", 12};
  data.write("Mod.esp", make_records({"Owner.esm", "Extra.esm"}, "CONT", 0x02000800, "Box", {{"COED", k_owned}}), 4);
  radicle_env* env = load_env(data, {"Owner.esm", "Extra.esm", "Other.esp"});
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file((data.path() / "Mod.esp").string().c_str(), &plugin), RADICLE_STATUS_OK);
  const char* swapped[] = {"Extra.esm", "Owner.esm"};
  radicle_master_reorder_status status = RADICLE_MASTER_REORDER_WRONG_COUNT;
  EXPECT_EQ(radicle_plugin_reorder_masters(plugin, env, swapped, 2, &status), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(status, RADICLE_MASTER_REORDERED);
  radicle_plugin_destroy(plugin);
  radicle_env_destroy(env);
}

TEST(RecordVersions, RecordDiffNumbersSlotsWithinEachSubrecord) {
  constexpr std::string_view k_one_node{"\0\0\0\0\x01\0\0\0\0\0\0\0\x05\0\0\0", 16};
  constexpr std::string_view k_two_nodes{"\0\0\0\0\x02\0\0\0\0\0\0\0\x05\0\0\0\x06\0\0\0", 20};
  constexpr std::string_view k_other_node{"\0\0\0\0\x01\0\0\0\0\0\0\0\x07\0\0\0", 16};
  TempDataDir data;
  data.write("Base.esm", make_records({}, "ACTI", 0x800, "Thing", {{"DMDT", k_one_node}, {"DMDT", k_other_node}}), 1);
  data.write("Mod.esp",
             make_records({"Base.esm"}, "ACTI", 0x800, "Thing", {{"DMDT", k_two_nodes}, {"DMDT", k_other_node}}), 2);
  radicle_env* env = load_env(data, {"Base.esm", "Mod.esp"});
  char** rows = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_env_record_diff(env, {"Base.esm", 0x800}, 0, &rows, &count), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto diff = nlohmann::json::parse(take_strings(rows, count).front());
  std::size_t second_stage = 0;
  for (const auto& section : diff["sections"]) {
    for (const auto& row : section["rows"]) {
      if (text(row["path"]).find("subrecords[DMDT#1].fields") == std::string::npos) continue;
      ++second_stage;
      EXPECT_FALSE(row["differs"].get<bool>()) << row.dump();
    }
  }
  EXPECT_GT(second_stage, 0u);
  radicle_env_destroy(env);
}

TEST(RecordVersions, RecordDiffKeepsSlotsWhenAnElementDoesNotDecode) {
  constexpr std::string_view k_points{"\0\0\x80\x3F\0\0\0\x40\0\0\x40\x40\0\0\x80\x40", 16};
  constexpr std::string_view k_nan_first{"\0\0\xC0\x7F\0\0\0\x40\0\0\x40\x40\0\0\x80\x40", 16};
  TempDataDir data;
  data.write("Base.esm", make_records({}, "REGN", 0x800, "Area", {{"RPLD", k_points}}), 1);
  data.write("Mod.esp", make_records({"Base.esm"}, "REGN", 0x800, "Area", {{"RPLD", k_nan_first}}), 2);
  radicle_env* env = load_env(data, {"Base.esm", "Mod.esp"});
  char** rows = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_env_record_diff(env, {"Base.esm", 0x800}, 0, &rows, &count), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto diff = nlohmann::json::parse(take_strings(rows, count).front());
  std::size_t first_changed = 0;
  std::size_t second_kept = 0;
  for (const auto& section : diff["sections"]) {
    for (const auto& row : section["rows"]) {
      const auto path = text(row["path"]);
      if (path.find("subrecords[RPLD].fields") == std::string::npos) continue;
      if (path.find("#0") != std::string::npos && row["differs"].get<bool>()) ++first_changed;
      if (path.find("#1") == std::string::npos) continue;
      ++second_kept;
      EXPECT_FALSE(row["differs"].get<bool>()) << row.dump();
    }
  }
  EXPECT_GT(first_changed, 0u);
  EXPECT_GT(second_kept, 0u);
  radicle_env_destroy(env);
}

TEST(RecordVersions, ReportsEncodeLegacyEditorIdsAsUtf8) {
  constexpr std::string_view k_item{"\x01\x08\0\0\x01\0\0\0", 8};
  TempDataDir data;
  data.write("Base.esm", make_records({}, "MISC", 0x801, "Caf\xE9", {}), 1);
  data.write("Mod.esp", make_records({"Base.esm"}, "CONT", 0x01000800, "Bo\xEEte", {{"CNTO", k_item}}), 2);
  radicle_env* env = load_env(data, {"Base.esm", "Mod.esp"});
  char** rows = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_env_record_dependencies(env, {"Mod.esp", 0x800}, &rows, &count), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto dependencies = nlohmann::json::parse(take_strings(rows, count).front());
  ASSERT_EQ(dependencies.size(), 1u);
  EXPECT_EQ(text(dependencies[0]["EditorId"]), "Caf\xC3\xA9");
  ASSERT_EQ(radicle_env_record_use_info(env, {"Base.esm", 0x801}, &rows, &count), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto uses = nlohmann::json::parse(take_strings(rows, count).front());
  ASSERT_EQ(uses.size(), 1u);
  EXPECT_EQ(text(uses[0]["EditorID"]), "Bo\xC3\xAEte");
  radicle_env_destroy(env);
}

}  // namespace
}  // namespace part_test_c_api_record_versions
