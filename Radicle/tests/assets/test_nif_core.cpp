#include "../../src/nif/write/write_model.hpp"
#include "../../src/nif/write/write_refs.hpp"
#include "corruption_harness.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/nif/shader.hpp"
#include "nif_build.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_nif_suite {

using fo4::nif::Shape;
using fo4::nif::Transform;
using namespace nif_build;

TEST(NifGeometry, ReadsEveryShapeTypeInBlockOrder) {
  const std::vector<std::string> types{"BSTriShape", "BSSubIndexTriShape", "BSMeshLODTriShape", "BSDynamicTriShape"};
  std::vector<Block> blocks;
  for (const auto& type : types) blocks.push_back(triangle_block(type, Transform{}));
  const auto nif = fo4::nif::read_nif(build_nif({"shape"}, blocks, {}));
  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), types.size());
  for (std::size_t i = 0; i < shapes.size(); ++i) {
    EXPECT_EQ(nif.blocks()[i].type, types[i]);
    EXPECT_EQ(shapes[i].block, i);
    EXPECT_EQ(shapes[i].name, "shape");
    expect_floats(shapes[i].verts, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f});
    EXPECT_EQ(shapes[i].tris, (std::vector<std::uint16_t>{0, 1, 2}));
    EXPECT_EQ(shapes[i].skin_ref, -1);
    EXPECT_EQ(shapes[i].shader_ref, -1);
    EXPECT_EQ(shapes[i].alpha_ref, -1);
  }
}

TEST(NifGeometry, DecodesEveryVertexAttributeCombinationAtBothPrecisions) {
  for (const bool full : {false, true}) {
    for (std::uint32_t mask = 0; mask < 64; ++mask) {
      const std::uint32_t flags = (full ? k_full : 0U) | (mask & 1U ? k_has_uv : 0U) |
                                  (mask & 2U ? k_has_uv2 : 0U) | (mask & 4U ? k_has_normal : 0U) |
                                  (mask & 8U ? k_has_tangent : 0U) | (mask & 16U ? k_has_colour : 0U) |
                                  (mask & 32U ? k_has_skin : 0U);
      SCOPED_TRACE(std::string(full ? "full" : "half") + " mask " + std::to_string(mask));
      const auto first = encode_vertex(full, flags, k_verts[0]);
      auto vertices = first;
      const auto second = encode_vertex(full, flags, k_verts[1]);
      vertices.insert(vertices.end(), second.begin(), second.end());
      const auto nif = fo4::nif::read_nif(
          build_nif({"shape"}, {shape_block("BSTriShape", 0, Transform{}, flags, first.size(), vertices, {0, 1, 1})},
                    {0}));
      const auto shapes = fo4::nif::read_shapes(nif);
      ASSERT_EQ(shapes.size(), 1U);
      const auto& shape = shapes[0];
      const float mid = 128.0f / 255.0f * 2.0f - 1.0f;
      expect_floats(shape.verts, {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f});
      expect_floats(shape.uvs, (mask & 1U) ? std::vector<float>{0.5f, 0.25f, 0.5f, 0.25f} : std::vector<float>{});
      expect_floats(shape.normals,
                    (mask & 4U) ? std::vector<float>{1.0f, -1.0f, mid, 1.0f, -1.0f, mid} : std::vector<float>{});
      expect_floats(shape.tangents,
                    (mask & 8U) ? std::vector<float>{-1.0f, 1.0f, mid, -1.0f, 1.0f, mid} : std::vector<float>{});
      expect_floats(shape.colors,
                    (mask & 16U) ? std::vector<float>{1.0f, 0.0f, 0.2f, 0.4f, 1.0f, 0.0f, 0.2f, 0.4f}
                                 : std::vector<float>{});
      const float bitangent_y = 0x11 / 255.0f * 2.0f - 1.0f;
      const float bitangent_z = 0x22 / 255.0f * 2.0f - 1.0f;
      expect_floats(shape.bitangents,
                    (mask & 4U) != 0 && (mask & 8U) != 0
                        ? std::vector<float>{0.0f, bitangent_y, bitangent_z, 0.0f, bitangent_y, bitangent_z}
                        : std::vector<float>{});
      expect_floats(shape.weights, (mask & 32U) != 0
                                       ? std::vector<float>{1.0f, 0.5f, 0.25f, 0.0f, 1.0f, 0.5f, 0.25f, 0.0f}
                                       : std::vector<float>{});
      const std::vector<std::uint8_t> expected_bone_indices =
          (mask & 32U) != 0 ? std::vector<std::uint8_t>{1, 2, 3, 4, 1, 2, 3, 4}
                            : std::vector<std::uint8_t>{};
      EXPECT_EQ(shape.bone_indices, expected_bone_indices);
      EXPECT_EQ(shape.tris, (std::vector<std::uint16_t>{0, 1, 1}));
    }
  }
}

TEST(NifGeometry, DecodesFullPrecisionSixteenByteSlotBeforeUv) {
  const std::uint32_t flags = k_full | k_has_uv | k_has_normal | k_has_tangent;
  const auto first = encode_vertex(true, flags, k_verts[0]);
  auto vertices = first;
  const auto second = encode_vertex(true, flags, k_verts[1]);
  vertices.insert(vertices.end(), second.begin(), second.end());
  const auto nif = fo4::nif::read_nif(
      build_nif({"shape"}, {shape_block("BSTriShape", 0, Transform{}, flags, 28, vertices, {0, 1, 1})}, {0}));
  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), 1U);
  const auto& shape = shapes[0];
  const float mid = 128.0f / 255.0f * 2.0f - 1.0f;
  expect_floats(shape.verts, {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f});
  expect_floats(shape.uvs, {0.5f, 0.25f, 0.5f, 0.25f});
  expect_floats(shape.normals, {1.0f, -1.0f, mid, 1.0f, -1.0f, mid});
}

TEST(NifGeometry, DecodesTailSlotAfterSkinBlock) {
  const std::uint32_t flags =
      k_has_uv | k_has_normal | k_has_tangent | k_has_colour | k_has_skin | k_has_tail_slot;
  const auto first = encode_vertex(false, flags, k_verts[0]);
  auto vertices = first;
  const auto second = encode_vertex(false, flags, k_verts[1]);
  vertices.insert(vertices.end(), second.begin(), second.end());
  const auto nif = fo4::nif::read_nif(
      build_nif({"shape"}, {shape_block("BSTriShape", 0, Transform{}, flags, 40, vertices, {0, 1, 1})}, {0}));
  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), 1U);
  const auto& shape = shapes[0];
  const float mid = 128.0f / 255.0f * 2.0f - 1.0f;
  expect_floats(shape.verts, {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f});
  expect_floats(shape.uvs, {0.5f, 0.25f, 0.5f, 0.25f});
  expect_floats(shape.normals, {1.0f, -1.0f, mid, 1.0f, -1.0f, mid});
  EXPECT_EQ(shape.tris, (std::vector<std::uint16_t>{0, 1, 1}));
}

