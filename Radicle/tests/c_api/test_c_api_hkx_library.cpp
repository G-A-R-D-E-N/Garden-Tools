#include "c_api_test_common.hpp"
#include "fo4/c_api_hkx_behavior.h"
#include "fo4/hkx/subgraph.hpp"
#include "hkx_behavior_graph_fixture.hpp"
#include "hkx_clip_fixture.hpp"
#include "hkx_physics_fixture.hpp"
#include "temp_data_dir.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace part_test_c_api_hkx_library {
using Json = nlohmann::json;
using Call = radicle_status (*)(const char*, uint8_t**, size_t*);

namespace {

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

Json reply_of(Call call, const Json& request) {
  Out out;
  EXPECT_EQ(call(request.dump().c_str(), &out.data, &out.size), RADICLE_STATUS_OK) << failure();
  return out.json();
}

radicle_status status_of(Call call, const Json& request) {
  Out out;
  return call(request.dump().c_str(), &out.data, &out.size);
}

std::vector<std::byte> raw(std::string_view text) {
  const auto* first = reinterpret_cast<const std::byte*>(text.data());
  return {first, first + text.size()};
}

std::string contents(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::vector<std::byte> skeleton_file() {
  auto spec = fo4::test::hkx::default_physics_spec();
  spec.animation_rig = {{"Root", -1, {0, 0, 0}}, {"Child", 0, {0, 1, 0}}, {"Tip", 1, {0, 1, 0}}};
  return fo4::test::hkx::physics_packfile(spec);
}

}  // namespace

TEST(CApiHkxLibrary, SubgraphManifestTakesAnIdOrABehaviour) {
  fo4::test::TempDataDir dir;
  const std::string behavior = "Actors\\Foo\\Behaviors\\FooBehavior.hkx";
  const std::vector<std::string> prefixes{"Actors\\Foo\\Animations"};
  const std::string id = std::to_string(fo4::hkx::subgraph_id(behavior, prefixes));
  dir.write("Meshes/AnimTextData/AnimationFileData/" + id + ".txt",
            raw("V4\n0\n" + id + "\n0\n" + behavior + "\n" + prefixes[0] + "\\gone\n"), 0);
  const std::string data = dir.path().string();

  const Json computed = reply_of(radicle_hkx_subgraph_manifest,
                                 {{"behavior_path", behavior}, {"path_prefixes", prefixes}, {"data_dir", data}});
  EXPECT_EQ(computed["id"], id);
  EXPECT_EQ(computed["id_source"], "computed");
  ASSERT_TRUE(computed["manifest"].is_object()) << computed.dump();
  EXPECT_EQ(computed["manifest"]["unresolved"].size(), 1u);
  EXPECT_TRUE(reply_of(radicle_hkx_subgraph_manifest, {{"id", id}})["manifest"].is_null());

  EXPECT_EQ(status_of(radicle_hkx_subgraph_manifest, {{"id", id}, {"behavior_path", behavior}}),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(status_of(radicle_hkx_subgraph_manifest, {{"id", "12x"}}), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(status_of(radicle_hkx_subgraph_manifest, {{"id", id}, {"data_dir", data + std::string("\0x", 2)}}),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(status_of(radicle_hkx_subgraph_manifest, {{"id", id}, {"data_dir", data}, {"profile", "Default"}}),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiHkxLibrary, AnimationIndexPagesAndNamesALooseFileWhereItIs) {
  fo4::test::TempDataDir dir;
  dir.write("Meshes/Actors/Foo/Foo.hkx", fo4::test::hkx::project_packfile({"Characters\\Foo.hkx"}), 0);
  dir.write("Meshes/Actors/Foo/Behaviors/FooBehavior.hkx", fo4::test::hkx::behavior_graph_packfile(), 0);
  const std::string data = dir.path().string();

  const Json page = reply_of(radicle_hkx_animation_index, {{"data_dir", data}, {"limit", 1}});
  EXPECT_EQ(page["total"], 2);
  EXPECT_EQ(page["entries"].size(), 1u);
  EXPECT_EQ(page["truncated"], true);
  const Json found = reply_of(radicle_hkx_animation_index, {{"data_dir", data}, {"query", "foobehavior"}});
  ASSERT_EQ(found["entries"].size(), 1u) << found.dump();
  const auto asset = found["entries"][0]["path"].get<std::string>();

  const std::string scratch = (dir.path() / "scratch").string();
  const Json extracted = reply_of(radicle_hkx_animation_extract,
                                  {{"data_dir", data}, {"path", asset}, {"scratch_dir", scratch}});
  EXPECT_EQ(extracted["extracted"], false);
  EXPECT_TRUE(std::filesystem::is_regular_file(extracted["path"].get<std::string>()));
  EXPECT_FALSE(std::filesystem::exists(scratch));

  EXPECT_EQ(status_of(radicle_hkx_animation_extract, {{"data_dir", data}, {"path", "a/b.esp"}}),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(status_of(radicle_hkx_animation_extract, {{"data_dir", data}, {"path", "a/gone.hkx"}}),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(status_of(radicle_hkx_animation_index, {{"data_dir", data}, {"kind", "nope"}}),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiHkxLibrary, CharacterSaveKeepsABackupAndNeverReplacesAPlugin) {
  fo4::test::TempDataDir dir;
  dir.write("skeleton.hkx", skeleton_file(), 0);
  dir.write("Foo.esm", raw("plugin"), 0);
  const auto source = dir.path() / "skeleton.hkx";
  const auto plugin = dir.path() / "Foo.esm";
  const std::string edits = R"([{"kind":"rename","bone":2,"name":"Tip2"}])";

  const Json plan = reply_of(radicle_hkx_character_save_plan,
                             {{"skeleton", source.string()}, {"edits", edits}, {"overwrite", true}});
  ASSERT_EQ(plan["ok"], true) << plan.dump();
  const auto sha = plan["steps"][0]["source_sha256"].get<std::string>();

  for (const std::string& target : {plugin.string(), plugin.string() + ":stream.hkx"}) {
    const Json refused = reply_of(radicle_hkx_character_save, {{"skeleton", source.string()},
                                                               {"skeleton_out", target},
                                                               {"skeleton_edits", edits},
                                                               {"overwrite", true}});
    EXPECT_EQ(refused["saved"], false) << refused.dump();
  }
  EXPECT_EQ(contents(plugin), "plugin");

  const Json saved = reply_of(radicle_hkx_character_save, {{"skeleton", source.string()},
                                                           {"skeleton_edits", edits},
                                                           {"skeleton_sha", sha},
                                                           {"overwrite", true}});
  EXPECT_EQ(saved["saved"], true) << saved.dump();
  EXPECT_EQ(saved["written"].size(), 1u);
  EXPECT_EQ(saved["backups"].size(), 1u);

  EXPECT_EQ(status_of(radicle_hkx_character_save, {{"ragdoll_out", source.string()}}), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(status_of(radicle_hkx_modlist_scan, {{"mode", "all"}}), RADICLE_STATUS_INVALID_ARGUMENT);
}

}  // namespace part_test_c_api_hkx_library
