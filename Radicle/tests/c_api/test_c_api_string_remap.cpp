#include "c_api_test_common.hpp"
#include "fo4/c_api_localization.h"
#include "fo4/localization/strings.hpp"
#include "plugin_bytes.hpp"
#include "temp_data_dir.hpp"

namespace part_test_c_api_string_remap {
namespace {

constexpr const char* kPlugin = "Lookup.esp";
constexpr std::uint32_t kCompressed = 0x00040000u;

using PluginPtr = std::unique_ptr<radicle_plugin, decltype(&radicle_plugin_destroy)>;
using fo4::localization::StringTableKind;

std::vector<std::byte> text_bytes(std::string_view value) {
  std::vector<std::byte> out(value.size());
  for (std::size_t i = 0; i < value.size(); ++i) out[i] = std::byte{static_cast<std::uint8_t>(value[i])};
  return out;
}

std::vector<std::byte> table_bytes(StringTableKind kind,
                                   std::initializer_list<std::pair<std::uint32_t, std::string_view>> rows) {
  fo4::localization::LocalizedStringTable table{kind, {}};
  for (const auto& [id, text] : rows) table.entries.push_back({id, text_bytes(text)});
  return fo4::localization::write_string_table(table);
}

PluginPtr open_weapon(fo4::test::TempDataDir& dir, std::uint32_t record_flags) {
  fo4::test::ByteWriter fields;
  fo4::test::ByteWriter id;
  id.u32(42);
  fo4::test::write_subrecord(fields, "FULL", id.bytes);
  fo4::test::write_subrecord(fields, "DESC", id.bytes);
  fo4::test::write_subrecord(fields, "EDID", std::string_view("Gun\0\0\0", 6));

  fo4::test::ByteWriter out;
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x801);
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0x80, 0);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "WEAP", 0);
  const auto record = fo4::test::begin_record(out, "WEAP", record_flags, 0x800);
  if ((record_flags & kCompressed) != 0) {
    out.u32(static_cast<std::uint32_t>(fields.size()));
    out.raw(fo4::test::zlib_compress(fields.bytes));
  } else {
    out.raw(fields.bytes);
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  dir.write(kPlugin, out.bytes, 0);

  radicle_plugin* plugin = nullptr;
  const auto path = (dir.path() / kPlugin).string();
  EXPECT_EQ(radicle_plugin_read_file(path.c_str(), &plugin), RADICLE_STATUS_OK) << radicle_last_error();
  return PluginPtr(plugin, radicle_plugin_destroy);
}

struct Lookup {
  std::int32_t found{-1};
  std::uint32_t id{0};
  radicle_string_source source{RADICLE_STRING_SOURCE_NORMAL};
};

Lookup lookup(const PluginPtr& plugin, std::uint32_t local_id, const char* signature, std::size_t index) {
  Lookup out;
  EXPECT_EQ(radicle_plugin_localized_string_id(plugin.get(), {kPlugin, local_id}, signature, index, &out.found,
                                               &out.id, &out.source),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  return out;
}

struct Copy {
  radicle_status status{RADICLE_STATUS_OK};
  radicle_string_copy_status result{RADICLE_STRING_COPY_UNCHANGED};
  std::uint32_t conflict{0};
  std::vector<std::byte> bytes;
};

Copy copy_ids(const std::vector<std::byte>& table, radicle_string_source source,
              const std::vector<std::uint32_t>& old_ids, const std::vector<std::uint32_t>& new_ids) {
  Copy out;
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  out.status = radicle_string_table_bytes_copy_ids(reinterpret_cast<const std::uint8_t*>(table.data()), table.size(),
                                                   source, old_ids.data(), new_ids.data(), old_ids.size(), &out.result,
                                                   &out.conflict, &bytes, &size);
  if (bytes != nullptr) {
    out.bytes.assign(reinterpret_cast<std::byte*>(bytes), reinterpret_cast<std::byte*>(bytes) + size);
    radicle_free_bytes(bytes);
  }
  return out;
}

}  // namespace

TEST(CApiStringRemap, ReadsTheStringIdAndTableOfOneSubrecord) {
  for (const auto flags : {0u, kCompressed}) {
    fo4::test::TempDataDir dir;
    const auto plugin = open_weapon(dir, flags);
    ASSERT_NE(plugin, nullptr);

    const auto name = lookup(plugin, 0x800, "FULL", 0);
    EXPECT_EQ(name.found, 1);
    EXPECT_EQ(name.id, 42u);
    EXPECT_EQ(name.source, RADICLE_STRING_SOURCE_NORMAL);
    EXPECT_EQ(lookup(plugin, 0x800, "DESC", 0).source, RADICLE_STRING_SOURCE_DL);

    EXPECT_EQ(lookup(plugin, 0x800, "FULL", 1).found, 0);
    EXPECT_EQ(lookup(plugin, 0x800, "EDID", 0).found, 0);
    EXPECT_EQ(lookup(plugin, 0x900, "FULL", 0).found, 0);
  }
}

