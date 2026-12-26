#include "core_test_common.hpp"
#include "temp_data_dir.hpp"
#include <nlohmann/json.hpp>
#include <system_error>
#include <variant>
#include <fstream>
#include "fo4/localization/strings.hpp"
#include "corruption_harness.hpp"
#include "../../src/plugin/text_export_format.hpp"
#include "../../src/plugin/yaml_document.hpp"
#include "fo4/checks/source_validate.hpp"
namespace sec_test_text_export {
namespace {
std::vector<std::byte> misc_plugin(const std::vector<std::uint32_t>& form_ids) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(form_ids.size() + 1));
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto grup = fo4::test::begin_group(out, "MISC", 0);
  for (const auto form_id : form_ids) {
    const auto rec = fo4::test::begin_record(out, "MISC", 0, form_id);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"Item\0", 5});
    fo4::test::end_record(out, rec);
  }
  fo4::test::end_group(out, grup);
  return out.bytes;
}
fo4::Plugin items_plugin(const std::vector<std::uint32_t>& form_ids) {
  return fo4::read_plugin(misc_plugin(form_ids), "Items.esp");
}
void replace_in_file(const std::filesystem::path& path, const std::string& from, const std::string& to) {
  std::ifstream in{path, std::ios::binary};
  std::string text{std::istreambuf_iterator<char>{in}, {}};
  in.close();
  const auto at = text.find(from);
  ASSERT_NE(at, std::string::npos) << from;
  text.replace(at, from.size(), to);
  std::ofstream out{path, std::ios::binary | std::ios::trunc};
  out << text;
}
std::string form_id_label(std::uint32_t form_id) {
  std::string label(4, '\0');
  for (std::size_t byte = 0; byte < 4; ++byte) {
    label[byte] = static_cast<char>(form_id >> (8 * byte));
  }
  return label;
}
void write_tes4(fo4::test::ByteWriter& out, std::uint32_t record_count) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(record_count);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
}
fo4::Plugin non_plain_subrecord_plugin() {
  fo4::test::ByteWriter out;
  write_tes4(out, 2);
  const auto grup = fo4::test::begin_group(out, "MISC", 0);
  const auto rec = fo4::test::begin_record(out, "MISC", 0, 0x801);
  fo4::test::write_subrecord(out, std::string_view{"\x01IAD", 4}, std::string_view{"Imad\0", 5});
  fo4::test::write_subrecord(out, "@IAD", std::string_view{"Tail\0", 5});
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grup);
  return fo4::read_plugin(out.bytes, "Items.esp");
}
fo4::Plugin nested_group_plugin() {
  fo4::test::ByteWriter out;
  write_tes4(out, 10);
  const auto wrld_group = fo4::test::begin_group(out, "WRLD", 0);
  const auto wrld = fo4::test::begin_record(out, "WRLD", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"World\0", 6});
  fo4::test::end_record(out, wrld);
  const auto world_children = fo4::test::begin_group(out, form_id_label(0x800), 1);
  const auto cell = fo4::test::begin_record(out, "CELL", 0, 0x801);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Cell\0", 5});
  fo4::test::end_record(out, cell);
  const auto cell_children = fo4::test::begin_group(out, form_id_label(0x801), 6);
  const auto refr = fo4::test::begin_record(out, "REFR", 0, 0x802);
  fo4::test::write_subrecord(out, "NAME", std::string_view{"\x01\x00\x00\x00", 4});
  fo4::test::end_record(out, refr);
  const auto persistent = fo4::test::begin_group(out, form_id_label(0x801), 8);
  const auto persistent_refr = fo4::test::begin_record(out, "REFR", 0, 0x803);
  fo4::test::end_record(out, persistent_refr);
  fo4::test::end_group(out, persistent);
  const auto temporary = fo4::test::begin_group(out, form_id_label(0x801), 9);
  const auto temporary_refr = fo4::test::begin_record(out, "REFR", 0, 0x804);
  fo4::test::end_record(out, temporary_refr);
  fo4::test::end_group(out, temporary);
  fo4::test::end_group(out, cell_children);
  fo4::test::end_group(out, world_children);
  fo4::test::end_group(out, wrld_group);
  return fo4::read_plugin(out.bytes, "Items.esp");
}
fo4::Plugin repeated_top_level_group_plugin() {
  fo4::test::ByteWriter out;
  write_tes4(out, 4);
  for (const std::uint32_t form_id : {0x801u, 0x802u}) {
    const auto grup = fo4::test::begin_group(out, "MISC", 0);
    const auto rec = fo4::test::begin_record(out, "MISC", 0, form_id);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"Item\0", 5});
    fo4::test::end_record(out, rec);
    fo4::test::end_group(out, grup);
  }
  return fo4::read_plugin(out.bytes, "Items.esp");
}
fo4::Plugin destruction_plugin() {
  fo4::test::ByteWriter out;
  write_tes4(out, 2);
  const auto grup = fo4::test::begin_group(out, "MISC", 0);
  const auto rec = fo4::test::begin_record(out, "MISC", 0, 0x801);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Item\0", 5});
  fo4::test::write_subrecord(out, "DEST", std::string_view{"\x2C\x01\x00\x00\x02\x00\x00\x00", 8});
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grup);
  return fo4::read_plugin(out.bytes, "Items.esp");
}
fo4::Plugin single_subrecord_plugin(std::string_view record, std::string_view subrecord, std::string_view payload) {
  fo4::test::ByteWriter out;
  write_tes4(out, 2);
  const auto grup = fo4::test::begin_group(out, record, 0);
  const auto rec = fo4::test::begin_record(out, record, 0, 0x801);
  fo4::test::write_subrecord(out, subrecord, payload);
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grup);
  return fo4::read_plugin(out.bytes, "Items.esp");
}
std::string destruction_payload(std::uint8_t flags) {
  std::string payload{"\x2C\x01\x00\x00\x02\x00\x00\x00", 8};
  payload[5] = static_cast<char>(flags);
  return payload;
}
nlohmann::json exported_labels(const fo4::Plugin& plugin, const std::string& file) {
  fo4::test::TempDataDir scratch;
  const auto dir = fo4::export_plugin_text(plugin, scratch.path(), fo4::TextExportOptions{true});
  const auto record = nlohmann::json::parse(fo4::test::folder_contents(dir).at(file));
  return record.at("labels");
}
void tamper_labels(nlohmann::json& node) {
  if (node.is_object() && node.contains("labels")) {
    for (auto& label : node.at("labels")) {
      label["subrecord"] = "ZZZZ";
      label["field"] = "forged";
      label["value"] = "tampered";
    }
  }
  if (node.is_object() || node.is_array()) {
    for (auto& child : node) tamper_labels(child);
  }
}
void tamper_export(const std::filesystem::path& dir) {
  for (const auto& entry : std::filesystem::recursive_directory_iterator(dir)) {
    if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
    std::ifstream in{entry.path(), std::ios::binary};
    auto document = nlohmann::json::parse(in);
    in.close();
    tamper_labels(document);
    std::ofstream out{entry.path(), std::ios::binary | std::ios::trunc};
    out << document.dump(2) << "\n";
  }
}
}  // namespace
TEST(TextExportFailClosed, RejectsOddLengthHexOnImport) {
  const auto plugin = items_plugin({0x801});
  fo4::test::TempDataDir scratch;
  const auto dir = fo4::export_plugin_text(plugin, scratch.path());
  replace_in_file(dir / "MISC/000801@Items.esp.json", "\"hex\": \"4974656d00\"",
                  "\"hex\": \"4974656d0\"");
  EXPECT_THROW(static_cast<void>(fo4::import_plugin_text(dir)), std::invalid_argument);
}
TEST(TextExportFailClosed, RejectsNonHexDigitInSubrecordOnImport) {
  const auto plugin = items_plugin({0x801});
  fo4::test::TempDataDir scratch;
  const auto dir = fo4::export_plugin_text(plugin, scratch.path());
  replace_in_file(dir / "MISC/000801@Items.esp.json", "\"hex\": \"4974656d00\"",
                  "\"hex\": \"4974656d0g\"");
  EXPECT_THROW(static_cast<void>(fo4::import_plugin_text(dir)), std::invalid_argument);
}
TEST(TextExportFailClosed, RejectsWrongFormatMarkerOrMissingHeaderOnImport) {
  const auto plugin = items_plugin({0x801});
  fo4::test::TempDataDir scratch;
  const auto dir = fo4::export_plugin_text(plugin, scratch.path());
  replace_in_file(dir / "header.json", "\"format\": \"fo4txt/1\"", "\"format\": \"fo4txt/9\"");
  EXPECT_THROW(static_cast<void>(fo4::import_plugin_text(dir)), std::invalid_argument);
  std::filesystem::remove(dir / "header.json");
  EXPECT_THROW(static_cast<void>(fo4::import_plugin_text(dir)), std::invalid_argument);
}
TEST(TextExportFailClosed, RejectsNonWindows1252PluginFilenameOnExport) {
  const auto plugin = fo4::make_empty_plugin("\xE4\xB8\xAD.esp");
  fo4::test::TempDataDir scratch;
  EXPECT_THROW(static_cast<void>(fo4::export_plugin_text(plugin, scratch.path())), std::invalid_argument);
  EXPECT_TRUE(std::filesystem::is_empty(scratch.path()));
}
TEST(TextExportFailClosed, RejectsNonWindows1252PluginFilenameOnImport) {
  const auto plugin = items_plugin({0x801});
  fo4::test::TempDataDir scratch;
  const auto dir = fo4::export_plugin_text(plugin, scratch.path());
  replace_in_file(dir / "header.json", "\"filename\": \"Items.esp\"", "\"filename\": \"\xE4\xB8\xAD.esp\"");
  EXPECT_THROW(static_cast<void>(fo4::import_plugin_text(dir)), std::invalid_argument);
}
TEST(TextExportFailClosed, RejectsInvalidUtf8InJsonStringOnImport) {
  const auto plugin = items_plugin({0x801});
  fo4::test::TempDataDir scratch;
  const auto dir = fo4::export_plugin_text(plugin, scratch.path());
  replace_in_file(dir / "header.json", "\"filename\": \"Items.esp\"", "\"filename\": \"\xFF.esp\"");
  EXPECT_THROW(static_cast<void>(fo4::import_plugin_text(dir)), std::invalid_argument);
}
TEST(TextExportFailClosed, RejectsManifestNamingMissingRecordFileOnImport) {
  const auto plugin = items_plugin({0x801});
  fo4::test::TempDataDir scratch;
  const auto dir = fo4::export_plugin_text(plugin, scratch.path());
  std::filesystem::remove(dir / "MISC/000801@Items.esp.json");
  EXPECT_THROW(static_cast<void>(fo4::import_plugin_text(dir)), std::invalid_argument);
}
TEST(TextExportFailClosed, RefusesToExportIntoNonEmptyForeignFolder) {
  const auto plugin = items_plugin({0x801});
  fo4::test::TempDataDir scratch;
  const auto foreign = scratch.path() / "Items.esp.fo4txt";
  std::filesystem::create_directories(foreign);
  {
    std::ofstream notes{foreign / "notes.txt", std::ios::binary};
    notes << "mine";
  }
  EXPECT_THROW(static_cast<void>(fo4::export_plugin_text(plugin, scratch.path())), std::runtime_error);
  EXPECT_TRUE(std::filesystem::exists(foreign / "notes.txt"));
}
TEST(TextExportFailClosed, SameFormKeyTwiceGetsDeterministicCollisionSuffix) {
  const auto plugin = items_plugin({0x801, 0x801});
  fo4::test::TempDataDir scratch;
  const auto dir = fo4::export_plugin_text(plugin, scratch.path());
  EXPECT_TRUE(std::filesystem::exists(dir / "MISC/000801@Items.esp.json"));
  EXPECT_TRUE(std::filesystem::exists(dir / "MISC/000801@Items.esp~2.json"));
  const auto imported = fo4::import_plugin_text(dir);
  EXPECT_EQ(fo4::write_plugin(imported), fo4::write_plugin(fo4::test::canonical_plugin(plugin)));
}
TEST(TextExportFailClosed, ReexportRemovesFilesOfRecordsThatWereDeleted) {
  fo4::test::TempDataDir scratch;
  static_cast<void>(fo4::export_plugin_text(items_plugin({0x801, 0x802}), scratch.path()));
  const auto dir = fo4::export_plugin_text(items_plugin({0x801}), scratch.path());
  EXPECT_TRUE(std::filesystem::exists(dir / "MISC/000801@Items.esp.json"));
  EXPECT_FALSE(std::filesystem::exists(dir / "MISC/000802@Items.esp.json"));
}
TEST(TextExportFailClosed, ReexportRecoversStrandedBackupWhenTargetIsMissing) {
  fo4::test::TempDataDir scratch;
  const auto plugin = items_plugin({0x801});
  const auto dir = fo4::export_plugin_text(plugin, scratch.path());
  const auto stranded = scratch.path() / ".Items.esp.fo4txt.old.0";
  std::filesystem::rename(dir, stranded);
  ASSERT_FALSE(std::filesystem::exists(dir));
  const auto recovered = fo4::export_plugin_text(plugin, scratch.path());
  EXPECT_TRUE(std::filesystem::exists(recovered / "header.json"));
  EXPECT_FALSE(std::filesystem::exists(stranded));
}
TEST(TextExportFailClosed, TimestampChangeRewritesOnlyThatRecordFile) {
  const auto plugin = items_plugin({0x801, 0x802});
  auto retimed = plugin;
  std::get<fo4::Record>(retimed.groups[0].children[1]).header.timestamp = 7;
  fo4::test::TempDataDir before;
  fo4::test::TempDataDir after;
  const auto old_files = fo4::test::folder_contents(fo4::export_plugin_text(plugin, before.path()));
  const auto new_files = fo4::test::folder_contents(fo4::export_plugin_text(retimed, after.path()));
  ASSERT_EQ(old_files.size(), new_files.size());
  std::vector<std::string> changed;
  for (const auto& [name, text] : old_files) {
    if (new_files.at(name) != text) changed.push_back(name);
  }
  EXPECT_EQ(changed, std::vector<std::string>{"MISC/000802@Items.esp.json"});
}
TEST(TextExportFailClosed, ReexportRefusesForeignFileInsideSignatureFolderAndDeletesNothing) {
  fo4::test::TempDataDir scratch;
  const auto dir = fo4::export_plugin_text(items_plugin({0x801, 0x802}), scratch.path());
  {
    std::ofstream notes{dir / "MISC/notes.txt", std::ios::binary};
    notes << "mine";
  }
  EXPECT_THROW(static_cast<void>(fo4::export_plugin_text(items_plugin({0x801}), scratch.path())),
               std::runtime_error);
  EXPECT_TRUE(std::filesystem::exists(dir / "header.json"));
  EXPECT_TRUE(std::filesystem::exists(dir / "MISC/000802@Items.esp.json"));
  EXPECT_TRUE(std::filesystem::exists(dir / "MISC/notes.txt"));
}
TEST(TextExportFailClosed, ReexportRefusesForeignJsonInRepeatedGroupFolders) {
  fo4::test::TempDataDir scratch;
  const auto plugin = repeated_top_level_group_plugin();
  const auto dir = fo4::export_plugin_text(plugin, scratch.path());
  for (const auto& folder : {"MISC~0", "MISC~2"}) {
    std::filesystem::create_directories(dir / folder);
    const auto notes = dir / folder / "notes.json";
    {
      std::ofstream out{notes, std::ios::binary};
      out << "mine";
    }
    EXPECT_THROW(static_cast<void>(fo4::export_plugin_text(plugin, scratch.path())), std::runtime_error);
    EXPECT_TRUE(std::filesystem::exists(dir / "header.json"));
    EXPECT_TRUE(std::filesystem::exists(dir / "MISC~2/_group.json"));
    EXPECT_TRUE(std::filesystem::exists(notes));
    std::filesystem::remove(notes);
    if (std::string_view(folder) == "MISC~0") std::filesystem::remove(dir / folder);
  }
}
TEST(TextExportFailClosed, ReexportRefusesLinkedGroupFolderAndKeepsTarget) {
  fo4::test::TempDataDir scratch;
  fo4::test::TempDataDir outside;
  const auto plugin = repeated_top_level_group_plugin();
  const auto dir = fo4::export_plugin_text(plugin, scratch.path());
  const auto notes = outside.path() / "notes.json";
  {
    std::ofstream out{notes, std::ios::binary};
    out << "mine";
  }
  std::error_code error;
  std::filesystem::create_directory_symlink(outside.path(), dir / "MISC~3", error);
  if (error) GTEST_SKIP() << "directory symlinks unavailable: " << error.message();
  EXPECT_THROW(static_cast<void>(fo4::export_plugin_text(plugin, scratch.path())), std::runtime_error);
  EXPECT_TRUE(std::filesystem::exists(notes));
  EXPECT_TRUE(std::filesystem::exists(dir / "header.json"));
}
TEST(TextExportFailClosed, ReplacedStagingDirSymlinkDoesNotModifyExternalFile) {
  fo4::test::TempDataDir scratch;
  fo4::test::TempDataDir outside;
  const auto sentinel = outside.path() / "header.json";
  {
    std::ofstream out{sentinel, std::ios::binary};
    out << "external-sentinel";
  }
  struct HookContext {
    std::filesystem::path outside_dir;
    std::filesystem::path moved_aside;
    bool swapped{false};
  };
  static HookContext* active_ctx = nullptr;
  HookContext ctx{outside.path(), scratch.path() / "moved_aside", false};
  active_ctx = &ctx;
  struct ResetHook {
    ~ResetHook() {
      fo4::text_export::set_staging_after_reserve_hook_for_test(nullptr);
      active_ctx = nullptr;
    }
  } reset_hook;
  fo4::text_export::set_staging_after_reserve_hook_for_test([](const std::filesystem::path& staging_dir) {
    std::error_code ec;
    std::filesystem::rename(staging_dir, active_ctx->moved_aside, ec);
    if (ec) return;
    std::filesystem::create_directory_symlink(active_ctx->outside_dir, staging_dir, ec);
    if (ec) {
      std::error_code restore_ec;
      std::filesystem::rename(active_ctx->moved_aside, staging_dir, restore_ec);
      return;
    }
    active_ctx->swapped = true;
  });

  const auto plugin = items_plugin({0x801});
  if (ctx.swapped) {
    FAIL() << "hook ran before export";
  }
  try {
    static_cast<void>(fo4::export_plugin_text(plugin, scratch.path()));
    EXPECT_FALSE(ctx.swapped) << "export must not succeed when staging directory was replaced by a symlink";
  } catch (const std::runtime_error&) {
    EXPECT_TRUE(ctx.swapped);
  }
  std::ifstream in{sentinel, std::ios::binary};
  const std::string after{std::istreambuf_iterator<char>{in}, {}};
  EXPECT_EQ(after, "external-sentinel");
}
TEST(TextExportFailClosed, ImportAllowsRealDirWithTrailingSlashAndRejectsSymlinkWithTrailingSlash) {
  fo4::test::TempDataDir scratch;
  const auto dir = fo4::export_plugin_text(items_plugin({0x801}), scratch.path());
  EXPECT_NO_THROW(static_cast<void>(fo4::import_plugin_text(dir / "")));
  const auto link = scratch.path() / "linked.fo4txt";
  std::error_code ec;
  std::filesystem::create_directory_symlink(dir, link, ec);
  if (ec) GTEST_SKIP() << "directory symlinks unavailable: " << ec.message();
  EXPECT_THROW(static_cast<void>(fo4::import_plugin_text(link)), std::invalid_argument);
  EXPECT_THROW(static_cast<void>(fo4::import_plugin_text(link / "")), std::invalid_argument);
}
TEST(TextExportFailClosed, ImportDropsEmptyCompressedPayloadAndRebuildsOnSave) {
  auto plugin = items_plugin({0x801});
  auto& rec = std::get<fo4::Record>(plugin.groups[0].children[0]);
  rec.compressed = true;
  rec.header.flags = fo4::RecordFlags{rec.header.flags.value() | fo4::RecordFlags::compressed};
  rec.original_range.clear();
  plugin.original_range.clear();
  const auto round = fo4::read_plugin(fo4::write_plugin(plugin), "Items.esp");
  fo4::test::TempDataDir scratch;
  const auto dir = fo4::export_plugin_text(round, scratch.path());
  const auto rec_path = dir / "MISC/000801@Items.esp.json";
  std::string text;
  {
    std::ifstream in{rec_path, std::ios::binary};
    text.assign(std::istreambuf_iterator<char>{in}, {});
  }
  const auto b64_pos = text.find("\"base64\": \"");
  ASSERT_NE(b64_pos, std::string::npos);
  const auto val_start = b64_pos + 11;
  const auto val_end = text.find('"', val_start);
  ASSERT_NE(val_end, std::string::npos);
  text.replace(val_start, val_end - val_start, "");
  {
    std::ofstream out{rec_path, std::ios::binary | std::ios::trunc};
    out << text;
  }
  const auto imported = fo4::import_plugin_text(dir);
  const auto saved = fo4::write_plugin(imported);
  const auto reloaded = fo4::read_plugin(saved, "Items.esp");
  EXPECT_FALSE(std::get<fo4::Record>(reloaded.groups[0].children[0]).undecodable);
}
TEST(TextExportFailClosed, RecordWithoutOwnerIsNamedRawAndDoesNotFailExport) {
  fo4::test::TempDataDir scratch;
  const auto dir = fo4::export_plugin_text(items_plugin({0, 0, 0x02000801}), scratch.path());
  EXPECT_TRUE(std::filesystem::exists(dir / "MISC/RAW_00000000.json"));
  EXPECT_TRUE(std::filesystem::exists(dir / "MISC/RAW_00000000~2.json"));
  EXPECT_TRUE(std::filesystem::exists(dir / "MISC/RAW_02000801.json"));
  EXPECT_NO_THROW(static_cast<void>(fo4::import_plugin_text(dir)));
}
TEST(TextExportRoundTrip, NonPlainSubrecordSignaturesRoundTripToCanonicalBytes) {
  const auto plugin = non_plain_subrecord_plugin();
  fo4::test::TempDataDir scratch;
  const auto dir = fo4::export_plugin_text(plugin, scratch.path());
  const auto files = fo4::test::folder_contents(dir);
  const auto& record = files.at("MISC/000801@Items.esp.json");
  EXPECT_NE(record.find("\"sig\": \"0x44414901\""), std::string::npos);
  EXPECT_NE(record.find("\"sig\": \"@IAD\""), std::string::npos);
  EXPECT_EQ(fo4::write_plugin(fo4::import_plugin_text(dir)),
            fo4::write_plugin(fo4::test::canonical_plugin(plugin)));
}
TEST(TextExportRoundTrip, StaleHedrRecordCountSurvivesTheRoundTripUntilTheStructureChanges) {
  // An unchanged plugin must keep its stored HEDR count even when it is wrong, as in the shipped Fallout4.esm.
  fo4::test::ByteWriter out;
  write_tes4(out, 9);
  const auto grup = fo4::test::begin_group(out, "MISC", 0);
  const auto rec = fo4::test::begin_record(out, "MISC", 0, 0x801);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Item\0", 5});
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grup);
  const auto plugin = fo4::read_plugin(out.bytes, "Stale.esp");
  ASSERT_EQ(plugin.header.record_count, 9u);
  fo4::test::TempDataDir first;
  const auto dir = fo4::export_plugin_text(plugin, first.path());
  const auto header = nlohmann::json::parse(fo4::test::folder_contents(dir).at("header.json"));
  EXPECT_EQ(header.at("record_count").at("stored"), 9u);
  EXPECT_EQ(header.at("record_count").at("counted"), 2u);
  auto imported = fo4::import_plugin_text(dir);
  EXPECT_EQ(fo4::write_plugin(imported), out.bytes);
  fo4::test::TempDataDir second;
  EXPECT_EQ(fo4::test::folder_contents(fo4::export_plugin_text(imported, second.path())),
            fo4::test::folder_contents(dir));
  auto extra = std::get<fo4::Record>(imported.groups.front().children.front());
  extra.header.form_id = fo4::RawFormId{0x802};
  imported.groups.front().children.push_back(std::move(extra));
  EXPECT_EQ(fo4::read_plugin(fo4::write_plugin(imported), "Stale.esp").header.record_count, 3u);
}
TEST(TextExportRoundTrip, CorrectHedrRecordCountAddsNoRecordCountKey) {
  const auto plugin = items_plugin({0x801});
  fo4::test::TempDataDir scratch;
  const auto dir = fo4::export_plugin_text(plugin, scratch.path());
  const auto header = nlohmann::json::parse(fo4::test::folder_contents(dir).at("header.json"));
  EXPECT_FALSE(header.contains("record_count"));
}
TEST(TextExportRoundTrip, NestedFormIdGroupsRoundTripAndReexportIdentically) {
  const auto plugin = nested_group_plugin();
  fo4::test::TempDataDir first;
  const auto first_dir = fo4::export_plugin_text(plugin, first.path());
  EXPECT_TRUE(std::filesystem::exists(first_dir / "REFR/000804@Items.esp.json"));
  const auto imported = fo4::import_plugin_text(first_dir);
  EXPECT_EQ(fo4::write_plugin(imported), fo4::write_plugin(fo4::test::canonical_plugin(plugin)));
  fo4::test::TempDataDir second;
  const auto second_dir = fo4::export_plugin_text(imported, second.path());
  EXPECT_EQ(fo4::test::folder_contents(second_dir), fo4::test::folder_contents(first_dir));
}
TEST(TextExportRoundTrip, RepeatedTopLevelGroupLabelsKeepEveryGroupAndReexportIdentically) {
  const auto plugin = repeated_top_level_group_plugin();
  ASSERT_EQ(plugin.groups.size(), 2u);
  fo4::test::TempDataDir first;
  const auto first_dir = fo4::export_plugin_text(plugin, first.path());
  const auto imported = fo4::import_plugin_text(first_dir);
  EXPECT_EQ(fo4::write_plugin(imported), fo4::write_plugin(fo4::test::canonical_plugin(plugin)));
  fo4::test::TempDataDir second;
  const auto second_dir = fo4::export_plugin_text(imported, second.path());
  EXPECT_EQ(fo4::test::folder_contents(second_dir), fo4::test::folder_contents(first_dir));
  EXPECT_NO_THROW(static_cast<void>(fo4::export_plugin_text(imported, second.path())));
}
TEST(TextExportSchemaLabels, LabelsOnAndOffImportToIdenticalBytes) {
  const auto plugin = destruction_plugin();
  fo4::test::TempDataDir plain;
  fo4::test::TempDataDir labelled;
  const auto plain_dir = fo4::export_plugin_text(plugin, plain.path());
  const auto labelled_dir = fo4::export_plugin_text(plugin, labelled.path(), fo4::TextExportOptions{true});
  EXPECT_NE(fo4::test::folder_contents(labelled_dir).at("MISC/000801@Items.esp.json").find("\"labels\""),
            std::string::npos);
  const auto expected = fo4::write_plugin(fo4::test::canonical_plugin(plugin));
  EXPECT_EQ(fo4::write_plugin(fo4::import_plugin_text(plain_dir)), expected);
  EXPECT_EQ(fo4::write_plugin(fo4::import_plugin_text(labelled_dir)), expected);
}
TEST(TextExportSchemaLabels, TamperedLabelValuesDoNotChangeImportedBytes) {
  const auto plugin = destruction_plugin();
  fo4::test::TempDataDir scratch;
  const auto dir = fo4::export_plugin_text(plugin, scratch.path(), fo4::TextExportOptions{true});
  tamper_export(dir);
  EXPECT_NE(fo4::test::folder_contents(dir).at("MISC/000801@Items.esp.json").find("tampered"),
            std::string::npos);
  EXPECT_EQ(fo4::write_plugin(fo4::import_plugin_text(dir)),
            fo4::write_plugin(fo4::test::canonical_plugin(plugin)));
}
TEST(TextExportSchemaLabels, DestructionHealthLabelNamesFieldAndDecodedValue) {
  const auto plugin = destruction_plugin();
  fo4::test::TempDataDir scratch;
  const auto dir = fo4::export_plugin_text(plugin, scratch.path(), fo4::TextExportOptions{true});
  const auto record =
      nlohmann::json::parse(fo4::test::folder_contents(dir).at("MISC/000801@Items.esp.json"));
  const auto& labels = record.at("labels");
  EXPECT_NE(std::find(labels.begin(), labels.end(),
                      nlohmann::json{{"subrecord", "DEST"}, {"field", "MISC\\DestructionHealth"},
                                     {"offset", 0}, {"value", "300"}}),
            labels.end());
  EXPECT_NE(std::find(labels.begin(), labels.end(),
                      nlohmann::json{{"subrecord", "DEST"}, {"field", "MISC\\DestructionStageCount"},
                                     {"offset", 4}, {"value", "2"}}),
            labels.end());
}
TEST(TextExportSchemaLabels, ZstringLabelConvertsWindows1252ToUtf8) {
  const auto labels = exported_labels(single_subrecord_plugin("DIAL", "FULL", std::string{"Caf\xE9\0", 5}),
                                      "DIAL/000801@Items.esp.json");
  EXPECT_NE(std::find(labels.begin(), labels.end(),
                      nlohmann::json{{"subrecord", "FULL"}, {"field", "DIAL\\Name"}, {"value", "Caf\xC3\xA9"}}),
            labels.end());
}
TEST(TextExportSchemaLabels, FixedStringLabelDropsTrailingNuls) {
  const auto labels = exported_labels(single_subrecord_plugin("RACE", "MTNM", std::string{"AB\0\0", 4}),
                                      "RACE/000801@Items.esp.json");
  EXPECT_NE(std::find(labels.begin(), labels.end(),
                      nlohmann::json{{"subrecord", "MTNM"}, {"field", "RACE\\MovementTypeNames"}, {"value", "AB"}}),
            labels.end());
}
TEST(TextExportSchemaLabels, FlagsLabelJoinsNamedBitsAndKeepsUnnamedRemainder) {
  const auto two_bits = exported_labels(single_subrecord_plugin("MISC", "DEST", destruction_payload(0x03)),
                                        "MISC/000801@Items.esp.json");
  EXPECT_NE(std::find(two_bits.begin(), two_bits.end(),
                      nlohmann::json{{"subrecord", "DEST"}, {"field", "MISC\\DestructionFlags"}, {"offset", 5},
                                     {"value", "VATS Targetable|Large Actor Destroys"}}),
            two_bits.end());
  const auto with_remainder = exported_labels(single_subrecord_plugin("MISC", "DEST", destruction_payload(0x07)),
                                              "MISC/000801@Items.esp.json");
  EXPECT_NE(std::find(with_remainder.begin(), with_remainder.end(),
                      nlohmann::json{{"subrecord", "DEST"}, {"field", "MISC\\DestructionFlags"}, {"offset", 5},
                                     {"value", "VATS Targetable|Large Actor Destroys|4"}}),
            with_remainder.end());
}
TEST(TextExportSchemaLabels, EnumerationLabelShowsNameForStoredValue) {
  const auto labels = exported_labels(single_subrecord_plugin("ADDN", "DNAM", std::string{"\x00\x00\x01\x00", 4}),
                                      "ADDN/000801@Items.esp.json");
  EXPECT_NE(std::find(labels.begin(), labels.end(),
                      nlohmann::json{{"subrecord", "DNAM"}, {"field", "ADDN\\Flags"}, {"offset", 2},
                                     {"value", "Master Particle System"}}),
            labels.end());
}
TEST(TextExportSchemaLabels, DefaultOptionsEmitNoLabelKeyAndMatchLabelsOff) {
  const auto plugin = destruction_plugin();
  fo4::test::TempDataDir implicit;
  fo4::test::TempDataDir explicit_off;
  const auto implicit_files = fo4::test::folder_contents(fo4::export_plugin_text(plugin, implicit.path()));
  const auto off_files =
      fo4::test::folder_contents(fo4::export_plugin_text(plugin, explicit_off.path(), fo4::TextExportOptions{false}));
  EXPECT_EQ(implicit_files, off_files);
  for (const auto& [name, text] : implicit_files) {
    EXPECT_EQ(text.find("\"labels\""), std::string::npos) << name;
  }
}
namespace {
nlohmann::json dial_full_labels(std::string_view payload, bool localized) {
  auto plugin = single_subrecord_plugin("DIAL", "FULL", payload);
  if (localized) plugin.header.tes4_flags = fo4::RecordFlags{fo4::RecordFlags::localized};
  return exported_labels(plugin, "DIAL/000801@Items.esp.json");
}
}  // namespace
TEST(TextExportSchemaLabels, LocalizedPluginStringIdGetsNoLabelButInlineTextStillDoes) {
  const std::string string_id{"\x45\x23\x01\x00", 4};
  EXPECT_TRUE(dial_full_labels(string_id, true).empty());
  EXPECT_EQ(dial_full_labels(std::string{"Abc\0", 4}, false),
            (nlohmann::json{{{"subrecord", "FULL"}, {"field", "DIAL\\Name"}, {"value", "Abc"}}}));
  EXPECT_FALSE(dial_full_labels(std::string{"Caf\xE9\0", 5}, true).empty());
}
}  // namespace sec_test_text_export
namespace sec_test_localized_strings {
namespace {
std::vector<std::byte> bytes(std::string_view text) {
  std::vector<std::byte> out;
  out.reserve(text.size());
  for (const char ch : text) {
    out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  }
  return out;
}
std::string text(const fo4::localization::LocalizedStringEntry& entry) {
  std::string out;
  out.reserve(entry.text.size());
  for (const auto value : entry.text) {
    out.push_back(static_cast<char>(std::to_integer<unsigned char>(value)));
  }
  return out;
}
std::uint32_t u32(const std::vector<std::byte>& data, std::size_t offset) {
  return static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset])) |
         (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset + 1])) << 8) |
         (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset + 2])) << 16) |
         (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset + 3])) << 24);
}
void set_u32(std::vector<std::byte>& data, std::size_t offset, std::uint32_t value) {
  data[offset] = std::byte{static_cast<std::uint8_t>(value)};
  data[offset + 1] = std::byte{static_cast<std::uint8_t>(value >> 8)};
  data[offset + 2] = std::byte{static_cast<std::uint8_t>(value >> 16)};
  data[offset + 3] = std::byte{static_cast<std::uint8_t>(value >> 24)};
}
fo4::localization::LocalizedStringTable sample(fo4::localization::StringTableKind kind) {
  return {
      kind,
      {
          {20, bytes("Shared")},
          {10, bytes("Other")},
          {30, bytes("Shared")},
      },
  };
}
}  // namespace
// Detects: bounded held-source parsing must reject row, record and duplicate-offset text amplification before allocation.
TEST(LocalizedStrings, BoundedParsingRejectsAmplificationAndMalformedOffsets) {
  using namespace fo4::localization;
  for (const auto kind : {StringTableKind::strings, StringTableKind::dlstrings, StringTableKind::ilstrings}) {
    const auto encoded = write_string_table(sample(kind));
    EXPECT_THROW(read_string_table_bounded(encoded, kind, {2, 8, 100}), StringTableError);
    EXPECT_THROW(read_string_table_bounded(encoded, kind, {3, 1, 100}), StringTableError);
    EXPECT_THROW(read_string_table_bounded(encoded, kind, {3, 2, 16}), StringTableError);
    EXPECT_EQ(read_string_table_bounded(encoded, kind, {3, 2, 17}).entries.size(), 3u);
    auto malformed = encoded; set_u32(malformed, 12, 1);
    EXPECT_THROW(read_string_table_bounded(malformed, kind, {3, 2, 100}), StringTableError);
  }
}
TEST(LocalizedStrings, StringsSortsIdsButPreservesIndependentDataOffsets) {
  const auto encoded = fo4::localization::write_string_table(
      sample(fo4::localization::StringTableKind::strings));
  ASSERT_GE(encoded.size(), 8u + 3u * 8u);
  EXPECT_EQ(u32(encoded, 0), 3u);
  EXPECT_EQ(encoded.size(), 8u + 3u * 8u + u32(encoded, 4));
  EXPECT_EQ(u32(encoded, 8), 10u);
  EXPECT_EQ(u32(encoded, 16), 20u);
  EXPECT_EQ(u32(encoded, 24), 30u);
  EXPECT_EQ(u32(encoded, 12), 7u);  // "Shared\0" was inserted first.
  EXPECT_EQ(u32(encoded, 20), 0u);
  EXPECT_EQ(u32(encoded, 28), 0u);  // identical text shares one data offset.
  const auto decoded = fo4::localization::read_string_table(
      encoded, fo4::localization::StringTableKind::strings);
  ASSERT_EQ(decoded.entries.size(), 3u);
  EXPECT_EQ(decoded.entries[0].id, 10u);
  EXPECT_EQ(text(decoded.entries[0]), "Other");
  EXPECT_EQ(decoded.entries[1].id, 20u);
  EXPECT_EQ(text(decoded.entries[1]), "Shared");
  EXPECT_EQ(decoded.entries[2].id, 30u);
  EXPECT_EQ(text(decoded.entries[2]), "Shared");
  const auto* found = fo4::localization::find_string(decoded, 20u);
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(text(*found), "Shared");
  EXPECT_EQ(fo4::localization::find_string(decoded, 999u), nullptr);
}
TEST(LocalizedStrings, DlAndIlLengthsIncludeTheTrailingNul) {
  for (const auto kind : {fo4::localization::StringTableKind::dlstrings,
                          fo4::localization::StringTableKind::ilstrings}) {
    const fo4::localization::LocalizedStringTable table{
        kind,
        {
            {20, bytes("abc")},
            {10, bytes("x")},
        },
    };
    const auto encoded = fo4::localization::write_string_table(table);
    const auto data_offset = 8u + 2u * 8u;
    EXPECT_EQ(u32(encoded, data_offset), 4u);      // 3 text bytes + NUL.
    EXPECT_EQ(encoded[data_offset + 7], std::byte{0});
    EXPECT_EQ(u32(encoded, data_offset + 8), 2u);  // 1 text byte + NUL.
    EXPECT_EQ(encoded[data_offset + 13], std::byte{0});
    EXPECT_EQ(u32(encoded, 8), 10u);
    EXPECT_EQ(u32(encoded, 12), 8u);
    EXPECT_EQ(u32(encoded, 16), 20u);
    EXPECT_EQ(u32(encoded, 20), 0u);
    const auto decoded = fo4::localization::read_string_table(encoded, kind);
    ASSERT_EQ(decoded.entries.size(), 2u);
    EXPECT_EQ(decoded.entries[0].id, 10u);
    EXPECT_EQ(text(decoded.entries[0]), "x");
    EXPECT_EQ(decoded.entries[1].id, 20u);
    EXPECT_EQ(text(decoded.entries[1]), "abc");
  }
}
TEST(LocalizedStrings, EmptyTableRoundTripsAsEightByteHeader) {
  const fo4::localization::LocalizedStringTable table{
      fo4::localization::StringTableKind::strings, {}};
  const auto encoded = fo4::localization::write_string_table(table);
  ASSERT_EQ(encoded.size(), 8u);
  EXPECT_EQ(u32(encoded, 0), 0u);
  EXPECT_EQ(u32(encoded, 4), 0u);
  EXPECT_TRUE(fo4::localization::read_string_table(
                  encoded, fo4::localization::StringTableKind::strings)
                  .entries.empty());
}
TEST(LocalizedStrings, RejectsSizeMismatchAndUnsortedIds) {
  auto encoded = fo4::localization::write_string_table(
      sample(fo4::localization::StringTableKind::strings));
  encoded.push_back(std::byte{0});
  EXPECT_THROW(
      fo4::localization::read_string_table(
          encoded, fo4::localization::StringTableKind::strings),
      fo4::localization::StringTableError);
  encoded = fo4::localization::write_string_table(
      sample(fo4::localization::StringTableKind::strings));
  set_u32(encoded, 8, 20u);
  set_u32(encoded, 16, 10u);
  EXPECT_THROW(
      fo4::localization::read_string_table(
          encoded, fo4::localization::StringTableKind::strings),
      fo4::localization::StringTableError);
}
TEST(LocalizedStrings, RejectsOffsetsThatAreNotRecordBoundaries) {
  auto encoded = fo4::localization::write_string_table(
      sample(fo4::localization::StringTableKind::strings));
  set_u32(encoded, 12, 1u);
  EXPECT_THROW(
      fo4::localization::read_string_table(
          encoded, fo4::localization::StringTableKind::strings),
      fo4::localization::StringTableError);
}
TEST(LocalizedStrings, RejectsMalformedLengthPrefixedRecords) {
  const fo4::localization::LocalizedStringTable table{
      fo4::localization::StringTableKind::dlstrings,
      {{10, bytes("hello")}}};
  auto encoded = fo4::localization::write_string_table(table);
  const auto data_offset = 16u;
  auto zero_length = encoded;
  set_u32(zero_length, data_offset, 0u);
  EXPECT_THROW(
      fo4::localization::read_string_table(
          zero_length, fo4::localization::StringTableKind::dlstrings),
      fo4::localization::StringTableError);
  auto missing_nul = encoded;
  missing_nul.back() = std::byte{1};
  EXPECT_THROW(
      fo4::localization::read_string_table(
          missing_nul, fo4::localization::StringTableKind::dlstrings),
      fo4::localization::StringTableError);
}
TEST(LocalizedStrings, WriterRejectsDuplicateIdsAndEmbeddedNuls) {
  fo4::localization::LocalizedStringTable duplicate{
      fo4::localization::StringTableKind::strings,
      {{10, bytes("a")}, {10, bytes("b")}}};
  EXPECT_THROW(fo4::localization::write_string_table(duplicate),
               fo4::localization::StringTableError);
  auto invalid = bytes("ab");
  invalid.insert(invalid.begin() + 1, std::byte{0});
  fo4::localization::LocalizedStringTable embedded{
      fo4::localization::StringTableKind::strings,
      {{10, std::move(invalid)}}};
  EXPECT_THROW(fo4::localization::write_string_table(embedded),
               fo4::localization::StringTableError);
}
TEST(LocalizedStrings, FileIoRoundTripsRawLegacyBytesWithoutUtf8Validation) {
  const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto path = std::filesystem::temp_directory_path() /
                    ("radicle_strings_" + std::to_string(unique) + ".STRINGS");
  struct Cleanup {
    std::filesystem::path path;
    ~Cleanup() {
      std::error_code ec;
      std::filesystem::remove(path, ec);
    }
  } cleanup{path};
  const fo4::localization::LocalizedStringTable table{
      fo4::localization::StringTableKind::strings,
      {{10, {std::byte{0x93}, std::byte{'X'}, std::byte{0x94}}}}};
  fo4::localization::write_string_table_file(table, path);
  const auto reread = fo4::localization::read_string_table_file(
      path, fo4::localization::StringTableKind::strings);
  ASSERT_EQ(reread.entries.size(), 1u);
  EXPECT_EQ(reread.entries[0].text, table.entries[0].text);
}
TEST(LocalizedStrings, InsertKeepsExplicitIdOrderAndRejectsDuplicateIds) {
  fo4::localization::LocalizedStringTable table{
      fo4::localization::StringTableKind::strings,
      {{10, bytes("Ten")}, {30, bytes("Thirty")}}};
  fo4::localization::insert_string(table, 20, "Twenty");
  ASSERT_EQ(table.entries.size(), 3u);
  EXPECT_EQ(table.entries[1].id, 20u);
  EXPECT_EQ(text(table.entries[1]), "Twenty");
  EXPECT_THROW(fo4::localization::insert_string(table, 20, "Again"),
               fo4::localization::StringTableError);
  EXPECT_THROW(fo4::localization::insert_string(table, 40, std::string_view("a\0b", 3)),
               fo4::localization::StringTableError);
  EXPECT_EQ(table.entries.size(), 3u);
}
TEST(LocalizedStrings, InsertNormalisesUnsortedEntriesBeforeCheckingDuplicates) {
  fo4::localization::LocalizedStringTable table{
      fo4::localization::StringTableKind::strings,
      {{20, bytes("Twenty")}, {10, bytes("Ten")}}};
  EXPECT_THROW(fo4::localization::insert_string(table, 20, "Again"),
               fo4::localization::StringTableError);
  fo4::localization::insert_string(table, 15, "Fifteen");
  ASSERT_EQ(table.entries.size(), 3u);
  EXPECT_EQ(table.entries[0].id, 10u);
  EXPECT_EQ(table.entries[1].id, 15u);
  EXPECT_EQ(table.entries[2].id, 20u);
  EXPECT_NO_THROW(fo4::localization::write_string_table(table));
}
TEST(LocalizedStrings, SetAndRemoveReportMissingIdsWithoutChangingTheTable) {
  fo4::localization::LocalizedStringTable table{
      fo4::localization::StringTableKind::strings,
      {{10, bytes("Ten")}}};
  EXPECT_FALSE(fo4::localization::set_string(table, 11, "Eleven"));
  EXPECT_FALSE(fo4::localization::remove_string(table, 11));
  EXPECT_EQ(table.entries.size(), 1u);
  EXPECT_TRUE(fo4::localization::set_string(table, 10, "Edited"));
  EXPECT_EQ(text(table.entries[0]), "Edited");
  EXPECT_TRUE(fo4::localization::remove_string(table, 10));
  EXPECT_TRUE(table.entries.empty());
}
// Constraint: a corrupted row count, offset or length prefix in any string table kind must end in StringTableError.
TEST(LocalizedStrings, CorruptedTablesStayInsideTheStringTableErrorContract) {
  using fo4::localization::StringTableKind;
  for (const auto kind : {StringTableKind::strings, StringTableKind::dlstrings, StringTableKind::ilstrings}) {
    const fo4::localization::LocalizedStringTable table{
        kind, {{3, bytes("alpha")}, {9, bytes("")}, {12, bytes("gamma delta")}}};
    const auto stats = fo4::test::expect_closed_under_corruption<fo4::localization::StringTableError>(
        fo4::localization::write_string_table(table), 8, [kind](const std::vector<std::byte>& encoded) {
          static_cast<void>(fo4::localization::read_string_table(encoded, kind));
          static_cast<void>(fo4::localization::read_string_table_bounded(encoded, kind, {16, 16, 64}));
        });
    EXPECT_GT(stats.rejected, 0u) << static_cast<int>(kind);
  }
}
}  // namespace sec_test_localized_strings

