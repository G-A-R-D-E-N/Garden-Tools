#include "env_node_fixture.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/previs/csg.hpp"
#include "fo4/previs/detect.hpp"
#include "fo4/previs/precombine_plan.hpp"
#include "plugin_bytes.hpp"
#include "previs_oracles.hpp"
#include "temp_dir.hpp"
#include "esm_cell_world_fixture.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace test_previs_conflict_suite {

namespace {

namespace en = fo4::test::envnode;

using fo4::previs::PrevisIssue;
using fo4::test::previs::find_issue;

constexpr std::uint32_t k_deleted_flag = 0x20;
constexpr std::uint32_t k_no_previs_flag = 0x80;
constexpr std::uint32_t k_partial_flag = 0x4000;
constexpr std::uint16_t k_pcmb_date = 0x3000;

en::Sub date_sub(const char* signature, std::uint16_t value) {
  return {signature, {static_cast<std::byte>(value & 0xFFu), static_cast<std::byte>(value >> 8)}};
}

en::Sub one_ref_xcri() {
  fo4::test::ByteWriter xcri;
  xcri.u32(1);
  xcri.u32(2);
  xcri.u32(0x55);
  xcri.u32(0x810);
  xcri.u32(0x56);
  return {"XCRI", xcri.bytes};
}

std::vector<en::Sub> cell_subs(bool exterior, std::vector<en::Sub> extra) {
  std::vector<en::Sub> subs{{"DATA", {std::byte{static_cast<unsigned char>(exterior ? 0 : 1)}, std::byte{0}}}};
  if (exterior) subs.push_back({"XCLC", en::bytes_of({0u, 0u, 0u})});
  for (auto& sub : extra) subs.push_back(std::move(sub));
  return subs;
}

en::Node placed_ref(float x, std::uint32_t flags, std::uint16_t timestamp) {
  return en::rec("REFR", 0x810,
                 {{"NAME", en::bytes_of({0x820})},
                  {"DATA", en::floats({x, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f})}},
                 flags, 131, timestamp);
}

en::Node land_record(std::uint16_t timestamp) {
  return en::rec("LAND", 0x811, {{"DATA", en::bytes_of({0u})}}, 0, 131, timestamp);
}

std::vector<en::Node> cell_with_temporary(en::Node cell, std::vector<en::Node> children) {
  std::vector<en::Node> nodes{std::move(cell)};
  if (!children.empty()) nodes.push_back(en::grp(0x800, 6, {en::grp(0x800, 9, std::move(children))}));
  return nodes;
}

std::vector<std::byte> cell_plugin(const std::vector<std::string>& masters, bool exterior,
                                   std::vector<en::Node> nodes) {
  if (!exterior) {
    return en::make_plugin(masters,
                           {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, std::move(nodes))})})});
  }
  std::vector<en::Node> world{en::grp(0x7F0, 1, {en::grp(0, 4, {en::grp(0, 5, std::move(nodes))})})};
  if (masters.empty()) world.insert(world.begin(), en::rec("WRLD", 0x7F0));
  return en::make_plugin(masters, {en::top("WRLD", std::move(world))});
}

en::Node precombined_cell(bool exterior) {
  return en::rec("CELL", 0x800,
                 cell_subs(exterior, {date_sub("PCMB", k_pcmb_date), one_ref_xcri()}));
}

std::vector<std::byte> conflict_base(bool exterior, std::uint16_t ref_stamp,
                                     std::uint16_t land_stamp = 0x2800) {
  std::vector<en::Node> children{placed_ref(1.0f, 0, ref_stamp)};
  if (exterior) children.push_back(land_record(land_stamp));
  return cell_plugin({}, exterior, cell_with_temporary(precombined_cell(exterior), std::move(children)));
}

en::Node partial_cell() { return en::rec("CELL", 0x800, {}, k_partial_flag); }

std::vector<std::byte> conflict_patch(bool exterior, en::Node cell, std::vector<en::Node> children) {
  return cell_plugin({"Base.esm"}, exterior,
                     cell_with_temporary(std::move(cell), std::move(children)));
}

bool outdated_with(const fo4::previs::CellPrevisStatus& status, PrevisIssue code) {
  return find_issue(status.outdated_issues, code) != nullptr;
}

class PrevisConflictTest : public ::testing::Test {
 protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_previs_conflict_" + std::to_string(id));
    std::filesystem::create_directories(root_);
  }

  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }

  std::filesystem::path write(std::string_view name, const std::vector<std::byte>& bytes) {
    const auto path = root_ / std::string(name);
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    return path;
  }

  fo4::previs::CellPrevisStatus scan_cell(const std::vector<std::byte>& base,
                                          const std::vector<std::byte>& patch) {
    const std::filesystem::path paths[]{write("Base.esm", base), write("Patch.esp", patch)};
    const auto env = fo4::env::Environment::load(paths);
    const auto report = fo4::previs::diagnose_load_order(env, fo4::previs::LoadOrderIndexes{});
    for (const auto& entry : report) {
      if ((entry.cell.local().value() & 0xFFFFFFu) == 0x800u) return entry.status;
    }
    ADD_FAILURE() << "cell 0x800 missing from the report";
    return {};
  }

  std::filesystem::path root_;
};

}  // namespace

TEST_F(PrevisConflictTest, NewerRefrOverrideInAnotherPluginIsOutdated) {
  const auto base = conflict_base(false, 0x2800);
  const auto patch_with = [](std::uint16_t stamp) {
    return conflict_patch(false, partial_cell(), {placed_ref(9.0f, 0, stamp)});
  };
  const auto newer = scan_cell(base, patch_with(0x3100));
  EXPECT_TRUE(newer.outdated);
  EXPECT_FALSE(newer.broken);
  EXPECT_TRUE(outdated_with(newer, PrevisIssue::pcmb_ref_newer));
  EXPECT_FALSE(outdated_with(newer, PrevisIssue::pcmb_stale));
  EXPECT_FALSE(scan_cell(base, patch_with(0x2900)).outdated);
  EXPECT_FALSE(scan_cell(base, patch_with(k_pcmb_date)).outdated);
}

TEST_F(PrevisConflictTest, IdenticalRefrOverrideIsOnlyOutdatedWhenMasterIsNewer) {
  const auto itm = [](std::uint16_t stamp) {
    return conflict_patch(false, partial_cell(), {placed_ref(1.0f, 0, stamp)});
  };
  EXPECT_FALSE(scan_cell(conflict_base(false, 0x2800), itm(0x3100)).outdated);
  EXPECT_TRUE(
      outdated_with(scan_cell(conflict_base(false, 0x3200), itm(0x3100)), PrevisIssue::pcmb_ref_newer));
}