TEST(CApiStringRemap, ListsIdsOfATableTheStrictReaderRefuses) {
  auto table = table_bytes(StringTableKind::strings, {{1, "One"}, {2, "Two"}});
  std::swap_ranges(table.begin() + 8, table.begin() + 16, table.begin() + 16);
  const auto* bytes = reinterpret_cast<const std::uint8_t*>(table.data());

  std::uint32_t ids[2]{};
  std::size_t count = 0;
  ASSERT_EQ(radicle_string_table_bytes_ids(bytes, table.size(), RADICLE_STRING_SOURCE_NORMAL, ids, 2, &count),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(count, 2u);
  EXPECT_EQ(ids[0], 2u);
  EXPECT_EQ(ids[1], 1u);
  EXPECT_EQ(radicle_string_table_bytes_ids(bytes, table.size(), RADICLE_STRING_SOURCE_NORMAL, ids, 1, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(count, 2u);
  EXPECT_EQ(radicle_string_table_bytes_ids(bytes, 4, RADICLE_STRING_SOURCE_NORMAL, ids, 2, &count),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(copy_ids(table, RADICLE_STRING_SOURCE_NORMAL, {1}, {3}).status, RADICLE_STATUS_PARSE_ERROR);
}

TEST(CApiStringRemap, ListsSharedAndMidRecordOffsetsAndRefusesUnterminatedTail) {
  std::string table{'\x02', '\0', '\0', '\0', '\x06', '\0', '\0', '\0',
                    '\x01', '\0', '\0', '\0', '\x01', '\0', '\0', '\0',
                    '\x02', '\0', '\0', '\0', '\0', '\0', '\0', '\0',
                    'O', 'n', 'e', '\0', 'T', 'w'};
  const auto* bytes = reinterpret_cast<const std::uint8_t*>(table.data());

  std::uint32_t ids[2]{};
  std::size_t count = 0;
  ASSERT_EQ(radicle_string_table_bytes_ids(bytes, table.size(), RADICLE_STRING_SOURCE_NORMAL, ids, 2, &count),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(count, 2u);
  EXPECT_EQ(ids[0], 1u);
  EXPECT_EQ(ids[1], 2u);

  std::string unterminated = table;
  unterminated[12] = '\x04';
  EXPECT_EQ(radicle_string_table_bytes_ids(reinterpret_cast<const std::uint8_t*>(unterminated.data()),
                                           unterminated.size(), RADICLE_STRING_SOURCE_NORMAL, ids, 2, &count),
            RADICLE_STATUS_PARSE_ERROR);
}

TEST(CApiStringRemap, CopiesTextToANewIdAndReportsConflicts) {
  const std::pair<radicle_string_source, StringTableKind> kinds[] = {
      {RADICLE_STRING_SOURCE_NORMAL, StringTableKind::strings},
      {RADICLE_STRING_SOURCE_DL, StringTableKind::dlstrings},
      {RADICLE_STRING_SOURCE_IL, StringTableKind::ilstrings}};
  for (const auto& [source, kind] : kinds) {
    const auto table = table_bytes(kind, {{1, "Hallo Welt"}, {3, "Anderer Text"}});

    const auto copied = copy_ids(table, source, {1, 1}, {2, 2});
    ASSERT_EQ(copied.status, RADICLE_STATUS_OK) << radicle_last_error();
    EXPECT_EQ(copied.result, RADICLE_STRING_COPY_CHANGED);
    EXPECT_EQ(copied.bytes, table_bytes(kind, {{1, "Hallo Welt"}, {3, "Anderer Text"}, {2, "Hallo Welt"}}));

    for (const auto& [old_id, new_id] : {std::pair{9u, 8u}, std::pair{1u, 0u}, std::pair{3u, 3u}}) {
      const auto same = copy_ids(table, source, {old_id}, {new_id});
      ASSERT_EQ(same.status, RADICLE_STATUS_OK) << radicle_last_error();
      EXPECT_EQ(same.result, RADICLE_STRING_COPY_UNCHANGED);
      EXPECT_TRUE(same.bytes.empty());
    }

    const auto different = copy_ids(table, source, {1}, {3});
    EXPECT_EQ(different.result, RADICLE_STRING_COPY_DIFFERENT_TEXT);
    EXPECT_EQ(different.conflict, 3u);
    const auto unrelated = copy_ids(table, source, {0}, {3});
    EXPECT_EQ(unrelated.result, RADICLE_STRING_COPY_UNRELATED_TEXT);
    EXPECT_EQ(unrelated.conflict, 3u);
    EXPECT_TRUE(unrelated.bytes.empty());
  }
}

}  // namespace part_test_c_api_string_remap
