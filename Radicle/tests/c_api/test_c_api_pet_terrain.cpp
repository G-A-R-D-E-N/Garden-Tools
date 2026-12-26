#include "c_api_test_common.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_pet_write.h"
#include "fo4/c_api_records.h"
#include "fo4/c_api_terrain.h"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "plugin_bytes.hpp"
#include <nlohmann/json.hpp>
#include <optional>

namespace part_test_c_api_pet_write {
namespace {

void begin_plugin(fo4::test::ByteWriter& out, std::uint32_t count, std::uint32_t next_id) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(count);
  hedr.u32(next_id);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
}

std::vector<std::byte> make_plugin() {
  fo4::test::ByteWriter out;
  begin_plugin(out, 5, 0x805);
  const auto group = fo4::test::begin_group(out, "FLST", 0);
  const std::uint32_t ids[] = {0x800, 0x801, 0x802, 0x803};
  for (const auto id : ids) {
    const auto record = fo4::test::begin_record(out, "FLST", id == 0x800 ? 0x20u : 0u, id);
    std::vector<std::uint32_t> items;
    if (id == 0x802) items = {0x801};
    if (id == 0x803) items = {0x800, 0x801};
    for (const auto item : items) {
      fo4::test::ByteWriter link;
      link.u32(item);
      fo4::test::write_subrecord(out, "LNAM", link.bytes);
    }
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
  const auto refrs = fo4::test::begin_group(out, "REFR", 0);
  const auto refr = fo4::test::begin_record(out, "REFR", 0, 0x804);
  fo4::test::ByteWriter health;
  health.u32(50);
  fo4::test::write_subrecord(out, "XHLT", health.bytes);
  fo4::test::ByteWriter count;
  count.u32(3);
  fo4::test::write_subrecord(out, "XWCN", count.bytes);
  fo4::test::ByteWriter floats;
  for (int i = 1; i <= 12; ++i) floats.f32(static_cast<float>(i));
  fo4::test::write_subrecord(out, "XWCU", floats.bytes);
  fo4::test::end_record(out, refr);
  fo4::test::end_group(out, refrs);
  return out.bytes;
}

std::vector<std::byte> make_master() {
  fo4::test::ByteWriter out;
  begin_plugin(out, 1, 0x801);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  const auto record = fo4::test::begin_record(out, "MISC", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Base\0", 5});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}

std::vector<std::byte> make_nested(std::int32_t child_group_type = 6) {
  fo4::test::ByteWriter out;
  begin_plugin(out, 2, 0x802);
  const auto cells = fo4::test::begin_group(out, "CELL", 0);
  const auto cell = fo4::test::begin_record(out, "CELL", 0, 0x800);
  fo4::test::end_record(out, cell);
  const std::string label{char(0), char(8), char(0), char(0)};
  const auto children = fo4::test::begin_group(out, label, child_group_type);
  const auto refr = fo4::test::begin_record(out, "REFR", 0, 0x801);
  fo4::test::end_record(out, refr);
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, cells);
  return out.bytes;
}

void write_bytes(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream stream(path, std::ios::binary | std::ios::trunc);
  stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

std::optional<std::uint32_t> first_word(const fo4::Plugin& plugin, std::uint32_t local, std::string_view sig) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey{plugin.key, fo4::LocalFormId{local}});
  if (record == nullptr) return std::nullopt;
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() != sig || sub.data.size() < 4) continue;
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i) {
      value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(sub.data[i])) << (8 * i);
    }
    return value;
  }
  return std::nullopt;
}

class CApiPetWrite : public ::testing::Test {
protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_c_pet_write_" + std::to_string(id));
    const auto path = root_ / "src" / "Pet.esp";
    write_bytes(path, make_plugin());
    ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin_), RADICLE_STATUS_OK) << radicle_last_error();
  }

  void TearDown() override {
    radicle_plugin_destroy(plugin_);
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }

  static radicle_form_key key(std::uint32_t local) { return {"Pet.esp", local}; }

  std::filesystem::path save_to(const char* directory) {
    const auto out = root_ / directory / "Pet.esp";
    std::filesystem::create_directories(out.parent_path());
    EXPECT_EQ(radicle_plugin_write_file(plugin_, out.string().c_str()), RADICLE_STATUS_OK) << radicle_last_error();
    return out;
  }

  fo4::Plugin saved() { return fo4::read_plugin_file(save_to("out")); }

  std::filesystem::path root_;
  radicle_plugin* plugin_{nullptr};
};

}

