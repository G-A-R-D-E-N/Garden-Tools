#include "fo4/environment/cell_view.hpp"

#include <gtest/gtest.h>

#include <array>
#include <optional>
#include <string_view>
#include <utility>

namespace {

using fo4::env::CellSearchFields;
using fo4::env::CellSearchRank;
using fo4::env::parse_cell_search;
using fo4::env::rank_cell_search;

constexpr std::array<std::string_view, 3> k_context{"Commonwealth", "SanctuaryHillsLocation", "Fallout4.esm"};

CellSearchFields sanctuary() {
  return CellSearchFields{
      .editor_id = "SanctuaryHillsExt01",
      .name = "Sanctuary Hills",
      .form_key = "01F2A6:Fallout4.esm",
      .local_form_id = 0x01F2A6u,
      .grid = std::pair{-19, 22},
      .context = k_context,
  };
}

std::optional<CellSearchRank> rank(std::string_view text, const CellSearchFields& fields = sanctuary()) {
  return rank_cell_search(parse_cell_search(text), fields);
}

TEST(CellSearch, RanksAnExactEditorIdAboveAPrefixAndAPrefixAboveAWordMatch) {
  EXPECT_EQ(rank("sanctuaryhillsext01"), CellSearchRank::exact);
  EXPECT_EQ(rank("Sanctuary"), CellSearchRank::editor_id_prefix);
  EXPECT_EQ(rank("hills ext"), CellSearchRank::word_starts);
  EXPECT_EQ(rank("tuary"), CellSearchRank::title_contains);
}

TEST(CellSearch, MatchesTheNameWhenTheEditorIdDoesNotStartWithTheQuery) {
  auto fields = sanctuary();
  fields.editor_id = "Wilderness";
  EXPECT_EQ(rank("sanctuary h", fields), CellSearchRank::name_prefix);
}

TEST(CellSearch, NeedsEveryWordAndFallsBackToWorldspaceLocationAndPlugin) {
  EXPECT_EQ(rank("sanctuary commonwealth"), CellSearchRank::any_field);
  EXPECT_EQ(rank("fallout4"), CellSearchRank::any_field);
  EXPECT_EQ(rank("sanctuary diamond"), std::nullopt);
}

TEST(CellSearch, MatchesGridCoordinatesWrittenWithACommaOrASpace) {
  EXPECT_EQ(rank("-19,22"), CellSearchRank::exact);
  EXPECT_EQ(rank("-19, 22"), CellSearchRank::exact);
  EXPECT_EQ(rank("-19 22"), CellSearchRank::exact);
  EXPECT_EQ(rank("19,22"), std::nullopt);
  auto interior = sanctuary();
  interior.grid.reset();
  EXPECT_EQ(rank("-19,22", interior), std::nullopt);
}

TEST(CellSearch, MatchesAFormIdWithOrWithoutTheLoadOrderByte) {
  EXPECT_EQ(rank("1F2A6"), CellSearchRank::exact);
  EXPECT_EQ(rank("0001f2a6"), CellSearchRank::exact);
  EXPECT_EQ(rank("0x1F2A6"), CellSearchRank::exact);
  EXPECT_EQ(rank("01F2A6:Fallout4.esm"), CellSearchRank::any_field);
  EXPECT_EQ(rank("1F2A7"), std::nullopt);
}

TEST(CellSearch, MatchesALightPluginFormIdByItsLowTwelveBits) {
  auto fields = sanctuary();
  fields.local_form_id = 0x000812u;
  EXPECT_EQ(rank("FE012812", fields), CellSearchRank::exact);
  EXPECT_EQ(rank("FE012813", fields), std::nullopt);
}

TEST(CellSearch, TreatsShortOrDigitFreeHexWordsAsText) {
  auto fields = sanctuary();
  fields.local_form_id = 0x00CAFEu;
  EXPECT_EQ(rank("cafe", fields), std::nullopt);
  fields.local_form_id = 0x00000Au;
  EXPECT_EQ(rank("a", fields), CellSearchRank::title_contains);
}

TEST(CellSearch, MatchesEveryCellForAnEmptyQuery) {
  EXPECT_EQ(rank("   "), CellSearchRank::any_field);
  EXPECT_TRUE(parse_cell_search("  ").tokens.empty());
}

}  // namespace