TEST(NifGeometry, DecodesBinary16SpecialValues) {
  const std::vector<std::uint16_t> bits{0x0000, 0x8000, 0x0001, 0x03FF, 0x0400,
                                        0x3C00, 0xC000, 0x7C00, 0xFC00, 0x7E00};
  std::vector<std::byte> vertices;
  for (const auto value : bits) {
    Writer w;
    w.u16(value);
    w.u16(0);
    w.u16(0);
    w.u16(0);
    vertices.insert(vertices.end(), w.bytes().begin(), w.bytes().end());
  }
  const auto nif = fo4::nif::read_nif(build_nif({"s"}, {shape_block("BSTriShape", 0, Transform{}, 0, 8, vertices, {})}, {}));
  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), 1U);
  const auto& verts = shapes[0].verts;
  ASSERT_EQ(verts.size(), bits.size() * 3);
  EXPECT_EQ(verts[0], 0.0f);
  EXPECT_FALSE(std::signbit(verts[0]));
  EXPECT_EQ(verts[3], 0.0f);
  EXPECT_TRUE(std::signbit(verts[3]));
  EXPECT_FLOAT_EQ(verts[6], std::ldexp(1.0f, -24));
  EXPECT_FLOAT_EQ(verts[9], std::ldexp(1023.0f, -24));
  EXPECT_FLOAT_EQ(verts[12], std::ldexp(1.0f, -14));
  EXPECT_EQ(verts[15], 1.0f);
  EXPECT_EQ(verts[18], -2.0f);
  EXPECT_TRUE(std::isinf(verts[21]));
  EXPECT_GT(verts[21], 0.0f);
  EXPECT_TRUE(std::isinf(verts[24]));
  EXPECT_LT(verts[24], 0.0f);
  EXPECT_TRUE(std::isnan(verts[27]));
}

TEST(NifGeometry, ReadsEffectShaderTextureSlotsAndBgemName) {
  const auto nif = fo4::nif::read_nif(build_nif(
      {"root", "shape", "materials\\fx\\glow.bgem"},
      {node_block("BSFadeNode", Transform{}, {1}),
       shape_with_refs("BSTriShape", 1, Transform{}, k_full, 16, -1, 2, -1, triangle_vertices(), {0, 1, 2}),
       effect_shader_block(2, {"textures\\fx\\src.dds", "textures\\fx\\grey.dds", "textures\\fx\\env.dds",
                               "textures\\fx\\n.dds", "textures\\fx\\mask.dds"})},
      {0}));
  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), 1U);
  EXPECT_EQ(shapes[0].material, "materials\\fx\\glow.bgem");
  EXPECT_TRUE(shapes[0].warning.empty());
  ASSERT_EQ(shapes[0].textures.size(), 6U);
  EXPECT_EQ(shapes[0].textures[0], "textures\\fx\\src.dds");
  EXPECT_EQ(shapes[0].textures[1], "textures\\fx\\n.dds");
  EXPECT_EQ(shapes[0].textures[2], "textures\\fx\\grey.dds");
  EXPECT_EQ(shapes[0].textures[3], "");
  EXPECT_EQ(shapes[0].textures[4], "textures\\fx\\env.dds");
  EXPECT_EQ(shapes[0].textures[5], "textures\\fx\\mask.dds");
}

TEST(NifGeometry, ZeroDataSizeYieldsEmptyShape) {
  const auto nif = fo4::nif::read_nif(build_nif({"s"}, {shape_block("BSTriShape", 0, Transform{}, 0, 12, {}, {})}, {}));
  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), 1U);
  EXPECT_TRUE(shapes[0].verts.empty());
  EXPECT_TRUE(shapes[0].tris.empty());
  EXPECT_EQ(shapes[0].block, 0U);
}

TEST(NifGeometry, RejectsDescriptorStrideThatDoesNotMatchDataSize) {
  const auto nif = fo4::nif::read_nif(
      build_nif({"s"}, {shape_block("BSTriShape", 0, Transform{}, k_full, 8, std::vector<std::byte>(36), {})}, {}));
  expect_parse_error([&] { fo4::nif::read_shapes(nif); }, "vertex data size does not match the vertex descriptor");
}

TEST(NifGeometry, RejectsStrideThatDoesNotMatchAttributes) {
  const auto nif = fo4::nif::read_nif(
      build_nif({"s"}, {shape_block("BSTriShape", 0, Transform{}, 0, 12, std::vector<std::byte>(24), {})}, {}));
  expect_parse_error([&] { fo4::nif::read_shapes(nif); },
                     "vertex attributes do not fill the vertex stride exactly");
}

TEST(NifGeometry, RejectsFullPrecisionPositionWithTwelveByteSlot) {
  const auto nif = fo4::nif::read_nif(
      build_nif({"s"}, {shape_block("BSTriShape", 0, Transform{}, k_full, 12, std::vector<std::byte>(36), {})}, {}));
  expect_parse_error([&] { fo4::nif::read_shapes(nif); },
                     "vertex attributes do not fill the vertex stride exactly");
}

TEST(NifGeometry, RejectsTailSlotStrideWithoutItsFourBytes) {
  const std::uint32_t flags =
      k_has_uv | k_has_normal | k_has_tangent | k_has_colour | k_has_skin | k_has_tail_slot;
  const auto nif = fo4::nif::read_nif(
      build_nif({"s"}, {shape_block("BSTriShape", 0, Transform{}, flags, 36, std::vector<std::byte>(72), {})}, {}));
  expect_parse_error([&] { fo4::nif::read_shapes(nif); },
                     "vertex attributes do not fill the vertex stride exactly");
}

TEST(NifGeometry, RejectsTriangleIndexOutOfRange) {
  const auto nif = fo4::nif::read_nif(
      build_nif({"s"}, {shape_block("BSTriShape", 0, Transform{}, k_full, 16, triangle_vertices(), {0, 1, 3})}, {}));
  expect_parse_error([&] { fo4::nif::read_shapes(nif); }, "triangle index is out of range");
}

TEST(NifGeometry, RejectsNameIndexOutOfRange) {
  const auto nif = fo4::nif::read_nif(
      build_nif({"s"}, {shape_block("BSTriShape", 5, Transform{}, k_full, 16, triangle_vertices(), {0, 1, 2})}, {}));
  expect_parse_error([&] { fo4::nif::read_shapes(nif); }, "string index is out of range");
}

TEST(NifNodes, ComposesNestedRotatedScaledChainWithoutRoot) {
  const auto nif = fo4::nif::read_nif(chain_file());
  EXPECT_EQ(nif.roots(), (std::vector<std::uint32_t>{0}));
  EXPECT_EQ(nif.children(0), (std::vector<std::uint32_t>{1}));
  EXPECT_EQ(nif.parent(3), 2);
  EXPECT_EQ(nif.parent(0), -1);

  const auto world = fo4::nif::shape_to_global(nif, 3);
  EXPECT_NEAR(world.t[0], -7.0f, 1e-5);
  EXPECT_NEAR(world.t[1], -28.0f, 1e-5);
  EXPECT_NEAR(world.t[2], 27.0f, 1e-5);
  EXPECT_NEAR(world.s, 2.0f, 1e-5);
  const float expected_r[9] = {0.0f, -1.0f, 0.0f, 0.0f, 0.0f, -1.0f, 1.0f, 0.0f, 0.0f};
  for (std::size_t i = 0; i < 9; ++i) EXPECT_NEAR(world.r[i], expected_r[i], 1e-5) << "r" << i;
}

TEST(NifNodes, ShapeToWorldAppliesTheRootNodeThatShapeToGlobalSkips) {
  const auto nif = fo4::nif::read_nif(chain_file());
  const auto world = fo4::nif::shape_to_world(nif, 3);
  EXPECT_NEAR(world.t[0], 79.0f, 1e-4);
  EXPECT_NEAR(world.t[1], -81.0f, 1e-4);
  EXPECT_NEAR(world.t[2], -84.0f, 1e-4);
  EXPECT_NEAR(world.s, 6.0f, 1e-5);
  const float expected_r[9] = {0.0f, -1.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f, -1.0f};
  for (std::size_t i = 0; i < 9; ++i) EXPECT_NEAR(world.r[i], expected_r[i], 1e-5) << "r" << i;
  const auto without_root = fo4::nif::shape_to_global(nif, 3);
  EXPECT_NEAR(without_root.s, 2.0f, 1e-5);
}

