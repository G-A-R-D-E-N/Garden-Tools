#include "assets_test_common.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/archive/ba2.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include "fo4/core/error.hpp"
#include "fo4/core/formid.hpp"
#include "fo4/core/plugin_key.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/environment/base_records.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/terrain.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/lod/lod.hpp"
#include "fo4/lod/object_candidates.hpp"
#include "fo4/lod/terrain_heightfield.hpp"
#include "fo4/material/material_file.hpp"
#include "fo4/material/material_json.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/shader.hpp"
#include "fo4/previs/uvd.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"
#include "real_data_plugins.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_lod_stat_slots_real_suite {

TEST(LodStatSlotsReal, CountsStatDistantLodSlotsInFallout4Master) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const std::filesystem::path master = std::filesystem::path(dir) / "Fallout4.esm";
  if (!std::filesystem::exists(master)) GTEST_SKIP() << "no Fallout4.esm under " << dir;
  const std::vector<std::filesystem::path> paths{master};
  const auto env = fo4::env::Environment::load(paths);

  constexpr std::uint32_t k_has_distant_lod = 0x8000u;
  const auto stats = env.winners_of(fo4::Signature::from_string("STAT"));
  std::array<std::size_t, fo4::env::k_distant_lod_levels> filled{};
  std::size_t with_any_slot = 0;
  std::size_t any_slot_without_flag = 0;
  for (const auto* ref : stats) {
    const auto lod = fo4::env::decode_static_distant_lod(env, *ref);
    bool any = false;
    for (std::size_t slot = 0; slot < lod.meshes.size(); ++slot) {
      if (!lod.meshes[slot]) continue;
      ++filled[slot];
      any = true;
    }
    if (any) ++with_any_slot;
    if (any && (ref->record->header.flags.value() & k_has_distant_lod) == 0) {
      ++any_slot_without_flag;
    }
  }
  std::cout << "STAT winners " << stats.size() << ", any slot " << with_any_slot << ", slot 0 "
            << filled[0] << ", slot 1 " << filled[1] << ", slot 2 " << filled[2] << ", slot 3 "
            << filled[3] << '\n';
  EXPECT_GT(stats.size(), 1000u);
  EXPECT_GT(with_any_slot, 0u);
  EXPECT_EQ(filled[2], 456u);
  EXPECT_EQ(filled[3], 51u);
  EXPECT_EQ(any_slot_without_flag, 0u);
  for (const char* text : {"SCOL", "TREE", "ACTI"}) {
    const auto winners = env.winners_of(fo4::Signature::from_string(text));
    EXPECT_FALSE(winners.empty()) << text;
    std::size_t flagged = 0;
    for (const auto* ref : winners) {
      if (ref->record->header.flags.value() & k_has_distant_lod) ++flagged;
    }
    EXPECT_EQ(flagged, 0u) << text;
  }
}

// Detects (invariant): XILW offsets must stay interior-only and no placed tree may reach vanilla object LOD.
TEST(LodExteriorOffsetsReal, XilwIsInteriorOnlyAndNoPlacedTreeReachesObjectLod) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const std::filesystem::path master = std::filesystem::path(dir) / "Fallout4.esm";
  if (!std::filesystem::exists(master)) GTEST_SKIP() << "no Fallout4.esm under " << dir;
  const std::vector<std::filesystem::path> paths{master};
  const auto env = fo4::env::Environment::load(paths);

  constexpr std::uint16_t k_cell_interior = 1u;
  std::size_t interior_with_lod = 0;
  std::size_t exterior_with_lod = 0;
  std::size_t other_world = 0;
  const fo4::FormKey commonwealth{fo4::PluginKey::from_filename("Fallout4.esm"), fo4::LocalFormId{0x3C}};
  for (const auto* cell : env.winners_of(fo4::Signature::from_string("CELL"))) {
    const auto data = fo4::env::decode_cell(env, *cell);
    if (!data.exterior_lod) continue;
    if (data.flags.value_or(0) & k_cell_interior) {
      ++interior_with_lod;
    } else {
      ++exterior_with_lod;
    }
    if (data.exterior_lod->worldspace != commonwealth) ++other_world;
  }
  EXPECT_EQ(interior_with_lod, 23u);
  EXPECT_EQ(exterior_with_lod, 0u);
  EXPECT_EQ(other_world, 0u);

  const auto trees = env.winners_of(fo4::Signature::from_string("TREE"));
  EXPECT_EQ(trees.size(), 1u);
  const auto* world = env.winner(commonwealth);
  ASSERT_NE(world, nullptr);
  const auto collection = fo4::lod::collect_object_lod_candidates(env, commonwealth, 8);
  EXPECT_GT(collection.counts.included, 0u);
  for (const auto& candidate : collection.candidates) {
    for (const auto* tree : trees) ASSERT_FALSE(candidate.base == tree->record->form_key);
  }
}

}  // namespace test_lod_stat_slots_real_suite

namespace test_lod_terrain_heightfield_real_suite {

// Detects: the Commonwealth LAND set must not drift and chunk heights must match their grids.
TEST(LodTerrainHeightfieldReal, AssemblesCommonwealthHeightsFromFallout4Master) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const std::filesystem::path master = std::filesystem::path(dir) / "Fallout4.esm";
  if (!std::filesystem::exists(master)) GTEST_SKIP() << "no Fallout4.esm under " << dir;
  const std::vector<std::filesystem::path> paths{master};
  const auto env = fo4::env::Environment::load(paths);

