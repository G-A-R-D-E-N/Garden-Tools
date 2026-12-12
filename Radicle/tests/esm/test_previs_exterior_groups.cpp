#include "fo4/core/error.hpp"
#include "fo4/io/sha256.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/nif_import.hpp"
#include "fo4/previs/bake_oc.hpp"
#include "fo4/previs/oc_nif_rewrite.hpp"
#include "fo4/previs/shared_geom_extra.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/terrain.hpp"
#include "fo4/previs/precombine_plan.hpp"
#include "fo4/previs/cdx.hpp"
#include "fo4/previs/csg.hpp"
#include "fo4/previs/detect.hpp"
#include "fo4/previs/interior_key.hpp"
#include "fo4/previs/stamp.hpp"
#include "fo4/previs/uvd.hpp"
#include "fo4/previs/uvd_tome.hpp"
#include "fo4/previs/xcri.hpp"
#include "fo4/core/flags.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "env_node_fixture.hpp"
#include "nif_build.hpp"
#include "plugin_bytes.hpp"
#include "previs_test_support.hpp"
#include "temp_data_dir.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <set>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Constraint: the exterior cluster layer reads OBND and the cell grid off the plan, so the planner must carry both.
TEST(PrevisPlan, CarriesObjectBoundsAndExteriorGrid) {
  namespace en = fo4::test::envnode;
  const auto world_children = static_cast<std::int32_t>(fo4::GroupType::world_children);
  const auto exterior_block = static_cast<std::int32_t>(fo4::GroupType::exterior_cell_block);
  const auto exterior_subblock = static_cast<std::int32_t>(fo4::GroupType::exterior_cell_subblock);
  const auto cell_children = static_cast<std::int32_t>(fo4::GroupType::cell_children);
  const auto cell_temporary = static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children);
  const auto placed = [](std::uint32_t form_id, std::uint32_t base) {
    return en::rec("REFR", form_id,
                   {{.signature = "NAME", .data = en::bytes_of({base})},
                    {.signature = "DATA", .data = en::floats({0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f})}});
  };
  const auto half = [](std::int16_t low, std::int16_t high) {
    return static_cast<std::uint32_t>(static_cast<std::uint16_t>(low)) |
           (static_cast<std::uint32_t>(static_cast<std::uint16_t>(high)) << 16u);
  };
  const auto bytes = en::make_plugin(
      {},
      {en::top("STAT",
               {en::rec("STAT", 0x810u,
                        {{.signature = "OBND", .data = en::bytes_of({half(-10, -20), half(-30, 10), half(20, 30)})},
                         {.signature = "MODL", .data = en::zstring("Meshes\\Rock.nif")}}),
                en::rec("STAT", 0x811u, {{.signature = "MODL", .data = en::zstring("Meshes\\Pipe.nif")}})}),
       en::top("WRLD",
               {en::rec("WRLD", 0x800u),
                en::grp(0x800u, world_children,
                        {en::grp(0u, exterior_block,
                                 {en::grp(0u, exterior_subblock,
                                          {en::rec("CELL", 0x801u,
                                                   {{.signature = "XCLC",
                                                     .data = en::bytes_of({static_cast<std::uint32_t>(-3), 2u, 0u})}}),
                                           en::grp(0x801u, cell_children,
                                                   {en::grp(0x801u, cell_temporary,
                                                            {placed(0x820u, 0x810u),
                                                             placed(0x821u, 0x811u)})})})})})})});

  fo4::test::TempDataDir dir;
  dir.write("Mod.esm", bytes, 0);
  const std::array plugin_paths = {dir.path() / "Mod.esm"};
  const auto env = fo4::env::Environment::load(std::span<const std::filesystem::path>(plugin_paths));
  const auto plan =
      fo4::previs::build_precombine_plan(env, fo4::FormKey::parse("000801:Mod.esm"), "Mod.esm", 1);
  ASSERT_TRUE(plan.has_value());
  ASSERT_TRUE(plan->grid.has_value());
  EXPECT_EQ(plan->grid->x, -3);
  EXPECT_EQ(plan->grid->y, 2);
  ASSERT_EQ(plan->groups.size(), 2u);
  EXPECT_EQ(plan->groups[0].model_path, "Meshes\\Pipe.nif");
  EXPECT_FALSE(plan->groups[0].instances.at(0).bounds.has_value());
  EXPECT_EQ(plan->groups[1].model_path, "Meshes\\Rock.nif");
  const auto& bounds = plan->groups[1].instances.at(0).bounds;
  ASSERT_TRUE(bounds.has_value());
  EXPECT_EQ(bounds->min, (std::array<std::int16_t, 3>{-10, -20, -30}));
  EXPECT_EQ(bounds->max, (std::array<std::int16_t, 3>{10, 20, 30}));
}

namespace {

// Invariant: expected values come from exterior_groups.py at bfc700ebd9 (ck_mesh_id, voxel_bitmap, bitmap_class).
fo4::previs::PrecombinePlanInstance exterior_instance(float x, float y, float z, float scale = 1.0f, bool occludes = true) {
  fo4::previs::PrecombinePlanInstance instance;
  instance.transform.x = x;
  instance.transform.y = y;
  instance.transform.z = z;
  instance.scale = scale;
  instance.occludes = occludes;
  return instance;
}

std::optional<std::uint32_t> exterior_id(const fo4::previs::PrecombinePlanInstance& instance,
                                         const std::vector<fo4::previs::ExteriorBoundSphere>& spheres,
                                         const fo4::env::CellGrid& grid = {0, 0},
                                         double land_min_height = 0.0) {
  return fo4::previs::precombine_mesh_id(instance, spheres, grid, land_min_height);
}

}  // namespace

// Constraint: detects a wrong CRC seed, final xor or byte order, or a non-zero empty class; values are zlib's via the oracle.
TEST(PrevisExteriorGroup, BitmapClassIsTheSeedZeroCrcShiftedByTwo) {
  EXPECT_EQ(fo4::previs::exterior_bitmap_class({0, 0, 0, 0, 0}), 0u);
  EXPECT_EQ(fo4::previs::exterior_bitmap_class({1, 0, 0, 0, 0}), 425316049u);
  EXPECT_EQ(fo4::previs::exterior_bitmap_class({1, 2, 4, 8, 16}), 412047964u);
  EXPECT_EQ(fo4::previs::exterior_bitmap_class({27, 27, 27, 27, 0}), 210030716u);
  EXPECT_EQ(fo4::previs::exterior_bitmap_class({27, 27, 27, 27, 27}), 759358555u);
}

