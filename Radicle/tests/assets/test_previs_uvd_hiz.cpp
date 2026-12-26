#include "fo4/previs/uvd.hpp"
#include "env_node_fixture.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/previs/ck_merge.hpp"
#include "fo4/previs/detect.hpp"
#include "support/temp_dir.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>

using namespace fo4::previs;

namespace {

using Triangles = std::vector<std::array<float, 9>>;

// Constraint: a wall on the plane x made of cells x cells squares of side step starting at low on y and z, with one square left out when hole_y and hole_z are not negative.
Triangles x_wall_grid(float x, float low, float step, int cells, int hole_y, int hole_z) {
  Triangles wall;
  for (int iy = 0; iy < cells; ++iy) {
    for (int iz = 0; iz < cells; ++iz) {
      if (iy == hole_y && iz == hole_z) continue;
      const float y0 = low + static_cast<float>(iy) * step, y1 = y0 + step;
      const float z0 = low + static_cast<float>(iz) * step, z1 = z0 + step;
      wall.push_back({x, y0, z0, x, y1, z0, x, y1, z1});
      wall.push_back({x, y0, z0, x, y1, z1, x, y0, z1});
    }
  }
  return wall;
}

// Constraint: a wall on the plane y reaching half each way on x and z.
Triangles y_wall(float y, float half) {
  return {{-half, y, -half, half, y, -half, half, y, half}, {-half, y, -half, half, y, half, -half, y, half}};
}

// Constraint: a closed box of wall triangles, two per side.
Triangles shell_triangles(const std::array<float, 6>& box) {
  const float x0 = box[0], y0 = box[1], z0 = box[2], x1 = box[3], y1 = box[4], z1 = box[5];
  return {{x1, y0, z0, x1, y1, z0, x1, y1, z1}, {x1, y0, z0, x1, y1, z1, x1, y0, z1}, {x0, y0, z0, x0, y0, z1, x0, y1, z1},
          {x0, y0, z0, x0, y1, z1, x0, y1, z0}, {x0, y1, z0, x0, y1, z1, x1, y1, z1}, {x0, y1, z0, x1, y1, z1, x1, y1, z0},
          {x0, y0, z0, x1, y0, z0, x1, y0, z1}, {x0, y0, z0, x1, y0, z1, x0, y0, z1}, {x0, y0, z1, x1, y0, z1, x1, y1, z1},
          {x0, y0, z1, x1, y1, z1, x0, y1, z1}, {x0, y0, z0, x0, y1, z0, x1, y1, z0}, {x0, y0, z0, x1, y1, z0, x1, y0, z0}};
}

using Box = std::array<float, 6>;
using Eye = std::array<float, 3>;

std::vector<std::uint8_t> hidden(const Triangles& occluders, const std::vector<Box>& boxes, const std::vector<Eye>& eyes) {
  return uvd_hiz_hidden(occluders, boxes, eyes);
}

std::vector<std::uint32_t> cull_ids(const UvdBuildInput& in) {
  std::vector<std::uint32_t> ids;
  for (const auto& object : uvd_cull_occluded(in)) ids.push_back(object.id);
  return ids;
}

// Constraint: the same integer-only generator runs in tools/previs/uvd_hiz.mjs parityScenes, and both sides must produce these flags, so the JS and C++ bakes cannot drift apart unnoticed.
std::vector<std::string> parity_flags() {
  std::uint32_t state = 2165;
  const auto ri = [&state](int lo, int hi) {
    state = (state * 1103515245u + 12345u) & 0x7fffffffu;
    return lo + static_cast<int>(state % static_cast<std::uint32_t>(hi - lo + 1));
  };
  const auto eyes = uvd_hiz_sample_points({-400, -400, -200, 400, 400, 200});
  std::vector<std::string> out;
  for (int scene = 0; scene < 6; ++scene) {
    Triangles triangles;
    for (int walls = ri(2, 6); walls > 0; --walls) {
      const int axis = ri(0, 2), at = ri(-300, 300), a0 = ri(-400, 300), a1 = a0 + ri(20, 500), b0 = ri(-400, 300), b1 = b0 + ri(20, 500);
      const auto p = [&](int u, int v) {
        std::array<float, 3> q{};
        q[static_cast<std::size_t>(axis)] = static_cast<float>(at);
        q[static_cast<std::size_t>((axis + 1) % 3)] = static_cast<float>(u);
        q[static_cast<std::size_t>((axis + 2) % 3)] = static_cast<float>(v);
        return q;
      };
      const auto tri = [](const std::array<float, 3>& a, const std::array<float, 3>& b, const std::array<float, 3>& c) {
        return std::array<float, 9>{a[0], a[1], a[2], b[0], b[1], b[2], c[0], c[1], c[2]};
      };
      triangles.push_back(tri(p(a0, b0), p(a1, b0), p(a1, b1)));
      triangles.push_back(tri(p(a0, b0), p(a1, b1), p(a0, b1)));
    }
    std::vector<Box> boxes;
    for (int count = ri(2, 6); count > 0; --count) {
      const int x = ri(-400, 380), y = ri(-400, 380), z = ri(-200, 180);
      const int sx = ri(2, 120), sy = ri(2, 120), sz = ri(2, 120);
      const Box box{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z), static_cast<float>(x + sx),
                    static_cast<float>(y + sy), static_cast<float>(z + sz)};
      boxes.push_back(box);
      if (ri(0, 1) == 0) continue;
      const auto pad = static_cast<float>(ri(2, 40));
      Triangles shell = shell_triangles({box[0] - pad, box[1] - pad, box[2] - pad, box[3] + pad, box[4] + pad, box[5] + pad});
      if (ri(0, 3) == 0) shell.erase(shell.begin() + ri(0, 11));
      triangles.insert(triangles.end(), shell.begin(), shell.end());
    }
    std::string flags;
    for (const auto flag : uvd_hiz_hidden(triangles, boxes, eyes)) flags += flag != 0 ? '1' : '0';
    out.push_back(flags);
  }
  return out;
}

