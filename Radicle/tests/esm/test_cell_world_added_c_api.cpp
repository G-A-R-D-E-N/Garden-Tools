#include "esm_cell_world_abi_fixture.hpp"
#include "esm_test_helpers.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_cell_edit.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_navmesh.h"
#include "fo4/c_api_terrain.h"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <cstring>
#include <fstream>
#include <memory>
#include <string>

namespace sec_test_c_api_cell_world_added {
namespace {
using namespace fo4::test::cell_world_abi;
using namespace fo4::test::cell_edit;

std::vector<std::byte> workshop_master() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 2, 0x800, 1.0f, 0, 131);
  auto plugin = fo4::read_plugin(out.bytes, "Workshop.esm");
  const auto add = [&](const char* type, const char* editor_id) {
    fo4::create_local_record(plugin, fo4::Signature::from_string(type),
                             {fo4::Subrecord{fo4::Signature::from_string("EDID"), fo4::test::zstr(editor_id), false}});
  };
  add("KYWD", "WorkshopLinkedPrimitive");
  add("KYWD", "WorkshopLinkSpawn");
  add("ACTI", "DefaultEmptyTrigger");
  add("LCTN", "Settlement");
  return fo4::write_plugin(plugin);
}

class WorkshopAbi : public CellWorldAbi {
protected:
  void SetUp() override {
    dir_.write("Workshop.esm", workshop_master(), 0);
    dir_.write("Edit.esp", make_plugin({"Workshop.esm"}, {}), 1);
    load(dir_, "Workshop.esm");
  }
};