// Constraint: detects: a strict compare in the cube test, a wrong voxel centre or half extent, or a wrong bit index.
TEST(PrevisExteriorGroup, VoxelBitsFollowTheInclusiveCubeTest) {
  using Bitmap = std::array<std::uint32_t, 5>;
  EXPECT_EQ(fo4::previs::exterior_voxel_bitmap({1024.0, 1024.0, 512.0}, 100.0), (Bitmap{1, 0, 0, 0, 0}));
  EXPECT_EQ(fo4::previs::exterior_voxel_bitmap({1948.0, 1024.0, 512.0}, 100.0), (Bitmap{9, 0, 0, 0, 0}));
  EXPECT_EQ(fo4::previs::exterior_voxel_bitmap({1947.5, 1024.0, 512.0}, 100.0), (Bitmap{1, 0, 0, 0, 0}));
  EXPECT_EQ(fo4::previs::exterior_voxel_bitmap({2048.0, 2048.0, 2048.0}, 100.0), (Bitmap{0, 27, 27, 0, 0}));
  EXPECT_EQ(fo4::previs::exterior_voxel_bitmap({0.0, 0.0, 0.0}, 5000.0), (Bitmap{27, 27, 27, 27, 0}));
  EXPECT_EQ(fo4::previs::exterior_voxel_bitmap({5000.0, 5000.0, 5000.0}, 10.0), (Bitmap{0, 0, 0, 0, 0}));
}

// Constraint: detects: bit 30 compared before the scale, or at <= 100 instead of < 100.
TEST(PrevisExteriorGroup, SmallObjectBitIsMergedRadiusTimesScaleUnderOneHundred) {
  const auto at = exterior_instance(1024.0f, 1024.0f, 512.0f);
  EXPECT_EQ(exterior_id(at, {{{0.0, 0.0, 0.0}, 99.9}}), 0x5959ced1u);
  EXPECT_EQ(exterior_id(at, {{{0.0, 0.0, 0.0}, 100.0}}), 0x1959ced1u);
  const auto half = exterior_instance(1024.0f, 1024.0f, 512.0f, 0.5f);
  EXPECT_EQ(exterior_id(half, {{{0.0, 0.0, 0.0}, 199.8}}), 0x5959ced1u);
  EXPECT_EQ(exterior_id(half, {{{0.0, 0.0, 0.0}, 200.0}}), 0x1959ced1u);
  const auto twice = exterior_instance(1024.0f, 1024.0f, 512.0f, 2.0f);
  EXPECT_EQ(exterior_id(twice, {{{0.0, 0.0, 0.0}, 60.0}}), 0x1959ced1u);
}

// Constraint: detects: bit 31 read from the wrong flag or set for an occluder.
TEST(PrevisExteriorGroup, NonOccluderBaseSetsBitThirtyOne) {
  const auto occluder = exterior_instance(1024.0f, 1024.0f, 512.0f);
  const auto non_occluder = exterior_instance(1024.0f, 1024.0f, 512.0f, 1.0f, false);
  EXPECT_EQ(exterior_id(occluder, {{{0.0, 0.0, 0.0}, 99.9}}), 0x5959ced1u);
  EXPECT_EQ(exterior_id(non_occluder, {{{0.0, 0.0, 0.0}, 99.9}}), 0xd959ced1u);
}

// Constraint: detects: a grid or land minimum not subtracted, a transposed rotation, an unscaled centre or a wrong merge.
TEST(PrevisExteriorGroup, BoundIsMovedIntoTheCellBeforeTheVoxelTest) {
  const auto at = exterior_instance(1024.0f, 1024.0f, 512.0f);
  const std::vector<fo4::previs::ExteriorBoundSphere> off_axis{{{1000.0, 0.0, 0.0}, 50.0}};
  EXPECT_EQ(exterior_id(at, off_axis), 0x7e2f3b7du);
  auto turned = at;
  turned.transform.rz = 1.5707964f;
  EXPECT_EQ(exterior_id(turned, off_axis), 0x5959ced1u);
  auto tilted = exterior_instance(2000.0f, 2000.0f, 1500.0f);
  tilted.transform.rx = 0.5f;
  tilted.transform.ry = 0.25f;
  tilted.transform.rz = 1.0f;
  EXPECT_EQ(exterior_id(tilted, {{{1200.0, 900.0, 400.0}, 60.0}}), 0x41831dbfu);
  const auto elsewhere = exterior_instance(5120.0f, -3072.0f, 612.0f);
  EXPECT_EQ(exterior_id(elsewhere, {{{0.0, 0.0, 0.0}, 50.0}}, {1, -1}, 100.0), 0x5959ced1u);
  const std::vector<fo4::previs::ExteriorBoundSphere> pair{{{0.0, 0.0, 0.0}, 50.0}, {{1000.0, 0.0, 0.0}, 50.0}};
  EXPECT_EQ(exterior_id(at, pair), 0x971f8cau);
  const std::vector<fo4::previs::ExteriorBoundSphere> inside{{{0.0, 0.0, 0.0}, 200.0}, {{10.0, 0.0, 0.0}, 20.0}};
  EXPECT_EQ(exterior_id(at, inside), 0x1959ced1u);
  EXPECT_FALSE(exterior_id(at, {}).has_value());
}

// Constraint: detects: grouping by model, members out of reference order, or an unbounded reference put in a group.
TEST(PrevisExteriorGroup, ReferencesGroupByTheFullMeshIdAcrossModels) {
  fo4::previs::PrecombinePlan plan;
  plan.grid = fo4::env::CellGrid{0, 0};
  const auto instance_at = [](std::uint32_t local, float x, float y, float z) {
    auto instance = exterior_instance(x, y, z);
    char key[32]{};
    std::snprintf(key, sizeof(key), "%06X:Mod.esm", static_cast<unsigned>(local));
    instance.reference = fo4::FormKey::parse(key);
    return instance;
  };
  fo4::previs::PrecombineModelGroup first;
  first.model_path = "Meshes\\A.nif";
  first.instances = {instance_at(0x10, 3072.0f, 3072.0f, 2560.0f), instance_at(0x30, 1024.0f, 1024.0f, 512.0f)};
  fo4::previs::PrecombineModelGroup second;
  second.model_path = "Meshes\\B.nif";
  second.instances = {instance_at(0x20, 1024.0f, 1024.0f, 512.0f)};
  fo4::previs::PrecombineModelGroup bare;
  bare.model_path = "Meshes\\Bare.nif";
  bare.instances = {instance_at(0x40, 1024.0f, 1024.0f, 512.0f)};
  plan.groups = {first, second, bare};
  std::vector<std::string> asked;
  fo4::previs::ExteriorGroupingSources sources;
  sources.model_spheres = [&](std::string_view model) {
    asked.emplace_back(model);
    if (model == "Meshes\\Bare.nif") return std::vector<fo4::previs::ExteriorBoundSphere>{};
    return std::vector<fo4::previs::ExteriorBoundSphere>{{{0.0, 0.0, 0.0}, 50.0}};
  };
  const auto grouping = fo4::previs::group_exterior_instances(plan, sources);
  EXPECT_EQ(asked, (std::vector<std::string>{"Meshes\\A.nif", "Meshes\\B.nif", "Meshes\\Bare.nif"}));
  ASSERT_EQ(grouping.groups.size(), 2u);
  EXPECT_EQ(grouping.groups[0].mesh_id, 0x43063b7fu);
  ASSERT_EQ(grouping.groups[0].members.size(), 1u);
  EXPECT_EQ(grouping.groups[0].members[0].instance.reference.local().value(), 0x10u);
  EXPECT_EQ(grouping.groups[1].mesh_id, 0x5959ced1u);
  ASSERT_EQ(grouping.groups[1].members.size(), 2u);
  EXPECT_EQ(grouping.groups[1].members[0].instance.reference.local().value(), 0x20u);
  EXPECT_EQ(grouping.groups[1].members[0].model_path, "Meshes\\B.nif");
  EXPECT_EQ(grouping.groups[1].members[1].instance.reference.local().value(), 0x30u);
  EXPECT_EQ(grouping.groups[1].members[1].model_path, "Meshes\\A.nif");
  ASSERT_EQ(grouping.unbounded.size(), 1u);
  EXPECT_EQ(grouping.unbounded[0].instance.reference.local().value(), 0x40u);

  plan.grid.reset();
  EXPECT_TRUE(fo4::previs::group_exterior_instances(plan, sources).groups.empty());
}

