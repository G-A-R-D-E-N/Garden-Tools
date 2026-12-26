#include "fo4/archive/assets.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/shader.hpp"
#include "fo4/nif/nif.hpp"
#include "nif_build.hpp"
#include "real_data_build.hpp"
#include "real_data_plugins.hpp"
#include "real_data.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <iostream>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <vector>

using fo4::nif::Transform;
using namespace nif_build;

namespace {

Block texture_paths_block(const std::vector<std::string>& paths) {
  Writer w;
  w.u32(static_cast<std::uint32_t>(paths.size()));
  for (const auto& path : paths) w.sized(path);
  return Block{"BSShaderTextureSet", w.bytes()};
}

std::vector<std::byte> body_nif(const std::array<float, 4>& sphere, const std::vector<std::string>& textures,
                                const std::vector<std::uint16_t>& tris = {0, 1, 2},
                                const std::vector<std::byte>& vertices = triangle_vertices(),
                                const std::vector<std::string>& extra_strings = {}) {
  LightingFields lighting;
  lighting.name = 2;
  lighting.texture_set = 3;
  const std::vector<Block> blocks{
      named_node_block("NiNode", 0, Transform{}, {1}),
      shape_with_refs("BSTriShape", 1, Transform{}, k_full, 16, -1, 2, -1, vertices, tris, sphere),
      full_lighting_shader_block(lighting),
      texture_paths_block(textures),
  };
  std::vector<std::string> strings{"Root", "Body", "shaderName"};
  strings.insert(strings.end(), extra_strings.begin(), extra_strings.end());
  return build_nif(strings, blocks, {0});
}

Block sub_index_block(std::uint32_t segments, std::uint32_t total, std::uint32_t subsegments, const std::string& ssf,
                      bool shared_data = true) {
  Block shape = shape_with_refs("BSSubIndexTriShape", 1, Transform{}, k_full, 16, -1, -1, -1, triangle_vertices(),
                                {0, 1, 2}, k_triangle_sphere);
  Writer w;
  w.u32(1);
  w.u32(segments);
  w.u32(total);
  for (std::uint32_t segment = 0; segment < segments; ++segment) {
    w.u32(0);
    w.u32(1);
    w.u32(0xFFFFFFFFU);
    w.u32(subsegments);
    for (std::uint32_t sub = 0; sub < subsegments; ++sub) {
      for (int i = 0; i < 4; ++i) w.u32(0);
    }
  }
  if (segments < total && shared_data) {
    w.u32(segments);
    w.u32(total);
    for (std::uint32_t segment = 0; segment < segments; ++segment) w.u32(0);
    for (std::uint32_t entry = 0; entry < total; ++entry) {
      w.u32(entry);
      w.u32(0);
      w.u32(0);
    }
    w.u16(static_cast<std::uint16_t>(ssf.size()));
    w.text(ssf);
  }
  shape.data.insert(shape.data.end(), w.bytes().begin(), w.bytes().end());
  return shape;
}

std::vector<std::byte> sub_index_nif(std::uint32_t segments, std::uint32_t total, std::uint32_t subsegments,
                                     const std::string& ssf, bool shared_data = true) {
  return build_nif({"Root", "Body"},
                   {named_node_block("NiNode", 0, Transform{}, {1}),
                    sub_index_block(segments, total, subsegments, ssf, shared_data)},
                   {0});
}

std::vector<std::byte> skinned_zero_sphere_nif() {
  Writer vertices;
  for (const float x : {0.0f, 1.0f, 0.0f}) {
    vertices.f32(x);
    vertices.f32(0.0f);
    vertices.f32(0.0f);
    vertices.u32(0);
    for (const int weight : {0x3C00, 0, 0, 0}) vertices.u16(static_cast<std::uint16_t>(weight));
    for (int i = 0; i < 4; ++i) vertices.u8(0);
  }
  const std::vector<Block> blocks{
      named_node_block("NiNode", 0, Transform{}, {1, 3}),
      shape_with_refs("BSTriShape", 1, Transform{}, k_full | k_has_skin, 28, 2, -1, -1, vertices.bytes(), {0, 1, 2}),
      skin_instance_block(-1, {3}),
      named_node_block("NiNode", -1, Transform{}, {}),
  };
  return build_nif({"Root", "Body"}, blocks, {0});
}

std::vector<std::byte> positions_bytes(const std::vector<std::array<float, 3>>& positions) {
  Writer w;
  for (const auto& position : positions) {
    for (const float value : position) w.f32(value);
    w.u32(0);
  }
  return w.bytes();
}

constexpr std::size_t k_sphere_offset = 72;

std::array<float, 4> bounding_sphere_of(const fo4::nif::NifFile& nif, std::uint32_t block) {
  std::array<float, 4> sphere{};
  std::memcpy(sphere.data(), nif.bytes().data() + nif.blocks()[block].offset + k_sphere_offset, sizeof sphere);
  return sphere;
}

std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return text;
}