const Triangles k_solid_wall = x_wall_grid(100.0f, -300.0f, 600.0f, 1, -1, -1);
const Triangles k_holed_wall = x_wall_grid(100.0f, -300.0f, 100.0f, 6, 3, 3);

}  // namespace

// Regression: a box behind a wall that fills the view must be hidden, or the bake culls nothing; a wall behind the eye must hide nothing.
TEST(PrevisUvdHiz, ABoxBehindAClosedWallIsHidden) {
  const std::vector<Eye> eyes{{0, 0, 0}};
  EXPECT_EQ(hidden(k_solid_wall, {{300, -20, -20, 340, 20, 20}}, eyes), (std::vector<std::uint8_t>{1}));
  EXPECT_EQ(hidden(k_solid_wall, {{50, -20, -20, 90, 20, 20}}, eyes), (std::vector<std::uint8_t>{0})) << "in front of the wall";
  const Triangles behind_the_eye = x_wall_grid(-100.0f, -300.0f, 600.0f, 1, -1, -1);
  EXPECT_EQ(hidden(behind_the_eye, {{300, -20, -20, 340, 20, 20}}, eyes), (std::vector<std::uint8_t>{0}));
}

// Regression: a gap several pixels wide must keep a box visible, because a hole a player can see through is what over-culling turns into a hole in the cell.
TEST(PrevisUvdHiz, AGapInTheWallKeepsTheBoxVisible) {
  const std::vector<Eye> eyes{{0, 0, 0}};
  // Constraint: the hole is y and z in 0..100 on the wall at x = 100, so from the origin it spans pixels 32..63 of the +X face; the first box lies in it and the second is far below it.
  EXPECT_EQ(hidden(k_holed_wall, {{300, 40, 40, 340, 60, 60}}, eyes), (std::vector<std::uint8_t>{0}));
  EXPECT_EQ(hidden(k_holed_wall, {{300, -250, -250, 340, -200, -200}}, eyes), (std::vector<std::uint8_t>{1}));
}

