#include "fo4/nif/shape/slider_studio.hpp"

#include "fo4/core/error.hpp"

#include "nif_fixture.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using fo4::nif::ConformMode;
using fo4::nif::ConformOptions;
using fo4::nif::OsdFile;
using fo4::nif::OspFile;
using fo4::nif::SliderInfo;
using fo4::nif::SliderSources;
using fo4::nif::SliderWeight;
using fo4::nif::TriFile;
using fo4::nif::read_nif;
using fo4::nif::read_shape;

using Points = std::vector<std::array<float, 3>>;

const Points k_body_points{{-10.0f, -10.0f, 0.0f}, {10.0f, -10.0f, 0.0f}, {0.0f, 10.0f, 0.0f}};

std::vector<std::byte> shape_file(const std::string& name, const Points& points) {
  nif_fixture::Writer writer;
  for (const auto& point : points) {
    for (const float value : point) writer.f32(value);
    writer.f32(0.0f);
  }
  const std::vector<nif_fixture::Block> blocks{
      nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1}),
      nif_fixture::shape_block("BSTriShape", 1, fo4::nif::Transform{}, nif_fixture::k_full, 16, -1, -1, -1,
                               writer.bytes(), {0, 1, 2})};
  return nif_fixture::build_nif({"root", name}, blocks, {0});
}

std::vector<float> verts_of(const std::vector<std::byte>& bytes) { return read_shape(read_nif(bytes), 1).verts; }

OsdFile body_osd() {
  OsdFile osd;
  osd.version = 1;
  osd.sets = {{"Lift", {{0, {0.0f, 0.0f, 1.0f}}, {1, {0.0f, 0.0f, 1.0f}}, {2, {0.0f, 0.0f, 1.0f}}}},
              {"Widen", {{0, {-1.0f, 0.0f, 0.0f}}, {1, {1.0f, 0.0f, 0.0f}}}},
              {"Elsewhere", {{0, {5.0f, 5.0f, 5.0f}}}}};
  return osd;
}

OspFile body_osp() {
  return fo4::nif::parse_osp(
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?><SliderSetInfo version=\"1\"><SliderSet name=\"Body\"><Shape target=\"BodyT\">Body</Shape>"
      "<Slider name=\"Lift\" small=\"0\" big=\"100\"><Data name=\"Lift\" target=\"BodyT\" local=\"true\">Body.osd\\Lift</Data></Slider>"
      "<Slider name=\"Widen\"><Data name=\"Widen\" target=\"BodyT\" local=\"true\">Body.osd\\Widen</Data></Slider>"
      "<Slider name=\"Flipped\" invert=\"true\"><Data name=\"Lift\" target=\"BodyT\" local=\"true\">Body.osd\\Lift</Data></Slider>"
      "<Slider name=\"Ghost\"><Data name=\"Elsewhere\" target=\"OtherT\" local=\"true\">Body.osd\\Elsewhere</Data></Slider>"
      "</SliderSet></SliderSetInfo>");
}

struct Fixture {
  OspFile osp = body_osp();
  OsdFile osd = body_osd();

  SliderSources sources() const {
    SliderSources out;
    out.osp = &osp.sets.front();
    out.osd = &osd;
    out.osd_name = "Body.osd";
    return out;
  }
};

const SliderInfo* find(const std::vector<SliderInfo>& list, const std::string& name) {
  for (const auto& info : list) {
    if (info.name == name) return &info;
  }
  return nullptr;
}

ConformOptions push_out(float offset) {
  ConformOptions options;
  options.mode = ConformMode::push_out;
  options.offset = offset;
  return options;
}

}

