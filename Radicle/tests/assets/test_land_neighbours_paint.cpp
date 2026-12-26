#include "../../src/forms/cell/land_normals.hpp"
#include "env_node_fixture.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/terrain.hpp"
#include "fo4/forms/land_edit.hpp"
#include "fo4/land/heightmap.hpp"
#include "fo4/land/layers.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "temp_data_dir.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace test_land_neighbours_suite {

namespace {

namespace land = fo4::land;
constexpr std::size_t k_side = land::k_heightmap_side;
constexpr float k_base = 80.0f;

using Heights = std::vector<float>;

struct CellSpec {
  std::uint32_t id;
  std::uint32_t x;
  std::uint32_t y;
  Heights heights;
  std::vector<std::byte> vnml;
};

Heights terrain(float (*units)(std::size_t, std::size_t)) {
  Heights heights(land::k_heightmap_vertices);
  for (std::size_t row = 0; row < k_side; ++row) {
    for (std::size_t column = 0; column < k_side; ++column) {
      heights[row * k_side + column] = k_base + 8.0f * units(row, column);
    }
  }
  return heights;
}

Heights flat() { return Heights(land::k_heightmap_vertices, k_base); }

std::vector<std::byte> vhgt_of(const Heights& heights) {
  const auto map = land::make_land_heightmap(heights, 10.0f);
  EXPECT_TRUE(map.has_value());
  const auto bytes = land::encode_land_heightmap(*map);
  return std::vector<std::byte>(bytes.begin(), bytes.end());
}

std::vector<std::byte> stale_vnml(std::uint8_t seed) {
  std::vector<std::byte> vnml(land::k_normals_size);
  for (std::size_t index = 0; index < vnml.size(); ++index) {
    vnml[index] = static_cast<std::byte>((index * 7 + seed) % 251);
  }
  return vnml;
}

std::vector<std::byte> vclr_of(std::uint8_t seed) {
  std::vector<std::byte> vclr(land::k_normals_size);
  for (std::size_t index = 0; index < vclr.size(); ++index) {
    vclr[index] = static_cast<std::byte>((index * 11 + seed) % 241);
  }
  return vclr;
}

std::uint32_t land_id(std::uint32_t cell) { return cell + 0x8000; }

struct World {
  fo4::test::TempDataDir dir;
  std::optional<fo4::env::Environment> env;
  explicit World(const std::vector<CellSpec>& cells, std::uint32_t short_data_cell = 0) {
    using namespace fo4::test::envnode;
    std::vector<Node> block;
    for (const auto& cell : cells) {
      block.push_back(rec("CELL", cell.id, {{"DATA", {std::byte{0x02}, std::byte{0}}}, {"XCLC", bytes_of({cell.x, cell.y, 0})}}));
      block.push_back(grp(cell.id, 6, {grp(cell.id, 9, {rec("LAND", land_id(cell.id),
                                                          {{"DATA", cell.id == short_data_cell ? std::vector<std::byte>(2) : bytes_of({0x0D})},
                                                           {"VNML", cell.vnml},
                                                           {"VHGT", vhgt_of(cell.heights)},
                                                           {"VCLR", vclr_of(static_cast<std::uint8_t>(cell.id))}})})}));
    }
    dir.write("Base.esm",
              make_plugin({}, {top("WRLD", {rec("WRLD", 0x800, {{"EDID", zstring("TestWorld")}}),
                                            grp(0x800, 1, {grp(0, 4, {grp(0, 5, std::move(block))})})})}),
              0);
    env.emplace(fo4::env::Environment::load(std::vector<std::filesystem::path>{dir.path() / "Base.esm"}));
  }
};

fo4::Plugin new_patch() {
  return fo4::read_plugin(fo4::test::envnode::make_plugin({}, {}), "Edit.esp");
}

fo4::FormKey cell_key(std::uint32_t id) {
  char text[32];
  std::snprintf(text, sizeof(text), "%06X:Base.esm", id);
  return fo4::FormKey::parse(text);
}

const fo4::Record* land_of(const fo4::Plugin& patch, std::uint32_t cell) {
  return fo4::find_record(patch, cell_key(land_id(cell)));
}

const fo4::Subrecord* sub_of(const fo4::Record& record, std::string_view name) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature.to_string() == name) return &sub;
  }
  return nullptr;
}

