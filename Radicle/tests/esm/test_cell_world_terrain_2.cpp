#include "esm_test_helpers.hpp"
#include "env_node_fixture.hpp"
#include "esm_exterior_authoring_fixture.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/cell_relocate_doors.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "test_cell_abi_extras_fixture.hpp"
#include <cmath>
#include <limits>
#include <variant>

namespace sec_test_cell_abi_extras_p1 {
using namespace test_cell_abi_extras_shared;
TEST_F(CellAbiTest, ExposesCellMembersLightingTailAndPackedLists) {
  const radicle_record* record = winner(0x800);
  ASSERT_NE(record, nullptr);
  radicle_cell_info info{};
  ASSERT_EQ(radicle_cell_get_info(env_, record, &info), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(info.has_previs_timestamp, 1);
  EXPECT_EQ(info.previs_timestamp, 0x1234u);
  EXPECT_EQ(info.has_precombined_timestamp, 1);
  EXPECT_EQ(info.precombined_timestamp, 0x5678u);
  EXPECT_STREQ(info.acoustic_space.plugin, "Extras.esp");
  EXPECT_EQ(info.acoustic_space.local_id, 0xE00u);
  EXPECT_EQ(info.music_type.local_id, 0xF00u);
  EXPECT_EQ(info.sky_weather_region.local_id, 0xD00u);
  EXPECT_EQ(info.god_rays.local_id, 0x1000u);
  EXPECT_EQ(info.lock_list.local_id, 0xB00u);
  EXPECT_EQ(info.owner.local_id, 0xA00u);
  EXPECT_EQ(info.has_owner_rank, 1);
  EXPECT_EQ(info.owner_rank, 3);
  EXPECT_EQ(info.has_exterior_lod, 1);
  EXPECT_EQ(info.exterior_lod_worldspace.local_id, 0xC00u);
  EXPECT_EQ(info.exterior_lod_offset[0], 1.5f);
  EXPECT_EQ(info.exterior_lod_offset[1], -2.5f);
  EXPECT_EQ(info.exterior_lod_offset[2], 3.5f);
  EXPECT_EQ(info.has_water_current_count, 1);
  EXPECT_EQ(info.water_current_count, 2u);
  ASSERT_NE(info.water_environment_map, nullptr);
  EXPECT_STREQ(info.water_environment_map, "water/current.dds");
  EXPECT_EQ(info.has_lighting, 1);
  EXPECT_EQ(info.lighting.fog_far, 4096.0f);
  EXPECT_EQ(info.lighting_tail.has_near_height, 1);
  EXPECT_EQ(info.lighting_tail.near_height_mid, 300.0f);
  EXPECT_EQ(info.lighting_tail.near_height_range, 400.0f);
  EXPECT_EQ(info.lighting_tail.has_high_fog_colors, 1);
  EXPECT_EQ(info.lighting_tail.fog_color_high_near.red, 0x10);
  EXPECT_EQ(info.lighting_tail.fog_color_high_near.green, 0x11);
  EXPECT_EQ(info.lighting_tail.fog_color_high_near.blue, 0x12);
  EXPECT_EQ(info.lighting_tail.fog_color_high_far.blue, 0x22);
  EXPECT_EQ(info.lighting_tail.has_high_density_scale, 1);
  EXPECT_EQ(info.lighting_tail.high_density_scale, 2.0f);
  EXPECT_EQ(info.lighting_tail.has_fog_scales, 1);
  EXPECT_EQ(info.lighting_tail.fog_near_scale, 3.0f);
  EXPECT_EQ(info.lighting_tail.fog_far_scale, 4.0f);
  EXPECT_EQ(info.lighting_tail.fog_high_near_scale, 5.0f);
  EXPECT_EQ(info.lighting_tail.fog_high_far_scale, 6.0f);
  EXPECT_EQ(info.lighting_tail.has_far_height, 1);
  EXPECT_EQ(info.lighting_tail.far_height_mid, 500.0f);
  EXPECT_EQ(info.lighting_tail.far_height_range, 600.0f);
  radicle_form_key* keys = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_cell_get_regions(env_, record, &keys, &count), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(count, 2u);
  EXPECT_STREQ(keys[0].plugin, "Extras.esp");
  EXPECT_EQ(keys[0].local_id, 0x900u);
  EXPECT_EQ(keys[1].local_id, 0x901u);
  radicle_free_form_keys(keys);
  keys = nullptr;
  ASSERT_EQ(radicle_cell_get_previs_references(env_, record, &keys, &count), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(count, 1u);
  EXPECT_STREQ(keys[0].plugin, "Extras.esp");
  EXPECT_EQ(keys[0].local_id, 0x910u);
  radicle_free_form_keys(keys);
  radicle_water_current* currents = nullptr;
  ASSERT_EQ(radicle_cell_get_water_currents(env_, record, &currents, &count), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(count, 2u);
  EXPECT_EQ(currents[0].velocity[2], 3.0f);
  EXPECT_EQ(currents[0].unnamed, 4.0f);
  EXPECT_EQ(currents[1].velocity[0], 5.0f);
  EXPECT_EQ(currents[1].unnamed, 8.0f);
  radicle_free_water_currents(currents);
}
TEST_F(CellAbiTest, ReportsShortTailsMalformedSubrecordsAndNonCells) {
  const radicle_record* short_tail = winner(0x801);
  ASSERT_NE(short_tail, nullptr);
  radicle_cell_info info{};
  ASSERT_EQ(radicle_cell_get_info(env_, short_tail, &info), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(info.lighting_tail.has_near_height, 1);
  EXPECT_EQ(info.lighting_tail.has_far_height, 0);
  EXPECT_EQ(info.lighting_tail.far_height_mid, 0.0f);
  EXPECT_EQ(info.lighting_tail.has_fog_scales, 1);
  EXPECT_EQ(info.water_environment_map, nullptr);
  radicle_form_key* keys = nullptr;
  size_t count = 7;
  ASSERT_EQ(radicle_cell_get_regions(env_, short_tail, &keys, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(keys, nullptr);
  EXPECT_EQ(count, 0u);
  radicle_water_current* currents = nullptr;
  ASSERT_EQ(radicle_cell_get_water_currents(env_, short_tail, &currents, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(currents, nullptr);
  EXPECT_EQ(count, 0u);
  const radicle_record* bad = winner(0x802);
  ASSERT_NE(bad, nullptr);
  EXPECT_EQ(radicle_cell_get_info(env_, bad, &info), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_cell_get_regions(env_, bad, &keys, &count), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(keys, nullptr);
  EXPECT_EQ(count, 0u);
  const radicle_record* world = winner(0x803);
  ASSERT_NE(world, nullptr);
  EXPECT_EQ(radicle_cell_get_info(env_, world, &info), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_cell_get_previs_references(env_, world, &keys, &count), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_cell_get_water_currents(env_, world, &currents, &count), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(currents, nullptr);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_cell_get_info(env_, nullptr, &info), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_cell_get_regions(env_, nullptr, &keys, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_cell_get_water_currents(env_, nullptr, nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_cell_get_info(env_, short_tail, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST_F(CellAbiTest, ResolveCellByKeyAndEditorId) {
  radicle_form_key key{};
  ASSERT_EQ(radicle_env_resolve_cell(env_, "Extras", &key), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_STREQ(key.plugin, "Extras.esp");
  EXPECT_EQ(key.local_id, 0x800u);
  ASSERT_EQ(radicle_env_resolve_cell(env_, "merged", &key), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(key.local_id, 0x804u);
  ASSERT_EQ(radicle_env_resolve_cell(env_, "000800:Extras.esp", &key), RADICLE_STATUS_OK);
  EXPECT_EQ(key.local_id, 0x800u);
  EXPECT_EQ(radicle_env_resolve_cell(env_, "NotACell", &key), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(key.plugin, nullptr);
  ASSERT_EQ(radicle_env_resolve_worldspace(env_, "NotACell", &key), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_STREQ(key.plugin, "Extras.esp");
  EXPECT_EQ(key.local_id, 0x803u);
  EXPECT_EQ(radicle_env_resolve_worldspace(env_, "Merged", &key), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_resolve_cell(env_, nullptr, &key), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST_F(CellAbiTest, FindCellAtGridNotFound) {
  radicle_form_key found{};
  EXPECT_EQ(radicle_env_find_cell_at_grid(env_, {"Extras.esp", 0x803}, 0, 0, &found), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(found.plugin, nullptr);
  EXPECT_EQ(radicle_env_find_cell_at_grid(env_, {"Extras.esp", 0x803}, 200, 0, &found), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_find_cell_at_grid(env_, {nullptr, 0}, 0, 0, &found), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST_F(CellAbiTest, FindCellAtGridReturnsHighestPluginCellSummary) {
  radicle_form_key found{};
  ASSERT_EQ(radicle_env_find_cell_at_grid(env_, {"Extras.esp", 0x803}, 1, 2, &found), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_STREQ(found.plugin, "Extras.esp");
  EXPECT_EQ(found.local_id, 0x810u);
  radicle_cell_view* view = nullptr;
  ASSERT_EQ(radicle_env_cell_view(env_, found, &view), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_cell_summary summary{};
  ASSERT_EQ(radicle_cell_view_summary(view, &summary), RADICLE_STATUS_OK);
  EXPECT_EQ(summary.interior, 0);
  EXPECT_EQ(summary.has_grid, 1);
  EXPECT_EQ(summary.grid_x, 1);
  EXPECT_EQ(summary.grid_y, 2);
  EXPECT_EQ(summary.has_worldspace, 1);
  EXPECT_STREQ(summary.worldspace.plugin, "Extras.esp");
  EXPECT_EQ(summary.worldspace.local_id, 0x803u);
  EXPECT_STREQ(summary.editor_id, "Field");
  EXPECT_EQ(summary.name_kind, RADICLE_NAME_INLINE);
  EXPECT_STREQ(summary.name_text, "Patch Name");
  EXPECT_EQ(summary.winning_plugin, 1u);
  radicle_cell_view_free(view);
}
TEST_F(CellAbiTest, CellViewReportsReferenceFlagsDecalAndMarkerBases) {
  radicle_cell_view* view = nullptr;
  ASSERT_EQ(radicle_env_cell_view(env_, {"Extras.esp", 0x810}, &view), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_cell_view_reference_count(view), 3u);
  radicle_cell_reference decal_ref{};
  ASSERT_EQ(radicle_cell_view_reference(view, 0, &decal_ref), RADICLE_STATUS_OK);
  EXPECT_EQ(decal_ref.key.local_id, 0x2401u);
  EXPECT_EQ(decal_ref.has_base, 1);
  EXPECT_EQ(decal_ref.persistent, 1);
  EXPECT_EQ(decal_ref.initially_disabled, 1);
  ASSERT_NE(decal_ref.base_info, nullptr);
  EXPECT_STREQ(decal_ref.base_info->type_name, "TextureSet");
  EXPECT_EQ(decal_ref.base_info->has_decal, 1);
  EXPECT_STREQ(decal_ref.base_info->decal_diffuse, "Decals\\Scorch.dds");
  EXPECT_EQ(decal_ref.base_info->has_decal_width, 1);
  EXPECT_EQ(decal_ref.base_info->decal_width, 64.0f);
  EXPECT_EQ(decal_ref.base_info->has_decal_height, 1);
  EXPECT_EQ(decal_ref.base_info->decal_height, 32.0f);
  EXPECT_EQ(decal_ref.base_info->editor_marker, 0);
  radicle_cell_reference marker_ref{};
  ASSERT_EQ(radicle_cell_view_reference(view, 1, &marker_ref), RADICLE_STATUS_OK);
  EXPECT_EQ(marker_ref.key.local_id, 0x2402u);
  EXPECT_EQ(marker_ref.persistent, 0);
  EXPECT_EQ(marker_ref.initially_disabled, 0);
  ASSERT_NE(marker_ref.base_info, nullptr);
  EXPECT_EQ(marker_ref.base_info->editor_marker, 1);
  EXPECT_EQ(marker_ref.base_info->has_decal, 0);
  radicle_cell_reference bare_ref{};
  ASSERT_EQ(radicle_cell_view_reference(view, 2, &bare_ref), RADICLE_STATUS_OK);
  EXPECT_EQ(bare_ref.key.local_id, 0x2403u);
  EXPECT_EQ(bare_ref.has_base, 0);
  EXPECT_EQ(bare_ref.base_info, nullptr);
  EXPECT_EQ(bare_ref.position[0], 500.0f);
  radicle_cell_view_free(view);
  radicle_cell_view* non_cell = nullptr;
  EXPECT_EQ(radicle_env_cell_view(env_, {"Extras.esp", 0x803}, &non_cell), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(non_cell, nullptr);
}
TEST_F(CellAbiTest, CellViewListsMergedReferencesAndBaseInfo) {
  radicle_cell_view* view = nullptr;
  ASSERT_EQ(radicle_env_cell_view(env_, {"Extras.esp", 0x804}, &view), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_NE(view, nullptr);
  radicle_cell_summary summary{};
  ASSERT_EQ(radicle_cell_view_summary(view, &summary), RADICLE_STATUS_OK);
  EXPECT_STREQ(summary.key.plugin, "Extras.esp");
  EXPECT_EQ(summary.key.local_id, 0x804u);
  EXPECT_STREQ(summary.editor_id, "Merged");
  EXPECT_EQ(summary.interior, 1);
  EXPECT_EQ(summary.winning_plugin, 1u);
  ASSERT_EQ(radicle_cell_view_reference_count(view), 3u);
  radicle_cell_reference first{};
  ASSERT_EQ(radicle_cell_view_reference(view, 0, &first), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_STREQ(first.key.plugin, "Extras.esp");
  EXPECT_EQ(first.key.local_id, 0x2001u);
  EXPECT_STREQ(first.record_type, "PlacedObject");
  EXPECT_EQ(first.winning_plugin, 0u);
  EXPECT_EQ(first.position[0], 10.0f);
  ASSERT_NE(first.base_info, nullptr);
  EXPECT_STREQ(first.base_info->type_name, "Static");
  EXPECT_STREQ(first.base_info->model_path, "Props\\Table.nif");
  radicle_cell_reference second{};
  ASSERT_EQ(radicle_cell_view_reference(view, 1, &second), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(second.key.local_id, 0x2002u);
  EXPECT_EQ(second.winning_plugin, 1u);
  EXPECT_EQ(second.position[0], 70.0f);
  ASSERT_NE(second.base_info, nullptr);
  EXPECT_STREQ(second.base_info->type_name, "StaticCollection");
  EXPECT_EQ(second.base_info->scol_part_count, 1u);
  radicle_scol_part part{};
  ASSERT_EQ(radicle_cell_view_scol_part(view, 1, 0, &part), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_STREQ(part.model_path, "Props\\Table.nif");
  ASSERT_EQ(part.placement_count, 2u);
  EXPECT_EQ(part.placements[1].position[0], 4.0f);
  EXPECT_EQ(part.placements[1].scale, 1.0f);
  radicle_cell_reference third{};
  ASSERT_EQ(radicle_cell_view_reference(view, 2, &third), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_STREQ(third.key.plugin, "Patch.esp");
  EXPECT_EQ(third.key.local_id, 3u);
  EXPECT_EQ(third.winning_plugin, 1u);
  EXPECT_EQ(third.position[0], 80.0f);
  ASSERT_NE(third.base_info, nullptr);
  EXPECT_STREQ(third.base_info->model_path, "Props\\Table.nif");
  EXPECT_EQ(radicle_cell_view_scol_part(view, 0, 0, &part), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_cell_view_free(view);
  radicle_base_object_info* info = nullptr;
  ASSERT_EQ(radicle_env_base_object_info(env_, {"Extras.esp", 0x2200}, &info), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_NE(info, nullptr);
  EXPECT_STREQ(info->signature, "SCOL");
  EXPECT_STREQ(info->type_name, "StaticCollection");
  ASSERT_EQ(info->scol_part_count, 1u);
  EXPECT_STREQ(info->scol_parts[0].model_path, "Props\\Table.nif");
  radicle_base_object_info_free(info);
}
TEST_F(CellAbiTest, CellViewFreeIsNullSafe) {
  radicle_cell_view_free(nullptr);
  radicle_base_object_info_free(nullptr);
  EXPECT_EQ(radicle_cell_view_reference_count(nullptr), 0u);
  radicle_cell_view* view = nullptr;
  EXPECT_EQ(radicle_env_cell_view(env_, {"Extras.esp", 0x9999}, &view), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(view, nullptr);
  radicle_base_object_info* info = nullptr;
  EXPECT_EQ(radicle_env_base_object_info(env_, {"Extras.esp", 0x9999}, &info), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(info, nullptr);
  ASSERT_EQ(radicle_env_cell_view(env_, {"Extras.esp", 0x804}, &view), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_cell_reference reference{};
  EXPECT_EQ(radicle_cell_view_reference(view, 3, &reference), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_scol_part part{};
  EXPECT_EQ(radicle_cell_view_scol_part(view, 2, 0, &part), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_cell_view_free(view);
}
TEST_F(CellAbiTest, EditPlacedReferenceWritesOverrideAndReadsBack) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  const auto before = patch_bytes(patch.get());
  radicle_placed_edit edit{};
  edit.has_transform = 1;
  edit.position[0] = 11.0f;
  edit.position[1] = 21.0f;
  edit.position[2] = 31.0f;
  edit.has_editor_id = 1;
  edit.editor_id = "Edited";
  radicle_placed_edit_result result{};
  ASSERT_EQ(radicle_plugin_edit_placed_reference(patch.get(), env_, {"Extras.esp", 0x2001}, &edit, &result), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(result.status, RADICLE_PLACED_EDIT_EDITED);
  EXPECT_STREQ(result.copied_from, "Extras.esp");
  EXPECT_EQ(result.relocated, 0);
  EXPECT_NE(patch_bytes(patch.get()), before);
  reload_env(patch.get());
  radicle_cell_view* view = nullptr;
  ASSERT_EQ(radicle_env_cell_view(env_, {"Extras.esp", 0x804}, &view), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_cell_reference reference{};
  ASSERT_TRUE(find_reference(view, "Extras.esp", 0x2001, reference));
  EXPECT_STREQ(reference.editor_id, "Edited");
  EXPECT_EQ(reference.position[0], 11.0f);
  EXPECT_EQ(reference.position[2], 31.0f);
  radicle_cell_view_free(view);
}
TEST_F(CellAbiTest, EditPlacedReferenceRefusalLeavesPatchUnchanged) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  const auto before = patch_bytes(patch.get());
  radicle_placed_edit edit{};
  edit.has_transform = 1;
  edit.position[0] = 500.0f;
  radicle_placed_edit_result result{};
  EXPECT_EQ(radicle_plugin_edit_placed_reference(patch.get(), env_, {"Extras.esp", 0x9999}, &edit, &result), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(result.status, RADICLE_PLACED_EDIT_REFERENCE_MISSING);
  EXPECT_EQ(result.copied_from, nullptr);
  EXPECT_EQ(patch_bytes(patch.get()), before);
  edit.has_primitive = 1;
  EXPECT_EQ(radicle_plugin_edit_placed_reference(patch.get(), env_, {"Extras.esp", 0x2001}, &edit, &result), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(result.status, RADICLE_PLACED_EDIT_FIELD_ABSENT);
  EXPECT_EQ(result.copied_from, nullptr);
  EXPECT_EQ(patch_bytes(patch.get()), before);
}
TEST_F(CellAbiTest, EditPlacedReferenceJsonWritesLockAndRefusesUnknownKeys) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  const auto before = patch_bytes(patch.get());
  const radicle_placed_edit edit{};
  radicle_placed_edit_result result{};
  const auto run = [&](const char* json) {
    return radicle_plugin_edit_placed_reference_json(patch.get(), env_, {"Extras.esp", 0x2001}, &edit, json, &result);
  };
  EXPECT_EQ(run(R"({"nope":1})"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(run(R"({"lock":{"level":300,"key":null,"flags":0}})"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(patch_bytes(patch.get()), before);
  ASSERT_EQ(run(R"({"lock":{"level":50,"key":null,"flags":0}})"), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_NE(patch_bytes(patch.get()), before);
}
TEST_F(CellAbiTest, ShownBaseRefusesAnOutgrownLockOrScriptEdit) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  const radicle_placed_edit edit{};
  radicle_placed_edit_result result{};
  const auto run = [&](const char* json) {
    return radicle_plugin_edit_placed_reference_json(patch.get(), env_, {"Extras.esp", 0x2001}, &edit, json, &result);
  };
  ASSERT_EQ(run(R"({"lock":{"level":50,"key":null,"flags":0},"shownBase":true})"), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(run(R"({"scriptStructure":[{"op":"addScript","name":"Trap"}],"shownBase":true})"), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto held = patch_bytes(patch.get());
  EXPECT_NE(run(R"({"lock":{"level":75,"key":null,"flags":0},"shownBase":true})"), RADICLE_STATUS_OK);
  EXPECT_NE(run(R"({"scriptStructure":[{"op":"removeScript","script":0}],"shownBase":true})"), RADICLE_STATUS_OK);
  EXPECT_EQ(patch_bytes(patch.get()), held);
  reload_env(patch.get());
  EXPECT_EQ(run(R"({"scriptStructure":[{"op":"addProperty","script":0,"name":"Count","type":"Int"}],"shownBase":true})"),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(run(R"({"scriptValues":[{"script":0,"property":0,"kind":"int","value":7}]})"), RADICLE_STATUS_OK)
      << radicle_last_error();
}
TEST_F(CellAbiTest, EditPlacedReferenceJsonRefusesBadLayerTeleportAndScriptExtras) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  const auto before = patch_bytes(patch.get());
  const radicle_placed_edit edit{};
  radicle_placed_edit_result result{};
  for (const char* json : {R"({"layer":"nonsense"})", R"({"teleport":{"flags":1}})", R"({"scriptValues":[]})",
                           R"({"scriptValues":[{"script":-1,"property":0,"kind":"int","value":1}]})",
                           R"({"scriptArrays":[{"script":0,"property":0,"op":"clear"}]})",
                           R"({"scriptStructure":[{"op":"addScript","name":""}]})"}) {
    EXPECT_NE(radicle_plugin_edit_placed_reference_json(patch.get(), env_, {"Extras.esp", 0x2001}, &edit, json, &result),
              RADICLE_STATUS_OK) << json;
  }
  EXPECT_EQ(patch_bytes(patch.get()), before);
}
TEST_F(CellAbiTest, SetCellEditorIdRenamesAndRefusesAnEmptyName) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  const auto before = patch_bytes(patch.get());
  radicle_cell_edit_status status = RADICLE_CELL_EDIT_CELL_MISSING;
  EXPECT_EQ(radicle_plugin_set_cell_editor_id(patch.get(), env_, {"Extras.esp", 0x804}, "", &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(patch_bytes(patch.get()), before);
  ASSERT_EQ(radicle_plugin_set_cell_editor_id(patch.get(), env_, {"Extras.esp", 0x804}, "RenamedCell", &status),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_CELL_EDIT_EDITED);
  EXPECT_NE(patch_bytes(patch.get()), before);
}
TEST_F(CellAbiTest, DeleteCellRemovesOnlyACellThePatchCreated) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  size_t references = 9, navmeshes = 9;
  EXPECT_EQ(radicle_plugin_delete_cell(patch.get(), env_, {"Extras.esp", 0x804}, &references, &navmeshes), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_form_key cell{};
  ASSERT_EQ(radicle_plugin_create_interior_cell(patch.get(), "Doomed", &cell), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_plugin_delete_cell(patch.get(), env_, cell, &references, &navmeshes), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(references + navmeshes, 0u);
}
TEST_F(CellAbiTest, DuplicatePlacedReferenceReturnsPatchKeyInSourceCell) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  radicle_duplicate_options options{};
  options.offset_position[0] = 5.0f;
  radicle_duplicate_status status = RADICLE_DUPLICATE_REFERENCE_MISSING;
  radicle_form_key created{};
  ASSERT_EQ(radicle_plugin_duplicate_placed_reference(patch.get(), env_, {"Extras.esp", 0x2001}, &options, &status, &created), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(status, RADICLE_DUPLICATE_DUPLICATED);
  ASSERT_NE(created.plugin, nullptr);
  EXPECT_STREQ(created.plugin, "Patch.esp");
  EXPECT_NE(created.local_id, 0x2001u);
  const std::string created_plugin = created.plugin;
  const auto created_id = created.local_id;
  reload_env(patch.get());
  radicle_cell_view* view = nullptr;
  ASSERT_EQ(radicle_env_cell_view(env_, {"Extras.esp", 0x804}, &view), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_cell_view_reference_count(view), 4u);
  radicle_cell_reference copy{};
  ASSERT_TRUE(find_reference(view, created_plugin, created_id, copy));
  EXPECT_EQ(copy.position[0], 15.0f);
  EXPECT_EQ(copy.position[1], 20.0f);
  radicle_cell_view_free(view);
}
TEST_F(CellAbiTest, SetPlacedPersistentRefilesInteriorReferenceAndRoundTrips) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  radicle_persistence_status status = RADICLE_PERSISTENCE_REFERENCE_MISSING;
  ASSERT_EQ(radicle_plugin_set_placed_persistent(patch.get(), env_, {"Extras.esp", 0x2001}, 1, &status), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_PERSISTENCE_CHANGED);
  const auto after_set = patch_bytes(patch.get());
  ASSERT_EQ(radicle_plugin_set_placed_persistent(patch.get(), env_, {"Extras.esp", 0x2001}, 1, &status), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_PERSISTENCE_UNCHANGED);
  EXPECT_EQ(patch_bytes(patch.get()), after_set);
  reload_env(patch.get());
  radicle_cell_view* view = nullptr;
  ASSERT_EQ(radicle_env_cell_view(env_, {"Extras.esp", 0x804}, &view), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_cell_view_reference_count(view), 3u);
  radicle_cell_reference moved{};
  ASSERT_TRUE(find_reference(view, "Extras.esp", 0x2001, moved));
  EXPECT_EQ(moved.persistent, 1);
  radicle_cell_view_free(view);
  ASSERT_EQ(radicle_plugin_set_placed_persistent(patch.get(), env_, {"Extras.esp", 0x2001}, 0, &status), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_PERSISTENCE_CHANGED);
  reload_env(patch.get());
  ASSERT_EQ(radicle_env_cell_view(env_, {"Extras.esp", 0x804}, &view), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_TRUE(find_reference(view, "Extras.esp", 0x2001, moved));
  EXPECT_EQ(moved.persistent, 0);
  radicle_cell_view_free(view);
}
TEST_F(CellAbiTest, SetPlacedPersistentCreatesWorldPersistentCellForExteriorReference) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  const radicle_record* persistent_cell = nullptr;
  ASSERT_EQ(radicle_env_find_persistent_exterior_cell(env_, {"Extras.esp", 0x803}, &persistent_cell), RADICLE_STATUS_NOT_FOUND);
  radicle_persistence_status status = RADICLE_PERSISTENCE_REFERENCE_MISSING;
  ASSERT_EQ(radicle_plugin_set_placed_persistent(patch.get(), env_, {"Extras.esp", 0x2402}, 1, &status), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_PERSISTENCE_CHANGED);
  reload_env(patch.get());
  radicle_record_info info{};
  ASSERT_EQ(radicle_record_get_info(env_, winner(0x2402), &info), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_NE(info.record_flags & 0x400u, 0u);
  int32_t group_type = -1;
  radicle_form_key container_world{};
  radicle_form_key container_cell{};
  ASSERT_EQ(radicle_record_get_container(env_, winner(0x2402), &group_type, &container_world, &container_cell), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(group_type, 8);  // GroupType::cell_persistent_children
  ASSERT_NE(container_cell.plugin, nullptr);
  EXPECT_STREQ(container_cell.plugin, "Patch.esp");
  EXPECT_EQ(container_world.local_id, 0x803u);
}
TEST_F(CellAbiTest, SetPlacedPersistentRefusesBadInputWithoutChange) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  const auto before = patch_bytes(patch.get());
  radicle_persistence_status status = RADICLE_PERSISTENCE_CHANGED;
  EXPECT_EQ(radicle_plugin_set_placed_persistent(patch.get(), env_, {"Extras.esp", 0x9999}, 1, &status), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(status, RADICLE_PERSISTENCE_REFERENCE_MISSING);
  EXPECT_EQ(radicle_plugin_set_placed_persistent(patch.get(), env_, {"Extras.esp", 0x804}, 1, &status), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(status, RADICLE_PERSISTENCE_NOT_A_PLACED_REFERENCE);
  EXPECT_EQ(radicle_plugin_set_placed_persistent(patch.get(), env_, {nullptr, 0}, 1, &status), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_placed_persistent(nullptr, env_, {"Extras.esp", 0x2001}, 1, &status), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_placed_persistent(patch.get(), env_, {"Extras.esp", 0x2001}, 1, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(patch_bytes(patch.get()), before);
}
TEST_F(CellAbiTest, DeleteReportsStatusAndDropsReferenceAfterReload) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  radicle_delete_status status = RADICLE_DELETE_REFERENCE_MISSING;
  ASSERT_EQ(radicle_plugin_delete_placed_reference(patch.get(), env_, {"Extras.esp", 0x2002}, &status), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_DELETE_MARKED_DELETED);
  const auto after_mark = patch_bytes(patch.get());
  EXPECT_EQ(radicle_plugin_delete_placed_reference(patch.get(), env_, {"Extras.esp", 0x2002}, &status), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(status, RADICLE_DELETE_ALREADY_DELETED);
  EXPECT_EQ(radicle_plugin_delete_placed_reference(patch.get(), env_, {"Extras.esp", 0x9999}, &status), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(status, RADICLE_DELETE_REFERENCE_MISSING);
  EXPECT_EQ(patch_bytes(patch.get()), after_mark);
  ASSERT_EQ(radicle_plugin_delete_placed_reference(patch.get(), env_, {"Patch.esp", 3}, &status), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_DELETE_DELETED);
  reload_env(patch.get());
  radicle_cell_view* view = nullptr;
  ASSERT_EQ(radicle_env_cell_view(env_, {"Extras.esp", 0x804}, &view), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_cell_view_reference_count(view), 1u);
  radicle_cell_reference remaining{};
  ASSERT_EQ(radicle_cell_view_reference(view, 0, &remaining), RADICLE_STATUS_OK);
  EXPECT_EQ(remaining.key.local_id, 0x2001u);
  radicle_cell_view_free(view);
}
TEST_F(CellAbiTest, CopyCellOverrideReportsStatusAndRefusals) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  radicle_plugin* source_plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(utf8_text(root_ / "Extras.esp").c_str(), &source_plugin), RADICLE_STATUS_OK) << radicle_last_error();
  PluginHandle source(source_plugin, &radicle_plugin_destroy);
  const auto before = patch_bytes(patch.get());
  radicle_cell_override_status status = RADICLE_CELL_OVERRIDE_INSERTED;
  EXPECT_EQ(radicle_plugin_copy_cell_override(patch.get(), source.get(), {"Extras.esp", 0x804}, &status), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_CELL_OVERRIDE_ALREADY_EXISTS);
  EXPECT_EQ(radicle_plugin_copy_cell_override(patch.get(), source.get(), {"Extras.esp", 0x803}, &status), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(status, RADICLE_CELL_OVERRIDE_NOT_A_CELL);
  EXPECT_EQ(radicle_plugin_copy_cell_override(patch.get(), source.get(), {"Extras.esp", 0x9999}, &status), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(status, RADICLE_CELL_OVERRIDE_SOURCE_MISSING);
  EXPECT_EQ(patch_bytes(patch.get()), before);
  ASSERT_EQ(radicle_plugin_copy_cell_override(patch.get(), source.get(), {"Extras.esp", 0x800}, &status), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_CELL_OVERRIDE_INSERTED);
  EXPECT_NE(patch_bytes(patch.get()), before);
}
TEST_F(CellAbiTest, EditCellWritesOverrideAndRefusesNonCells) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  radicle_cell_edit edit{};
  edit.has_water_height = 1;
  edit.water_height = 12.5f;
  radicle_cell_edit_status status = RADICLE_CELL_EDIT_CELL_MISSING;
  ASSERT_EQ(radicle_plugin_edit_cell(patch.get(), env_, {"Extras.esp", 0x800}, &edit, &status), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_CELL_EDIT_EDITED);
  const auto after = patch_bytes(patch.get());
  EXPECT_EQ(radicle_plugin_edit_cell(patch.get(), env_, {"Extras.esp", 0x803}, &edit, &status), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(status, RADICLE_CELL_EDIT_NOT_A_CELL);
  EXPECT_EQ(radicle_plugin_edit_cell(patch.get(), env_, {"Extras.esp", 0x9999}, &edit, &status), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(status, RADICLE_CELL_EDIT_CELL_MISSING);
  EXPECT_EQ(patch_bytes(patch.get()), after);
  reload_env(patch.get());
  const radicle_record* record = nullptr;
  ASSERT_EQ(radicle_env_winner(env_, {"Extras.esp", 0x800}, &record), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_cell_info info{};
  ASSERT_EQ(radicle_cell_get_info(env_, record, &info), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(info.has_water_height, 1);
  EXPECT_EQ(info.water_height, 12.5f);
  EXPECT_EQ(info.lighting.fog_far, 4096.0f);
}
TEST_F(CellAbiTest, EditCallsRejectNullArgumentsAndInvalidKeys) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  const auto before = patch_bytes(patch.get());
  radicle_placed_edit placed{};
  radicle_placed_edit_result placed_result{};
  EXPECT_EQ(radicle_plugin_edit_placed_reference(nullptr, env_, {"Extras.esp", 0x2001}, &placed, &placed_result), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_edit_placed_reference(patch.get(), env_, {"Extras.esp", 0x2001}, nullptr, &placed_result), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_edit_placed_reference(patch.get(), env_, {nullptr, 0}, &placed, &placed_result), RADICLE_STATUS_INVALID_ARGUMENT);
  placed.has_ownership = 1;
  placed.owner = {"Extras.esp", 0x1000000};
  EXPECT_EQ(radicle_plugin_edit_placed_reference(patch.get(), env_, {"Extras.esp", 0x2001}, &placed, &placed_result), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_form_key created{};
  EXPECT_EQ(radicle_plugin_duplicate_placed_reference(patch.get(), env_, {"Extras.esp", 0x2001}, nullptr, nullptr, &created), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_delete_status delete_status = RADICLE_DELETE_DELETED;
  EXPECT_EQ(radicle_plugin_delete_placed_reference(patch.get(), env_, {nullptr, 0}, &delete_status), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_cell_override_status override_status = RADICLE_CELL_OVERRIDE_INSERTED;
  EXPECT_EQ(radicle_plugin_copy_cell_override(patch.get(), patch.get(), {"Extras.esp", 0x800}, &override_status), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_cell_edit_status cell_status = RADICLE_CELL_EDIT_EDITED;
  EXPECT_EQ(radicle_plugin_edit_cell(patch.get(), env_, {"Extras.esp", 0x800}, nullptr, &cell_status), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(patch_bytes(patch.get()), before);
}
TEST_F(CellAbiTest, DuplicateIntoPatchOutsideEnvReturnsItsOwnName) {
  radicle_plugin* fresh = nullptr;
  ASSERT_EQ(radicle_plugin_create("Fresh.esp", &fresh), RADICLE_STATUS_OK) << radicle_last_error();
  PluginHandle patch(fresh, &radicle_plugin_destroy);
  radicle_duplicate_status status = RADICLE_DUPLICATE_REFERENCE_MISSING;
  radicle_form_key created{};
  ASSERT_EQ(radicle_plugin_duplicate_placed_reference(patch.get(), env_, {"Extras.esp", 0x2001}, nullptr, &status, &created), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(status, RADICLE_DUPLICATE_DUPLICATED);
  ASSERT_NE(created.plugin, nullptr);
  EXPECT_STREQ(created.plugin, "Fresh.esp");
  EXPECT_NE(created.local_id, 0u);
}
TEST_F(CellAbiTest, EditPlacedReferenceRefusesBadOwnersAndLockedFlags) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  const auto before = patch_bytes(patch.get());
  const auto refused = [&](const radicle_placed_edit& edit) {
    radicle_placed_edit_result result{};
    EXPECT_EQ(radicle_plugin_edit_placed_reference(patch.get(), env_, {"Extras.esp", 0x2001}, &edit, &result),
              RADICLE_STATUS_INVALID_ARGUMENT);
  };
  refused({.has_record_flags = 1, .record_flags = 0x400});
  refused({.has_record_flags = 1, .record_flags = 0x20});
  refused({.has_ownership = 1, .owner = {"Extras.esp", 0x3002}});
  refused({.has_ownership = 1, .owner = {"Extras.esp", 0xA00}});
  EXPECT_EQ(patch_bytes(patch.get()), before);
}
TEST_F(CellAbiTest, EditPlacedReferenceRoundTripsOwnershipLinksTeleportAndFlags) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  const radicle_linked_reference_edit links[] = {{{"Extras.esp", 0x910}, {"Extras.esp", 0x2002}}, {{"Extras.esp", 0x911}, {"Extras.esp", 0x2001}}};
  const radicle_placed_edit edit{
      .has_transform = 1, .position = {11.0f, 21.0f, 31.0f}, .rotation = {1.0f, 2.0f, 3.0f}, .has_scale = 1, .has_scale_value = 1, .scale = 2.5f,
      .has_editor_id = 1, .editor_id = "Edited", .has_record_flags = 1, .record_flags = 0x800, .has_comments = 1, .comments = "Round trip",
      .has_location_reference = 1, .location_reference = {"Extras.esp", 0x3005}, .has_ownership = 1, .owner = {"Extras.esp", 0x300B}, .no_crime = 1,
      .has_faction_rank = 1, .faction_rank = 7, .has_enable_parent = 1, .enable_parent = {"Extras.esp", 0x2002}, .enable_parent_flags = 1,
      .has_linked_references = 1, .linked_references = links, .linked_reference_count = 2, .has_teleport = 1, .teleport_door = {"Extras.esp", 0x2200},
      .teleport_position = {100.0f, 200.0f, 300.0f}, .teleport_rotation = {0.5f, 0.25f, 0.125f}, };
  radicle_placed_edit_result result{};
  ASSERT_EQ(radicle_plugin_edit_placed_reference(patch.get(), env_, {"Extras.esp", 0x2001}, &edit, &result), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(result.status, RADICLE_PLACED_EDIT_EDITED);
  reload_env(patch.get());
  radicle_placed_ref* ref = nullptr;
  ASSERT_EQ(radicle_placed_ref_decode(env_, winner(0x2001), &ref), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(ref->has_ownership, 1);
  EXPECT_STREQ(ref->owner.plugin, "Extras.esp");
  EXPECT_EQ(ref->owner.local_id, 0x300Bu);
  EXPECT_EQ(ref->has_no_crime, 1);
  EXPECT_EQ(ref->no_crime, 1);
  EXPECT_EQ(ref->has_faction_rank, 1);
  EXPECT_EQ(ref->faction_rank, 7);
  EXPECT_EQ(ref->has_enable_parent, 1);
  EXPECT_EQ(ref->enable_parent.local_id, 0x2002u);
  EXPECT_EQ(ref->has_enable_parent_flags, 1);
  EXPECT_EQ(ref->enable_parent_flags, 1);
  ASSERT_EQ(ref->linked_ref_count, 2u);
  EXPECT_EQ(ref->linked_refs[0].keyword.local_id, 0x910u);
  EXPECT_EQ(ref->linked_refs[0].reference.local_id, 0x2002u);
  EXPECT_EQ(ref->linked_refs[1].keyword.local_id, 0x911u);
  EXPECT_EQ(ref->linked_refs[1].reference.local_id, 0x2001u);
  EXPECT_EQ(ref->has_teleport, 1);
  EXPECT_EQ(ref->teleport_door.local_id, 0x2200u);
  EXPECT_EQ(ref->teleport_position[0], 100.0f);
  EXPECT_EQ(ref->teleport_position[2], 300.0f);
  EXPECT_EQ(ref->teleport_rotation[0], 0.5f);
  EXPECT_STREQ(ref->comments, "Round trip");
  EXPECT_EQ(ref->location_reference.local_id, 0x3005u);
  radicle_placed_ref_free(ref);
  radicle_cell_view* view = nullptr;
  ASSERT_EQ(radicle_env_cell_view(env_, {"Extras.esp", 0x804}, &view), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_cell_reference reference{};
  ASSERT_TRUE(find_reference(view, "Extras.esp", 0x2001, reference));
  EXPECT_STREQ(reference.editor_id, "Edited");
  EXPECT_EQ(reference.position[1], 21.0f);
  EXPECT_EQ(reference.rotation[2], 3.0f);
  EXPECT_EQ(reference.scale, 2.5f);
  EXPECT_EQ(reference.initially_disabled, 1);
  radicle_cell_view_free(view);
}
TEST_F(CellAbiTest, EditPlacedReferenceZeroScaleValueAndNullLinksClear) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  const radicle_placed_edit set{.has_scale = 1, .has_scale_value = 1, .scale = 2.5f, .has_location_reference = 1, .location_reference = {"Extras.esp", 0x3005},
                                .has_enable_parent = 1, .enable_parent = {"Extras.esp", 0x2002}, .enable_parent_flags = 1};
  radicle_placed_edit_result result{};
  ASSERT_EQ(radicle_plugin_edit_placed_reference(patch.get(), env_, {"Extras.esp", 0x2001}, &set, &result), RADICLE_STATUS_OK) << radicle_last_error();
  reload_env(patch.get());
  const radicle_placed_edit clear{.has_scale = 1, .has_location_reference = 1, .has_enable_parent = 1};
  ASSERT_EQ(radicle_plugin_edit_placed_reference(patch.get(), env_, {"Extras.esp", 0x2001}, &clear, &result), RADICLE_STATUS_OK) << radicle_last_error();
  reload_env(patch.get());
  radicle_placed_ref* ref = nullptr;
  ASSERT_EQ(radicle_placed_ref_decode(env_, winner(0x2001), &ref), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(ref->has_scale, 0);
  EXPECT_EQ(ref->has_enable_parent, 0);
  EXPECT_EQ(ref->enable_parent.plugin, nullptr);
  EXPECT_EQ(ref->location_reference.plugin, nullptr);
  radicle_placed_ref_free(ref);
}
TEST_F(CellAbiTest, EditCellRoundTripsEveryLightingFieldLinksAndRegions) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  const radicle_form_key regions[] = {{"Extras.esp", 0x3008}, {"Extras.esp", 0x3009}};
  const radicle_cell_edit edit{
      .has_flags = 1, .flags = 0x0003, .has_lighting = 1,
      .lighting = {1, {1, 2, 3}, 1, {4, 5, 6}, 1, {7, 8, 9}, 1, 10.5f, 1, 2048.5f, 1, 45, 1, 90, 1, 0.25f, 1, 512.0f, 1, 1.5f}, .has_lighting_template = 1,
      .lighting_template = {"Extras.esp", 0x3001}, .has_water_height = 1, .water_height = 12.5f, .has_water = 1, .water = {"Extras.esp", 0x3002},
      .has_image_space = 1, .image_space = {"Extras.esp", 0x3003}, .has_encounter_zone = 1, .encounter_zone = {"Extras.esp", 0x3004}, .has_location = 1,
      .location = {"Extras.esp", 0x3005}, .has_acoustic_space = 1, .acoustic_space = {"Extras.esp", 0x3006}, .has_music_type = 1,
      .music_type = {"Extras.esp", 0x3007}, .has_sky_weather_region = 1, .sky_weather_region = {"Extras.esp", 0x3008}, .has_god_rays = 1,
      .god_rays = {"Extras.esp", 0x300A}, .has_lock_list = 1, .lock_list = {"Extras.esp", 0x300C}, .has_owner = 1, .owner = {"Extras.esp", 0x300B},
      .has_owner_rank = 1, .owner_rank = 4, .has_regions = 1, .regions = regions, .region_count = 2, };
  radicle_cell_edit_status status = RADICLE_CELL_EDIT_CELL_MISSING;
  ASSERT_EQ(radicle_plugin_edit_cell(patch.get(), env_, {"Extras.esp", 0x800}, &edit, &status), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_CELL_EDIT_EDITED);
  reload_env(patch.get());
  radicle_cell_info info{};
  ASSERT_EQ(radicle_cell_get_info(env_, winner(0x800), &info), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(info.flags, 3u);
  ASSERT_EQ(info.has_lighting, 1);
  EXPECT_EQ(info.lighting.ambient.red, 1);
  EXPECT_EQ(info.lighting.ambient.blue, 3);
  EXPECT_EQ(info.lighting.directional.green, 5);
  EXPECT_EQ(info.lighting.fog_near_color.red, 7);
  EXPECT_EQ(info.lighting.fog_near, 10.5f);
  EXPECT_EQ(info.lighting.fog_far, 2048.5f);
  EXPECT_EQ(info.lighting.directional_rotation_xy, 45);
  EXPECT_EQ(info.lighting.directional_rotation_z, 90);
  EXPECT_EQ(info.lighting.directional_fade, 0.25f);
  EXPECT_EQ(info.lighting.fog_clip_distance, 512.0f);
  EXPECT_EQ(info.lighting.fog_power, 1.5f);
  EXPECT_STREQ(info.lighting_template.plugin, "Extras.esp");
  EXPECT_EQ(info.lighting_template.local_id, 0x3001u);
  EXPECT_EQ(info.water.local_id, 0x3002u);
  EXPECT_EQ(info.image_space.local_id, 0x3003u);
  EXPECT_EQ(info.encounter_zone.local_id, 0x3004u);
  EXPECT_EQ(info.location.local_id, 0x3005u);
  EXPECT_EQ(info.acoustic_space.local_id, 0x3006u);
  EXPECT_EQ(info.music_type.local_id, 0x3007u);
  EXPECT_EQ(info.sky_weather_region.local_id, 0x3008u);
  EXPECT_EQ(info.god_rays.local_id, 0x300Au);
  EXPECT_EQ(info.lock_list.local_id, 0x300Cu);
  EXPECT_EQ(info.owner.local_id, 0x300Bu);
  EXPECT_EQ(info.owner_rank, 4);
  EXPECT_EQ(info.water_height, 12.5f);
  radicle_form_key* keys = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_cell_get_regions(env_, winner(0x800), &keys, &count), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(count, 2u);
  EXPECT_EQ(keys[0].local_id, 0x3008u);
  EXPECT_EQ(keys[1].local_id, 0x3009u);
  radicle_free_form_keys(keys);
}
TEST_F(CellAbiTest, EditCellNullPluginClearsLinkAndRegions) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  const radicle_cell_edit edit{.has_acoustic_space = 1, .acoustic_space = {nullptr, 0}, .has_regions = 1, .regions = nullptr, .region_count = 0};
  radicle_cell_edit_status status = RADICLE_CELL_EDIT_CELL_MISSING;
  ASSERT_EQ(radicle_plugin_edit_cell(patch.get(), env_, {"Extras.esp", 0x800}, &edit, &status), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_CELL_EDIT_EDITED);
  reload_env(patch.get());
  radicle_cell_info info{};
  ASSERT_EQ(radicle_cell_get_info(env_, winner(0x800), &info), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(info.acoustic_space.plugin, nullptr);
  EXPECT_EQ(info.acoustic_space.local_id, 0u);
  EXPECT_EQ(info.music_type.local_id, 0xF00u);
  radicle_form_key* keys = nullptr;
  size_t count = 7;
  ASSERT_EQ(radicle_cell_get_regions(env_, winner(0x800), &keys, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(keys, nullptr);
}
}  // namespace sec_test_cell_abi_extras_p1

namespace sec_test_exterior_cell_creation_teleports {
namespace {
using namespace fo4::test::exterior_cell;
// A far door that lands the player in a moved cell must follow the cell, or it teleports to empty space at the old coordinate.
TEST(ExteriorCellTeleports, TranslatesFarDoorTeleportsIntoTheMovedCellAndCopiesThemIntoThePatch) {
  auto fixture = door_fixture( {far_door(k_far_door_form_id, xtel_data(k_door_form_id, k_xtel_x, k_xtel_y)), far_door(k_far_persistent_door_form_id,
                xtel_data(k_persistent_door_form_id, k_xtel_x, k_xtel_y)), far_door(k_far_unrelated_door_form_id,
                xtel_data(k_missing_door_form_id, k_xtel_x, k_xtel_y))});
  const auto master_before = fo4::write_plugin(fixture.master);
  ASSERT_EQ(fo4::forms::relocate_exterior_cell(fixture.patch, door_key(k_placed_cell_form_id), -33, 32).status, fo4::forms::CellRelocateStatus::relocated);
  const auto result = fo4::forms::translate_incoming_teleports( fixture.patch, fixture.env, door_key(k_placed_cell_form_id), -34, 30);
  ASSERT_EQ(result.status, fo4::forms::TeleportTranslateStatus::translated);
  EXPECT_EQ(result.updated, 2u);
  const auto moved_x = k_xtel_x + -34.0f * 4096.0f;
  const auto moved_y = k_xtel_y + 30.0f * 4096.0f;
  EXPECT_EQ(xtel_of(fixture.patch, k_far_door_form_id), xtel_data(k_door_form_id, moved_x, moved_y));
  EXPECT_EQ(xtel_of(fixture.patch, k_far_persistent_door_form_id), xtel_data(k_persistent_door_form_id, moved_x, moved_y));
  EXPECT_EQ(fo4::find_record(fixture.patch, door_key(k_far_unrelated_door_form_id)), nullptr);
  EXPECT_NE(fo4::find_record(fixture.patch, door_key(k_far_cell_form_id)), nullptr);
  EXPECT_EQ(fo4::write_plugin(fixture.env.plugin(0)), master_before);
  const auto reread = fo4::read_plugin(fo4::write_plugin(fixture.patch), "Patch.esp");
  EXPECT_EQ(xtel_of(reread, k_far_door_form_id), xtel_data(k_door_form_id, moved_x, moved_y));
}
// An override already held by the patch must be edited in place; copying the winner over it would drop the patch edit.
TEST(ExteriorCellTeleports, EditsAFarDoorThePatchAlreadyOverridesInPlace) {
  auto patch_door = rec("REFR", k_far_door_form_id, {{"NAME", bytes_of({k_stat_form_id})}, {"XTEL", xtel_data(k_door_form_id, 7.5f, 8.5f)},
                         {"XSCL", floats({2.0f})}, {"DATA", floats({1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f})}}, k_persistent_flag);
  auto fixture = door_fixture( {far_door(k_far_door_form_id, xtel_data(k_door_form_id, k_xtel_x, k_xtel_y))}, {std::move(patch_door)});
  ASSERT_EQ(fo4::forms::relocate_exterior_cell(fixture.patch, door_key(k_placed_cell_form_id), -33, 32).status, fo4::forms::CellRelocateStatus::relocated);
  const auto result = fo4::forms::translate_incoming_teleports( fixture.patch, fixture.env, door_key(k_placed_cell_form_id), -34, 30);
  ASSERT_EQ(result.status, fo4::forms::TeleportTranslateStatus::translated);
  EXPECT_EQ(result.updated, 1u);
  EXPECT_EQ(count_records(fixture.patch, k_far_door_form_id), 1u);
  EXPECT_EQ(xtel_of(fixture.patch, k_far_door_form_id), xtel_data(k_door_form_id, 7.5f + -34.0f * 4096.0f, 8.5f + 30.0f * 4096.0f));
  const auto* record = fo4::find_record(fixture.patch, door_key(k_far_door_form_id));
  ASSERT_NE(record, nullptr);
  const auto* scale = unique_subrecord(*record, "XSCL");
  ASSERT_NE(scale, nullptr);
  EXPECT_EQ(float_at(scale->data, 0), 2.0f);
}
// A teleport to a door that the move did not carry (here a master-only door of the cell) must keep its coordinates and leave the patch byte-identical.
TEST(ExteriorCellTeleports, LeavesTeleportsToDoorsThatDidNotMoveAndThePatchBytesUntouched) {
  auto fixture = door_fixture( {far_door(k_far_door_form_id, xtel_data(k_unmoved_door_form_id, k_xtel_x, k_xtel_y)), far_door(k_far_unrelated_door_form_id,
                xtel_data(k_missing_door_form_id, k_xtel_x, k_xtel_y))});
  ASSERT_EQ(fo4::forms::relocate_exterior_cell(fixture.patch, door_key(k_placed_cell_form_id), -33, 32).status, fo4::forms::CellRelocateStatus::relocated);
  const auto before = fo4::write_plugin(fixture.patch);
  const auto result = fo4::forms::translate_incoming_teleports( fixture.patch, fixture.env, door_key(k_placed_cell_form_id), -34, 30);
  EXPECT_EQ(result.status, fo4::forms::TeleportTranslateStatus::translated);
  EXPECT_EQ(result.updated, 0u);
  EXPECT_EQ(fo4::write_plugin(fixture.patch), before);
  EXPECT_EQ(fo4::find_record(fixture.patch, door_key(k_far_cell_form_id)), nullptr);
}
// An XTEL that cannot be translated must refuse and roll back the override copies made before it was reached.
TEST(ExteriorCellTeleports, RefusesAMalformedXtelAndRollsBackTheCopies) {
  auto short_xtel = xtel_data(k_door_form_id, k_xtel_x, k_xtel_y);
  short_xtel.resize(20);
  const auto infinite_xtel = xtel_data(k_door_form_id, std::numeric_limits<float>::infinity(), 0.0f);
  for (const auto& bad : {short_xtel, infinite_xtel}) {
    auto fixture = door_fixture({far_door(k_far_door_form_id, bad)});
    ASSERT_EQ(fo4::forms::relocate_exterior_cell(fixture.patch, door_key(k_placed_cell_form_id), -33, 32).status, fo4::forms::CellRelocateStatus::relocated);
    const auto before = fo4::write_plugin(fixture.patch);
    const auto result = fo4::forms::translate_incoming_teleports( fixture.patch, fixture.env, door_key(k_placed_cell_form_id), -34, 30);
    EXPECT_EQ(result.status, fo4::forms::TeleportTranslateStatus::malformed);
    EXPECT_EQ(fo4::write_plugin(fixture.patch), before);
  }
}
// A move there and back must restore the teleport bytes, or an undone move would leave doors off by a whole grid distance.
TEST(ExteriorCellTeleports, MovingTheCellBackRestoresTheTeleportBytes) {
  auto fixture = door_fixture( {far_door(k_far_door_form_id, xtel_data(k_door_form_id, k_xtel_x, k_xtel_y))});
  ASSERT_EQ(fo4::forms::relocate_exterior_cell(fixture.patch, door_key(k_placed_cell_form_id), -33, 32).status, fo4::forms::CellRelocateStatus::relocated);
  ASSERT_EQ(fo4::forms::translate_incoming_teleports(fixture.patch, fixture.env, door_key(k_placed_cell_form_id), -34, 30).updated, 1u);
  ASSERT_EQ(fo4::forms::relocate_exterior_cell(fixture.patch, door_key(k_placed_cell_form_id), 1, 2).status, fo4::forms::CellRelocateStatus::relocated);
  const auto result = fo4::forms::translate_incoming_teleports( fixture.patch, fixture.env, door_key(k_placed_cell_form_id), 34, -30);
  EXPECT_EQ(result.updated, 1u);
  EXPECT_EQ(xtel_of(fixture.patch, k_far_door_form_id), xtel_data(k_door_form_id, k_xtel_x, k_xtel_y));
}
TEST(ExteriorCellRelocation, UndoAndRedoOfAFarMoveAreByteExactWhileMovingBackRoundsWithinHalfAnUlp) {
  auto plugin = fo4::read_plugin( plugin_with_cell_contents( 1, 2, {}, {placed("REFR", 0x822, {10.1f, 20.3f, 30.0f, 0.0f, 0.0f, 0.0f})}), "Cells.esp");
  const auto before = fo4::write_plugin(plugin);
  fo4::PluginEditHistory history;
  history.record(plugin);
  ASSERT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), 110, -110).status, fo4::forms::CellRelocateStatus::relocated);
  const auto moved = fo4::write_plugin(plugin);
  ASSERT_NE(moved, before);
  const auto far_x = float_at(data_of(plugin, 0x822), 0);
  EXPECT_NE(static_cast<double>(far_x), static_cast<double>(10.1f) + 109.0 * 4096.0);
  auto undone = history.undo(plugin);
  ASSERT_TRUE(undone.has_value());
  EXPECT_EQ(fo4::write_plugin(*undone), before);
  auto redone = history.redo(*undone);
  ASSERT_TRUE(redone.has_value());
  EXPECT_EQ(fo4::write_plugin(*redone), moved);
  ASSERT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), 1, 2).status, fo4::forms::CellRelocateStatus::relocated);
  const auto back_x = float_at(data_of(plugin, 0x822), 0);
  const auto ulp = std::nextafter(far_x, std::numeric_limits<float>::infinity()) - far_x;
  EXPECT_NE(back_x, 10.1f);
  EXPECT_LE(std::fabs(back_x - 10.1f), ulp / 2.0f);
}
}  // namespace
}  // namespace sec_test_exterior_cell_creation_teleports