// Must catch an invert slider being refused or listed without its flag, or one with no data for any shape being offered as usable.
TEST(SliderStudio, ListsEachSliderWithTheShapesItMovesAndWhyOneIsRefused) {
  const Fixture fixture;
  const auto list = fo4::nif::list_sliders(read_nif(shape_file("Body", k_body_points)), fixture.sources());
  ASSERT_EQ(list.size(), 4U);
  const auto* lift = find(list, "Lift");
  ASSERT_NE(lift, nullptr);
  EXPECT_EQ(lift->source, "osp");
  EXPECT_EQ(lift->shapes, std::vector<std::string>{"Body"});
  EXPECT_EQ(lift->big_value, 100.0f);
  EXPECT_TRUE(lift->refusal.empty());
  EXPECT_EQ(lift->kind, "morph");
  EXPECT_FALSE(lift->invert);
  EXPECT_TRUE(find(list, "Flipped")->refusal.empty());
  EXPECT_TRUE(find(list, "Flipped")->invert);
  EXPECT_TRUE(find(list, "Ghost")->shapes.empty());
  EXPECT_FALSE(find(list, "Ghost")->refusal.empty());
}

// Must catch only the last slider being applied, or the weight being ignored, when several sliders are set at once.
TEST(SliderStudio, SeveralSlidersAddUpAndTheInputStaysUntouched) {
  const Fixture fixture;
  const auto file = shape_file("Body", k_body_points);
  const std::vector<SliderWeight> weights{{"Lift", 0.5f}, {"Widen", 1.0f}};
  const auto result = fo4::nif::apply_sliders(read_nif(file), fixture.sources(), weights);

  const auto verts = verts_of(result.bytes);
  ASSERT_EQ(verts.size(), 9U);
  EXPECT_NEAR(verts[0], -11.0f, 1e-4f);
  EXPECT_NEAR(verts[2], 0.5f, 1e-4f);
  EXPECT_NEAR(verts[3], 11.0f, 1e-4f);
  EXPECT_NEAR(verts[5], 0.5f, 1e-4f);
  EXPECT_NEAR(verts[6], 0.0f, 1e-4f);
  EXPECT_NEAR(verts[8], 0.5f, 1e-4f);
  EXPECT_EQ(verts_of(file), (std::vector<float>{-10, -10, 0, 10, -10, 0, 0, 10, 0}));

  ASSERT_EQ(result.shapes.size(), 1U);
  const auto& change = result.shapes.front();
  EXPECT_EQ(change.name, "Body");
  EXPECT_EQ(change.moved, 3U);
  EXPECT_NEAR(change.max_move, std::sqrt(1.25f), 1e-4f);
  EXPECT_NEAR(change.before_max[2], 0.0f, 1e-6f);
  EXPECT_NEAR(change.after_max[2], 0.5f, 1e-4f);
  EXPECT_NEAR(change.after_min[0], -11.0f, 1e-4f);
}

// Must catch a zero weight rewriting the file, which would make every preview a save.
TEST(SliderStudio, AZeroWeightReturnsTheInputBytesAndReportsNoChange) {
  const Fixture fixture;
  const auto file = shape_file("Body", k_body_points);
  const auto result = fo4::nif::apply_sliders(read_nif(file), fixture.sources(), std::vector<SliderWeight>{{"Lift", 0.0f}});
  EXPECT_EQ(result.bytes, file);
  EXPECT_TRUE(result.shapes.empty());
}

// Must catch a slider with a bad weight, no data or no name being applied instead of refused.
TEST(SliderStudio, RefusesWhatItCannotApplyExactly) {
  const Fixture fixture;
  const auto nif = read_nif(shape_file("Body", k_body_points));
  const auto apply = [&](const SliderWeight& weight) {
    return fo4::nif::apply_sliders(nif, fixture.sources(), std::vector<SliderWeight>{weight});
  };
  EXPECT_THROW(apply({"Lift", 1.5f}), std::invalid_argument);
  EXPECT_THROW(apply({"Lift", -0.1f}), std::invalid_argument);
  EXPECT_THROW(apply({"Lift", std::nanf("")}), std::invalid_argument);
  EXPECT_THROW(apply({"Ghost", 0.5f}), std::invalid_argument);
  EXPECT_THROW(apply({"Missing", 0.5f}), std::invalid_argument);
}

