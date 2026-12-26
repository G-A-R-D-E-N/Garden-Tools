#include "c_api_test_common.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_plugin_ops.h"
#include "npc_visual_fixture.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using nlohmann::json;
using fo4::test::ByteWriter;

constexpr const char* kPlugin = "Typed.esp";

void write_byte(ByteWriter& out, std::string_view signature, std::uint8_t value) {
  const char byte = static_cast<char>(value);
  fo4::test::write_subrecord(out, signature, std::string_view(&byte, 1));
}

std::vector<std::byte> fixture() {
  ByteWriter out;
  ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);

  const auto lists = fo4::test::begin_group(out, "LVLI", 0);
  const auto list = fo4::test::begin_record(out, "LVLI", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", std::string_view("List\0", 5));
  write_byte(out, "LVLD", 10);
  write_byte(out, "LVLM", 2);
  write_byte(out, "LVLF", 1);
  fo4::test::end_record(out, list);
  fo4::test::end_group(out, lists);
  return out.bytes;
}

class TypedRecords : public ::testing::Test {
 protected:
  void SetUp() override {
    const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
    root_ = std::filesystem::temp_directory_path() / (std::string("radicle_c_api_typed_records_") + info->name());
    std::filesystem::create_directories(root_);
    path_ = (root_ / kPlugin).string();
    const auto base = (root_ / "Base.esp").string();
    const auto later = (root_ / "Later.esp").string();
    for (const auto& file : {base, path_, later}) fo4::capi_test::write_bytes_file(file, fixture());
    const char* paths[] = {base.c_str(), path_.c_str(), later.c_str()};
    ASSERT_EQ(radicle_env_load(paths, 3, &env_), RADICLE_STATUS_OK);
    ASSERT_EQ(radicle_plugin_read_file(path_.c_str(), &plugin_), RADICLE_STATUS_OK);
  }

  void TearDown() override {
    radicle_plugin_destroy(plugin_);
    radicle_env_destroy(env_);
    std::error_code ignored;
    std::filesystem::remove_all(root_, ignored);
  }

  json read(const json& request) {
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    const auto text = request.dump();
    EXPECT_EQ(radicle_env_typed_read_json(env_, nullptr, text.c_str(), &bytes, &size), RADICLE_STATUS_OK);
    return json::parse(fo4::capi_test::take_text(bytes, size), nullptr, false);
  }

  json edit(const json& request) {
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    const auto text = request.dump();
    EXPECT_EQ(radicle_plugin_typed_edit_json(plugin_, env_, text.c_str(), &bytes, &size), RADICLE_STATUS_OK);
    return json::parse(fo4::capi_test::take_text(bytes, size), nullptr, false);
  }

  json add_entry(const char* item) {
    const json entry = {{"level", 1}, {"item", item}, {"count", 1}, {"chanceNone", 0}};
    return edit({{"method", "EditLeveledListEntry"}, {"args", {kPlugin, "000800:Typed.esp", "add", 0, entry}}});
  }

  std::vector<std::string> masters() {
    char** names = nullptr;
    std::size_t count = 0;
    EXPECT_EQ(radicle_plugin_masters(plugin_, &names, &count), RADICLE_STATUS_OK);
    std::vector<std::string> out(names, names + count);
    radicle_free_string_array(names, count);
    return out;
  }

  radicle_plugin* plugin_{nullptr};
  std::filesystem::path root_;
  std::string path_;
  radicle_env* env_{nullptr};
};

TEST_F(TypedRecords, ReadsTheWinningLeveledList) {
  const auto reply = read({{"method", "GetLeveledList"}, {"args", {"000800:Typed.esp"}}});
  ASSERT_TRUE(reply.contains("result")) << reply.dump();
  const auto& list = reply.at("result");
  EXPECT_EQ(list.at("chanceNone"), 10);
  EXPECT_EQ(list.at("maxCount"), 2);
  EXPECT_EQ(list.at("flags"), 1);
  EXPECT_TRUE(list.at("useGlobal").is_null());
  EXPECT_TRUE(list.at("entries").empty());
}

TEST_F(TypedRecords, RefusalsCarryTheHostErrorCodes) {
  const auto code = [this](const json& request) { return read(request).at("error").at("code"); };
  EXPECT_EQ(code({{"method", "GetNpc"}, {"args", {""}}}), "FormKeyMissing");
  EXPECT_EQ(code({{"method", "GetNpc"}, {"args", {"nonsense"}}}), "InvalidFormKey");
  EXPECT_EQ(code({{"method", "GetNpc"}, {"args", {"000801:Typed.esp"}}}), "RecordNotFound");
  EXPECT_EQ(code({{"method", "GetNpc"}, {"args", {"000800:Typed.esp", "Other.esp"}}}), "PluginNotLoaded");
  EXPECT_EQ(code({{"method", "GetPerkEffects"}, {"args", {kPlugin, "000800:Typed.esp"}}}), "InvalidTypedFormKey");
  EXPECT_EQ(code({{"method", "GetTerminalEntries"}, {"args", {kPlugin, "000800:Typed.esp"}}}), "WrongRecordType");
}