// Constraint: detects: the exterior filter leaking into the default plan, SCOL bases dropped, or a dynamic reference (XATR) kept.
TEST(PrevisPlan, ExteriorCkFilterAdmitsScolAndRefusesDynamicReferences) {
  namespace en = fo4::test::envnode;
  const auto world_children = static_cast<std::int32_t>(fo4::GroupType::world_children);
  const auto exterior_block = static_cast<std::int32_t>(fo4::GroupType::exterior_cell_block);
  const auto exterior_subblock = static_cast<std::int32_t>(fo4::GroupType::exterior_cell_subblock);
  const auto cell_children = static_cast<std::int32_t>(fo4::GroupType::cell_children);
  const auto cell_temporary = static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children);
  const auto placed = [](std::uint32_t form_id, std::uint32_t base, bool dynamic) {
    std::vector<en::Sub> subs{
        {.signature = "NAME", .data = en::bytes_of({base})},
        {.signature = "DATA", .data = en::floats({0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f})}};
    if (dynamic) subs.push_back({.signature = "XATR", .data = en::bytes_of({0u})});
    return en::rec("REFR", form_id, subs);
  };
  const auto bytes = en::make_plugin(
      {},
      {en::top("STAT", {en::rec("STAT", 0x810u, {{.signature = "MODL", .data = en::zstring("Meshes\\Rock.nif")}})}),
       en::top("SCOL", {en::rec("SCOL", 0x812u, {{.signature = "MODL", .data = en::zstring("Meshes\\Scol.nif")}})}),
       en::top("WRLD",
               {en::rec("WRLD", 0x800u),
                en::grp(0x800u, world_children,
                        {en::grp(0u, exterior_block,
                                 {en::grp(0u, exterior_subblock,
                                          {en::rec("CELL", 0x801u,
                                                   {{.signature = "XCLC",
                                                     .data = en::bytes_of({static_cast<std::uint32_t>(-3), 2u, 0u})}}),
                                           en::grp(0x801u, cell_children,
                                                   {en::grp(0x801u, cell_temporary,
                                                            {placed(0x820u, 0x810u, false),
                                                             placed(0x821u, 0x810u, true),
                                                             placed(0x822u, 0x812u, false)})})})})})})});

  fo4::test::TempDataDir dir;
  dir.write("Mod.esm", bytes, 0);
  const std::array plugin_paths = {dir.path() / "Mod.esm"};
  const auto env = fo4::env::Environment::load(std::span<const std::filesystem::path>(plugin_paths));
  const auto cell = fo4::FormKey::parse("000801:Mod.esm");
  const auto count = [](const fo4::previs::PrecombinePlan& plan) {
    std::size_t total = 0;
    for (const auto& group : plan.groups) total += group.instances.size();
    return total;
  };
  const auto plain = fo4::previs::build_precombine_plan(env, cell, "Mod.esm", 1);
  ASSERT_TRUE(plain.has_value());
  EXPECT_EQ(plain->groups.size(), 1u);
  EXPECT_EQ(count(*plain), 2u);
  const auto filtered = fo4::previs::build_precombine_plan(env, cell, "Mod.esm", 1, {}, true);
  ASSERT_TRUE(filtered.has_value());
  ASSERT_EQ(filtered->groups.size(), 2u);
  EXPECT_EQ(filtered->groups[0].model_path, "Meshes\\Rock.nif");
  ASSERT_EQ(filtered->groups[0].instances.size(), 1u);
  EXPECT_EQ(filtered->groups[0].instances[0].reference.local().value(), 0x820u);
  EXPECT_EQ(filtered->groups[1].model_path, "Meshes\\Scol.nif");
  EXPECT_EQ(count(*filtered), 2u);
}

// Constraint: detects: the x8 height scale applied twice, the row-start accumulation lost, or a cell without LAND not giving 0.
TEST(PrevisExteriorGroup, LandMinimumIsTheLowestDecodedHeightOrZero) {
  namespace en = fo4::test::envnode;
  const auto world_children = static_cast<std::int32_t>(fo4::GroupType::world_children);
  const auto exterior_block = static_cast<std::int32_t>(fo4::GroupType::exterior_cell_block);
  const auto exterior_subblock = static_cast<std::int32_t>(fo4::GroupType::exterior_cell_subblock);
  const auto cell_children = static_cast<std::int32_t>(fo4::GroupType::cell_children);
  const auto cell_temporary = static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children);
  auto vhgt = en::floats({10.0f});
  for (std::size_t index = 0; index < fo4::env::k_land_vertices + 3; ++index) vhgt.push_back(std::byte{0});
  vhgt[4 + 40] = static_cast<std::byte>(static_cast<std::int8_t>(-5));
  vhgt[4 + 0] = static_cast<std::byte>(static_cast<std::int8_t>(-3));
  const auto grid = [](std::int32_t x, std::int32_t y) {
    return en::bytes_of({static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y), 0u});
  };
  const auto bytes = en::make_plugin(
      {},
      {en::top("WRLD",
               {en::rec("WRLD", 0x800u),
                en::grp(0x800u, world_children,
                        {en::grp(0u, exterior_block,
                                 {en::grp(0u, exterior_subblock,
                                          {en::rec("CELL", 0x801u, {{.signature = "XCLC", .data = grid(0, 0)}}),
                                           en::grp(0x801u, cell_children,
                                                   {en::grp(0x801u, cell_temporary,
                                                            {en::rec("LAND", 0x830u, {{.signature = "VHGT", .data = vhgt}})})}),
                                           en::rec("CELL", 0x802u, {{.signature = "XCLC", .data = grid(1, 0)}})})})})})});
  fo4::test::TempDataDir dir;
  dir.write("Mod.esm", bytes, 0);
  const std::array plugin_paths = {dir.path() / "Mod.esm"};
  const auto env = fo4::env::Environment::load(std::span<const std::filesystem::path>(plugin_paths));
  EXPECT_EQ(fo4::previs::cell_land_min_height(env, fo4::FormKey::parse("000801:Mod.esm")), 16.0);
  EXPECT_EQ(fo4::previs::cell_land_min_height(env, fo4::FormKey::parse("000802:Mod.esm")), 0.0);
}

