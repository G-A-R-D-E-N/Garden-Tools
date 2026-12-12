#include "fo4/graph/text_search.hpp"
#include "fo4/papyrus/source_search.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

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
    int polls = 0;
    const auto found = fo4::papyrus::search_papyrus_sources(roots(), "needle", 10, [&polls] { return ++polls > 1; });
    EXPECT_TRUE(found.cancelled);
    EXPECT_EQ(found.hits.size(), 1u);
}

TEST_F(SourceSearch, MissingRootsAndEmptyTextAreHandled) {
    const std::vector<std::filesystem::path> missing{base_ / "nowhere"};
    EXPECT_TRUE(fo4::papyrus::search_papyrus_sources(missing, "x", 5).hits.empty());
    EXPECT_THROW(fo4::papyrus::search_papyrus_sources(roots(), "", 5), std::invalid_argument);
}