  const auto world = fo4::FormKey::parse("00003C:Fallout4.esm");
  const auto land = fo4::lod::collect_land_grids(env, world);
  const auto cells = env.worldspace_cells(world).size();
  using CellKey = std::pair<std::int32_t, std::int32_t>;
  std::cout << "Commonwealth exterior cells " << cells << ", grids " << land.grids.size()
            << ", bad CELL " << land.bad_cells << ", bad LAND " << land.bad_land
            << ", LAND without VHGT " << land.missing_vhgt << ", duplicate grids "
            << land.duplicate_cells << '\n';
  EXPECT_EQ(land.grids.size(), 36864u);
  EXPECT_LE(land.grids.size() + land.bad_cells + land.bad_land + land.missing_vhgt, cells);

  const auto origin = land.grids.find(CellKey{0, 0});
  ASSERT_NE(origin, land.grids.end()) << "the Commonwealth master should carry a LAND at cell 0,0";
  constexpr std::size_t k_side = fo4::env::k_land_grid;
  EXPECT_FLOAT_EQ(origin->second.heights[0], 512.0f);
  EXPECT_FLOAT_EQ(origin->second.heights[1], 536.0f);
  EXPECT_FLOAT_EQ(origin->second.heights[2], 544.0f);
  EXPECT_FLOAT_EQ(origin->second.heights[3], 544.0f);
  EXPECT_FLOAT_EQ(origin->second.heights[16 * k_side + 16], 664.0f);

  // Invariant: the measured Commonwealth lodsettings southwest corner anchors the block grid.
  const fo4::lod::LodSettings commonwealth{-96, -96, 256, 4, 32};

  std::size_t pairs = 0;
  std::size_t mismatched_pairs = 0;
  for (const auto& [key, grid] : land.grids) {
    const auto [x, y] = key;
    if (const auto east = land.grids.find(CellKey{x + 1, y}); east != land.grids.end()) {
      ++pairs;
      bool differs = false;
      for (std::size_t row = 0; row < k_side; ++row) {
        if (std::fabs(grid.heights[row * k_side + k_side - 1] - east->second.heights[row * k_side]) > 0.01f) {
          differs = true;
        }
      }
      if (differs) ++mismatched_pairs;
    }
    if (const auto north = land.grids.find(CellKey{x, y + 1}); north != land.grids.end()) {
      ++pairs;
      bool differs = false;
      for (std::size_t column = 0; column < k_side; ++column) {
        if (std::fabs(grid.heights[(k_side - 1) * k_side + column] - north->second.heights[column]) > 0.01f) {
          differs = true;
        }
      }
      if (differs) ++mismatched_pairs;
    }
  }
  std::cout << "neighbour pairs " << pairs << ", pairs disagreeing on the shared edge " << mismatched_pairs
            << '\n';
  EXPECT_EQ(pairs, 73344u);
  EXPECT_EQ(mismatched_pairs, 649u);

  const auto chunk = fo4::lod::assemble_terrain_chunk(land, commonwealth, 32, 0, 0);
  EXPECT_EQ(chunk.side, 1025u);
  EXPECT_EQ(chunk.heights.size(), 1025u * 1025u);
  constexpr std::size_t k_cell_span = fo4::env::k_land_grid - 1;
  std::size_t present = 0;
  std::size_t height_mismatches = 0;
  for (std::int32_t cy = 0; cy < 32; ++cy) {
    for (std::int32_t cx = 0; cx < 32; ++cx) {
      const auto grid = land.grids.find(CellKey{cx, cy});
      const auto index = static_cast<std::size_t>(cy) * 32 + static_cast<std::size_t>(cx);
      EXPECT_EQ(chunk.cell_present[index] == 1, grid != land.grids.end()) << cx << ',' << cy;
      if (grid == land.grids.end()) continue;
      ++present;
      for (std::size_t row = 1; row < k_cell_span; ++row) {
        for (std::size_t column = 1; column < k_cell_span; ++column) {
          const auto chunk_index = (static_cast<std::size_t>(cy) * k_cell_span + row) * chunk.side +
                                   static_cast<std::size_t>(cx) * k_cell_span + column;
          if (chunk.heights[chunk_index] != grid->second.heights[row * k_side + column]) ++height_mismatches;
        }
      }
    }
  }
  std::cout << "level 32 chunk at (0,0): side " << chunk.side << ", present cells " << present
            << ", interior height mismatches " << height_mismatches << ", seam conflicts "
            << chunk.seam_conflicts << ", non-finite " << chunk.non_finite << ", height floats "
            << chunk.heights.size() << " (" << chunk.heights.size() * sizeof(float) << " bytes)" << '\n';
  EXPECT_EQ(present, 1024u);
  EXPECT_EQ(height_mismatches, 0u);
  EXPECT_GT(chunk.seam_conflicts, 0u);
  EXPECT_EQ(chunk.non_finite, 0u);
}

}  // namespace test_lod_terrain_heightfield_real_suite

