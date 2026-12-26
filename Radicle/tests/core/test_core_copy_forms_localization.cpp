#include "fo4/archive/ba2.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/localization/strings.hpp"
#include "fo4/plugin/copy_localization.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"
#include "temp_dir.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr std::uint32_t kLocalizedFlag = 0x80;
constexpr std::uint32_t kLabelId = 0x1234;
constexpr std::string_view kBlockLabel{"\x00\x00\x00\x00", 4};
constexpr std::string_view kCellLabel{"\x00\x08\x00\x00", 4};

std::vector<std::byte> u32_bytes(std::uint32_t value) {
  fo4::test::ByteWriter out;
  out.u32(value);
  return out.bytes;
}

class CopyFormsLocalizationTest : public ::testing::Test {
protected:
  fo4::Plugin write_and_read(std::string_view name, const std::vector<std::byte>& bytes) {
    const auto path = dir_.path / std::string(name);
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return fo4::read_plugin_file(path);
  }

  static void write_header(fo4::test::ByteWriter& out, std::uint32_t flags) {
    const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(0);
    hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);
  }

  fo4::Plugin empty_plugin(std::string_view name, std::uint32_t flags) {
    fo4::test::ByteWriter out;
    write_header(out, flags);
    return write_and_read(name, out.bytes);
  }

  fo4::Plugin localized_interior() {
    fo4::test::ByteWriter out;
    write_header(out, kLocalizedFlag);
    const auto top = fo4::test::begin_group(out, "CELL", 0);
    const auto block = fo4::test::begin_group(out, kBlockLabel, 2);
    const auto sub_block = fo4::test::begin_group(out, kBlockLabel, 3);
    const auto cell = fo4::test::begin_record(out, "CELL", 0, 0x800);
    fo4::test::write_subrecord(out, "EDID", std::string_view("Room\0", 5));
    fo4::test::write_subrecord(out, "DATA", std::string_view("\x01\x00", 2));
    fo4::test::write_subrecord(out, "FULL", u32_bytes(kLabelId));
    fo4::test::end_record(out, cell);
    const auto children = fo4::test::begin_group(out, kCellLabel, 6);
    const auto temporary = fo4::test::begin_group(out, kCellLabel, 9);
    const auto reference = fo4::test::begin_record(out, "REFR", 0, 0x801);
    fo4::test::write_subrecord(out, "NAME", u32_bytes(0x803));
    fo4::test::write_subrecord(out, "FULL", u32_bytes(kLabelId));
    fo4::test::write_subrecord(out, "DATA", std::vector<std::byte>(24));
    fo4::test::end_record(out, reference);
    for (const auto group : {temporary, children, sub_block, block, top}) fo4::test::end_group(out, group);
    return write_and_read("Local.esp", out.bytes);
  }

  static fo4::localization::LocalizedStringTable label_table() {
    fo4::localization::LocalizedStringTable table{fo4::localization::StringTableKind::strings, {}};
    fo4::localization::insert_string(table, kLabelId, "Label");
    return table;
  }

  void write_loose_strings() {
    std::filesystem::create_directories(dir_.path / "Strings");
    fo4::localization::write_string_table_file(label_table(), dir_.path / "Strings" / "Local_en.STRINGS");
  }

  static std::vector<std::byte> full_of(const fo4::Plugin& plugin, std::string_view key) {
    if (const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key))) {
      for (const auto& sub : record->subrecords) {
        if (sub.signature == fo4::Signature::from_string("FULL")) return sub.data;
      }
    }
    return {};
  }

  static std::vector<std::byte> label_text() {
    fo4::test::ByteWriter out;
    out.raw(std::string_view("Label\0", 6));
    return out.bytes;
  }

  static fo4::FormKey cell_key() { return fo4::FormKey::parse("000800:Local.esp"); }
  static fo4::FormKey reference_key() { return fo4::FormKey::parse("000801:Local.esp"); }

  fo4::test::TempDir dir_{"radicle_copy_forms_localization"};
};

TEST_F(CopyFormsLocalizationTest, CellOverrideIntoPlainPluginWritesTheText) {
  write_loose_strings();
  const auto source = localized_interior();
  auto patch = empty_plugin("Patch.esp", 0);
  ASSERT_EQ(fo4::forms::copy_cell_as_override(patch, source, cell_key()), fo4::forms::CellOverrideStatus::inserted);
  EXPECT_EQ(full_of(patch, "000800:Local.esp"), label_text());
}

TEST_F(CopyFormsLocalizationTest, PlacedOverrideIntoPlainPluginWritesTheTextOfCellAndReference) {
  write_loose_strings();
  const auto source = localized_interior();
  auto patch = empty_plugin("Patch.esp", 0);
  ASSERT_EQ(fo4::forms::copy_placed_reference_as_override(patch, source, reference_key()),
            fo4::forms::PlacedReferenceCopyStatus::inserted);
  EXPECT_EQ(full_of(patch, "000800:Local.esp"), label_text());
  EXPECT_EQ(full_of(patch, "000801:Local.esp"), label_text());
}

TEST_F(CopyFormsLocalizationTest, TablesAreReadFromThePluginsOwnArchive) {
  fo4::archive::Ba2GeneralArchive archive;
  fo4::archive::Ba2GeneralEntry entry;
  entry.path = "Strings\\Local_en.STRINGS";
  entry.chunks.push_back(fo4::archive::make_stored_ba2_chunk(fo4::localization::write_string_table(label_table())));
  archive.entries.push_back(std::move(entry));
  fo4::archive::write_ba2_general_file(archive, dir_.path / "Local - Interface.ba2");
  const auto source = localized_interior();
  auto patch = empty_plugin("Patch.esp", 0);
  ASSERT_EQ(fo4::forms::copy_cell_as_override(patch, source, cell_key()), fo4::forms::CellOverrideStatus::inserted);
  EXPECT_EQ(full_of(patch, "000800:Local.esp"), label_text());
}

TEST_F(CopyFormsLocalizationTest, WithoutStringsTheCopyIsRefused) {
  const auto source = localized_interior();
  auto patch = empty_plugin("Patch.esp", 0);
  EXPECT_THROW(fo4::forms::copy_cell_as_override(patch, source, cell_key()), fo4::CopyLocalizationTablesMissing);
  EXPECT_EQ(fo4::find_record(patch, cell_key()), nullptr);
  EXPECT_THROW(fo4::forms::copy_placed_reference_as_override(patch, source, reference_key()),
               fo4::CopyLocalizationTablesMissing);
  EXPECT_EQ(fo4::find_record(patch, cell_key()), nullptr);
}

TEST_F(CopyFormsLocalizationTest, ACorruptStringTableIsACopyError) {
  std::filesystem::create_directories(dir_.path / "Strings");
  std::ofstream(dir_.path / "Strings" / "Local_en.STRINGS", std::ios::binary) << "bad";
  const auto source = localized_interior();
  auto patch = empty_plugin("Patch.esp", 0);
  EXPECT_THROW(fo4::forms::copy_cell_as_override(patch, source, cell_key()), fo4::CopyLocalizationError);
  EXPECT_EQ(fo4::find_record(patch, cell_key()), nullptr);
}

TEST_F(CopyFormsLocalizationTest, AnotherLocalizedPluginRefusesTheStringId) {
  write_loose_strings();
  const auto source = localized_interior();
  auto patch = empty_plugin("Other.esp", kLocalizedFlag);
  EXPECT_THROW(fo4::forms::copy_cell_as_override(patch, source, cell_key()), fo4::CopyLocalizationError);
  EXPECT_EQ(fo4::find_record(patch, cell_key()), nullptr);
}

}  // namespace