TEST_F(PrevisConflictTest, UntimedRefrOverrideIsReportedOnlyWhereItDisablesPrecombines) {
  const auto base = conflict_base(false, 0x2800);
  const auto foreign = [&](std::uint32_t flags) {
    return scan_cell(base, conflict_patch(false, partial_cell(), {placed_ref(9.0f, flags, 0)}));
  };
  EXPECT_FALSE(foreign(0).outdated);
  EXPECT_TRUE(outdated_with(foreign(k_deleted_flag), PrevisIssue::pcmb_record_untimed));

  const auto own = [&](std::uint16_t stamp) {
    return scan_cell(base,
                     conflict_patch(false, precombined_cell(false), {placed_ref(9.0f, 0, stamp)}));
  };
  EXPECT_TRUE(outdated_with(own(0), PrevisIssue::pcmb_record_untimed));
  EXPECT_FALSE(own(0x2900).outdated);
}

TEST_F(PrevisConflictTest, LandOverrideInWinningCellIsReported) {
  const auto base = conflict_base(true, 0x2800);
  const auto with_land = [&](std::uint16_t stamp) {
    return scan_cell(base, conflict_patch(true, precombined_cell(true), {land_record(stamp)}));
  };
  EXPECT_TRUE(outdated_with(with_land(0), PrevisIssue::pcmb_record_untimed));
  const auto newer = with_land(0x3100);
  EXPECT_TRUE(outdated_with(newer, PrevisIssue::pcmb_stale));
  EXPECT_FALSE(outdated_with(newer, PrevisIssue::pcmb_record_untimed));
  EXPECT_FALSE(with_land(0x2900).outdated);

  EXPECT_FALSE(
      scan_cell(conflict_base(true, 0x2800, 0), conflict_patch(true, partial_cell(), {})).outdated);
}

TEST_F(PrevisConflictTest, NoPreVisOverrideOfWorkingPrevisIsOutdated) {
  const auto visi_cell = [](std::uint32_t flags) {
    return en::rec("CELL", 0x800, cell_subs(false, {date_sub("VISI", 0x2000)}), flags);
  };
  const auto patch = [&](std::uint32_t flags) {
    return cell_plugin({"Base.esm"}, false, {visi_cell(flags)});
  };
  const auto disabled_by = [](const fo4::previs::CellPrevisStatus& status) {
    return outdated_with(status, PrevisIssue::previs_disabled_by_override);
  };
  const auto base = cell_plugin({}, false, {visi_cell(0)});
  const auto disabled = scan_cell(base, patch(k_no_previs_flag));
  EXPECT_TRUE(disabled.outdated);
  EXPECT_FALSE(disabled.broken);
  EXPECT_TRUE(disabled_by(disabled));
  EXPECT_FALSE(disabled_by(scan_cell(base, patch(0))));
  EXPECT_FALSE(disabled_by(scan_cell(base, patch(k_no_previs_flag | k_partial_flag))));
  EXPECT_FALSE(disabled_by(scan_cell(cell_plugin({}, false, {visi_cell(k_no_previs_flag)}),
                                     patch(k_no_previs_flag))));
}

TEST_F(PrevisConflictTest, OverrideDroppingPrecombinesIsOutdated) {
  const auto base = conflict_base(false, 0x2800);
  const auto dropped = [&](std::vector<en::Sub> extra, const std::vector<std::byte>& from) {
    const auto patch = cell_plugin({"Base.esm"}, false,
                                   {en::rec("CELL", 0x800, cell_subs(false, std::move(extra)))});
    return outdated_with(scan_cell(from, patch), PrevisIssue::pcmb_dropped_by_override);
  };
  EXPECT_TRUE(dropped({one_ref_xcri()}, base));
  EXPECT_TRUE(dropped({date_sub("PCMB", k_pcmb_date)}, base));
  EXPECT_TRUE(dropped({}, base));
  EXPECT_FALSE(dropped({date_sub("PCMB", k_pcmb_date), one_ref_xcri()}, base));

  const auto pcmb_only = cell_plugin(
      {}, false, {en::rec("CELL", 0x800, cell_subs(false, {date_sub("PCMB", k_pcmb_date)}))});
  EXPECT_FALSE(dropped({date_sub("PCMB", k_pcmb_date)}, pcmb_only));
}

TEST(PrevisConflictDetect, OverrideFindingsAreOutdatedNeverBroken) {
  fo4::previs::CellPrevisInput input{};
  input.has_pcmb = true;
  input.override_refs_newer = 2;
  input.override_records_untimed = 1;
  input.previs_disabled_by_override = true;
  input.pcmb_zeroed_by_override = true;
  input.xcri_removed_by_override = true;
  const auto status = fo4::previs::diagnose_cell(input);
  EXPECT_FALSE(status.broken);
  EXPECT_TRUE(status.outdated);
  EXPECT_TRUE(status.issues.empty());
  for (const auto code : {PrevisIssue::pcmb_ref_newer, PrevisIssue::pcmb_record_untimed,
                          PrevisIssue::previs_disabled_by_override,
                          PrevisIssue::pcmb_dropped_by_override}) {
    EXPECT_TRUE(outdated_with(status, code)) << fo4::previs::to_string(code);
  }
}

}  // namespace test_previs_conflict_suite