std::string sibling_path(const std::string& path, std::string_view leaf) {
  return path.substr(0, path.find_last_of("\\/") + 1) + std::string(leaf);
}

}

TEST(NifLint, AbsoluteTexturePathWithATexturesFolderIsMadeRelative) {
  const auto input = body_nif(k_triangle_sphere, {"C:\\Art\\Textures\\a_d.dds", "Textures\\a_n.dds"});
  const auto report = fo4::nif::verify_nif(fo4::nif::read_nif(input));
  ASSERT_EQ(report.checks.at(13).name, "absolute texture paths can be made relative");
  EXPECT_EQ(report.checks.at(13).failure,
            "shape 'Body' (block 1) texture 'C:\\Art\\Textures\\a_d.dds' can be made relative to 'Textures\\a_d.dds'");

  const auto fixed = fo4::nif::fix_nif(fo4::nif::read_nif(input));
  const auto shapes = fo4::nif::read_shapes(fo4::nif::read_nif(fixed));
  ASSERT_EQ(shapes.size(), 1U);
  ASSERT_EQ(shapes[0].textures.size(), 2U);
  EXPECT_EQ(shapes[0].textures[0], "Textures\\a_d.dds");
  EXPECT_EQ(shapes[0].textures[1], "Textures\\a_n.dds");
  EXPECT_EQ(fo4::nif::verify_nif(fo4::nif::read_nif(fixed)).checks.at(9).failure, "");
}

TEST(NifLint, AbsolutePathWithoutATexturesFolderIsLeftForTheRelativeCheck) {
  const auto input = body_nif(k_triangle_sphere, {"C:\\Art\\a_d.dds"});
  const auto report = fo4::nif::verify_nif(fo4::nif::read_nif(input));
  EXPECT_EQ(report.checks.at(13).failure, "");
  EXPECT_NE(report.checks.at(9).failure, "");

  const auto fixed = fo4::nif::fix_nif(fo4::nif::read_nif(input));
  const auto shapes = fo4::nif::read_shapes(fo4::nif::read_nif(fixed));
  ASSERT_EQ(shapes.size(), 1U);
  ASSERT_EQ(shapes[0].textures.size(), 1U);
  EXPECT_EQ(shapes[0].textures[0], "C:\\Art\\a_d.dds");
}

TEST(NifLint, ZeroRadiusSphereIsRefitAroundTheVertices) {
  const auto input = body_nif({}, {"Textures\\a_d.dds"});
  EXPECT_EQ(fo4::nif::verify_nif(fo4::nif::read_nif(input)).checks.at(14).failure,
            "shape 'Body' (block 1) has no bounding sphere");

  const auto fixed = fo4::nif::fix_nif(fo4::nif::read_nif(input));
  EXPECT_EQ(fo4::nif::verify_nif(fo4::nif::read_nif(fixed)).checks.at(14).failure, "");
  const auto before = fo4::nif::read_shapes(fo4::nif::read_nif(input));
  const auto after = fo4::nif::read_shapes(fo4::nif::read_nif(fixed));
  ASSERT_EQ(after.size(), 1U);
  EXPECT_EQ(after[0].verts, before[0].verts);
}

TEST(NifLint, SphereThatCannotBeRepresentedIsReportedAsNotFixable) {
  const auto repairable = body_nif({}, {"Textures\\a_d.dds"});
  EXPECT_TRUE(fo4::nif::verify_nif(fo4::nif::read_nif(repairable)).checks.at(14).fixable);

  const auto vertices = positions_bytes({{3e38f, 3e38f, 3e38f}, {-3e38f, -3e38f, -3e38f}, {0.0f, 0.0f, 0.0f}});
  const auto input = body_nif({}, {"Textures\\a_d.dds"}, {0, 1, 2}, vertices);
  const auto check = fo4::nif::verify_nif(fo4::nif::read_nif(input)).checks.at(14);
  EXPECT_EQ(check.name, "rigid shapes carry a bounding sphere");
  EXPECT_EQ(check.failure, "shape 'Body' (block 1) has no bounding sphere that fits its vertices in finite floats");
  EXPECT_FALSE(check.fixable);
}