TEST_F(CApiPetWrite, MaintenanceExportsMapStatusesAndArguments) {
  size_t undeleted = 99;
  size_t skipped = 99;
  EXPECT_EQ(radicle_plugin_clean_deleted(plugin_, &undeleted, &skipped), RADICLE_STATUS_OK);
  EXPECT_EQ(undeleted, 0u);
  EXPECT_EQ(skipped, 1u);
  EXPECT_EQ(radicle_plugin_clean_deleted(plugin_, &undeleted, &skipped), RADICLE_STATUS_OK);
  EXPECT_EQ(undeleted, 0u);
  EXPECT_EQ(skipped, 1u);
  EXPECT_EQ(radicle_plugin_clean_deleted(nullptr, &undeleted, &skipped), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_clean_deleted(plugin_, nullptr, &skipped), RADICLE_STATUS_INVALID_ARGUMENT);

  size_t count = 99;
  EXPECT_EQ(radicle_plugin_renumber_all(plugin_, 0x7FF, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_renumber_all(plugin_, 0x800, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_plugin_renumber_all(plugin_, 0x900, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 5u);
  EXPECT_EQ(radicle_plugin_renumber_all(plugin_, 0x900, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_renumber_all(nullptr, 0x900, &count), RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_form_key renumbered{};
  EXPECT_EQ(radicle_plugin_renumber_form_id(plugin_, key(0x900), 0x910, 1, &renumbered), RADICLE_STATUS_OK);
  EXPECT_EQ(renumbered.local_id, 0x910u);
  EXPECT_EQ(radicle_plugin_renumber_form_id(plugin_, key(0x999), 0x911, 1, &renumbered), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_renumber_form_id(plugin_, key(0x901), 0x910, 1, &renumbered), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_renumber_form_id(plugin_, key(0x901), 0x1000000, 1, &renumbered), RADICLE_STATUS_INVALID_ARGUMENT);

  EXPECT_EQ(radicle_plugin_remove_record(plugin_, key(0x910)), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_remove_record(plugin_, key(0x910)), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_remove_record(nullptr, key(0x910)), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(CApiPetWrite, RenumberAllKeepsLinksPointingAtTheMovedRecords) {
  size_t count = 0;
  ASSERT_EQ(radicle_plugin_renumber_all(plugin_, 0x801, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 5u);
  const auto reloaded = saved();
  EXPECT_EQ(first_word(reloaded, 0x803, "LNAM"), 0x802u);
  EXPECT_EQ(first_word(reloaded, 0x804, "LNAM"), 0x801u);
}

TEST_F(CApiPetWrite, RetargetLinksReportsOnlyTheNamedRecordsChanges) {
  size_t changed = 99;
  EXPECT_EQ(radicle_plugin_retarget_links(plugin_, key(0x802), key(0x801), key(0x800), &changed), RADICLE_STATUS_OK);
  EXPECT_EQ(changed, 1u);
  EXPECT_EQ(first_word(saved(), 0x802, "LNAM"), 0x800u);
  EXPECT_EQ(radicle_plugin_retarget_links(plugin_, key(0x802), key(0x801), key(0x800), &changed), RADICLE_STATUS_OK);
  EXPECT_EQ(changed, 0u);
  EXPECT_EQ(radicle_plugin_retarget_links(plugin_, key(0x999), key(0x801), key(0x800), &changed), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_retarget_links(plugin_, key(0x802), key(0x801), key(0x800), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(CApiPetWrite, FieldSchemaExportListsTableRowsAndFreesThem) {
  radicle_field_schema_row* rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_record_field_schema("REFR", &rows, &count), RADICLE_STATUS_OK);
  ASSERT_NE(rows, nullptr);
  bool scalar = false;
  bool counted = false;
  for (size_t i = 0; i < count; ++i) {
    const std::string path = rows[i].path;
    if (path == "REFR\\HealthPercent") scalar = rows[i].kind == RADICLE_FIELD_SCALAR;
    if (path == "REFR\\WaterCurrentVelocities") counted = rows[i].kind == RADICLE_FIELD_COUNTED_ARRAY;
  }
  EXPECT_TRUE(scalar);
  EXPECT_TRUE(counted);
  radicle_field_schema_free(rows);
  radicle_field_schema_free(nullptr);
  EXPECT_EQ(radicle_record_field_schema(nullptr, &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_record_field_schema("REFR", nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(CApiPetWrite, FieldSchemaExExportCarriesScalarMetadata) {
  radicle_field_schema_ex_row* rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_record_field_schema_ex("QUST", &rows, &count), RADICLE_STATUS_OK);
  ASSERT_NE(rows, nullptr);
  const radicle_field_schema_ex_row* flags = nullptr;
  for (size_t i = 0; i < count; ++i) {
    if (std::strcmp(rows[i].path, "QUST\\Flags") == 0) flags = &rows[i];
  }
  ASSERT_NE(flags, nullptr);
  EXPECT_EQ(flags->kind, RADICLE_FIELD_SCALAR);
  EXPECT_EQ(flags->storage, 1);
  EXPECT_EQ(flags->presentation, 3);
  EXPECT_STREQ(flags->subrecord, "DNAM");
  EXPECT_EQ(flags->embedded, 1);
  EXPECT_GT(flags->name_count, 10u);
  EXPECT_NE(flags->names, nullptr);
  EXPECT_STREQ(flags->names[11].name, "Active");
  radicle_field_schema_ex_free(rows);
}

TEST_F(CApiPetWrite, SchemaRecordSignaturesListsKnownTypes) {
  char** signatures = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_schema_record_signatures(&signatures, &count), RADICLE_STATUS_OK);
  ASSERT_NE(signatures, nullptr);
  EXPECT_GT(count, 120u);
  bool qust = false;
  for (size_t i = 0; i < count; ++i) {
    if (std::strcmp(signatures[i], "QUST") == 0) qust = true;
  }
  EXPECT_TRUE(qust);
  radicle_schema_record_signatures_free(signatures);
}

TEST_F(CApiPetWrite, FieldAndListExportsRefuseUnknownPathsAndMissingRecords) {
  EXPECT_EQ(radicle_plugin_set_record_field(plugin_, key(0x800), "MISC\\Nope", 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_field(plugin_, key(0x999), "REFR\\HealthPercent", 0, "1"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_field(plugin_, key(0x800), "REFR\\HealthPercent", 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_field(plugin_, key(0x804), "REFR\\HealthPercent", 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  size_t size = 0;
  EXPECT_EQ(radicle_plugin_list_size(plugin_, key(0x800), "REFR\\HealthPercent", &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_list_size(plugin_, key(0x999), "REFR\\HealthPercent", &size), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_list_remove(plugin_, key(0x804), "REFR\\HealthPercent", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_list_size(nullptr, key(0x800), "REFR\\HealthPercent", &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

// Constraint: detects unset optional fields missing from the projection, or the create export failing to write them.
TEST_F(CApiPetWrite, UnsetOptionalFieldsAreProjectedAndCreatedOnlyByTheCreateExport) {
  fo4::test::ByteWriter out;
  begin_plugin(out, 3, 0x803);
  const auto sounds = fo4::test::begin_group(out, "SNDR", 0);
  fo4::test::end_record(out, fo4::test::begin_record(out, "SNDR", 0, 0x802));
  fo4::test::end_group(out, sounds);
  const auto miscs = fo4::test::begin_group(out, "MISC", 0);
  const auto misc = fo4::test::begin_record(out, "MISC", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Blank\0", 6});
  fo4::test::end_record(out, misc);
  fo4::test::end_group(out, miscs);
  const auto refrs = fo4::test::begin_group(out, "REFR", 0);
  const auto refr = fo4::test::begin_record(out, "REFR", 0, 0x801);
  fo4::test::end_record(out, refr);
  fo4::test::end_group(out, refrs);
  const auto path = root_ / "blank" / "Pet.esp";
  write_bytes(path, out.bytes);
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK) << radicle_last_error();

  const char* link = "000802:Pet.esp";
  EXPECT_EQ(radicle_plugin_set_record_field(plugin, key(0x800), "MISC\\Full", 0, "Name"),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_field(plugin, key(0x800), "MISC\\PickUpSound", 0, link),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_field(plugin, key(0x801), "REFR\\HealthPercent", 0, "75"),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_field_create(plugin, key(0x800), "MISC\\Full", 0, "Name"), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(radicle_plugin_set_record_field_create(plugin, key(0x800), "MISC\\PickUpSound", 0, link), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(radicle_plugin_set_record_field_create(plugin, key(0x801), "REFR\\HealthPercent", 0, "75"),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto saved_path = root_ / "filled" / "Pet.esp";
  std::filesystem::create_directories(saved_path.parent_path());
  ASSERT_EQ(radicle_plugin_write_file(plugin, saved_path.string().c_str()), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_plugin_destroy(plugin);

  const auto project = [&](const std::filesystem::path& file) {
    const auto text_path = file.string();
    const char* paths[] = {text_path.c_str()};
    radicle_env* env = nullptr;
    EXPECT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
    const radicle_record* record = nullptr;
    EXPECT_EQ(radicle_env_winner(env, key(0x800), &record), RADICLE_STATUS_OK) << radicle_last_error();
    char* text = nullptr;
    EXPECT_EQ(radicle_record_semantic_fields_json(env, record, &text), RADICLE_STATUS_OK) << radicle_last_error();
    auto json = nlohmann::json::parse(text == nullptr ? "{}" : text);
    radicle_record_scalar_free(text);
    radicle_env_destroy(env);
    return json;
  };
  const auto cell = [](const nlohmann::json& json, const std::string& wanted) {
    for (const auto& row : json.at("cells")) {
      if (row.at("path") == wanted)
        return row;
    }
    return nlohmann::json::object();
  };
  const auto blank = project(path);
  EXPECT_EQ(cell(blank, "MISC\\Full").value("writable", false), true);
  EXPECT_EQ(cell(blank, "MISC\\PickUpSound").value("writable", false), true);
  EXPECT_EQ(cell(blank, "MISC\\PickUpSound").value("value", "?"), "");
  EXPECT_EQ(blank.at("raw").size(), 1u);
  const auto filled = project(saved_path);
  EXPECT_EQ(cell(filled, "MISC\\Full").value("value", ""), "Name");
  EXPECT_NE(cell(filled, "MISC\\PickUpSound").value("value", "").find("000802"), std::string::npos);
  EXPECT_EQ(filled.at("raw").size(), 3u);
}

TEST_F(CApiPetWrite, FieldAndListEditsRoundTripAndKeepTheCounter) {
  EXPECT_EQ(radicle_plugin_set_record_field(plugin_, key(0x804), "REFR\\HealthPercent", 0, "75"), RADICLE_STATUS_OK);
  const radicle_form_key added{"Pet.esp", 0x802};
  size_t size = 0;
  ASSERT_EQ(radicle_plugin_list_size(plugin_, key(0x803), "FLST\\Items", &size), RADICLE_STATUS_OK);
  EXPECT_EQ(size, 2u);
  EXPECT_EQ(radicle_plugin_list_insert(plugin_, key(0x803), "FLST\\Items", 1, &added), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_list_remove(plugin_, key(0x803), "FLST\\Items", 0), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_list_insert(plugin_, key(0x803), "FLST\\Items", 9, &added), RADICLE_STATUS_NOT_FOUND);
  ASSERT_EQ(radicle_plugin_list_size(plugin_, key(0x803), "FLST\\Items", &size), RADICLE_STATUS_OK);
  EXPECT_EQ(size, 2u);

  const char* array = "REFR\\WaterCurrentVelocities";
  ASSERT_EQ(radicle_plugin_list_size(plugin_, key(0x804), array, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(size, 3u);
  EXPECT_EQ(radicle_plugin_list_insert(plugin_, key(0x804), array, 1, nullptr), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_list_size(plugin_, key(0x804), array, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(size, 4u);
  EXPECT_EQ(first_word(saved(), 0x804, "XWCN"), 4u);
  EXPECT_EQ(radicle_plugin_list_remove(plugin_, key(0x804), array, 0), RADICLE_STATUS_OK);
  EXPECT_EQ(first_word(saved(), 0x804, "XWCN"), 3u);

  const auto path = save_to("env");
  const auto path_text = path.string();
  const char* paths[] = {path_text.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_record* refr = nullptr;
  const radicle_record* list = nullptr;
  ASSERT_EQ(radicle_env_winner(env, key(0x804), &refr), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_env_winner(env, key(0x803), &list), RADICLE_STATUS_OK);
  char* text = nullptr;
  ASSERT_EQ(radicle_record_get_field(env, refr, "REFR\\HealthPercent", 0, &text), RADICLE_STATUS_OK);
  EXPECT_EQ(std::string(text), "75");
  radicle_record_scalar_free(text);
  ASSERT_EQ(radicle_record_get_field(env, list, "FLST\\Items", 0, &text), RADICLE_STATUS_OK);
  EXPECT_NE(std::string(text).find("000802"), std::string::npos);
  radicle_record_scalar_free(text);
  EXPECT_EQ(radicle_record_get_field(env, list, "FLST\\Items", 5, &text), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(text, nullptr);
  ASSERT_EQ(radicle_record_list_size(env, refr, array, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(size, 3u);
  ASSERT_EQ(radicle_record_get_field(env, refr, array, 0, &text), RADICLE_STATUS_OK);
  ASSERT_NE(text, nullptr);
  EXPECT_EQ(strlen(text), 32u);
  radicle_record_scalar_free(text);
  radicle_env_destroy(env);
}

TEST_F(CApiPetWrite, NestedChildGroupRecordsRenumberCleanly) {
  const auto path = root_ / "nested" / "Pet.esp";
  write_bytes(path, make_nested(6));
  radicle_plugin* nested = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &nested), RADICLE_STATUS_OK) << radicle_last_error();
  size_t count = 99;
  EXPECT_EQ(radicle_plugin_renumber_all(nested, 0x900, &count), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(count, 2u);
  radicle_form_key renamed{};
  EXPECT_EQ(radicle_plugin_renumber_form_id(nested, key(0x901), 0x950, 1, &renamed), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(renamed.local_id, 0x950u);
  const auto out = root_ / "nested_out" / "Pet.esp";
  std::filesystem::create_directories(out.parent_path());
  ASSERT_EQ(radicle_plugin_write_file(nested, out.string().c_str()), RADICLE_STATUS_OK) << radicle_last_error();
  const auto reloaded = fo4::read_plugin_file(out);
  EXPECT_NE(fo4::find_record(reloaded, fo4::FormKey{reloaded.key, fo4::LocalFormId{0x900}}), nullptr);
  EXPECT_NE(fo4::find_record(reloaded, fo4::FormKey{reloaded.key, fo4::LocalFormId{0x950}}), nullptr);
  EXPECT_EQ(fo4::find_record(reloaded, fo4::FormKey{reloaded.key, fo4::LocalFormId{0x800}}), nullptr);
  EXPECT_EQ(fo4::find_record(reloaded, fo4::FormKey{reloaded.key, fo4::LocalFormId{0x801}}), nullptr);
  radicle_plugin_destroy(nested);
}

TEST_F(CApiPetWrite, UnsupportedNestedGroupBlocksRenumberingAndLeavesBytesAlone) {
  const auto path = root_ / "nested_unsupported" / "Pet.esp";
  write_bytes(path, make_nested(99));
  radicle_plugin* nested = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &nested), RADICLE_STATUS_OK) << radicle_last_error();
  size_t count = 99;
  EXPECT_EQ(radicle_plugin_renumber_all(nested, 0x900, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(count, 0u);
  radicle_form_key renamed{};
  EXPECT_EQ(radicle_plugin_renumber_form_id(nested, key(0x801), 0x900, 1, &renamed), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(renamed.plugin, nullptr);
  const auto out = root_ / "nested_unsupported_out" / "Pet.esp";
  std::filesystem::create_directories(out.parent_path());
  ASSERT_EQ(radicle_plugin_write_file(nested, out.string().c_str()), RADICLE_STATUS_OK);
  EXPECT_EQ(fo4::write_plugin(fo4::read_plugin_file(out)), fo4::write_plugin(fo4::read_plugin_file(path)));
  radicle_plugin_destroy(nested);
}

TEST_F(CApiPetWrite, CopyRecordVersionInsertsReplacesAndLeavesStatusOnFailure) {
  const auto master = root_ / "master" / "Master.esm";
  const auto other = root_ / "other" / "Master.esm";
  write_bytes(master, make_master());
  write_bytes(other, make_master());
  const auto master_text = master.string();
  const auto other_text = other.string();
  const char* master_paths[] = {master_text.c_str()};
  const char* other_paths[] = {other_text.c_str()};
  radicle_env* env = nullptr;
  radicle_env* second = nullptr;
  ASSERT_EQ(radicle_env_load(master_paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_env_load(other_paths, 1, &second), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_record* version = nullptr;
  ASSERT_EQ(radicle_env_winner(env, {"Master.esm", 0x800}, &version), RADICLE_STATUS_OK);

  radicle_plugin* patch = nullptr;
  ASSERT_EQ(radicle_plugin_create("Patch.esp", &patch), RADICLE_STATUS_OK);
  auto status = RADICLE_RECORD_COPY_ALREADY_EXISTS;
  EXPECT_EQ(radicle_plugin_copy_record_version(patch, second, version, 0, &status), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(status, RADICLE_RECORD_COPY_ALREADY_EXISTS);
  EXPECT_EQ(radicle_plugin_copy_record_version(patch, env, version, 0, &status), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_RECORD_COPY_INSERTED);
  EXPECT_EQ(radicle_plugin_copy_record_version(patch, env, version, 0, &status), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_RECORD_COPY_ALREADY_EXISTS);
  EXPECT_EQ(radicle_plugin_copy_record_version(patch, env, version, 1, &status), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_RECORD_COPY_REPLACED);
  EXPECT_EQ(radicle_plugin_remove_record(patch, {"Master.esm", 0x800}), RADICLE_STATUS_OK);
  radicle_plugin_destroy(patch);
  radicle_env_destroy(second);
  radicle_env_destroy(env);
}

TEST_F(CApiPetWrite, EslExportsRoundTripTheLightFlag) {
  EXPECT_EQ(radicle_plugin_set_light_flag(plugin_, 1), RADICLE_STATUS_OK);
  EXPECT_TRUE(saved().tes4.header.flags.is_small_file());
  EXPECT_EQ(radicle_plugin_set_light_flag(plugin_, 0), RADICLE_STATUS_OK);
  EXPECT_FALSE(saved().tes4.header.flags.is_small_file());
  EXPECT_EQ(radicle_plugin_set_light_flag(nullptr, 1), RADICLE_STATUS_INVALID_ARGUMENT);
  size_t remapped = 99;
  uint32_t next = 0;
  EXPECT_EQ(radicle_plugin_compact_to_esl(plugin_, &remapped, &next), RADICLE_STATUS_OK);
  EXPECT_GT(next, 0u);
  EXPECT_EQ(radicle_plugin_compact_to_esl(plugin_, nullptr, &next), RADICLE_STATUS_INVALID_ARGUMENT);
}
}  // namespace part_test_c_api_pet_write

namespace part_test_c_api_terrain_write {
namespace {

using Bytes = std::vector<std::byte>;
using fo4::test::ByteWriter;

constexpr std::size_t k_side = 33;
constexpr std::size_t k_vertices = k_side * k_side;
constexpr std::size_t k_alpha_side = 17;
constexpr std::size_t k_alpha_count = k_alpha_side * k_alpha_side;
constexpr const char* k_plugin_name = "Land.esp";

radicle_form_key fk(std::uint32_t local) { return radicle_form_key{k_plugin_name, local}; }

Bytes texture_payload(std::uint32_t texture, std::uint8_t quadrant, std::uint16_t layer) {
  ByteWriter out;
  out.u32(texture);
  out.u8(quadrant);
  out.u8(0);
  out.u16(layer);
  return out.bytes;
}

Bytes zstring(std::string_view text) {
  Bytes out;
  for (const char ch : text) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  out.push_back(std::byte{0});
  return out;
}

Bytes fixture_bytes() {
  ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);

  const auto land_group = fo4::test::begin_group(out, "LAND", 0);
  const auto land = fo4::test::begin_record(out, "LAND", 0, 0x800);
  fo4::test::write_subrecord(out, "DATA", Bytes(4));
  fo4::test::write_subrecord(out, "VNML", Bytes(k_vertices * 3));
  fo4::test::write_subrecord(out, "VHGT", Bytes(4 + k_vertices + 3));
  fo4::test::write_subrecord(out, "VCLR", Bytes(k_vertices * 3));
  fo4::test::write_subrecord(out, "BTXT", texture_payload(0x810, 0, 0));
  fo4::test::end_record(out, land);
  fo4::test::end_group(out, land_group);

  const auto ltex_group = fo4::test::begin_group(out, "LTEX", 0);
  const auto ltex = fo4::test::begin_record(out, "LTEX", 0, 0x810);
  fo4::test::write_subrecord(out, "EDID", zstring("Dirt"));
  fo4::test::end_record(out, ltex);
  fo4::test::end_group(out, ltex_group);
  return out.bytes;
}

std::filesystem::path make_root() {
  const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
  return std::filesystem::temp_directory_path() / ("radicle_c_terrain_write_" + std::to_string(id));
}

struct Fixture {
  std::filesystem::path root{make_root()};
  radicle_plugin* handle{nullptr};

  Fixture() {
    std::filesystem::create_directories(root);
    const auto bytes = fixture_bytes();
    std::ofstream out(root / k_plugin_name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    out.close();
    EXPECT_EQ(radicle_plugin_read_file((root / k_plugin_name).string().c_str(), &handle), RADICLE_STATUS_OK);
  }
  ~Fixture() {
    radicle_plugin_destroy(handle);
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
  }
  Fixture(const Fixture&) = delete;
  Fixture& operator=(const Fixture&) = delete;

  Bytes image() const {
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    EXPECT_EQ(radicle_plugin_write_bytes(handle, &bytes, &size), RADICLE_STATUS_OK);
    Bytes copy(reinterpret_cast<std::byte*>(bytes), reinterpret_cast<std::byte*>(bytes) + size);
    radicle_free_bytes(bytes);
    return copy;
  }
};

std::vector<std::string> signatures(const Fixture& fx, std::uint32_t id) {
  std::vector<std::string> out;
  const auto plugin = fo4::read_plugin(fx.image(), k_plugin_name);
  const auto* record =
      fo4::find_record(plugin, fo4::FormKey{fo4::PluginKey::from_filename(k_plugin_name), fo4::LocalFormId{id}});
  if (record == nullptr) return out;
  for (const auto& sub : record->subrecords) out.push_back(std::string{sub.signature.to_string()});
  return out;
}

std::optional<Bytes> payload(const Fixture& fx, std::uint32_t id, std::string_view signature) {
  const auto plugin = fo4::read_plugin(fx.image(), k_plugin_name);
  const auto* record =
      fo4::find_record(plugin, fo4::FormKey{fo4::PluginKey::from_filename(k_plugin_name), fo4::LocalFormId{id}});
  if (record == nullptr) return std::nullopt;
  for (const auto& sub : record->subrecords) {
    if (std::string{sub.signature.to_string()} == signature) return sub.data;
  }
  return std::nullopt;
}

}  // namespace

TEST(CApiTerrainWrite, SetHeightsReportsStatusAndRefusesBadInput) {
  Fixture fx;
  std::vector<float> heights(k_vertices, 0.0f);
  heights[5] = 16.0f;
  radicle_land_mutation_status status{};
  ASSERT_EQ(radicle_plugin_set_land_heights(fx.handle, fk(0x800), heights.data(), heights.size(), &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_UPDATED);
  const auto after = fx.image();
  ASSERT_EQ(radicle_plugin_set_land_heights(fx.handle, fk(0x800), heights.data(), heights.size(), &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_UNCHANGED);
  EXPECT_EQ(fx.image(), after);

  ASSERT_EQ(radicle_plugin_set_land_heights(fx.handle, fk(0x800), heights.data(), heights.size() - 1, &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_SIZE_MISMATCH);
  ASSERT_EQ(radicle_plugin_set_land_heights(fx.handle, fk(0x999), heights.data(), heights.size(), &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_RECORD_MISSING);
  EXPECT_EQ(radicle_plugin_set_land_heights(fx.handle, fk(0x800), nullptr, 3, &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_land_heights(nullptr, fk(0x800), heights.data(), heights.size(), &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(fx.image(), after);
}

TEST(CApiTerrainWrite, SetNormalsAndVertexColorsWriteVectorPayloads) {
  Fixture fx;
  const std::vector<std::uint8_t> normals(k_vertices * 3, 7);
  const std::vector<std::uint8_t> colors(k_vertices * 3, 9);
  radicle_land_mutation_status status{};
  ASSERT_EQ(radicle_plugin_set_land_normals(fx.handle, fk(0x800), normals.data(), normals.size(), &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_UPDATED);
  ASSERT_EQ(radicle_plugin_set_land_vertex_colors(fx.handle, fk(0x800), colors.data(), colors.size(), &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_UPDATED);

  const auto vnml = payload(fx, 0x800, "VNML");
  ASSERT_TRUE(vnml.has_value());
  EXPECT_EQ(vnml->size(), normals.size());
  EXPECT_EQ(vnml->front(), std::byte{7});
  const auto vclr = payload(fx, 0x800, "VCLR");
  ASSERT_TRUE(vclr.has_value());
  EXPECT_EQ(vclr->back(), std::byte{9});

  const auto before = fx.image();
  ASSERT_EQ(radicle_plugin_set_land_normals(fx.handle, fk(0x800), normals.data(), normals.size() - 1, &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_SIZE_MISMATCH);
  ASSERT_EQ(radicle_plugin_set_land_vertex_colors(fx.handle, fk(0x811), colors.data(), colors.size(), &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_RECORD_MISSING);
  EXPECT_EQ(fx.image(), before);
}

TEST(CApiTerrainWrite, SetBaseTextureReportsStatusAndOrdersLayers) {
  Fixture fx;
  radicle_land_mutation_status status{};
  ASSERT_EQ(radicle_plugin_set_land_base_texture(fx.handle, fk(0x800), 2, fk(0x810), 4, &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_UPDATED);
  EXPECT_EQ(signatures(fx, 0x800), (std::vector<std::string>{"DATA", "VNML", "VHGT", "VCLR", "BTXT", "BTXT"}));

  const auto before = fx.image();
  ASSERT_EQ(radicle_plugin_set_land_base_texture(fx.handle, fk(0x800), 2, radicle_form_key{nullptr, 0}, 0, &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_TEXTURE_MISSING);
  ASSERT_EQ(radicle_plugin_set_land_base_texture(fx.handle, fk(0x800), 2, fk(0x800), 0, &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_TEXTURE_MISMATCH);
  ASSERT_EQ(radicle_plugin_set_land_base_texture(fx.handle, fk(0x800), 4, fk(0x810), 0, &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_QUADRANT_INVALID);
  EXPECT_EQ(radicle_plugin_set_land_base_texture(fx.handle, fk(0x800), 0, radicle_form_key{k_plugin_name, 0x1000000},
                                                 0, &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(fx.image(), before);
}

TEST(CApiTerrainWrite, AlphaLayersAddReportIndexAndRemoveRefuseOutOfRange) {
  Fixture fx;
  std::vector<float> alpha(k_alpha_count, 0.0f);
  alpha[0] = 0.5f;
  alpha[k_alpha_side * 2 + 5] = 1.0f;
  std::size_t index = 99;
  radicle_land_mutation_status status{};
  ASSERT_EQ(radicle_plugin_add_land_alpha_layer(fx.handle, fk(0x800), 1, fk(0x810), 3, alpha.data(), alpha.size(),
                                                &index, &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_UPDATED);
  EXPECT_EQ(index, 0u);
  ASSERT_EQ(radicle_plugin_add_land_alpha_layer(fx.handle, fk(0x800), 0, fk(0x810), 9, alpha.data(), alpha.size(),
                                                nullptr, &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_UPDATED);
  EXPECT_EQ(signatures(fx, 0x800),
            (std::vector<std::string>{"DATA", "VNML", "VHGT", "VCLR", "BTXT", "ATXT", "VTXT", "ATXT", "VTXT"}));
  EXPECT_EQ(payload(fx, 0x800, "ATXT"), texture_payload(0x810, 1, 3));

  const auto before = fx.image();
  index = 99;
  ASSERT_EQ(radicle_plugin_add_land_alpha_layer(fx.handle, fk(0x800), 1, fk(0x810), 3, alpha.data(), alpha.size() - 1,
                                                &index, &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_SIZE_MISMATCH);
  EXPECT_EQ(index, 99u);
  ASSERT_EQ(radicle_plugin_add_land_alpha_layer(fx.handle, fk(0x800), 1, radicle_form_key{nullptr, 0}, 3,
                                                alpha.data(), alpha.size(), &index, &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_TEXTURE_MISSING);
  EXPECT_EQ(fx.image(), before);

  EXPECT_EQ(radicle_plugin_remove_land_alpha_layer(fx.handle, fk(0x800), 5, &status), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_INDEX_OUT_OF_RANGE);
  EXPECT_EQ(radicle_plugin_remove_land_alpha_layer(fx.handle, fk(0x800), 0, &status), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_UPDATED);
  EXPECT_EQ(signatures(fx, 0x800), (std::vector<std::string>{"DATA", "VNML", "VHGT", "VCLR", "BTXT", "ATXT", "VTXT"}));
  EXPECT_EQ(radicle_plugin_remove_land_alpha_layer(fx.handle, fk(0x800), 0, &status), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_UPDATED);
  EXPECT_EQ(radicle_plugin_remove_land_alpha_layer(fx.handle, fk(0x800), 0, &status), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_LAND_MUTATION_SUBRECORD_MISSING);
  EXPECT_EQ(radicle_plugin_remove_land_alpha_layer(nullptr, fk(0x800), 0, &status), RADICLE_STATUS_INVALID_ARGUMENT);
}
}  // namespace part_test_c_api_terrain_write