TriFile body_tri(const Points& positions) {
  TriFile tri;
  tri.vertex_count = static_cast<std::uint32_t>(positions.size());
  for (const auto& point : positions) tri.positions.insert(tri.positions.end(), point.begin(), point.end());
  tri.morphs.push_back({"Fat", 0.5f, {2, 0, 0, 0, 0, 0, 0, 0, 4}});
  return tri;
}

// Must catch a .tri morph written into a shape whose vertices it was not made for, which would corrupt the mesh.
TEST(SliderStudio, ATriMorphMovesOnlyAShapeWithTheSameBasePositions) {
  const auto tri = body_tri(k_body_points);
  SliderSources sources;
  sources.tri = &tri;
  const auto file = shape_file("Body", k_body_points);
  const auto list = fo4::nif::list_sliders(read_nif(file), sources);
  ASSERT_EQ(list.size(), 1U);
  EXPECT_EQ(list.front().source, "tri");
  EXPECT_EQ(list.front().shapes, std::vector<std::string>{"Body"});

  const auto result = fo4::nif::apply_sliders(read_nif(file), sources, std::vector<SliderWeight>{{"Fat", 1.0f}});
  const auto verts = verts_of(result.bytes);
  EXPECT_NEAR(verts[0], -9.0f, 1e-4f);
  EXPECT_NEAR(verts[8], 2.0f, 1e-4f);
  EXPECT_NEAR(verts[3], 10.0f, 1e-4f);
  EXPECT_EQ(result.shapes.front().moved, 2U);

  const auto other = shape_file("Body", {{-10.0f, -10.0f, 0.0f}, {10.0f, -10.0f, 0.0f}, {0.0f, 10.0f, 3.0f}});
  EXPECT_FALSE(fo4::nif::list_sliders(read_nif(other), sources).front().refusal.empty());
  EXPECT_THROW(fo4::nif::apply_sliders(read_nif(other), sources, std::vector<SliderWeight>{{"Fat", 1.0f}}),
               std::invalid_argument);
}

// Must catch a slider present in both the .osp and the .tri being listed twice; the .osp wins, as when applying.
TEST(SliderStudio, ASliderInBothTheOspAndTheTriIsListedOnceFromTheOsp) {
  Fixture fixture;
  auto tri = body_tri(k_body_points);
  tri.morphs.front().name = "Lift";
  auto sources = fixture.sources();
  sources.tri = &tri;
  const auto list = fo4::nif::list_sliders(read_nif(shape_file("Body", k_body_points)), sources);
  std::size_t lifts = 0;
  for (const auto& info : list) {
    if (info.name == "Lift") {
      ++lifts;
      EXPECT_EQ(info.source, "osp");
    }
  }
  EXPECT_EQ(lifts, 1U);
}

// Must catch the unslid body (z 0.1) used, an outside vertex pulled in, the source changed or a result that fails to read back.
TEST(SliderStudio, ConformPushesTheOutfitOutToTheSlidBodyAndTheResultReadsBack) {
  const Fixture fixture;
  const auto body = fo4::nif::apply_sliders(read_nif(shape_file("Body", k_body_points)), fixture.sources(),
                                            std::vector<SliderWeight>{{"Lift", 0.5f}});
  const auto outfit = shape_file("Outfit", {{-1.0f, -1.0f, -1.0f}, {1.0f, -1.0f, 2.0f}, {0.0f, 1.0f, 0.25f}});
  const auto result = fo4::nif::conform_outfit(body.bytes, 1, outfit, {}, push_out(0.1f));

  const auto verts = verts_of(result.bytes);
  ASSERT_EQ(verts.size(), 9U);
  EXPECT_NEAR(verts[0], -1.0f, 1e-4f);
  EXPECT_NEAR(verts[2], 0.6f, 1e-4f);
  EXPECT_NEAR(verts[5], 2.0f, 1e-6f);
  EXPECT_NEAR(verts[8], 0.6f, 1e-4f);
  EXPECT_EQ(verts_of(outfit), (std::vector<float>{-1, -1, -1, 1, -1, 2, 0, 1, 0.25f}));
  ASSERT_EQ(result.shapes.size(), 1U);
  EXPECT_EQ(result.shapes.front().name, "Outfit");
  EXPECT_EQ(result.shapes.front().moved, 2U);
  EXPECT_NEAR(result.shapes.front().max_move, 1.6f, 1e-4f);
}

