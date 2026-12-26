#include "fo4/archive/ba2.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_cell_edit.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_itpo.h"
#include "fo4/c_api_localization.h"
#include "fo4/c_api_patch.h"
#include "fo4/c_api_pet_write.h"
#include "fo4/c_api_plugin_ops.h"
#include "fo4/localization/strings.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "env_node_fixture.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace envnode = fo4::test::envnode;

constexpr std::uint32_t kLocalizedFlag = 0x80;
constexpr std::uint32_t kLabelId = 0x1234;
constexpr std::uint32_t kMissingId = 0x9999;

using PluginPtr = std::unique_ptr<radicle_plugin, decltype(&radicle_plugin_destroy)>;

std::vector<std::byte> bytes_of(std::string_view text) {
  std::vector<std::byte> out;
  for (const char ch : text) out.push_back(static_cast<std::byte>(ch));
  return out;
}

std::vector<std::byte> id_bytes(std::uint32_t id) {
  fo4::test::ByteWriter out;
  out.u32(id);
  return out.bytes;
}

class CopyLocalizationTest : public ::testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() /
            ("radicle_copy_localization_" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_ / "strings");
    fo4::localization::LocalizedStringTable table{fo4::localization::StringTableKind::strings, {}};
    fo4::localization::insert_string(table, kLabelId, "Label");
    fo4::localization::write_string_table_file(table, root_ / "strings" / "Local_en.STRINGS");
  }

  void TearDown() override {
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }

  std::filesystem::path write_plugin(std::string_view name, std::uint32_t flags,
                                     const std::optional<std::vector<std::byte>>& full) {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(full.has_value() ? 1 : 0);
    hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);
    if (full.has_value()) {
      const auto group = fo4::test::begin_group(out, "MISC", 0);
      const auto record = fo4::test::begin_record(out, "MISC", 0, 0x800);
      fo4::test::write_subrecord(out, "EDID", std::string_view("sItem\0", 6));
      fo4::test::write_subrecord(out, "FULL", *full);
      fo4::test::end_record(out, record);
      fo4::test::end_group(out, group);
    }
    const auto path = root_ / std::string(name);
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
    return path;
  }

  PluginPtr read(const std::filesystem::path& path) {
    radicle_plugin* raw = nullptr;
    EXPECT_EQ(radicle_plugin_read_file(path.string().c_str(), &raw), RADICLE_STATUS_OK) << radicle_last_error();
    return PluginPtr(raw, radicle_plugin_destroy);
  }

  PluginPtr source_with(const std::optional<std::vector<std::byte>>& full, bool load_strings) {
    auto plugin = read(write_plugin("Local.esp", kLocalizedFlag, full));
    if (load_strings) {
      EXPECT_EQ(radicle_plugin_strings_load(plugin.get(), (root_ / "strings").string().c_str(), "en"),
                RADICLE_STATUS_OK)
          << radicle_last_error();
    }
    return plugin;
  }

  PluginPtr plain_target() { return read(write_plugin("Patch.esp", 0, std::nullopt)); }
  PluginPtr localized_target() { return read(write_plugin("Other.esp", kLocalizedFlag, std::nullopt)); }

  std::optional<std::vector<std::byte>> full_of(const radicle_plugin* plugin, const fo4::FormKey& key,
                                                std::string_view file_name) {
    const auto dir = root_ / ("written_" + std::to_string(++written_));
    std::filesystem::create_directories(dir);
    const auto path = dir / std::string(file_name);
    EXPECT_EQ(radicle_plugin_write_file(plugin, path.string().c_str()), RADICLE_STATUS_OK) << radicle_last_error();
    const auto written = fo4::read_plugin_file(path);
    const auto* record = fo4::find_record(written, key);
    if (record == nullptr) return std::nullopt;
    for (const auto& sub : record->subrecords) {
      if (sub.signature == fo4::Signature::from_string("FULL")) return sub.data;
    }
    return std::nullopt;
  }

  std::filesystem::path write_settings(std::string_view name, std::uint32_t flags,
                                       const std::vector<std::pair<std::string, std::vector<std::byte>>>& settings) {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(static_cast<std::uint32_t>(settings.size()));
    hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);
    const auto group = fo4::test::begin_group(out, "GMST", 0);
    std::uint32_t form_id = 0x800;
    for (const auto& [editor_id, data] : settings) {
      const auto record = fo4::test::begin_record(out, "GMST", 0, form_id++);
      fo4::test::write_subrecord(out, "EDID", std::string_view(editor_id.c_str(), editor_id.size() + 1));
      fo4::test::write_subrecord(out, "DATA", data);
      fo4::test::end_record(out, record);
    }
    fo4::test::end_group(out, group);
    const auto path = root_ / std::string(name);
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
    return path;
  }

  using EnvPtr = std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)>;

  // Constraint: Loc.esm has no string tables beside it, so any text it holds cannot be resolved.
  EnvPtr localized_env() {
    const auto id = id_bytes(kLabelId);
    auto bytes = envnode::make_plugin(
        {}, {envnode::top("MISC", {envnode::rec("MISC", 0x804, {{"EDID", envnode::zstring("Named")}, {"FULL", id}})}),
             envnode::top("STAT", {envnode::rec("STAT", 0x803, {{"EDID", envnode::zstring("Plain")}})}),
             envnode::top("CELL", {envnode::grp(0, 2, {envnode::grp(0, 3, {
                 envnode::rec("CELL", 0x800, {{"EDID", envnode::zstring("Room")}, {"DATA", {std::byte{1}, std::byte{0}}}}),
                 envnode::grp(0x800, 6, {envnode::grp(0x800, 9, {envnode::rec(
                     "REFR", 0x801, {{"NAME", id_bytes(0x803)}, {"FULL", id}, {"DATA", std::vector<std::byte>(24)}})})})})})})});
    bytes[8] |= std::byte{kLocalizedFlag};
    const auto path = (root_ / "Loc.esm").string();
    capi_write(path, bytes);
    const char* paths[] = {path.c_str()};
    radicle_env* env = nullptr;
    EXPECT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
    return EnvPtr(env, radicle_env_destroy);
  }

  static void capi_write(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }

  static std::vector<std::byte> serialized(const radicle_plugin* plugin) {
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    EXPECT_EQ(radicle_plugin_write_bytes(plugin, &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
    std::vector<std::byte> out(size);
    if (size != 0) std::memcpy(out.data(), bytes, size);
    radicle_free_bytes(bytes);
    return out;
  }

  static std::vector<std::byte> subrecord_of(const fo4::Plugin& plugin, const fo4::FormKey& key,
                                             std::string_view signature) {
    std::vector<std::byte> data;
    if (const auto* record = fo4::find_record(plugin, key)) {
      for (const auto& sub : record->subrecords) {
        if (sub.signature == fo4::Signature::from_string(signature)) data = sub.data;
      }
    }
    return data;
  }

  // Records take consecutive form ids from 0x800; with a master these override its records.
  std::filesystem::path write_misc(std::string_view name, std::string_view master,
                                   const std::vector<std::uint32_t>& full_ids) {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", kLocalizedFlag, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(static_cast<std::uint32_t>(full_ids.size()));
    hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    if (!master.empty()) {
      const std::string terminated(master);
      fo4::test::write_subrecord(out, "MAST", std::string_view(terminated.c_str(), terminated.size() + 1));
      fo4::test::write_subrecord(out, "DATA", std::vector<std::byte>(8));
    }
    fo4::test::end_record(out, tes4);
    const auto group = fo4::test::begin_group(out, "MISC", 0);
    std::uint32_t form_id = 0x800;
    for (const auto id : full_ids) {
      const auto record = fo4::test::begin_record(out, "MISC", 0, form_id++);
      fo4::test::write_subrecord(out, "EDID", std::string_view("sItem\0", 6));
      fo4::test::write_subrecord(out, "FULL", id_bytes(id));
      fo4::test::end_record(out, record);
    }
    fo4::test::end_group(out, group);
    const auto path = root_ / std::string(name);
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
    return path;
  }

  void write_strings(std::string_view file, std::uint32_t id, std::string_view text) {
    std::filesystem::create_directories(root_ / "Strings");
    fo4::localization::LocalizedStringTable table{fo4::localization::StringTableKind::strings, {}};
    fo4::localization::insert_string(table, id, text);
    fo4::localization::write_string_table_file(table, root_ / "Strings" / std::string(file));
  }

  static fo4::FormKey source_key() { return fo4::FormKey::parse("000800:Local.esp"); }
  static radicle_form_key source_c_key() { return radicle_form_key{"Local.esp", 0x800}; }

  std::filesystem::path root_;
  int written_{0};
};

TEST_F(CopyLocalizationTest, OverrideCopyIntoPlainPluginWritesTheText) {
  const auto source = source_with(id_bytes(kLabelId), true);
  const auto target = plain_target();
  radicle_record_copy_status status{};
  ASSERT_EQ(radicle_plugin_copy_record_override(target.get(), source.get(), source_c_key(), 0, &status),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(full_of(target.get(), source_key(), "Patch.esp"), bytes_of(std::string_view("Label\0", 6)));
}

TEST_F(CopyLocalizationTest, DeepCopyIntoPlainPluginWritesTheText) {
  const auto source = source_with(id_bytes(kLabelId), true);
  const auto target = plain_target();
  radicle_record_copy_status status{};
  ASSERT_EQ(radicle_plugin_copy_record_deep(target.get(), source.get(), source_c_key(), 0, &status),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(full_of(target.get(), source_key(), "Patch.esp"), bytes_of(std::string_view("Label\0", 6)));
}

TEST_F(CopyLocalizationTest, CopyAsNewIntoPlainPluginWritesTheText) {
  const auto source = source_with(id_bytes(kLabelId), true);
  const auto target = plain_target();
  radicle_form_key created{};
  ASSERT_EQ(radicle_plugin_copy_record_as_new(target.get(), source.get(), source_c_key(), nullptr, nullptr,
                                              nullptr, nullptr, nullptr, &created),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const fo4::FormKey key{fo4::PluginKey::from_filename(created.plugin), fo4::LocalFormId{created.local_id}};
  EXPECT_EQ(full_of(target.get(), key, "Patch.esp"), bytes_of(std::string_view("Label\0", 6)));
}

TEST_F(CopyLocalizationTest, TheSameLocalizedPluginKeepsTheStringId) {
  const auto source = source_with(id_bytes(kLabelId), false);
  const auto target = read(write_plugin("Local.esp", kLocalizedFlag, std::nullopt));
  radicle_record_copy_status status{};
  ASSERT_EQ(radicle_plugin_copy_record_override(target.get(), source.get(), source_c_key(), 0, &status),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(full_of(target.get(), source_key(), "Local.esp"), id_bytes(kLabelId));
}

TEST_F(CopyLocalizationTest, AnotherLocalizedPluginRefusesTheCopyAndIsLeftAlone) {
  const auto source = source_with(id_bytes(kLabelId), true);
  const auto target = localized_target();
  const auto before = serialized(target.get());
  radicle_record_copy_status status{};
  EXPECT_EQ(radicle_plugin_copy_record_override(target.get(), source.get(), source_c_key(), 0, &status),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_NE(std::string(radicle_last_error()).find("into localized"), std::string::npos);
  EXPECT_EQ(radicle_plugin_copy_record_deep(target.get(), source.get(), source_c_key(), 0, &status),
            RADICLE_STATUS_NOT_FOUND);
  radicle_form_key created{};
  EXPECT_EQ(radicle_plugin_copy_record_as_new(target.get(), source.get(), source_c_key(), nullptr, nullptr,
                                              nullptr, nullptr, nullptr, &created),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(serialized(target.get()), before);
}

TEST_F(CopyLocalizationTest, CopyRecordVersionRefusesUnresolvedTextAndLoadsTablesOnlyForText) {
  const auto env = localized_env();
  const radicle_record* named = nullptr;
  const radicle_record* plain = nullptr;
  ASSERT_EQ(radicle_env_winner(env.get(), {"Loc.esm", 0x804}, &named), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_env_winner(env.get(), {"Loc.esm", 0x803}, &plain), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_record_copy_status status{};
  const auto target = plain_target();
  auto before = serialized(target.get());
  EXPECT_EQ(radicle_plugin_copy_record_version(target.get(), env.get(), named, 0, &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(serialized(target.get()), before);
  const auto localized = localized_target();
  before = serialized(localized.get());
  EXPECT_EQ(radicle_plugin_copy_record_version(localized.get(), env.get(), named, 0, &status),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(serialized(localized.get()), before);
  std::filesystem::create_directories(root_ / "Strings");
  capi_write(root_ / "Strings" / "Loc_en.STRINGS", bytes_of("bad"));
  EXPECT_EQ(radicle_plugin_copy_record_version(target.get(), env.get(), plain, 0, &status), RADICLE_STATUS_OK)
      << radicle_last_error();
}

TEST_F(CopyLocalizationTest, UndeleteRefusesAMasterWithUnresolvedText) {
  const auto env = localized_env();
  const auto path = root_ / "Patch.esp";
  capi_write(path, envnode::make_plugin(
      {"Loc.esm"}, {envnode::top("CELL", {envnode::grp(0, 2, {envnode::grp(0, 3, {
          envnode::rec("CELL", 0x800, {{"DATA", {std::byte{1}, std::byte{0}}}}),
          envnode::grp(0x800, 6, {envnode::grp(0x800, 9, {envnode::rec("REFR", 0x801, {}, 0x20)})})})})})}));
  const auto target = read(path);
  const auto before = serialized(target.get());
  radicle_undelete_status status{};
  EXPECT_EQ(radicle_plugin_undelete_and_disable_reference(target.get(), env.get(), {"Loc.esm", 0x801}, &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("string tables"), std::string::npos);
  EXPECT_EQ(serialized(target.get()), before);
}

TEST_F(CopyLocalizationTest, BulkUndeleteCountsUnresolvedTextAsIncomplete) {
  const auto env = localized_env();
  const auto path = root_ / "Patch.esp";
  capi_write(path, envnode::make_plugin(
      {"Loc.esm"}, {envnode::top("CELL", {envnode::grp(0, 2, {envnode::grp(0, 3, {
          envnode::rec("CELL", 0x800, {{"DATA", {std::byte{1}, std::byte{0}}}}),
          envnode::grp(0x800, 6, {envnode::grp(0x800, 9, {envnode::rec("REFR", 0x801, {}, 0x20),
              envnode::rec("REFR", 0x01000802, {{"NAME", id_bytes(0x803)}, {"DATA", std::vector<std::byte>(24)}},
                           0x20)})})})})})}));
  const auto target = read(path);
  radicle_undelete_counts counts{};
  ASSERT_EQ(radicle_plugin_undelete_and_disable_references(target.get(), env.get(), 0, &counts), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(counts.incomplete, 1u);
  EXPECT_EQ(counts.undeleted, 1u);
  const auto written = fo4::read_plugin(serialized(target.get()), "Patch.esp");
  const auto* refused = fo4::find_record(written, fo4::FormKey::parse("000801:Loc.esm"));
  const auto* restored = fo4::find_record(written, fo4::FormKey::parse("000802:Patch.esp"));
  ASSERT_NE(refused, nullptr);
  ASSERT_NE(restored, nullptr);
  EXPECT_TRUE(refused->header.flags.is_deleted());
  EXPECT_FALSE(restored->header.flags.is_deleted());
  EXPECT_TRUE(restored->header.flags.test(fo4::RecordFlags::initially_disabled));
}

TEST_F(CopyLocalizationTest, DuplicatingAnInteriorCellRefusesUnresolvedText) {
  const auto env = localized_env();
  const auto target = plain_target();
  const auto before = serialized(target.get());
  radicle_cell_duplicate_result result{};
  EXPECT_EQ(radicle_plugin_duplicate_interior_cell(target.get(), env.get(), {"Loc.esm", 0x800}, "RoomCopy", &result),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("string tables"), std::string::npos);
  EXPECT_EQ(serialized(target.get()), before);
}

TEST_F(CopyLocalizationTest, PlainIntoPlainKeepsTheInlineText) {
  const auto source = read(write_plugin("Local.esp", 0, bytes_of(std::string_view("Inline\0", 7))));
  const auto target = plain_target();
  radicle_record_copy_status status{};
  ASSERT_EQ(radicle_plugin_copy_record_override(target.get(), source.get(), source_c_key(), 0, &status),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(full_of(target.get(), source_key(), "Patch.esp"), bytes_of(std::string_view("Inline\0", 7)));
}

TEST_F(CopyLocalizationTest, UnloadedTablesRefuseTheCopyAndLeaveTheTargetAlone) {
  const auto source = source_with(id_bytes(kLabelId), false);
  const auto target = plain_target();
  const auto before = serialized(target.get());
  radicle_record_copy_status status{};
  EXPECT_EQ(radicle_plugin_copy_record_override(target.get(), source.get(), source_c_key(), 0, &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(serialized(target.get()), before);
  EXPECT_EQ(radicle_plugin_copy_record_deep(target.get(), source.get(), source_c_key(), 0, &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(serialized(target.get()), before);
  radicle_form_key created{};
  EXPECT_EQ(radicle_plugin_copy_record_as_new(target.get(), source.get(), source_c_key(), nullptr, nullptr,
                                              nullptr, nullptr, nullptr, &created),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("string tables"), std::string::npos);
  EXPECT_EQ(serialized(target.get()), before);
}

TEST_F(CopyLocalizationTest, AMissingStringRefusesTheCopyAndLeavesTheTargetAlone) {
  const auto source = source_with(id_bytes(kMissingId), true);
  const auto target = plain_target();
  const auto before = serialized(target.get());
  radicle_record_copy_status status{};
  EXPECT_EQ(radicle_plugin_copy_record_override(target.get(), source.get(), source_c_key(), 0, &status),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_NE(std::string(radicle_last_error()).find("no text"), std::string::npos);
  EXPECT_EQ(serialized(target.get()), before);
  EXPECT_EQ(radicle_plugin_copy_record_deep(target.get(), source.get(), source_c_key(), 0, &status),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(serialized(target.get()), before);
  radicle_form_key created{};
  EXPECT_EQ(radicle_plugin_copy_record_as_new(target.get(), source.get(), source_c_key(), nullptr, nullptr,
                                              nullptr, nullptr, nullptr, &created),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(serialized(target.get()), before);
}

TEST_F(CopyLocalizationTest, SubrecordCopyResolvesTheTextOnlyWithTables) {
  const auto source = fo4::read_plugin_file(write_plugin("Local.esp", kLocalizedFlag, id_bytes(kLabelId)));
  const auto destination_path = write_plugin("Dest.esp", 0, bytes_of(std::string_view("Old\0", 4)));
  auto destination = fo4::read_plugin_file(destination_path);
  const auto destination_key = fo4::FormKey::parse("000800:Dest.esp");
  const auto full = fo4::Signature::from_string("FULL");
  EXPECT_EQ(fo4::copy_record_subrecord(destination, destination_key, source, source_key(), full, 0),
            fo4::SubrecordCopyStatus::localized_mismatch);
  EXPECT_EQ(subrecord_of(destination, destination_key, "FULL"), bytes_of(std::string_view("Old\0", 4)));

  fo4::localization::LocalizationTables tables;
  fo4::localization::insert_string(tables.strings, kLabelId, "Label");
  ASSERT_EQ(fo4::copy_record_subrecord(destination, destination_key, source, source_key(), full, 0, {nullptr, &tables}),
            fo4::SubrecordCopyStatus::copied);
  EXPECT_EQ(subrecord_of(destination, destination_key, "FULL"), bytes_of(std::string_view("Label\0", 6)));

  fo4::localization::LocalizationTables empty;
  EXPECT_EQ(fo4::copy_record_subrecord(destination, destination_key, source, source_key(), full, 0, {nullptr, &empty}),
            fo4::SubrecordCopyStatus::localized_unresolved);
  EXPECT_EQ(subrecord_of(destination, destination_key, "FULL"), bytes_of(std::string_view("Label\0", 6)));
}

// Detects: the patchers that pass no tables start failing on every localized master instead of keeping their old behaviour.
TEST_F(CopyLocalizationTest, ACopyThatNeverAskedForTextKeepsTheStringId) {
  const auto source = fo4::read_plugin_file(write_plugin("Local.esp", kLocalizedFlag, id_bytes(kLabelId)));
  auto destination = fo4::read_plugin_file(write_plugin("Patch.esp", 0, std::nullopt));
  ASSERT_EQ(fo4::copy_record_as_override(destination, source, source_key(), false),
            fo4::RecordCopyStatus::inserted);
  const auto* record = fo4::find_record(destination, source_key());
  ASSERT_NE(record, nullptr);
  std::vector<std::byte> full;
  for (const auto& sub : record->subrecords) {
    if (sub.signature == fo4::Signature::from_string("FULL")) full = sub.data;
  }
  EXPECT_EQ(full, id_bytes(kLabelId));
}

// Detects: a GMST string is only known as localized from its EDID, which a one-subrecord payload or a signature table does not see.
TEST_F(CopyLocalizationTest, GameSettingStringsResolveInSubrecordCopyAndDelocalize) {
  const auto source = fo4::read_plugin_file(write_settings("Local.esp", kLocalizedFlag, {{"sLabel", id_bytes(kLabelId)}}));
  auto destination =
      fo4::read_plugin_file(write_settings("Dest.esp", 0, {{"sLabel", bytes_of(std::string_view("Old\0", 4))}}));
  const auto destination_key = fo4::FormKey::parse("000800:Dest.esp");
  const auto data = fo4::Signature::from_string("DATA");
  EXPECT_EQ(fo4::copy_record_subrecord(destination, destination_key, source, source_key(), data, 0),
            fo4::SubrecordCopyStatus::localized_mismatch);
  fo4::localization::LocalizationTables tables;
  fo4::localization::insert_string(tables.strings, kLabelId, "Label");
  ASSERT_EQ(fo4::copy_record_subrecord(destination, destination_key, source, source_key(), data, 0, {nullptr, &tables}),
            fo4::SubrecordCopyStatus::copied);
  EXPECT_EQ(subrecord_of(destination, destination_key, "DATA"), bytes_of(std::string_view("Label\0", 6)));

  auto number = fo4::read_plugin_file(write_settings("Number.esp", 0, {{"iCount", id_bytes(7)}}));
  const auto number_key = fo4::FormKey::parse("000800:Number.esp");
  EXPECT_EQ(fo4::copy_record_subrecord(number, number_key, source, source_key(), data, 0, {nullptr, &tables}),
            fo4::SubrecordCopyStatus::localized_mismatch);
  EXPECT_EQ(subrecord_of(number, number_key, "DATA"), id_bytes(7));

  auto delocalized = source;
  const auto result = fo4::delocalize_plugin(delocalized, tables);
  ASSERT_EQ(result.status, fo4::PluginLocalizationStatus::converted);
  EXPECT_EQ(subrecord_of(delocalized, source_key(), "DATA"), bytes_of(std::string_view("Label\0", 6)));
}

// Detects: copy-as-new renames a resolved string setting into a numeric one, leaving text in an integer field.
TEST_F(CopyLocalizationTest, ARenameCannotTurnACopiedStringSettingIntoANumber) {
  const auto source = read(write_settings("Local.esp", kLocalizedFlag, {{"sLabel", id_bytes(kLabelId)}}));
  ASSERT_EQ(radicle_plugin_strings_load(source.get(), (root_ / "strings").string().c_str(), "en"), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto target = plain_target();
  const auto before = serialized(target.get());
  radicle_form_key created{};
  EXPECT_EQ(radicle_plugin_copy_record_as_new(target.get(), source.get(), source_c_key(), "iLabel", nullptr, nullptr,
                                              nullptr, nullptr, &created),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(serialized(target.get()), before);
  EXPECT_EQ(radicle_plugin_copy_record_as_new(target.get(), source.get(), source_c_key(), "sOther", nullptr, nullptr,
                                              nullptr, nullptr, &created),
            RADICLE_STATUS_OK)
      << radicle_last_error();
}

// Detects: a localize that fails partway leaves string IDs in a plugin that is still not flagged localized.
TEST_F(CopyLocalizationTest, AFailedLocalizeLeavesThePluginAndTablesUnchanged) {
  auto plugin = fo4::read_plugin_file(write_settings("Plain.esp", 0,
                                                     {{"sOne", bytes_of(std::string_view("One\0", 4))},
                                                      {"sTwo", bytes_of(std::string_view("Two\0", 4))}}));
  fo4::localization::LocalizationTables tables;
  fo4::localization::insert_string(tables.strings, 0xFFFFFFFEu, "x");
  EXPECT_THROW(fo4::localize_plugin(plugin, tables), fo4::localization::StringTableError);
  EXPECT_EQ(subrecord_of(plugin, fo4::FormKey::parse("000800:Plain.esp"), "DATA"),
            bytes_of(std::string_view("One\0", 4)));
  EXPECT_EQ(tables.strings.entries.size(), 1u);
}

// Detects: a copy resolves the new IDs of a re-localized source against the tables loaded before the conversion.
TEST_F(CopyLocalizationTest, AConversionDropsTheTablesLoadedOnTheHandle) {
  const auto source = source_with(id_bytes(kLabelId), true);
  const auto path = root_ / fo4::localization::string_table_path("Local.esp", fo4::localization::StringTableKind::strings, "en");
  std::filesystem::create_directories(path.parent_path());
  fo4::localization::LocalizedStringTable table{fo4::localization::StringTableKind::strings, {}};
  fo4::localization::insert_string(table, kLabelId, "Label");
  fo4::localization::write_string_table_file(table, path);
  radicle_localization_tables* raw = nullptr;
  ASSERT_EQ(radicle_localization_tables_load(root_.string().c_str(), "Local.esp", "en", &raw), RADICLE_STATUS_OK)
      << radicle_last_error();
  const std::unique_ptr<radicle_localization_tables, decltype(&radicle_localization_tables_destroy)> tables(
      raw, radicle_localization_tables_destroy);
  radicle_plugin_localization_result result{};
  ASSERT_EQ(radicle_plugin_delocalize(source.get(), tables.get(), &result), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_plugin_localize(source.get(), tables.get(), &result), RADICLE_STATUS_OK) << radicle_last_error();
  const auto target = plain_target();
  radicle_record_copy_status status{};
  EXPECT_EQ(radicle_plugin_copy_record_override(target.get(), source.get(), source_c_key(), 0, &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

// Detects: the string index built for one copy survives it and answers the next copy from replaced tables.
TEST_F(CopyLocalizationTest, ReloadedTablesAreReadByTheNextCopy) {
  const auto source = source_with(id_bytes(kLabelId), true);
  radicle_record_copy_status status{};
  const auto first = plain_target();
  ASSERT_EQ(radicle_plugin_copy_record_override(first.get(), source.get(), source_c_key(), 0, &status),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  fo4::localization::LocalizedStringTable table{fo4::localization::StringTableKind::strings, {}};
  fo4::localization::insert_string(table, kLabelId, "Other");
  fo4::localization::write_string_table_file(table, root_ / "strings" / "Local_en.STRINGS");
  ASSERT_EQ(radicle_plugin_strings_load(source.get(), (root_ / "strings").string().c_str(), "en"), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto second = plain_target();
  ASSERT_EQ(radicle_plugin_copy_record_override(second.get(), source.get(), source_c_key(), 0, &status),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(full_of(second.get(), source_key(), "Patch.esp"), bytes_of(std::string_view("Other\0", 6)));
}

TEST_F(CopyLocalizationTest, LooseTablesOfAnAssetRootFillInBehindTheStringsDir) {
  const auto write_label = [&](const std::filesystem::path& dir, std::string_view text) {
    std::filesystem::create_directories(dir);
    fo4::localization::LocalizedStringTable table{fo4::localization::StringTableKind::strings, {}};
    fo4::localization::insert_string(table, kLabelId, std::string(text));
    fo4::localization::write_string_table_file(table, dir / "Local_en.STRINGS");
  };
  const auto data = (root_ / "data").string();
  const auto own = root_ / "mod" / "Strings";
  write_label(root_ / "data" / "Strings", "Data");
  const char* roots[] = {data.c_str()};
  radicle_assets* assets = nullptr;
  ASSERT_EQ(radicle_assets_open_roots(roots, 1, nullptr, 0, &assets), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_assets, decltype(&radicle_assets_destroy)> assets_guard(assets, radicle_assets_destroy);

  const auto copied_label = [&] {
    const auto source = source_with(id_bytes(kLabelId), false);
    EXPECT_EQ(radicle_plugin_strings_load_with_assets(source.get(), own.string().c_str(), "en", assets), RADICLE_STATUS_OK)
        << radicle_last_error();
    const auto target = plain_target();
    radicle_record_copy_status status{};
    EXPECT_EQ(radicle_plugin_copy_record_override(target.get(), source.get(), source_c_key(), 0, &status),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    return full_of(target.get(), source_key(), "Patch.esp");
  };
  EXPECT_EQ(copied_label(), bytes_of(std::string_view("Data\0", 5)));
  write_label(own, "Own");
  EXPECT_EQ(copied_label(), bytes_of(std::string_view("Own\0", 4)));
}

TEST_F(CopyLocalizationTest, TablesLoadedFromAnArchiveResolveTheCopy) {
  std::filesystem::remove(root_ / "strings" / "Local_en.STRINGS");
  fo4::localization::LocalizedStringTable table{fo4::localization::StringTableKind::strings, {}};
  fo4::localization::insert_string(table, kLabelId, "Archived");
  fo4::archive::Ba2GeneralArchive archive;
  fo4::archive::Ba2GeneralEntry entry;
  entry.path = "Strings\\Local_en.STRINGS";
  entry.chunks.push_back(fo4::archive::make_stored_ba2_chunk(fo4::localization::write_string_table(table)));
  archive.entries.push_back(std::move(entry));
  const auto archive_path = root_ / "Assets - Main.ba2";
  fo4::archive::write_ba2_general_file(archive, archive_path);

  const auto root = root_.string();
  const auto archive_text = archive_path.string();
  const char* roots[] = {root.c_str()};
  const char* archives[] = {archive_text.c_str()};
  radicle_assets* assets = nullptr;
  ASSERT_EQ(radicle_assets_open_roots(roots, 1, archives, 1, &assets), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_assets, decltype(&radicle_assets_destroy)> assets_guard(assets, radicle_assets_destroy);

  const auto source = source_with(id_bytes(kLabelId), false);
  EXPECT_EQ(radicle_plugin_strings_load_with_assets(source.get(), nullptr, "en", nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_strings_load_with_assets(source.get(), nullptr, "e/n", assets), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_strings_load_with_assets(source.get(), nullptr, "en", assets), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto target = plain_target();
  radicle_record_copy_status status{};
  ASSERT_EQ(radicle_plugin_copy_record_override(target.get(), source.get(), source_c_key(), 0, &status),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(full_of(target.get(), source_key(), "Patch.esp"), bytes_of(std::string_view("Archived\0", 9)));

  const auto plain_source = read(write_plugin("Plain.esp", 0, std::nullopt));
  EXPECT_EQ(radicle_plugin_strings_load_with_assets(plain_source.get(), nullptr, "en", assets), RADICLE_STATUS_INVALID_ARGUMENT);
}

// Detects: the patch builders refuse localized winners because no export hands them the source string tables.
TEST_F(CopyLocalizationTest, PatchBuildersCopyTextOnceTheEnvironmentHoldsTheTables) {
  write_strings("Local_en.STRINGS", kLabelId, "Label");
  write_strings("Mod_en.STRINGS", kLabelId, "Modded");
  const auto master = write_misc("Local.esp", "", {kLabelId, kLabelId}).string();
  const auto mod = write_misc("Mod.esp", "Local.esp", {kLabelId, kMissingId}).string();
  const char* paths[] = {master.c_str(), mod.c_str()};
  radicle_env* raw_env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 2, &raw_env), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> env(raw_env, radicle_env_destroy);

  std::uint8_t* text = nullptr;
  std::size_t size = 0;
  const auto report = [&] {
    std::string out(reinterpret_cast<const char*>(text), size);
    radicle_free_bytes(text);
    text = nullptr;
    return out;
  };
  const auto refused = plain_target();
  EXPECT_EQ(radicle_env_merged_patch(env.get(), refused.get(), nullptr, 0, 1, &text, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);

  const auto root = root_.string();
  const char* roots[] = {root.c_str()};
  radicle_assets* raw_assets = nullptr;
  ASSERT_EQ(radicle_assets_open_roots(roots, 1, nullptr, 0, &raw_assets), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_assets, decltype(&radicle_assets_destroy)> assets(raw_assets, radicle_assets_destroy);
  EXPECT_EQ(radicle_env_load_copy_strings(env.get(), "e/n", assets.get()), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_env_load_copy_strings(env.get(), "en", assets.get()), RADICLE_STATUS_OK) << radicle_last_error();

  const auto merged = plain_target();
  ASSERT_EQ(radicle_env_merged_patch(env.get(), merged.get(), nullptr, 0, 1, &text, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto merged_report = report();
  EXPECT_NE(merged_report.find("no text"), std::string::npos) << merged_report;
  EXPECT_EQ(full_of(merged.get(), source_key(), "Patch.esp"), bytes_of(std::string_view("Modded\0", 7)));

  const auto reverted = plain_target();
  ASSERT_EQ(radicle_env_revert_overrides(env.get(), reverted.get(), "Mod.esp", nullptr, 1, &text, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  report();
  EXPECT_EQ(full_of(reverted.get(), source_key(), "Patch.esp"), bytes_of(std::string_view("Label\0", 6)));
}

TEST_F(CopyLocalizationTest, AnUnreadableStringTableIsNamedInTheRefusal) {
  std::filesystem::create_directories(root_ / "Strings");
  std::ofstream(root_ / "Strings" / "Mod_en.STRINGS", std::ios::binary) << "bad";
  const auto master = write_misc("Local.esp", "", {kLabelId}).string();
  const auto mod = write_misc("Mod.esp", "Local.esp", {kLabelId}).string();
  const char* paths[] = {master.c_str(), mod.c_str()};
  radicle_env* raw_env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 2, &raw_env), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> env(raw_env, radicle_env_destroy);
  const auto root = root_.string();
  const char* roots[] = {root.c_str()};
  radicle_assets* raw_assets = nullptr;
  ASSERT_EQ(radicle_assets_open_roots(roots, 1, nullptr, 0, &raw_assets), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_assets, decltype(&radicle_assets_destroy)> assets(raw_assets, radicle_assets_destroy);
  ASSERT_EQ(radicle_env_load_copy_strings(env.get(), "en", assets.get()), RADICLE_STATUS_OK) << radicle_last_error();

  std::uint8_t* text = nullptr;
  std::size_t size = 0;
  const auto patch = plain_target();
  EXPECT_EQ(radicle_env_merged_patch(env.get(), patch.get(), nullptr, 0, 1, &text, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  const std::string message = radicle_last_error();
  EXPECT_NE(message.find("Mod.esp string tables could not be read"), std::string::npos) << message;
  EXPECT_NE(message.find("Mod_en.STRINGS"), std::string::npos) << message;
}

}  // namespace
