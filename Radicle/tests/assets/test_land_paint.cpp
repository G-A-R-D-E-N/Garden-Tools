#include "fo4/environment/environment.hpp"
#include "fo4/environment/terrain.hpp"
#include "fo4/forms/land_edit.hpp"
#include "fo4/land/heightmap.hpp"
#include "fo4/land/layers.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "env_node_fixture.hpp"
#include "temp_data_dir.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace fo4::test::envnode;
using fo4::forms::LandEditStatus;
using fo4::forms::LandPaint;
using fo4::forms::LandPaintLayer;

std::vector<std::byte> layer_sub(std::uint32_t texture, std::uint8_t quadrant, std::uint16_t layer) {
  auto out = bytes_of({texture});
  out.push_back(std::byte{quadrant});
  out.push_back(std::byte{0});
  out.push_back(std::byte{static_cast<std::uint8_t>(layer)});
  out.push_back(std::byte{static_cast<std::uint8_t>(layer >> 8)});
  return out;
}

std::vector<std::byte> vtxt_one(std::uint16_t position, float opacity) {
  std::vector<std::byte> out{std::byte{static_cast<std::uint8_t>(position)}, std::byte{static_cast<std::uint8_t>(position >> 8)},
                             std::byte{0}, std::byte{0}};
  const auto value = floats({opacity});
  out.insert(out.end(), value.begin(), value.end());
  return out;
}

std::vector<std::byte> measured_vhgt(float offset) {
  fo4::land::LandHeightmap heightmap;
  heightmap.offset = offset;
  const auto bytes = fo4::land::encode_land_heightmap(heightmap);
  return std::vector<std::byte>(bytes.begin(), bytes.end());
}

std::vector<std::byte> land_base() {
  std::vector<Node> textures;
  for (std::uint32_t id = 0x810; id < 0x81A; ++id) {
    textures.push_back(rec("LTEX", id, {{"EDID", zstring("Tex" + std::to_string(id))}}));
  }
  std::vector<Sub> land{{"DATA", bytes_of({0x19})}, {"VHGT", measured_vhgt(10.0f)},
                        {"BTXT", layer_sub(0x810, 0, 0xFFFF)},
                        {"ATXT", layer_sub(0x811, 0, 0)}, {"VTXT", vtxt_one(4, 0.25f)},
                        {"BTXT", layer_sub(0x810, 1, 0xFFFF)}};
  for (std::uint16_t index = 0; index < 6; ++index) {
    land.push_back({"ATXT", layer_sub(static_cast<std::uint32_t>(0x811 + index), 1, index)});
    land.push_back({"VTXT", vtxt_one(static_cast<std::uint16_t>(index + 1), 0.5f)});
  }
  const auto with_land = rec("CELL", 0x806, {{"DATA", {std::byte{0x02}, std::byte{0}}}, {"XCLC", bytes_of({2, 3, 0})}});
  const auto without_land = rec("CELL", 0x807, {{"DATA", {std::byte{0x02}, std::byte{0}}}, {"XCLC", bytes_of({3, 3, 0})}});
  return make_plugin({}, {top("WRLD", {rec("WRLD", 0x800, {{"EDID", zstring("TestWorld")}}),
                                       grp(0x800, 1, {grp(0, 4, {grp(0, 5, {with_land,
                                                                            grp(0x806, 6, {grp(0x806, 9, {rec("LAND", 0x8806, land)})}),
                                                                            without_land})})})}),
                          top("LTEX", textures)});
}

LandPaintLayer base_layer(std::uint8_t quadrant, const char* texture) {
  LandPaintLayer layer;
  layer.texture = fo4::FormKey::parse(texture);
  layer.quadrant = quadrant;
  layer.base = true;
  return layer;
}

LandPaintLayer alpha_layer(std::uint8_t quadrant, const char* texture, std::uint16_t order, std::size_t cell, float value) {
  LandPaintLayer layer;
  layer.texture = fo4::FormKey::parse(texture);
  layer.quadrant = quadrant;
  layer.layer = order;
  layer.alpha.assign(fo4::forms::k_land_alpha_cells, 0.0f);
  layer.alpha[cell] = value;
  return layer;
}

const fo4::Record* land_of(const fo4::Plugin& plugin) {
  const fo4::Record* found = nullptr;
  const auto visit = [&](const auto& self, const fo4::Group& group) -> void {
    for (const auto& child : group.children) {
      if (const auto* record = std::get_if<fo4::Record>(&child)) {
        if (record->header.signature == fo4::Signature::from_string("LAND")) found = record;
      } else {
        self(self, std::get<fo4::Group>(child));
      }
    }
  };
  for (const auto& group : plugin.groups) visit(visit, group);
  return found;
}

std::vector<std::string> names(const fo4::Record& record) {
  std::vector<std::string> out;
  for (const auto& sub : record.subrecords) out.emplace_back(sub.signature.view());
  return out;
}