namespace test_previs_uvd_tile_model_real_suite {

namespace {

namespace fs = std::filesystem;
using namespace fo4::previs;

struct Sweep {
  std::size_t tomes{0};
  std::size_t parsed{0};
  std::size_t stage1{0};
  std::size_t stage2{0};
  std::size_t stage3{0};
  std::size_t lod_tiles{0};
  std::size_t lod_exact{0};
  UvdTileClaims claims;
  std::vector<std::string> failures;

  void note(std::string text) {
    if (failures.size() < 8) {
      failures.push_back(std::move(text));
    }
  }
};

std::string lowered(std::string text) {
  for (auto& ch : text) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return text;
}

bool is_general_archive(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return false;
  }
  std::array<char, 12> header{};
  in.read(header.data(), static_cast<std::streamsize>(header.size()));
  if (!in) {
    return false;
  }
  return header[0] == 'B' && header[1] == 'T' && header[2] == 'D' && header[3] == 'X' && header[8] == 'G' && header[9] == 'N' &&
         header[10] == 'R' && header[11] == 'L';
}

std::vector<std::byte> read_file(const fs::path& path) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in) {
    throw std::runtime_error("cannot open " + path.string());
  }
  std::vector<std::byte> out(static_cast<std::size_t>(in.tellg()));
  in.seekg(0);
  if (!out.empty()) {
    in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
  }
  if (!in) {
    throw std::runtime_error("cannot read " + path.string());
  }
  return out;
}

void check_tome(const std::string& label, const std::vector<std::byte>& bytes, Sweep& sweep) {
  ++sweep.tomes;
  UvdTileModel model;
  try {
    model = parse_uvd_tiles(bytes);
  } catch (const UvdTileLayoutError& e) {
    sweep.note(label + ": parse refused: " + e.reason());
    return;
  }
  ++sweep.parsed;
  const auto stages = uvd_tile_round_trips(bytes, model);
  if (stages.stage1) {
    ++sweep.stage1;
  } else {
    const auto written = write_uvd_tiles(model);
    const auto diff = std::mismatch(written.begin(), written.end(), bytes.begin(), bytes.end());
    sweep.note(label + ": stage 1 differs at byte " + std::to_string(diff.first - written.begin()) + " (written " +
               std::to_string(written.size()) + ", original " + std::to_string(bytes.size()) + ")");
  }
  if (stages.stage2) {
    ++sweep.stage2;
  } else {
    sweep.note(label + ": stage 2 (tile interior decode and encode) differs");
  }
  if (stages.stage3) {
    ++sweep.stage3;
  } else {
    sweep.note(label + ": stage 3 (header sections decode and encode) differs");
  }
  validate_uvd_tiles(model, sweep.claims);
  try {
    const auto header = decode_uvd_header(model);
    const auto bodies = decode_uvd_bodies(model);
    for (std::size_t slot = 0; slot < bodies.slots.size(); ++slot) {
      if (!bodies.slots[slot]) {
        continue;
      }
      ++sweep.lod_tiles;
      if (uvd_tile_lod(bodies.slots[slot]->box, model.lod_base) == header.lod[slot]) {
        ++sweep.lod_exact;
      }
    }
  } catch (const UvdTileLayoutError& e) {
    sweep.note(label + ": decode for the LOD formula refused: " + e.reason());
  }
}

void require_clean(const Sweep& sweep, const char* corpus) {
  for (const auto& line : sweep.claims.lines()) std::cout << "  " << line << "\n";
  std::cout << corpus << ": " << sweep.tomes << " tomes, parsed " << sweep.parsed << ", stage 1 " << sweep.stage1 << ", stage 2 "
            << sweep.stage2 << ", stage 3 " << sweep.stage3 << "\n";
  std::cout << corpus << ": tile LOD == cbrt(volume) / lod base on " << sweep.lod_exact << "/" << sweep.lod_tiles << " tiles\n";
  for (const auto& failure : sweep.failures) ADD_FAILURE() << failure;
  EXPECT_EQ(sweep.lod_exact, sweep.lod_tiles);
  EXPECT_EQ(sweep.parsed, sweep.tomes);
  EXPECT_EQ(sweep.stage1, sweep.tomes);
  EXPECT_EQ(sweep.stage2, sweep.tomes);
  EXPECT_EQ(sweep.stage3, sweep.tomes);
  for (const auto& violation : sweep.claims.violations()) {
    ADD_FAILURE() << "violated invariant " << violation.claim << ": " << violation.failed << "/" << violation.of;
  }
  for (std::size_t i = 0; i < k_uvd_claim_count; ++i) {
    const auto claim = static_cast<UvdClaim>(i);
    if (uvd_claim_info(claim).enforced) {
      EXPECT_GT(sweep.claims.count(claim).total, 0u) << "enforced claim never exercised: " << uvd_claim_info(claim).name;
    }
  }
}

struct Decoded {
  UvdTileModel model;
  UvdBodies bodies;
  UvdHeader header;
};

Decoded decode_all(const std::vector<std::byte>& bytes) {
  Decoded d;
  d.model = parse_uvd_tiles(bytes);
  d.bodies = decode_uvd_bodies(d.model);
  d.header = decode_uvd_header(d.model);
  return d;
}