// Regression: hidden means hidden from every eye, so one eye with a line of sight must keep the object, however many others are blocked.
TEST(PrevisUvdHiz, AnObjectVisibleFromOnlyOneEyeStaysVisible) {
  const std::vector<Box> boxes{{300, 40, 40, 340, 60, 60}};
  const Eye sees_through_the_hole{0, 0, 0};
  // Constraint: from this eye the +X face shows only wall at y and z in -300..-100, so the hole is outside the view.
  const Eye blocked{0, -200, -200};
  EXPECT_EQ(hidden(k_holed_wall, boxes, {blocked}), (std::vector<std::uint8_t>{1}));
  EXPECT_EQ(hidden(k_holed_wall, boxes, {sees_through_the_hole}), (std::vector<std::uint8_t>{0}));
  EXPECT_EQ(hidden(k_holed_wall, boxes, {blocked, sees_through_the_hole}), (std::vector<std::uint8_t>{0}));
  EXPECT_EQ(hidden(k_holed_wall, boxes, {sees_through_the_hole, blocked}), (std::vector<std::uint8_t>{0}));
}

// Regression: a box across the seam of two cube faces must be judged in both, so a wall that is wide enough hides it and a narrow one does not.
TEST(PrevisUvdHiz, ABoxAcrossTwoCubeFacesNeedsAWallThatCoversBoth) {
  const std::vector<Eye> eyes{{0, 0, 0}};
  const std::vector<Box> boxes{{700, 700, -20, 800, 800, 20}};
  EXPECT_EQ(hidden(x_wall_grid(500.0f, -3000.0f, 6000.0f, 1, -1, -1), boxes, eyes), (std::vector<std::uint8_t>{1}));
  EXPECT_EQ(hidden(x_wall_grid(500.0f, -300.0f, 600.0f, 1, -1, -1), boxes, eyes), (std::vector<std::uint8_t>{0}));
  Triangles two_walls = x_wall_grid(500.0f, -300.0f, 600.0f, 1, -1, -1);
  const Triangles side = y_wall(500.0f, 3000.0f);
  two_walls.insert(two_walls.end(), side.begin(), side.end());
  EXPECT_EQ(hidden(two_walls, boxes, eyes), (std::vector<std::uint8_t>{1}));
}

// Regression: a body's own triangles lie on its box, so it must never hide itself, and an eye inside a box sees it whatever stands between.
TEST(PrevisUvdHiz, ABodyNeverHidesItselfAndAnEyeInsideAlwaysSees) {
  UvdBuildInput in;
  in.cell_box = std::array<float, 6>{-300, -300, -300, 300, 300, 300};
  in.objects.push_back({{0, 0, 0, 64, 64, 64}, 11});
  in.occluders = shell_triangles({0, 0, 0, 64, 64, 64});
  EXPECT_EQ(cull_ids(in), (std::vector<std::uint32_t>{11}));
  EXPECT_EQ(hidden(k_solid_wall, {{-10, -10, -10, 10, 10, 10}}, {{0, 0, 0}}), (std::vector<std::uint8_t>{0}));
}

// Regression: a closed shell must hide the box it encloses from eyes on every side while a box beside it stays visible, and dropping the wall that faces one eye must let that eye see in.
TEST(PrevisUvdHiz, AClosedShellHidesWhatItEncloses) {
  const std::vector<Box> boxes{{300, -20, -20, 340, 20, 20}, {400, -20, -20, 440, 20, 20}};
  const std::vector<Eye> eyes{{0, 0, 0}, {600, 0, 0}, {320, 0, 300}, {320, -300, 0}};
  const Triangles shell = shell_triangles({280, -40, -40, 360, 40, 40});
  EXPECT_EQ(hidden(shell, boxes, eyes), (std::vector<std::uint8_t>{1, 0}));
  const Triangles without_the_wall_facing_x_600(shell.begin() + 2, shell.end());
  EXPECT_EQ(hidden(without_the_wall_facing_x_600, boxes, eyes), (std::vector<std::uint8_t>{0, 0}));
  UvdBuildInput in;
  in.cell_box = std::array<float, 6>{-100, -100, -100, 100, 100, 100};
  in.objects.push_back({boxes[0], 11});
  in.objects.push_back({{300, 200, -20, 340, 240, 20}, 12});
  in.occluders = shell;
  EXPECT_EQ(cull_ids(in), (std::vector<std::uint32_t>{12}));
}