std::array<int, 3> stored_normal(const fo4::Record& record, std::size_t row, std::size_t column) {
  const auto& data = sub_of(record, "VNML")->data;
  const auto base = (row * k_side + column) * 3;
  return {static_cast<std::int8_t>(std::to_integer<std::uint8_t>(data[base])),
          static_cast<std::int8_t>(std::to_integer<std::uint8_t>(data[base + 1])),
          static_cast<std::int8_t>(std::to_integer<std::uint8_t>(data[base + 2]))};
}

std::array<int, 3> shipped_normal(const std::vector<std::byte>& data, std::size_t row, std::size_t column) {
  const auto base = (row * k_side + column) * 3;
  return {static_cast<std::int8_t>(std::to_integer<std::uint8_t>(data[base])),
          static_cast<std::int8_t>(std::to_integer<std::uint8_t>(data[base + 1])),
          static_cast<std::int8_t>(std::to_integer<std::uint8_t>(data[base + 2]))};
}

Heights stored_heights(const fo4::Record& record) {
  const auto heights = land::land_heights(land::decode_land_heightmap(sub_of(record, "VHGT")->data));
  return Heights(heights.begin(), heights.end());
}

using Field = std::function<double(long, long)>;

std::array<int, 3> reference_normal(const Field& height, long row, long column) {
  using Corner = std::array<long, 2>;
  static const std::array<std::array<Corner, 3>, 2> even = {{{{{1, 1}, {1, 0}, {0, 0}}}, {{{0, 0}, {0, 1}, {1, 1}}}}};
  static const std::array<std::array<Corner, 3>, 2> odd = {{{{{1, 0}, {0, 0}, {0, 1}}}, {{{0, 1}, {1, 1}, {1, 0}}}}};
  double sum[3] = {0.0, 0.0, 0.0};
  for (long quad_row = row - 1; quad_row <= row; ++quad_row) {
    for (long quad_column = column - 1; quad_column <= column; ++quad_column) {
      for (const auto& triangle : ((quad_row ^ quad_column) & 1) != 0 ? odd : even) {
        bool uses_vertex = false;
        double p[3][3];
        for (std::size_t k = 0; k < 3; ++k) {
          uses_vertex = uses_vertex || (quad_row + triangle[k][0] == row && quad_column + triangle[k][1] == column);
          p[k][0] = 128.0 * static_cast<double>(triangle[k][1]);
          p[k][1] = 128.0 * static_cast<double>(triangle[k][0]);
          p[k][2] = height(quad_row + triangle[k][0], quad_column + triangle[k][1]);
        }
        if (!uses_vertex) continue;
        double d1[3], d2[3];
        for (std::size_t axis = 0; axis < 3; ++axis) {
          d1[axis] = p[1][axis] - p[0][axis];
          d2[axis] = p[2][axis] - p[1][axis];
        }
        const double face[3] = {d1[1] * d2[2] - d1[2] * d2[1], d1[2] * d2[0] - d1[0] * d2[2], d1[0] * d2[1] - d1[1] * d2[0]};
        const double length = std::sqrt(face[0] * face[0] + face[1] * face[1] + face[2] * face[2]);
        for (std::size_t axis = 0; axis < 3; ++axis) sum[axis] += face[axis] / length;
      }
    }
  }
  const double length = std::sqrt(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]);
  return {static_cast<int>(std::trunc(sum[0] / length * 127.0)), static_cast<int>(std::trunc(sum[1] / length * 127.0)),
          static_cast<int>(std::trunc(sum[2] / length * 127.0))};
}