TEST(NifLint, ApproximateSphereOnARigidShapeIsNotReported) {
  const auto input = body_nif({0.1f, 0.1f, 0.0f, 0.1f}, {"Textures\\a_d.dds"});
  EXPECT_EQ(fo4::nif::verify_nif(fo4::nif::read_nif(input)).checks.at(14).failure, "");
}

TEST(NifLint, InvalidSphereRadiusIsReportedAndRefit) {
  constexpr float quiet_nan = std::numeric_limits<float>::quiet_NaN();
  constexpr float inf = std::numeric_limits<float>::infinity();
  for (const float radius : {-1.0f, inf, quiet_nan}) {
    const auto input = body_nif({0.1f, 0.1f, 0.0f, radius}, {"Textures\\a_d.dds"});
    EXPECT_EQ(fo4::nif::verify_nif(fo4::nif::read_nif(input)).checks.at(14).failure,
              "shape 'Body' (block 1) has an invalid bounding sphere radius");
    const auto fixed = fo4::nif::read_nif(fo4::nif::fix_nif(fo4::nif::read_nif(input)));
    EXPECT_EQ(fo4::nif::verify_nif(fixed).checks.at(14).failure, "");
    const auto sphere = bounding_sphere_of(fixed, 1);
    for (std::size_t k = 0; k < sphere.size(); ++k) {
      EXPECT_FLOAT_EQ(sphere[k], k_triangle_sphere[k]) << "radius " << radius << " component " << k;
    }
  }
  for (const float centre : {quiet_nan, inf}) {
    const auto input = body_nif({centre, 0.1f, 0.0f, 1.0f}, {"Textures\\a_d.dds"});
    EXPECT_EQ(fo4::nif::verify_nif(fo4::nif::read_nif(input)).checks.at(14).failure,
              "shape 'Body' (block 1) has an invalid bounding sphere centre");
    const auto fixed = fo4::nif::read_nif(fo4::nif::fix_nif(fo4::nif::read_nif(input)));
    EXPECT_EQ(fo4::nif::verify_nif(fixed).checks.at(14).failure, "");
    const auto sphere = bounding_sphere_of(fixed, 1);
    for (std::size_t k = 0; k < sphere.size(); ++k) {
      EXPECT_FLOAT_EQ(sphere[k], k_triangle_sphere[k]) << "centre " << centre << " component " << k;
    }
  }
}

TEST(NifLint, SameSignExtremeVerticesRefitAFiniteSphere) {
  const auto input = body_nif({}, {"Textures\\a_d.dds"}, {0, 1, 2},
                              positions_bytes({{1.9e38f, 1.9e38f, 1.9e38f},
                                               {2.0e38f, 2.0e38f, 2.0e38f},
                                               {2.0e38f, 1.9e38f, 1.9e38f}}));
  const auto fixed = fo4::nif::read_nif(fo4::nif::fix_nif(fo4::nif::read_nif(input)));
  const auto sphere = bounding_sphere_of(fixed, 1);
  for (const float value : sphere) EXPECT_TRUE(std::isfinite(value));
  EXPECT_NEAR(sphere[0], 1.95e38f, 1e32f);
  EXPECT_EQ(fo4::nif::verify_nif(fixed).checks.at(14).failure, "");
}

TEST(NifLint, OppositeSignExtremeVerticesRefitAFiniteRadius) {
  const auto input = body_nif({}, {"Textures\\a_d.dds"}, {0, 1, 2},
                              positions_bytes({{-2.0e38f, 0.0f, 0.0f}, {2.0e38f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}}));
  const auto fixed = fo4::nif::read_nif(fo4::nif::fix_nif(fo4::nif::read_nif(input)));
  const auto sphere = bounding_sphere_of(fixed, 1);
  EXPECT_EQ(sphere[0], 0.0f);
  EXPECT_EQ(sphere[3], 2.0e38f);
  EXPECT_EQ(fo4::nif::verify_nif(fixed).checks.at(14).failure, "");
}

