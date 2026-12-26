#include "c_api_test_common.hpp"
#include "fo4/c_api_nif.h"
#include "fo4/c_api_plugin_ops.h"
#include "esm_cell_world_fixture.hpp"

#include <nlohmann/json.hpp>

#include <fstream>

namespace {

using nlohmann::json;
using fo4::test::cell_edit::rec;
using fo4::test::cell_edit::top;
using fo4::test::zstr;

TEST(CApiObjectBounds, MeasuresPreviewsAndWritesRecordBounds) {
  fo4::test::TempDataDir dir;
  dir.write("Mod.esp",
            fo4::test::cell_edit::make_plugin(
                {}, {top("STAT", {rec("STAT", 0x820, {{"EDID", zstr("Box")}, {"MODL", zstr("test\\box.nif")}}),
                                  rec("STAT", 0x821, {{"EDID", zstr("Gone")}, {"MODL", zstr("test\\gone.nif")}})})}),
            0);
  const auto obj = dir.path() / "box.obj";
  std::ofstream(obj) << "v 0 0 0\nv 64 0 0\nv 0 32 0\nv 0 0 16\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\n"
                        "f 1/1/1 2/2/1 3/3/1\nf 1/1/1 2/2/1 4/3/1\n";
  uint8_t* nif = nullptr;
  size_t nif_size = 0;
  ASSERT_EQ(radicle_nif_import_obj_file_options(obj.string().c_str(), "{}", &nif, &nif_size), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto* first = reinterpret_cast<const std::byte*>(nif);
  dir.write("meshes/test/box.nif", std::vector<std::byte>(first, first + nif_size), 0);
  radicle_free_bytes(nif);

  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file((dir.path() / "Mod.esp").string().c_str(), &plugin), RADICLE_STATUS_OK)
      << radicle_last_error();
  json request{{"form_keys", json::array()}, {"apply", false}, {"roots", {dir.path().string()}},
               {"archives", json::array()}};
  const auto run = [&] {
    uint8_t* bytes = nullptr;
    size_t size = 0;
    EXPECT_EQ(radicle_plugin_recalculate_object_bounds(plugin, request.dump().c_str(), &bytes, &size),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    const auto reply = json::parse(bytes, bytes + size, nullptr, false);
    radicle_free_bytes(bytes);
    return reply;
  };

  const auto preview = run();
  EXPECT_EQ(preview["applied"], false);
  EXPECT_EQ(preview["changedCount"], 1);
  EXPECT_EQ(preview["skippedCount"], 1);
  EXPECT_TRUE(preview["changed"][0]["before"].is_null());
  EXPECT_EQ(preview["changed"][0]["after"].size(), 6u);

  request["apply"] = true;
  EXPECT_EQ(run()["written"], 1);
  const auto again = run();
  EXPECT_EQ(again["applied"], false);
  EXPECT_EQ(again["unchanged"], 1);

  request["form_keys"] = json::array({"000899:Mod.esp"});
  EXPECT_EQ(run()["skipped"][0]["reason"], "The record is not in this plugin");

  radicle_plugin_destroy(plugin);
}

}  // namespace