constexpr std::array<std::pair<const char*, std::uint32_t>, 17> k_region_fields{{{"topKd", 0x30},
                                                                                {"topSplits", 0x3c},
                                                                                {"slotPaths", 0x98},
                                                                                {"lod", 0x9c},
                                                                                {"cellStarts", 0x88},
                                                                                {"runA", 0x58},
                                                                                {"runB", 0x60},
                                                                                {"clusterNodes", 0x80},
                                                                                {"clusterPortals", 0x84},
                                                                                {"gateRecords", 0x70},
                                                                                {"gateLists", 0x78},
                                                                                {"objectBoxes", 0x44},
                                                                                {"objectDistances", 0x48},
                                                                                {"objectIds", 0x50},
                                                                                {"tileTable", 0xa0},
                                                                                {"leafRows", 0xa4},
                                                                                {"children", 0xa8}}};

std::uint32_t u32_at(const std::vector<std::byte>& bytes, std::size_t at) {
  std::uint32_t v = 0;
  std::memcpy(&v, bytes.data() + at, 4);
  return v;
}

std::vector<std::string> section_order(const std::vector<std::byte>& bytes, const std::vector<std::string>* only) {
  std::vector<std::pair<std::uint32_t, std::string>> present;
  for (const auto& [name, field] : k_region_fields) {
    const std::uint32_t at = u32_at(bytes, field);
    if (at != 0 && (only == nullptr || std::find(only->begin(), only->end(), name) != only->end())) {
      present.emplace_back(at, name);
    }
  }
  std::sort(present.begin(), present.end());
  std::vector<std::string> names;
  for (const auto& entry : present) names.push_back(entry.second);
  return names;
}

bool all_aligned(const std::vector<std::byte>& bytes) {
  return bytes.size() % 16 == 0 && std::all_of(k_region_fields.begin(), k_region_fields.end(), [&](const auto& f) { return u32_at(bytes, f.second) % 16 == 0; });
}

const std::map<std::string, std::string>& difference_reasons() {
  static const std::map<std::string, std::string> reasons{
      {"world box", "retail objects can stick out of the retail world box; the builder joins the cell box with every object box"},
      {"tile box", "follows the world box"},
      {"cells", "retail splits an occluded tile into several cells; the builder keeps one open cell"},
      {"cell fields", "retail cell list, cluster and box encode occluders (terrain raises the cell floor); the builder lists every object in a full-box cell"},
      {"portals", "retail has a closed floor face or several cells; the builder has six open outside faces"},
      {"planes and bsp", "retail splits a cell with planes where occluders cut it; the builder has none"},
      {"kd", "retail kd tree maps several cells; the builder has one leaf"},
      {"cluster", "retail cluster box and count follow the occluders"},
      {"run lists", "retail runs index several cell object sets; the builder has one run of every object"},
      {"object distances", "the builder omits the optional distance table"},
      {"gates", "gates join retail cells; the builder has none"},
      {"cluster portals", "cluster portals join retail clusters; the builder has none"},
      {"child trees", "retail face trees carry the occluder footprint; the builder has trivial open trees"},
      {"leaf rows", "retail leaf-match words describe the face trees"},
  };
  return reasons;
}

std::vector<std::string> structural_differences(const Decoded& retail, const Decoded& built) {
  std::vector<std::string> fields;
  const UvdTileBody& rt = *retail.bodies.slots[0];
  const UvdTileBody& bt = *built.bodies.slots[0];
  const auto note = [&fields](bool different, const char* field) {
    if (different) {
      fields.push_back(field);
    }
  };
  note(retail.header.world_min != built.header.world_min || retail.header.world_max != built.header.world_max, "world box");
  note(rt.box != bt.box, "tile box");
  note(rt.cells.size() != bt.cells.size(), "cells");
  note(rt.cells.size() == bt.cells.size() &&
           std::any_of(rt.cells.begin(), rt.cells.end(), [&](const UvdCell& c) {
             const UvdCell& o = bt.cells[static_cast<std::size_t>(&c - rt.cells.data())];
             return c.list_start != o.list_start || c.list_count != o.list_count || c.cluster != o.cluster || c.tag != o.tag || c.x != o.x || c.y != o.y || c.z != o.z;
           }),
       "cell fields");
  note(rt.portals.size() != bt.portals.size() || std::any_of(rt.portals.begin(), rt.portals.end(), [](const UvdPortal& p) { return p.outside == 0; }), "portals");
  note(!rt.planes.empty() || !rt.bsp.empty(), "planes and bsp");
  note(!rt.kd || !bt.kd || rt.kd->node_count != bt.kd->node_count || rt.kd->map_width != bt.kd->map_width || rt.kd->entries != bt.kd->entries, "kd");
  note(rt.cluster_count != bt.cluster_count || retail.header.clusters.size() != built.header.clusters.size() ||
           (!retail.header.clusters.empty() && (retail.header.clusters[0].x != built.header.clusters[0].x || retail.header.clusters[0].y != built.header.clusters[0].y ||
                                                retail.header.clusters[0].z != built.header.clusters[0].z)),
       "cluster");
  note(retail.header.run_a != built.header.run_a || !retail.header.run_b.empty() || retail.header.widths != built.header.widths, "run lists");
  note(retail.header.objects.distances.has_value(), "object distances");
  note(retail.header.gates.count != 0 || !retail.header.gates.records.empty(), "gates");
  note(!retail.header.cluster_portals.empty(), "cluster portals");
  note(retail.header.child_trees.size() != built.header.child_trees.size() ||
           std::any_of(retail.header.child_trees.begin(), retail.header.child_trees.end(), [](const auto& t) { return !t || t->node_count != 1 || t->entries != std::vector<std::uint32_t>{0}; }),
       "child trees");
  note(retail.header.child_rows.size() != built.header.child_rows.size() || retail.header.child_rows[0].words != built.header.child_rows[0].words ||
           !retail.header.child_rows[0].block.empty(),
       "leaf rows");
  return fields;
}