const fo4::Subrecord* sub_of(const fo4::Record& record, const char* signature, std::size_t nth = 0) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature == fo4::Signature::from_string(signature) && nth-- == 0) return &sub;
  }
  return nullptr;
}

std::uint32_t u32_at(const fo4::Subrecord& sub, std::size_t at) {
  std::uint32_t value = 0;
  std::memcpy(&value, sub.data.data() + at, sizeof(value));
  return value;
}

}  // namespace

class LandPaintTest : public ::testing::Test {
protected:
  void SetUp() override {
    dir_.write("Base.esm", land_base(), 0);
    dir_.write("Patch.esp", make_plugin({"Base.esm"}, {}), 1);
    paths_ = {dir_.path() / "Base.esm", dir_.path() / "Patch.esp"};
  }

  fo4::Plugin empty_patch() { return fo4::read_plugin(make_plugin({"Base.esm"}, {}), "Edit.esp"); }

  fo4::test::TempDataDir dir_;
  std::vector<std::filesystem::path> paths_;
  const fo4::FormKey cell_ = fo4::FormKey::parse("000806:Base.esm");
};

TEST_F(LandPaintTest, ColoursAndLayersRewriteOnlyTheirSubrecordsAndRoundTrip) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = empty_patch();
  LandPaint paint;
  paint.colors = std::vector<std::byte>(fo4::land::k_land_color_size, std::byte{0x80});
  paint.layers = std::vector<LandPaintLayer>{
      base_layer(0, "000812:Base.esm"),
      alpha_layer(0, "000813:Base.esm", 5, 7, 0.5f),
      alpha_layer(0, "000814:Base.esm", 9, 9, 1.0f),
      alpha_layer(0, "000815:Base.esm", 11, 3, 0.0f),
      base_layer(3, "000816:Base.esm"),
  };
  const auto result = fo4::forms::edit_land_paint(patch, env, cell_, paint);
  ASSERT_EQ(result.status, LandEditStatus::edited);
  EXPECT_EQ(result.copied_from, "Base.esm");

  const auto* land = land_of(patch);
  ASSERT_NE(land, nullptr);
  EXPECT_EQ(names(*land), (std::vector<std::string>{"DATA", "VHGT", "VCLR", "BTXT", "BTXT", "ATXT", "VTXT", "ATXT", "VTXT"}));
  EXPECT_EQ(sub_of(*land, "VHGT")->data, measured_vhgt(10.0f));
  EXPECT_EQ(u32_at(*sub_of(*land, "DATA"), 0), 0x19u | 0x2u | 0x4u);
  EXPECT_EQ(sub_of(*land, "VCLR")->data.size(), fo4::land::k_land_color_size);
  EXPECT_EQ(sub_of(*land, "BTXT", 0)->data[6], std::byte{0xFF});
  EXPECT_EQ(sub_of(*land, "BTXT", 0)->data[7], std::byte{0xFF});
  EXPECT_EQ(sub_of(*land, "ATXT", 0)->data[6], std::byte{0});
  EXPECT_EQ(sub_of(*land, "ATXT", 1)->data[6], std::byte{1});

  dir_.write("Readback.esp", fo4::write_plugin(patch), 2);
  const std::vector<std::filesystem::path> order{paths_[0], paths_[1], dir_.path() / "Readback.esp"};
  const auto reread = fo4::env::Environment::load(order);
  const auto* winner = reread.cell_landscape(cell_);
  ASSERT_NE(winner, nullptr);
  const auto layers = fo4::env::decode_land_layers(fo4::env::decode_landscape(reread, *winner));
  ASSERT_EQ(layers.size(), 4u);
  EXPECT_TRUE(layers[0].base);
  EXPECT_EQ(layers[0].texture->to_string(), "000812:Base.esm");
  EXPECT_EQ(layers[1].quadrant, 3);
  EXPECT_FALSE(layers[2].base);
  EXPECT_EQ(layers[2].texture->to_string(), "000813:Base.esm");
  ASSERT_TRUE(layers[2].alpha.has_value());
  EXPECT_FLOAT_EQ((*layers[2].alpha)[7], 0.5f);
  EXPECT_EQ(layers[3].layer, 1);
}

TEST_F(LandPaintTest, NullTextureLayersAreKeptAsFormIdZero) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = empty_patch();
  LandPaint paint;
  LandPaintLayer null_base = base_layer(0, "000812:Base.esm");
  null_base.texture = fo4::FormKey{};
  LandPaintLayer null_alpha = alpha_layer(0, "000813:Base.esm", 0, 7, 0.5f);
  null_alpha.texture = fo4::FormKey{};
  // Regression: a layer read back with no alpha (nullopt -> empty) must not refuse the whole stroke.
  LandPaintLayer no_alpha = alpha_layer(2, "000813:Base.esm", 0, 0, 0.0f);
  no_alpha.alpha.clear();
  paint.layers = std::vector<LandPaintLayer>{null_base, null_alpha, base_layer(1, "000814:Base.esm"), no_alpha};
  ASSERT_EQ(fo4::forms::edit_land_paint(patch, env, cell_, paint).status, LandEditStatus::edited);
  const auto* land = land_of(patch);
  ASSERT_NE(land, nullptr);
  EXPECT_EQ(names(*land), (std::vector<std::string>{"DATA", "VHGT", "BTXT", "BTXT", "ATXT", "VTXT"}));
  EXPECT_EQ(u32_at(*sub_of(*land, "BTXT", 0), 0), 0u);
  EXPECT_EQ(u32_at(*sub_of(*land, "ATXT", 0), 0), 0u);
}

