#include "c_api_test_common.hpp"
#include "fo4/c_api_hkx.h"
#include "fo4/hkx/subgraph.hpp"
#include "hkx_behavior_graph_fixture.hpp"
#include "hkx_clip_fixture.hpp"
#include "plugin_bytes.hpp"
#include "temp_data_dir.hpp"

#include <nlohmann/json.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace part_test_c_api_hkx_project {
using Json = nlohmann::json;

namespace {

const std::string k_behavior = "Actors\\Foo\\Behaviors\\FooBehavior.hkx";
const std::string k_prefix = "Actors\\Foo\\Animations";

struct Out {
  uint8_t* data{nullptr};
  size_t size{0};
  ~Out() { radicle_free_bytes(data); }
  Json json() const { return data ? Json::parse(std::string(reinterpret_cast<const char*>(data), size)) : Json(); }
};

std::string failure() {
  const char* message = radicle_last_error();
  return message ? message : "";
}

std::vector<std::byte> raw(std::string_view text) {
  const auto* first = reinterpret_cast<const std::byte*>(text.data());
  return {first, first + text.size()};
}

std::vector<std::byte> ztext(const std::string& text) { return raw(std::string_view(text.c_str(), text.size() + 1)); }

std::vector<std::byte> race_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x801);
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto races = fo4::test::begin_group(out, "RACE", 0);
  const auto race = fo4::test::begin_record(out, "RACE", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", ztext("FooRace"));
  fo4::test::write_subrecord(out, "SGNM", ztext(k_behavior));
  fo4::test::write_subrecord(out, "SAPT", ztext(k_prefix));
  fo4::test::write_subrecord(out, "SRAF", std::vector<std::byte>(4));
  fo4::test::write_subrecord(out, "SGNM", ztext(k_behavior));
  fo4::test::write_subrecord(out, "SAPT", ztext(k_prefix + "\\Ignored"));
  fo4::test::write_subrecord(out, "SRAF", std::vector<std::byte>(4));
  fo4::test::end_record(out, race);
  fo4::test::end_group(out, races);
  return out.bytes;
}

void write_project(fo4::test::TempDataDir& dir) {
  dir.write("Meshes/Actors/Foo/Foo.hkx", fo4::test::hkx::project_packfile({"Characters\\Foo.hkx"}), 0);
  dir.write("Meshes/Actors/Foo/Characters/Foo.hkx",
            fo4::test::hkx::character_packfile("CharacterAssets\\skeleton.hkx", "Behaviors\\FooBehavior.hkx", {}), 0);
  dir.write("Meshes/Actors/Foo/Behaviors/FooBehavior.hkx", fo4::test::hkx::behavior_graph_packfile(), 0);
  dir.write("Meshes/Actors/Foo/CharacterAssets/skeleton.hkx", fo4::test::hkx::clip_packfile(true), 0);
}

}  // namespace

