#include "core_test_common.hpp"
#include "fo4/c_api_record_json_import.h"
#include "fo4/graph/record_search.hpp"
#include "temp_data_dir.hpp"
#include <nlohmann/json.hpp>
#include "fo4/archive/assets.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_records.h"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/strings.hpp"
#include "fo4/localization/strings.hpp"
#include "fo4/core/plugin_key.hpp"
#include "fo4/text/encoding.hpp"
#include "fo4/schema/localized_fields.hpp"
namespace sec_test_record_json_import {
namespace {
struct Sub {
  std::string signature;
  std::string data;
};
struct Rec {
  std::string signature;
  std::uint32_t form_id;
  std::string editor_id;
  std::vector<Sub> subs;
};
std::string zstr(std::string_view text) {
  return std::string(text) + std::string(1, '\0');
}
std::vector<std::byte> make_plugin(const std::vector<Rec>& records) {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {});
  for (const auto& spec : records) {
    const auto group = fo4::test::begin_group(out, spec.signature, 0);
    const auto record = fo4::test::begin_record(out, spec.signature, 0, spec.form_id);
    fo4::test::write_subrecord(out, "EDID", zstr(spec.editor_id));
    for (const auto& sub : spec.subs) fo4::test::write_subrecord(out, sub.signature, sub.data);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
std::vector<Rec> kywd_records() {
  return {{"KYWD", 0x800, "KwWidget", {{"CNAM", std::string("\x10\x20\x30\x40", 4)}}}};
}
std::vector<Rec> misc_records() {
  return {{"MISC",
           0x802,
           "MiscBolt",
           {{"DEST", std::string("\x64\0\0\0\0\0\0\0", 8)},
            {"FULL", zstr("Bolt")},
            {"ZZZZ", std::string("\x0a\x0b", 2)}}}};
}
fo4::Plugin plugin_of(const std::vector<Rec>& records) {
  return fo4::read_plugin(make_plugin(records), "Base.esm");
}
std::string subrecord_bytes(const fo4::Plugin& plugin, const fo4::FormKey& key, std::string_view signature) {
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) throw std::runtime_error("record missing");
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() == signature) {
      return std::string(reinterpret_cast<const char*>(sub.data.data()), sub.data.size());
    }
  }
  return {};
}
nlohmann::json& subrecord_of(nlohmann::json& doc, std::string_view signature) {
  for (auto& sub : doc.at("subrecords")) {
    if (sub.at("sig").get<std::string>() == signature) return sub;
  }
  throw std::runtime_error("subrecord missing from JSON");
}
nlohmann::json& field_named(nlohmann::json& doc, std::string_view signature, std::string_view name) {
  for (auto& field : subrecord_of(doc, signature).at("fields")) {
    if (field.at("name").get<std::string>() == name) return field;
  }
  throw std::runtime_error("field missing from JSON");
}
bool has_status(const fo4::RecordJsonImportResult& result, fo4::RecordJsonEntryStatus status) {
  for (const auto& entry : result.entries) {
    if (entry.status == status) return true;
  }
  return false;
}
bool row_ends_with(const std::vector<std::string>& rows, std::string_view suffix) {
  for (const auto& row : rows) {
    if (row.size() >= suffix.size() && row.compare(row.size() - suffix.size(), suffix.size(), suffix) == 0) {
      return true;
    }
  }
  return false;
}
std::vector<std::string> take_rows(char** rows, std::size_t count) {
  std::vector<std::string> out;
  for (std::size_t index = 0; index < count; ++index) out.emplace_back(rows[index]);
  radicle_free_string_array(rows, count);
  return out;
}
}
TEST(RecordJsonImport, KywdColorRoundTripRestoresBytes) {
  const auto key = fo4::FormKey::parse("000800:Base.esm");
  const auto original = plugin_of(kywd_records());
  const auto original_json = fo4::record_to_json(original, key);
  auto doc = nlohmann::json::parse(original_json);
  field_named(doc, "CNAM", "Color red")["value"] = "200";
  auto changed = original;
  const auto applied = fo4::record_apply_json(changed, key, doc.dump());
  EXPECT_EQ(applied.status, fo4::RecordJsonImportStatus::committed);
  EXPECT_EQ(subrecord_bytes(changed, key, "CNAM"), std::string("\xc8\x20\x30\x40", 4));
  const auto restored = fo4::record_apply_json(changed, key, original_json);
  EXPECT_EQ(restored.status, fo4::RecordJsonImportStatus::committed);
  EXPECT_EQ(subrecord_bytes(changed, key, "CNAM"), subrecord_bytes(original, key, "CNAM"));
  EXPECT_EQ(fo4::record_to_json(changed, key), original_json);
}
TEST(RecordJsonImport, MiscRoundTripLeavesLocalizedStringUntouched) {
  const auto key = fo4::FormKey::parse("000802:Base.esm");
  const auto original = plugin_of(misc_records());
  const auto original_json = fo4::record_to_json(original, key);
  auto doc = nlohmann::json::parse(original_json);
  field_named(doc, "DEST", "Destruction health")["value"] = "50";
  auto changed = original;
  const auto applied = fo4::record_apply_json(changed, key, doc.dump());
  EXPECT_EQ(applied.status, fo4::RecordJsonImportStatus::committed);
  EXPECT_EQ(subrecord_bytes(changed, key, "DEST"), std::string("\x32\0\0\0\0\0\0\0", 8));
  const auto restored = fo4::record_apply_json(changed, key, original_json);
  EXPECT_EQ(restored.status, fo4::RecordJsonImportStatus::committed);
  EXPECT_TRUE(has_status(restored, fo4::RecordJsonEntryStatus::unchanged));
  EXPECT_EQ(subrecord_bytes(changed, key, "DEST"), subrecord_bytes(original, key, "DEST"));
  EXPECT_EQ(subrecord_bytes(changed, key, "FULL"), zstr("Bolt"));
  EXPECT_EQ(fo4::record_to_json(changed, key), original_json);
}
TEST(RecordJsonImport, Windows1252TextRoundTripIsUnchanged) {
  const auto key = fo4::FormKey::parse("000800:Base.esm");
  const auto original = plugin_of({{"KYWD", 0x800, "KwWidget", {{"FULL", zstr("Caf\xE9")}}}});
  const auto original_json = fo4::record_to_json(original, key);
  EXPECT_NE(original_json.find("\"value\":\"Caf\xC3\xA9\""), std::string::npos);
  auto changed = original;
  const auto restored = fo4::record_apply_json(changed, key, original_json);
  EXPECT_EQ(restored.status, fo4::RecordJsonImportStatus::committed);
  EXPECT_TRUE(has_status(restored, fo4::RecordJsonEntryStatus::unchanged));
  EXPECT_FALSE(has_status(restored, fo4::RecordJsonEntryStatus::invalid_value));
  EXPECT_EQ(subrecord_bytes(changed, key, "FULL"), zstr("Caf\xE9"));
}
TEST(RecordJsonImport, UnknownPathRefusedUnlessSkipped) {
  const auto key = fo4::FormKey::parse("000802:Base.esm");
  const auto original = plugin_of(misc_records());
  const auto original_json = fo4::record_to_json(original, key);
  auto doc = nlohmann::json::parse(original_json);
  subrecord_of(doc, "DEST")["fields"].push_back({{"name", "Bogus"}, {"path", "MISC\\Bogus"}, {"value", "1"}});
  const auto text = doc.dump();
  auto refused_plugin = original;
  const auto refused = fo4::record_apply_json(refused_plugin, key, text);
  EXPECT_EQ(refused.status, fo4::RecordJsonImportStatus::refused);
  EXPECT_TRUE(has_status(refused, fo4::RecordJsonEntryStatus::unknown_path));
  EXPECT_EQ(fo4::record_to_json(refused_plugin, key), original_json);
  auto skipped_plugin = original;
  fo4::RecordJsonImportOptions skip;
  skip.skip_unknown = true;
  const auto skipped = fo4::record_apply_json(skipped_plugin, key, text, skip);
  EXPECT_EQ(skipped.status, fo4::RecordJsonImportStatus::committed);
  EXPECT_TRUE(has_status(skipped, fo4::RecordJsonEntryStatus::unknown_path));
  EXPECT_EQ(fo4::record_to_json(skipped_plugin, key), original_json);
}
TEST(RecordJsonImport, InvalidValueLeavesBytesUnchanged) {
  const auto key = fo4::FormKey::parse("000802:Base.esm");
  const auto original = plugin_of(misc_records());
  const auto original_json = fo4::record_to_json(original, key);
  auto doc = nlohmann::json::parse(original_json);
  field_named(doc, "DEST", "Destruction health")["value"] = "not a number";
  auto changed = original;
  const auto result = fo4::record_apply_json(changed, key, doc.dump());
  EXPECT_EQ(result.status, fo4::RecordJsonImportStatus::refused);
  EXPECT_TRUE(has_status(result, fo4::RecordJsonEntryStatus::invalid_value));
  EXPECT_EQ(subrecord_bytes(changed, key, "DEST"), subrecord_bytes(original, key, "DEST"));
  EXPECT_EQ(fo4::record_to_json(changed, key), original_json);
}
TEST(RecordJsonImport, RawBytesApplyOnlyWithAllowRaw) {
  const auto key = fo4::FormKey::parse("000802:Base.esm");
  const auto original = plugin_of(misc_records());
  const auto original_json = fo4::record_to_json(original, key);
  auto doc = nlohmann::json::parse(original_json);
  subrecord_of(doc, "ZZZZ")["raw"] = "0c0d";
  const auto text = doc.dump();
  auto refused_plugin = original;
  const auto refused = fo4::record_apply_json(refused_plugin, key, text);
  EXPECT_EQ(refused.status, fo4::RecordJsonImportStatus::refused);
  EXPECT_EQ(subrecord_bytes(refused_plugin, key, "ZZZZ"), std::string("\x0a\x0b", 2));
  auto allowed_plugin = original;
  fo4::RecordJsonImportOptions allow;
  allow.allow_raw = true;
  const auto allowed = fo4::record_apply_json(allowed_plugin, key, text, allow);
  EXPECT_EQ(allowed.status, fo4::RecordJsonImportStatus::committed);
  EXPECT_EQ(subrecord_bytes(allowed_plugin, key, "ZZZZ"), std::string("\x0c\x0d", 2));
}
TEST(RecordJsonImport, FormKeyMismatchRefusedUnlessIgnored) {
  const auto key = fo4::FormKey::parse("000802:Base.esm");
  const auto original = plugin_of(misc_records());
  const auto original_json = fo4::record_to_json(original, key);
  auto doc = nlohmann::json::parse(original_json);
  doc["formKey"] = "000801:Base.esm";
  field_named(doc, "DEST", "Destruction health")["value"] = "50";
  const auto text = doc.dump();
  auto refused_plugin = original;
  const auto refused = fo4::record_apply_json(refused_plugin, key, text);
  EXPECT_EQ(refused.status, fo4::RecordJsonImportStatus::form_key_mismatch);
  EXPECT_EQ(fo4::record_to_json(refused_plugin, key), original_json);
  auto ignored_plugin = original;
  fo4::RecordJsonImportOptions ignore;
  ignore.ignore_form_key = true;
  const auto ignored = fo4::record_apply_json(ignored_plugin, key, text, ignore);
  EXPECT_EQ(ignored.status, fo4::RecordJsonImportStatus::committed);
  EXPECT_EQ(subrecord_bytes(ignored_plugin, key, "DEST"), std::string("\x32\0\0\0\0\0\0\0", 8));
}
TEST(RecordJsonImportCApi, StatusAndRowsFollowAllOrNothing) {
  const fo4::test::TempDataDir directory;
  const auto path = directory.path() / "Base.esm";
  const auto bytes = make_plugin(misc_records());
  {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_form_key key{"Base.esm", 0x802};
  const auto key_text = fo4::FormKey::parse("000802:Base.esm");
  const auto original_json = fo4::record_to_json(plugin_of(misc_records()), key_text);
  auto doc = nlohmann::json::parse(original_json);
  field_named(doc, "DEST", "Destruction health")["value"] = "50";
  const auto changed = doc.dump();
  char** rows = nullptr;
  std::size_t count = 0;
  EXPECT_EQ(radicle_plugin_apply_record_json(plugin, key, changed.c_str(), 0, &rows, &count), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_TRUE(row_ends_with(take_rows(rows, count), "\tapplied"));
  subrecord_of(doc, "DEST")["fields"].push_back({{"name", "Bogus"}, {"path", "MISC\\Bogus"}, {"value", "1"}});
  const auto unknown = doc.dump();
  rows = nullptr;
  count = 0;
  EXPECT_EQ(radicle_plugin_apply_record_json(plugin, key, unknown.c_str(), 0, &rows, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_TRUE(row_ends_with(take_rows(rows, count), "\tunknown_path"));
  rows = nullptr;
  count = 0;
  EXPECT_EQ(radicle_plugin_apply_record_json(plugin, key, unknown.c_str(), RADICLE_RECORD_JSON_SKIP_UNKNOWN, &rows,
                                             &count),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_TRUE(row_ends_with(take_rows(rows, count), "\tunknown_path"));
  radicle_plugin_destroy(plugin);
}
}  // namespace sec_test_record_json_import
namespace sec_test_text_boundary {
namespace {
const std::string k_cafe_esm = "Caf\xC3\xA9.esm";
struct Sub {
  std::string signature;
  std::vector<std::byte> data;
};
struct Rec {
  std::string signature;
  std::uint32_t form_id{0};
  std::vector<Sub> subrecords;
};
std::filesystem::path from_utf8(std::string_view text) { return std::u8string(text.begin(), text.end()); }
using fo4::test::zstr;
std::vector<std::byte> make_plugin(std::uint32_t tes4_flags, const std::vector<std::string>& masters,
                                   const std::vector<Rec>& records) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", tes4_flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(records.size()));
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto& master : masters) {
    fo4::test::write_subrecord(out, "MAST", zstr(master));
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  for (const auto& record : records) {
    const auto group = fo4::test::begin_group(out, record.signature, 0);
    const auto header = fo4::test::begin_record(out, record.signature, 0, record.form_id);
    for (const auto& sub : record.subrecords) fo4::test::write_subrecord(out, sub.signature, sub.data);
    fo4::test::end_record(out, header);
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
class TextBoundaryTest : public ::testing::Test {
protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_text_" + std::to_string(id));
    std::filesystem::create_directories(root_ / "Strings");
    const std::vector<std::byte> light_data(48);
    paths_ = {
        write(k_cafe_esm, make_plugin(0x81, {},
                                      {{"STAT", 0x800, {{"EDID", zstr("Caf\xE9")}, {"MODL", zstr("Meshes\\Caf\xE9.nif")}}},
                                       {"LIGH", 0x801, {{"DATA", light_data}, {"NAM0", zstr("Textures\\Caf\xE9.dds")}}},
                                       {"TXST", 0x802, {{"TX00", zstr("Textures\\Caf\xE9_d.dds")}}},
                                       {"LTEX", 0x803, {{"TNAM", {std::byte{0x02}, std::byte{0x08}, std::byte{0}, std::byte{0}}}}}})),
        write("Patch.esp", make_plugin(0, {"Caf\xE9.esm"}, {{"STAT", 0x800, {{"EDID", zstr("Caf\xE9")}}}})),
    };
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }
  std::filesystem::path write(std::string_view utf8_name, const std::vector<std::byte>& bytes) {
    const auto path = root_ / from_utf8(utf8_name);
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return path;
  }
  radicle_env* load_c() {
    std::vector<std::string> utf8;
    for (const auto& path : paths_) {
      const auto text = path.u8string();
      utf8.emplace_back(text.begin(), text.end());
    }
    std::vector<const char*> raw;
    for (const auto& path : utf8) raw.push_back(path.c_str());
    radicle_env* env = nullptr;
    EXPECT_EQ(radicle_env_load(raw.data(), raw.size(), &env), RADICLE_STATUS_OK);
    return env;
  }
  std::filesystem::path root_;
  std::vector<std::filesystem::path> paths_;
};
}
TEST(TextBoundary, PluginKeysIgnoreNonAsciiCase) {
  EXPECT_EQ(fo4::PluginKey::from_filename("\xC3\x89gout.esp"), fo4::PluginKey::from_filename("\xC3\xA9gout.esp"));
  EXPECT_FALSE(fo4::PluginKey::from_filename("\xC3\x89gout.esp") < fo4::PluginKey::from_filename("\xC3\xA9gout.esp"));
  EXPECT_EQ(fo4::hash_value(fo4::PluginKey::from_filename("\xC3\x89gout.esp")),
            fo4::hash_value(fo4::PluginKey::from_filename("\xC3\xA9gout.esp")));
}
TEST(TextBoundary, FoldMatchesDotnetOrdinalIgnoreCase) {
  EXPECT_FALSE(fo4::text::equals_folded("\xC4\xB1", "I"));
  EXPECT_FALSE(fo4::text::equals_folded("\xC5\xBF", "s"));
  EXPECT_TRUE(fo4::text::equals_folded("\xE1\xBE\x80", "\xE1\xBE\x88"));
  EXPECT_TRUE(fo4::text::equals_folded("\xF0\x90\x90\x80", "\xF0\x90\x90\xA8"));
  EXPECT_EQ(fo4::text::hash_folded("\xF0\x90\x90\x80"), fo4::text::hash_folded("\xF0\x90\x90\xA8"));
  const auto plain = fo4::PluginKey::from_filename("s.esp");
  const auto long_s = fo4::PluginKey::from_filename("\xC5\xBF.esp");
  EXPECT_FALSE(plain == long_s);
  EXPECT_NE(plain < long_s, long_s < plain);
}
// Detects: Korean or emoji game text turned into mojibake or refused, and Windows-1252 text no longer saved one byte per character.
TEST(TextBoundary, RecordTextKeepsUtf8AndFallsBackToWindows1252) {
  const std::string korean = "\xEA\xB0\x81\xEB\xAA\xA9 \xED\x95\x9C\xEA\xB8\x80 \xED\x85\x8C\xEC\x8A\xA4\xED\x8A\xB8 \xE2\x82\xAC \xE2\x80\x94 \xF0\x9F\x98\x80";
  EXPECT_EQ(fo4::text::bytes_to_utf8(korean), korean);
  EXPECT_EQ(fo4::text::utf8_to_record_text(korean), korean);
  EXPECT_EQ(fo4::text::utf8_to_record_text("\xF0\x9F\x98\x80"), "\xF0\x9F\x98\x80");
  EXPECT_EQ(fo4::text::utf8_to_record_text("Caf\xC3\xA9 \xE2\x82\xAC"), "Caf\xE9 \x80");
  EXPECT_EQ(fo4::text::bytes_to_utf8("Caf\xE9 \x80"), "Caf\xC3\xA9 \xE2\x82\xAC");
  EXPECT_EQ(fo4::text::utf8_to_record_text("\xC3\x83\xC2\xA9"), "\xC3\x83\xC2\xA9");
  EXPECT_EQ(fo4::text::utf8_to_record_text("Caf\xE9"), std::nullopt);
}
TEST(TextBoundary, MasterNamesAreWrittenAsWindows1252) {
  auto plugin = fo4::read_plugin(make_plugin(0, {}, {}), "Patch.esp");
  plugin = fo4::remap_plugin_masters(std::move(plugin), std::vector{fo4::PluginKey::from_filename(k_cafe_esm)});
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  ASSERT_EQ(reread.tes4.subrecords.size() > 1, true);
  const auto& mast = reread.tes4.subrecords[1];
  ASSERT_EQ(mast.signature.to_string(), "MAST");
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(mast.data.data()), mast.data.size()), std::string("Caf\xE9.esm", 8) + '\0');
  ASSERT_EQ(reread.header.masters.size(), 1u);
  EXPECT_EQ(reread.header.masters[0].key.filename(), k_cafe_esm);
}
TEST_F(TextBoundaryTest, CApiTextIsUtf8) {
  auto* env = load_c();
  ASSERT_NE(env, nullptr);
  radicle_env_plugin_info info{};
  ASSERT_EQ(radicle_env_get_plugin_info(env, 0, &info), RADICLE_STATUS_OK);
  EXPECT_STREQ(info.filename, k_cafe_esm.c_str());
  const radicle_record* stat = nullptr;
  ASSERT_EQ(radicle_env_winner(env, {k_cafe_esm.c_str(), 0x800}, &stat), RADICLE_STATUS_OK);
  radicle_record_info record{};
  ASSERT_EQ(radicle_record_get_info(env, stat, &record), RADICLE_STATUS_OK);
  EXPECT_STREQ(record.editor_id, "Caf\xC3\xA9");
  EXPECT_STREQ(record.owner_plugin, k_cafe_esm.c_str());
  const char* master = nullptr;
  int32_t resolved = 0;
  ASSERT_EQ(radicle_env_plugin_master(env, 1, 0, &master, &resolved), RADICLE_STATUS_OK);
  EXPECT_STREQ(master, k_cafe_esm.c_str());
  EXPECT_EQ(resolved, 1);
  const radicle_record** versions = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_versions(env, {k_cafe_esm.c_str(), 0x800}, &versions, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 2u);
  ASSERT_EQ(radicle_record_get_info(env, versions[0], &record), RADICLE_STATUS_OK);
  EXPECT_STREQ(record.model_path, "Meshes\\Caf\xC3\xA9.nif");
  const char* primary = nullptr;
  ASSERT_EQ(radicle_record_primary_model_path(env, versions[0], &primary), RADICLE_STATUS_OK);
  EXPECT_STREQ(primary, "Meshes\\Caf\xC3\xA9.nif");
  radicle_free_record_array(versions);
  const char* diffuse = nullptr;
  ASSERT_EQ(radicle_env_landscape_texture_diffuse(env, {k_cafe_esm.c_str(), 0x803}, &diffuse), RADICLE_STATUS_OK);
  EXPECT_STREQ(diffuse, "Textures\\Caf\xC3\xA9_d.dds");
  const radicle_record* found = nullptr;
  ASSERT_EQ(radicle_env_find_editor_id(env, "CAF\xC3\x89", nullptr, &found), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_env_find_editor_id(env, "\xD0\xB6", nullptr, &found), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_find_editor_id(env, "CAF\xC3", nullptr, &found), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(found, nullptr);
  const radicle_record* light = nullptr;
  ASSERT_EQ(radicle_env_winner(env, {k_cafe_esm.c_str(), 0x801}, &light), RADICLE_STATUS_OK);
  radicle_light_info light_info{};
  ASSERT_EQ(radicle_light_get_info(env, light, &light_info), RADICLE_STATUS_OK);
  EXPECT_STREQ(light_info.gobo, "Textures\\Caf\xC3\xA9.dds");
  radicle_env_destroy(env);
}
TEST_F(TextBoundaryTest, StringTablesAndAssetsMatchNonAsciiCase) {
  fo4::localization::LocalizedStringTable table;
  table.kind = fo4::localization::StringTableKind::strings;
  table.entries.push_back({0x10, {std::byte{'x'}}});
  fo4::localization::write_string_table_file(table, root_ / "Strings" / from_utf8("CAF\xC3\x89_en.STRINGS"));
  const auto env = fo4::env::Environment::load(paths_);
  EXPECT_NE(fo4::env::StringTables::load(env, root_ / "Strings", "en").table_path(0, fo4::env::StringSource::normal),
            nullptr);
  write("CAF\xC3\x89.ba2", {});
  const std::vector<std::string> plugins{k_cafe_esm};
  EXPECT_EQ(fo4::archive::archive_load_order(root_, {}, plugins).size(), 1u);
  std::filesystem::create_directories(root_ / "Textures");
  write("Textures/\xC3\xA9.dds", {std::byte{1}});
  const auto resolver = fo4::archive::AssetResolver::open(root_, {});
  EXPECT_TRUE(resolver.locate("textures/\xC3\x89.dds").has_value());
}
TEST_F(TextBoundaryTest, ArchiveNamesAreWindows1252) {
  fo4::archive::Ba2GeneralArchive archive;
  const std::vector<std::byte> payload{std::byte{'v'}};
  archive.entries.push_back({0, 0, 0, 0, "Sound\\Voice\\MarXa_F.fuz", {fo4::archive::make_stored_ba2_chunk(payload)}});
  auto bytes = fo4::archive::write_ba2_general(archive);
  const std::string_view placeholder = "MarXa_F";
  const auto at = std::search(bytes.begin(), bytes.end(), placeholder.begin(), placeholder.end(),
                              [](std::byte b, char c) { return b == static_cast<std::byte>(c); });
  ASSERT_NE(at, bytes.end());
  *(at + 3) = std::byte{0xED};
  const auto path = write("Voices.ba2", bytes);
  const std::string utf8 = "Sound\\Voice\\Mar\xC3\xAD" "a_F.fuz";
  const auto reader = fo4::archive::Ba2Reader::open(path);
  EXPECT_EQ(reader.entries().at(0).path, utf8);
  EXPECT_TRUE(reader.find("sound\\voice\\mar\xC3\xAD" "a_f.fuz").has_value());
  const auto full = fo4::archive::read_ba2_general(bytes);
  EXPECT_EQ(full.entries.at(0).path, utf8);
  EXPECT_EQ(fo4::archive::write_ba2_general(full), bytes);
  ASSERT_NE(fo4::archive::find_ba2_general_entry(full, utf8), nullptr);
  const std::vector<std::filesystem::path> archives{path};
  EXPECT_TRUE(fo4::archive::AssetResolver::open({}, archives).locate_in_archives("Sound/Voice/Mar\xC3\xAD" "a_F.fuz").has_value());
}
}  // namespace sec_test_text_boundary
namespace sec_test_localized_value_writes {
namespace {
constexpr auto k_race = fo4::Signature::from_string("RACE");
constexpr auto k_desc = fo4::Signature::from_string("DESC");
constexpr auto k_edid = fo4::Signature::from_string("EDID");
constexpr auto k_key = "000800:Patch.esp";
std::vector<std::byte> inline_text(std::string_view value) {
  std::vector<std::byte> out(value.size() + 1);
  for (std::size_t i = 0; i < value.size(); ++i) {
    out[i] = std::byte{static_cast<std::uint8_t>(value[i])};
  }
  return out;
}
std::vector<std::byte> string_id(std::uint32_t value) {
  std::vector<std::byte> out(4);
  std::memcpy(out.data(), &value, 4);
  return out;
}
std::vector<std::byte> localized_plugin(std::uint32_t tes4_flags,
                                        std::size_t desc_count,
                                        std::vector<std::byte> desc) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", tes4_flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "RACE", 0);
  const auto record = fo4::test::begin_record(out, "RACE", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", inline_text("RadicleRace"));
  for (std::size_t i = 0; i < desc_count; ++i) {
    fo4::test::write_subrecord(out, "DESC", desc);
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
fo4::Plugin read_localized(std::uint32_t tes4_flags,
                           std::size_t desc_count,
                           std::vector<std::byte> desc) {
  return fo4::read_plugin(localized_plugin(tes4_flags, desc_count, std::move(desc)),
                          "Patch.esp");
}
std::uint32_t stored_id(const fo4::Plugin& plugin, std::size_t desc_index) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_key));
  if (record == nullptr) return 0xFFFFFFFFu;
  std::size_t ordinal = 0;
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature != k_desc) continue;
    if (ordinal == desc_index) {
      std::uint32_t value = 0;
      if (subrecord.data.size() != 4) return 0xFFFFFFFFu;
      std::memcpy(&value, subrecord.data.data(), 4);
      return value;
    }
    ++ordinal;
  }
  return 0xFFFFFFFFu;
}
std::string entry_text(const fo4::localization::LocalizedStringTable& table, std::uint32_t id) {
  const auto* entry = fo4::localization::find_string(table, id);
  if (entry == nullptr) return "<missing>";
  std::string out;
  out.reserve(entry->text.size());
  for (const auto value : entry->text) {
    out.push_back(static_cast<char>(std::to_integer<std::uint8_t>(value)));
  }
  return out;
}
}  // namespace
TEST(LocalizedValueWrites, AddStringAllocatesPastTheHighestExistingId) {
  fo4::localization::LocalizedStringTable table;
  table.kind = fo4::localization::StringTableKind::strings;
  EXPECT_EQ(fo4::localization::next_string_id(table), 1u);
  EXPECT_EQ(fo4::localization::add_string(table, "first"), 1u);
  EXPECT_EQ(fo4::localization::add_string(table, "second"), 2u);
  fo4::localization::LocalizedStringTable sparse;
  sparse.entries.push_back({7, {}});
  sparse.entries.push_back({2, {}});
  EXPECT_EQ(fo4::localization::next_string_id(sparse), 8u);
  EXPECT_EQ(fo4::localization::add_string(sparse, "third"), 8u);
  EXPECT_EQ(sparse.entries.size(), 3u);
}
TEST(LocalizedValueWrites, AddStringRefusesEmptyTextAndEmbeddedNul) {
  fo4::localization::LocalizedStringTable table;
  EXPECT_EQ(fo4::localization::add_string(table, ""), 0u);
  EXPECT_TRUE(table.entries.empty());
  const std::string with_nul("a\0b", 3);
  EXPECT_THROW(fo4::localization::add_string(table, with_nul),
               fo4::localization::StringTableError);
  EXPECT_TRUE(table.entries.empty());
}
TEST(LocalizedValueWrites, AddStringThrowsWhenTheIdSpaceIsExhausted) {
  fo4::localization::LocalizedStringTable table;
  table.entries.push_back({0xFFFFFFFFu, {}});
  EXPECT_EQ(fo4::localization::next_string_id(table), 0u);
  EXPECT_THROW(fo4::localization::add_string(table, "overflow"),
               fo4::localization::StringTableError);
  EXPECT_EQ(table.entries.size(), 1u);
}
TEST(LocalizedValueWrites, StoresTheAllocatedIdInTheRecord) {
  auto plugin = read_localized(0x80, 1, string_id(0));
  fo4::localization::LocalizedStringTable table;
  table.kind = fo4::localization::StringTableKind::dlstrings;
  table.entries.push_back({4, {}});
  const auto status = fo4::add_record_localized_string(
      plugin, fo4::FormKey::parse(k_key), k_desc, 0, "Radicle race", table);
  EXPECT_EQ(status, fo4::LocalizedValueStatus::updated);
  EXPECT_EQ(stored_id(plugin, 0), 5u);
  EXPECT_EQ(entry_text(table, 5u), "Radicle race");
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(stored_id(reread, 0), 5u);
  const auto* record = fo4::find_record(reread, fo4::FormKey::parse(k_key));
  ASSERT_NE(record, nullptr);
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature != k_desc) continue;
    const auto value = fo4::schema::read_localized_string(reread, k_race, k_desc, subrecord);
    ASSERT_TRUE(value.localized());
    EXPECT_EQ(*value.id, 5u);
  }
}
TEST(LocalizedValueWrites, SecondDescInstanceIsTheOneThatChanges) {
  auto plugin = read_localized(0x80, 2, string_id(3));
  fo4::localization::LocalizedStringTable table;
  table.kind = fo4::localization::StringTableKind::dlstrings;
  EXPECT_EQ(fo4::add_record_localized_string(plugin, fo4::FormKey::parse(k_key), k_desc, 1,
                                             "second", table),
            fo4::LocalizedValueStatus::updated);
  EXPECT_EQ(stored_id(plugin, 0), 3u);
  EXPECT_EQ(stored_id(plugin, 1), 1u);
}
TEST(LocalizedValueWrites, RefusalsLeaveBytesAndTheTableAlone) {
  const auto key = fo4::FormKey::parse(k_key);
  auto inline_plugin = read_localized(0, 1, inline_text("Inline"));
  fo4::localization::LocalizedStringTable table;
  EXPECT_EQ(fo4::add_record_localized_string(inline_plugin, key, k_desc, 0, "text", table),
            fo4::LocalizedValueStatus::plugin_not_localized);
  EXPECT_TRUE(table.entries.empty());
  EXPECT_EQ(stored_id(inline_plugin, 0), 0xFFFFFFFFu);
  auto plugin = read_localized(0x80, 1, string_id(0));
  EXPECT_EQ(fo4::add_record_localized_string(plugin, key, k_edid, 0, "text", table),
            fo4::LocalizedValueStatus::field_not_localized);
  EXPECT_EQ(fo4::add_record_localized_string(plugin, fo4::FormKey::parse("000900:Patch.esp"),
                                             k_desc, 0, "text", table),
            fo4::LocalizedValueStatus::record_missing);
  EXPECT_EQ(fo4::add_record_localized_string(plugin, key, k_desc, 1, "text", table),
            fo4::LocalizedValueStatus::subrecord_missing);
  EXPECT_EQ(fo4::add_record_localized_string(plugin, key, k_desc, 0, "", table),
            fo4::LocalizedValueStatus::empty_text);
  EXPECT_TRUE(table.entries.empty());
  EXPECT_EQ(stored_id(plugin, 0), 0u);
  auto short_payload = read_localized(0x80, 1, std::vector<std::byte>{std::byte{1}});
  EXPECT_EQ(
      fo4::add_record_localized_string(short_payload, key, k_desc, 0, "text", table),
      fo4::LocalizedValueStatus::payload_not_an_id);
  EXPECT_TRUE(table.entries.empty());
}
TEST(LocalizedValueWrites, WritingAnExistingIdStillRequiresPersistingTheNewTableEntry) {
  auto plugin = read_localized(0x80, 1, string_id(1));
  fo4::localization::LocalizedStringTable table;
  table.kind = fo4::localization::StringTableKind::dlstrings;
  table.entries.push_back({0, {}});
  EXPECT_EQ(fo4::add_record_localized_string(plugin, fo4::FormKey::parse(k_key), k_desc, 0,
                                             "same", table),
            fo4::LocalizedValueStatus::updated);
  EXPECT_EQ(stored_id(plugin, 0), 1u);
  EXPECT_EQ(table.entries.size(), 2u);
}
TEST(LocalizedValueWrites, TheTextAlreadyAtTheCurrentIdChangesNothing) {
  auto plugin = read_localized(0x80, 1, string_id(1));
  fo4::localization::LocalizedStringTable table;
  table.kind = fo4::localization::StringTableKind::dlstrings;
  ASSERT_EQ(fo4::localization::add_string(table, "same"), 1u);
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::add_record_localized_string(plugin, fo4::FormKey::parse(k_key), k_desc, 0, "same", table),
            fo4::LocalizedValueStatus::unchanged);
  EXPECT_EQ(table.entries.size(), 1u);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(LocalizedValueWrites, RefusesAStringTableOfTheWrongKind) {
  auto plugin = read_localized(0x80, 1, string_id(0));
  fo4::localization::LocalizedStringTable table;
  table.kind = fo4::localization::StringTableKind::strings;
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::add_record_localized_string(plugin, fo4::FormKey::parse(k_key), k_desc, 0,
                                             "wrong table", table),
            fo4::LocalizedValueStatus::table_kind_mismatch);
  EXPECT_TRUE(table.entries.empty());
  EXPECT_EQ(stored_id(plugin, 0), 0u);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
}  // namespace sec_test_localized_value_writes
namespace sec_test_record_json {
namespace {
struct Sub {
  std::string signature;
  std::string data;
};
struct Rec {
  std::string signature;
  std::uint32_t form_id;
  std::string editor_id;
  std::vector<Sub> subs;
};
std::string zstr(std::string_view text) {
  return std::string(text) + std::string(1, '\0');
}
std::vector<std::byte> make_plugin(const std::vector<Rec>& records, std::uint32_t tes4_flags) {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(tes4_flags, 1.0f, {});
  for (const auto& spec : records) {
    const auto group = fo4::test::begin_group(out, spec.signature, 0);
    const auto record = fo4::test::begin_record(out, spec.signature, 0, spec.form_id);
    fo4::test::write_subrecord(out, "EDID", zstr(spec.editor_id));
    for (const auto& sub : spec.subs) fo4::test::write_subrecord(out, sub.signature, sub.data);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
fo4::Plugin plugin_with(const std::vector<Rec>& records, std::uint32_t tes4_flags = 0) {
  return fo4::read_plugin(make_plugin(records, tes4_flags), "Base.esm");
}
bool contains(const std::string& text, std::string_view needle) {
  return text.find(needle) != std::string::npos;
}
}
TEST(RecordJson, KywdColorRowsDecodeEmbeddedBytes) {
  const auto plugin = plugin_with({{"KYWD", 0x800, "KwWidget", {{"CNAM", std::string("\x10\x20\x30\x40", 4)}}}});
  const auto key = fo4::FormKey::parse("000800:Base.esm");
  const auto json = fo4::record_to_json(plugin, key);
  EXPECT_TRUE(contains(json, "\"formKey\":\"" + key.to_string() + "\""));
  EXPECT_TRUE(contains(json, "\"signature\":\"KYWD\""));
  EXPECT_TRUE(contains(json, "\"editorId\":\"KwWidget\""));
  EXPECT_TRUE(contains(json, "\"sig\":\"CNAM\",\"fields\":["));
  EXPECT_TRUE(contains(json, "\"name\":\"Color red\""));
  EXPECT_TRUE(contains(json, "\"value\":\"16\""));
  EXPECT_TRUE(contains(json, "\"name\":\"Color alpha\""));
  EXPECT_TRUE(contains(json, "\"value\":\"64\""));
}
TEST(RecordJson, MiscDestructionRowDecodesHealth) {
  const auto plugin = plugin_with({{"MISC", 0x802, "MiscBolt", {{"DEST", std::string("\x64\0\0\0\0\0\0\0", 8)}}}});
  const auto json = fo4::record_to_json(plugin, fo4::FormKey::parse("000802:Base.esm"));
  EXPECT_TRUE(contains(json, "\"signature\":\"MISC\""));
  EXPECT_TRUE(contains(json, "\"name\":\"Destruction health\""));
  EXPECT_TRUE(contains(json, "\"value\":\"100\""));
}
TEST(RecordJson, UnmappedSubrecordFallsBackToRawHex) {
  const auto plugin = plugin_with({{"MISC", 0x802, "MiscBolt", {{"ZZZZ", std::string("\xAB\xCD", 2)}}}});
  const auto json = fo4::record_to_json(plugin, fo4::FormKey::parse("000802:Base.esm"));
  EXPECT_TRUE(contains(json, "{\"sig\":\"ZZZZ\",\"fields\":[],\"raw\":\"abcd\"}"));
}
TEST(RecordJson, RawFallbackCanBeDisabled) {
  const auto plugin = plugin_with({{"MISC", 0x802, "MiscBolt", {{"ZZZZ", std::string("\xAB\xCD", 2)}}}});
  const auto json =
      fo4::record_to_json(plugin, fo4::FormKey::parse("000802:Base.esm"), fo4::RecordJsonOptions{.include_raw = false});
  EXPECT_TRUE(contains(json, "{\"sig\":\"ZZZZ\",\"fields\":[]}"));
  EXPECT_FALSE(contains(json, "\"raw\""));
}
TEST(RecordJson, LocalizedFullReportsStringId) {
  const auto plugin =
      plugin_with({{"KYWD", 0x800, "KwWidget", {{"FULL", std::string("\x04\x03\x02\x01", 4)}}}}, 0x80);
  const auto json = fo4::record_to_json(plugin, fo4::FormKey::parse("000800:Base.esm"));
  EXPECT_TRUE(contains(json, "\"sig\":\"FULL\",\"fields\":[{\"name\":\"FULL\""));
  EXPECT_TRUE(contains(json, "\"value\":\"\""));
  EXPECT_TRUE(contains(json, "\"stringId\":16909060"));
}
TEST(RecordJson, InlineFullTextWhenPluginIsNotLocalized) {
  const auto plugin = plugin_with({{"KYWD", 0x800, "KwWidget", {{"FULL", zstr("Shiny Gadget")}}}});
  const auto json = fo4::record_to_json(plugin, fo4::FormKey::parse("000800:Base.esm"));
  EXPECT_TRUE(contains(json, "\"value\":\"Shiny Gadget\""));
  EXPECT_FALSE(contains(json, "\"stringId\""));
}
TEST(RecordJson, Windows1252InlineTextIsEmittedAsValidUtf8) {
  const auto plugin = plugin_with({{"KYWD", 0x800, "KwWidget", {{"FULL", zstr("Caf\xE9 \x92s")}}}});
  const auto json = fo4::record_to_json(plugin, fo4::FormKey::parse("000800:Base.esm"));
  EXPECT_TRUE(contains(json, "\"value\":\"Caf\xC3\xA9 \xE2\x80\x99s\""));
  EXPECT_NO_THROW(EXPECT_TRUE(nlohmann::json::parse(json).is_object()));
}
TEST(RecordJson, ValidUtf8InlineTextIsEmittedUnchanged) {
  const auto plugin = plugin_with({{"KYWD", 0x800, "KwWidget", {{"FULL", zstr("Caf\xC3\xA9 \xE2\x80\x99s")}}}});
  const auto json = fo4::record_to_json(plugin, fo4::FormKey::parse("000800:Base.esm"));
  EXPECT_TRUE(contains(json, "\"value\":\"Caf\xC3\xA9 \xE2\x80\x99s\""));
  EXPECT_FALSE(contains(json, "\xC3\x83"));
  EXPECT_NO_THROW(EXPECT_TRUE(nlohmann::json::parse(json).is_object()));
}
TEST(RecordJson, Windows1252EditorIdIsEmittedAsValidUtf8) {
  const auto plugin = plugin_with({{"KYWD", 0x800, "Caf\xE9Kw", {}}});
  const auto json = fo4::record_to_json(plugin, fo4::FormKey::parse("000800:Base.esm"));
  EXPECT_TRUE(contains(json, "\"editorId\":\"Caf\xC3\xA9Kw\""));
  EXPECT_NO_THROW(EXPECT_TRUE(nlohmann::json::parse(json).is_object()));
}
TEST(RecordJson, StringValueEscapesQuotesBackslashesNewlinesAndControlBytes) {
  const std::string text = std::string("Say \"hi\" \\ now\nline\x01") + "\x7F";
  const auto plugin = plugin_with({{"KYWD", 0x800, "KwWidget", {{"FULL", zstr(text)}}}});
  const auto json = fo4::record_to_json(plugin, fo4::FormKey::parse("000800:Base.esm"));
  EXPECT_TRUE(contains(json, "\"value\":\"Say \\\"hi\\\" \\\\ now\\nline\\u0001\x7F\""));
  const auto parsed = nlohmann::json::parse(json);
  std::string value;
  for (const auto& sub : parsed.at("subrecords")) {
    if (sub.at("sig").get<std::string>() != "FULL") continue;
    value = sub.at("fields").at(0).at("value").get<std::string>();
  }
  EXPECT_EQ(value, text);
}
TEST(RecordJson, UnknownRecordIsOutOfRange) {
  const auto plugin = plugin_with({{"KYWD", 0x800, "KwWidget", {}}});
  EXPECT_THROW(fo4::record_to_json(plugin, fo4::FormKey::parse("000900:Base.esm")), std::out_of_range);
}
}  // namespace sec_test_record_json