void add_box_occluder(UvdBuildInput& in, const std::array<float, 6>& b) {
  const auto corner = [&](int i) { return std::array<float, 3>{(i & 1) != 0 ? b[3] : b[0], (i & 2) != 0 ? b[4] : b[1], (i & 4) != 0 ? b[5] : b[2]}; };
  constexpr std::array<std::array<int, 3>, 12> k_tris{{{0, 1, 3}, {0, 3, 2}, {4, 6, 7}, {4, 7, 5}, {0, 4, 5}, {0, 5, 1}, {2, 3, 7}, {2, 7, 6}, {0, 2, 6}, {0, 6, 4}, {1, 5, 7}, {1, 7, 3}}};
  for (const auto& tri : k_tris) {
    std::array<float, 9> t{};
    for (std::size_t v = 0; v < 3; ++v) {
      const auto c = corner(tri[v]);
      for (std::size_t a = 0; a < 3; ++a) t[v * 3 + a] = c[a];
    }
    in.occluders.push_back(t);
  }
}

}  // namespace

// Regression: a wrong region order, size rule, derived field, kd rank table or tile decode makes parse, write or an enforced invariant fail on a shipped tome while synthetic tomes still pass.
TEST(PrevisReal, UvdTileModelRoundTripsEveryShippedTome) {
  const char* env = std::getenv("FO4_DATA_DIR");
  if (env == nullptr || *env == '\0') {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  }
  const fs::path dir{env};
  const auto build = detect_game_build(dir);
  record_game_build(build);
  std::vector<fs::path> archives;
  for (const auto& entry : fs::directory_iterator(dir)) {
    if (lowered(entry.path().extension().string()) == ".ba2" && is_general_archive(entry.path())) {
      archives.push_back(entry.path());
    }
  }
  std::sort(archives.begin(), archives.end());
  Sweep sweep;
  for (const auto& path : archives) {
    auto reader = fo4::archive::Ba2Reader::open(path);
    for (std::size_t index = 0; index < reader.entries().size(); ++index) {
      const auto& stored = reader.entries()[index].path;
      const auto name = lowered(stored);
      if (name.size() < 13 || name.substr(name.size() - 4) != ".uvd") {
        continue;
      }
      if (name.compare(0, 4, "vis\\") != 0 && name.compare(0, 4, "vis/") != 0) {
        continue;
      }
      check_tome(path.filename().string() + ":" + stored, reader.extract(index), sweep);
    }
  }
  RecordProperty("tomes", static_cast<int>(sweep.tomes));
  require_clean(sweep, "Data archives");
  if (!exact_counts_known(build)) {
    GTEST_SKIP() << "exact tome counts are not measured for this build";
  }
  EXPECT_EQ(sweep.tomes, 1422u);
}

// Regression: the same round trip must hold on a second retail corpus (set RADICLE_PRP_TOME_DIR to a folder of extracted .uvd files), so a layout rule fitted to one banner version fails here.
TEST(PrevisReal, UvdTileModelRoundTripsAnExtractedTomeFolder) {
  const char* env = std::getenv("RADICLE_PRP_TOME_DIR");
  if (env == nullptr || *env == '\0') {
    GTEST_SKIP() << "set RADICLE_PRP_TOME_DIR to a folder of extracted .uvd tomes";
  }
  std::vector<fs::path> files;
  for (const auto& entry : fs::recursive_directory_iterator(fs::path{env})) {
    if (entry.is_regular_file() && lowered(entry.path().extension().string()) == ".uvd") {
      files.push_back(entry.path());
    }
  }
  std::sort(files.begin(), files.end());
  ASSERT_FALSE(files.empty()) << "no .uvd files under " << env;
  Sweep sweep;
  for (const auto& file : files) check_tome(file.string(), read_file(file), sweep);
  RecordProperty("tomes", static_cast<int>(sweep.tomes));
  require_clean(sweep, "Extracted folder");
}