TEST(CApiHkxProject, RaceSubgraphSendsIdsAsStringsAndReadsTheFirstManifest) {
  fo4::test::TempDataDir dir;
  dir.write("Foo.esp", race_plugin(), 0);
  const std::vector<std::string> prefixes{k_prefix};
  const std::uint64_t id = fo4::hkx::subgraph_id(k_behavior, prefixes);
  dir.write("Meshes/AnimTextData/AnimationFileData/" + std::to_string(id) + ".txt",
            raw("V4\n0\n" + std::to_string(id) + "\n0\n" + k_behavior + "\n" + k_prefix + "\\a\n" + k_prefix +
                "\\gone\n"),
            0);
  dir.write("Meshes/Actors/Foo/Animations/a.hkx", raw("x"), 0);
  const std::string plugin = (dir.path() / "Foo.esp").string();
  const std::string data = dir.path().string();

  Out out;
  ASSERT_EQ(radicle_hkx_race_subgraph(plugin.c_str(), 0x800, data.c_str(), &out.data, &out.size), RADICLE_STATUS_OK)
      << failure();
  const Json reply = out.json();
  EXPECT_EQ(reply["race"], "0x00000800");
  EXPECT_EQ(reply["subgraph_ids"], Json::array({std::to_string(id)}));
  ASSERT_TRUE(reply["manifest"].is_object()) << reply.dump();
  EXPECT_EQ(reply["manifest"]["id"], std::to_string(id));
  EXPECT_EQ(reply["manifest"]["source"], "loose");
  EXPECT_EQ(reply["manifest"]["present"], 1);
  EXPECT_EQ(reply["manifest"]["unresolved"].size(), 1u);

  Out bare;
  ASSERT_EQ(radicle_hkx_race_subgraph(plugin.c_str(), 0x800, "", &bare.data, &bare.size), RADICLE_STATUS_OK) << failure();
  EXPECT_TRUE(bare.json()["manifest"].is_null());
  EXPECT_EQ(bare.json()["notes"].size(), 1u);

  Out refused;
  EXPECT_EQ(radicle_hkx_race_subgraph(plugin.c_str(), 0x999, "", &refused.data, &refused.size), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_hkx_race_subgraph(plugin.c_str(), 0, "", &refused.data, &refused.size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  const std::string missing = (dir.path() / "no-such-folder").string();
  EXPECT_EQ(radicle_hkx_race_subgraph(plugin.c_str(), 0x800, missing.c_str(), &refused.data, &refused.size),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(refused.data, nullptr);
}

TEST(CApiHkxProject, ProjectCheckReportsEveryFileAndRendersOnRequest) {
  fo4::test::TempDataDir dir;
  write_project(dir);
  const std::string data = dir.path().string();
  const char* project = "meshes/actors/foo/foo.hkx";

  Out out;
  ASSERT_EQ(radicle_hkx_project_check(project, data.c_str(), "", "", 2000, "csv", &out.data, &out.size), RADICLE_STATUS_OK)
      << failure();
  const Json reply = out.json();
  EXPECT_EQ(reply["root"], "meshes/actors/foo");
  EXPECT_GE(reply["files"].get<std::size_t>(), 1u) << reply.dump();
  EXPECT_EQ(reply["report"]["files"].size(), reply["files"].get<std::size_t>());
  EXPECT_EQ(reply["report"]["totals"]["unreadable"], reply["unreadable"]);
  EXPECT_EQ(reply["truncated"], false);
  EXPECT_EQ(reply["format"], "csv");
  EXPECT_FALSE(reply["rendered"].get<std::string>().empty());

  Out refused;
  EXPECT_EQ(radicle_hkx_project_check(project, data.c_str(), "", "", 2000, "xml", &refused.data, &refused.size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_project_check(project, data.c_str(), "", "Default", 2000, "", &refused.data, &refused.size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_project_check(project, "", "", "", 2000, "", &refused.data, &refused.size),
            RADICLE_STATUS_INVALID_ARGUMENT)
      << failure();
  EXPECT_EQ(radicle_hkx_project_check(project, data.c_str(), "", "", 0, "", &refused.data, &refused.size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(refused.data, nullptr);
}

TEST(CApiHkxProject, ProjectIndexKeepsUnreadableFilesGroupsDuplicatesAndStopsAtTheLimit) {
  fo4::test::TempDataDir dir;
  dir.write("a.hkx", fo4::test::hkx::behavior_graph_packfile(), 0);
  dir.write("sub/b.HKX", fo4::test::hkx::behavior_graph_packfile(), 0);
  dir.write("junk.hkx", raw("junk"), 0);
  dir.write("notes.txt", raw("junk"), 0);
  const std::string root = dir.path().string();

  Out out;
  ASSERT_EQ(radicle_hkx_project_index(root.c_str(), "", 400, &out.data, &out.size), RADICLE_STATUS_OK) << failure();
  const Json reply = out.json();
  EXPECT_EQ(reply["file_count"], 3);
  EXPECT_EQ(reply["read_count"], 2);
  ASSERT_EQ(reply["files"].size(), 2u) << reply.dump();
  EXPECT_TRUE(reply["files"][0]["behavior_hash"].is_string());
  EXPECT_EQ(reply["unreadable"].size(), 1u);
  EXPECT_EQ(reply["duplicates"].size(), 1u);
  EXPECT_EQ(reply["matches"].size(), 2u);
  EXPECT_TRUE(reply["diagnostics"].empty());

  Out cut;
  ASSERT_EQ(radicle_hkx_project_index(root.c_str(), "no-such-class", 1, &cut.data, &cut.size), RADICLE_STATUS_OK)
      << failure();
  EXPECT_EQ(cut.json()["file_count"], 1);
  EXPECT_EQ(cut.json()["matches"].size(), 0u);
  EXPECT_EQ(cut.json()["diagnostics"].size(), 1u);

  Out refused;
  const std::string file = (dir.path() / "a.hkx").string();
  EXPECT_EQ(radicle_hkx_project_index(file.c_str(), "", 400, &refused.data, &refused.size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_project_index(root.c_str(), "", 0, &refused.data, &refused.size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(refused.data, nullptr);
}

}  // namespace part_test_c_api_hkx_project