TEST(NifNodes, BlockTransformReadsTheShapesOwnLocalTransform) {
  const auto nif = fo4::nif::read_nif(chain_file());
  const auto local = fo4::nif::block_transform(nif, 3);
  EXPECT_NEAR(local.t[0], 7.0f, 1e-5);
  EXPECT_NEAR(local.t[1], 8.0f, 1e-5);
  EXPECT_NEAR(local.t[2], 9.0f, 1e-5);
  EXPECT_NEAR(local.s, 1.0f, 1e-5);
}

TEST(NifNodes, BillboardParentReportsMode) {
  const auto nif = fo4::nif::read_nif(build_nif(
      {"node"},
      {node_block("BSMultiBoundNode", Transform{}, {1, 3}, root_trailer()),
       node_block("NiBillboardNode", Transform{}, {2}, mode_trailer(2)),
       triangle_block("BSTriShape", Transform{}), triangle_block("BSTriShape", Transform{})},
      {0}));
  EXPECT_EQ(fo4::nif::billboard_mode(nif, 2), 2);
  EXPECT_EQ(fo4::nif::billboard_mode(nif, 3), -1);
  EXPECT_EQ(fo4::nif::billboard_mode(nif, 1), -1);
  EXPECT_EQ(fo4::nif::billboard_mode(nif, 0), -1);
}

TEST(NifNodes, ParentCycleThrowsParseError) {
  const auto bytes = build_nif(
      {"node"},
      {node_block("BSMultiBoundNode", Transform{}, {}, root_trailer()), node_block("NiNode", Transform{}, {2}),
       node_block("NiNode", Transform{}, {1, 3}), triangle_block("BSTriShape", Transform{})},
      {0});
  expect_parse_error([&] { fo4::nif::read_nif(bytes); }, "node parent chain contains a cycle");
}

TEST(NifFile, EveryTruncatedPrefixThrowsParseError) {
  const auto file = chain_file();
  for (std::size_t length = 0; length < file.size(); ++length) {
    EXPECT_THROW(fo4::nif::read_nif(std::span<const std::byte>(file.data(), length)), fo4::parse_error)
        << "length " << length;
  }
}

TEST(NifFile, RejectsBlockContentThatOverrunsItsDeclaredSize) {
  Writer w;
  w.i32(0);
  w.u32(0);
  w.i32(-1);
  w.u32(0);
  w.transform(Transform{});
  w.i32(-1);
  w.u32(5);
  const Block block{"NiNode", w.bytes()};
  expect_parse_error([&] { fo4::nif::read_nif(build_nif({"node"}, {block}, {0})); },
                     "child list runs past the end of its block");
}

TEST(NifFile, RejectsBsVersionOtherThan130) {
  const auto file = build_nif({"node"}, {node_block("NiNode", Transform{}, {})}, {0}, 155);
  expect_parse_error([&] { fo4::nif::read_nif(file); }, "only BS version 130 is read");
}

TEST(NifFile, RejectsBlockSizeOverstatementLeavingTrailingFooterBytes) {
  const auto file = build_nif({"node"}, {node_block("NiNode", Transform{}, {})}, {0}, 130, 1);
  expect_parse_error([&] { fo4::nif::read_nif(file); }, "trailing bytes after the root table");
}

TEST(NifFile, RejectsBlockSizesRunningPastFileEnd) {
  const auto file = build_nif({"node"}, {node_block("NiNode", Transform{}, {})}, {0}, 130, 1000);
  expect_parse_error([&] { fo4::nif::read_nif(file); }, "block extends past the end of the file");
}

TEST(NifFile, RejectsTrailingBytesAfterFooter) {
  auto file = chain_file();
  file.push_back(std::byte{0});
  expect_parse_error([&] { fo4::nif::read_nif(file); }, "trailing bytes after the root table");
}

TEST(NifFile, RejectsBlockCountOverLimit) {
  Writer w;
  w.text("Gamebryo File Format, Version 20.2.0.7\n");
  w.u32(0x14020007U);
  w.u8(1);
  w.u32(12);
  w.u32(1'000'001U);
  w.u32(130);
  expect_parse_error([&] { fo4::nif::read_nif(w.bytes()); }, "block count exceeds 1,000,000");
}

TEST(NifNodes, RejectsNodeNameIndexOutOfRange) {
  Writer w;
  w.i32(7);
  w.u32(0);
  w.i32(-1);
  w.u32(0);
  w.transform(Transform{});
  w.i32(-1);
  w.u32(0);
  const Block block{"NiNode", w.bytes()};
  expect_parse_error([&] { fo4::nif::read_nif(build_nif({"node"}, {block}, {})); }, "string index is out of range");
}

TEST(NifGeometry, RejectsShapeTriangleDataTruncatedInsideItsBlock) {
  Block block = triangle_block("BSTriShape", Transform{});
  block.data.resize(block.data.size() - 6);
  const auto nif = fo4::nif::read_nif(build_nif({"s"}, {block}, {}));
  expect_parse_error([&] { fo4::nif::read_shapes(nif); }, "unexpected end of data");
}

TEST(NifGeometry, RejectsTriangleCountPastRemainingBytes) {
  Block block = triangle_block("BSTriShape", Transform{});
  block.data[108] = std::byte{100};
  const auto nif = fo4::nif::read_nif(build_nif({"s"}, {block}, {}));
  expect_parse_error([&] { fo4::nif::read_shapes(nif); }, "triangle count runs past the end of its block");
}

TEST(NifHidden, ReadsBitZeroOfTheAvFlagsOnNodes) {
  const auto nif = fo4::nif::read_nif(build_nif(
      {"node"},
      {node_block("BSMultiBoundNode", Transform{}, {1, 2}, root_trailer()),
       node_block("NiNode", Transform{}, {}, {}, 1U),
       node_block("NiNode", Transform{}, {}, {}, 2U)},
      {0}));
  ASSERT_EQ(nif.nodes().size(), 3U);
  EXPECT_FALSE(nif.nodes()[0].hidden);
  EXPECT_TRUE(nif.nodes()[1].hidden);
  EXPECT_EQ(nif.nodes()[1].flags, 1U);
  EXPECT_FALSE(nif.nodes()[2].hidden);
  EXPECT_EQ(nif.nodes()[2].flags, 2U);
}

TEST(NifHidden, ShapeIsHiddenByItsOwnOrAnAncestorsFlag) {
  const auto nif = fo4::nif::read_nif(build_nif(
      {"node"},
      {node_block("BSMultiBoundNode", Transform{}, {1, 2}, root_trailer()),
       node_block("NiNode", Transform{}, {3}, {}, 1U),
       node_block("NiNode", Transform{}, {4, 5}),
       triangle_block("BSTriShape", Transform{}),
       triangle_block("BSTriShape", Transform{}),
       shape_block("BSTriShape", 0, Transform{}, k_full, 16, triangle_vertices(), {0, 1, 2}, 1U)},
      {0}));
  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), 3U);
  EXPECT_TRUE(shapes[0].hidden);
  EXPECT_FALSE(shapes[1].hidden);
  EXPECT_TRUE(shapes[2].hidden);
}