TEST(TypedActorBodies, ComeFromTheSkinOfRacesWhoseSkeletonIsInTheFolder) {
  using npc_visual_fixture::arma;
  using npc_visual_fixture::armo;
  using npc_visual_fixture::race;
  const char* const wolf = "Actors\\Wolf\\CharacterAssets\\skeleton.nif";
  const char* const dog = "Actors\\Dog\\CharacterAssets\\skeleton.nif";
  auto skinned = race(0x800, "WolfRace", 0, wolf, wolf, 0x810);
  skinned.subs.at(1).second.at(68) = std::byte{3};
  auto deleted = race(0x803, "GoneRace", 0, wolf, wolf, 0x810, 0x800);
  deleted.flags = 0x20;
  const auto bytes = npc_visual_fixture::build(
      {}, 0x1,
      {skinned, race(0x801, "DogRace", 0, dog, dog, 0x810), race(0x802, "BareRace", 0, wolf, wolf),
       armo(0x810, 0x8, {0x820, 0x821}),
       arma(0x820, 0x800, 0x8, "Actors\\Wolf\\Body.nif", "Actors\\Wolf\\BodyF.nif"),
       arma(0x821, 0x800, 0x30, "Actors\\Wolf\\Paws.nif", ""), deleted});
  const auto root = std::filesystem::temp_directory_path() / "radicle_c_api_actor_bodies";
  std::filesystem::create_directories(root);
  const auto path = (root / "Base.esm").string();
  fo4::capi_test::write_bytes_file(path, bytes);
  const char* paths[] = {path.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();

  const auto read = [env](const json& request) {
    std::uint8_t* out = nullptr;
    std::size_t size = 0;
    const auto text = request.dump();
    EXPECT_EQ(radicle_env_typed_read_json(env, nullptr, text.c_str(), &out, &size), RADICLE_STATUS_OK);
    return json::parse(fo4::capi_test::take_text(out, size), nullptr, false);
  };
  const auto reply = read({{"method", "GetActorBodies"}, {"args", {"meshes\\Actors\\Wolf"}}});
  ASSERT_TRUE(reply.contains("result")) << reply.dump();
  const auto& races = reply.at("result").at("races");
  ASSERT_EQ(races.size(), 1u) << reply.dump();
  EXPECT_EQ(races.at(0).at("editorId"), "WolfRace");
  EXPECT_EQ(races.at(0).at("male"), "meshes/actors/wolf/characterassets/skeleton.hkx");
  const json meshes = json::array({
      {{"mesh", "meshes/actors/wolf/body.nif"}, {"female", false}, {"body", true}},
      {{"mesh", "meshes/actors/wolf/paws.nif"}, {"female", false}, {"body", false}},
      {{"mesh", "meshes/actors/wolf/bodyf.nif"}, {"female", true}, {"body", true}},
      {{"mesh", "meshes/actors/wolf/paws.nif"}, {"female", true}, {"body", false}},
  });
  EXPECT_EQ(races.at(0).at("meshes"), meshes);
  EXPECT_TRUE(races.at(0).at("notes").empty());
  EXPECT_EQ(read({{"method", "GetActorBodies"}, {"args", {""}}}).at("error").at("code"), "ActorFolderMissing");

  radicle_env_destroy(env);
  std::error_code ignored;
  std::filesystem::remove_all(root, ignored);
}

TEST_F(TypedRecords, AnUnknownMethodIsAnInvalidArgument) {
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_env_typed_read_json(env_, nullptr, R"({"method":"Nope"})", &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bytes, nullptr);
}

TEST_F(TypedRecords, AnEditReportsAChangeOnlyWhenTheRecordChanges) {
  const auto settings = [this](int chance) {
    return edit({{"method", "SetLeveledListSettings"}, {"args", {kPlugin, "000800:Typed.esp", chance, 2, 1}}});
  };
  EXPECT_EQ(settings(10).at("changed"), false);
  EXPECT_EQ(settings(20).at("changed"), true);
  EXPECT_EQ(settings(20).at("changed"), false);
  EXPECT_EQ(settings(256).at("error").at("code"), "InvalidLeveledListSettings");
}

TEST_F(TypedRecords, ALinkedRecordAddsItsMaster) {
  const auto reply = add_entry("000800:Base.esp");
  EXPECT_EQ(reply.at("result"), "Updated leveled list entry 0 in 000800:Typed.esp in Typed.esp.") << reply.dump();
  EXPECT_EQ(masters(), std::vector<std::string>{"Base.esp"});
}

TEST_F(TypedRecords, AMasterThatLoadsLaterIsRefusedAndLeavesThePlugin) {
  EXPECT_EQ(add_entry("000800:Later.esp").at("error").at("code"), "MasterOrder");
  EXPECT_TRUE(masters().empty());
}

TEST_F(TypedRecords, EditRefusalsCarryTheHostErrorCodes) {
  const auto code = [this](const char* method) {
    return edit({{"method", method}, {"args", {kPlugin, "000800:Typed.esp"}}}).at("error").at("code");
  };
  EXPECT_EQ(code("EditNpcEntries"), "InvalidNpcOperation");
  EXPECT_EQ(code("EditFactionEntries"), "InvalidFactionOperation");
  EXPECT_EQ(code("AddMagicEffect"), "InvalidMagicEffect");
  EXPECT_EQ(code("RemoveMagicEffect"), "InvalidEffectIndex");
  EXPECT_EQ(code("SetMessageButtons"), "WrongRecordType");
  EXPECT_EQ(code("SetTerminalEntries"), "InvalidTerminalEntries");
  EXPECT_EQ(code("MoveIdle"), "IdleNotFound");
}

}  // namespace