// Must catch a bad reference or target block, or an unwritable shape, being skipped instead of failing the whole conform.
TEST(SliderStudio, ConformRefusesBlocksThatAreNotShapes) {
  const auto body = shape_file("Body", k_body_points);
  const auto outfit = shape_file("Outfit", {{0.0f, 0.0f, -1.0f}, {1.0f, 0.0f, -1.0f}, {0.0f, 1.0f, -1.0f}});
  EXPECT_THROW(fo4::nif::conform_outfit(body, 0, outfit, {}, push_out(0.1f)), std::invalid_argument);
  const std::vector<std::uint32_t> node{0};
  EXPECT_THROW(fo4::nif::conform_outfit(body, 1, outfit, node, push_out(0.1f)), std::invalid_argument);
  const std::vector<std::uint32_t> past{9};
  EXPECT_THROW(fo4::nif::conform_outfit(body, 1, outfit, past, push_out(0.1f)), std::invalid_argument);
}

namespace {

const Points k_quad_points{{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}};

std::vector<std::byte> quad_file(bool with_uvs) {
  nif_fixture::Writer writer;
  const std::array<std::uint16_t, 4> half_u{0x0000, 0x3C00, 0x0000, 0x3C00};
  const std::array<std::uint16_t, 4> half_v{0x0000, 0x0000, 0x3C00, 0x3C00};
  for (std::size_t v = 0; v < k_quad_points.size(); ++v) {
    for (const float value : k_quad_points[v]) writer.f32(value);
    writer.f32(0.0f);
    if (with_uvs) {
      writer.u16(half_u[v]);
      writer.u16(half_v[v]);
    }
  }
  const auto flags = with_uvs ? nif_fixture::k_full | nif_fixture::k_has_uv : nif_fixture::k_full;
  const std::vector<nif_fixture::Block> blocks{
      nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1}),
      nif_fixture::shape_block("BSTriShape", 1, fo4::nif::Transform{}, flags, with_uvs ? 20 : 16, -1, -1, -1,
                               writer.bytes(), {0, 1, 2, 2, 1, 3}, 0, with_uvs ? std::uint64_t{4} << 8U : 0)};
  return nif_fixture::build_nif({"root", "Quad"}, blocks, {0});
}

OspFile quad_osp() {
  return fo4::nif::parse_osp(
      "<SliderSetInfo version=\"1\"><SliderSet name=\"Quad\"><Shape target=\"QuadT\">Quad</Shape>"
      "<Slider name=\"Raise\"><Data name=\"Raise\" target=\"QuadT\">Quad.osd\\Raise</Data></Slider>"
      "<Slider name=\"Shift\" uv=\"true\"><Data name=\"Shift\" target=\"QuadT\">Extra.osd\\Shift</Data></Slider>"
      "<Slider name=\"ZapCorner\" zap=\"true\"><Data name=\"ZapCorner\" target=\"QuadT\">Quad.osd\\ZapCorner</Data></Slider>"
      "<Slider name=\"ZapAll\" zap=\"true\" invert=\"true\"><Data name=\"ZapAll\" target=\"QuadT\">Quad.osd\\ZapAll</Data></Slider>"
      "</SliderSet></SliderSetInfo>");
}

struct QuadFixture {
  OspFile osp = quad_osp();
  OsdFile osd{1, {{"Raise", {{3, {0.0f, 0.0f, 1.0f}}}},
                  {"ZapCorner", {{0, {0.0f, 0.0f, 0.0f}}}},
                  {"ZapAll", {{0, {}}, {1, {}}, {2, {}}, {3, {}}}}}};
  OsdFile extra{1, {{"Shift", {{0, {0.5f, 0.25f, 0.0f}}}}}};