// Detects: replacing a cell's kind-6 block through merge_cdx_row would keep only the last row; the block must replace every old row of its (form, key), keep other kinds and the file ascending, and refuse rows with mixed keys.
TEST(PrevisCdx, ReplaceRowsSwapsOneKeyBlockAndKeepsTheFileSorted) {
  fo4::previs::CdxFile file;
  file.rows = {{0x00000100u, 0x3Cu, 1u, 5u}, {0x00000106u, 0x3Cu, 0x90u, 5u}, {0x00000106u, 0x3Cu, 0x91u, 5u},
               {0x00000206u, 0x3Cu, 0x92u, 6u}};
  const std::array<std::uint32_t, 3> ids{0x30u, 0x10u, 0x20u};
  const auto block = fo4::previs::build_exterior_oc_cdx_rows(0x3Cu, 5u, {0, 1}, ids);
  fo4::previs::replace_cdx_rows(file, block);
  ASSERT_EQ(file.rows.size(), 5u);
  EXPECT_EQ(file.rows[0].key, 0x00000100u);
  for (std::size_t i = 0; i < 3; ++i) {
    EXPECT_EQ(file.rows[1 + i].key, 0x00000106u);
    EXPECT_EQ(file.rows[1 + i].value, 0x10u * (i + 1));
  }
  EXPECT_EQ(file.rows[4].key, 0x00000206u);
  EXPECT_TRUE(fo4::previs::validate_cdx(fo4::previs::write_cdx(file)).empty());

  fo4::previs::CdxFile fresh;
  fo4::previs::replace_cdx_rows(fresh, block);
  EXPECT_EQ(fresh.rows.size(), 3u);
  fo4::previs::replace_cdx_rows(fresh, {});
  EXPECT_EQ(fresh.rows.size(), 3u);

  std::vector<fo4::previs::CdxRow> mixed{block[0], block[1]};
  mixed[1].key += 0x100u;
  EXPECT_THROW(fo4::previs::replace_cdx_rows(fresh, mixed), std::invalid_argument);
}

// Detects: an exterior XCRI built with one id per plan group; every reference must carry its own mesh id, rows sorted by reference word, ids ascending and unique, and a reference outside the grouping must get no pair.
TEST(PrevisPlan, XcriFromExteriorGroupingPairsEachReferenceWithItsOwnId) {
  const auto member = [](std::string_view model, std::string_view reference) {
    fo4::previs::PrecombineMeshMember out;
    out.model_path = std::string(model);
    out.instance.reference = fo4::FormKey::parse(reference);
    return out;
  };
  fo4::previs::ExteriorGrouping grouping;
  grouping.groups.push_back({0x10u, {member("Meshes\\Rock.nif", "000822:Mod.esm"), member("Meshes\\Pipe.nif", "000820:Mod.esm")}});
  grouping.groups.push_back({0x80000020u, {member("Meshes\\Rock.nif", "000821:Mod.esm")}});
  grouping.unbounded.push_back(member("Meshes\\Void.nif", "000823:Mod.esm"));
  const fo4::PluginFormIdContext own{.current_plugin = fo4::PluginKey::from_filename("Mod.esm"),
                                     .current_kind = fo4::PluginKind::full,
                                     .masters = {}};
  const auto xcri = fo4::previs::xcri_from_exterior_grouping(grouping, own);
  EXPECT_EQ(xcri.mesh_ids, (std::vector<std::uint32_t>{0x10u, 0x80000020u}));
  const std::vector<std::pair<std::uint32_t, std::uint32_t>> expected{
      {0x820u, 0x10u}, {0x821u, 0x80000020u}, {0x822u, 0x10u}};
  EXPECT_EQ(xcri.refs, expected);
}

// Detects: a kind-6 key that is not (packed grid << 8) | 6, rows not sorted by value, or an id repeated; the reader's cell lookup must find every row.
TEST(PrevisCdx, BuildsSortedKindSixRowsTheReaderFinds) {
  const std::array<std::uint32_t, 4> ids{0x30u, 0x10u, 0x20u, 0x10u};
  const auto rows = fo4::previs::build_exterior_oc_cdx_rows(0x3Cu, 0x0000A1B2u, {-35, 28}, ids);
  ASSERT_EQ(rows.size(), 3u);
  for (std::size_t i = 0; i < rows.size(); ++i) {
    EXPECT_EQ(rows[i].key, 0xFDD01C06u);
    EXPECT_EQ(rows[i].form, 0x3Cu);
    EXPECT_EQ(rows[i].value, 0x10u * (i + 1));
    EXPECT_EQ(rows[i].extra, 0x0000A1B2u);
  }
  EXPECT_EQ(fo4::previs::cdx_kind(rows[0].key), fo4::previs::k_cdx_kind_exterior_oc);
  EXPECT_FALSE(fo4::previs::cdx_kind_is_interior(rows[0].key));

  fo4::previs::CdxFile file;
  file.rows = rows;
  const auto bytes = fo4::previs::write_cdx(file);
  EXPECT_TRUE(fo4::previs::validate_cdx(bytes).empty());
  const auto parsed = fo4::previs::parse_cdx(bytes);
  const auto found = fo4::previs::find_cdx_rows(parsed, {0x3Cu, fo4::previs::encode_cdx_grid({-35, 28})});
  EXPECT_EQ(found.size(), 3u);
  EXPECT_TRUE(fo4::previs::CdxIndex(parsed).has_exterior_row(0x3Cu, {-35, 28}));
  EXPECT_FALSE(fo4::previs::CdxIndex(parsed).has_exterior_row(0x3Cu, {-35, 27}));
  EXPECT_TRUE(fo4::previs::build_exterior_oc_cdx_rows(0x3Cu, 0x1u, {0, 0}, {}).empty());
}

namespace {

fo4::env::ScolPart scol_part(std::string model, std::initializer_list<std::array<float, 7>> placements) {
  fo4::env::ScolPart part;
  part.model_path = std::move(model);
  for (const auto& values : placements) {
    part.placements.emplace_back();
    auto& placed = part.placements.back();
    placed.x = values[0];
    placed.y = values[1];
    placed.z = values[2];
    placed.rx = values[3];
    placed.ry = values[4];
    placed.rz = values[5];
    placed.scale = values[6];
  }
  return part;
}

}  // namespace

