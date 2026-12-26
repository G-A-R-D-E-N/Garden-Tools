#include "esm_cell_world_fixture.hpp"
#include "esm_test_helpers.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_cell_edit.h"
#include "fo4/c_api_env.h"

#include <string>
#include <string_view>
#include <utility>

using namespace fo4::test::cell_edit;

TEST(CellWorldRegionAbi, RefusesToCopyAStringTableMapNameIntoANonLocalizedPatch) {
  fo4::test::TempDataDir dir;
  auto source = make_plugin({}, {top("REGN", {rec("REGN", 0x800, {{"EDID", zstr("Named")}, {"RDMP", bytes_of({1})}})})});
  source[8] |= std::byte{0x80};
  dir.write("Loc.esm", source, 0);
  dir.write("Edit.esp", make_plugin({"Loc.esm"}, {}), 1);
  const auto master = (dir.path() / "Loc.esm").string();
  const auto edit_path = (dir.path() / "Edit.esp").string();
  const char* paths[] = {master.c_str()};
  radicle_env* env = nullptr;
  radicle_plugin* patch = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_plugin_read_file(edit_path.c_str(), &patch), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_region_edit_status status{};
  const char* copied = nullptr;
  EXPECT_EQ(radicle_plugin_set_region(patch, env, {"Loc.esm", 0x800}, R"({"mapColor": [1, 2, 3]})", &status, &copied),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(status, RADICLE_REGION_EDIT_INVALID_VALUE);
  EXPECT_NE(std::string_view{radicle_last_error()}.find("string-table ID"), std::string_view::npos);
  radicle_plugin_destroy(patch);
  radicle_env_destroy(env);
}

TEST(CellWorldRegionAbi, StoresAMapNameAsItsBytesAndKeepsAnEmptyOne) {
  fo4::test::TempDataDir dir;
  dir.write("Base.esm", make_plugin({}, {top("REGN", {rec("REGN", 0x800, {{"EDID", zstr("Named")}})})}), 0);
  dir.write("Edit.esp", make_plugin({"Base.esm"}, {}), 1);
  const auto master = (dir.path() / "Base.esm").string();
  const auto edit_path = (dir.path() / "Edit.esp").string();
  const char* paths[] = {master.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  const std::pair<std::string, std::string> cases[] = {
      {R"({"bytes": [67, 97, 102, 233]})", std::string("RDMP\x05\0Caf\xE9\0", 11)},
      {R"({"text": "Caf\u00e9"})", std::string("RDMP\x05\0Caf\xE9\0", 11)},
      {R"({"text": ""})", std::string("RDMP\x01\0\0", 7)},
      {R"({"bytes": []})", std::string("RDMP\x01\0\0", 7)},
      {R"({"text": "\u00d0\u0178"})", std::string("RDMP\x03\0\xD0\x9F\0", 9)}};
  for (const auto& [name, expected] : cases) {
    radicle_plugin* patch = nullptr;
    ASSERT_EQ(radicle_plugin_read_file(edit_path.c_str(), &patch), RADICLE_STATUS_OK) << radicle_last_error();
    const std::string changes = R"({"entries": [{"type": 4, "override": 0, "priority": 0, "mapName": )" + name +
                                R"(, "objects": [], "grasses": [], "weathers": [], "sounds": []}]})";
    radicle_region_edit_status status{};
    const char* copied = nullptr;
    EXPECT_EQ(radicle_plugin_set_region(patch, env, {"Base.esm", 0x800}, changes.c_str(), &status, &copied),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    ASSERT_EQ(radicle_plugin_write_bytes(patch, &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
    const std::string written(reinterpret_cast<const char*>(bytes), size);
    EXPECT_NE(written.find(expected), std::string::npos) << name;
    radicle_free_bytes(bytes);
    radicle_plugin_destroy(patch);
  }
  radicle_env_destroy(env);
}