TEST(NifLint, UnrepresentableRefitSphereIsRefusedWithoutWriting) {
  const auto input = body_nif({}, {"Textures\\a_d.dds"}, {0, 1, 2},
                              positions_bytes({{-2.0e38f, -2.0e38f, -2.0e38f},
                                               {2.0e38f, 2.0e38f, 2.0e38f},
                                               {0.0f, 0.0f, 0.0f}}));
  EXPECT_EQ(fo4::nif::verify_nif(fo4::nif::read_nif(input)).checks.at(14).failure,
            "shape 'Body' (block 1) has no bounding sphere that fits its vertices in finite floats");
  EXPECT_THROW(fo4::nif::fix_nif(fo4::nif::read_nif(input)), fo4::parse_error);
}

TEST(NifLint, ZeroSphereOnASkinnedShapeIsNotReported) {
  const auto nif = fo4::nif::read_nif(skinned_zero_sphere_nif());
  EXPECT_EQ(fo4::nif::verify_nif(nif).checks.at(14).failure, "");
  EXPECT_EQ(fo4::nif::read_shapes(nif).at(0).skin_ref, 2);
}

TEST(NifLint, NonFinitePositionIsLeftOutOfTheSphereRefit) {
  constexpr float quiet_nan = std::numeric_limits<float>::quiet_NaN();
  constexpr float inf = std::numeric_limits<float>::infinity();
  const auto input = body_nif({}, {"Textures\\a_d.dds"}, {0, 1, 2},
                              positions_bytes({{0.0f, 0.0f, 0.0f},
                                               {1.0f, 0.0f, 0.0f},
                                               {0.0f, 1.0f, 0.0f},
                                               {quiet_nan, 0.0f, 0.0f},
                                               {0.0f, inf, 0.0f}}));
  const auto fixed = fo4::nif::read_nif(fo4::nif::fix_nif(fo4::nif::read_nif(input)));
  const auto sphere = bounding_sphere_of(fixed, 1);
  for (std::size_t k = 0; k < sphere.size(); ++k) EXPECT_FLOAT_EQ(sphere[k], k_triangle_sphere[k]) << "component " << k;
  EXPECT_EQ(fo4::nif::verify_nif(fixed).checks.at(14).failure, "");
}

TEST(NifLint, AllNonFinitePositionsAreNotJudgedForASphere) {
  constexpr float quiet_nan = std::numeric_limits<float>::quiet_NaN();
  const auto input = body_nif({}, {"Textures\\a_d.dds"}, {0, 1, 2},
                              positions_bytes({{quiet_nan, 0.0f, 0.0f},
                                               {0.0f, quiet_nan, 0.0f},
                                               {0.0f, 0.0f, quiet_nan}}));
  EXPECT_EQ(fo4::nif::verify_nif(fo4::nif::read_nif(input)).checks.at(14).failure, "");
  const auto fixed = fo4::nif::fix_nif(fo4::nif::read_nif(input));
  EXPECT_EQ(fo4::nif::verify_nif(fo4::nif::read_nif(fixed)).checks.at(14).failure, "");
}

TEST(NifLint, RepairsOfPathAndSphereAreIdempotent) {
  const auto once = fo4::nif::fix_nif(fo4::nif::read_nif(body_nif({}, {"C:\\Art\\Textures\\a_d.dds"})));
  const auto twice = fo4::nif::fix_nif(fo4::nif::read_nif(once));
  EXPECT_TRUE(twice == once);
}