namespace sec_test_yaml_source {
namespace {

std::vector<std::byte> misc_plugin(const std::vector<std::uint32_t>& form_ids) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(form_ids.size() + 1));
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto grup = fo4::test::begin_group(out, "MISC", 0);
  for (const auto form_id : form_ids) {
    const auto rec = fo4::test::begin_record(out, "MISC", 0, form_id);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"Item\0", 5});
    fo4::test::write_subrecord(out, "ZZZZ", std::string_view{"\x01\x02\x00\xff", 4});
    fo4::test::end_record(out, rec);
  }
  fo4::test::end_group(out, grup);
  return out.bytes;
}

fo4::Plugin items_plugin(const std::vector<std::uint32_t>& form_ids) {
  return fo4::read_plugin(misc_plugin(form_ids), "Items.esp");
}

std::filesystem::path export_yaml(const fo4::Plugin& plugin, const std::filesystem::path& parent) {
  fo4::TextExportOptions options;
  options.format = fo4::TextFormat::yaml;
  return fo4::export_plugin_text(plugin, parent, options);
}

void replace_in_file(const std::filesystem::path& path, const std::string& from, const std::string& to) {
  std::ifstream in{path, std::ios::binary};
  std::string text{std::istreambuf_iterator<char>{in}, {}};
  in.close();
  const auto at = text.find(from);
  ASSERT_NE(at, std::string::npos) << from;
  text.replace(at, from.size(), to);
  std::ofstream out{path, std::ios::binary | std::ios::trunc};
  out << text;
}

}  // namespace