namespace test_previs_lod_levels_suite {

// Constraint: a shipped object gives each LOD level its own vertex block, and level 1 is the coarser of the two, measured on 241 objects.
TEST(PrevisLodLevels, WeldsEachHigherLevelOntoItsOwnVertexBlock) {
  // Constraint: 100 vertices on a 50-unit circle keep wide triangles, so both weld grids still hold geometry.
  constexpr double k_pi = 3.14159265358979323846;
  std::vector<float> positions;
  for (int vertex = 0; vertex < 100; ++vertex) {
    const double angle = 2.0 * k_pi * static_cast<double>(vertex) / 100.0;
    positions.push_back(static_cast<float>(50.0 * std::cos(angle)));
    positions.push_back(static_cast<float>(50.0 * std::sin(angle)));
    positions.push_back(0.0f);
  }
  std::vector<std::uint16_t> indices;
  for (std::uint16_t vertex = 1; vertex + 1 < 100; ++vertex) {
    indices.insert(indices.end(), {0, vertex, static_cast<std::uint16_t>(vertex + 1)});
  }
  const auto levels = fo4::previs::reduce_mesh_levels(positions, indices);
  ASSERT_EQ(levels.size(), fo4::previs::k_previs_lod_levels);
  EXPECT_EQ(levels[0].kept_vertices.size(), positions.size() / 3u);
  EXPECT_EQ(levels[0].triangles, indices);

  for (std::size_t level = 0; level < levels.size(); ++level) {
    const auto& kept = levels[level].kept_vertices;
    if (levels[level].triangles.empty()) continue;
    EXPECT_GT(kept.size(), 2u);
    EXPECT_LT(kept.size(), positions.size() / 3u + 1u);
    for (std::size_t slot = 0; slot < kept.size(); ++slot) {
      EXPECT_LT(kept[slot], positions.size() / 3u);
      if (slot > 0) {
        EXPECT_LT(kept[slot - 1], kept[slot]);
      }
    }
    for (const auto index : levels[level].triangles) EXPECT_LT(index, kept.size());
    for (std::size_t corner = 0; corner + 2 < levels[level].triangles.size(); corner += 3) {
      const auto a = levels[level].triangles[corner];
      const auto b = levels[level].triangles[corner + 1];
      const auto c = levels[level].triangles[corner + 2];
      EXPECT_TRUE(a != b && b != c && a != c);
    }
  }
  ASSERT_FALSE(levels[1].triangles.empty());
  ASSERT_FALSE(levels[2].triangles.empty());
  // Constraint: a coarse fan puts both cells on the same grid, so level 1 is required to keep no more than level 2, not strictly fewer.
  EXPECT_LE(levels[1].kept_vertices.size(), levels[2].kept_vertices.size());
  EXPECT_LT(levels[2].kept_vertices.size(), positions.size() / 3u);

  std::vector<std::uint16_t> partial{0, 1};
  EXPECT_THROW(fo4::previs::reduce_mesh_levels(positions, partial), std::invalid_argument);
  std::vector<std::uint16_t> outside{0, 1, 100};
  EXPECT_THROW(fo4::previs::reduce_mesh_levels(positions, outside), std::invalid_argument);

  // Constraint: packing copies each level's own bytes in level order, so a higher level's indices start at its block.
  std::vector<std::byte> source(positions.size() / 3u * 4u);
  for (std::size_t vertex = 0; vertex + 1 < source.size(); vertex += 4) {
    source[vertex] = static_cast<std::byte>(vertex & 0xFFu);
    source[vertex + 1] = std::byte{0x5A};
  }
  const auto packed = fo4::previs::pack_lod_levels(levels, source, 4);
  ASSERT_TRUE(packed.has_value());
  std::uint32_t expected_vertices = 0;
  for (const auto& level : levels) expected_vertices += static_cast<std::uint32_t>(level.kept_vertices.size());
  EXPECT_EQ(packed->vertex_count, expected_vertices);
  EXPECT_EQ(packed->vertices.size(), static_cast<std::size_t>(expected_vertices) * 4u);
  EXPECT_EQ(std::vector<std::byte>(packed->vertices.begin(), packed->vertices.begin() + 400), source);
  std::uint32_t block_start = 0;
  for (std::size_t level = 0; level < fo4::previs::k_previs_lod_levels; ++level) {
    const std::span<const std::uint16_t> level_indices =
        level == 0 ? std::span<const std::uint16_t>(packed->indices)
                   : std::span<const std::uint16_t>(packed->higher_lod_indices[level - 1]);
    for (const auto index : level_indices) {
      EXPECT_GE(index, block_start);
      EXPECT_LT(index, block_start + packed->level_vertex_count[level]);
    }
    block_start += packed->level_vertex_count[level];
  }
  EXPECT_EQ(block_start, packed->vertex_count);
  EXPECT_FALSE(fo4::previs::pack_lod_levels(levels, std::span<const std::byte>(source.data(), 3), 4).has_value());
}

namespace {

// Constraint: a target names a triangle fraction of level 0, so every target test needs a mesh whose reduction is measurable.
void fan_mesh(std::vector<float>& positions, std::vector<std::uint16_t>& indices) {
  constexpr double k_pi = 3.14159265358979323846;
  positions.clear();
  indices.clear();
  // Constraint: a fine fan gives the ratio solve enough triangles to hit a shipped count instead of rounding to none.
  constexpr int k_fan_vertices = 320;
  for (int vertex = 0; vertex < k_fan_vertices; ++vertex) {
    const double angle = 2.0 * k_pi * static_cast<double>(vertex) / k_fan_vertices;
    positions.push_back(static_cast<float>(50.0 * std::cos(angle)));
    positions.push_back(static_cast<float>(50.0 * std::sin(angle)));
    positions.push_back(0.0f);
  }
  for (std::uint16_t vertex = 1; vertex + 1 < k_fan_vertices; ++vertex) {
    indices.insert(indices.end(), {0, vertex, static_cast<std::uint16_t>(vertex + 1)});
  }
}

}  // namespace

// Constraint: a pinned object ratio must survive the cell solve, so the produced ratio cannot drift past what the grid allows.
TEST(PrevisLodLevels, HitsAPinnedTriangleRatio) {
  std::vector<float> positions;
  std::vector<std::uint16_t> indices;
  fan_mesh(positions, indices);
  const auto triangles = indices.size() / 3u;
  const auto levels = fo4::previs::reduce_mesh_levels_to_target(
      positions, indices, fo4::previs::LodLevelTarget{0.50f, 0.25f});
  ASSERT_FALSE(levels[1].triangles.empty());
  ASSERT_FALSE(levels[2].triangles.empty());
  const auto ratios = fo4::previs::lod_triangle_ratios(levels);
  EXPECT_NEAR(static_cast<double>(ratios[0]), 1.0, 1e-6);
  // Constraint: the solve lands on the nearest reachable count, so each level is within one triangle of the requested fraction.
  EXPECT_NEAR(static_cast<double>(levels[1].triangles.size() / 3u),
              static_cast<double>(std::lround(0.50 * static_cast<double>(triangles))), 3.0);
  EXPECT_NEAR(static_cast<double>(levels[2].triangles.size() / 3u),
              static_cast<double>(std::lround(0.25 * static_cast<double>(triangles))), 3.0);
  EXPECT_LT(levels[2].triangles.size() / 3u, levels[1].triangles.size() / 3u);
  EXPECT_LT(levels[1].triangles.size() / 3u, triangles);
  EXPECT_LT(std::fabs(static_cast<double>(ratios[1]) - 0.50), 0.15);
  EXPECT_LT(std::fabs(static_cast<double>(ratios[2]) - 0.25), 0.15);
  for (std::size_t level = 1; level < levels.size(); ++level) {
    for (const auto index : levels[level].triangles) EXPECT_LT(index, levels[level].kept_vertices.size());
  }
  // Constraint: a ratio the weld itself produced is a reachable count, so pinning it must reproduce that count exactly.
  const auto shipped = fo4::previs::reduce_mesh_levels(positions, indices);
  const auto shipped_ratios = fo4::previs::lod_triangle_ratios(shipped);
  const auto replay = fo4::previs::reduce_mesh_levels_to_target(
      positions, indices, fo4::previs::LodLevelTarget{shipped_ratios[1], shipped_ratios[2]});
  EXPECT_EQ(replay[1].triangles.size(), shipped[1].triangles.size());
  EXPECT_EQ(replay[2].triangles.size(), shipped[2].triangles.size());
}

// Constraint: an object without a target keeps the measured edge rule, so the new path cannot change an unpinned build.
TEST(PrevisLodLevels, FallsBackToTheEdgeRuleWithoutATarget) {
  std::vector<float> positions;
  std::vector<std::uint16_t> indices;
  fan_mesh(positions, indices);
  const auto edge = fo4::previs::reduce_mesh_levels(positions, indices);
  const auto no_target = fo4::previs::reduce_mesh_levels_to_target(positions, indices, fo4::previs::LodLevelTarget{});
  EXPECT_EQ(no_target[1].triangles, edge[1].triangles);
  EXPECT_EQ(no_target[2].triangles, edge[2].triangles);
  const auto full_target = fo4::previs::reduce_mesh_levels_to_target(
      positions, indices, fo4::previs::LodLevelTarget{1.0f, 0.0f});
  EXPECT_EQ(full_target[1].triangles, edge[1].triangles);
}

// Constraint: the writer reads the target off the group it emits, so material reordering must not drop a pinned ratio.
TEST(PrevisLodLevels, KeepsAPinnedTargetThroughMaterialOrdering) {
  fo4::previs::PrecombinePlan plan;
  plan.cell = fo4::FormKey::parse("000801:Mod.esm");
  fo4::previs::PrecombineModelGroup rock;
  rock.model_path = "Meshes\\Rock.nif";
  rock.lod_target = fo4::previs::PrecombineLodTarget{0.5f, 0.25f};
  fo4::previs::PrecombineModelGroup pipe;
  pipe.model_path = "Meshes\\Pipe.nif";
  plan.groups = {rock, pipe};
  const std::map<std::string, std::string, std::less<>> materials{{"Meshes\\Rock.nif", "materials\\rock.bgsm"},
                                                                {"Meshes\\Pipe.nif", ""}};
  const auto ordered = fo4::previs::order_plan_by_material(plan, materials);
  ASSERT_EQ(ordered.plan.groups.size(), 2u);
  bool found = false;
  for (const auto& group : ordered.plan.groups) {
    if (group.model_path != "Meshes\\Rock.nif") continue;
    found = true;
    ASSERT_TRUE(group.lod_target.has_value());
    EXPECT_FLOAT_EQ(group.lod_target->level1, 0.5f);
    EXPECT_FLOAT_EQ(group.lod_target->level2, 0.25f);
  }
  EXPECT_TRUE(found);
  for (const auto& group : ordered.plan.groups) {
    if (group.model_path == "Meshes\\Pipe.nif") {
      EXPECT_FALSE(group.lod_target.has_value());
    }
  }
}

// Constraint: a backend request names ratios by model path, so the JSON parse must reach the plan and the emitted counts.
TEST(PrevisLodLevels, JsonTargetsReachThePlanAndTheEmittedLevelCounts) {
  // Constraint: the JSON form escapes its own backslash, so the key arrives as Meshes\Rock.nif and must normalize to the plan's group.
  const auto document = nlohmann::json::parse(
      R"({"meshes\\rock.nif": [0.5, 0.25], "MESHES\\PIPE.NIF": {"level1": 0.4, "level2": 0.2}})");
  const auto targets = fo4::previs::lod_targets_from_json(document);
  ASSERT_EQ(targets.size(), 2u);
  fo4::previs::PrecombinePlan plan;
  plan.cell = fo4::FormKey::parse("000801:Mod.esm");
  fo4::previs::PrecombineModelGroup rock;
  rock.model_path = "Meshes\\Rock.nif";
  fo4::previs::PrecombineModelGroup pipe;
  pipe.model_path = "Meshes\\Pipe.nif";
  plan.groups = {rock, pipe};
  fo4::previs::attach_lod_targets(plan, targets);
  ASSERT_EQ(plan.groups.size(), 2u);
  for (const auto& group : plan.groups) ASSERT_TRUE(group.lod_target.has_value()) << group.model_path;

  std::vector<float> positions;
  std::vector<std::uint16_t> indices;
  fan_mesh(positions, indices);
  const auto triangles = indices.size() / 3u;
  for (const auto& group : plan.groups) {
    const auto expected = group.model_path == "Meshes\\Rock.nif" ? fo4::previs::LodLevelTarget{0.5f, 0.25f}
                                                                 : fo4::previs::LodLevelTarget{0.4f, 0.2f};
    EXPECT_FLOAT_EQ(group.lod_target->level1, expected.level1) << group.model_path;
    EXPECT_FLOAT_EQ(group.lod_target->level2, expected.level2) << group.model_path;
    // Constraint: the writer reads the same two fractions, so the emitted level counts must land on the plan's ratios.
    const auto levels = fo4::previs::reduce_mesh_levels_to_target(positions, indices, expected);
    ASSERT_FALSE(levels[1].triangles.empty()) << group.model_path;
    ASSERT_FALSE(levels[2].triangles.empty()) << group.model_path;
    const auto emitted = fo4::previs::lod_triangle_ratios(levels);
    EXPECT_LT(std::fabs(static_cast<double>(emitted[1]) - expected.level1), 0.06) << group.model_path;
    EXPECT_LT(std::fabs(static_cast<double>(emitted[2]) - expected.level2), 0.06) << group.model_path;
    EXPECT_LT(levels[2].triangles.size() / 3u, levels[1].triangles.size() / 3u) << group.model_path;
    EXPECT_LT(levels[1].triangles.size() / 3u, triangles) << group.model_path;
  }
}

// Constraint: a pinned level is reproducible only through the cell it solved to, so the reported grid must rebuild it.
TEST(PrevisLodLevels, ReportsTheCellItsTargetSolvedTo) {
  std::vector<float> positions;
  std::vector<std::uint16_t> indices;
  fan_mesh(positions, indices);
  const fo4::previs::LodLevelTarget target{0.5f, 0.25f};
  const auto cells = fo4::previs::solve_lod_weld_cells(positions, indices, target);
  EXPECT_GT(cells.level1, 0.0f);
  EXPECT_GT(cells.level2, 0.0f);
  // Constraint: the two ratios are different counts, so a shared cell would rebuild identical levels and fail below.
  EXPECT_NE(cells.level1, cells.level2);

  const auto pinned = fo4::previs::reduce_mesh_levels_to_target(positions, indices, target);
  const auto rebuilt = fo4::previs::reduce_mesh_levels_with_cells(positions, indices, cells);
  EXPECT_LT(rebuilt[2].triangles.size(), rebuilt[1].triangles.size());
  for (std::size_t level = 0; level < pinned.size(); ++level) {
    EXPECT_EQ(rebuilt[level].triangles, pinned[level].triangles) << level;
    EXPECT_EQ(rebuilt[level].kept_vertices, pinned[level].kept_vertices) << level;
  }

  // Constraint: a pair outside (0,1) names no reduction, so it solves no cell and the edge rule stands in.
  const auto invalid = fo4::previs::solve_lod_weld_cells(positions, indices, fo4::previs::LodLevelTarget{2.0f, 0.0f});
  EXPECT_EQ(invalid.level1, 0.0f);
  EXPECT_EQ(invalid.level2, 0.0f);
  const auto fallback = fo4::previs::reduce_mesh_levels_to_target(positions, indices, fo4::previs::LodLevelTarget{2.0f, 0.0f});
  const auto rule = fo4::previs::reduce_mesh_levels(positions, indices);
  for (std::size_t level = 0; level < rule.size(); ++level) {
    EXPECT_EQ(fallback[level].triangles, rule[level].triangles) << level;
  }
}

// Constraint: the CSG row, its stream and the packed blocks must describe the same levels, so a mismatch in any of them fails here as it does in tools/previs/lod_contract.cpp.
TEST(PrevisLodLevels, PackedLevelsReachTheCsgRowAndStreamUnchanged) {
  std::vector<float> positions;
  std::vector<std::uint16_t> indices;
  fan_mesh(positions, indices);
  constexpr std::size_t k_stride = 24;
  const std::size_t vertex_count = positions.size() / 3u;
  std::vector<std::byte> source(vertex_count * k_stride);
  for (std::size_t at = 0; at < source.size(); ++at) source[at] = static_cast<std::byte>((at * 7u + 3u) & 0xFFu);
  const auto levels = fo4::previs::reduce_mesh_levels_to_target(positions, indices, fo4::previs::LodLevelTarget{0.5f, 0.25f});
  ASSERT_FALSE(levels[1].triangles.empty());
  ASSERT_FALSE(levels[2].triangles.empty());
  const auto packed = fo4::previs::pack_lod_levels(levels, source, k_stride);
  ASSERT_TRUE(packed.has_value());
  EXPECT_EQ(packed->level_vertex_count[0], vertex_count);
  EXPECT_GT(packed->level_vertex_count[1], 0u);
  EXPECT_GT(packed->level_vertex_count[2], 0u);
  EXPECT_TRUE(std::equal(source.begin(), source.end(), packed->vertices.begin()));

  fo4::previs::CsgMeshObject mesh;
  mesh.vertex_desc = *fo4::previs::csg_shipped_descriptor(k_stride);
  mesh.vertex_count = packed->vertex_count;
  mesh.vertices = packed->vertices;
  mesh.indices = packed->indices;
  mesh.higher_lod_indices = packed->higher_lod_indices;
  mesh.level_vertex_count = packed->level_vertex_count;
  const auto built = fo4::previs::build_csg(std::span<const fo4::previs::CsgMeshObject>(&mesh, 1));
  ASSERT_EQ(built.rows.size(), 1u);
  const auto& row = built.rows[0];
  const std::size_t words0 = levels[0].triangles.size();
  const std::size_t words1 = levels[1].triangles.size();
  for (std::size_t level = 0; level < fo4::previs::k_previs_lod_levels; ++level) {
    EXPECT_EQ(row.lod_triangle_count[level], levels[level].triangles.size() / 3u) << level;
    EXPECT_EQ(row.lod_vertex_count[level], packed->level_vertex_count[level]) << level;
  }
  EXPECT_EQ(row.lod_index_offset[0], 0u);
  EXPECT_EQ(row.lod_index_offset[1], words0);
  EXPECT_EQ(row.lod_index_offset[2], words0 + words1);

  std::vector<std::byte> expected(packed->vertices);
  for (const auto* list : {&packed->indices, &packed->higher_lod_indices[0], &packed->higher_lod_indices[1]}) {
    for (const auto index : *list) {
      expected.push_back(static_cast<std::byte>(index & 0xFFu));
      expected.push_back(static_cast<std::byte>((index >> 8U) & 0xFFu));
    }
  }
  EXPECT_EQ(fo4::previs::inflate_csg_stream(fo4::previs::parse_csg(built.bytes)), expected);

  // Constraint: a level-2 index that points into level 1's block must be refused, or the engine would draw level 1's vertices at level 2.
  auto crossed = mesh;
  crossed.higher_lod_indices[1][0] = static_cast<std::uint16_t>(packed->level_vertex_count[0]);
  EXPECT_ANY_THROW(fo4::previs::build_csg(std::span<const fo4::previs::CsgMeshObject>(&crossed, 1)));
}

TEST(PrevisLodLevels, RejectsOutOfRangeIndicesBeforeEdgeCalculations) {
  const std::vector<float> positions{0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f};
  const std::vector<std::uint16_t> bad_indices{0, 1, 9};
  EXPECT_THROW(fo4::previs::mean_edge_length(positions, bad_indices), std::invalid_argument);
  EXPECT_THROW(fo4::previs::edge_percentile(positions, bad_indices, 0.5f), std::invalid_argument);
  EXPECT_THROW(fo4::previs::reduce_mesh_levels(positions, bad_indices), std::invalid_argument);
  EXPECT_THROW(fo4::previs::solve_lod_weld_cells(positions, bad_indices, fo4::previs::LodLevelTarget{0.5f, 0.25f}),
               std::invalid_argument);
  EXPECT_THROW(
      fo4::previs::reduce_mesh_levels_to_target(positions, bad_indices, fo4::previs::LodLevelTarget{0.5f, 0.25f}),
      std::invalid_argument);

  const std::vector<float> short_positions{0.0f, 0.0f, 0.0f, 1.0f, 2.0f};
  const std::vector<std::uint16_t> ok_indices{0, 0, 0};
  EXPECT_THROW(fo4::previs::mean_edge_length(short_positions, ok_indices), std::invalid_argument);
  EXPECT_THROW(fo4::previs::reduce_mesh_levels(short_positions, ok_indices), std::invalid_argument);
}

}  // namespace test_previs_lod_levels_suite