TEST(NifLint, SelectedRepairLeavesOtherFindingsUntouched) {
  const auto original = fo4::nif::read_nif(body_nif({}, {"C:\\Art\\Textures\\a_d.dds"}, {0, 1, 2, 0, 0, 1}));
  const auto before = fo4::nif::verify_nif(original);
  ASSERT_FALSE(before.checks.at(13).failure.empty());
  ASSERT_FALSE(before.checks.at(14).failure.empty());
  ASSERT_FALSE(before.checks.at(15).failure.empty());
  const auto fixed = fo4::nif::read_nif(fo4::nif::fix_nif(original, "absolute texture paths can be made relative"));
  const auto after = fo4::nif::verify_nif(fixed);
  EXPECT_TRUE(after.checks.at(13).failure.empty());
  EXPECT_EQ(after.checks.at(14).failure, before.checks.at(14).failure);
  EXPECT_EQ(after.checks.at(15).failure, before.checks.at(15).failure);
  EXPECT_EQ(fo4::nif::read_shapes(fixed).at(0).tris, fo4::nif::read_shapes(original).at(0).tris);
  for (const auto selected : {14U, 15U}) {
    const auto single = fo4::nif::read_nif(fo4::nif::fix_nif(original, before.checks.at(selected).name));
    const auto report = fo4::nif::verify_nif(single);
    EXPECT_TRUE(report.checks.at(selected).failure.empty());
    EXPECT_EQ(report.checks.at(13).failure, before.checks.at(13).failure);
    const auto other = selected == 14U ? 15U : 14U;
    EXPECT_EQ(report.checks.at(other).failure, before.checks.at(other).failure);
  }
  EXPECT_THROW(fo4::nif::fix_nif(original, "unknown repair"), std::invalid_argument);
}

TEST(NifLint, SelectedRepairDoesNotRequireANodeRoot) {
  LightingFields lighting;
  lighting.name = 1;
  lighting.texture_set = 2;
  const auto input = build_nif({"Body", "shaderName"},
      {shape_with_refs("BSTriShape", 0, Transform{}, k_full, 16, -1, 1, -1, triangle_vertices(), {0, 1, 2}, k_triangle_sphere),
       full_lighting_shader_block(lighting), texture_paths_block({"C:\\Art\\Textures\\a_d.dds"})}, {0});
  const auto original = fo4::nif::read_nif(input);
  const auto fixed = fo4::nif::read_nif(fo4::nif::fix_nif(original, "absolute texture paths can be made relative"));
  EXPECT_EQ(fo4::nif::read_shapes(fixed).at(0).textures.at(0), "Textures\\a_d.dds");
}

TEST(NifLint, TruncatedOrphanTextureSetRefusesTheTargetedRepair) {
  Writer count_past_block;
  count_past_block.u32(2);
  count_past_block.sized("C:\\Art\\a_d.dds");
  Writer length_past_block;
  length_past_block.u32(1);
  length_past_block.u32(40);
  length_past_block.text("C:\\Art");
  for (const auto& texture_set : {count_past_block.bytes(), length_past_block.bytes()}) {
    const auto input = build_nif({"Root"},
                                 {named_node_block("NiNode", 0, Transform{}, {}), Block{"BSShaderTextureSet", texture_set}},
                                 {0});
    EXPECT_THROW(fo4::nif::fix_nif(fo4::nif::read_nif(input), "absolute texture paths can be made relative"),
                 fo4::parse_error);
  }
}

TEST(NifLint, RepeatedVertexTriangleIsDroppedAndTheFixIsIdempotent) {
  const auto input = body_nif(k_triangle_sphere, {"Textures\\a_d.dds"}, {0, 1, 2, 0, 0, 1});
  const auto check = fo4::nif::verify_nif(fo4::nif::read_nif(input)).checks.at(15);
  EXPECT_TRUE(check.fixable);
  EXPECT_EQ(check.failure,
            "shape 'Body' (block 1) has 1 triangle(s) that name a vertex twice");

  const auto once = fo4::nif::fix_nif(fo4::nif::read_nif(input));
  const auto fixed = fo4::nif::read_nif(once);
  EXPECT_EQ(fo4::nif::verify_nif(fixed).checks.at(15).failure, "");
  EXPECT_EQ(fo4::nif::verify_nif(fixed).failed(), 0U);
  const auto before = fo4::nif::read_shapes(fo4::nif::read_nif(input));
  const auto after = fo4::nif::read_shapes(fixed);
  ASSERT_EQ(after.size(), 1U);
  EXPECT_EQ(after[0].tris, (std::vector<std::uint16_t>{0, 1, 2}));
  EXPECT_EQ(after[0].verts, before[0].verts);
  EXPECT_TRUE(fo4::nif::fix_nif(fixed) == once);
}