bool within_one_byte(const std::array<int, 3>& stored, const std::array<int, 3>& expected) {
  return std::abs(stored[0] - expected[0]) <= 1 && std::abs(stored[1] - expected[1]) <= 1 && std::abs(stored[2] - expected[2]) <= 1;
}

float at(const Heights& heights, long row, long column) {
  return heights[static_cast<std::size_t>(row) * k_side + static_cast<std::size_t>(column)];
}

float rough_units(std::size_t row, std::size_t column) {
  return static_cast<float>((row * 3 + column * 5) % 7);
}

float rougher_units(std::size_t row, std::size_t column) {
  return static_cast<float>((row * 2 + column * 3) % 5);
}

Heights raised(const Heights& heights, float (*extra)(std::size_t, std::size_t)) {
  Heights out = heights;
  for (std::size_t row = 0; row < k_side; ++row) {
    for (std::size_t column = 0; column < k_side; ++column) out[row * k_side + column] += 8.0f * extra(row, column);
  }
  return out;
}

float wave_units(std::size_t row, std::size_t column) {
  return static_cast<float>((row + 2 * column) % 3 + 1);
}

std::vector<std::byte> bytes_in(const fo4::Record& record, std::string_view name) {
  return sub_of(record, name)->data;
}

}

TEST(LandNeighbours, AnEastNeighbourGainsTheSharedColumnHeightsAndTheNormalsThatReadThem) {
  const auto a_heights = terrain(rough_units);
  auto b_heights = terrain(rougher_units);
  for (std::size_t row = 0; row < k_side; ++row) b_heights[row * k_side] = a_heights[row * k_side + 32];
  const auto b_vnml = stale_vnml(3);
  World world({{0x806, 2, 3, a_heights, stale_vnml(5)}, {0x807, 3, 3, b_heights, b_vnml}});
  auto patch = new_patch();
  const auto edited = raised(a_heights, wave_units);

  const auto result = fo4::forms::edit_land_heights(patch, *world.env, cell_key(0x806), edited);
  ASSERT_EQ(result.status, fo4::forms::LandEditStatus::edited);
  EXPECT_EQ(result.neighbours_updated, 1u);
  EXPECT_EQ(result.neighbours_skipped, 7u);

  const auto* a = land_of(patch, 0x806);
  const auto* b = land_of(patch, 0x807);
  ASSERT_NE(a, nullptr);
  ASSERT_NE(b, nullptr);
  const auto b_after = stored_heights(*b);
  for (std::size_t row = 0; row < k_side; ++row) {
    for (std::size_t column = 0; column < k_side; ++column) {
      const float expected = column == 0 ? edited[row * k_side + 32] : b_heights[row * k_side + column];
      EXPECT_EQ(b_after[row * k_side + column], expected) << row << "," << column;
    }
  }

  const Field field = [&](long row, long column) -> double {
    return column <= 32 ? at(edited, row, column) : at(b_after, row, column - 32);
  };
  for (std::size_t row = 1; row + 1 < k_side; ++row) {
    for (std::size_t column = 0; column < 2; ++column) {
      EXPECT_TRUE(within_one_byte(stored_normal(*b, row, column), reference_normal(field, static_cast<long>(row), static_cast<long>(32 + column))))
          << row << "," << column;
    }
    EXPECT_EQ(stored_normal(*b, row, 0), stored_normal(*a, row, 32)) << row;
  }
  for (std::size_t row = 0; row < k_side; ++row) {
    for (std::size_t column = 2; column < k_side; ++column) {
      EXPECT_EQ(stored_normal(*b, row, column), shipped_normal(b_vnml, row, column)) << row << "," << column;
    }
  }
  EXPECT_NE(stored_normal(*b, 10, 0), shipped_normal(b_vnml, 10, 0));
  EXPECT_EQ(bytes_in(*b, "DATA"), fo4::test::envnode::bytes_of({0x0D}));
  EXPECT_EQ(bytes_in(*b, "VCLR"), vclr_of(0x07));
  ASSERT_EQ(b->subrecords.size(), 4u);
  EXPECT_EQ(b->subrecords[0].signature.to_string(), "DATA");
  EXPECT_EQ(b->subrecords[1].signature.to_string(), "VNML");
  EXPECT_EQ(b->subrecords[2].signature.to_string(), "VHGT");
  EXPECT_EQ(b->subrecords[3].signature.to_string(), "VCLR");
}