namespace {

fo4::nif::LightingShader read_lighting(const LightingFields& fields) {
  const auto nif = fo4::nif::read_nif(build_nif({"material", "root"}, {full_lighting_shader_block(fields)}, {0}));
  return fo4::nif::read_lighting_shader(nif, 0);
}

std::size_t lighting_block_size(const LightingFields& fields) { return full_lighting_shader_block(fields).data.size(); }

}

// Invariant: each field must land on its own offset, or a value nobody edited reads back changed.
TEST(NifShader, ReadsEveryLightingFieldInTheNifXmlOrder) {
  LightingFields fields;
  fields.name = 0;
  fields.root_material = 1;
  const auto shader = read_lighting(fields);
  EXPECT_EQ(shader.shader_type, 1U);
  EXPECT_EQ(shader.name, "material");
  EXPECT_EQ(shader.flags.word1, 0x80400201U);
  EXPECT_EQ(shader.flags.word2, 0x21U);
  EXPECT_EQ(shader.flags.value(), 0x0021'8040'0201ULL);
  EXPECT_FLOAT_EQ(shader.uv_offset[0], 0.25f);
  EXPECT_FLOAT_EQ(shader.uv_offset[1], 0.5f);
  EXPECT_FLOAT_EQ(shader.uv_scale[0], 2.0f);
  EXPECT_FLOAT_EQ(shader.uv_scale[1], 3.0f);
  EXPECT_EQ(shader.texture_set_ref, -1);
  EXPECT_FLOAT_EQ(shader.emissive_color[0], 0.5f);
  EXPECT_FLOAT_EQ(shader.emissive_color[1], 0.25f);
  EXPECT_FLOAT_EQ(shader.emissive_color[2], 0.125f);
  EXPECT_FLOAT_EQ(shader.emissive_multiple, 4.0f);
  EXPECT_TRUE(shader.has_root_material);
  EXPECT_EQ(shader.root_material, "root");
  EXPECT_EQ(shader.texture_clamp, 3U);
  EXPECT_FLOAT_EQ(shader.alpha, 0.5f);
  EXPECT_FLOAT_EQ(shader.refraction_strength, 0.25f);
  EXPECT_FLOAT_EQ(shader.smoothness, 0.75f);
  EXPECT_FLOAT_EQ(shader.specular_color[0], 0.1f);
  EXPECT_FLOAT_EQ(shader.specular_color[1], 0.2f);
  EXPECT_FLOAT_EQ(shader.specular_color[2], 0.3f);
  EXPECT_FLOAT_EQ(shader.specular_strength, 0.875f);
  EXPECT_FLOAT_EQ(shader.subsurface_rolloff, 0.125f);
  EXPECT_FLOAT_EQ(shader.rimlight_power, std::numeric_limits<float>::max());
  EXPECT_TRUE(shader.has_backlight);
  EXPECT_FLOAT_EQ(shader.backlight_power, 2.5f);
  EXPECT_TRUE(shader.has_grayscale_to_palette_scale);
  EXPECT_FLOAT_EQ(shader.grayscale_to_palette_scale, 0.625f);
  EXPECT_FLOAT_EQ(shader.fresnel_power, 7.5f);
  EXPECT_TRUE(shader.has_wetness);
  EXPECT_FLOAT_EQ(shader.wetness.spec_scale, 1.0f);
  EXPECT_FLOAT_EQ(shader.wetness.spec_power, 2.0f);
  EXPECT_FLOAT_EQ(shader.wetness.min_var, 3.0f);
  EXPECT_FLOAT_EQ(shader.wetness.env_map_scale, 4.0f);
  EXPECT_FLOAT_EQ(shader.wetness.fresnel_power, 5.0f);
  EXPECT_FLOAT_EQ(shader.wetness.metalness, 6.0f);
  EXPECT_EQ(shader.offsets.end, lighting_block_size(fields));
  EXPECT_EQ(shader.tail_bytes, 6U);
}

// Invariant: each material tail must end exactly at the block end, or the fields after it shift.
TEST(NifShader, ReadsEveryMaterialTypeTailToTheBlockEnd) {
  for (const std::uint32_t type : {0U, 1U, 5U, 6U, 7U, 11U, 14U, 16U}) {
    SCOPED_TRACE("shader type " + std::to_string(type));
    LightingFields fields;
    fields.shader_type = type;
    const auto shader = read_lighting(fields);
    EXPECT_EQ(shader.shader_type, type);
    EXPECT_EQ(shader.offsets.end, lighting_block_size(fields));
    EXPECT_EQ(shader.has_env_map, type == 1U);
    EXPECT_EQ(shader.has_skin_tint, type == 5U);
    EXPECT_EQ(shader.has_hair_tint, type == 6U);
    EXPECT_EQ(shader.has_parallax_occ, type == 7U);
    EXPECT_EQ(shader.has_multi_layer_parallax, type == 11U);
    EXPECT_EQ(shader.has_snow, type == 14U);
    EXPECT_EQ(shader.has_eye, type == 16U);
    if (type == 1U) {
      EXPECT_FLOAT_EQ(shader.env_map_scale, 1.5f);
      EXPECT_EQ(shader.env_map_ssr, 1);
      EXPECT_EQ(shader.env_map_wetness_ssr, 0);
      EXPECT_EQ(shader.tail_bytes, 6U);
    }
    if (type == 5U) {
      EXPECT_FLOAT_EQ(shader.skin_tint[0], 0.1f);
      EXPECT_FLOAT_EQ(shader.skin_tint[3], 0.4f);
      EXPECT_EQ(shader.tail_bytes, 16U);
    }
    if (type == 6U) {
      EXPECT_FLOAT_EQ(shader.hair_tint[2], 0.33f);
    }
    if (type == 7U) {
      EXPECT_FLOAT_EQ(shader.parallax_occ[0], 4.0f);
      EXPECT_FLOAT_EQ(shader.parallax_occ[1], 1.25f);
    }
    if (type == 11U) {
      EXPECT_FLOAT_EQ(shader.multi_layer_parallax[0], 5.0f);
      EXPECT_FLOAT_EQ(shader.multi_layer_parallax[4], 0.5f);
    }
    if (type == 14U) {
      EXPECT_FLOAT_EQ(shader.snow[3], 0.6f);
    }
    if (type == 16U) {
      EXPECT_FLOAT_EQ(shader.eye_cubemap_scale, 1.3f);
      EXPECT_FLOAT_EQ(shader.eye_left[0], 0.01f);
      EXPECT_FLOAT_EQ(shader.eye_right[2], 0.06f);
    }
    if (type == 0U) {
      EXPECT_EQ(shader.tail_bytes, 0U);
    }
  }
}

// Invariant: Backlight Power is stored only behind the FLT_MAX rimlight placeholder.
TEST(NifShader, ReadsNoBacklightWithoutTheRimlightPlaceholder) {
  LightingFields fields;
  fields.rimlight_power = 3.0f;
  const auto shader = read_lighting(fields);
  EXPECT_FALSE(shader.has_backlight);
  EXPECT_FLOAT_EQ(shader.rimlight_power, 3.0f);
  EXPECT_FLOAT_EQ(shader.grayscale_to_palette_scale, 0.625f);
  EXPECT_FLOAT_EQ(shader.fresnel_power, 7.5f);
  EXPECT_FLOAT_EQ(shader.wetness.metalness, 6.0f);
  EXPECT_EQ(shader.offsets.end, lighting_block_size(fields));
}