TEST(NifLint, ShapeWithOnlyRepeatedVertexTrianglesIsReportedButNotEmptied) {
  const auto input = body_nif(k_triangle_sphere, {"Textures\\a_d.dds"}, {0, 0, 1});
  const auto check = fo4::nif::verify_nif(fo4::nif::read_nif(input)).checks.at(15);
  EXPECT_FALSE(check.fixable);
  EXPECT_EQ(check.failure,
            "shape 'Body' (block 1) has 1 triangle(s) that name a vertex twice");
  const auto fixed = fo4::nif::read_shapes(fo4::nif::read_nif(fo4::nif::fix_nif(fo4::nif::read_nif(input))));
  ASSERT_EQ(fixed.size(), 1U);
  EXPECT_EQ(fixed[0].tris, (std::vector<std::uint16_t>{0, 0, 1}));
}

TEST(NifLint, CollinearTriangleWithDistinctVerticesIsNotReported) {
  const auto input = body_nif(k_triangle_sphere, {"Textures\\a_d.dds"}, {0, 1, 2},
                              positions_bytes({{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}}));
  EXPECT_EQ(fo4::nif::verify_nif(fo4::nif::read_nif(input)).checks.at(15).failure, "");
}

TEST(NifLint, HeaderStringNoBlockNamesIsReported) {
  const auto input = build_nif({"Root", "Body", "orphan"},
                               {named_node_block("NiNode", 0, Transform{}, {1}),
                                named_node_block("NiNode", 1, Transform{}, {})},
                               {0});
  EXPECT_EQ(fo4::nif::verify_nif(fo4::nif::read_nif(input)).checks.at(16).failure,
            "string 2 'orphan' is used by no block");
}

TEST(NifLint, NamedHeaderStringsAreNotReportedAsUnused) {
  EXPECT_EQ(fo4::nif::verify_nif(fo4::nif::read_nif(body_nif(k_triangle_sphere, {"Textures\\a_d.dds"})))
                .checks.at(16)
                .failure,
            "");
}

TEST(NifLint, UnusedHeaderStringIsFreedAndEveryReferenceKeepsItsString) {
  // Invariant: a later string keeps its index, so no node name shifts to a neighbouring string.
  const std::string check = "no unused strings in the header string table";
  const auto input = build_nif({"Root", "Body", "orphan", "Leaf"},
                               {named_node_block("NiNode", 0, Transform{}, {1}),
                                named_node_block("NiNode", 3, Transform{}, {})},
                               {0});
  const auto original = fo4::nif::read_nif(input);
  ASSERT_EQ(fo4::nif::verify_nif(original).checks.at(16).failure, "string 2 'orphan' is used by no block");
  ASSERT_TRUE(fo4::nif::verify_nif(original).checks.at(16).fixable);

  const auto once = fo4::nif::fix_nif(original, check);
  const auto fixed = fo4::nif::read_nif(once);
  EXPECT_EQ(fo4::nif::verify_nif(fixed).checks.at(16).failure, "");
  EXPECT_EQ(fixed.strings(), (std::vector<std::string>{"Root", "Body", "", "Leaf"}));
  EXPECT_EQ(fixed.nodes().at(static_cast<std::size_t>(fixed.node_for_block(0))).name, "Root");
  EXPECT_EQ(fixed.nodes().at(static_cast<std::size_t>(fixed.node_for_block(1))).name, "Leaf");
  EXPECT_EQ(fo4::nif::fix_nif(fixed, check), once);
  EXPECT_EQ(fo4::nif::verify_nif(fo4::nif::read_nif(fo4::nif::fix_nif(original))).checks.at(16).failure, "");
}

TEST(NifLint, UnreadableSidecarNamedBySubIndexShapeIsReported) {
  const auto nif = fo4::nif::read_nif(sub_index_nif(1, 2, 0, "Body.ssf"));
  std::vector<std::string> asked;
  const auto report = fo4::nif::verify_nif(nif, [&asked](std::string_view leaf) {
    asked.emplace_back(leaf);
    return false;
  });
  EXPECT_EQ(report.checks.at(17).failure,
            "shape 'Body' (block 1) names sidecar 'Body.ssf', which cannot be read beside the mesh");
  EXPECT_EQ(asked, (std::vector<std::string>{"Body.ssf"}));
}

TEST(NifLint, PresentSidecarNamedBySubIndexShapePasses) {
  const auto nif = fo4::nif::read_nif(sub_index_nif(1, 2, 0, "Body.ssf"));
  EXPECT_EQ(fo4::nif::verify_nif(nif, [](std::string_view) { return true; }).checks.at(17).failure, "");
}