TEST(LandNeighbours, ADiagonalNeighbourGainsOnlyTheSharedCornerVertex) {
  const auto a_heights = flat();
  const auto ne_heights = flat();
  const auto ne_vnml = stale_vnml(9);
  World world({{0x806, 2, 3, a_heights, stale_vnml(5)}, {0x808, 3, 4, ne_heights, ne_vnml}});
  auto patch = new_patch();
  auto edited = a_heights;
  edited[32 * k_side + 32] += 16.0f;

  const auto result = fo4::forms::edit_land_heights(patch, *world.env, cell_key(0x806), edited);
  ASSERT_EQ(result.status, fo4::forms::LandEditStatus::edited);
  EXPECT_EQ(result.neighbours_updated, 1u);
  EXPECT_EQ(result.neighbours_skipped, 2u);

  const auto* ne = land_of(patch, 0x808);
  ASSERT_NE(ne, nullptr);
  const auto heights = stored_heights(*ne);
  for (std::size_t index = 0; index < heights.size(); ++index) {
    EXPECT_EQ(heights[index], index == 0 ? k_base + 16.0f : k_base) << index;
  }
  auto ne_after = ne_heights;
  ne_after[0] = k_base + 16.0f;
  land::HeightGrid edited_grid{};
  std::copy(edited.begin(), edited.end(), edited_grid.begin());
  land::BorderHeights corner_pad;
  corner_pad.south_west = &edited_grid;
  const auto expected = land::compute_land_normals(ne_after, corner_pad);
  for (std::size_t row = 0; row < k_side; ++row) {
    for (std::size_t column = 0; column < k_side; ++column) {
      const auto base = (row * k_side + column) * 3;
      const bool near_corner = row < 2 && column < 2;
      for (std::size_t axis = 0; axis < 3; ++axis) {
        const int stored = stored_normal(*ne, row, column)[axis];
        EXPECT_EQ(stored, near_corner ? static_cast<int>(expected[base + axis]) : shipped_normal(ne_vnml, row, column)[axis])
            << row << "," << column;
      }
    }
  }
  EXPECT_NE(stored_normal(*ne, 0, 0), shipped_normal(ne_vnml, 0, 0));
}

TEST(LandNeighbours, TheEditedCellsCornerNormalReadsTheDiagonalNeighbourLand) {
  auto ne_heights = flat();
  ne_heights[k_side + 1] += 480.0f;
  World world({{0x806, 2, 3, flat(), stale_vnml(5)}, {0x808, 3, 4, ne_heights, stale_vnml(9)}});
  auto patch = new_patch();
  auto edited = flat();
  edited[31 * k_side + 31] += 16.0f;

  ASSERT_EQ(fo4::forms::edit_land_heights(patch, *world.env, cell_key(0x806), edited).status, fo4::forms::LandEditStatus::edited);

  land::HeightGrid ne_grid{};
  std::copy(ne_heights.begin(), ne_heights.end(), ne_grid.begin());
  land::BorderHeights corner_pad;
  corner_pad.north_east = &ne_grid;
  const auto with_corner = land::compute_land_normals(edited, corner_pad);
  const auto without_corner = land::compute_land_normals(edited);
  const auto base = (32 * k_side + 32) * 3;
  ASSERT_TRUE(!std::equal(with_corner.begin() + base, with_corner.begin() + base + 3, without_corner.begin() + base));
  const auto stored = stored_normal(*land_of(patch, 0x806), 32, 32);
  for (std::size_t axis = 0; axis < 3; ++axis) EXPECT_EQ(stored[axis], static_cast<int>(with_corner[base + axis])) << axis;
}