TEST(YamlDocument, ParsesWhatItDumps) {
  const auto document = nlohmann::json::parse(
      R"({"format":"x","list":[{"a":1,"b":[]},[1,[2,3]],"- not a list","a: b # c",null,true,-4],)"
      R"("empty":{},"text":"line\nquote\"back\\slash","number":18446744073709551615})");
  EXPECT_EQ(fo4::yaml::parse_yaml_document(fo4::yaml::dump_document(document)), document);
}

TEST(YamlDocument, ReadsHandWrittenBlockStyle) {
  const auto parsed = fo4::yaml::parse_yaml_document(
      "---\r\n# comment\r\nname: plain text\r\nitems:\r\n- id: '0x01'\r\n  on: true\r\n- {a: 1, b: two}\r\n");
  EXPECT_EQ(parsed, nlohmann::json::parse(R"({"name":"plain text","items":[{"id":"0x01","on":true},{"a":1,"b":"two"}]})"));
}

TEST(YamlDocument, RejectsUnsupportedAndAmbiguousInput) {
  for (const auto* text : {"a: &anchor 1\n", "a: *alias\n", "a: |\n  block\n", "a: 1\na: 2\n", "a:\n\tb: 1\n",
                           "a: 1\n   b: 2\n", "a: [1, 2\n", "a: \"open\n", "a: 1\n---\nb: 2\n",
                           "a: Item #2\n"}) {
    EXPECT_THROW(static_cast<void>(fo4::yaml::parse_yaml_document(text)), std::invalid_argument) << text;
  }
}