TEST(NifLint, SidecarIsLookedUpByItsLeafNameBesideTheMesh) {
  const auto nif = fo4::nif::read_nif(sub_index_nif(1, 2, 0, "Actors\\Male\\Body.ssf"));
  std::vector<std::string> asked;
  const auto report = fo4::nif::verify_nif(nif, [&asked](std::string_view leaf) {
    asked.emplace_back(leaf);
    return false;
  });
  EXPECT_EQ(asked, (std::vector<std::string>{"Body.ssf"}));
  EXPECT_EQ(report.checks.at(17).failure,
            "shape 'Body' (block 1) names sidecar 'Actors\\Male\\Body.ssf', which cannot be read beside the mesh");
}

TEST(NifLint, SubIndexShapeWithoutSegmentDataIsNotJudgedForASidecar) {
  const auto nif = fo4::nif::read_nif(sub_index_nif(2, 2, 0, "Body.ssf"));
  std::vector<std::string> asked;
  const auto report = fo4::nif::verify_nif(nif, [&asked](std::string_view leaf) {
    asked.emplace_back(leaf);
    return false;
  });
  EXPECT_EQ(report.checks.at(17).failure, "");
  EXPECT_TRUE(asked.empty());
}

TEST(NifLint, SidecarIsReadPastTheSubSegmentsOfEachSegment) {
  const auto nif = fo4::nif::read_nif(sub_index_nif(1, 2, 2, "Body.ssf"));
  std::vector<std::string> asked;
  fo4::nif::verify_nif(nif, [&asked](std::string_view leaf) {
    asked.emplace_back(leaf);
    return false;
  });
  EXPECT_EQ(asked, (std::vector<std::string>{"Body.ssf"}));
}

TEST(NifLint, WithoutAProbeTheSidecarCheckIsNotJudged) {
  const auto nif = fo4::nif::read_nif(sub_index_nif(1, 2, 0, "Body.ssf"));
  EXPECT_EQ(fo4::nif::verify_nif(nif).checks.at(17).failure, "");
}

TEST(NifLint, TruncatedSegmentDataIsReportedAsNotParsing) {
  const auto nif = fo4::nif::read_nif(sub_index_nif(1, 2, 0, "Body.ssf", false));
  const auto failure = fo4::nif::verify_nif(nif, [](std::string_view) { return true; }).checks.at(17).failure;
  EXPECT_EQ(failure.rfind("shape 'Body' (block 1) segment data does not parse: ", 0), 0U) << failure;
}

TEST(NifLint, OnlyTheChecksThatFixNifRepairsAreFixable) {
  const auto report = fo4::nif::verify_nif(fo4::nif::read_nif(body_nif({}, {"C:\\Art\\a_d.dds"})));
  const std::array<std::size_t, 5> repairable{2, 13, 14, 15, 16};
  ASSERT_EQ(report.checks.size(), 19U);
  for (std::size_t i = 0; i < report.checks.size(); ++i) {
    const bool expected = std::find(repairable.begin(), repairable.end(), i) != repairable.end();
    EXPECT_EQ(report.checks[i].fixable, expected) << report.checks[i].name;
  }
}

TEST(NifLint, VerifyNifReportsCollisionLintFindings) {
  Writer collision_obj;
  collision_obj.i32(0);
  collision_obj.u16(0);
  collision_obj.i32(-1);
  collision_obj.u32(0);
  const auto input = build_nif({"Root"},
                               {named_node_block("NiNode", 0, Transform{}, {}),
                                Block{"bhkNPCollisionObject", collision_obj.bytes()}},
                               {0});
  const auto report = fo4::nif::verify_nif(fo4::nif::read_nif(input));
  ASSERT_EQ(report.checks.size(), 19U);
  EXPECT_EQ(report.checks.at(18).name, "collision blocks are valid");
  EXPECT_EQ(report.checks.at(18).failure, "block 1 references a missing node or collision system");
  EXPECT_FALSE(report.checks.at(18).fixable);
}