// Constraint: expected centres are scol_spheres of exterior_groups.py; detects a part order or placement order change, a transposed rotation or an unscaled centre.
TEST(PrevisExteriorGroup, ScolBoundIsEveryPartSpherePlacedByEveryPlacementInFileOrder) {
  const std::vector<fo4::env::ScolPart> parts{
      scol_part("A.nif", {{100.0f, 200.0f, 300.0f, 0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.5707964f, 2.0f}}),
      scol_part("B.nif", {{5.0f, 5.0f, 5.0f, 0.0f, 0.0f, 0.0f, 1.0f}}),
      scol_part("C.nif", {{1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.5f}}),
      scol_part("D.nif", {{0.0f, 0.0f, 0.0f, 0.5f, 0.25f, 1.0f, 1.0f}})};
  std::vector<std::string> asked;
  const auto placed = fo4::previs::scol_bound_spheres(parts, [&](std::string_view model) {
    asked.emplace_back(model);
    using Sphere = fo4::previs::ExteriorBoundSphere;
    if (model == "A.nif") return std::vector<Sphere>{{{10.0, 0.0, 0.0}, 5.0}};
    if (model == "C.nif") return std::vector<Sphere>{{{0.0, 0.0, 0.0}, 1.0}, {{1.0, 0.0, 0.0}, 1.0}};
    if (model == "D.nif") return std::vector<Sphere>{{{1200.0, 900.0, 400.0}, 60.0}};
    return std::vector<Sphere>{};
  });
  EXPECT_EQ(asked, (std::vector<std::string>{"A.nif", "B.nif", "C.nif", "D.nif"}));
  const std::vector<std::array<double, 4>> expected{{110.0, 200.0, 300.0, 5.0},
                                                    {0.0, -20.0, 0.0, 10.0},
                                                    {1.0, 1.0, 1.0, 0.5},
                                                    {1.5, 1.0, 1.0, 0.5},
                                                    {1263.0256757801587, -106.86888662451429, 896.295254585067, 60.0}};
  ASSERT_EQ(placed.size(), expected.size());
  for (std::size_t i = 0; i < expected.size(); ++i) {
    SCOPED_TRACE(i);
    for (std::size_t axis = 0; axis < 3; ++axis) EXPECT_NEAR(placed[i].centre[axis], expected[i][axis], 1e-4);
    EXPECT_NEAR(placed[i].radius, expected[i][3], 1e-9);
  }
  EXPECT_TRUE(fo4::previs::scol_bound_spheres({}, [](std::string_view) { return std::vector<fo4::previs::ExteriorBoundSphere>{}; }).empty());
}

// Constraint: detects the box test run in the transposed frame, a point not lifted by 3, an exclusive edge, or a non-recipe base refused.
TEST(PrevisExteriorGroup, WorkshopCoversRecipeBasesInsideTheRotatedBoxOnly) {
  const auto recipe = fo4::FormKey::parse("000810:Mod.esm");
  fo4::previs::ExteriorWorkshop workshop;
  workshop.items.insert(recipe);
  fo4::previs::ExteriorWorkshopBox box;
  box.centre = {1000.0, 0.0, 0.0};
  box.rotation = {{{0.0, 1.0, 0.0}, {-1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}}};
  box.half = {10.0, 100.0, 50.0};
  const double reach = std::sqrt(12600.0) + 3.0;
  box.reach_squared = reach * reach;
  workshop.boxes.push_back(box);
  EXPECT_TRUE(fo4::previs::exterior_workshop_covers(workshop, recipe, {1090.0, 8.0, -3.0}));
  EXPECT_TRUE(fo4::previs::exterior_workshop_covers(workshop, recipe, {1090.0, 10.0, -3.0}));
  EXPECT_FALSE(fo4::previs::exterior_workshop_covers(workshop, recipe, {1090.0, 12.0, -3.0}));
  EXPECT_FALSE(fo4::previs::exterior_workshop_covers(workshop, recipe, {1010.0, 90.0, -3.0}));
  EXPECT_TRUE(fo4::previs::exterior_workshop_covers(workshop, recipe, {1090.0, 8.0, 47.0}));
  EXPECT_FALSE(fo4::previs::exterior_workshop_covers(workshop, recipe, {1090.0, 8.0, 48.0}));
  EXPECT_FALSE(fo4::previs::exterior_workshop_covers(workshop, fo4::FormKey::parse("000811:Mod.esm"), {1090.0, 8.0, -3.0}));
  EXPECT_FALSE(fo4::previs::exterior_workshop_covers({}, recipe, {1090.0, 8.0, -3.0}));
}

// Constraint: expected answers are portal_hit of exterior_groups.py worked by hand; detects a dropped cosine step, a swapped axis or a transposed rotation.
TEST(PrevisInteriorKey, PortalHitFollowsTheOraclePlaneTest) {
  fo4::previs::InteriorPortal portal;
  portal.half_width = 100.0;
  portal.half_height = 50.0;
  using fo4::previs::interior_portal_hit;
  EXPECT_TRUE(interior_portal_hit(portal, {0.0, 0.0, 0.0}, 10.0));
  EXPECT_TRUE(interior_portal_hit(portal, {0.0, 10.0, 0.0}, 10.0));
  EXPECT_FALSE(interior_portal_hit(portal, {0.0, 11.0, 0.0}, 10.0));
  EXPECT_FALSE(interior_portal_hit(portal, {111.0, 0.0, 0.0}, 10.0));
  EXPECT_FALSE(interior_portal_hit(portal, {110.0, 0.0, 0.0}, 10.0));
  EXPECT_TRUE(interior_portal_hit(portal, {105.0, 0.0, 0.0}, 10.0));
  EXPECT_TRUE(interior_portal_hit(portal, {-105.0, 0.0, 0.0}, 10.0));
  EXPECT_TRUE(interior_portal_hit(portal, {0.0, 0.0, 55.0}, 10.0));
  EXPECT_FALSE(interior_portal_hit(portal, {0.0, 0.0, 61.0}, 10.0));
  EXPECT_FALSE(interior_portal_hit(portal, {0.0, 0.0, 0.0}, 0.0));
  portal.transform.rz = 1.5707964f;
  EXPECT_TRUE(interior_portal_hit(portal, {0.0, 105.0, 0.0}, 10.0));
  EXPECT_FALSE(interior_portal_hit(portal, {105.0, 0.0, 0.0}, 10.0));
}

// Constraint: detects a room box tested in the world frame (untransposed rotation) or an exclusive edge.
TEST(PrevisInteriorKey, RoomContainsIsInclusiveInTheRoomFrame) {
  fo4::previs::InteriorRoom room;
  room.transform.x = 100.0f;
  room.transform.y = 200.0f;
  room.transform.z = 300.0f;
  room.extent = {10.0, 20.0, 30.0};
  EXPECT_TRUE(fo4::previs::interior_room_contains(room, {110.0, 180.0, 330.0}));
  EXPECT_FALSE(fo4::previs::interior_room_contains(room, {110.001, 180.0, 330.0}));
  room.transform.rz = 1.5707964f;
  EXPECT_FALSE(fo4::previs::interior_room_contains(room, {100.0, 215.0, 300.0}));
  EXPECT_TRUE(fo4::previs::interior_room_contains(room, {115.0, 200.0, 300.0}));
}

namespace {

fo4::previs::InteriorRoom make_room(std::uint32_t id, std::uint16_t flags, std::vector<std::uint32_t> links, double x = 0.0,
                                    double half = 50.0) {
  fo4::previs::InteriorRoom room;
  room.id = id;
  room.flags = flags;
  room.links = std::move(links);
  room.transform.x = static_cast<float>(x);
  room.extent = {half, half, half};
  return room;
}

}  // namespace