// Invariant: bit N must name the nif.xml flag at bit N, or the editor labels the wrong feature.
TEST(NifShader, NamesEverySetBitFromTheShaderFlagEnum) {
  ASSERT_EQ(fo4::nif::shader_flag_count(), 64U);
  EXPECT_STREQ(fo4::nif::shader_flag_name(0), "Specular");
  EXPECT_STREQ(fo4::nif::shader_flag_name(15), "Refraction");
  EXPECT_STREQ(fo4::nif::shader_flag_name(32), "ZBuffer_Write");
  EXPECT_STREQ(fo4::nif::shader_flag_name(63), "Refraction_Writes_Depth");
  EXPECT_EQ(fo4::nif::shader_flag_name(64), nullptr);
  const fo4::nif::ShaderFlags flags{0x80400201U, 0x21U};
  EXPECT_EQ(fo4::nif::shader_flag_names(flags),
            (std::vector<std::string>{"Specular", "Cast_Shadows", "Own_Emit", "ZBuffer_Test", "ZBuffer_Write",
                                      "Vertex_Colors"}));
  EXPECT_TRUE(fo4::nif::shader_flag_names({}).empty());
}

// Invariant: texture slot N must hold the path stored in slot N, or a mesh gets the wrong map.
TEST(NifShader, ReadsEffectShaderTexturesAndFloats) {
  const std::vector<Block> blocks{effect_shader_block(0, {"textures\\source.dds", "textures\\grey.dds", "textures\\env.dds",
                                                          "textures\\normal.dds", "textures\\mask.dds"})};
  const auto nif = fo4::nif::read_nif(build_nif({"fx"}, blocks, {0}));
  const auto shader = fo4::nif::read_effect_shader(nif, 0);
  EXPECT_EQ(shader.name, "fx");
  EXPECT_EQ(shader.flags.word1, 0x80000000U);
  EXPECT_EQ(shader.flags.word2, 0x20U);
  EXPECT_FLOAT_EQ(shader.uv_offset[1], 0.25f);
  EXPECT_FLOAT_EQ(shader.uv_scale[0], 4.0f);
  EXPECT_EQ(shader.source_texture, "textures\\source.dds");
  EXPECT_EQ(shader.texture_clamp, 3);
  EXPECT_EQ(shader.lighting_influence, 255);
  EXPECT_EQ(shader.env_map_min_lod, 4);
  EXPECT_FLOAT_EQ(shader.falloff_start_angle, 1.0f);
  EXPECT_FLOAT_EQ(shader.falloff_stop_opacity, 0.25f);
  EXPECT_FLOAT_EQ(shader.base_color[0], 0.4f);
  EXPECT_FLOAT_EQ(shader.base_color[3], 0.6f);
  EXPECT_FLOAT_EQ(shader.base_color_scale, 1.5f);
  EXPECT_FLOAT_EQ(shader.soft_falloff_depth, 100.0f);
  ASSERT_EQ(shader.textures.size(), 5U);
  EXPECT_EQ(shader.textures[1], "textures\\grey.dds");
  EXPECT_EQ(shader.textures[2], "textures\\env.dds");
  EXPECT_EQ(shader.textures[3], "textures\\normal.dds");
  EXPECT_EQ(shader.textures[4], "textures\\mask.dds");
  EXPECT_FLOAT_EQ(shader.env_map_scale, 1.75f);
  EXPECT_EQ(shader.offsets.end, nif.blocks()[0].size);
}

// Invariant: the u16 flags and the u8 threshold must stay in that order.
TEST(NifShader, ReadsAlphaPropertyFlagsAndThreshold) {
  const std::vector<Block> blocks{alpha_block(0x12EDU, 128)};
  const auto nif = fo4::nif::read_nif(build_nif({}, blocks, {0}));
  const auto alpha = fo4::nif::read_alpha(nif, 0);
  EXPECT_EQ(alpha.flags, 0x12EDU);
  EXPECT_EQ(alpha.threshold, 128);
  EXPECT_EQ(alpha.flags_at, 12U);
  EXPECT_EQ(alpha.threshold_at, 14U);
  EXPECT_EQ(alpha.end, nif.blocks()[0].size);
}

// Invariant: a shift off by one in the packed word shows here as a wrong blend or test name.
TEST(NifShader, DecodesAlphaBlendAndTestFieldsFromThePackedWord) {
  const std::vector<Block> blocks{alpha_block(0x12EDU, 128), alpha_block(fo4::nif::k_alpha_default_flags, 0)};
  const auto nif = fo4::nif::read_nif(build_nif({}, blocks, {0}));
  const auto alpha = fo4::nif::read_alpha(nif, 0);
  EXPECT_TRUE(alpha.blend_enabled);
  EXPECT_EQ(alpha.source_blend, fo4::nif::AlphaBlendMode::SourceAlpha);
  EXPECT_EQ(alpha.destination_blend, fo4::nif::AlphaBlendMode::InverseSourceAlpha);
  EXPECT_TRUE(alpha.test_enabled);
  EXPECT_EQ(alpha.test_function, fo4::nif::AlphaTestFunction::Greater);

  const auto plain = fo4::nif::read_alpha(nif, 1);
  EXPECT_FALSE(plain.blend_enabled);
  EXPECT_EQ(plain.source_blend, fo4::nif::AlphaBlendMode::SourceAlpha);
  EXPECT_EQ(plain.destination_blend, fo4::nif::AlphaBlendMode::InverseSourceAlpha);
  EXPECT_FALSE(plain.test_enabled);
  EXPECT_EQ(plain.test_function, fo4::nif::AlphaTestFunction::Always);
  EXPECT_STREQ(fo4::nif::alpha_blend_name(plain.destination_blend), "InverseSourceAlpha");
  EXPECT_STREQ(fo4::nif::alpha_test_name(fo4::nif::AlphaTestFunction::Never), "Never");
  EXPECT_STREQ(fo4::nif::alpha_blend_name(static_cast<fo4::nif::AlphaBlendMode>(15)), "Unknown");
}

// Invariant: each alpha field must come from its own bits, so a shifted nibble, bit 13 or a signed threshold fails here.
TEST(NifShader, EveryAlphaBlendNibbleTestFunctionAndHighThresholdComeFromTheirOwnBits) {
  std::vector<Block> blocks;
  for (unsigned function = 0; function < 8; ++function) {
    blocks.push_back(alpha_block(static_cast<std::uint16_t>(0x2200U | (function << 10U)), 255));
  }
  for (unsigned mode = 0; mode <= 10; ++mode) {
    blocks.push_back(alpha_block(static_cast<std::uint16_t>(0x0001U | (mode << 1U) | ((10U - mode) << 5U)), 200));
  }
  const auto nif = fo4::nif::read_nif(build_nif({}, blocks, {0}));
  for (std::uint32_t function = 0; function < 8; ++function) {
    SCOPED_TRACE("test function " + std::to_string(function));
    const auto alpha = fo4::nif::read_alpha(nif, function);
    EXPECT_TRUE(alpha.test_enabled);
    EXPECT_FALSE(alpha.blend_enabled);
    EXPECT_EQ(alpha.test_function, static_cast<fo4::nif::AlphaTestFunction>(function));
    EXPECT_EQ(alpha.threshold, 255);
  }
  for (std::uint32_t mode = 0; mode <= 10; ++mode) {
    SCOPED_TRACE("blend mode " + std::to_string(mode));
    const auto alpha = fo4::nif::read_alpha(nif, 8 + mode);
    EXPECT_TRUE(alpha.blend_enabled);
    EXPECT_FALSE(alpha.test_enabled);
    EXPECT_EQ(alpha.source_blend, static_cast<fo4::nif::AlphaBlendMode>(mode));
    EXPECT_EQ(alpha.destination_blend, static_cast<fo4::nif::AlphaBlendMode>(10U - mode));
    EXPECT_EQ(alpha.threshold, 200);
  }
}