// Regression: a builder whose header words, section order, alignment, LOD or open-cell layout drift from the shipped single-tile tomes writes a tome the tile model accepts but retail would not; the open shipped tomes must be reproduced byte for byte and every other difference must have a stated reason.
TEST(PrevisReal, UvdConservativeBuilderMatchesTheSmallestShippedTomes) {
  const char* env = std::getenv("FO4_DATA_DIR");
  if (env == nullptr || *env == '\0') {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  }
  std::vector<fs::path> archives;
  for (const auto& entry : fs::directory_iterator(fs::path{env})) {
    if (lowered(entry.path().extension().string()) == ".ba2" && is_general_archive(entry.path())) {
      archives.push_back(entry.path());
    }
  }
  std::sort(archives.begin(), archives.end());
  std::size_t examined = 0;
  std::size_t identical = 0;
  std::map<std::string, std::size_t> differing;
  for (const auto& path : archives) {
    auto reader = fo4::archive::Ba2Reader::open(path);
    for (std::size_t index = 0; index < reader.entries().size(); ++index) {
      const auto name = lowered(reader.entries()[index].path);
      const bool vis = name.compare(0, 4, "vis\\") == 0 || name.compare(0, 4, "vis/") == 0;
      if (name.size() < 13 || name.substr(name.size() - 4) != ".uvd" || !vis || reader.entries()[index].unpacked_size() > 4096) {
        continue;
      }
      const auto bytes = reader.extract(index);
      const auto retail = decode_all(bytes);
      if (retail.model.slots.size() != 1 || !retail.bodies.slots[0]) {
        continue;
      }
      ++examined;
      const UvdTileBody& tile = *retail.bodies.slots[0];
      UvdBuildInput in;
      in.cell_box = std::array<float, 6>{retail.header.world_min[0], retail.header.world_min[1], retail.header.world_min[2],
                                         retail.header.world_max[0], retail.header.world_max[1], retail.header.world_max[2]};
      for (std::size_t i = 0; i < retail.header.objects.ids.size(); ++i) {
        UvdBuildObject object;
        object.box = retail.header.objects.boxes[i];
        object.id = retail.header.objects.ids[i];
        in.objects.push_back(object);
      }
      in.expand = tile.expand;
      const auto built_bytes = write_uvd_tome_tiled(in);
      const auto built = decode_all(built_bytes);
      const std::string label = name + " (" + std::to_string(bytes.size()) + " bytes, " + std::to_string(in.objects.size()) + " objects)";
      EXPECT_TRUE(all_aligned(built_bytes)) << label;
      EXPECT_TRUE(all_aligned(bytes)) << label;
      EXPECT_EQ(built.model.banner.substr(0, 8), retail.model.banner.substr(0, 8)) << label;
      EXPECT_EQ(built.model.lod_base, retail.model.lod_base) << label;
      EXPECT_EQ(built.model.reserved10, retail.model.reserved10) << label;
      EXPECT_EQ(built.model.path_bits, retail.model.path_bits) << label;
      EXPECT_EQ(built.model.slot_paths, retail.model.slot_paths) << label;
      EXPECT_EQ(built.model.cell_starts.size(), retail.model.cell_starts.size()) << label;
      EXPECT_EQ(u32_at(built_bytes, 0x8c), u32_at(bytes, 0x8c)) << label;
      EXPECT_EQ(u32_at(built_bytes, 0x40), u32_at(bytes, 0x40)) << label;
      UvdBuildInput occluded = in;
      for (const UvdBuildObject& object : in.objects) add_box_occluder(occluded, object.box);
      std::vector<std::uint32_t> survivor_ids;
      for (const UvdBuildObject& object : uvd_cull_occluded(occluded)) survivor_ids.push_back(object.id);
      std::size_t next = 0;
      for (const UvdBuildObject& object : in.objects) next += next < survivor_ids.size() && survivor_ids[next] == object.id ? 1 : 0;
      EXPECT_EQ(next, survivor_ids.size()) << label << ": the survivors are not the objects in input order";
      // Constraint: every eye stands inside the cell box, so a wall 1024 units past its +X side must hide a copy of each object moved behind it and none of the objects themselves.
      const auto& cell = *in.cell_box;
      const float wall_x = cell[3] + 1024.0f;
      const float shift = cell[3] - cell[0] + 2048.0f;
      const float reach = 1.0e6f;
      UvdBuildInput walled = in;
      walled.occluders = {{wall_x, -reach, -reach, wall_x, reach, -reach, wall_x, reach, reach},
                          {wall_x, -reach, -reach, wall_x, reach, reach, wall_x, -reach, reach}};
      std::vector<std::uint32_t> all_ids;
      for (const UvdBuildObject& object : in.objects) {
        ASSERT_LT(object.box[3], wall_x) << label << ": object " << object.id << " reaches past the world box";
        all_ids.push_back(object.id);
      }
      std::vector<std::uint32_t> walled_ids;
      for (const UvdBuildObject& object : uvd_cull_occluded(walled)) walled_ids.push_back(object.id);
      EXPECT_EQ(walled_ids, all_ids) << label << ": a wall behind the cell hid an object in front of it";
      UvdBuildInput behind = walled;
      for (UvdBuildObject& object : behind.objects) {
        object.box[0] += shift;
        object.box[3] += shift;
      }
      EXPECT_TRUE(uvd_cull_occluded(behind).empty()) << label << ": an object moved behind the wall stayed listed";
      const auto culled_bytes = write_uvd_tome_tiled(behind);
      EXPECT_TRUE(validate_uvd_tome_tiled(culled_bytes).empty()) << label;
      EXPECT_EQ(decode_uvd_header(parse_uvd_tiles(culled_bytes)).objects.ids.size(), 0u) << label;
      const auto built_order = section_order(built_bytes, nullptr);
      EXPECT_EQ(built_order, section_order(bytes, &built_order)) << label;
      if (built_bytes == bytes) {
        ++identical;
        continue;
      }
      const auto fields = structural_differences(retail, built);
      EXPECT_FALSE(fields.empty()) << label << ": bytes differ but no structural difference was found";
      for (const auto& field : fields) {
        ++differing[field];
        EXPECT_TRUE(difference_reasons().contains(field)) << label << ": unexplained difference in " << field;
      }
    }
  }
  std::cout << "single-tile tomes of at most 4096 bytes: " << examined << ", reproduced byte for byte: " << identical << "\n";
  for (const auto& [field, count] : differing) {
    std::cout << "  differs in " << field << " on " << count << " tomes: " << difference_reasons().at(field) << "\n";
  }
  RecordProperty("single_tile_tomes", static_cast<int>(examined));
  RecordProperty("reproduced", static_cast<int>(identical));
  ASSERT_GT(examined, 0u) << "no single-tile tome of at most 4096 bytes found";
  EXPECT_GE(identical, 1u) << "no shipped open single-tile tome was reproduced";
}

}  // namespace test_previs_uvd_tile_model_real_suite