TEST(NifLint, VerifyNifReportsTruncatedCollisionBlockAsFailure) {
  Writer truncated_collision;
  truncated_collision.u16(0);
  const auto input = build_nif({"Root"},
                               {named_node_block("NiNode", 0, Transform{}, {}),
                                Block{"bhkNPCollisionObject", truncated_collision.bytes()}},
                               {0});
  const auto report = fo4::nif::verify_nif(fo4::nif::read_nif(input));
  ASSERT_EQ(report.checks.size(), 19U);
  EXPECT_EQ(report.checks.at(18).name, "collision blocks are valid");
  EXPECT_FALSE(report.checks.at(18).failure.empty());
  EXPECT_FALSE(report.checks.at(18).fixable);
}

TEST(NifLint, DynamicShapeKeepsTheBytesAfterItsTriangles) {
  Block shape = shape_with_refs("BSDynamicTriShape", 1, Transform{}, k_full, 16, -1, -1, -1, triangle_vertices(),
                                {0, 0, 1, 0, 1, 2}, k_triangle_sphere);
  Writer tail;
  tail.u32(16);
  for (const float value : {7.0f, 8.0f, 9.0f, 10.0f}) tail.f32(value);
  shape.data.insert(shape.data.end(), tail.bytes().begin(), tail.bytes().end());
  const auto input = build_nif({"Root", "Body", "shaderName"},
                               {named_node_block("NiNode", 0, Transform{}, {1}), shape}, {0});
  const auto original = fo4::nif::read_nif(input);
  ASSERT_EQ(fo4::nif::read_shapes(original).at(0).tris, (std::vector<std::uint16_t>{0, 0, 1, 0, 1, 2}));
  EXPECT_NE(fo4::nif::verify_nif(original).checks.at(15).failure, "");
  const auto once = fo4::nif::fix_nif(original);
  const auto fixed = fo4::nif::read_nif(once);
  const auto shapes = fo4::nif::read_shapes(fixed);
  ASSERT_EQ(shapes.size(), 1U);
  EXPECT_EQ(shapes[0].tris, (std::vector<std::uint16_t>{0, 1, 2}));
  const auto& block = fixed.blocks()[1];
  const auto end = fixed.bytes().begin() + static_cast<std::ptrdiff_t>(block.offset + block.size);
  EXPECT_TRUE(std::equal(tail.bytes().begin(), tail.bytes().end(), end - static_cast<std::ptrdiff_t>(tail.bytes().size())));
  EXPECT_EQ(fo4::nif::fix_nif(fixed), once);
}

TEST(NifLintReal, VanillaNifsGiveNoLintFindings) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::map<std::string, std::size_t> findings;
  std::size_t nifs = 0;
  std::size_t parse_failures = 0;
  std::size_t sidecar_lookups = 0;
  std::size_t sidecars_missing = 0;
  std::string first_finding;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); i += 37) {
      const auto& path = reader.entries()[i].path;
      if (lower(std::filesystem::path(path).extension().string()) != ".nif") continue;
      ++nifs;
      try {
        const auto bytes = reader.extract(i);
        const auto nif = fo4::nif::read_nif(bytes);
        const auto sidecar = [&assets, &path, &sidecar_lookups, &sidecars_missing](std::string_view leaf) {
          ++sidecar_lookups;
          const auto found = assets.locate(sibling_path(path, leaf));
          if (!found) {
            ++sidecars_missing;
            return true;
          }
          try {
            assets.read(*found);
            return true;
          } catch (const std::exception&) {
            return false;
          }
        };
        for (const auto& check : fo4::nif::lint_checks(nif, fo4::nif::read_shapes(nif), sidecar)) {
          if (check.failure.empty()) continue;
          ++findings[check.name];
          if (first_finding.empty()) first_finding = path + ": " + check.failure;
        }
      } catch (const fo4::parse_error& error) {
        ++parse_failures;
        ADD_FAILURE() << path << ": " << error.what();
      }
    }
  }

  for (const auto& [name, count] : findings) std::cout << "lint check fires on vanilla: " << name << ": " << count << '\n';
  std::cout << "nifs " << nifs << ", parse failures " << parse_failures << ", sidecar lookups " << sidecar_lookups
            << ", sidecars not shipped " << sidecars_missing << '\n';
  RecordProperty("lint_check_nif_count", std::to_string(nifs));
  RecordProperty("lint_check_sidecar_lookups", std::to_string(sidecar_lookups));
  EXPECT_TRUE(findings.empty()) << first_finding;
}