// Invariant: bit 5 of the BSX word is the editor-marker signal, so a mask off by one fails here.
TEST(NifFile, EditorMarkerIsBitFiveOfTheBsxWord) {
  Writer w;
  w.i32(-1);
  w.u32(0x21U);
  const std::vector<Block> blocks{Block{"BSXFlags", w.bytes()}};
  const auto nif = fo4::nif::read_nif(build_nif({}, blocks, {0}));
  const auto flags = fo4::nif::read_bsx_flags(nif, 0);
  EXPECT_EQ(flags, 0x21U);
  EXPECT_TRUE(fo4::nif::is_editor_marker(flags));
  EXPECT_TRUE(fo4::nif::is_editor_marker(fo4::nif::k_bsx_editor_marker_bit));
  EXPECT_FALSE(fo4::nif::is_editor_marker(0x1U));
  EXPECT_FALSE(fo4::nif::is_editor_marker(0x0FU));
}

// Requires a BSXFlags block: any other block must be refused, not read as a flag word.
TEST(NifFile, RejectsBsxFlagsReadFromAnotherBlockType) {
  const std::vector<Block> blocks{triangle_block("BSTriShape", Transform{})};
  const auto nif = fo4::nif::read_nif(build_nif({"shape"}, blocks, {}));
  expect_parse_error([&nif] { fo4::nif::read_bsx_flags(nif, 0); }, "not a BSXFlags");
}

// Requires the whole block: a truncated shader must fail rather than read its neighbour.
TEST(NifShader, RejectsALightingShaderThatEndsInsideAField) {
  auto block = full_lighting_shader_block(LightingFields{});
  block.data.resize(block.data.size() - 4);
  const auto nif = fo4::nif::read_nif(build_nif({}, {block}, {0}));
  expect_parse_error([&] { fo4::nif::read_lighting_shader(nif, 0); }, "unexpected end of data");
}

// Invariant: the water reader follows the shared shader base, so flags, UV and the raw word land on their own offsets and the block ends exactly at its size.
TEST(NifShader, ReadsWaterShaderFieldsToTheBlockEnd) {
  const auto nif =
      fo4::nif::read_nif(build_nif({"water"}, {water_shader_block(0, 0x80400201U, 0x21U, 0x33U)}, {0}));
  const auto shader = fo4::nif::read_water_shader(nif, 0);
  EXPECT_EQ(shader.block, 0U);
  EXPECT_EQ(shader.name, "water");
  EXPECT_EQ(shader.flags.word1, 0x80400201U);
  EXPECT_EQ(shader.flags.word2, 0x21U);
  EXPECT_FLOAT_EQ(shader.uv_offset[0], 0.25f);
  EXPECT_FLOAT_EQ(shader.uv_offset[1], 0.5f);
  EXPECT_FLOAT_EQ(shader.uv_scale[0], 2.0f);
  EXPECT_FLOAT_EQ(shader.uv_scale[1], 3.0f);
  EXPECT_EQ(shader.water_flags, 0x33U);
  EXPECT_EQ(shader.offsets.end, nif.blocks()[0].size);
}

TEST(NifShader, WaterReaderIgnoresOtherBlockTypesAndRejectsTruncation) {
  const auto other =
      fo4::nif::read_nif(build_nif({"material"}, {lighting_shader_block(0, -1)}, {0}));
  const auto skipped = fo4::nif::read_water_shader(other, 0);
  EXPECT_EQ(skipped.water_flags, 0U);
  EXPECT_EQ(skipped.offsets.end, 0U);
  auto block = water_shader_block(0, 0x80400201U, 0x21U, 0x33U);
  block.data.resize(block.data.size() - 4);
  const auto nif = fo4::nif::read_nif(build_nif({"material"}, {block}, {0}));
  expect_parse_error([&] { fo4::nif::read_water_shader(nif, 0); }, "unexpected end of data");
}

// Invariant: the sky reader follows the shared shader base, so the filename and object type come after the UV pair and the block ends exactly at its size.
TEST(NifShader, ReadsSkyShaderFieldsToTheBlockEnd) {
  const auto nif = fo4::nif::read_nif(build_nif({"sky"}, {sky_shader_block(0, "sky\\stars.dds", 5U)}, {0}));
  const auto shader = fo4::nif::read_sky_shader(nif, 0);
  EXPECT_EQ(shader.block, 0U);
  EXPECT_EQ(shader.name, "sky");
  EXPECT_EQ(shader.flags.word1, 0x80400201U);
  EXPECT_EQ(shader.flags.word2, 0x21U);
  EXPECT_FLOAT_EQ(shader.uv_offset[0], 0.25f);
  EXPECT_FLOAT_EQ(shader.uv_scale[0], 2.0f);
  EXPECT_EQ(shader.filename, "sky\\stars.dds");
  EXPECT_EQ(shader.sky_object_type, 5U);
  EXPECT_EQ(shader.offsets.end, nif.blocks()[0].size);
}

TEST(NifShader, SkyReaderIgnoresOtherBlockTypesAndRejectsTruncation) {
  const auto other =
      fo4::nif::read_nif(build_nif({"material"}, {lighting_shader_block(0, -1)}, {0}));
  const auto skipped = fo4::nif::read_sky_shader(other, 0);
  EXPECT_TRUE(skipped.filename.empty());
  EXPECT_EQ(skipped.offsets.end, 0U);
  auto block = sky_shader_block(0, "sky\\stars.dds", 5U);
  block.data.resize(block.data.size() - 4);
  const auto nif = fo4::nif::read_nif(build_nif({"sky"}, {block}, {0}));
  expect_parse_error([&] { fo4::nif::read_sky_shader(nif, 0); }, "unexpected end of data");
}

TEST(NifShader, ReadShaderDecodesWaterAndSkyShaderProperties) {
  const auto nif = fo4::nif::read_nif(build_nif(
      {"water", "sky"},
      {water_shader_block(0, 0x80400201U, 0x21U, 0x13U), sky_shader_block(1, "sky\\stars.dds", 5U)},
      {}));
  const auto water = fo4::nif::read_shader(nif, 0);
  EXPECT_EQ(water.name, "water");
  EXPECT_EQ(water.type, 0x13U);
  const auto sky = fo4::nif::read_shader(nif, 1);
  EXPECT_EQ(sky.name, "sky");
  EXPECT_EQ(sky.type, 5U);
  ASSERT_EQ(sky.textures.size(), 1U);
  EXPECT_EQ(sky.textures[0], "sky\\stars.dds");
}