// Regression: missing or non-finite input must leave everything visible, because a bake that hides on bad data deletes geometry from the cell.
TEST(PrevisUvdHiz, MissingOrNonFiniteInputHidesNothing) {
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const std::vector<Box> boxes{{300, -20, -20, 340, 20, 20}};
  const std::vector<Eye> eyes{{0, 0, 0}};
  EXPECT_EQ(hidden({}, boxes, eyes), (std::vector<std::uint8_t>{0}));
  EXPECT_EQ(hidden(k_solid_wall, boxes, {}), (std::vector<std::uint8_t>{0}));
  EXPECT_EQ(hidden(k_solid_wall, boxes, {{nan, 0, 0}}), (std::vector<std::uint8_t>{0}));
  EXPECT_EQ(hidden({{nan, 0, 0, 100, 0, 0, 100, 10, 0}}, boxes, eyes), (std::vector<std::uint8_t>{0}));
  EXPECT_EQ(hidden(k_solid_wall, {{nan, -20, -20, 340, 20, 20}, {300, -20, -20, 340, 20, 20}}, eyes), (std::vector<std::uint8_t>{0, 1}));
  EXPECT_TRUE(hidden(k_solid_wall, {}, eyes).empty());
}

// Regression: the eye grid must include both ends of the volume, shrink to one eye for a point, stay under the cap and refuse a bad volume.
TEST(PrevisUvdHiz, SamplePointsFollowTheVolume) {
  const auto cube = uvd_hiz_sample_points({0, 0, 0, 200, 200, 200});
  ASSERT_EQ(cube.size(), 8u);
  EXPECT_EQ(cube.front(), (Eye{0, 0, 0}));
  EXPECT_EQ(cube.back(), (Eye{200, 200, 200}));
  EXPECT_EQ(uvd_hiz_sample_points({5, 5, 5, 5, 5, 5}), (std::vector<Eye>{{5, 5, 5}}));
  EXPECT_EQ(uvd_hiz_sample_points({0, 0, 0, 1000, 1000, 1000}).size(), 125u);
  EXPECT_EQ(uvd_hiz_sample_points({0, 0, 0, 100000, 100000, 100000}).size(), 864u);
  EXPECT_TRUE(uvd_hiz_sample_points({1, 0, 0, 0, 0, 0}).empty());
  EXPECT_TRUE(uvd_hiz_sample_points({std::numeric_limits<float>::quiet_NaN(), 0, 0, 1, 1, 1}).empty());
}