TEST(YamlSource, RoundTripsToCanonicalBytesAndKeepsUnknownSubrecordsOpaque) {
  const auto plugin = items_plugin({0x801, 0x802});
  fo4::test::TempDataDir scratch;
  const auto dir = export_yaml(plugin, scratch.path());
  EXPECT_EQ(dir.filename(), "Items.esp.fo4yaml");
  const auto files = fo4::test::folder_contents(dir);
  const auto& record = files.at("MISC/000801@Items.esp.yaml");
  EXPECT_NE(record.find("zstring: \"Item\""), std::string::npos);
  EXPECT_NE(record.find("hex: \"010200ff\""), std::string::npos);
  EXPECT_EQ(fo4::write_plugin(fo4::import_plugin_text(dir)),
            fo4::write_plugin(fo4::test::canonical_plugin(plugin)));
}

TEST(YamlSource, EditedStringIsBuiltIntoTheRecord) {
  const auto plugin = items_plugin({0x801});
  fo4::test::TempDataDir scratch;
  const auto dir = export_yaml(plugin, scratch.path());
  replace_in_file(dir / "MISC/000801@Items.esp.yaml", "zstring: \"Item\"", "zstring: Renamed");
  const auto imported = fo4::import_plugin_text(dir);
  const auto& record = std::get<fo4::Record>(imported.groups.front().children.front());
  EXPECT_EQ(record.subrecords.front().data.size(), 8u);
}