TEST(NifGeometry, ReadsBSDynamicTriShapeDynamicVertexBuffer) {
  // Case 1: data_size == 0 with trailing dynamic_data_size + vec4[3].
  auto empty_static = shape_block("BSDynamicTriShape", 0, Transform{}, 0, 12, {}, {});
  Writer w;
  w.append(empty_static.data);
  w.u32(3U * 16U);
  const float verts[3][4] = {{1.0f, 2.0f, 3.0f, 1.0f}, {4.0f, 5.0f, 6.0f, 0.5f}, {7.0f, 8.0f, 9.0f, 0.0f}};
  for (const auto& v : verts) {
    for (float c : v) w.f32(c);
  }
  Block dyn_only{"BSDynamicTriShape", w.bytes()};
  const auto nif_empty = fo4::nif::read_nif(build_nif({"head"}, {dyn_only}, {0}));
  const auto shapes_empty = fo4::nif::read_shapes(nif_empty);
  ASSERT_EQ(shapes_empty.size(), 1U);
  ASSERT_EQ(shapes_empty[0].dynamic_verts.size(), 12U);
  expect_floats(shapes_empty[0].dynamic_verts,
                {1.0f, 2.0f, 3.0f, 1.0f, 4.0f, 5.0f, 6.0f, 0.5f, 7.0f, 8.0f, 9.0f, 0.0f});
  expect_floats(shapes_empty[0].verts, {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f, 9.0f});

  // Case 2: non-empty static buffer plus trailing dynamic buffer.
  auto with_static = triangle_block("BSDynamicTriShape", Transform{});
  Writer w2;
  w2.append(with_static.data);
  w2.u32(3U * 16U);
  for (const auto& v : verts) {
    for (float c : v) w2.f32(c);
  }
  Block dyn_both{"BSDynamicTriShape", w2.bytes()};
  const auto nif_both = fo4::nif::read_nif(build_nif({"head"}, {dyn_both}, {0}));
  const auto shapes_both = fo4::nif::read_shapes(nif_both);
  ASSERT_EQ(shapes_both.size(), 1U);
  expect_floats(shapes_both[0].verts, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f});
  ASSERT_EQ(shapes_both[0].dynamic_verts.size(), 12U);
  EXPECT_EQ(shapes_both[0].tris, (std::vector<std::uint16_t>{0, 1, 2}));
}

TEST(NifGeometry, RespectsVertexPresenceFlagBitZeroWhenPositionsOmitted) {
  // Flags with UV and normal only (bit 0 clear), stride = 8 bytes (no position slot).
  const std::uint32_t flags = k_has_uv | k_has_normal;
  Writer vbuf;
  for (int i = 0; i < 3; ++i) {
    vbuf.u16(0x3800U);  // uv.x = 0.5
    vbuf.u16(0x3400U);  // uv.y = 0.25
    vbuf.u8(128U);      // normal.x
    vbuf.u8(128U);      // normal.y
    vbuf.u8(255U);      // normal.z
    vbuf.u8(128U);      // bitangent.y
  }
  const auto nif = fo4::nif::read_nif(
      build_nif({"s"}, {shape_block("BSTriShape", 0, Transform{}, flags, 8, vbuf.bytes(), {0, 1, 2})}, {0}));
  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), 1U);
  EXPECT_TRUE(shapes[0].verts.empty());
  EXPECT_EQ(shapes[0].uvs.size(), 6U);
  EXPECT_EQ(shapes[0].normals.size(), 9U);
  EXPECT_EQ(shapes[0].tris, (std::vector<std::uint16_t>{0, 1, 2}));
}

TEST(NifGeometry, ValidatesDynamicVertexTriangleCoverageWhenPositionsOmitted) {
  // Omitted positions (stride 8) with 3 vertices, triangle {0,1,2}, and only 1 dynamic vec4 -> reject.
  const std::uint32_t flags = k_has_uv | k_has_normal;
  Writer vbuf;
  for (int i = 0; i < 3; ++i) {
    vbuf.u16(0x3800U);
    vbuf.u16(0x3400U);
    vbuf.u8(128U);
    vbuf.u8(128U);
    vbuf.u8(255U);
    vbuf.u8(128U);
  }
  auto base = shape_block("BSDynamicTriShape", 0, Transform{}, flags, 8, vbuf.bytes(), {0, 1, 2});
  Writer w;
  w.append(base.data);
  w.u32(16U);
  for (float c : {1.0f, 2.0f, 3.0f, 1.0f}) w.f32(c);
  const auto nif_short = fo4::nif::read_nif(build_nif({"s"}, {Block{"BSDynamicTriShape", w.bytes()}}, {0}));
  expect_parse_error([&] { (void)fo4::nif::read_shapes(nif_short); }, "does not cover triangle indices");

  // Static positions present with partial dynamic buffer (1 vec4 for 3 static verts) -> still allowed.
  auto with_static = triangle_block("BSDynamicTriShape", Transform{});
  Writer w_partial;
  w_partial.append(with_static.data);
  w_partial.u32(16U);
  for (float c : {1.0f, 2.0f, 3.0f, 1.0f}) w_partial.f32(c);
  const auto nif_partial =
      fo4::nif::read_nif(build_nif({"s"}, {Block{"BSDynamicTriShape", w_partial.bytes()}}, {0}));
  const auto shapes_partial = fo4::nif::read_shapes(nif_partial);
  ASSERT_EQ(shapes_partial.size(), 1U);
  EXPECT_EQ(shapes_partial[0].verts.size(), 9U);
  EXPECT_EQ(shapes_partial[0].dynamic_verts.size(), 4U);
}

namespace {

std::vector<std::byte> decoder_sample() {
  fo4::nif::ScannedConnectPoint point;
  point.parent = "P-Spine";
  point.name = "Socket";
  const fo4::nif::Segment segment{0, 12, 0, {}};
  return build_nif({"root", "shape", "shader"},
                   {node_block("BSMultiBoundNode", Transform{}, {1, 2}, root_trailer()),
                    shape_with_refs("BSTriShape", 1, Transform{}, k_full, 16, 3, 4, 5, triangle_vertices(), {0, 1, 2}),
                    sub_index_shape_block(4, 5, segment_table_bytes(12, 1, {segment})),
                    skin_instance_block(6, {0}), lighting_shader_block(2, 7), alpha_block(0x1ED, 128),
                    bone_data_block(1), texture_set_record({"textures\\a.dds", "textures\\a_n.dds"}),
                    connect_parents_block({point}), connect_children_block(false, {"Socket"})},
                   {0});
}

void decode_every_block(std::span<const std::byte> bytes) {
  const auto nif = fo4::nif::read_nif(bytes);
  static_cast<void>(fo4::nif::read_shapes(nif));
  static_cast<void>(fo4::nif::read_connect_parents(nif));
  static_cast<void>(fo4::nif::read_connect_children(nif));
  for (std::uint32_t block = 0; block < nif.blocks().size(); ++block) {
    const auto& type = nif.blocks()[block].type;
    if (type.find("ShaderProperty") != std::string::npos) static_cast<void>(fo4::nif::read_shader(nif, block));
    if (type == "BSSubIndexTriShape") static_cast<void>(fo4::nif::read_segments(nif, block));
    if (type == "BSSkin::Instance") static_cast<void>(fo4::nif::read_bones(nif, block));
  }
}

}  // namespace

// Constraint: a corrupted block size, count or ref in a NIF must end in parse_error in the container and in every block decoder.
TEST(NifFile, CorruptedFilesStayInsideTheParseErrorContract) {
  const auto sample = decoder_sample();
  const auto stats = fo4::test::expect_closed_under_corruption<fo4::parse_error>(
      sample, sample.size(), [](const std::vector<std::byte>& bytes) { decode_every_block(bytes); });
  EXPECT_GT(stats.rejected, 0u);
}

}  // namespace test_nif_suite