TEST(LandNeighbours, NoNeighbourMeansNothingExtraIsCopied) {
  World world({{0x806, 2, 3, flat(), stale_vnml(5)}, {0x807, 5, 3, flat(), stale_vnml(3)}});
  auto patch = new_patch();

  const auto result = fo4::forms::edit_land_heights(patch, *world.env, cell_key(0x806), terrain(rough_units));
  ASSERT_EQ(result.status, fo4::forms::LandEditStatus::edited);
  EXPECT_EQ(result.neighbours_updated, 0u);
  EXPECT_NE(land_of(patch, 0x806), nullptr);
  EXPECT_EQ(land_of(patch, 0x807), nullptr);
  EXPECT_EQ(fo4::find_record(patch, cell_key(0x807)), nullptr);
}

TEST(LandNeighbours, AnUnchangedEditTouchesNoNeighbour) {
  const auto a_heights = terrain(rough_units);
  World world({{0x806, 2, 3, a_heights, stale_vnml(5)}, {0x807, 3, 3, terrain(rougher_units), stale_vnml(3)}});
  auto patch = new_patch();

  const auto result = fo4::forms::edit_land_heights(patch, *world.env, cell_key(0x806), a_heights);
  ASSERT_EQ(result.status, fo4::forms::LandEditStatus::edited);
  EXPECT_EQ(result.neighbours_updated, 0u);
  EXPECT_EQ(result.neighbours_skipped, 0u);
  EXPECT_EQ(land_of(patch, 0x807), nullptr);
}

TEST(LandNeighbours, WestNorthAndSouthNeighboursAgreeWithTheCombinedHeightField) {
  const auto a_heights = terrain(rough_units);
  auto west = terrain(rougher_units);
  auto north = terrain(rougher_units);
  auto south = terrain(rougher_units);
  for (std::size_t index = 0; index < k_side; ++index) {
    west[index * k_side + 32] = a_heights[index * k_side];
    north[index] = a_heights[32 * k_side + index];
    south[32 * k_side + index] = a_heights[index];
  }
  std::vector<std::byte> straight_up(land::k_normals_size);
  for (std::size_t index = 2; index < straight_up.size(); index += 3) straight_up[index] = std::byte{127};
  World world({{0x806, 2, 3, a_heights, stale_vnml(5)},
               {0x807, 1, 3, west, straight_up},
               {0x808, 2, 4, north, straight_up},
               {0x809, 2, 2, south, straight_up}});
  auto patch = new_patch();
  const auto edited = raised(a_heights, wave_units);

  const auto result = fo4::forms::edit_land_heights(patch, *world.env, cell_key(0x806), edited);
  ASSERT_EQ(result.status, fo4::forms::LandEditStatus::edited);
  EXPECT_EQ(result.neighbours_updated, 3u);

  const auto* a = land_of(patch, 0x806);
  const auto* w = land_of(patch, 0x807);
  const auto* n = land_of(patch, 0x808);
  const auto* s = land_of(patch, 0x809);
  ASSERT_NE(a, nullptr);
  ASSERT_NE(w, nullptr);
  ASSERT_NE(n, nullptr);
  ASSERT_NE(s, nullptr);
  const auto w_h = stored_heights(*w);
  const auto n_h = stored_heights(*n);
  const auto s_h = stored_heights(*s);
  for (std::size_t index = 0; index < k_side; ++index) {
    EXPECT_EQ(w_h[index * k_side + 32], edited[index * k_side]) << index;
    EXPECT_EQ(n_h[index], edited[32 * k_side + index]) << index;
    EXPECT_EQ(s_h[32 * k_side + index], edited[index]) << index;
  }

  const Field horizontal = [&](long row, long column) -> double {
    return column <= 32 ? at(w_h, row, column) : at(edited, row, column - 32);
  };
  const Field up_field = [&](long row, long column) -> double {
    return row <= 32 ? at(edited, row, column) : at(n_h, row - 32, column);
  };
  const Field down_field = [&](long row, long column) -> double {
    return row <= 32 ? at(s_h, row, column) : at(edited, row - 32, column);
  };
  for (std::size_t line = 1; line + 1 < k_side; ++line) {
    for (const std::size_t offset : {std::size_t{31}, std::size_t{32}}) {
      EXPECT_TRUE(within_one_byte(stored_normal(*w, line, offset), reference_normal(horizontal, static_cast<long>(line), static_cast<long>(offset))))
          << "west " << line << "," << offset;
    }
    for (const std::size_t offset : {std::size_t{0}, std::size_t{1}}) {
      EXPECT_TRUE(within_one_byte(stored_normal(*n, offset, line), reference_normal(up_field, static_cast<long>(32 + offset), static_cast<long>(line))))
          << "north " << offset << "," << line;
    }
    for (const std::size_t offset : {std::size_t{31}, std::size_t{32}}) {
      EXPECT_TRUE(within_one_byte(stored_normal(*s, offset, line), reference_normal(down_field, static_cast<long>(offset), static_cast<long>(line))))
          << "south " << offset << "," << line;
    }
  }
}