  SliderSources sources() const {
    SliderSources out;
    out.osp = &osp.sets.front();
    out.osd = &osd;
    out.osd_name = "Quad.osd";
    out.more_osd = {{"Extra.osd", &extra}};
    return out;
  }
};

}

// Must catch invert being ignored (z 0.25 instead of 0.75) or a full-strength invert at weight 1 still moving the body.
TEST(SliderStudio, AnInvertSliderAppliesOneMinusItsWeight) {
  const Fixture fixture;
  const auto file = shape_file("Body", k_body_points);
  const auto quarter = fo4::nif::apply_sliders(read_nif(file), fixture.sources(), std::vector<SliderWeight>{{"Flipped", 0.25f}});
  const auto verts = verts_of(quarter.bytes);
  EXPECT_NEAR(verts[2], 0.75f, 1e-5f);
  EXPECT_NEAR(verts[8], 0.75f, 1e-5f);
  const auto full = fo4::nif::apply_sliders(read_nif(file), fixture.sources(), std::vector<SliderWeight>{{"Flipped", 1.0f}});
  EXPECT_EQ(full.bytes, file);
  EXPECT_TRUE(full.shapes.empty());
}

// Must catch a uv slider moving positions instead of UVs, its data being read from the first .osd only, or the UV count lost.
TEST(SliderStudio, AUvSliderMovesTheUvsFromASecondOsdAndLeavesPositions) {
  const QuadFixture fixture;
  const auto file = quad_file(true);
  const auto list = fo4::nif::list_sliders(read_nif(file), fixture.sources());
  EXPECT_EQ(find(list, "Shift")->kind, "uv");
  EXPECT_TRUE(find(list, "Shift")->refusal.empty());
  const auto result = fo4::nif::apply_sliders(read_nif(file), fixture.sources(), std::vector<SliderWeight>{{"Shift", 0.5f}});
  const auto shape = read_shape(read_nif(result.bytes), 1);
  EXPECT_EQ(shape.verts, read_shape(read_nif(file), 1).verts);
  ASSERT_EQ(shape.uvs.size(), 8U);
  EXPECT_NEAR(shape.uvs[0], 0.25f, 1e-3f);
  EXPECT_NEAR(shape.uvs[1], 0.125f, 1e-3f);
  EXPECT_NEAR(shape.uvs[2], 1.0f, 1e-3f);
  ASSERT_EQ(result.shapes.size(), 1U);
  EXPECT_EQ(result.shapes.front().moved, 0U);
  EXPECT_EQ(result.shapes.front().uv_moved, 1U);

  const auto plain = quad_file(false);
  EXPECT_FALSE(find(fo4::nif::list_sliders(read_nif(plain), fixture.sources()), "Shift")->refusal.empty());
  EXPECT_THROW(fo4::nif::apply_sliders(read_nif(plain), fixture.sources(), std::vector<SliderWeight>{{"Shift", 0.5f}}),
               std::invalid_argument);
}

// Detects: a zap running before a morph (moving the wrong vertex), a zapped face left drawn,
// Detects: a dropped vertex kept in a plain BSTriShape, or a zap applied at a weight of 0.5 or below.
TEST(SliderStudio, AZapDropsTheFacesAndVerticesAfterTheMorphsRan) {
  const QuadFixture fixture;
  const auto file = quad_file(false);
  const std::vector<SliderWeight> weights{{"ZapCorner", 1.0f}, {"Raise", 1.0f}};
  const auto result = fo4::nif::apply_sliders(read_nif(file), fixture.sources(), weights);
  const auto shape = read_shape(read_nif(result.bytes), 1);
  EXPECT_EQ(shape.verts, (std::vector<float>{1, 0, 0, 0, 1, 0, 1, 1, 1}));
  EXPECT_EQ(shape.tris, (std::vector<std::uint16_t>{1, 0, 2}));
  ASSERT_EQ(result.shapes.size(), 1U);
  const auto& change = result.shapes.front();
  EXPECT_EQ(change.moved, 1U);
  EXPECT_EQ(change.zapped_vertices, 1U);
  EXPECT_EQ(change.removed_triangles, 1U);
  EXPECT_EQ(change.vertices_after, 3U);
  EXPECT_NEAR(change.after_min[0], 0.0f, 1e-6f);
  EXPECT_NEAR(change.after_max[2], 1.0f, 1e-6f);

  const auto off = fo4::nif::apply_sliders(read_nif(file), fixture.sources(), std::vector<SliderWeight>{{"ZapCorner", 0.0f}});
  EXPECT_EQ(off.bytes, file);
  const auto half = fo4::nif::apply_sliders(read_nif(file), fixture.sources(), std::vector<SliderWeight>{{"ZapCorner", 0.5f}});
  EXPECT_EQ(half.bytes, file);
  const auto past = fo4::nif::apply_sliders(read_nif(file), fixture.sources(), std::vector<SliderWeight>{{"ZapCorner", 0.6f}});
  ASSERT_EQ(past.shapes.size(), 1U);
  EXPECT_EQ(past.shapes.front().removed_triangles, 1U);
}