// Regression: the cull must keep the input order of the survivors, build a tome that lists exactly them, and give the same bytes on every run.
TEST(PrevisUvdHiz, TheCullKeepsSurvivorsInOrderAndTheTomeIsDeterministic) {
  UvdBuildInput in;
  in.cell_box = std::array<float, 6>{-100, -100, -100, 100, 100, 100};
  // Constraint: 11 and 14 stand behind the wall at x = 500, 12 stands in front of it and 13 stands on the other side of the eyes.
  in.objects.push_back({{700, -20, -20, 740, 20, 20}, 11});
  in.objects.push_back({{300, -20, -20, 340, 20, 20}, 12});
  in.objects.push_back({{700, 300, -20, 740, 340, 20}, 14});
  in.objects.push_back({{-700, -20, -20, -660, 20, 20}, 13});
  in.occluders = x_wall_grid(500.0f, -2000.0f, 4000.0f, 1, -1, -1);
  EXPECT_EQ(cull_ids(in), (std::vector<std::uint32_t>{12, 13}));

  const auto bytes = write_uvd_tome_tiled(in);
  EXPECT_TRUE(validate_uvd_tome_tiled(bytes).empty());
  EXPECT_EQ(write_uvd_tome_tiled(in), bytes);
  const auto header = decode_uvd_header(parse_uvd_tiles(bytes));
  EXPECT_EQ(header.objects.ids, (std::vector<std::uint32_t>{12, 13}));
  auto prefiltered = in;
  prefiltered.objects = uvd_cull_occluded(in);
  prefiltered.occluders.clear();
  EXPECT_EQ(write_uvd_tome_tiled(prefiltered), bytes);
  auto open = in;
  open.occluders.clear();
  EXPECT_EQ(cull_ids(open), (std::vector<std::uint32_t>{11, 12, 14, 13}));
}

// Regression: a layer between a floor and a roof with open sides must keep its object, so the eye grid has to put an eye between the slabs even in a tall volume.
TEST(PrevisUvdHiz, AnObjectBetweenTwoOpenSlabsStaysVisibleInATallVolume) {
  UvdBuildInput in;
  in.cell_box = std::array<float, 6>{-100, -100, -400, 100, 100, 400};
  in.objects.push_back({{700, -20, 180, 740, 20, 220}, 11});
  // Constraint: the eyes are at z = -400, -200, 0, 200 and 400, so only the one at 200 stands between the slabs at z = 100 and z = 300.
  in.occluders = {{-3000, -3000, 100, 3000, -3000, 100, 3000, 3000, 100}, {-3000, -3000, 100, 3000, 3000, 100, -3000, 3000, 100},
                  {-3000, -3000, 300, 3000, -3000, 300, 3000, 3000, 300}, {-3000, -3000, 300, 3000, 3000, 300, -3000, 3000, 300}};
  EXPECT_EQ(cull_ids(in), (std::vector<std::uint32_t>{11}));
}

// Regression: without a cell box the eyes come from the padded extent of the objects and occluders, which must still see a box that stands beside the wall.
TEST(PrevisUvdHiz, WithoutACellBoxTheEyesCoverTheGeometryExtent) {
  UvdBuildInput in;
  in.objects.push_back({{700, -20, -20, 740, 20, 20}, 11});
  in.occluders = x_wall_grid(500.0f, -2000.0f, 4000.0f, 1, -1, -1);
  // Constraint: the padded extent reaches x = 996 on the far side of the wall, so some eye stands behind it and sees the box.
  EXPECT_EQ(cull_ids(in), (std::vector<std::uint32_t>{11}));
}

// Regression: the JS mirror in tools/previs/uvd_hiz.mjs pins the same flags for the same scenes, so a change to either bake that the other does not copy fails one side.
TEST(PrevisUvdHiz, TheSharedParityScenesGiveTheFlagsTheJsMirrorPins) {
  EXPECT_EQ(parity_flags(), (std::vector<std::string>{"0000", "01", "000", "1010", "00", "10"}));
}

namespace ck_merge_cases {

namespace {

namespace fs = std::filesystem;
namespace en = fo4::test::envnode;

void write_file(const fs::path& path, const std::vector<std::byte>& bytes) {
  fs::create_directories(path.parent_path());
  std::ofstream out{path, std::ios::binary | std::ios::trunc};
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

std::vector<std::byte> interiors(const std::vector<std::string>& masters, std::vector<en::Node> cells) {
  return en::make_plugin(masters, {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, std::move(cells))})})});
}

en::Node cell(std::uint32_t form_id, std::vector<en::Sub> extra) {
  std::vector<en::Sub> subrecords{{"DATA", {std::byte{0x01}, std::byte{0}}}};
  subrecords.insert(subrecords.end(), extra.begin(), extra.end());
  return en::rec("CELL", form_id, std::move(subrecords));
}