// Constraint: detects a depth first walk, a first-listed rather than nearest flagged room, a cycle that never ends, or a link to a non-room followed.
TEST(PrevisInteriorKey, RoomResolvesBreadthFirstThroughLinksToTheNearestFlaggedRoom) {
  fo4::previs::InteriorLayout layout;
  layout.rooms = {make_room(10, 0, {20}),     make_room(20, 0, {30, 99}), make_room(30, 1, {}),
                  make_room(40, 1, {}),       make_room(50, 0, {60, 70}), make_room(60, 0, {80}),
                  make_room(70, 1, {}),       make_room(80, 1, {}),       make_room(95, 0, {}),
                  make_room(96, 0, {97}),     make_room(97, 0, {96})};
  const auto resolve = [&](std::vector<std::uint32_t> contained) {
    return fo4::previs::interior_resolve_room(layout, contained);
  };
  EXPECT_EQ(resolve({10}), 30u);
  EXPECT_EQ(resolve({10, 40}), 40u);
  EXPECT_EQ(resolve({40, 30}), 30u);
  EXPECT_EQ(resolve({50}), 70u);
  EXPECT_EQ(resolve({95}), 95u);
  EXPECT_EQ(resolve({96}), 96u);
  EXPECT_EQ(resolve({97, 96}), 96u);
  const std::vector<std::uint32_t> mixed{20, 10, 40, 30};
  EXPECT_EQ(fo4::previs::interior_first_room(layout, mixed), 30u);
  const std::vector<std::uint32_t> unflagged{20, 10};
  EXPECT_EQ(fo4::previs::interior_first_room(layout, unflagged), 10u);
}

// Constraint: values are the oracle's key (floor, clear 9 bits, wrap to u32, float, CRC seed 0 shifted by 2); negative coordinates detect a missing wrap.
TEST(PrevisInteriorKey, HashIdFloorsMasksAndWrapsEachAxis) {
  EXPECT_EQ(fo4::previs::interior_hash_id({1000.5, -3.2, 700.0}, true), 0x2ab3fad1u);
  EXPECT_EQ(fo4::previs::interior_hash_id({1000.5, -3.2, 700.0}, false), 0xaab3fad1u);
  EXPECT_EQ(fo4::previs::interior_hash_id({-1.0, -600.0, 2000.0}, true), 0x04603547u);
  EXPECT_EQ(fo4::previs::interior_hash_id({1000.9, -3.9, 767.9}, true), fo4::previs::interior_hash_id({512.0, -512.0, 512.0}, true));
}

// Constraint: detects a portal outranking a directly resolved room, a portal that does not serve the resolved room counted, or a double hit not falling back.
TEST(PrevisInteriorKey, KeyPrefersASinglePortalThenTheResolvedRoomThenTheHash) {
  using fo4::previs::InteriorKeyKind;
  const auto portal_at = [](std::uint32_t id, std::uint32_t first, std::uint32_t second) {
    fo4::previs::InteriorPortal portal;
    portal.id = id;
    portal.half_width = 1000.0;
    portal.half_height = 1000.0;
    portal.rooms = {first, second};
    return portal;
  };
  const fo4::previs::ExteriorBoundSphere bound{{0.0, 0.0, 0.0}, 10.0};

  fo4::previs::InteriorLayout direct;
  direct.rooms = {make_room(10, 1, {})};
  direct.portals = {portal_at(500, 10, 11)};
  const auto in_flagged = fo4::previs::interior_key(direct, bound, true);
  EXPECT_EQ(in_flagged.kind, InteriorKeyKind::room);
  EXPECT_EQ(in_flagged.id, 10u);

  fo4::previs::InteriorLayout open;
  open.portals = {portal_at(500, 10, 11)};
  const auto outside = fo4::previs::interior_key(open, bound, true);
  EXPECT_EQ(outside.kind, InteriorKeyKind::portal);
  EXPECT_EQ(outside.id, 500u);
  open.portals.push_back(portal_at(501, 10, 11));
  const auto doubled = fo4::previs::interior_key(open, bound, false);
  EXPECT_EQ(doubled.kind, InteriorKeyKind::spatial_hash);
  EXPECT_EQ(doubled.id, fo4::previs::interior_hash_id(bound.centre, false));

  fo4::previs::InteriorLayout linked;
  linked.rooms = {make_room(20, 0, {30}), make_room(30, 1, {}, 5000.0, 10.0), make_room(31, 0, {30}, 7000.0, 1.0),
                  make_room(32, 0, {}, 8000.0, 1.0)};
  linked.portals = {portal_at(600, 20, 99), portal_at(601, 31, 32), portal_at(602, 40, 41)};
  const auto only = [&](std::initializer_list<std::size_t> kept) {
    auto layout = linked;
    layout.portals.clear();
    for (const auto index : kept) layout.portals.push_back(linked.portals[index]);
    return fo4::previs::interior_key(layout, bound, true);
  };
  EXPECT_EQ(only({0}).kind, InteriorKeyKind::portal);
  EXPECT_EQ(only({0}).id, 600u);
  EXPECT_EQ(only({1}).kind, InteriorKeyKind::portal);
  EXPECT_EQ(only({1}).id, 601u);
  const auto unrelated = only({2});
  EXPECT_EQ(unrelated.kind, InteriorKeyKind::room);
  EXPECT_EQ(unrelated.id, 30u);
  const auto two = only({0, 1});
  EXPECT_EQ(two.kind, InteriorKeyKind::room);
  EXPECT_EQ(two.id, 30u);
}

