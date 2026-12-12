#include "fo4/nif/havok/havok_names.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <stdexcept>
#include <vector>

TEST(HavokNames, MaterialCrcMatchesTheGameValuesCaseInsensitively) {
  EXPECT_EQ(fo4::nif::havok_material_crc("MaterialWoodCrate"), 341181474U);
  EXPECT_EQ(fo4::nif::havok_material_crc("metal"), 0x064003D4U);
  EXPECT_EQ(fo4::nif::havok_material_crc("Metal"), 0x064003D4U);
}

TEST(HavokNames, LayerTableStoresEachNameAtItsIndex) {
  const std::vector<fo4::nif::HavokLayerRow> rows{{1, "L_STATIC"}, {0, "L_UNIDENTIFIED"}, {2, "L_ANIMSTATIC"}};
  const auto names = fo4::nif::build_havok_layer_names(rows);
  ASSERT_EQ(names.size(), 3U);
  EXPECT_EQ(names[0], "L_UNIDENTIFIED");
  EXPECT_EQ(names[1], "L_STATIC");
  EXPECT_EQ(names[2], "L_ANIMSTATIC");
}

TEST(HavokNames, LayerTableRejectsAGapOrADuplicateIndex) {
  const std::vector<fo4::nif::HavokLayerRow> gap{{0, "a"}, {2, "b"}};
  const std::vector<fo4::nif::HavokLayerRow> duplicate{{0, "a"}, {0, "b"}};
  EXPECT_THROW(fo4::nif::build_havok_layer_names(gap), std::invalid_argument);
  EXPECT_THROW(fo4::nif::build_havok_layer_names(duplicate), std::invalid_argument);
}

TEST(HavokNames, LayerTableRejectsMoreThan256Layers) {
  std::vector<fo4::nif::HavokLayerRow> rows;
  for (std::uint32_t i = 0; i < 257; ++i) rows.push_back({i, "layer"});
  EXPECT_THROW(fo4::nif::build_havok_layer_names(rows), std::invalid_argument);
}