const fo4::Subrecord* sub_of(const fo4::Plugin& plugin, std::uint32_t local, const char* signature) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey{plugin.key, fo4::LocalFormId{local}});
  if (record == nullptr) return nullptr;
  for (const auto& sub : record->subrecords) {
    if (sub.signature == fo4::Signature::from_string(signature)) return &sub;
  }
  return nullptr;
}

// Detects: merged precombine references that point at the wrong plugin once a master is added.
TEST(CkMerge, PrecombinedDataMovesOntoTheTargetCellsAndReferencesFollowTheNewMasters) {
  fo4::test::TempDir temp{"radicle_ck_merge"};
  write_file(temp.path / "My.esp", interiors({}, {cell(0x801, {{"PCMB", {std::byte{1}, std::byte{0}}}})}));
  fo4::previs::XcriRaw xcri{.mesh_ids = {7}, .refs = {{0x01000900, 7}, {0x00000923, 7}}};
  write_file(temp.path / "CombinedObjects.esp",
             interiors({"Other.esm"}, {cell(0x01000801, {{"PCMB", {std::byte{9}, std::byte{0}}},
                                                          {"XCRI", fo4::previs::write_xcri_bytes(xcri)}}),
                                       cell(0x01000999, {{"PCMB", {std::byte{9}, std::byte{0}}}})}));

  const auto result =
      fo4::previs::merge_ck_output(temp.path, "My.esp", fo4::previs::CkMergeKind::precombined);

  EXPECT_EQ(result.cells, 1u);
  EXPECT_EQ(result.skipped, 1u);
  EXPECT_EQ(result.added_masters, std::vector<std::string>{"Other.esm"});
  const auto merged = fo4::read_plugin_file(temp.path / "My.esp");
  const auto* pcmb = sub_of(merged, 0x801, "PCMB");
  ASSERT_NE(pcmb, nullptr);
  EXPECT_EQ(std::to_integer<int>(pcmb->data[0]), 9);
  const auto* written = sub_of(merged, 0x801, "XCRI");
  ASSERT_NE(written, nullptr);
  const auto raw = fo4::previs::parse_xcri_bytes(written->data, 131);
  ASSERT_EQ(raw.refs.size(), 2u);
  EXPECT_EQ(raw.refs[0].first, 0x01000900u);
  EXPECT_EQ(raw.refs[1].first, 0x00000923u);
}

// Detects: a previs merge that keeps a VISI stamp for a cell whose .uvd file was never written.
TEST(CkMerge, PrevisStampsAreKeptOnlyWhereTheTomeExists) {
  fo4::test::TempDir temp{"radicle_ck_previs"};
  const std::vector<std::byte> stale{std::byte{1}, std::byte{0}};
  const std::vector<std::byte> fresh{std::byte{2}, std::byte{0}};
  write_file(temp.path / "My.esp", interiors({}, {cell(0x801, {{"VISI", stale}}), cell(0x802, {{"VISI", stale}})}));
  write_file(temp.path / "PreVis.esp",
             interiors({}, {cell(0x801, {{"VISI", fresh}}), cell(0x802, {{"VISI", fresh}})}));
  write_file(fo4::previs::uvd_tome_path(temp.path, "My.esp", 0x801), {std::byte{0}});

  const auto result = fo4::previs::merge_ck_output(temp.path, "My.esp", fo4::previs::CkMergeKind::previs);

  EXPECT_EQ(result.cells, 2u);
  EXPECT_EQ(result.warnings.size(), 1u);
  const auto merged = fo4::read_plugin_file(temp.path / "My.esp");
  const auto* kept = sub_of(merged, 0x801, "VISI");
  ASSERT_NE(kept, nullptr);
  EXPECT_EQ(std::to_integer<int>(kept->data[0]), 2);
  EXPECT_EQ(sub_of(merged, 0x802, "VISI"), nullptr);
}

}  // namespace

}  // namespace ck_merge_cases