// Constraint: detects a refused model grouped anyway, a controlled SCOL part ignored, SCOL parts not used for the bound, or the own-model fallback lost.
TEST(PrevisExteriorGroup, GroupingRefusesAnimatedModelsAndBoundsScolByItsParts) {
  fo4::previs::PrecombinePlan plan;
  plan.grid = fo4::env::CellGrid{0, 0};
  const auto instance_at = [](std::uint32_t local, std::vector<fo4::env::ScolPart> parts = {}) {
    auto instance = exterior_instance(1024.0f, 1024.0f, 512.0f);
    char key[32]{};
    std::snprintf(key, sizeof(key), "%06X:Mod.esm", static_cast<unsigned>(local));
    instance.reference = fo4::FormKey::parse(key);
    instance.scol_parts = std::move(parts);
    return instance;
  };
  const auto group_of = [](std::string model, std::vector<fo4::previs::PrecombinePlanInstance> instances) {
    fo4::previs::PrecombineModelGroup group;
    group.model_path = std::move(model);
    group.instances = std::move(instances);
    return group;
  };
  const auto at_origin = [](std::string model) { return scol_part(std::move(model), {{0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f}}); };
  plan.groups = {group_of("Meshes\\Anim.nif", {instance_at(0x10)}),
                 group_of("Meshes\\Wired.nif", {instance_at(0x20)}),
                 group_of("Meshes\\Plain.nif", {instance_at(0x30)}),
                 group_of("Meshes\\Scol.nif",
                          {instance_at(0x40, {at_origin("Meshes\\PartCtl.nif")}),
                           instance_at(0x41, {at_origin("Meshes\\PartA.nif")}),
                           instance_at(0x42, {at_origin("Meshes\\Empty.nif")})})};
  std::vector<std::string> traits_asked;
  fo4::previs::ExteriorGroupingSources sources;
  sources.model_spheres = [](std::string_view model) {
    using Sphere = fo4::previs::ExteriorBoundSphere;
    if (model == "Meshes\\Scol.nif") return std::vector<Sphere>{{{0.0, 0.0, 0.0}, 500.0}};
    if (model == "Meshes\\Empty.nif" || model == "Meshes\\PartCtl.nif") return std::vector<Sphere>{};
    return std::vector<Sphere>{{{0.0, 0.0, 0.0}, 50.0}};
  };
  sources.model_traits = [&](std::string_view model) {
    traits_asked.emplace_back(model);
    fo4::previs::ExteriorModelTraits traits;
    if (model == "Meshes\\Anim.nif") traits.animated = true;
    if (model == "Meshes\\Wired.nif") traits.constrained = true;
    if (model == "Meshes\\PartCtl.nif") traits.controlled = traits.animated = true;
    return traits;
  };
  const auto grouping = fo4::previs::group_exterior_instances(plan, sources);
  std::ranges::sort(traits_asked);
  EXPECT_EQ(traits_asked, (std::vector<std::string>{"Meshes\\Anim.nif", "Meshes\\Empty.nif", "Meshes\\PartA.nif",
                                                     "Meshes\\PartCtl.nif", "Meshes\\Plain.nif", "Meshes\\Scol.nif",
                                                     "Meshes\\Wired.nif"}));
  std::vector<std::uint32_t> refused;
  for (const auto& member : grouping.refused) refused.push_back(member.instance.reference.local().value());
  EXPECT_EQ(refused, (std::vector<std::uint32_t>{0x10u, 0x20u, 0x40u}));
  EXPECT_TRUE(grouping.unbounded.empty());
  ASSERT_EQ(grouping.groups.size(), 2u);
  EXPECT_EQ(grouping.groups[0].mesh_id, 0x1959ced1u);
  ASSERT_EQ(grouping.groups[0].members.size(), 1u);
  EXPECT_EQ(grouping.groups[0].members[0].instance.reference.local().value(), 0x42u);
  EXPECT_EQ(grouping.groups[1].mesh_id, 0x5959ced1u);
  ASSERT_EQ(grouping.groups[1].members.size(), 2u);
  EXPECT_EQ(grouping.groups[1].members[0].instance.reference.local().value(), 0x30u);
  EXPECT_EQ(grouping.groups[1].members[1].instance.reference.local().value(), 0x41u);
}

