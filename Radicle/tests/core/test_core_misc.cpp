#include "core_test_common.hpp"
#include "fo4/graph/record_search.hpp"
#include "fo4/papyrus/papyrus_log.hpp"
#include <atomic>
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/save/save_file.hpp"
#include "fo4/checks/plugin_validation.hpp"
#include "fo4/io/path_alias.hpp"
#include <system_error>
#include "fo4/c_api_policy.h"
#include "fo4/policy/official.hpp"
#include "fo4/binary/checked.hpp"
#include "fo4/binary/cursor.hpp"
#include "fo4/core/error.hpp"
#if defined(_WIN32)
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#endif
namespace sec_test_text_search {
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
std::string zstr(const std::string& text) {
  return text + std::string(1, '\0');
}
constexpr std::uint32_t k_localized_flag = 0x80;
std::string string_id(std::uint32_t id) {
  std::string bytes;
  for (int shift = 0; shift < 32; shift += 8) bytes.push_back(static_cast<char>((id >> shift) & 0xFFu));
  return bytes;
}
std::vector<std::byte> make_plugin(const std::vector<Rec>& records, std::uint32_t flags = 0) {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(flags, 1.0f, {});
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
fo4::Plugin plain_plugin() {
  return fo4::read_plugin(make_plugin({
                              {"KYWD", 0x800, "KwWidget", {{"DNAM", zstr("Hello Gadget text")}}},
                              {"KYWD", 0x801, "KwPlain", {{"DNAM", zstr("Plain words")}}},
                              {"MISC", 0x802, "MiscGadgetBolt", {}},
                          }),
                          "Plain.esp");
}
fo4::Plugin localized_plugin() {
  return fo4::read_plugin(make_plugin({{"MISC", 0x800, "LocNamed", {{"FULL", string_id(5)}}}},
                                      k_localized_flag),
                          "Loc.esp");
}
std::vector<std::string> editors(const fo4::TextSearchResult& result) {
  std::vector<std::string> out;
  for (const auto& hit : result.hits) out.push_back(hit.editor_id);
  return out;
}
}  // namespace
TEST(TextSearch, FindsTheEditorIdAndAScalarStringFieldCaseInsensitively) {
  const auto plugin = plain_plugin();
  const std::vector<const fo4::Plugin*> order{&plugin};
  fo4::TextSearchQuery query;
  query.text = "GADGET";
  const auto result = fo4::find_text(order, query);
  ASSERT_EQ(result.hits.size(), 2u);
  EXPECT_EQ(result.hits[0].editor_id, "KwWidget");
  EXPECT_EQ(result.hits[0].field, "KYWD\\Notes");
  EXPECT_NE(result.hits[0].excerpt.find("Gadget"), std::string::npos);
  EXPECT_EQ(result.hits[1].editor_id, "MiscGadgetBolt");
  EXPECT_EQ(result.hits[1].field, "EditorID");
  EXPECT_EQ(result.records_scanned, 3u);
  EXPECT_FALSE(result.cancelled);
  EXPECT_FALSE(result.truncated);
}
TEST(TextSearch, ResolvesLocalizedStringsThroughTheTableAndSkipsThemWithoutOne) {
  const auto plugin = localized_plugin();
  const std::vector<const fo4::Plugin*> order{&plugin};
  fo4::TextSearchQuery query;
  query.text = "gleaming";
  const fo4::LocalizedNameResolver table = [](std::size_t index, std::uint32_t id) -> std::optional<std::string> {
    if (index == 0 && id == 5) return "A Gleaming Blade";
    return std::nullopt;
  };
  const auto found = fo4::find_text(order, query, table);
  ASSERT_EQ(found.hits.size(), 1u);
  EXPECT_EQ(found.hits[0].field, "FULL");
  EXPECT_EQ(found.hits[0].excerpt, "A Gleaming Blade");
  EXPECT_NO_THROW(EXPECT_TRUE(fo4::find_text(order, query).hits.empty()));
}
TEST(TextSearch, StopsAtTheLimitAndSaysSo) {
  const auto plugin = plain_plugin();
  const std::vector<const fo4::Plugin*> order{&plugin};
  fo4::TextSearchQuery query;
  query.text = "Kw";
  query.limit = 1;
  const auto result = fo4::find_text(order, query);
  EXPECT_EQ(editors(result), std::vector<std::string>{"KwWidget"});
  EXPECT_TRUE(result.truncated);
}
TEST(TextSearch, CancelEndsTheWalkAndKeepsTheHitsFoundSoFar) {
  const auto plugin = plain_plugin();
  const std::vector<const fo4::Plugin*> order{&plugin};
  fo4::TextSearchQuery query;
  query.text = "Kw";
  std::size_t polls = 0;
  const auto result = fo4::find_text(order, query, {}, [&polls] { return ++polls > 1; });
  EXPECT_TRUE(result.cancelled);
  EXPECT_EQ(editors(result), std::vector<std::string>{"KwWidget"});
  EXPECT_EQ(result.records_scanned, 1u);
  std::atomic<bool> stop{true};
  const auto immediate = fo4::find_text(order, query, {}, [&stop] { return stop.load(); });
  EXPECT_TRUE(immediate.cancelled);
  EXPECT_TRUE(immediate.hits.empty());
}
TEST(TextSearch, RejectsEmptyTextAndZeroLimit) {
  const auto plugin = plain_plugin();
  const std::vector<const fo4::Plugin*> order{&plugin};
  fo4::TextSearchQuery empty;
  EXPECT_THROW(fo4::find_text(order, empty), std::invalid_argument);
  fo4::TextSearchQuery zero;
  zero.text = "a";
  zero.limit = 0;
  EXPECT_THROW(fo4::find_text(order, zero), std::invalid_argument);
}
namespace {
class SourceSearch : public ::testing::Test {
protected:
    void SetUp() override {
        base_ = std::filesystem::temp_directory_path() /
                ("radicle-source-search-" + std::to_string(::testing::UnitTest::GetInstance()->random_seed()) + "-" +
                 ::testing::UnitTest::GetInstance()->current_test_info()->name());
        std::filesystem::remove_all(base_);
        std::filesystem::create_directories(base_ / "project");
        std::filesystem::create_directories(base_ / "game");
    }
    void TearDown() override { std::filesystem::remove_all(base_); }
    void write(const std::string& root, const std::string& name, const std::string& text) const {
        std::ofstream out(base_ / root / name, std::ios::binary);
        out << text;
    }
    std::vector<std::filesystem::path> roots() const { return {base_ / "project", base_ / "game"}; }
    std::filesystem::path base_;
};
}
TEST_F(SourceSearch, ReportsEveryMatchingLineWithItsNumberCaseInsensitively) {
    write("game", "Alpha.psc", "ScriptName Alpha\n  Int x = 1\n    Debug.Trace(\"Hello World\")\nEndFunction\n");
    const auto found = fo4::papyrus::search_papyrus_sources(roots(), "hello world", 10);
    ASSERT_EQ(found.hits.size(), 1u);
    EXPECT_EQ(found.hits[0].script, "Alpha");
    EXPECT_EQ(found.hits[0].line, 3u);
    EXPECT_EQ(found.hits[0].text, "Debug.Trace(\"Hello World\")");
    EXPECT_FALSE(found.truncated);
    EXPECT_FALSE(found.cancelled);
}
TEST_F(SourceSearch, AnEarlierRootHidesTheSamePathInALaterRoot) {
    write("project", "Same.psc", "ScriptName Same\n; needle in project\n");
    write("game", "Same.psc", "ScriptName Same\n; needle in game\n");
    write("game", "Other.psc", "ScriptName Other\n; needle in other\n");
    const auto found = fo4::papyrus::search_papyrus_sources(roots(), "needle", 10);
    ASSERT_EQ(found.hits.size(), 2u);
    EXPECT_EQ(found.hits[0].text, "; needle in project");
    EXPECT_EQ(found.hits[1].script, "Other");
    EXPECT_EQ(found.files_scanned, 2u);
}
TEST_F(SourceSearch, StopsAtTheLimitAndSaysSo) {
    write("game", "Many.psc", "needle\nneedle\nneedle\n");
    const auto found = fo4::papyrus::search_papyrus_sources(roots(), "needle", 2);
    EXPECT_EQ(found.hits.size(), 2u);
    EXPECT_TRUE(found.truncated);
}
TEST_F(SourceSearch, CancelStopsBeforeTheNextFile) {
    write("game", "A.psc", "needle\n");
    write("game", "B.psc", "needle\n");
    const std::vector<std::filesystem::path> only_game{base_ / "game"};
    int polls = 0;
    const auto found = fo4::papyrus::search_papyrus_sources(only_game, "needle", 10, [&polls] { return ++polls > 3; });
    EXPECT_TRUE(found.cancelled);
    EXPECT_EQ(found.hits.size(), 1u);
}
TEST_F(SourceSearch, MissingRootsAndEmptyTextAreHandled) {
    const std::vector<std::filesystem::path> missing{base_ / "nowhere"};
    EXPECT_TRUE(fo4::papyrus::search_papyrus_sources(missing, "x", 5).hits.empty());
    EXPECT_THROW(fo4::papyrus::search_papyrus_sources(roots(), "", 5), std::invalid_argument);
}
}  // namespace sec_test_text_search
namespace sec_test_subrecord_ops {
namespace {
std::vector<std::byte> bytes_of(std::initializer_list<unsigned> values) {
  std::vector<std::byte> out;
  out.reserve(values.size());
  for (const auto value : values) out.push_back(static_cast<std::byte>(value));
  return out;
}
std::vector<std::byte> zbytes(std::string_view text) {
  std::vector<std::byte> out;
  out.reserve(text.size() + 1);
  for (const char ch : text) out.push_back(std::byte{static_cast<unsigned char>(ch)});
  out.push_back(std::byte{0});
  return out;
}
fo4::Subrecord* push(fo4::Record& record, fo4::Signature signature, std::vector<std::byte> data) {
  record.subrecords.push_back(fo4::make_subrecord(signature, std::move(data)));
  return &record.subrecords[record.subrecords.size() - 1];
}
}
TEST(SubrecordOps, ZStringViewAcceptsExactlyOneTrailingNul) {
  const auto encoded = zbytes("Sound");
  const auto view = fo4::zstring_view(std::span<const std::byte>{encoded});
  ASSERT_TRUE(view.has_value());
  EXPECT_EQ(*view, "Sound");
  const std::vector<std::byte> unterminated = bytes_of({'S', 'o', 'u', 'n', 'd'});
  EXPECT_FALSE(fo4::zstring_view(std::span<const std::byte>{unterminated}).has_value());
  EXPECT_FALSE(fo4::zstring_view(std::span<const std::byte>{}).has_value());
  const std::vector<std::byte> just_nul = bytes_of({0});
  const auto empty = fo4::zstring_view(std::span<const std::byte>{just_nul});
  ASSERT_TRUE(empty.has_value());
  EXPECT_TRUE(empty->empty());
}
TEST(SubrecordOps, ZStringViewRejectsEmbeddedNul) {
  const std::vector<std::byte> data = bytes_of({'A', 0, 'b', 0});
  EXPECT_FALSE(fo4::zstring_view(std::span<const std::byte>{data}).has_value());
}
TEST(SubrecordOps, ZStringViewOfSubrecordUsesTheSameStrictness) {
  fo4::Record record;
  const auto* accepted = push(record, fo4::sig_full, zbytes("Door"));
  const auto view = fo4::zstring_view(*accepted);
  ASSERT_TRUE(view.has_value());
  EXPECT_EQ(*view, "Door");
  const auto* rejected = push(record, fo4::sig_modl, bytes_of({'D', 'o', 'o', 'r'}));
  EXPECT_FALSE(fo4::zstring_view(*rejected).has_value());
}
TEST(SubrecordOps, EncodeZStringAlwaysAppendsOneNul) {
  EXPECT_EQ(fo4::encode_zstring("Abc"), bytes_of({'A', 'b', 'c', 0}));
  EXPECT_EQ(fo4::encode_zstring(""), bytes_of({0}));
  const auto encoded = fo4::encode_zstring("Sound.wav");
  const auto view = fo4::zstring_view(std::span<const std::byte>{encoded});
  ASSERT_TRUE(view.has_value());
  EXPECT_EQ(*view, "Sound.wav");
}
TEST(SubrecordOps, FindSubrecordReturnsTheFirstMatchOrNull) {
  fo4::Record record;
  push(record, fo4::sig_edid, zbytes("First"));
  push(record, fo4::sig_full, zbytes("Name"));
  push(record, fo4::sig_edid, zbytes("Second"));
  EXPECT_EQ(fo4::find_subrecord(record, fo4::sig_edid), &record.subrecords[0]);
  EXPECT_EQ(fo4::find_subrecord(record, fo4::sig_full), &record.subrecords[1]);
  EXPECT_EQ(fo4::find_subrecord(record, fo4::sig_modl), nullptr);
  const fo4::Record& readonly = record;
  const auto* found = fo4::find_subrecord(readonly, fo4::sig_edid);
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(found->data, zbytes("First"));
}
TEST(SubrecordOps, UniqueSubrecordCallsTheHandlerOncePerExtraCopy) {
  fo4::Record record;
  push(record, fo4::sig_edid, zbytes("One"));
  push(record, fo4::sig_full, zbytes("Name"));
  push(record, fo4::sig_edid, zbytes("Two"));
  int duplicates = 0;
  fo4::Subrecord* found = fo4::unique_subrecord(record, fo4::sig_edid, [&] { ++duplicates; });
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(duplicates, 1);
  EXPECT_EQ(fo4::unique_subrecord(record, fo4::sig_modl, [&] { ++duplicates; }), nullptr);
  EXPECT_EQ(duplicates, 1);
  fo4::Record single;
  push(single, fo4::sig_edid, zbytes("Only"));
  EXPECT_EQ(fo4::unique_subrecord(single, fo4::sig_edid, [&] { ++duplicates; }),
            &single.subrecords[0]);
  EXPECT_EQ(duplicates, 1);
}
TEST(SubrecordOps, MakeSubrecordKeepsSignatureAndClearsExtendedSize) {
  const auto payload = zbytes("Sound.wav");
  const auto explicit_data = fo4::make_subrecord(fo4::sig_full, payload);
  EXPECT_EQ(explicit_data.signature, fo4::sig_full);
  EXPECT_EQ(explicit_data.data, payload);
  EXPECT_FALSE(explicit_data.extended_size);
  const auto zero_filled = fo4::make_subrecord(fo4::sig_modl, std::size_t{4});
  EXPECT_EQ(zero_filled.signature, fo4::sig_modl);
  ASSERT_EQ(zero_filled.data.size(), 4u);
  EXPECT_TRUE(std::all_of(zero_filled.data.begin(), zero_filled.data.end(),
                          [](std::byte value) { return value == std::byte{0}; }));
  EXPECT_FALSE(zero_filled.extended_size);
  const auto empty = fo4::make_subrecord(fo4::sig_edid);
  EXPECT_TRUE(empty.data.empty());
}
TEST(SubrecordOps, EraseSubrecordsRemovesEveryCopyAndKeepsOrder) {
  fo4::Record record;
  push(record, fo4::sig_edid, zbytes("One"));
  push(record, fo4::sig_full, zbytes("Name"));
  push(record, fo4::sig_edid, zbytes("Two"));
  push(record, fo4::sig_modl, zbytes("Mesh.nif"));
  EXPECT_EQ(fo4::erase_subrecords(record, fo4::sig_edid), 2u);
  ASSERT_EQ(record.subrecords.size(), 2u);
  EXPECT_EQ(record.subrecords[0].signature, fo4::sig_full);
  EXPECT_EQ(record.subrecords[1].signature, fo4::sig_modl);
  EXPECT_EQ(fo4::erase_subrecords(record, fo4::sig_edid), 0u);
}
TEST(SubrecordOps, EditorIdOfIsLenientAboutTermination) {
  fo4::Record absent;
  EXPECT_FALSE(fo4::editor_id_of(absent).has_value());
  fo4::Record terminated;
  push(terminated, fo4::sig_edid, zbytes("Thing"));
  const auto id = fo4::editor_id_of(terminated);
  ASSERT_TRUE(id.has_value());
  EXPECT_EQ(*id, "Thing");
  fo4::Record unterminated;
  push(unterminated, fo4::sig_edid, bytes_of({'T', 'h', 'i', 'n', 'g'}));
  EXPECT_EQ(fo4::editor_id_of(unterminated), "Thing");
  fo4::Record embedded;
  push(embedded, fo4::sig_edid, bytes_of({'A', 0, 'b'}));
  EXPECT_EQ(fo4::editor_id_of(embedded), "A");
}
TEST(SubrecordOps, ZStringLossyHandlesEmptySpans) {
  EXPECT_TRUE(fo4::zstring_lossy(std::span<const std::byte>{}).empty());
  const std::vector<std::byte> none;
  EXPECT_TRUE(none.empty());
  EXPECT_TRUE(fo4::zstring_lossy(none).empty());
  fo4::Record record;
  push(record, fo4::sig_cis1, {});
  push(record, fo4::sig_cis2, {});
  const auto* cis1 = &record.subrecords[0];
  const auto* cis2 = &record.subrecords[1];
  EXPECT_TRUE(cis1->data.empty());
  EXPECT_TRUE(cis2->data.empty());
  EXPECT_TRUE(fo4::zstring_lossy(cis1->data).empty());
  EXPECT_TRUE(fo4::zstring_lossy(cis2->data).empty());
  EXPECT_EQ(fo4::zstring_lossy(zbytes("Param")), "Param");
  EXPECT_TRUE(fo4::zstring_lossy(bytes_of({0})).empty());
}
}  // namespace sec_test_subrecord_ops
namespace sec_test_f4se_cosave {
namespace {
using fo4::save::F4seCosave;
constexpr std::uint32_t make_tag(char a, char b, char c, char d) {
  return static_cast<std::uint32_t>(static_cast<unsigned char>(a)) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(b)) << 8) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(c)) << 16) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(d)) << 24);
}
std::vector<std::byte> build_chunk(std::uint32_t type,
                                   std::uint32_t version,
                                   const std::vector<std::uint8_t>& payload) {
  std::vector<std::byte> out;
  fo4::test::core_common::put_u32(out, type);
  fo4::test::core_common::put_u32(out, version);
  fo4::test::core_common::put_u32(out, static_cast<std::uint32_t>(payload.size()));
  for (const std::uint8_t b : payload) {
    fo4::test::core_common::put_u8(out, b);
  }
  return out;
}
std::vector<std::byte> build_synthetic_cosave() {
  std::vector<std::byte> file;
  fo4::test::core_common::put_u8(file, 'F');
  fo4::test::core_common::put_u8(file, '4');
  fo4::test::core_common::put_u8(file, 'S');
  fo4::test::core_common::put_u8(file, 'E');
  fo4::test::core_common::put_u32(file, fo4::save::k_f4se_cosave_format_version);
  fo4::test::core_common::put_u32(file, 0x00060170U);
  fo4::test::core_common::put_u32(file, 0x010A0A30U);
  fo4::test::core_common::put_u32(file, 2U);
  const auto chunk0 = build_chunk(make_tag('M', 'O', 'D', 'S'), 1U, {0x01, 0x02, 0x03});
  const auto chunk1 = build_chunk(make_tag('L', 'M', 'O', 'D'), 2U, {0xAA, 0xBB});
  fo4::test::core_common::put_u32(file, 0x00000000U);
  fo4::test::core_common::put_u32(file, 2U);
  fo4::test::core_common::put_u32(file, static_cast<std::uint32_t>(chunk0.size() + chunk1.size()));
  file.insert(file.end(), chunk0.begin(), chunk0.end());
  file.insert(file.end(), chunk1.begin(), chunk1.end());
  const auto chunk2 = build_chunk(make_tag('D', 'A', 'T', 'A'), 5U, {0xDE, 0xAD, 0xBE, 0xEF});
  fo4::test::core_common::put_u32(file, make_tag('M', 'C', 'M', '4'));
  fo4::test::core_common::put_u32(file, 1U);
  fo4::test::core_common::put_u32(file, static_cast<std::uint32_t>(chunk2.size()));
  file.insert(file.end(), chunk2.begin(), chunk2.end());
  return file;
}
}  // namespace
TEST(F4seCosave, ParsesHeaderPluginsAndChunkDirectory) {
  const auto bytes = build_synthetic_cosave();
  F4seCosave cosave;
  std::string error;
  ASSERT_TRUE(fo4::save::parse_f4se_cosave(bytes, cosave, error)) << error;
  EXPECT_EQ(cosave.format_version, 1U);
  EXPECT_EQ(cosave.f4se_version, 0x00060170U);
  EXPECT_EQ(cosave.runtime_version, 0x010A0A30U);
  EXPECT_EQ(cosave.plugin_count, 2U);
  ASSERT_EQ(cosave.plugins.size(), 2U);
  const auto* f4se_internal = cosave.find_plugin(0U);
  ASSERT_NE(f4se_internal, nullptr);
  ASSERT_EQ(f4se_internal->chunks.size(), 2U);
  EXPECT_EQ(F4seCosave::format_tag(f4se_internal->chunks[0].type), "MODS");
  EXPECT_EQ(f4se_internal->chunks[0].version, 1U);
  const auto mods_bytes = F4seCosave::chunk_bytes(bytes, f4se_internal->chunks[0]);
  ASSERT_EQ(mods_bytes.size(), 3U);
  EXPECT_EQ(std::to_integer<std::uint8_t>(mods_bytes[0]), 0x01U);
  EXPECT_EQ(std::to_integer<std::uint8_t>(mods_bytes[2]), 0x03U);
  const auto* mcm = cosave.find_plugin(make_tag('M', 'C', 'M', '4'));
  ASSERT_NE(mcm, nullptr);
  EXPECT_EQ(F4seCosave::format_tag(mcm->uid), "MCM4");
  ASSERT_EQ(mcm->chunks.size(), 1U);
  EXPECT_EQ(F4seCosave::format_tag(mcm->chunks[0].type), "DATA");
  EXPECT_EQ(mcm->chunks[0].version, 5U);
  EXPECT_EQ(F4seCosave::chunk_bytes(bytes, mcm->chunks[0]).size(), 4U);
  EXPECT_EQ(F4seCosave::format_tag(0x00000000U), "0x00000000");
}
TEST(F4seCosave, RejectsBadMagicTruncatedHeaderAndLengthOverruns) {
  F4seCosave cosave;
  std::string error;
  const std::vector<std::byte> bad_magic = {std::byte{'S'}, std::byte{'K'}, std::byte{'S'}, std::byte{'E'}};
  EXPECT_FALSE(fo4::save::parse_f4se_cosave(bad_magic, cosave, error));
  EXPECT_NE(error.find("bad magic"), std::string::npos) << error;
  auto truncated = build_synthetic_cosave();
  truncated.resize(truncated.size() - 2U);
  EXPECT_FALSE(fo4::save::parse_f4se_cosave(truncated, cosave, error));
  EXPECT_NE(error.find("exceeds"), std::string::npos) << error;
  std::vector<std::byte> huge_count;
  fo4::test::core_common::put_u8(huge_count, 'F');
  fo4::test::core_common::put_u8(huge_count, '4');
  fo4::test::core_common::put_u8(huge_count, 'S');
  fo4::test::core_common::put_u8(huge_count, 'E');
  fo4::test::core_common::put_u32(huge_count, 1U);
  fo4::test::core_common::put_u32(huge_count, 1U);
  fo4::test::core_common::put_u32(huge_count, 1U);
  fo4::test::core_common::put_u32(huge_count, 0x7FFFFFFFU);
  EXPECT_FALSE(fo4::save::parse_f4se_cosave(huge_count, cosave, error));
  EXPECT_NE(error.find("exceeds"), std::string::npos) << error;
}
}  // namespace sec_test_f4se_cosave
namespace sec_test_check_errors_duplicate {
namespace {
void write_header(fo4::test::ByteWriter& out) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
}
void write_misc(fo4::test::ByteWriter& out, std::uint32_t form_id, std::uint32_t flags = 0) {
  const auto record = fo4::test::begin_record(out, "MISC", flags, form_id);
  fo4::test::end_record(out, record);
}
fo4::Plugin plugin_with_records(std::string_view name, std::uint32_t first_id,
                                std::uint32_t second_id, std::uint32_t second_flags = 0) {
  fo4::test::ByteWriter out;
  write_header(out);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  write_misc(out, first_id);
  write_misc(out, second_id, second_flags);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, std::string{name});
}
std::vector<fo4::CheckFinding> duplicate_findings(
    const std::vector<const fo4::Plugin*>& load_order) {
  const auto findings = fo4::check_load_order(load_order);
  std::vector<fo4::CheckFinding> out;
  std::copy_if(findings.begin(), findings.end(), std::back_inserter(out),
               [](const fo4::CheckFinding& finding) {
                 return finding.code == fo4::CheckCode::duplicate_form_id;
               });
  return out;
}
}  // namespace
TEST(CheckErrorsDuplicate, SameLocalIdTwiceInOnePluginIsOneError) {
  const auto plugin = plugin_with_records("Dup.esp", 0x000800, 0x000800);
  const auto findings = duplicate_findings({&plugin});
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000800:Dup.esp"));
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
  EXPECT_EQ(fo4::check_code_name(findings[0].code), "duplicate_form_id");
  EXPECT_NE(findings[0].message.find("first record at byte"), std::string::npos);
}
TEST(CheckErrorsDuplicate, SameIdInTwoPluginsIsNotADuplicate) {
  const auto first = plugin_with_records("DupA.esp", 0x000800, 0x000801);
  const auto second = plugin_with_records("DupB.esp", 0x000800, 0x000801);
  EXPECT_TRUE(duplicate_findings({&first, &second}).empty());
}
TEST(CheckErrorsDuplicate, UniqueIdsInOnePluginAreClean) {
  const auto plugin = plugin_with_records("Dup.esp", 0x000800, 0x000801);
  EXPECT_TRUE(duplicate_findings({&plugin}).empty());
}
TEST(CheckErrorsDuplicate, ThreeRecordsWithOneIdAreTwoErrors) {
  fo4::test::ByteWriter out;
  write_header(out);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  write_misc(out, 0x000800);
  write_misc(out, 0x000800);
  write_misc(out, 0x000800);
  fo4::test::end_group(out, group);
  const auto plugin = fo4::read_plugin(out.bytes, "Dup.esp");
  EXPECT_EQ(duplicate_findings({&plugin}).size(), 2u);
}
TEST(CheckErrorsDuplicate, NestedGroupDuplicateIsFound) {
  fo4::test::ByteWriter out;
  write_header(out);
  const auto top = fo4::test::begin_group(out, "MISC", 0);
  write_misc(out, 0x000800);
  const auto nested = fo4::test::begin_group(out, "MISC", 1);
  write_misc(out, 0x000800);
  fo4::test::end_group(out, nested);
  fo4::test::end_group(out, top);
  const auto plugin = fo4::read_plugin(out.bytes, "Dup.esp");
  const auto findings = duplicate_findings({&plugin});
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000800:Dup.esp"));
}
TEST(CheckErrorsDuplicate, DeletedFlagDoesNotHideDuplicate) {
  const auto plugin = plugin_with_records("Dup.esp", 0x000800, 0x000800, 0x20);
  EXPECT_EQ(duplicate_findings({&plugin}).size(), 1u);
}
}  // namespace sec_test_check_errors_duplicate
namespace sec_test_path_alias {
namespace {
namespace fs = std::filesystem;
struct Cleanup {
  fs::path root;
  ~Cleanup() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
};
fs::path temp_root() {
  const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
  return fs::temp_directory_path() / ("radicle_path_alias_" + std::to_string(id));
}
void touch(const fs::path& path) {
  fs::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary) << "x";
}
TEST(PathAlias, ANameThatResolvesButIsNotListedIsAnAlias) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  touch(root / "LongFileName.nif");
  fo4::io::DirectoryNameCache cache;
  const auto resolves = [](const fs::path& path) {
    return path.filename() == "LONGFI~1.NIF";
  };
  const auto alias = fo4::io::find_aliased_component(root, root / "LONGFI~1.NIF", cache, resolves);
  ASSERT_TRUE(alias.has_value());
  EXPECT_EQ(alias->filename(), "LONGFI~1.NIF");
}
TEST(PathAlias, ListedNamesAndCaseVariantsAreNotAliases) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  touch(root / "Meshes" / "Gun.nif");
  fo4::io::DirectoryNameCache cache;
  EXPECT_FALSE(fo4::io::find_aliased_component(root, root / "meshes" / "GUN.NIF", cache).has_value());
  EXPECT_FALSE(fo4::io::find_aliased_component(root, root / "Meshes" / "New.nif", cache).has_value());
  EXPECT_FALSE(fo4::io::find_aliased_component(root, root / "Absent" / "Deep" / "x.nif", cache).has_value());
}
TEST(PathAlias, AnAliasedDirectoryComponentIsFound) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  touch(root / "LongDirectoryName" / "a.nif");
  fo4::io::DirectoryNameCache cache;
  const auto resolves = [](const fs::path& path) { return path.filename() == "LONGDI~1"; };
  const auto alias =
      fo4::io::find_aliased_component(root, root / "LONGDI~1" / "a.nif", cache, resolves);
  ASSERT_TRUE(alias.has_value());
  EXPECT_EQ(alias->filename(), "LONGDI~1");
}
#if defined(_WIN32)
TEST(PathAlias, DirectoryListingsAreCachedUnderTheExactSpelling) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  touch(root / "Meshes" / "Gun.nif");
  std::error_code ec;
  if (!fs::is_directory(root / "MESHES", ec)) GTEST_SKIP() << "volume is case sensitive";
  fo4::io::DirectoryNameCache cache;
  EXPECT_FALSE(fo4::io::find_aliased_component(root, root / "Meshes" / "Gun.nif", cache).has_value());
  EXPECT_FALSE(fo4::io::find_aliased_component(root, root / "MESHES" / "Gun.nif", cache).has_value());
  EXPECT_EQ(cache.folded_names.count((root / "Meshes").string()), 1u);
  EXPECT_EQ(cache.folded_names.count((root / "MESHES").string()), 1u);
}
TEST(PathAlias, ARealWindowsShortNameIsFound) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto longName = root / "LongFileNameForAlias.nif";
  touch(longName);
  wchar_t shortBuffer[MAX_PATH];
  const auto length = GetShortPathNameW(longName.c_str(), shortBuffer, MAX_PATH);
  if (length == 0 || length >= MAX_PATH) GTEST_SKIP() << "no short name for this volume";
  const fs::path shortPath(shortBuffer);
  if (shortPath.filename() == longName.filename()) GTEST_SKIP() << "8.3 name generation is off for this volume";
  fo4::io::DirectoryNameCache cache;
  const auto alias = fo4::io::find_aliased_component(root, root / shortPath.filename(), cache);
  ASSERT_TRUE(alias.has_value());
  EXPECT_EQ(alias->filename(), shortPath.filename());
}
#endif
}  // namespace
}  // namespace sec_test_path_alias
namespace sec_test_policy_official {
namespace {
TEST(PolicyOfficial, OfficialPluginClassificationMatchesBethesdaDlcAndCc) {
  EXPECT_TRUE(fo4::policy::is_official_master_plugin_name("Fallout4.esm"));
  EXPECT_TRUE(fo4::policy::is_official_master_plugin_name("FALLOUT4.ESM"));
  EXPECT_TRUE(fo4::policy::is_official_master_plugin_name("C:\\Games\\Fallout 4\\Data\\DLCRobot.esm"));
  EXPECT_TRUE(fo4::policy::is_official_master_plugin_name("DLCworkshop01.esm"));
  EXPECT_TRUE(fo4::policy::is_official_master_plugin_name("DLCworkshop02.esm"));
  EXPECT_TRUE(fo4::policy::is_official_master_plugin_name("DLCworkshop03.esm"));
  EXPECT_TRUE(fo4::policy::is_official_master_plugin_name("DLCCoast.esm"));
  EXPECT_TRUE(fo4::policy::is_official_master_plugin_name("DLCNukaWorld.esm"));
  EXPECT_TRUE(fo4::policy::is_official_master_plugin_name("DLCUltraHighResolution.esm"));
  EXPECT_TRUE(fo4::policy::is_official_master_plugin_name("DLCDummy10thAnniversary.esm"));
  EXPECT_FALSE(fo4::policy::is_official_master_plugin_name("ccBGSFO4001-PipBoy.esl"));
  EXPECT_TRUE(fo4::policy::is_creation_club_plugin_name("ccBGSFO4001-PipBoy.esl"));
  EXPECT_TRUE(fo4::policy::is_creation_club_plugin_name("CCOTMFO4001-Remnants.ESM"));
  EXPECT_TRUE(fo4::policy::is_official_plugin_name("ccBGSFO4001-PipBoy.esl"));
  EXPECT_FALSE(fo4::policy::is_official_plugin_name("MyMod.esp"));
  EXPECT_FALSE(fo4::policy::is_official_plugin_name("ccNotes.txt"));
  EXPECT_FALSE(fo4::policy::is_creation_club_plugin_name("Notes.txt"));
}
TEST(PolicyOfficial, EditionTablesAndPrevisBaseline) {
  const auto og_dlc = fo4::policy::official_dlc_plugins(fo4::policy::OfficialEdition::og_ng);
  const auto ae_dlc = fo4::policy::official_dlc_plugins(fo4::policy::OfficialEdition::ae);
  EXPECT_EQ(og_dlc.size(), 7u);
  EXPECT_EQ(ae_dlc.size(), 8u);
  EXPECT_EQ(ae_dlc.back(), "DLCDummy10thAnniversary.esm");
  const auto og_masters = fo4::policy::official_master_plugins(fo4::policy::OfficialEdition::og_ng);
  const auto ae_masters = fo4::policy::official_master_plugins(fo4::policy::OfficialEdition::ae);
  EXPECT_EQ(og_masters.size(), 8u);
  EXPECT_EQ(ae_masters.size(), 9u);
  EXPECT_EQ(og_masters.front(), fo4::policy::k_base_game_plugin);
  const auto previs = fo4::policy::official_previs_baseline_masters();
  EXPECT_EQ(previs.size(), 6u);
  EXPECT_EQ(previs.front(), "Fallout4.esm");
  EXPECT_EQ(previs.back(), "DLCNukaWorld.esm");
}
TEST(PolicyOfficial, OfficialArchiveClassificationMatchesBaseDlcAndCc) {
  EXPECT_TRUE(fo4::policy::is_official_archive_name("Fallout4 - Main.ba2"));
  EXPECT_TRUE(fo4::policy::is_official_archive_name("Fallout4 - Textures1.ba2"));
  EXPECT_TRUE(fo4::policy::is_official_archive_name("C:/Data/DLCRobot - Geometry.ba2"));
  EXPECT_TRUE(fo4::policy::is_official_archive_name("dlcworkshop03.ba2"));
  EXPECT_TRUE(fo4::policy::is_official_archive_name("DLCUltraHighResolution - Textures01.ba2"));
  EXPECT_TRUE(fo4::policy::is_creation_club_archive_name("ccBGSFO4044-HellfirePowerArmor - Main.ba2"));
  EXPECT_TRUE(fo4::policy::is_official_archive_name("ccBGSFO4044-HellfirePowerArmor - Main.ba2"));
  EXPECT_FALSE(fo4::policy::is_official_archive_name("MyMod - Main.ba2"));
  EXPECT_FALSE(fo4::policy::is_official_archive_name("Fallout4Custom.ba2"));
  EXPECT_FALSE(fo4::policy::is_official_archive_name("ccNotACcArchive.ba2"));
  EXPECT_FALSE(fo4::policy::is_official_archive_name("Fallout4 - Main.zip"));
}
TEST(PolicyOfficial, CApiMatchesCppPolicyAndHandlesNull) {
  EXPECT_EQ(radicle_policy_is_official_plugin_name(nullptr), 0);
  EXPECT_EQ(radicle_policy_is_official_master_plugin_name(nullptr), 0);
  EXPECT_EQ(radicle_policy_is_creation_club_plugin_name(nullptr), 0);
  EXPECT_EQ(radicle_policy_is_official_archive_name(nullptr), 0);
  EXPECT_EQ(radicle_policy_is_creation_club_archive_name(nullptr), 0);
  EXPECT_EQ(radicle_policy_is_official_plugin_name("Fallout4.esm"), 1);
  EXPECT_EQ(radicle_policy_is_official_master_plugin_name("DLCCoast.esm"), 1);
  EXPECT_EQ(radicle_policy_is_creation_club_plugin_name("ccBGSFO4001-PipBoy.esl"), 1);
  EXPECT_EQ(radicle_policy_is_official_plugin_name("CustomPatch.esp"), 0);
  EXPECT_EQ(radicle_policy_is_official_archive_name("Fallout4 - Meshes.ba2"), 1);
  EXPECT_EQ(radicle_policy_is_creation_club_archive_name("ccBGSFO4044-HellfirePowerArmor - Main.ba2"), 1);
  EXPECT_EQ(radicle_policy_is_official_archive_name("CustomPatch - Main.ba2"), 0);
  char** names = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_policy_official_master_plugins(1, &names, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 9u);
  EXPECT_EQ(std::string(names[0]), "Fallout4.esm");
  EXPECT_EQ(std::string(names[8]), "DLCDummy10thAnniversary.esm");
  radicle_free_string_array(names, count);
  char** stems = nullptr;
  size_t stem_count = 0;
  ASSERT_EQ(radicle_policy_official_archive_stems(0, &stems, &stem_count), RADICLE_STATUS_OK);
  ASSERT_EQ(stem_count, 8u);
  EXPECT_EQ(std::string(stems[0]), "fallout4");
  radicle_free_string_array(stems, stem_count);
}
}  // namespace
}  // namespace sec_test_policy_official
namespace sec_test_cursor {
TEST(Cursor, ReadsLittleEndianIntegers) {
  const std::vector<std::byte> data{
      std::byte{0x78}, std::byte{0x56}, std::byte{0x34}, std::byte{0x12},
      std::byte{0x54}, std::byte{0x45}, std::byte{0x53}, std::byte{0x34},
  };
  fo4::binary::Cursor cursor{data};
  EXPECT_EQ(cursor.read_u32(), 0x12345678u);
  EXPECT_EQ(cursor.read_signature().to_string(), "TES4");
}
TEST(Cursor, ThrowsOnTruncation) {
  const std::vector<std::byte> data{std::byte{0x01}};
  fo4::binary::Cursor cursor{data};
  EXPECT_THROW(cursor.read_u32(), fo4::parse_error);
}
TEST(CheckedReaders, ReadLittleEndianAtOffset) {
  const std::vector<std::byte> data{
      std::byte{0xFF}, std::byte{0x78}, std::byte{0x56}, std::byte{0x34}, std::byte{0x12},
      std::byte{0xFE}, std::byte{0xFF},
  };
  EXPECT_EQ(fo4::binary::checked::read_u32(data, 1), 0x12345678u);
  EXPECT_EQ(fo4::binary::checked::read_u16(data, 1), 0x5678u);
  EXPECT_EQ(fo4::binary::checked::read_i16(data, 5), -2);
  EXPECT_EQ(fo4::binary::checked::read_u16(data), 0x78FFu);
}
TEST(CheckedReaders, ShortBufferOrOffsetThrowsParseError) {
  const std::vector<std::byte> data(3, std::byte{0});
  EXPECT_THROW(fo4::binary::checked::read_u32(data), fo4::parse_error);
  EXPECT_THROW(fo4::binary::checked::read_u16(data, 2), fo4::parse_error);
  EXPECT_THROW(fo4::binary::checked::read_i32(data, 3), fo4::parse_error);
  EXPECT_THROW(fo4::binary::checked::read_f32(data, 4), fo4::parse_error);
  EXPECT_THROW(fo4::binary::checked::read_u16({}, 0), fo4::parse_error);
  EXPECT_NO_THROW(fo4::binary::checked::read_u16(data, 1));
}
TEST(CheckedReaders, ReadFloatAndSignedAtOffsetAndExactFit) {
  const std::vector<std::byte> data{
      std::byte{0xAA}, std::byte{0x00}, std::byte{0x00}, std::byte{0xC0}, std::byte{0x3F},
      std::byte{0xFE}, std::byte{0xFF}, std::byte{0xFF}, std::byte{0xFF},
  };
  EXPECT_EQ(fo4::binary::checked::read_f32(data, 1), 1.5f);
  EXPECT_EQ(fo4::binary::checked::read_i32(data, 5), -2);
  EXPECT_THROW(fo4::binary::checked::read_f32(data, 6), fo4::parse_error);
}
TEST(Signature, PacksLittleEndianFourCC) {
  const auto tes4 = fo4::Signature::from_string("TES4");
  EXPECT_EQ(tes4.to_string(), "TES4");
  EXPECT_EQ(tes4.packed(), 0x34534554u);
  EXPECT_EQ(fo4::Signature::from_bytes(0x34534554u).to_string(), "TES4");
}
}  // namespace sec_test_cursor
