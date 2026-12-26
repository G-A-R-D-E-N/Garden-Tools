#include "esm_test_helpers.hpp"
#include "fo4/c_api_authoring.h"
#include "fo4/c_api_placed_create.h"
#include "env_node_fixture.hpp"
#include "esm_exterior_authoring_fixture.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/forms/cell_relocate_doors.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "test_cell_abi_extras_fixture.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <variant>

namespace sec_test_cell_place_asset_1 {
using namespace test_cell_abi_extras_shared;
namespace {
constexpr float k_place_position[3] = {12.0f, 34.0f, 56.0f};
constexpr float k_place_rotation[3] = {0.25f, 0.5f, 0.75f};
radicle_place_asset_request at_cell(radicle_form_key base, radicle_form_key cell) {
  radicle_place_asset_request request{};
  request.base = base;
  request.cell = cell;
  std::copy_n(k_place_position, 3, request.position);
  std::copy_n(k_place_rotation, 3, request.rotation);
  return request;
}
radicle_place_asset_request at_grid(std::int32_t x, std::int32_t y) {
  auto request = at_cell({"Extras.esp", 0x2100}, {nullptr, 0});
  request.worldspace = {"Extras.esp", 0x803};
  request.grid_x = x;
  request.grid_y = y;
  return request;
}
}  // namespace
TEST_F(CellAbiTest, PlaceAssetIntoACellThePatchAlreadyOverrides) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  auto request = at_cell({"Extras.esp", 0x2100}, {"Extras.esp", 0x804});
  request.has_scale = 1;
  request.scale = 2.0f;
  radicle_form_key placed{};
  ASSERT_EQ(radicle_plugin_place_asset(patch.get(), env_, &request, &placed), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_NE(placed.plugin, nullptr);
  EXPECT_STREQ(placed.plugin, "Patch.esp");
  const auto placed_id = placed.local_id;
  reload_env(patch.get());
  radicle_cell_view* view = nullptr;
  ASSERT_EQ(radicle_env_cell_view(env_, {"Extras.esp", 0x804}, &view), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_cell_reference reference{};
  ASSERT_TRUE(find_reference(view, "Patch.esp", placed_id, reference));
  EXPECT_STREQ(reference.record_type, "PlacedObject");
  ASSERT_EQ(reference.has_base, 1);
  EXPECT_STREQ(reference.base.plugin, "Extras.esp");
  EXPECT_EQ(reference.base.local_id, 0x2100u);
  EXPECT_EQ(reference.position[0], 12.0f);
  EXPECT_EQ(reference.position[2], 56.0f);
  EXPECT_EQ(reference.rotation[1], 0.5f);
  EXPECT_EQ(reference.scale, 2.0f);
  radicle_cell_view_free(view);
}
TEST_F(CellAbiTest, PlaceAssetIntoAMastersCellCopiesTheCellAsAnOverride) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  radicle_record_info before_info{};
  ASSERT_EQ(radicle_record_get_info(env_, winner(0x800), &before_info), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(before_info.plugin_index, 0u);
  radicle_form_key placed{};
  const auto request = at_cell({"Extras.esp", 0x2100}, {"Extras.esp", 0x800});
  ASSERT_EQ(radicle_plugin_place_asset(patch.get(), env_, &request, &placed), RADICLE_STATUS_OK) << radicle_last_error();
  const auto placed_id = placed.local_id;
  reload_env(patch.get());
  radicle_record_info after_info{};
  ASSERT_EQ(radicle_record_get_info(env_, winner(0x800), &after_info), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(after_info.plugin_index, 1u);
  radicle_cell_view* view = nullptr;
  ASSERT_EQ(radicle_env_cell_view(env_, {"Extras.esp", 0x800}, &view), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_cell_reference reference{};
  ASSERT_TRUE(find_reference(view, "Patch.esp", placed_id, reference));
  EXPECT_EQ(reference.base.local_id, 0x2100u);
  EXPECT_EQ(reference.scale, 1.0f);
  radicle_cell_view_free(view);
}
TEST_F(CellAbiTest, PlaceAssetIntoACellThePatchOwnsNeedsNoOverride) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  radicle_form_key own_cell{};
  ASSERT_EQ(radicle_plugin_create_interior_cell(patch.get(), "OwnedCell", &own_cell), RADICLE_STATUS_OK) << radicle_last_error();
  const std::string own_plugin = own_cell.plugin;
  const auto own_id = own_cell.local_id;
  radicle_form_key placed{};
  auto request = at_cell({"Extras.esp", 0x2100}, own_cell);
  request.persistent = 1;
  ASSERT_EQ(radicle_plugin_place_asset(patch.get(), env_, &request, &placed), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(own_plugin, "Patch.esp");
  const auto placed_id = placed.local_id;
  reload_env(patch.get());
  radicle_cell_view* view = nullptr;
  ASSERT_EQ(radicle_env_cell_view(env_, {own_plugin.c_str(), own_id}, &view), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_cell_reference reference{};
  ASSERT_TRUE(find_reference(view, "Patch.esp", placed_id, reference));
  EXPECT_EQ(reference.persistent, 1);
  radicle_cell_view_free(view);
}
TEST_F(CellAbiTest, PlaceAssetFindsAnExteriorCellByWorldspaceAndGrid) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  auto request = at_grid(1, 2);
  const float position[3] = {5000.0f, 9000.0f, 10.0f};
  std::copy_n(position, 3, request.position);
  radicle_form_key placed{};
  ASSERT_EQ(radicle_plugin_place_asset(patch.get(), env_, &request, &placed), RADICLE_STATUS_OK) << radicle_last_error();
  const auto placed_id = placed.local_id;
  reload_env(patch.get());
  radicle_cell_view* view = nullptr;
  ASSERT_EQ(radicle_env_cell_view(env_, {"Extras.esp", 0x810}, &view), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_cell_reference reference{};
  ASSERT_TRUE(find_reference(view, "Patch.esp", placed_id, reference));
  EXPECT_EQ(reference.position[0], 5000.0f);
  radicle_cell_view_free(view);
}
// Regression: a CELL created in the patch after env was loaded must be found by its grid.
TEST_F(CellAbiTest, PlaceAssetFindsAGridCellThatOnlyThePatchHas) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  radicle_exterior_cell_creation creation{};
  creation.worldspace = {"Extras.esp", 0x803};
  creation.x = 3;
  creation.y = 4;
  creation.flags = 0x0002;
  radicle_form_key added{};
  ASSERT_EQ(radicle_plugin_create_exterior_cell(patch.get(), &creation, &added), RADICLE_STATUS_OK) << radicle_last_error();
  const auto added_id = added.local_id;
  auto request = at_grid(3, 4);
  const float position[3] = {13000.0f, 17000.0f, 56.0f};
  std::copy_n(position, 3, request.position);
  radicle_form_key placed{};
  ASSERT_EQ(radicle_plugin_place_asset(patch.get(), env_, &request, &placed), RADICLE_STATUS_OK) << radicle_last_error();
  const auto placed_id = placed.local_id;
  reload_env(patch.get());
  radicle_cell_view* view = nullptr;
  ASSERT_EQ(radicle_env_cell_view(env_, {"Patch.esp", added_id}, &view), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_cell_reference reference{};
  EXPECT_TRUE(find_reference(view, "Patch.esp", placed_id, reference));
  radicle_cell_view_free(view);
}
// Regression: an NPC_ base must become an ACHR and a base from an unlisted plugin must add it as a master.
TEST_F(CellAbiTest, PlaceAssetPlacesAnActorAndAddsTheBasesMaster) {
  radicle_plugin* created = nullptr;
  ASSERT_EQ(radicle_plugin_create("Fresh.esp", &created), RADICLE_STATUS_OK) << radicle_last_error();
  PluginHandle fresh(created, &radicle_plugin_destroy);
  radicle_form_key own_cell{};
  ASSERT_EQ(radicle_plugin_create_interior_cell(fresh.get(), "FreshCell", &own_cell), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_form_key person{};
  ASSERT_EQ(radicle_plugin_create_record(fresh.get(), "NPC_", "PlacedPerson", &person), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_form_key actor{}, prop{};
  const radicle_form_key cell{"Fresh.esp", own_cell.local_id};
  const auto place_person = at_cell({"Fresh.esp", person.local_id}, cell);
  ASSERT_EQ(radicle_plugin_place_asset(fresh.get(), env_, &place_person, &actor), RADICLE_STATUS_OK) << radicle_last_error();
  const auto actor_id = actor.local_id;
  const auto place_prop = at_cell({"Extras.esp", 0x2100}, cell);
  ASSERT_EQ(radicle_plugin_place_asset(fresh.get(), env_, &place_prop, &prop), RADICLE_STATUS_OK) << radicle_last_error();
  const auto path = root_ / "Fresh.esp";
  ASSERT_EQ(radicle_plugin_write_file(fresh.get(), utf8_text(path).c_str()), RADICLE_STATUS_OK) << radicle_last_error();
  const auto saved = fo4::read_plugin_file(path);
  ASSERT_EQ(saved.header.masters.size(), 1u);
  EXPECT_EQ(saved.header.masters.front().key.filename(), "Extras.esp");
  const auto* reference = fo4::find_record(saved, fo4::FormKey{saved.key, fo4::LocalFormId{actor_id}});
  ASSERT_NE(reference, nullptr);
  EXPECT_EQ(reference->header.signature.to_string(), "ACHR");
}
TEST_F(CellAbiTest, PlaceAssetRefusesBadInputWithoutChange) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  const auto before = patch_bytes(patch.get());
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float inf = std::numeric_limits<float>::infinity();
  const float nan_position[3] = {1.0f, nan, 3.0f};
  const float inf_rotation[3] = {inf, 0.0f, 0.0f};
  const float outside_grid[3] = {5000.0f, 100.0f, 0.0f};
  const float zero_scale = 0.0f;
  const float nan_scale = nan;
  const radicle_form_key stat{"Extras.esp", 0x2100};
  const radicle_form_key cell{"Extras.esp", 0x800};
  const radicle_form_key none{nullptr, 0};
  radicle_form_key placed{};
  const auto place = [&](radicle_form_key base, radicle_form_key target, radicle_form_key world, const float* position,
                         const float* rotation, const float* scale) {
    radicle_place_asset_request request{};
    request.base = base;
    request.cell = target;
    request.worldspace = world;
    request.grid_x = 1;
    request.grid_y = 2;
    std::copy_n(position, 3, request.position);
    std::copy_n(rotation, 3, request.rotation);
    if (scale != nullptr) {
      request.has_scale = 1;
      request.scale = *scale;
    }
    return radicle_plugin_place_asset(patch.get(), env_, &request, &placed);
  };
  EXPECT_EQ(place({"Extras.esp", 0x9999}, cell, none, k_place_position, k_place_rotation, nullptr), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(place({"Extras.esp", 0x2400}, cell, none, k_place_position, k_place_rotation, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(place(stat, {"Extras.esp", 0x9999}, none, k_place_position, k_place_rotation, nullptr), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(place(stat, {"Extras.esp", 0x803}, none, k_place_position, k_place_rotation, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(place(stat, none, none, k_place_position, k_place_rotation, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(place({nullptr, 0}, cell, none, k_place_position, k_place_rotation, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(place({"Unseen.esp", 0x2100}, cell, none, k_place_position, k_place_rotation, nullptr), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_create_placed_actor(patch.get(), {"Unseen.esp", 0x800}, stat, k_place_position, k_place_rotation, 0, 0, &placed),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(place(stat, cell, none, nan_position, k_place_rotation, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(place(stat, cell, none, k_place_position, inf_rotation, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(place(stat, cell, none, k_place_position, k_place_rotation, &zero_scale), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(place(stat, cell, none, k_place_position, k_place_rotation, &nan_scale), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(place(stat, none, {"Extras.esp", 0x803}, outside_grid, k_place_rotation, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  const auto far_grid = at_grid(50, 50);
  EXPECT_EQ(radicle_plugin_place_asset(patch.get(), env_, &far_grid, &placed), RADICLE_STATUS_NOT_FOUND);
  const auto valid = at_cell(stat, cell);
  EXPECT_EQ(radicle_plugin_place_asset(nullptr, env_, &valid, &placed), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_place_asset(patch.get(), nullptr, &valid, &placed), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_place_asset(patch.get(), env_, nullptr, &placed), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_place_asset(patch.get(), env_, &valid, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(patch_bytes(patch.get()), before);
}
TEST(PlaceAssetBases, PlaceableTypesAreAnObjectSubsetOfTheXEditBaseList) {
  for (const char* name : {"STAT", "NPC_", "WEAP", "LVLI", "SCOL"}) {
    EXPECT_TRUE(fo4::forms::is_placeable_base(fo4::Signature::from_string(name))) << name;
    EXPECT_TRUE(fo4::schema::is_sig_base_object(fo4::Signature::from_string(name))) << name;
  }
  for (const char* name : {"CMPO", "LVLN", "TXST", "FLST", "CELL", "REFR"}) {
    EXPECT_FALSE(fo4::forms::is_placeable_base(fo4::Signature::from_string(name))) << name;
  }
}
}  // namespace sec_test_cell_place_asset_1