namespace test_material_file_real_suite {

namespace {

std::string lower_extension(const std::string& path) {
  std::string extension = std::filesystem::path(path).extension().string();
  for (auto& ch : extension) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return extension;
}

}  // namespace

TEST(MaterialFileRealData, RoundTripsEveryVanillaMaterialByteIdentically) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  record_game_build(detect_game_build(dir));
  const auto archive_path = std::filesystem::path(dir) / "Fallout4 - Materials.ba2";
  if (!std::filesystem::exists(archive_path)) {
    GTEST_SKIP() << "Fallout4 - Materials.ba2 is not in FO4_DATA_DIR";
  }

  const auto archive = fo4::archive::read_ba2_general_file(archive_path);
  std::size_t bgsm_count = 0;
  std::size_t bgem_count = 0;
  std::map<std::string, std::size_t> histogram;
  for (const auto& entry : archive.entries) {
    const auto extension = lower_extension(entry.path);
    if (extension != ".bgsm" && extension != ".bgem") {
      continue;
    }
    const auto bytes = fo4::archive::extract_ba2_general_entry(entry);
    const auto file = fo4::material::read_material_file(bytes);
    EXPECT_TRUE(file.trailing.empty()) << entry.path;
    EXPECT_TRUE(fo4::material::write_material_file(file) == bytes) << entry.path;
    if (extension == ".bgsm") {
      ++bgsm_count;
    } else {
      ++bgem_count;
    }
    ++histogram[extension.substr(1) + " v" + std::to_string(file.version())];
  }

  EXPECT_GT(bgsm_count, 0u);
  EXPECT_GT(bgem_count, 0u);
  RecordProperty("bgsm_files", std::to_string(bgsm_count));
  RecordProperty("bgem_files", std::to_string(bgem_count));
  std::string versions;
  for (const auto& [key, count] : histogram) {
    if (!versions.empty()) {
      versions += ' ';
    }
    versions += key + "=" + std::to_string(count);
  }
  RecordProperty("version_histogram", versions);
}

}  // namespace test_material_file_real_suite

namespace test_material_json_real_suite {

namespace {

std::string lower_extension(const std::string& path) {
  std::string extension = std::filesystem::path(path).extension().string();
  for (auto& ch : extension) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return extension;
}

}  // namespace

TEST(MaterialJsonRealData, RoundTripsEveryVanillaMaterialThroughJsonByteIdentically) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  record_game_build(detect_game_build(dir));
  const auto archive_path = std::filesystem::path(dir) / "Fallout4 - Materials.ba2";
  if (!std::filesystem::exists(archive_path)) {
    GTEST_SKIP() << "Fallout4 - Materials.ba2 is not in FO4_DATA_DIR";
  }

  const auto archive = fo4::archive::read_ba2_general_file(archive_path);
  std::size_t checked = 0;
  for (const auto& entry : archive.entries) {
    const auto extension = lower_extension(entry.path);
    if (extension != ".bgsm" && extension != ".bgem") {
      continue;
    }
    const auto bytes = fo4::archive::extract_ba2_general_entry(entry);
    const auto json = fo4::material::to_json(fo4::material::read_material_file(bytes));
    const auto back = fo4::material::material_from_json(json);
    EXPECT_TRUE(fo4::material::write_material_file(back) == bytes) << entry.path;
    ++checked;
  }
  EXPECT_GT(checked, 0u);
  RecordProperty("materials_checked", std::to_string(checked));
}

}  // namespace test_material_json_real_suite

namespace test_material_resolved_real_suite {

using fo4::test::assets_common::is_nif;
using fo4::test::assets_common::lower;

namespace {

using fo4::material::AlphaMode;
using fo4::material::ResolvedMaterial;

constexpr std::size_t k_entry_stride = 7;
constexpr std::size_t k_max_models = 3000;

using Visit = std::function<bool(const std::string&, const fo4::nif::NifFile&, const fo4::nif::Shape&, const ResolvedMaterial&)>;

std::size_t sample_shapes(const fo4::archive::AssetResolver& assets, const Visit& visit) {
  std::size_t models = 0;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size() && models < k_max_models; i += k_entry_stride) {
      const auto& path = reader.entries()[i].path;
      if (!is_nif(path)) continue;
      try {
        const auto file = fo4::nif::read_nif(reader.extract(i));
        ++models;
        for (const auto& shape : fo4::nif::read_shapes(file)) {
          if (!visit(path, file, shape, fo4::material::resolve_material(file, shape, assets))) return models;
        }
      } catch (const fo4::parse_error&) {
      }
    }
  }
  return models;
}