// Must catch an inverted zap at weight 0 doing nothing, or a shape whose every face is zapped losing its vertices.
TEST(SliderStudio, AZapOfEveryFaceCollapsesTheFacesAndKeepsTheVertices) {
  const QuadFixture fixture;
  const auto file = quad_file(false);
  const auto result = fo4::nif::apply_sliders(read_nif(file), fixture.sources(), std::vector<SliderWeight>{{"ZapAll", 0.0f}});
  const auto shape = read_shape(read_nif(result.bytes), 1);
  EXPECT_EQ(shape.verts.size(), 12U);
  ASSERT_EQ(shape.tris.size(), 6U);
  EXPECT_EQ(shape.tris[0], shape.tris[1]);
  EXPECT_EQ(shape.tris[1], shape.tris[2]);
  EXPECT_EQ(shape.tris[3], shape.tris[5]);
  EXPECT_EQ(result.shapes.front().removed_triangles, 2U);
  EXPECT_EQ(result.shapes.front().vertices_after, 4U);
}

constexpr std::string_view k_presets_xml =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?><SliderPresets>"
    "<Preset name=\"Curvy &amp; Tall\" set=\"Body\"><Group name=\"CBBE\"/>"
    "<SetSlider name=\"Lift\" size=\"small\" value=\"10\"/><SetSlider name=\"Lift\" size=\"big\" value=\"50\"/>"
    "<SetSlider name=\"Widen\" size=\"small\" value=\"100\"/><SetSlider name=\"Ghost\" size=\"big\" value=\"20\"/>"
    "<SetSlider name=\"Nope\" size=\"big\" value=\"30\"/></Preset>"
    "<Preset name=\"Too much\" set=\"Body\"><SetSlider name=\"Lift\" size=\"big\" value=\"150\"/></Preset>"
    "</SliderPresets>";

// Must catch a preset losing its escaped name, a size, a group or a value on the way through the writer.
TEST(SliderStudio, PresetsReadBackWhatTheWriterWroteAndASavedNameReplacesItsPreset) {
  auto presets = fo4::nif::parse_slider_presets(k_presets_xml);
  ASSERT_EQ(presets.size(), 2U);
  EXPECT_EQ(presets[0].name, "Curvy & Tall");
  EXPECT_EQ(presets[0].groups, std::vector<std::string>{"CBBE"});
  ASSERT_EQ(presets[0].values.size(), 4U);
  EXPECT_EQ(presets[0].values[0].small_value, std::optional<float>(10.0f));
  EXPECT_EQ(presets[0].values[0].big_value, std::optional<float>(50.0f));
  EXPECT_FALSE(presets[0].values[1].big_value.has_value());

  const auto again = fo4::nif::parse_slider_presets(fo4::nif::write_slider_presets(presets));
  ASSERT_EQ(again.size(), 2U);
  EXPECT_EQ(again[0].name, presets[0].name);
  EXPECT_EQ(again[0].values[0].small_value, presets[0].values[0].small_value);
  EXPECT_EQ(again[1].values[0].big_value, std::optional<float>(150.0f));

  const std::vector<SliderWeight> weights{{"Lift", 0.4f}};
  fo4::nif::put_slider_preset(presets, fo4::nif::preset_from_weights("Too much", "Body", weights, fo4::nif::PresetSize::big));
  ASSERT_EQ(presets.size(), 2U);
  EXPECT_EQ(presets[1].values.front().big_value, std::optional<float>(40.0f));
  EXPECT_THROW(fo4::nif::parse_slider_presets("<SliderSetInfo/>"), fo4::parse_error);
  EXPECT_THROW(fo4::nif::preset_from_weights("", "Body", weights, fo4::nif::PresetSize::big), std::invalid_argument);
}