TEST(LandNeighbours, ANeighbourAlreadyInThePatchIsRewrittenInPlace) {
  const auto a_heights = terrain(rough_units);
  auto b_heights = terrain(rougher_units);
  for (std::size_t row = 0; row < k_side; ++row) b_heights[row * k_side] = a_heights[row * k_side + 32];
  World world({{0x806, 2, 3, a_heights, stale_vnml(5)}, {0x807, 3, 3, b_heights, stale_vnml(3)}});
  auto patch = new_patch();
  ASSERT_EQ(fo4::forms::edit_land_heights(patch, *world.env, cell_key(0x807), b_heights).status, fo4::forms::LandEditStatus::edited);
  ASSERT_NE(land_of(patch, 0x807), nullptr);
  const auto before = bytes_in(*land_of(patch, 0x807), "VNML");

  const auto result = fo4::forms::edit_land_heights(patch, *world.env, cell_key(0x806), raised(a_heights, wave_units));
  ASSERT_EQ(result.status, fo4::forms::LandEditStatus::edited);
  EXPECT_EQ(result.neighbours_updated, 1u);
  std::size_t lands = 0;
  for (const auto& group : patch.groups) {
    std::function<void(const fo4::Group&)> walk = [&](const fo4::Group& g) {
      for (const auto& child : g.children) {
        if (const auto* record = std::get_if<fo4::Record>(&child)) {
          if (record->header.signature == fo4::Signature::from_string("LAND") && record->form_key == cell_key(land_id(0x807))) ++lands;
        } else {
          walk(std::get<fo4::Group>(child));
        }
      }
    };
    walk(group);
  }
  EXPECT_EQ(lands, 1u);
  EXPECT_NE(bytes_in(*land_of(patch, 0x807), "VNML"), before);
}

