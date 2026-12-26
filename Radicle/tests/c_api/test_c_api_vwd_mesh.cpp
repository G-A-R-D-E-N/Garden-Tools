#include "c_api_test_common.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_plugin_ops.h"
#include "esm_cell_world_fixture.hpp"

#include <nlohmann/json.hpp>

#include <fstream>

namespace {

using nlohmann::json;
using fo4::test::cell_edit::Node;
using fo4::test::cell_edit::bytes_of;
using fo4::test::cell_edit::floats;
using fo4::test::cell_edit::grp;
using fo4::test::cell_edit::rec;
using fo4::test::cell_edit::top;
using fo4::test::zstr;

Node placed(std::uint32_t id, std::uint32_t base, std::uint32_t flags = 0) {
  return rec("REFR", id, {{"NAME", bytes_of({base})}, {"DATA", floats({4196.0f, 8292.0f, 0.0f, 0.0f, 0.0f, 0.0f})}},
             flags);
}

std::vector<std::byte> vwd_plugin() {
  const auto exterior = rec("CELL", 0x802, {{"DATA", {std::byte{0x02}, std::byte{0}}}, {"XCLC", bytes_of({1, 2, 0})}});
  const auto interior = rec("CELL", 0x804, {{"DATA", {std::byte{0x01}, std::byte{0}}}});
  const auto exterior_refs =
      grp(0x802, 6, {grp(0x802, 9, {placed(0x811, 0x820), placed(0x812, 0x820, 0x8000), placed(0x813, 0x821)})});
  return fo4::test::cell_edit::make_plugin(
      {}, {top("STAT", {rec("STAT", 0x820, {{"EDID", zstr("WithFar")}, {"MODL", zstr("test\\thing.nif")}}),
                        rec("STAT", 0x821, {{"EDID", zstr("NoFar")}, {"MODL", zstr("test\\other.nif")}})}),
           top("WRLD", {rec("WRLD", 0x800, {{"EDID", zstr("TestWorld")}}),
                        grp(0x800, 1, {grp(0, 4, {grp(0, 5, {exterior, exterior_refs})})})}),
           top("CELL", {interior, grp(0x804, 6, {grp(0x804, 9, {placed(0x815, 0x820)})})})});
}

TEST(CApiVwdMesh, FlagsOnlyExteriorReferencesWhoseBaseHasADistantMesh) {
  fo4::test::TempDataDir dir;
  dir.write("Mod.esp", vwd_plugin(), 0);
  dir.write("meshes/test/thing_far.nif", std::vector<std::byte>(1), 0);
  const auto path = (dir.path() / "Mod.esp").string();
  const char* paths[] = {path.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_plugin* target = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.c_str(), &target), RADICLE_STATUS_OK) << radicle_last_error();

  json request{{"plugin", "Mod.esp"}, {"form_keys", nullptr}, {"roots", {dir.path().string()}},
               {"archives", json::array()}};
  const auto run = [&](radicle_plugin* into) {
    uint8_t* bytes = nullptr;
    size_t size = 0;
    EXPECT_EQ(radicle_env_vwd_from_meshes(env, into, request.dump().c_str(), &bytes, &size), RADICLE_STATUS_OK)
        << radicle_last_error();
    const auto reply = json::parse(bytes, bytes + size, nullptr, false);
    radicle_free_bytes(bytes);
    return reply;
  };

  const auto preview = run(nullptr);
  EXPECT_EQ(preview["candidates"], 1);
  EXPECT_EQ(preview["changed"], 0);
  EXPECT_EQ(preview["alreadyVisibleWhenDistant"], 1);
  EXPECT_EQ(preview["baseHasNoDistantMesh"], 1);
  EXPECT_EQ(preview["inInteriorCells"], 1);
  EXPECT_EQ(preview["unresolved"], 0);
  EXPECT_TRUE(preview["formKeys"][0].get<std::string>().starts_with("000811:"));

  EXPECT_EQ(run(target)["changed"], 1);
  EXPECT_EQ(run(target)["changed"], 0);

  request["form_keys"] = json::array({"000812:Mod.esp"});
  const auto filtered = run(nullptr);
  EXPECT_EQ(filtered["candidates"], 0);
  EXPECT_EQ(filtered["alreadyVisibleWhenDistant"], 1);

  radicle_plugin_destroy(target);
  radicle_env_destroy(env);
}

}  // namespace