// Must catch a two-size save dropping either size, or a slider set in one size only gaining a value in the other.
TEST(SliderStudio, APresetSavedWithBothSizesKeepsEachSizeAndReadsBack) {
  const std::vector<SliderWeight> small{{"Lift", 0.1f}, {"Widen", 1.0f}};
  const std::vector<SliderWeight> big{{"Lift", 0.5f}, {"Flipped", 0.25f}};
  const auto made = fo4::nif::preset_from_sizes("Both", "Body", small, big);
  const auto read = fo4::nif::parse_slider_presets(fo4::nif::write_slider_presets(std::vector{made}));
  ASSERT_EQ(read.size(), 1U);
  ASSERT_EQ(read[0].values.size(), 3U);
  EXPECT_EQ(read[0].values[0].name, "Lift");
  EXPECT_EQ(read[0].values[0].small_value, std::optional<float>(10.0f));
  EXPECT_EQ(read[0].values[0].big_value, std::optional<float>(50.0f));
  EXPECT_EQ(read[0].values[1].name, "Flipped");
  EXPECT_FALSE(read[0].values[1].small_value.has_value());
  EXPECT_EQ(read[0].values[2].name, "Widen");
  EXPECT_EQ(read[0].values[2].small_value, std::optional<float>(100.0f));
  EXPECT_FALSE(read[0].values[2].big_value.has_value());
  const std::vector<SliderWeight> bad{{"Lift", 1.5f}};
  EXPECT_THROW(fo4::nif::preset_from_sizes("Both", "Body", bad, big), std::invalid_argument);
}

// Detects: categories from a second file replacing the first, a hidden category shown, or a display name lost on merge.
TEST(SliderStudio, SliderCategoriesReadTheirSlidersAndMergeAcrossFiles) {
  auto categories = fo4::nif::parse_slider_categories(
      "\xEF\xBB\xBF<?xml version=\"1.0\" encoding=\"UTF-8\"?><SliderCategories>"
      "<Category name=\"Breasts\"><Slider name=\"Lift\" displayname=\"Breasts Lift\"/><Slider name=\"Widen\"/></Category>"
      "<Category name=\"Zaps\" defaultHidden=\"true\"><Slider name=\"Cut\"/></Category>"
      "</SliderCategories>");
  ASSERT_EQ(categories.size(), 2U);
  EXPECT_FALSE(categories[0].hidden);
  EXPECT_TRUE(categories[1].hidden);
  ASSERT_EQ(categories[0].sliders.size(), 2U);
  EXPECT_EQ(categories[0].sliders[0].display_name, "Breasts Lift");
  EXPECT_EQ(categories[0].sliders[1].display_name, "");

  fo4::nif::merge_slider_categories(
      categories, fo4::nif::parse_slider_categories("<SliderCategories><Category name=\"Breasts\">"
                                                    "<Slider name=\"Widen\" displayname=\"Breasts Width\"/>"
                                                    "<Slider name=\"Lift\" displayname=\"Other\"/><Slider name=\"Push\"/>"
                                                    "</Category><Category name=\"Legs\"><Slider name=\"Calf\"/></Category>"
                                                    "</SliderCategories>"));
  ASSERT_EQ(categories.size(), 3U);
  ASSERT_EQ(categories[0].sliders.size(), 3U);
  EXPECT_EQ(categories[0].sliders[0].display_name, "Breasts Lift");
  EXPECT_EQ(categories[0].sliders[1].display_name, "Breasts Width");
  EXPECT_EQ(categories[0].sliders[2].name, "Push");
  EXPECT_EQ(categories[2].name, "Legs");
  EXPECT_THROW(fo4::nif::parse_slider_categories("<SliderPresets/>"), fo4::parse_error);
  EXPECT_THROW(fo4::nif::parse_slider_categories("<SliderCategories><Category/></SliderCategories>"), fo4::parse_error);
}