TEST(LandNeighbours, ANeighbourThatCannotEncodeTheSharedEdgeIsSkippedAndCounted) {
  const auto a_heights = flat();
  Heights b_heights = flat();
  for (std::size_t row = 0; row < k_side; ++row) {
    for (std::size_t column = 1; column < k_side; ++column) b_heights[row * k_side + column] = k_base - 8.0f * 29.0f;
  }
  b_heights[0] = k_base;
  World world({{0x806, 2, 3, a_heights, stale_vnml(5)}, {0x807, 3, 3, b_heights, stale_vnml(3)}});
  auto patch = new_patch();
  auto edited = a_heights;
  for (std::size_t row = 0; row < k_side; ++row) edited[row * k_side + 32] = k_base + 8.0f * 100.0f;

  const auto result = fo4::forms::edit_land_heights(patch, *world.env, cell_key(0x806), edited);
  ASSERT_EQ(result.status, fo4::forms::LandEditStatus::edited);
  EXPECT_EQ(result.neighbours_updated, 0u);
  EXPECT_EQ(result.neighbours_skipped, 5u);
  EXPECT_NE(land_of(patch, 0x806), nullptr);
  EXPECT_EQ(land_of(patch, 0x807), nullptr);
}

TEST(LandNeighbours, ARefusedNeighbourDoesNotShapeAnotherNeighboursNormals) {
  World world({{0x806, 2, 3, flat(), stale_vnml(5)}, {0x807, 3, 3, flat(), stale_vnml(3)}, {0x808, 3, 4, flat(), stale_vnml(9)}},
              0x807);
  auto patch = new_patch();
  auto edited = flat();
  for (std::size_t row = 0; row < k_side; ++row) edited[row * k_side + 32] += 16.0f;

  const auto result = fo4::forms::edit_land_heights(patch, *world.env, cell_key(0x806), edited);
  ASSERT_EQ(result.status, fo4::forms::LandEditStatus::edited);
  EXPECT_EQ(result.neighbours_updated, 1u);
  EXPECT_EQ(result.neighbours_skipped, 4u);
  EXPECT_EQ(land_of(patch, 0x807), nullptr);

  land::HeightGrid edited_grid{};
  std::copy(edited.begin(), edited.end(), edited_grid.begin());
  land::HeightGrid east_grid{};
  east_grid.fill(k_base);
  auto ne_after = flat();
  ne_after[0] = k_base + 16.0f;
  land::BorderHeights pad;
  pad.south_west = &edited_grid;
  pad.south = &east_grid;
  const auto expected = land::compute_land_normals(ne_after, pad);
  const auto* ne = land_of(patch, 0x808);
  ASSERT_NE(ne, nullptr);
  const auto stored = stored_normal(*ne, 0, 0);
  for (std::size_t axis = 0; axis < 3; ++axis) EXPECT_EQ(stored[axis], static_cast<int>(expected[axis])) << axis;
}

}  // namespace test_land_neighbours_suite

namespace test_land_paint_suite {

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

TEST_F(LandPaintTest, ABaseLayerOnlyStrokeSetsTheLayerDataBit) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = empty_patch();
  LandPaint paint;
  paint.layers = std::vector<LandPaintLayer>{base_layer(0, "000812:Base.esm")};
  ASSERT_EQ(fo4::forms::edit_land_paint(patch, env, cell_, paint).status, LandEditStatus::edited);
  const auto* land = land_of(patch);
  ASSERT_NE(land, nullptr);
  EXPECT_EQ(u32_at(*sub_of(*land, "DATA"), 0), 0x19u | 0x4u);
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

TEST_F(LandPaintTest, AThirteenthVisibleAlphaLayerInAQuadrantIsRefused) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = empty_patch();
  std::vector<LandPaintLayer> layers{base_layer(0, "000810:Base.esm")};
  for (std::uint16_t order = 0; order < 13; ++order) {
    layers.push_back(alpha_layer(0, "000811:Base.esm", order, order + 1u, 1.0f));
  }
  LandPaint paint;
  paint.layers = layers;
  EXPECT_EQ(fo4::forms::edit_land_paint(patch, env, cell_, paint).status, LandEditStatus::invalid_value);
  paint.layers->pop_back();
  EXPECT_EQ(fo4::forms::edit_land_paint(patch, env, cell_, paint).status, LandEditStatus::edited);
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

}  // namespace test_land_paint_suite
