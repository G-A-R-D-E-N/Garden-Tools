#include "test_cell_abi_extras_fixture.hpp"
#include "fo4/c_api_navmesh.h"

#include <nlohmann/json.hpp>

#include <string>

namespace sec_test_cell_navmesh_edit {
using namespace test_cell_abi_extras_shared;
namespace {

TEST_F(CellAbiTest, EditNavmeshCreatesAndSetsGeometryAndARefusalLeavesThePatchUnchanged) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  const radicle_form_key cell{"Extras.esp", 0x804};
  char** strings = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_plugin_edit_navmesh(patch.get(), env_, nullptr, "create", cell, {}, "{}", &strings, &count),
            RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(count, 1u);
  const auto created = nlohmann::json::parse(strings[0]).at("created").get<std::string>();
  radicle_free_string_array(strings, count);
  const radicle_form_key navmesh{"Patch.esp", static_cast<std::uint32_t>(std::stoul(created, nullptr, 16))};

  const auto empty = patch_bytes(patch.get());
  const char* geometry = R"({"vertices":[[0,0,0],[100,0,0],[0,100,0]],"triangles":[{"v":[0,1,2]}]})";
  ASSERT_EQ(radicle_plugin_edit_navmesh(patch.get(), env_, nullptr, "setGeometry", cell, navmesh, geometry, &strings, &count),
            RADICLE_STATUS_OK) << radicle_last_error();
  radicle_free_string_array(strings, count);
  const auto written = patch_bytes(patch.get());
  EXPECT_NE(written, empty);

  const char* refused = R"({"vertices":[[0,0,0],[100,0,0],[0,100,0]],"triangles":[{"v":[0,1,2],"traversal":999}]})";
  EXPECT_EQ(radicle_plugin_edit_navmesh(patch.get(), env_, nullptr, "setGeometry", cell, navmesh, refused, &strings, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(patch_bytes(patch.get()), written);
}

}  // namespace
}  // namespace sec_test_cell_navmesh_edit