namespace test_nif_ref_tables_suite {

namespace {

using nif_build::Block;
using nif_build::Writer;

const fo4::nif::Transform k_identity{};

void set_i32(std::vector<std::byte>& bytes, std::size_t at, std::int32_t value) {
  fo4::nif::write_detail::write_int(bytes, at, value);
}

Block with_refs(Block block, std::size_t count_at, std::int32_t extra, std::int32_t controller) {
  Writer ref;
  ref.i32(extra);
  block.data.insert(block.data.begin() + static_cast<std::ptrdiff_t>(count_at + 4), ref.bytes().begin(),
                    ref.bytes().end());
  set_i32(block.data, count_at, 1);
  set_i32(block.data, count_at + 8, controller);
  return block;
}

Block dismember_instance() {
  Writer w;
  w.i32(0);
  w.i32(6);
  w.i32(5);
  w.u32(1);
  w.i32(1);
  w.u32(1);
  w.u32(0);
  return Block{"BSDismemberSkinInstance", w.bytes()};
}

Block multi_bound_node() {
  Writer tail;
  tail.i32(6);
  tail.u32(0);
  return nif_build::named_node_block("BSMultiBoundNode", 0, k_identity, {}, tail.bytes());
}

Block tailed_node(const std::string& type, std::size_t tail_bytes) {
  return with_refs(nif_build::named_node_block(type, 0, k_identity, {}, std::vector<std::byte>(tail_bytes)), 4, 5, 2);
}

Block lod_node() {
  Writer tail;
  tail.u16(0);
  tail.u32(0);
  tail.i32(-1);
  return with_refs(nif_build::named_node_block("NiLODNode", 0, k_identity, {}, tail.bytes()), 4, 5, 2);
}

Block dynamic_shape() {
  Writer tail;
  tail.u32(16);
  for (const float value : {7.0f, 8.0f, 9.0f, 10.0f}) tail.f32(value);
  return with_refs(nif_build::shape_with_refs("BSDynamicTriShape", 0, k_identity, nif_build::k_full, 16, 5, 3, 2,
                                              nif_build::triangle_vertices(), {0, 1, 2},
                                              nif_build::k_triangle_sphere, tail.bytes()),
                   4, 6, 4);
}

Block mesh_lod_shape() {
  Writer tail;
  tail.u32(1);
  tail.u32(0);
  tail.u32(0);
  return with_refs(nif_build::shape_with_refs("BSMeshLODTriShape", 0, k_identity, nif_build::k_full, 16, 5, 3, 2,
                                              nif_build::triangle_vertices(), {0, 1, 2},
                                              nif_build::k_triangle_sphere, tail.bytes()),
                   4, 6, 4);
}

Block key_data(const std::string& type, std::uint32_t interpolation, std::size_t value_floats) {
  Writer w;
  w.u32(1);
  w.u32(interpolation);
  w.f32(0.5f);
  const std::size_t floats = interpolation == 2 ? 3 * value_floats : value_floats;
  for (std::size_t i = 0; i < floats; ++i) w.f32(1.0f + static_cast<float>(i));
  return Block{type, w.bytes()};
}

Block tree_node() {
  Writer tail;
  tail.u32(2);
  tail.i32(2);
  tail.i32(3);
  tail.u32(1);
  tail.i32(4);
  return with_refs(nif_build::named_node_block("BSTreeNode", 0, k_identity, {}, tail.bytes()), 4, 5, 2);
}

TEST(NifRefTables, MergeRemapsExactlyTheOffsetsRefOffsetsNames) {
  const auto base = fo4::nif::read_nif(nif_build::build_nif(
      {"root"}, {nif_build::named_node_block("NiNode", 0, k_identity, {})}, {0}));
  constexpr std::uint32_t k_base_blocks = 1;

  const fo4::nif::Segment segment{0, 2, 0, {}};
  fo4::nif::ScannedConnectPoint point;
  point.parent = "P-Spine";
  point.name = "Socket";
  Writer bool_keys;
  bool_keys.u32(1);
  bool_keys.u32(1);
  bool_keys.f32(0.5f);
  bool_keys.u8(1);

  nif_build::LightingFields lighting;
  lighting.name = 0;
  lighting.texture_set = 4;
  const std::vector<Block> donor_blocks{
      with_refs(nif_build::named_node_block("NiNode", 0, k_identity, {1, 8}), 4, 5, 2),
      with_refs(nif_build::shape_with_refs("BSTriShape", 0, k_identity, nif_build::k_full, 16, 5, 3, 2,
                                           nif_build::triangle_vertices(), {0, 1, 2}, nif_build::k_triangle_sphere),
                4, 6, 4),
      with_refs(nif_build::alpha_block(0x12ED, 128), 4, 4, 5),
      with_refs(nif_build::full_lighting_shader_block(lighting), 8, 4, 2),
      nif_build::texture_set_record({"textures\\a.dds"}),
      nif_build::skin_instance_block(6, {1, 0}, 0),
      nif_build::bone_data_block(2),
      dismember_instance(),
      multi_bound_node(),
      tree_node(),
      tailed_node("BSFadeNode", 0),
      tailed_node("BSLeafAnimNode", 0),
      tailed_node("BSOrderedNode", 17),
      tailed_node("BSValueNode", 5),
      tailed_node("NiBillboardNode", 2),
      tailed_node("NiSwitchNode", 6),
      with_refs(nif_build::sub_index_shape_block(3, 2, nif_build::segment_table_bytes(2, 1, {segment})), 4, 6, 4),
      mesh_lod_shape(),
      dynamic_shape(),
      lod_node(),
      tailed_node("BSRangeNode", 3),
      tailed_node("BSDebrisNode", 3),
      tailed_node("NiSortAdjustNode", 4),
      tailed_node("BSBlastNode", 3),
      tailed_node("BSDamageStage", 3),
      nif_build::connect_parents_block({point}),
      nif_build::connect_children_block(false, {"Socket"}),
      key_data("NiFloatData", 1, 1),
      key_data("NiFloatData", 2, 1),
      key_data("NiPosData", 1, 3),
      Block{"NiBoolData", bool_keys.bytes()},
      Block{"NiTransformData", std::vector<std::byte>(12)},
  };
  const std::vector<std::size_t> expected_refs{4, 5, 2, 3, 0, 4, 0, 4, 1, 5, 2, 2, 2, 2, 2, 2,
                                               4, 5, 5, 2, 2, 2, 2, 2, 2, 0, 0, 0, 0, 0, 0, 0};
  ASSERT_EQ(expected_refs.size(), donor_blocks.size());
  const auto donor = fo4::nif::read_nif(nif_build::build_nif({"root"}, donor_blocks, {0}));

  const auto merged_bytes = fo4::nif::merge_nif_into(base, donor, 0);
  const auto merged_nif = fo4::nif::read_nif(merged_bytes);
  const auto merged = fo4::nif::write_detail::load_model(merged_nif);
  const auto donor_model = fo4::nif::write_detail::load_model(donor);
  ASSERT_EQ(merged.blocks.size(), donor_blocks.size() + std::size_t{k_base_blocks});

  for (std::uint32_t d = 0; d < donor_blocks.size(); ++d) {
    auto expected = donor_model.blocks[d];
    std::size_t moved = 0;
    for (const auto offset : fo4::nif::write_detail::ref_offsets(donor_model, d, true)) {
      const auto value = fo4::nif::write_detail::int_at(expected, offset);
      if (value < 0) continue;
      set_i32(expected, offset, value + static_cast<std::int32_t>(k_base_blocks));
      ++moved;
    }
    EXPECT_EQ(moved, expected_refs[d]) << "donor block " << d << " (" << donor_blocks[d].type << ")";
    EXPECT_EQ(merged.blocks[d + k_base_blocks], expected)
        << "donor block " << d << " (" << donor_blocks[d].type << ") differs from the ref_offsets remap";
  }
}

}

}  // namespace test_nif_ref_tables_suite