TEST(YamlSource, ImportRefusesAKeyItWouldIgnore) {
  fo4::test::TempDataDir scratch;
  const auto dir = export_yaml(items_plugin({0x801}), scratch.path());
  replace_in_file(dir / "MISC/000801@Items.esp.yaml", "sig: \"EDID\"", "sig: \"EDID\"\n    note: 1");
  EXPECT_THROW(static_cast<void>(fo4::import_plugin_text(dir)), std::invalid_argument);
}

TEST(YamlSource, ImportRefusesASubrecordTheWriterWouldDrop) {
  fo4::test::TempDataDir scratch;
  const auto dir = export_yaml(items_plugin({0x801}), scratch.path());
  replace_in_file(dir / "MISC/000801@Items.esp.yaml", "sig: \"ZZZZ\"",
                  "sig: \"XXXX\"\n    hex: \"04000000\"\n  - sig: \"ZZZZ\"");
  try {
    static_cast<void>(fo4::import_plugin_text(dir));
    ADD_FAILURE() << "the stray XXXX subrecord was accepted";
  } catch (const std::invalid_argument& error) {
    EXPECT_NE(std::string(error.what()).find("MISC 0x00000801"), std::string::npos) << error.what();
  }
}

TEST(YamlSource, ImportRefusesAnEditedLabel) {
  fo4::test::TempDataDir scratch;
  fo4::TextExportOptions options;
  options.format = fo4::TextFormat::yaml;
  options.schema_labels = true;
  const auto labelled = fo4::export_plugin_text(items_plugin({0x801}), scratch.path() / "labelled", options);
  EXPECT_NO_THROW(static_cast<void>(fo4::import_plugin_text(labelled)));
  const auto dir = export_yaml(items_plugin({0x801}), scratch.path());
  replace_in_file(dir / "MISC/000801@Items.esp.yaml", "compressed: false", "compressed: false\nlabels: [{value: Other}]");
  EXPECT_THROW(static_cast<void>(fo4::import_plugin_text(dir)), std::invalid_argument);
}

TEST(YamlSource, ReexportReplacesItsOwnFolderOnly) {
  fo4::test::TempDataDir scratch;
  static_cast<void>(export_yaml(items_plugin({0x801, 0x802}), scratch.path()));
  const auto dir = export_yaml(items_plugin({0x801}), scratch.path());
  EXPECT_FALSE(std::filesystem::exists(dir / "MISC/000802@Items.esp.yaml"));
  std::ofstream{dir / "notes.txt"} << "keep";
  EXPECT_THROW(static_cast<void>(export_yaml(items_plugin({0x801}), scratch.path())), std::runtime_error);
  EXPECT_TRUE(std::filesystem::exists(dir / "notes.txt"));
}

TEST(YamlSource, ValidationReportsDuplicateFormIdsAndMissingMasters) {
  const auto report = fo4::checks::validate_plugin_source(items_plugin({0x801, 0x801}), {});
  EXPECT_EQ(report.records, 2u);
  EXPECT_TRUE(report.missing_masters.empty());
  std::size_t duplicates = 0;
  for (const auto& finding : report.findings) {
    if (finding.code == fo4::CheckCode::duplicate_form_id) ++duplicates;
  }
  EXPECT_EQ(duplicates, 1u);
}

}  // namespace sec_test_yaml_source