TEST_F(WorkshopAbi, ResolvesTheWorkshopKeywordsAndRefusesANonLocation) {
  char* context = nullptr;
  ASSERT_EQ(radicle_env_workshop_context(env_, 1, key_of("Workshop.esm", 0x803), &context), RADICLE_STATUS_OK)
      << radicle_last_error();
  const std::string text = context;
  radicle_free_text(context);
  EXPECT_NE(text.find("\"primitiveKeyword\":\"000800:Workshop.esm\""), std::string::npos) << text;
  EXPECT_NE(text.find("\"primitiveBase\":\"000802:Workshop.esm\""), std::string::npos) << text;
  EXPECT_NE(text.find("{\"found\":true,\"name\":\"WorkshopLinkSpawn\",\"required\":false}"), std::string::npos) << text;
  EXPECT_NE(text.find("{\"found\":false,\"name\":\"WorkshopLinkCenter\",\"required\":false}"), std::string::npos) << text;
  EXPECT_EQ(radicle_env_workshop_context(env_, 1, key_of("Workshop.esm", 0x802), &context), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(context, nullptr);
}

TEST_F(CellWorldAbi, ReportsAMissingWorkshopKeyword) {
  char* context = nullptr;
  EXPECT_EQ(radicle_env_workshop_context(env_, 0, {}, &context), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(context, nullptr);
}

TEST_F(KitchenAbi, DeletesOnlyACellThePatchCreated) {
  radicle_cell_duplicate_result copy{};
  ASSERT_EQ(radicle_plugin_duplicate_interior_cell(patch_, env_, key_of("Kitchen.esm", 0x800), "KitchenCopy", &copy),
            RADICLE_STATUS_OK) << radicle_last_error();
  const auto created = key_of("Edit.esp", copy.cell.local_id);
  std::size_t references = 0;
  std::size_t navmeshes = 0;
  const auto before = patch_bytes();
  EXPECT_EQ(radicle_plugin_delete_cell(patch_, env_, key_of("Kitchen.esm", 0x800), &references, &navmeshes),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(patch_bytes(), before);
  ASSERT_EQ(radicle_plugin_delete_cell(patch_, env_, created, &references, &navmeshes), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(references, copy.references);
  EXPECT_NE(patch_bytes(), before);
}

TEST_F(CellWorldAbi, StoresATypedRegionMapNameAsRecordText) {
  radicle_form_key region{};
  ASSERT_EQ(radicle_plugin_create_region(patch_, env_, key_of("Base.esm", 0x800), "NamedRegion", &region), RADICLE_STATUS_OK)
      << radicle_last_error();
  radicle_region_edit_status status{};
  const char* copied = nullptr;
  const char* changes = R"({"entries": [{"type": 4, "override": 0, "priority": 50, "objects": [], "grasses": [],
                            "weathers": [], "sounds": [], "mapName": {"text": "Caf\u00e9"}}]})";
  ASSERT_EQ(radicle_plugin_set_region(patch_, env_, region, changes, &status, &copied), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(status, RADICLE_REGION_EDIT_EDITED);
  const auto patch = snapshot();
  const auto* record = fo4::find_record(patch, native_key(region));
  ASSERT_NE(record, nullptr);
  std::vector<std::byte> stored;
  for (const auto& sub : record->subrecords) {
    if (sub.signature == fo4::Signature::from_string("RDMP")) stored = sub.data;
  }
  fo4::test::ByteWriter expected;
  expected.raw(std::string_view("Caf\xE9\0", 5));
  EXPECT_EQ(stored, expected.bytes);
}

TEST_F(HeightmapAbi, ASkippedCellNamesItsError) {
  const auto image = (dir_.path() / "world.raw").string();
  const radicle_form_key world = key_of("Test.esp", 0x800);
  radicle_heightmap_options options{};
  options.has_min_x = options.has_min_y = options.has_max_x = options.has_max_y = 1;
  options.max_x = 1;
  options.has_scale = 1;
  options.scale = 8.0f;
  char* report = nullptr;
  ASSERT_EQ(radicle_env_export_world_heightmap(env_, world, image.c_str(), &options, &report), RADICLE_STATUS_OK)
      << radicle_last_error();
  radicle_free_text(report);

  auto raw = read_bytes(image);
  ASSERT_EQ(raw.size(), 65u * 33u * 2u);
  raw[(33 - 1 - 5) * 65 * 2 + 40 * 2 + 1] = std::byte{0xFF};
  write_bytes(image, raw);

  ASSERT_EQ(radicle_plugin_import_world_heightmap(patch_, env_, world, image.c_str(), nullptr, 1, &report), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_NE(std::string(report).find("\"error\":\"CellLandInvalid\""), std::string::npos) << report;
  radicle_free_text(report);
}

TEST_F(HeightmapAbi, SetsCellLandHeightsAndPaintThroughThePatch) {
  const auto cell = key_of("Test.esp", 0x802);
  const std::vector<float> heights(1089, 88.0f);
  const auto empty = patch_bytes();
  int32_t status = 99;

  EXPECT_EQ(radicle_plugin_set_cell_land_heights(patch_, env_, cell, heights.data(), heights.size() - 1, &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(status, RADICLE_CELL_LAND_INVALID_VALUE);
  EXPECT_EQ(radicle_plugin_set_cell_land_heights(patch_, env_, key_of("Test.esp", 0xF00), heights.data(),
                                                 heights.size(), &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(status, RADICLE_CELL_LAND_CELL_MISSING);
  radicle_land_paint paint{};
  EXPECT_EQ(radicle_plugin_set_cell_land_paint(patch_, env_, cell, &paint, &status), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(status, RADICLE_CELL_LAND_INVALID_VALUE);
  EXPECT_EQ(patch_bytes(), empty);

  ASSERT_EQ(radicle_plugin_set_cell_land_heights(patch_, env_, cell, heights.data(), heights.size(), &status),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(status, RADICLE_CELL_LAND_EDITED);
  const auto raised = patch_bytes();
  EXPECT_NE(raised, empty);

  const std::vector<std::uint8_t> colors(3267, 7);
  paint.colors = colors.data();
  paint.color_count = colors.size();
  ASSERT_EQ(radicle_plugin_set_cell_land_paint(patch_, env_, cell, &paint, &status), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(status, RADICLE_CELL_LAND_EDITED);
  EXPECT_NE(patch_bytes(), raised);
}

TEST_F(HeightmapAbi, ReadsThePatchLandSoASecondSaveKeepsTheFirst) {
  const auto cell = key_of("Test.esp", 0x802);
  constexpr std::size_t middle = 16 * 33 + 16;
  int32_t status = 99;
  radicle_patch_land* land = nullptr;
  EXPECT_EQ(radicle_plugin_cell_land(patch_, env_, cell, &land), RADICLE_STATUS_NOT_FOUND);
  ASSERT_EQ(land, nullptr);

  std::vector<float> heights(1089, 88.0f);
  ASSERT_EQ(radicle_plugin_set_cell_land_heights(patch_, env_, cell, heights.data(), heights.size(), &status),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(radicle_plugin_cell_land(patch_, env_, cell, &land), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_STREQ(land->land.plugin, "Test.esp");
  EXPECT_EQ(land->land.local_id, 0x812u);
  ASSERT_EQ(land->heights.has_heights, 1);
  heights.assign(land->heights.heights, land->heights.heights + 1089);
  radicle_patch_land_free(land);
  EXPECT_FLOAT_EQ(heights[0], 88.0f);
  EXPECT_FLOAT_EQ(heights[middle], 88.0f);

  heights[middle] = 96.0f;
  ASSERT_EQ(radicle_plugin_set_cell_land_heights(patch_, env_, cell, heights.data(), heights.size(), &status),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const std::vector<std::uint8_t> colors(3267, 7);
  radicle_land_paint paint{};
  paint.colors = colors.data();
  paint.color_count = colors.size();
  ASSERT_EQ(radicle_plugin_set_cell_land_paint(patch_, env_, cell, &paint, &status), RADICLE_STATUS_OK)
      << radicle_last_error();

  ASSERT_EQ(radicle_plugin_cell_land(patch_, env_, cell, &land), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_FLOAT_EQ(land->heights.heights[0], 88.0f);
  EXPECT_FLOAT_EQ(land->heights.heights[middle], 96.0f);
  ASSERT_EQ(land->paint.color_count, colors.size());
  EXPECT_EQ(land->paint.colors[0], 7);
  radicle_patch_land_free(land);
}

}  // namespace
}  // namespace sec_test_c_api_cell_world_added