// Detects: a preset percent read as a weight, a missing size fallback, an ignored .osp default, or an unusable slider applied instead of reported.
TEST(SliderStudio, APresetGivesEveryUsableSliderAWeightAndReportsTheRest) {
  const Fixture fixture;
  const auto nif = read_nif(shape_file("Body", k_body_points));
  const auto presets = fo4::nif::parse_slider_presets(k_presets_xml);
  const auto result = fo4::nif::preset_weights(nif, fixture.sources(), &presets[0], fo4::nif::PresetSize::big);
  std::vector<std::pair<std::string, float>> got;
  for (const auto& weight : result.weights) got.emplace_back(weight.name, weight.weight);
  EXPECT_EQ(got, (std::vector<std::pair<std::string, float>>{{"Lift", 0.5f}, {"Widen", 1.0f}, {"Flipped", 0.0f}}));
  EXPECT_EQ(result.skipped, std::vector<std::string>{"Ghost"});
  EXPECT_EQ(result.unknown, std::vector<std::string>{"Nope"});

  const auto defaults = fo4::nif::preset_weights(nif, fixture.sources(), nullptr, fo4::nif::PresetSize::big);
  ASSERT_FALSE(defaults.weights.empty());
  EXPECT_EQ(defaults.weights.front().name, "Lift");
  EXPECT_FLOAT_EQ(defaults.weights.front().weight, 1.0f);
  EXPECT_THROW(fo4::nif::preset_weights(nif, fixture.sources(), &presets[1], fo4::nif::PresetSize::big), std::invalid_argument);
}

// Must catch a per-shape DataFolder being ignored, an output without .nif, or a path that climbs out of its folder.
TEST(SliderStudio, ABuildPlanNamesTheSourceTheOsdFilesAndTheOutputInsideTheirFolders) {
  const auto osp = fo4::nif::parse_osp(
      "<SliderSetInfo version=\"1\"><SliderSet name=\"Outfit\"><DataFolder>Outfit</DataFolder>"
      "<SourceFile>Outfit.nif</SourceFile><OutputPath>meshes\\armor\\outfit</OutputPath><OutputFile>outfit</OutputFile>"
      "<Shape target=\"Top\">Top</Shape><Shape target=\"Body\" DataFolder=\"CBBE\">Body</Shape>"
      "<Slider name=\"A\"><Data target=\"Top\">Outfit.osd\\TopA</Data><Data target=\"Body\">CBBE.osd\\BodyA</Data></Slider>"
      "<Slider name=\"B\"><Data target=\"Top\">Outfit.osd\\TopB</Data></Slider>"
      "</SliderSet></SliderSetInfo>");
  const auto plan = fo4::nif::plan_set_build(osp.sets.front());
  EXPECT_EQ(plan.source_nif, "Outfit/Outfit.nif");
  EXPECT_EQ(plan.osd_files, (std::vector<std::string>{"Outfit/Outfit.osd", "CBBE/CBBE.osd"}));
  EXPECT_EQ(plan.output_nif, "meshes/armor/outfit/outfit.nif");

  auto climbing = osp.sets.front();
  climbing.output_path = "meshes\\..\\..\\Windows";
  EXPECT_THROW(fo4::nif::plan_set_build(climbing), std::invalid_argument);
  auto absolute = osp.sets.front();
  absolute.source_file = "C:\\Outfit.nif";
  EXPECT_THROW(fo4::nif::plan_set_build(absolute), std::invalid_argument);
}