// Constraint: detects a controller, billboard or particle block name matched by equality rather than substring, animated not implied by controlled, or a bad NIF not giving empty facts.
TEST(PrevisExteriorGroup, ModelFactsReadSpheresAndTheOraclesBlockNameTests) {
  const fo4::nif::Transform moved{{10.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 1.0f};
  const auto build = [&](std::string extra_type) {
    std::vector<nif_build::Block> blocks;
    blocks.push_back(nif_build::named_node_block("NiNode", 0, fo4::nif::Transform{}, {1}));
    blocks.push_back(nif_build::shape_with_refs("BSTriShape", 1, moved, nif_build::k_full, 16, -1, -1, -1,
                                                nif_build::triangle_vertices(), {0, 1, 2}, {1.0f, 2.0f, 3.0f, 4.0f}));
    if (!extra_type.empty()) blocks.push_back(nif_build::Block{std::move(extra_type), {std::byte{0}, std::byte{0}, std::byte{0}, std::byte{0}}});
    return nif_build::build_nif({"Root", "Shape"}, blocks, {0});
  };
  const auto plain = fo4::previs::exterior_model_facts(build(""));
  ASSERT_EQ(plain.spheres.size(), 1u);
  EXPECT_NEAR(plain.spheres[0].centre[0], 11.0, 1e-6);
  EXPECT_NEAR(plain.spheres[0].centre[1], 2.0, 1e-6);
  EXPECT_NEAR(plain.spheres[0].centre[2], 3.0, 1e-6);
  EXPECT_NEAR(plain.spheres[0].radius, 4.0, 1e-6);
  EXPECT_FALSE(plain.traits.animated);
  EXPECT_FALSE(plain.traits.controlled);
  EXPECT_FALSE(plain.traits.constrained);
  for (const char* type : {"NiTransformController", "NiFloatInterpolator", "NiPSysData"}) {
    SCOPED_TRACE(type);
    const auto facts = fo4::previs::exterior_model_facts(build(type));
    EXPECT_TRUE(facts.traits.controlled);
    EXPECT_TRUE(facts.traits.animated);
  }
  {
    const auto facts = fo4::previs::exterior_model_facts(build("BSBehaviorGraphExtraData"));
    EXPECT_FALSE(facts.traits.controlled);
    EXPECT_TRUE(facts.traits.animated);
  }
  const std::vector<std::byte> garbage(16, std::byte{0x41});
  const auto broken = fo4::previs::exterior_model_facts(garbage);
  EXPECT_TRUE(broken.spheres.empty());
  EXPECT_FALSE(broken.traits.animated);
}

// Constraint: detects XRGD still refusing, an XLKR other than the first ignored, the ignored MultirefLOD keyword counted as a link, the marker flag unread, a recipe list or primitive box not applied, or a persistent reference admitted while linked to or outside the cell grid.
TEST(PrevisPlan, ExteriorCkFilterFollowsTheOracleEligibilityRules) {
  namespace en = fo4::test::envnode;
  const auto world_children = static_cast<std::int32_t>(fo4::GroupType::world_children);
  const auto exterior_block = static_cast<std::int32_t>(fo4::GroupType::exterior_cell_block);
  const auto exterior_subblock = static_cast<std::int32_t>(fo4::GroupType::exterior_cell_subblock);
  const auto cell_children = static_cast<std::int32_t>(fo4::GroupType::cell_children);
  const auto cell_temporary = static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children);
  const auto cell_persistent = static_cast<std::int32_t>(fo4::GroupType::cell_persistent_children);
  const auto stat = [](std::uint32_t form_id, const char* model, std::uint32_t flags = 0) {
    return en::rec("STAT", form_id, {{.signature = "MODL", .data = en::zstring(model)}}, flags);
  };
  const auto link = [](std::uint32_t keyword) { return en::Sub{.signature = "XLKR", .data = en::bytes_of({keyword, 0u})}; };
  const auto placed = [](std::uint32_t form_id, std::uint32_t base, float x, std::vector<en::Sub> extra = {}) {
    std::vector<en::Sub> subs{{.signature = "NAME", .data = en::bytes_of({base})},
                              {.signature = "DATA", .data = en::floats({x, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f})}};
    subs.insert(subs.end(), extra.begin(), extra.end());
    return en::rec("REFR", form_id, subs);
  };
  const en::Sub location_type{.signature = "XLRT", .data = en::bytes_of({0u})};
  const en::Sub emitter{.signature = "XEMI", .data = en::bytes_of({0u})};
  const en::Sub ragdoll{.signature = "XRGD", .data = en::bytes_of({0u})};
  const en::Sub primitive{.signature = "XPRM", .data = en::floats({100.0f, 100.0f, 100.0f})};
  const auto bytes = en::make_plugin(
      {},
      {en::top("STAT", {stat(0x810u, "Meshes\\Rock.nif"), stat(0x811u, "Meshes\\Pebble.nif"), stat(0x812u, "Meshes\\Prim.nif"),
                        stat(0x813u, "Meshes\\Marker.nif", 0x00800000u)}),
       en::top("KYWD", {en::rec("KYWD", 0x900u, {{.signature = "EDID", .data = en::zstring("WorkshopLinkedPrimitive")}})}),
       en::top("FLST", {en::rec("FLST", 0x831u, {{.signature = "LNAM", .data = en::bytes_of({0x811u})}})}),
       en::top("COBJ", {en::rec("COBJ", 0x830u, {{.signature = "CNAM", .data = en::bytes_of({0x810u})}}),
                        en::rec("COBJ", 0x832u, {{.signature = "CNAM", .data = en::bytes_of({0x831u})}})}),
       en::top("WRLD",
               {en::rec("WRLD", 0x800u),
                en::grp(0x800u, world_children,
                        {en::rec("CELL", 0x802u),
                         en::grp(0x802u, cell_children,
                                 {en::grp(0x802u, cell_persistent,
                                          {placed(0x850u, 0x810u, 3000.0f), placed(0x851u, 0x810u, 3000.0f),
                                           placed(0x852u, 0x810u, 9000.0f)})}),
                         en::grp(0u, exterior_block,
                                 {en::grp(0u, exterior_subblock,
                                          {en::rec("CELL", 0x801u, {{.signature = "XCLC", .data = en::bytes_of({0u, 0u, 0u})}}),
                                           en::grp(0x801u, cell_children,
                                                   {en::grp(0x801u, cell_temporary,
                                                            {placed(0x820u, 0x810u, 5000.0f),
                                                             placed(0x821u, 0x810u, 5000.0f, {ragdoll}),
                                                             placed(0x822u, 0x810u, 5000.0f, {link(0x777u)}),
                                                             placed(0x823u, 0x810u, 5000.0f, {link(0x195411u)}),
                                                             placed(0x824u, 0x810u, 5000.0f, {location_type}),
                                                             placed(0x825u, 0x810u, 5000.0f, {emitter}),
                                                             placed(0x826u, 0x813u, 5000.0f),
                                                             placed(0x827u, 0x810u, 1000.0f),
                                                             placed(0x828u, 0x811u, 1000.0f),
                                                             placed(0x829u, 0x810u, 5000.0f, {link(0x195411u), link(0x777u)}),
                                                             placed(0x82Au, 0x811u, 5000.0f),
                                                             placed(0x840u, 0x812u, 1000.0f, {primitive, link(0x900u)}),
                                                             placed(0x841u, 0x811u, 5000.0f,
                                                                    {{.signature = "XLKR", .data = en::bytes_of({0x777u, 0x851u})}})})})})})})})});

  fo4::test::TempDataDir dir;
  dir.write("Fallout4.esm", bytes, 0);
  const std::array plugin_paths = {dir.path() / "Fallout4.esm"};
  const auto env = fo4::env::Environment::load(std::span<const std::filesystem::path>(plugin_paths));
  const auto cell = fo4::FormKey::parse("000801:Fallout4.esm");
  const auto workshop = fo4::previs::build_exterior_workshop(env, fo4::FormKey::parse("000800:Fallout4.esm"));
  EXPECT_EQ(workshop.items.size(), 3u);
  ASSERT_EQ(workshop.boxes.size(), 1u);
  EXPECT_EQ(workshop.boxes[0].centre[0], 1000.0);
  EXPECT_EQ(workshop.boxes[0].half[2], 100.0);
  EXPECT_TRUE(workshop.link_targets.contains(fo4::FormKey::parse("000851:Fallout4.esm")));
  ASSERT_EQ(workshop.persistent_by_grid.at({0, 0}).size(), 2u);
  const auto admitted = [&](const fo4::previs::PrecombinePlan& plan) {
    std::vector<std::pair<std::string, std::vector<std::uint32_t>>> out;
    for (const auto& group : plan.groups) {
      std::vector<std::uint32_t> locals;
      for (const auto& instance : group.instances) locals.push_back(instance.reference.local().value());
      out.emplace_back(group.model_path, locals);
    }
    return out;
  };
  const std::vector<std::pair<std::string, std::vector<std::uint32_t>>> expected{
      {"Meshes\\Pebble.nif", {0x82Au}}, {"Meshes\\Rock.nif", {0x820u, 0x821u, 0x823u, 0x850u}}};
  const auto built = fo4::previs::build_precombine_plan(env, cell, "Fallout4.esm", 1, {}, true);
  ASSERT_TRUE(built.has_value());
  EXPECT_EQ(admitted(*built), expected);
  const auto shared = fo4::previs::build_precombine_plan(env, cell, "Fallout4.esm", 1, {}, true, &workshop);
  ASSERT_TRUE(shared.has_value());
  EXPECT_EQ(admitted(*shared), expected);
}

// Constraint: detects an XMBR room ignored, a named non-room used, or a portal naming only rooms of the cell counted for a reference in no room.
TEST(PrevisInteriorKey, NamedRoomWinsAndNoRoomReferencesSeeOnlyCellLevelPortals) {
  using fo4::previs::InteriorKeyKind;
  const fo4::previs::ExteriorBoundSphere bound{{0.0, 0.0, 0.0}, 10.0};
  fo4::previs::InteriorLayout layout;
  layout.rooms = {make_room(20, 1, {}), make_room(10, 1, {}, 5000.0, 10.0)};
  const auto unnamed = fo4::previs::interior_key(layout, bound, true);
  EXPECT_EQ(unnamed.kind, InteriorKeyKind::room);
  EXPECT_EQ(unnamed.id, 20u);
  EXPECT_EQ(fo4::previs::interior_key(layout, bound, true, 10).id, 10u);
  EXPECT_EQ(fo4::previs::interior_key(layout, bound, true, 99).id, 20u);

  fo4::previs::InteriorPortal portal;
  portal.id = 500;
  portal.half_width = 1000.0;
  portal.half_height = 1000.0;
  portal.rooms = {10, 11};
  fo4::previs::InteriorLayout open;
  open.portals = {portal};
  EXPECT_EQ(fo4::previs::interior_key(open, bound, true).kind, InteriorKeyKind::portal);
  open.refs = {10, 11};
  EXPECT_EQ(fo4::previs::interior_key(open, bound, true).kind, InteriorKeyKind::spatial_hash);
  open.refs = {10};
  EXPECT_EQ(fo4::previs::interior_key(open, bound, true).kind, InteriorKeyKind::portal);
}