std::optional<fo4::archive::AssetResolver> open_vanilla(const char* dir) {
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) return std::nullopt;
  return fo4::archive::AssetResolver::open({}, archives);
}

}  // namespace

TEST(MaterialResolvedReal, VanillaShapesMustResolveWithSoundTexturesAndAlpha) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  const auto assets = open_vanilla(dir);
  if (!assets) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";

  std::size_t shapes = 0;
  std::size_t with_material = 0;
  std::size_t bad = 0;
  std::string first_bad;
  sample_shapes(*assets, [&](const std::string& path, const fo4::nif::NifFile&, const fo4::nif::Shape&, const ResolvedMaterial& rm) {
    ++shapes;
    if (rm.source != ResolvedMaterial::Source::nif_only) ++with_material;
    bool sound = rm.alpha >= 0.0F && rm.alpha <= 1.0F;
    for (const auto& texture : rm.textures) sound = sound && (texture.empty() || texture.starts_with("textures/"));
    if (!sound && ++bad == 1) first_bad = path;
    return true;
  });

  std::cout << "resolved shapes=" << shapes << " with_material=" << with_material << " bad=" << bad << '\n';
  EXPECT_GT(shapes, 0U);
  EXPECT_GT(with_material, 0U);
  EXPECT_EQ(bad, 0U) << first_bad;
}

TEST(MaterialResolvedReal, VanillaAlphaTestedBgsmMustCarryTheMaterialReference) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  const auto assets = open_vanilla(dir);
  if (!assets) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";

  std::size_t checked = 0;
  std::string mismatch;
  sample_shapes(*assets, [&](const std::string& path, const fo4::nif::NifFile&, const fo4::nif::Shape&, const ResolvedMaterial& rm) {
    if (rm.source != ResolvedMaterial::Source::bgsm || rm.alpha_mode != AlphaMode::test || rm.material_path != rm.nif_material_path) return true;
    const auto location = assets->locate(rm.material_path);
    if (!location) return true;
    const auto file = fo4::material::read_material_file(assets->read(*location));
    if (fo4::material::get_field<std::uint8_t>(file, "AlphaBlendMode0").value_or(0) != 0) return true;
    ++checked;
    if (fo4::material::get_field<std::uint8_t>(file, "AlphaTestRef") != rm.alpha_threshold && mismatch.empty()) mismatch = path;
    return checked < 50;
  });

  if (checked == 0) GTEST_SKIP() << "no alpha-tested BGSM without blend in the sampled vanilla NIFs";
  EXPECT_TRUE(mismatch.empty()) << mismatch;
}

TEST(MaterialResolvedReal, VanillaBgemEffectMustResolveFromTheEffectShader) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  const auto assets = open_vanilla(dir);
  if (!assets) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";

  std::size_t effects = 0;
  std::size_t with_texture = 0;
  sample_shapes(*assets, [&](const std::string&, const fo4::nif::NifFile&, const fo4::nif::Shape&, const ResolvedMaterial& rm) {
    if (rm.source != ResolvedMaterial::Source::bgem) return true;
    ++effects;
    if (!rm.textures[fo4::material::k_slot_diffuse].empty()) ++with_texture;
    return effects < 50;
  });

  if (effects == 0) GTEST_SKIP() << "no BGEM effect shapes in the sampled vanilla NIFs";
  EXPECT_GT(with_texture, 0U);
}

TEST(MaterialResolvedReal, VanillaSwapMustReResolveFromAnotherVanillaBgsm) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  const auto assets = open_vanilla(dir);
  if (!assets) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";

  const auto listing = assets->list("materials/", ".bgsm", false);
  if (listing.empty()) GTEST_SKIP() << "no BGSM files under materials/ in the archives";

  std::size_t applied = 0;
  std::string failure;
  sample_shapes(*assets, [&](const std::string& path, const fo4::nif::NifFile& file, const fo4::nif::Shape& shape, ResolvedMaterial rm) {
    if (rm.source != ResolvedMaterial::Source::bgsm || rm.material_path != rm.nif_material_path) return true;
    const auto replacement = std::ranges::find_if(listing, [&](const auto& entry) { return entry.path != rm.material_path; });
    if (replacement == listing.end()) return true;
    const std::string original = rm.nif_material_path;
    const fo4::env::MaterialSubstitution swap{original, std::string_view{replacement->path}, 0.5F};
    const bool ok = fo4::material::apply_material_swap(rm, file, shape, *assets, swap);
    if ((!ok || !rm.swapped || rm.material_path != replacement->path) && failure.empty()) failure = path;
    ++applied;
    return applied < 25;
  });

  if (applied == 0) GTEST_SKIP() << "no vanilla shape with a BGSM in the sampled NIFs";
  EXPECT_TRUE(failure.empty()) << failure;
}

}  // namespace test_material_resolved_real_suite