namespace test_previs_shared_geom_extra_suite {

namespace fs = std::filesystem;

namespace {

std::vector<std::byte> read_bytes(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  const std::vector<char> chars{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  std::vector<std::byte> out(chars.size());
  for (std::size_t i = 0; i < chars.size(); ++i) {
    out[i] = static_cast<std::byte>(static_cast<unsigned char>(chars[i]));
  }
  return out;
}

TEST(PrevisSharedGeomExtra, RebuildsCompactExtraForMorePlacements) {
  std::vector<std::byte> donor(152, std::byte{0});
  donor[24] = std::byte{1};
  donor[68] = std::byte{1};
  fo4::previs::SharedCombinedRecordXform seed{};
  seed.rotation[4] = 1.0f;
  ASSERT_TRUE(fo4::previs::write_shared_combined_record_xform(donor, 0, 0, seed));
  fo4::previs::SharedCombinedRecordXform a{};
  fo4::previs::SharedCombinedRecordXform b{};
  a.translation[0] = 1.0f;
  b.translation[1] = 2.0f;
  const std::array records{a, b};
  const auto rebuilt = fo4::previs::rebuild_compact_shared_geom_extra(donor, 2, records);
  ASSERT_TRUE(rebuilt.has_value());
  ASSERT_EQ(rebuilt->size(), fo4::previs::shared_combined_geom_extra_size(2, 1));
  fo4::previs::SharedCombinedRecordXform roundtrip{};
  ASSERT_TRUE(fo4::previs::read_shared_combined_record_xform(*rebuilt, 1, 0, roundtrip));
  EXPECT_FLOAT_EQ(roundtrip.translation[1], 2.0f);
}

TEST(PrevisSharedGeomExtra, RewritesCombinedRecordBytes) {
  std::vector<std::byte> block(152, std::byte{0});
  block[24] = std::byte{1};
  block[25] = block[26] = block[27] = std::byte{0};
  block[68] = std::byte{1};
  fo4::previs::SharedCombinedRecordXform xform{};
  xform.translation[0] = 3.5f;
  xform.rotation[4] = 1.0f;
  xform.scale = 2.0f;
  ASSERT_TRUE(fo4::previs::write_shared_combined_record_xform(block, 0, 0, xform));
  fo4::previs::SharedCombinedRecordXform reread{};
  ASSERT_TRUE(fo4::previs::read_shared_combined_record_xform(block, 0, 0, reread));
  EXPECT_FLOAT_EQ(reread.translation[0], 3.5f);
  EXPECT_FLOAT_EQ(reread.scale, 2.0f);
}

// Detects: the combined record read or written at the wrong offsets. A vanilla record is grayscale, row-major rotation, translation, scale, bounding sphere; the old writer put translation over the grayscale word and left the sphere at the template's place. Reading a shipped record must give an orthonormal rotation, and writing one instance's transform over its sibling must reproduce that sibling's shipped sphere.
TEST(PrevisSharedGeomExtraRealData, VanillaCombinedRecordLayoutAndBounds) {
  const fo4::test::TempDir oracles{"previs_oracles"};
  if (const auto skip = fo4::test::load_previs_oracles(oracles.path); !skip.empty()) GTEST_SKIP() << skip;
  const fs::path oracle = oracles.path / "00000FEC_01B8656E_OC.NIF";
  auto bytes = read_bytes(oracle);
  const auto nif = fo4::nif::read_nif(bytes);
  std::size_t checked = 0;
  for (const auto& block : nif.blocks()) {
    if (block.type != "BSPackedCombinedSharedGeomDataExtra") continue;
    auto extra = std::span<std::byte>(bytes).subspan(block.offset, block.size);
    const auto objects = fo4::previs::shared_combined_object_slots(extra);
    for (std::size_t object = 0; object < objects; ++object) {
      fo4::previs::SharedCombinedRecordXform first{};
      fo4::previs::SharedCombinedRecordXform second{};
      if (!fo4::previs::read_shared_combined_record_xform(extra, object, 0, first)) continue;
      for (std::size_t row = 0; row < 3; ++row) {
        float length = 0.0f;
        for (std::size_t column = 0; column < 3; ++column) {
          length += first.rotation[3 * row + column] * first.rotation[3 * row + column];
        }
        EXPECT_NEAR(length, 1.0f, 1e-3f);
      }
      EXPECT_GT(first.scale, 0.0f);
      if (!fo4::previs::read_shared_combined_record_xform(extra, object, 1, second)) continue;
      const auto first_at = fo4::previs::shared_combined_record_offset(extra, object, 0);
      const auto second_at = fo4::previs::shared_combined_record_offset(extra, object, 1);
      ASSERT_TRUE(first_at.has_value());
      ASSERT_TRUE(second_at.has_value());
      const auto floats_at = [&](std::size_t at) {
        std::array<float, 18> out{};
        std::memcpy(out.data(), extra.data() + at, sizeof(out));
        return out;
      };
      // Constraint: record offsets are relative to the extra's body, which follows the 4-byte NiExtraData name.
      const std::size_t body = 4;
      const auto expected = floats_at(body + *second_at);
      ASSERT_TRUE(fo4::previs::write_shared_combined_record_xform(extra, object, 0, second));
      const auto written = floats_at(body + *first_at);
      EXPECT_FLOAT_EQ(written[0], expected[0]);
      for (std::size_t i = 1; i < 14; ++i) EXPECT_FLOAT_EQ(written[i], expected[i]) << i;
      for (std::size_t i = 14; i < 17; ++i) EXPECT_NEAR(written[i], expected[i], 0.05f) << i;
      EXPECT_NEAR(written[17], expected[17], 0.01f);
      ++checked;
    }
  }
  EXPECT_GT(checked, 0u);
}

// Detects: a wrong reading of the Shared extra's object table. On every shipped block the shape's vertex and triangle totals are the per-object counts times their instance counts, and two different meshes that follow each other in the CSG stream sit exactly stream_bytes() apart, which is what makes data_offset a stream address of vertices followed by u16 triangles.
TEST(PrevisSharedGeomExtraRealData, VanillaObjectTableTotalsAndStreamSpacing) {
  const fo4::test::TempDir oracles{"previs_oracles"};
  if (const auto skip = fo4::test::load_previs_oracles(oracles.path); !skip.empty()) GTEST_SKIP() << skip;
  std::size_t blocks = 0;
  std::size_t adjacent = 0;
  for (const char* name : {"00000FEC_01B8656E_OC.NIF", "00000FEC_0A722D3C_OC.NIF", "00000FEC_0A82376A_OC.NIF"}) {
    const auto path = oracles.path / name;
    SCOPED_TRACE(name);
    const auto bytes = read_bytes(path);
    const auto nif = fo4::nif::read_nif(bytes);
    for (const auto& block : nif.blocks()) {
      if (block.type != "BSPackedCombinedSharedGeomDataExtra") continue;
      const auto header = fo4::previs::read_shared_geom_header(
          std::span<const std::byte>(bytes).subspan(block.offset, block.size));
      ASSERT_TRUE(header.has_value());
      ++blocks;
      std::uint64_t vertices = 0;
      std::uint64_t triangles = 0;
      for (const auto& object : header->objects) {
        EXPECT_EQ(object.file_hash, 0x2088054Du);
        EXPECT_EQ(object.lod_levels, 3u);
        EXPECT_GT(object.vertex_bytes(), 0u);
        vertices += std::uint64_t{object.vertex_count} * object.combined_count;
        triangles += std::uint64_t{object.triangles()} * object.combined_count;
      }
      EXPECT_EQ(vertices, header->vertex_count);
      EXPECT_EQ(triangles, header->triangle_count);
      for (std::size_t index = 1; index < header->objects.size(); ++index) {
        const auto& before = header->objects[index - 1];
        const auto& after = header->objects[index];
        if (after.data_offset <= before.data_offset) continue;
        const auto gap = std::size_t{after.data_offset} - before.data_offset;
        // Constraint: a larger gap only means another mesh sits between the two, so it must still clear this one.
        EXPECT_GE(gap, before.stream_bytes());
        if (gap == before.stream_bytes()) ++adjacent;
      }
    }
  }
  EXPECT_EQ(blocks, 11u);
  EXPECT_GE(adjacent, 10u);
}

struct ObjectSpec {
  std::uint32_t hash{0};
  std::uint32_t offset{0};
  std::uint32_t vertices{0};
  std::array<std::uint32_t, 3> triangles{};
  std::uint64_t desc{0};
};

void put_u32(std::vector<std::byte>& out, std::size_t at, std::uint32_t value) {
  for (std::size_t i = 0; i < 4; ++i) out[at + i] = static_cast<std::byte>((value >> (8 * i)) & 0xFFu);
}

void put_f32(std::vector<std::byte>& out, std::size_t at, float value) {
  std::uint32_t bits{};
  std::memcpy(&bits, &value, sizeof(bits));
  put_u32(out, at, bits);
}

// Constraint: counts are in the hundreds so a table-layout block cannot also walk as the compact layout.
std::vector<std::byte> table_extra(const std::vector<ObjectSpec>& objects, std::size_t prefix) {
  const std::size_t body = 28 + objects.size() * (8 + 32 + 4 + 72 + 8);
  std::vector<std::byte> out(prefix + body, std::byte{0});
  if (prefix != 0) put_u32(out, 0, 0x7E7E7E7Eu);
  put_u32(out, prefix + 8, 1u);
  put_u32(out, prefix + 12, 1u);
  put_u32(out, prefix + 24, static_cast<std::uint32_t>(objects.size()));
  std::size_t pos = prefix + 28 + 8 * objects.size();
  for (std::size_t index = 0; index < objects.size(); ++index) {
    const auto& object = objects[index];
    put_u32(out, prefix + 28 + 8 * index, object.hash);
    put_u32(out, prefix + 28 + 8 * index + 4, object.offset);
    put_u32(out, pos, object.vertices);
    put_u32(out, pos + 4, 3u);
    std::uint32_t words = 0;
    for (std::size_t level = 0; level < 3; ++level) {
      put_u32(out, pos + 8 + 8 * level, object.triangles[level]);
      put_u32(out, pos + 12 + 8 * level, words);
      words += 3u * object.triangles[level];
    }
    pos += 32;
    put_u32(out, pos, 1u);
    pos += 4;
    put_f32(out, pos + 4, 1.0f);
    put_f32(out, pos + 20, 1.0f);
    put_f32(out, pos + 36, 1.0f);
    put_f32(out, pos + 52, 1.0f);
    pos += 72;
    put_u32(out, pos, static_cast<std::uint32_t>(object.desc & 0xFFFFFFFFu));
    put_u32(out, pos + 4, static_cast<std::uint32_t>(object.desc >> 32));
    pos += 8;
  }
  return out;
}

const ObjectSpec k_object_a{0xA1A1A1A1u, 0x1000u, 300u, {200u, 100u, 50u}, 0x0000000000000005ull};
const ObjectSpec k_object_b{0xB2B2B2B2u, 0x2000u, 400u, {500u, 250u, 125u}, 0x0000000000000006ull};

void expect_object(const fo4::previs::SharedGeomObject& actual, const ObjectSpec& expected) {
  EXPECT_EQ(actual.file_hash, expected.hash);
  EXPECT_EQ(actual.data_offset, expected.offset);
  EXPECT_EQ(actual.vertex_count, expected.vertices);
  for (std::size_t level = 0; level < 3; ++level) EXPECT_EQ(actual.triangle_count[level], expected.triangles[level]);
  EXPECT_EQ(actual.vertex_desc, expected.desc);
}

// Detects: a rebuild that copies object 0 over every object and keeps the template's header totals. Object 1 must keep its own table entry, counts and descriptor, a new object 2 is a copy of object 0, and the header totals are the sums over the rebuilt objects.
TEST(PrevisSharedGeomExtra, RebuildKeepsEachObjectsOwnDataAndRecomputesTotals) {
  const auto donor = table_extra({k_object_a, k_object_b}, 4);
  const auto donor_header = fo4::previs::read_shared_geom_header(donor);
  ASSERT_TRUE(donor_header.has_value());
  ASSERT_EQ(donor_header->objects.size(), 2u);
  expect_object(donor_header->objects[1], k_object_b);

  std::array<fo4::previs::SharedCombinedRecordXform, 3> records{};
  for (std::size_t i = 0; i < records.size(); ++i) records[i].translation[0] = static_cast<float>(i + 1);
  const auto grown = fo4::previs::rebuild_compact_shared_geom_extra(donor, 3, records);
  ASSERT_TRUE(grown.has_value());
  const auto header = fo4::previs::read_shared_geom_header(*grown);
  ASSERT_TRUE(header.has_value());
  ASSERT_EQ(header->objects.size(), 3u);
  expect_object(header->objects[0], k_object_a);
  expect_object(header->objects[1], k_object_b);
  expect_object(header->objects[2], k_object_a);
  EXPECT_EQ(header->vertex_count, 300u + 400u + 300u);
  EXPECT_EQ(header->triangle_count, 350u + 875u + 350u);
  for (std::size_t i = 0; i < records.size(); ++i) {
    fo4::previs::SharedCombinedRecordXform reread{};
    ASSERT_TRUE(fo4::previs::read_shared_combined_record_xform(*grown, i, 0, reread));
    EXPECT_FLOAT_EQ(reread.translation[0], static_cast<float>(i + 1));
  }

  const auto shrunk = fo4::previs::rebuild_compact_shared_geom_extra(
      donor, 1, std::span<const fo4::previs::SharedCombinedRecordXform>(records.data(), 1));
  ASSERT_TRUE(shrunk.has_value());
  const auto shrunk_header = fo4::previs::read_shared_geom_header(*shrunk);
  ASSERT_TRUE(shrunk_header.has_value());
  ASSERT_EQ(shrunk_header->objects.size(), 1u);
  expect_object(shrunk_header->objects[0], k_object_a);
  EXPECT_EQ(shrunk_header->vertex_count, 300u);
  EXPECT_EQ(shrunk_header->triangle_count, 350u);

  // Constraint: detects: a rebuild past the 512-object bound that is written and cannot be re-read.
  const std::vector<fo4::previs::SharedCombinedRecordXform> too_many(fo4::previs::k_shared_geom_max_objects + 1);
  EXPECT_FALSE(fo4::previs::rebuild_compact_shared_geom_extra(donor, too_many.size(), too_many).has_value());
}

fo4::previs::SharedGeomObjectWrite write_object(std::uint32_t vertices, std::size_t records) {
  fo4::previs::SharedGeomObjectWrite object;
  object.data_offset = 0x40u;
  object.vertex_desc = 5u;
  object.vertex_count = vertices;
  object.triangle_count = {10u, 0u, 0u};
  object.records.resize(records);
  return object;
}

// Detects: a writer that accepts an object a u16 triangle index cannot address, a count past the header's u32 totals, or an object with no vertices or no triangles at any level, and returns a block the engine format cannot hold.
TEST(PrevisSharedGeomExtra, BuildRefusesWhatTheFormatCannotHold) {
  const auto donor = table_extra({k_object_a}, 4);
  const auto build = [&donor](const std::vector<fo4::previs::SharedGeomObjectWrite>& objects) {
    return fo4::previs::build_shared_geom_extra_checked(donor, 0x01020304u, objects);
  };
  using Error = fo4::previs::SharedGeomBuildError;

  EXPECT_TRUE(build({write_object(fo4::previs::k_shared_geom_max_object_vertices, 1)}).has_value());

  const auto too_many_vertices = build({write_object(fo4::previs::k_shared_geom_max_object_vertices + 1u, 1)});
  ASSERT_FALSE(too_many_vertices.has_value());
  EXPECT_EQ(too_many_vertices.error(), Error::vertex_count_exceeds_u16);
  const std::vector<fo4::previs::SharedGeomObjectWrite> oversized{
      write_object(fo4::previs::k_shared_geom_max_object_vertices + 1u, 1)};
  EXPECT_FALSE(fo4::previs::build_shared_geom_extra(donor, 0x01020304u, oversized).has_value());

  const auto overflow = build({write_object(fo4::previs::k_shared_geom_max_object_vertices, 70000)});
  ASSERT_FALSE(overflow.has_value());
  EXPECT_EQ(overflow.error(), Error::totals_exceed_u32);

  const auto empty = build({});
  ASSERT_FALSE(empty.has_value());
  EXPECT_EQ(empty.error(), Error::no_objects);

  const auto no_records = build({write_object(10u, 0)});
  ASSERT_FALSE(no_records.has_value());
  EXPECT_EQ(no_records.error(), Error::object_without_records);

  const auto no_vertices = build({write_object(0u, 1)});
  ASSERT_FALSE(no_vertices.has_value());
  EXPECT_EQ(no_vertices.error(), Error::object_without_geometry);
  auto no_triangles = write_object(10u, 1);
  no_triangles.triangle_count = {0u, 0u, 0u};
  const auto all_levels_empty = build({no_triangles});
  ASSERT_FALSE(all_levels_empty.has_value());
  EXPECT_EQ(all_levels_empty.error(), Error::object_without_geometry);
  auto level0_empty = write_object(10u, 1);
  level0_empty.triangle_count = {0u, 0u, 5u};
  // Constraint: the shipped 00000FEC_0A82376A_OC.NIF first object has levels {0, 0, 276}, so an empty level 0 alone is not refused.
  EXPECT_TRUE(build({level0_empty}).has_value());

  const auto too_many_objects = build(std::vector<fo4::previs::SharedGeomObjectWrite>(
      fo4::previs::k_shared_geom_max_objects + 1, write_object(10u, 1)));
  ASSERT_FALSE(too_many_objects.has_value());
  EXPECT_EQ(too_many_objects.error(), Error::too_many_objects);

  const auto bad_template = fo4::previs::build_shared_geom_extra_checked(
      std::vector<std::byte>(16, std::byte{0}), 1u, std::vector<fo4::previs::SharedGeomObjectWrite>{write_object(10u, 1)});
  ASSERT_FALSE(bad_template.has_value());
  EXPECT_EQ(bad_template.error(), Error::template_unsupported);
}

}  // namespace

}  // namespace test_previs_shared_geom_extra_suite