TEST_F(LandPaintTest, ColourOnlyEditKeepsTheTextureSubrecordsByteIdentical) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = empty_patch();
  LandPaint paint;
  paint.colors = std::vector<std::byte>(fo4::land::k_land_color_size, std::byte{0x10});
  ASSERT_EQ(fo4::forms::edit_land_paint(patch, env, cell_, paint).status, LandEditStatus::edited);
  const auto* land = land_of(patch);
  ASSERT_NE(land, nullptr);
  EXPECT_EQ(names(*land).size(), 19u);
  EXPECT_EQ(names(*land)[2], "VCLR");
  EXPECT_EQ(u32_at(*sub_of(*land, "DATA"), 0), 0x19u | 0x2u);
  EXPECT_EQ(sub_of(*land, "VTXT")->data, vtxt_one(4, 0.25f));
}

TEST_F(LandPaintTest, SixTextureLimitBlocksGrowthButNeverExistingData) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = empty_patch();
  const auto edit = [&](std::vector<LandPaintLayer> layers) {
    LandPaint paint;
    paint.layers = std::move(layers);
    return fo4::forms::edit_land_paint(patch, env, cell_, paint).status;
  };

  std::vector<LandPaintLayer> seven{base_layer(2, "000810:Base.esm")};
  for (std::uint32_t id = 0; id < 6; ++id) {
    const std::string key = "00081" + std::to_string(id + 1) + ":Base.esm";
    seven.push_back(alpha_layer(2, key.c_str(), static_cast<std::uint16_t>(id), id + 1, 1.0f));
  }
  EXPECT_EQ(edit(seven), LandEditStatus::texture_limit);
  EXPECT_EQ(land_of(patch), nullptr);

  std::vector<LandPaintLayer> six(seven.begin(), seven.end() - 1);
  EXPECT_EQ(edit(six), LandEditStatus::edited);

  std::vector<LandPaintLayer> keep_over_limit{base_layer(1, "000810:Base.esm")};
  for (std::uint32_t id = 0; id < 6; ++id) {
    const std::string key = "00081" + std::to_string(id + 1) + ":Base.esm";
    keep_over_limit.push_back(alpha_layer(1, key.c_str(), static_cast<std::uint16_t>(id), id + 1, 0.75f));
  }
  EXPECT_EQ(edit(keep_over_limit), LandEditStatus::edited);

  auto eight = keep_over_limit;
  eight.push_back(alpha_layer(1, "000817:Base.esm", 6, 20, 1.0f));
  EXPECT_EQ(edit(eight), LandEditStatus::texture_limit);
}

TEST_F(LandPaintTest, RefusalsLeaveThePatchUnchanged) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = empty_patch();
  const auto before = fo4::write_plugin(patch);
  const auto status = [&](const fo4::FormKey& cell, LandPaint paint) {
    return fo4::forms::edit_land_paint(patch, env, cell, paint).status;
  };

  EXPECT_EQ(status(cell_, LandPaint{}), LandEditStatus::invalid_value);
  LandPaint short_colours;
  short_colours.colors = std::vector<std::byte>(10);
  EXPECT_EQ(status(cell_, short_colours), LandEditStatus::invalid_value);

  LandPaint not_a_texture;
  not_a_texture.layers = std::vector<LandPaintLayer>{base_layer(0, "000800:Base.esm")};
  EXPECT_EQ(status(cell_, not_a_texture), LandEditStatus::texture_invalid);

  LandPaint two_bases;
  two_bases.layers = std::vector<LandPaintLayer>{base_layer(0, "000810:Base.esm"), base_layer(0, "000811:Base.esm")};
  EXPECT_EQ(status(cell_, two_bases), LandEditStatus::invalid_value);

  LandPaint bad_alpha;
  bad_alpha.layers = std::vector<LandPaintLayer>{alpha_layer(0, "000811:Base.esm", 0, 1, 2.0f)};
  EXPECT_EQ(status(cell_, bad_alpha), LandEditStatus::invalid_value);

  LandPaint ok;
  ok.colors = std::vector<std::byte>(fo4::land::k_land_color_size);
  EXPECT_EQ(status(fo4::FormKey::parse("000999:Base.esm"), ok), LandEditStatus::cell_missing);
  EXPECT_EQ(status(fo4::FormKey::parse("000807:Base.esm"), ok), LandEditStatus::land_missing);
  EXPECT_TRUE(fo4::write_plugin(patch) == before);
}
