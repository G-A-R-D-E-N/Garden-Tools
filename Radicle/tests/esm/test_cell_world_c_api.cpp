#include "esm_cell_world_abi_fixture.hpp"
#include "esm_cell_world_fixture.hpp"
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

namespace sec_test_c_api_cell_world_edit {
namespace {
using namespace fo4::test::cell_world_abi;
using namespace fo4::test::cell_edit;

TEST_F(CellWorldAbi, PastesEveryItemIntoTheTargetCellOrNone) {
  const auto cell = key_of("Base.esm", 0x802);
  radicle_paste_item items[2] = {{key_of("Base.esm", 0x812), {4200.0f, 8300.0f, 0.0f}, {0, 0, 0}},
                                 {key_of("Base.esm", 0x813), {4300.0f, 8300.0f, 0.0f}, {0, 0, 0}}};
  radicle_paste_status status{};
  std::size_t failed = 99;
  radicle_form_key* created = nullptr;
  ASSERT_EQ(radicle_plugin_paste_placed_references(patch_, env_, cell, items, 2, &status, &failed, &created),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_PASTE_PASTED);
  ASSERT_NE(created, nullptr);
  EXPECT_STREQ(created[0].plugin, "Edit.esp");
  EXPECT_NE(created[0].local_id, created[1].local_id);
  const auto after = snapshot();
  EXPECT_TRUE(has_reference(after, fo4::FormKey::parse("000802:Base.esm"), native_key(created[0])));
  EXPECT_TRUE(has_reference(after, fo4::FormKey::parse("000802:Base.esm"), native_key(created[1])));
  radicle_free_form_keys(created);

  const auto before = patch_bytes();
  items[1].reference = key_of("Base.esm", 0x999);
  EXPECT_EQ(radicle_plugin_paste_placed_references(patch_, env_, cell, items, 2, &status, &failed, &created),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(status, RADICLE_PASTE_REFERENCE_MISSING);
  EXPECT_EQ(failed, 1u);
  EXPECT_EQ(created, nullptr);
  EXPECT_EQ(patch_bytes(), before);

  EXPECT_EQ(radicle_plugin_paste_placed_references(patch_, env_, key_of(nullptr, 0), items, 2, &status, &failed, &created),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(CellWorldAbi, CollectsAndAppliesABatch) {
  EXPECT_EQ(radicle_batch_target_limit(), 2000u);
  radicle_batch_selection selection{};
  selection.scope = RADICLE_BATCH_SCOPE_CELL;
  selection.cell = key_of("Base.esm", 0x802);
  radicle_form_key* targets = nullptr;
  std::size_t count = 0;
  std::size_t cells = 0;
  ASSERT_EQ(radicle_env_collect_batch_targets(env_, &selection, &targets, &count, &cells), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(count, 5u);
  EXPECT_EQ(cells, 1u);
  radicle_free_form_keys(targets);

  selection.scope = RADICLE_BATCH_SCOPE_LOADED;
  EXPECT_EQ(radicle_env_collect_batch_targets(env_, &selection, &targets, &count, &cells),
            RADICLE_STATUS_INVALID_ARGUMENT);
  selection.scope = 7;
  EXPECT_EQ(radicle_env_collect_batch_targets(env_, &selection, &targets, &count, &cells),
            RADICLE_STATUS_INVALID_ARGUMENT);

  const radicle_form_key refs[] = {key_of("Base.esm", 0x812)};
  radicle_batch_action action{};
  action.has_persistent = 1;
  action.persistent = 1;
  std::size_t changed = 0;
  char** skipped = nullptr;
  std::size_t skipped_count = 0;
  ASSERT_EQ(radicle_plugin_apply_placed_batch(patch_, env_, refs, 1, &action, &changed, &skipped, &skipped_count),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(changed, 1u);
  EXPECT_EQ(skipped_count, 0u);
  radicle_free_string_array(skipped, skipped_count);
  EXPECT_NE(patch_bytes(), std::vector<std::byte>{});

  EXPECT_EQ(radicle_plugin_apply_placed_batch(patch_, env_, nullptr, 1, &action, &changed, &skipped, &skipped_count),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(CellWorldAbi, MovesAnExteriorCellOnlyWhenItChanges) {
  const auto cell = key_of("Base.esm", 0x803);
  radicle_cell_move_result result{};
  const auto empty = patch_bytes();
  ASSERT_EQ(radicle_plugin_move_cell_to_grid(patch_, env_, cell, 2, 2, &result), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(result.status, RADICLE_CELL_RELOCATE_UNCHANGED);
  EXPECT_EQ(result.relocated, 0);
  EXPECT_EQ(patch_bytes(), empty);

  EXPECT_EQ(radicle_plugin_move_cell_to_grid(patch_, env_, cell, 1, 2, &result), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(result.status, RADICLE_CELL_RELOCATE_DESTINATION_OCCUPIED);
  EXPECT_EQ(radicle_plugin_move_cell_to_grid(patch_, env_, key_of("Base.esm", 0x804), 9, 9, &result), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(result.status, RADICLE_CELL_RELOCATE_NOT_EXTERIOR);
  EXPECT_EQ(patch_bytes(), empty);

  ASSERT_EQ(radicle_plugin_move_cell_to_grid(patch_, env_, cell, 5, 6, &result), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(result.status, RADICLE_CELL_RELOCATE_RELOCATED);
  EXPECT_EQ(result.relocated, 1);
  EXPECT_EQ(result.navmesh_links_updated, 0);
  const auto after = snapshot();
  const auto* moved = fo4::find_record(after, fo4::FormKey::parse("000803:Base.esm"));
  ASSERT_NE(moved, nullptr);
  const auto grid = fo4::forms::cell_grid(*moved);
  ASSERT_TRUE(grid.has_value());
  EXPECT_EQ(grid->first, 5);
  EXPECT_EQ(grid->second, 6);
}

TEST_F(CellWorldAbi, PlansAndAppliesACellCleanup) {
  const auto cell = key_of("Base.esm", 0x802);
  const radicle_cleanup_options dedupe{RADICLE_CLEANUP_MODE_DEDUPE, 0, 0, 0};
  const radicle_cleanup_options unlimited{RADICLE_CLEANUP_MODE_EXCESS, 0, 0, 0};
  char* plan = nullptr;
  ASSERT_EQ(radicle_env_plan_cell_cleanup(env_, cell, &dedupe, &plan), RADICLE_STATUS_OK)
      << radicle_last_error();
  const std::string text = plan;
  radicle_free_text(plan);
  EXPECT_NE(text.find("\"duplicateOfSpecial\""), std::string::npos) << text;
  EXPECT_NE(text.find("000814:Base.esm"), std::string::npos) << text;

  const auto before = patch_bytes();
  EXPECT_EQ(radicle_env_plan_cell_cleanup(env_, cell, &unlimited, &plan), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_plan_cell_cleanup(env_, key_of("Base.esm", 0x9F0), &dedupe, &plan),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_plan_cell_cleanup(env_, key_of("Base.esm", 0x814), &dedupe, &plan),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(patch_bytes(), before);

  size_t deleted = 99;
  ASSERT_EQ(radicle_plugin_apply_cell_cleanup(patch_, env_, cell, &dedupe, &deleted), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_GE(deleted, 1u);
  EXPECT_NE(patch_bytes(), before);
}

TEST_F(CellWorldAbi, ValidatesAWorkshopSetupAgainstTheEnvironment) {
  radicle_workshop_setup setup{};
  setup.workbench = key_of("Base.esm", 0x9F0);
  setup.primitive_keyword = key_of("Base.esm", 0x813);
  char* report = nullptr;
  EXPECT_EQ(radicle_env_validate_workshop_setup(env_, &setup, &report), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(report, nullptr);
  setup.workbench = key_of("Base.esm", 0x814);
  ASSERT_EQ(radicle_env_validate_workshop_setup(env_, &setup, &report), RADICLE_STATUS_OK) << radicle_last_error();
  const std::string text = report;
  radicle_free_text(report);
  EXPECT_NE(text.find("\"issues\":[{"), std::string::npos) << text;
  setup.has_primitive_size = 1;
  setup.primitive_size[0] = -1.0f;
  EXPECT_EQ(radicle_env_validate_workshop_setup(env_, &setup, &report), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_validate_workshop_setup(nullptr, &setup, &report), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(CellWorldAbi, AuditsAndAppliesDuplicateReferencesInAPlugin) {
  const auto base_path = (dir_.path() / "Base.esm").string();
  radicle_plugin* base = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(base_path.c_str(), &base), RADICLE_STATUS_OK) << radicle_last_error();
  char* audit = nullptr;
  ASSERT_EQ(radicle_plugin_audit_cells(base, env_, 1, key_of("Base.esm", 0x802), 0, 0, &audit), RADICLE_STATUS_OK) << radicle_last_error();
  const std::string text = audit;
  radicle_free_text(audit);
  EXPECT_NE(text.find("000814:Base.esm"), std::string::npos) << text;

  size_t duplicates = 0;
  size_t identical = 0;
  ASSERT_EQ(radicle_plugin_apply_cell_audit(base, env_, 1, key_of("Base.esm", 0x802), 0, &duplicates, &identical), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_GE(duplicates, 1u);
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_plugin_write_bytes(base, &bytes, &size), RADICLE_STATUS_OK);
  std::vector<std::byte> written(size);
  std::memcpy(written.data(), bytes, size);
  radicle_free_bytes(bytes);
  EXPECT_NE(written, read_bytes(dir_.path() / "Base.esm"));
  radicle_plugin_destroy(base);
}

TEST_F(KitchenAbi, PlacesAnyBaseObjectAndOverridesTheCellItself) {
  const auto cell = key_of("Kitchen.esm", 0x800);
  const float position[3] = {4200.0f, 8300.0f, 16.0f};
  const float rotation[3] = {0.0f, 0.0f, 0.5f};
  radicle_form_key key{};
  ASSERT_EQ(radicle_plugin_place_reference(patch_, env_, cell, key_of("Kitchen.esm", 0x801), position, rotation, 0, 1, 1, 2.0f,
                                           "PlacedMisc", &key),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_STREQ(key.plugin, "Edit.esp");
  const auto after = snapshot();
  EXPECT_TRUE(has_reference(after, fo4::FormKey::parse("000800:Kitchen.esm"), native_key(key)));
  const auto* record = fo4::find_record(after, native_key(key));
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(record->header.signature, fo4::sig_refr);
  EXPECT_TRUE(record->header.flags.test(fo4::RecordFlags::initially_disabled));

  const auto before = patch_bytes();
  radicle_form_key none{};
  EXPECT_EQ(radicle_plugin_place_reference(patch_, env_, cell, key_of("Kitchen.esm", 0x800), position, rotation, 0, 0, 0, 1.0f, nullptr, &none),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_place_reference(patch_, env_, cell, key_of("Kitchen.esm", 0x9F0), position, rotation, 0, 0, 0, 1.0f, nullptr, &none),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_place_reference(patch_, env_, key_of("Kitchen.esm", 0x9F1), key_of("Kitchen.esm", 0x801), position, rotation, 0, 0, 0, 1.0f, nullptr, &none),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_place_reference(patch_, env_, cell, key_of("Kitchen.esm", 0x801), position, rotation, 0, 0, 1, 0.0f, nullptr, &none),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(patch_bytes(), before);
}

TEST_F(KitchenAbi, PlansACollectionAndRefusesBadRequests) {
  char* plan = nullptr;
  ASSERT_EQ(radicle_env_plan_collection(env_, R"({"kind":"scol","references":["000802:Kitchen.esm","000803:Kitchen.esm"]})", &plan),
            RADICLE_STATUS_OK) << radicle_last_error();
  const std::string text = plan;
  radicle_free_text(plan);
  EXPECT_NE(text.find("\"members\""), std::string::npos) << text;
  EXPECT_NE(text.find("\"refused\""), std::string::npos) << text;

  EXPECT_EQ(radicle_env_plan_collection(env_, R"({"kind":"zzz","references":[]})", &plan), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_plan_collection(env_, R"({"kind":"scol","references":["nonsense"]})", &plan), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_plan_collection(env_, "not json", &plan), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(plan, nullptr);

  const auto before = patch_bytes();
  char* result = nullptr;
  EXPECT_EQ(radicle_plugin_create_collection(patch_, env_, R"({"kind":"scol","references":["000802:Kitchen.esm"]})", &result),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_create_collection(patch_, env_, R"({"kind":"pkin","references":["000803:Kitchen.esm"]})", &result),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(patch_bytes(), before);

  ASSERT_EQ(radicle_plugin_create_collection(patch_, env_,
                                             R"({"kind":"pkin","editorId":"KitchenPack","references":["000803:Kitchen.esm"]})", &result),
            RADICLE_STATUS_OK) << radicle_last_error();
  const std::string created = result;
  radicle_free_text(result);
  EXPECT_NE(created.find("\"record\":\"0009"), std::string::npos) << created;
  EXPECT_NE(patch_bytes(), before);
}

TEST_F(KitchenAbi, CreatesAnAuthoredReferenceAndClearsMultibound) {
  char* result = nullptr;
  const char* request = R"({"kind":"room","cell":"000800:Kitchen.esm","base":"000801:Kitchen.esm","transform":{"x":10,"y":20,"z":30}})";
  ASSERT_EQ(radicle_plugin_create_authored_reference(patch_, env_, request, &result), RADICLE_STATUS_OK) << radicle_last_error();
  const std::string text = result;
  radicle_free_text(result);
  EXPECT_NE(text.find("\"reference\":\"0009"), std::string::npos) << text;
  EXPECT_NE(text.find(":Edit.esp"), std::string::npos) << text;

  const auto before = patch_bytes();
  EXPECT_EQ(radicle_plugin_create_authored_reference(patch_, env_, R"({"kind":"nope"})", &result), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_create_authored_reference(patch_, env_, R"({"kind":"room","cell":"000800:Kitchen.esm","base":"000801:Kitchen.esm"})", &result),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_create_authored_reference(patch_, env_, R"({"kind":"primitive","cell":"000800:Kitchen.esm","base":"000801:Kitchen.esm","transform":{"x":0,"y":0,"z":0}})", &result),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(patch_bytes(), before);

  const radicle_form_key references[1] = {key_of("Kitchen.esm", 0x802)};
  size_t changed = 99;
  char* skipped = nullptr;
  ASSERT_EQ(radicle_plugin_assign_multibound(patch_, env_, 0, {nullptr, 0}, references, 1, &changed, &skipped), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_NE(skipped, nullptr);
  EXPECT_EQ(skipped[0], '[');
  radicle_free_text(skipped);
  EXPECT_EQ(radicle_plugin_assign_multibound(patch_, env_, 0, {nullptr, 0}, nullptr, 1, &changed, &skipped), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_assign_multibound(patch_, env_, 0, {nullptr, 0}, references, 0, &changed, &skipped), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(KitchenAbi, AuditsAPluginsCellsAndRefusesAnUnloadedPlugin) {
  const auto kitchen_path = (dir_.path() / "Kitchen.esm").string();
  radicle_plugin* kitchen = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(kitchen_path.c_str(), &kitchen), RADICLE_STATUS_OK) << radicle_last_error();
  char* audit = nullptr;
  ASSERT_EQ(radicle_plugin_audit_cells(kitchen, env_, 0, {nullptr, 0}, 0, 0, &audit), RADICLE_STATUS_OK) << radicle_last_error();
  const std::string text = audit;
  radicle_free_text(audit);
  EXPECT_NE(text.find("\"counts\""), std::string::npos) << text;
  EXPECT_NE(text.find("\"identicalOverrides\""), std::string::npos) << text;
  EXPECT_NE(text.find("\"truncated\":false"), std::string::npos) << text;
  ASSERT_EQ(radicle_plugin_audit_cells(kitchen, env_, 1, key_of("Kitchen.esm", 0x801), 0, 0, &audit), RADICLE_STATUS_OK);
  EXPECT_NE(std::string(audit).find("\"duplicates\":0"), std::string::npos) << audit;
  radicle_free_text(audit);
  EXPECT_EQ(radicle_plugin_audit_cells(kitchen, env_, 1, {nullptr, 0}, 0, 0, &audit), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_audit_cells(kitchen, env_, 0, {nullptr, 0}, 0, 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_plugin_destroy(kitchen);

  EXPECT_EQ(radicle_plugin_audit_cells(patch_, env_, 0, {nullptr, 0}, 0, 0, &audit), RADICLE_STATUS_NOT_FOUND);

  const auto before = patch_bytes();
  size_t duplicates = 99;
  size_t identical = 99;
  EXPECT_EQ(radicle_plugin_apply_cell_audit(patch_, env_, 0, {nullptr, 0}, 0, &duplicates, &identical), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(duplicates, 0u);
  EXPECT_EQ(patch_bytes(), before);
}

TEST_F(KitchenAbi, PlansAndAppliesASettlementBlueprint) {
  const auto path = (dir_.path() / "blueprint.json").string();
  {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << R"({"header":{"cell_plugin":"Kitchen.esm","cell_id":"000800","settlement_name":"Test","isInterior":1},"items":[
      {"name":"Crate","plugin_name":"Kitchen.esm","FormID":"000801","posX":10,"posY":20,"posZ":30,"rotX":0,"rotY":0,"rotZ":90,"Scale":1.5},
      {"name":"Gone","plugin_name":"Kitchen.esm","FormID":"0009F0","posX":0,"posY":0,"posZ":0,"rotX":0,"rotY":0,"rotZ":0},
      {"name":"Cell","plugin_name":"Kitchen.esm","FormID":"000800","posX":0,"posY":0,"posZ":0,"rotX":0,"rotY":0,"rotZ":0},
      {"name":"NoPos","plugin_name":"Kitchen.esm","FormID":"000801"}]})";
  }
  char* report = nullptr;
  ASSERT_EQ(radicle_env_plan_settlement_blueprint(env_, path.c_str(), 0, {nullptr, 0}, &report), RADICLE_STATUS_OK) << radicle_last_error();
  const std::string plan = report;
  radicle_free_text(report);
  EXPECT_NE(plan.find("\"placeCount\":1"), std::string::npos) << plan;
  EXPECT_NE(plan.find("\"baseOwners\":[\"Kitchen.esm\"]"), std::string::npos) << plan;
  EXPECT_NE(plan.find("\"skippedCount\":3"), std::string::npos) << plan;
  EXPECT_NE(plan.find("record_missing"), std::string::npos) << plan;
  EXPECT_NE(plan.find("not_placeable"), std::string::npos) << plan;
  EXPECT_NE(plan.find("bad_value"), std::string::npos) << plan;

  const auto before = patch_bytes();
  ASSERT_EQ(radicle_plugin_apply_settlement_blueprint(patch_, env_, path.c_str(), 0, {nullptr, 0}, &report), RADICLE_STATUS_OK)
      << radicle_last_error();
  const std::string applied = report;
  radicle_free_text(report);
  EXPECT_NE(applied.find("\"created\":1"), std::string::npos) << applied;
  EXPECT_NE(patch_bytes(), before);

  const auto after = patch_bytes();
  EXPECT_EQ(radicle_plugin_apply_settlement_blueprint(patch_, env_, path.c_str(), 1, key_of("Kitchen.esm", 0x9F1), &report),
            RADICLE_STATUS_NOT_FOUND);
  const auto missing = (dir_.path() / "missing.json").string();
  EXPECT_EQ(radicle_env_plan_settlement_blueprint(env_, missing.c_str(), 0, {nullptr, 0}, &report), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_plugin_apply_settlement_blueprint(patch_, env_, nullptr, 0, {nullptr, 0}, &report), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(patch_bytes(), after);
}

TEST(CellWorldNavmeshAbi, ChecksANavmeshAndAuditsAScope) {
  fo4::test::TempDataDir dir;
  dir.write("Navigation.esp", fo4::write_plugin(fo4::test::navmesh_writer_fixture()), 0);
  const auto path = (dir.path() / "Navigation.esp").string();
  const char* paths[] = {path.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();

  char* rows = nullptr;
  ASSERT_EQ(radicle_env_check_navmesh(env, key_of("Navigation.esp", 0x800), &rows), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_NE(rows, nullptr);
  EXPECT_EQ(rows[0], '[');
  radicle_free_text(rows);
  EXPECT_EQ(radicle_env_check_navmesh(env, key_of("Navigation.esp", 0x813), &rows), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_check_navmesh(env, key_of("Navigation.esp", 0x9F0), &rows), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_check_navmesh(nullptr, key_of("Navigation.esp", 0x800), &rows), RADICLE_STATUS_INVALID_ARGUMENT);

  char* audit = nullptr;
  EXPECT_EQ(radicle_env_audit_navmeshes(env, key_of("Navigation.esp", 0x800), 0, &audit), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_audit_navmeshes(env, key_of("Navigation.esp", 0x800), 1, &audit), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_audit_navmeshes(env, key_of("Navigation.esp", 0x800), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(env);
}

TEST(CellWorldNavmeshAbi, ReportsTheNavmeshesOfACellAndAWorldspace) {
  const auto nvnm_of = [](std::uint32_t world, std::uint32_t parent, std::uint16_t edge) {
    fo4::test::ByteWriter out;
    for (const auto word : {15u, 0xA5D3DE3Cu, world, parent, 3u}) out.u32(word);
    for (const auto value : {1.0f, 2.0f, 7.0f, 4000.0f, 10.0f, 8.0f, 4000.0f, 4000.0f, 9.0f}) out.f32(value);
    out.u32(1);
    for (const std::uint16_t value : {std::uint16_t{0}, std::uint16_t{1}, std::uint16_t{2}, edge, std::uint16_t{0xFFFF}, std::uint16_t{0xFFFF}}) out.u16(value);
    out.f32(4.5f);
    out.u8(0xAA);
    for (const auto word : {0x70800u, 0u, 0u, 0u, 0u, 1u}) out.u32(word);
    for (const auto value : {50.0f, 60.0f, 11.0f}) out.f32(value);
    out.u16(0);
    out.u32(0);
    out.u32(1);
    for (const auto value : {4095.0f, 3990.0f, 1.0f, 2.0f, 7.0f, 4000.0f, 4000.0f, 9.0f}) out.f32(value);
    out.u32(1);
    out.u16(0);
    return out.bytes;
  };
  const auto mesh = [&](std::uint32_t id, std::uint32_t world, std::uint32_t parent, std::uint16_t edge = 0xFFFF) {
    return rec("NAVM", id, {{"NVNM", nvnm_of(world, parent, edge)}});
  };
  const auto interior = rec("CELL", 0x910, {{"DATA", {std::byte{0x01}, std::byte{0}}}});
  const auto exterior = rec("CELL", 0x921, {{"DATA", {std::byte{0x02}, std::byte{0}}}, {"XCLC", bytes_of({0, 0, 0})}});
  fo4::test::TempDataDir dir;
  dir.write("Meshes.esp",
            make_plugin({}, {top("CELL", {grp(0, 2, {grp(0, 3, {interior, grp(0x910, 6, {grp(0x910, 9, {mesh(0x911, 0, 0x910), mesh(0x912, 0, 0x910, 5)})})})})}),
                             top("WRLD", {rec("WRLD", 0x920, {{"EDID", zstr("Meshes")}}),
                                          grp(0x920, 1, {grp(0, 4, {grp(0, 5, {exterior, grp(0x921, 6, {grp(0x921, 9, {mesh(0x922, 0x920, 0)})})})})})})}),
            0);
  const auto path = (dir.path() / "Meshes.esp").string();
  const char* paths[] = {path.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();

  char* rows = nullptr;
  ASSERT_EQ(radicle_env_check_navmesh(env, key_of("Meshes.esp", 0x912), &rows), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_NE(std::string(rows).find("\"Code\""), std::string::npos) << rows;
  EXPECT_EQ(std::string(rows).find("NavmeshUnreadable"), std::string::npos) << rows;
  radicle_free_text(rows);
  for (const auto& [scope, is_world] : {std::pair{0x910u, 0}, std::pair{0x920u, 1}}) {
    char* audit = nullptr;
    ASSERT_EQ(radicle_env_audit_navmeshes(env, key_of("Meshes.esp", scope), is_world, &audit), RADICLE_STATUS_OK)
        << radicle_last_error();
    EXPECT_NE(std::string(audit).find(is_world != 0 ? "\"navmeshes\":1" : "\"navmeshes\":2"), std::string::npos) << audit;
    EXPECT_NE(std::string(audit).find("\"unreadable\":[]"), std::string::npos) << audit;
    radicle_free_text(audit);
  }
  radicle_env_destroy(env);
}

TEST(CellAuditFreshness, RefusesAPluginChangedAfterTheEnvironmentWasLoaded) {
  auto plugin = fo4::read_plugin(make_base(), "Base.esm");
  const auto env = fo4::env::Environment::from_plugins({fo4::read_plugin(make_base(), "Base.esm")});
  const auto audit = fo4::forms::audit_plugin_cells(env, 0, false);
  ASSERT_FALSE(audit.duplicates.empty());
  ASSERT_TRUE(fo4::set_record_editor_id(plugin, audit.duplicates.front().entries.front().reference, "Edited"));
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::apply_cell_audit(plugin, env, audit).status, fo4::forms::CleanupApplyStatus::refused);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}

TEST_F(KitchenAbi, DuplicatesAnInteriorCellAndRefusesOthers) {
  radicle_cell_duplicate_result result{};
  const auto kitchen = key_of("Kitchen.esm", 0x800);
  ASSERT_EQ(radicle_plugin_duplicate_interior_cell(patch_, env_, kitchen, "KitchenCopy", &result), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(result.references, 2u);
  EXPECT_STREQ(result.cell.plugin, "Edit.esp");
  EXPECT_EQ(result.navmeshes_skipped, 0u);
  const auto after = patch_bytes();

  EXPECT_EQ(radicle_plugin_duplicate_interior_cell(patch_, env_, key_of("Kitchen.esm", 0x7FF), "Missing", &result),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_duplicate_interior_cell(patch_, env_, kitchen, "KitchenCopy", &result),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_duplicate_interior_cell(patch_, env_, kitchen, nullptr, &result),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(patch_bytes(), after);
}

TEST_F(CellWorldAbi, CreatesAWorldspaceWithItsPersistentCell) {
  radicle_form_key world{};
  radicle_form_key persistent{};
  ASSERT_EQ(radicle_plugin_create_worldspace(patch_, "NewWorld", &world, &persistent), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_STREQ(world.plugin, "Edit.esp");
  EXPECT_NE(world.local_id, persistent.local_id);
  const auto after = patch_bytes();
  EXPECT_EQ(radicle_plugin_create_worldspace(patch_, "NewWorld", &world, &persistent), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_create_worldspace(patch_, "", &world, &persistent), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(patch_bytes(), after);
}

TEST_F(CellWorldAbi, EditsWorldPropertiesFromJson) {
  radicle_world_edit_status status{};
  const char* copied = nullptr;
  ASSERT_EQ(radicle_plugin_set_world_properties(patch_, env_, key_of("Base.esm", 0x800),
                                                R"({"DefaultLandHeight": -1000.0, "LodMultiplier": 2.0})", &status, &copied),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_WORLD_EDIT_EDITED);
  EXPECT_STREQ(copied, "Base.esm");
  const auto after = patch_bytes();

  EXPECT_EQ(radicle_plugin_set_world_properties(patch_, env_, key_of("Base.esm", 0x800), R"({"Nonsense": 1})", &status, &copied),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_world_properties(patch_, env_, key_of("Base.esm", 0x800), "{}", &status, &copied),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_world_properties(patch_, env_, key_of("Base.esm", 0x800), "[1", &status, &copied),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_world_properties(patch_, env_, key_of("Base.esm", 0x999), R"({"Flags": 1})", &status, &copied),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(status, RADICLE_WORLD_EDIT_WORLD_MISSING);
  EXPECT_EQ(patch_bytes(), after);
}

TEST_F(CellWorldAbi, CreatesAndEditsARegion) {
  radicle_form_key region{};
  ASSERT_EQ(radicle_plugin_create_region(patch_, env_, key_of("Base.esm", 0x800), "TestRegion", &region), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_STREQ(region.plugin, "Edit.esp");
  const auto after = patch_bytes();

  radicle_region_edit_status status{};
  const char* copied = nullptr;
  EXPECT_EQ(radicle_plugin_set_region(patch_, env_, region, R"({"bogus": 1})", &status, &copied),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_region(patch_, env_, region, R"({"mapColor": [1, 2, 3]})", &status, &copied),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_REGION_EDIT_EDITED);
  EXPECT_NE(patch_bytes(), after);
  EXPECT_EQ(radicle_plugin_create_region(patch_, env_, key_of("Base.esm", 0x800), "", &region), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(HeightmapAbi, ExportsAnImageAndImportsAnEditIntoThePatch) {
  const auto image = (dir_.path() / "world.raw").string();
  const radicle_form_key world = key_of("Test.esp", 0x800);
  radicle_heightmap_options options{};
  options.has_min_x = options.has_min_y = options.has_max_x = options.has_max_y = 1;
  options.max_x = 1;
  char* report = nullptr;
  ASSERT_EQ(radicle_env_export_world_heightmap(env_, world, image.c_str(), &options, &report), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_NE(report, nullptr);
  EXPECT_NE(std::string(report).find("\"cellsWithLand\":2"), std::string::npos) << report;
  radicle_free_text(report);
  EXPECT_TRUE(std::filesystem::exists(image + ".heightmap.json"));

  const auto before = patch_bytes();
  ASSERT_EQ(radicle_plugin_import_world_heightmap(patch_, env_, world, image.c_str(), nullptr, 1, &report), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_NE(std::string(report).find("\"changedCells\":0"), std::string::npos) << report;
  radicle_free_text(report);
  EXPECT_EQ(patch_bytes(), before);

  auto raw = read_bytes(image);
  ASSERT_EQ(raw.size(), 65u * 33u * 2u);
  auto& sample = raw[(33 - 1 - 5) * 65 * 2 + 40 * 2];
  sample = static_cast<std::byte>(std::to_integer<unsigned>(sample) + 25u);
  write_bytes(image, raw);

  ASSERT_EQ(radicle_plugin_import_world_heightmap(patch_, env_, world, image.c_str(), nullptr, 0, &report), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_NE(std::string(report).find("\"changedCells\":1"), std::string::npos) << report;
  EXPECT_NE(std::string(report).find("\"applied\":false"), std::string::npos) << report;
  radicle_free_text(report);
  EXPECT_EQ(patch_bytes(), before);

  ASSERT_EQ(radicle_plugin_import_world_heightmap(patch_, env_, world, image.c_str(), nullptr, 1, &report), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_NE(std::string(report).find("\"applied\":true"), std::string::npos) << report;
  radicle_free_text(report);
  EXPECT_NE(patch_bytes(), before);
}

TEST_F(HeightmapAbi, RefusesBadArguments) {
  const auto image = (dir_.path() / "bad.tif").string();
  char* report = nullptr;
  radicle_heightmap_options options{};
  options.has_min_x = 1;
  EXPECT_EQ(radicle_env_export_world_heightmap(env_, key_of("Test.esp", 0x800), image.c_str(), nullptr, &report),
            RADICLE_STATUS_INVALID_ARGUMENT);
  const auto good = (dir_.path() / "bad.raw").string();
  EXPECT_EQ(radicle_env_export_world_heightmap(env_, key_of("Test.esp", 0x800), good.c_str(), &options, &report),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_FALSE(std::filesystem::exists(good));
  EXPECT_EQ(radicle_plugin_import_world_heightmap(patch_, env_, key_of("Test.esp", 0x800), good.c_str(), nullptr, 0, &report),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

}  // namespace
}  // namespace sec_test_c_api_cell_world_edit
