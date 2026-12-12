#include "fo4/forms/facegen_export.hpp"

#include "fo4/nif/nif.hpp"
#include "fo4/nif/shape/facegen_bones.hpp"
#include "fo4/nif/shape/facegen_shape.hpp"
#include "fo4/nif/tri_file.hpp"
#include "fo4/texture/dds.hpp"
#include "nif_fixture.hpp"
#include "npc_visual_fixture.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using fo4::forms::FaceGenState;
using fo4::nif::read_nif;
using fo4::nif::read_shape;

constexpr std::uint16_t k_half_one = 0x3C00;
constexpr std::uint16_t k_half_two = 0x4000;

std::vector<std::byte> half_vertices(const std::vector<std::array<std::uint16_t, 3>>& positions) {
  nif_fixture::Writer w;
  for (const auto& p : positions) {
    for (const auto value : p) w.u16(value);
    w.u16(0x1234);
  }
  return w.bytes();
}

std::vector<std::byte> part_nif(const std::string& shape_name, const std::vector<std::string>& textures,
                                const std::vector<std::array<std::uint16_t, 3>>& positions) {
  const std::vector<nif_fixture::Block> blocks{
      nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1}),
      nif_fixture::shape_block("BSTriShape", 1, fo4::nif::Transform{}, 1U, 8, -1, 2, -1, half_vertices(positions),
                               {0, 1, 2}),
      nif_fixture::lighting_shader_block(1, 2, 3, 0x80400201U, 0x21U),
      nif_fixture::texture_set_block(textures),
  };
  return nif_fixture::build_nif({"Root", shape_name, "materials\\a.bgsm", "textures\\a_d.dds"}, blocks, {0});
}

std::vector<std::byte> head_nif() { return part_nif("HeadShape", {"textures\\head_d.dds", "textures\\n.dds"}, {{0, 0, 0}, {k_half_one, 0, 0}, {0, k_half_two, 0}}); }

std::vector<std::byte> eye_nif() { return part_nif("EyeShape", {"textures\\eye_d.dds", "textures\\n.dds"}, {{0, 0, 0}, {0, 0, k_half_one}, {k_half_one, k_half_one, 0}}); }

std::vector<std::byte> tri_bytes() {
  std::vector<std::byte> out;
  const auto put = [&out](const void* data, std::size_t size) {
    const auto* bytes = static_cast<const std::byte*>(data);
    out.insert(out.end(), bytes, bytes + size);
  };
  const auto put_i32 = [&](std::int32_t value) { put(&value, 4); };
  const std::int32_t vertices = 3;
  put("FRTRI003", 8);
  put_i32(vertices);
  put_i32(1);
  put_i32(0);
  put_i32(0);
  put_i32(0);
  put_i32(vertices);
  put_i32(1);
  put_i32(1);
  put_i32(0);
  put_i32(0);
  for (int i = 0; i < 4; ++i) put_i32(0);
  const std::vector<float> positions(9, 0.0f);
  put(positions.data(), positions.size() * 4);
  const std::vector<std::int32_t> tri_block(3, 0);
  put(tri_block.data(), tri_block.size() * 4);
  const std::vector<float> uv_block(6, 0.5f);
  put(uv_block.data(), uv_block.size() * 4);
  put(tri_block.data(), tri_block.size() * 4);
  const std::string name = "Fat";
  put_i32(static_cast<std::int32_t>(name.size() + 1));
  put(name.c_str(), name.size() + 1);
  const float scale = 0.25f;
  put(&scale, 4);
  const std::vector<std::int16_t> raw{0, 0, 0, 4, 0, 0, 0, -8, 4};
  put(raw.data(), raw.size() * 2);
  return out;
}

fo4::FormKey npc_key() {
  return fo4::FormKey{fo4::PluginKey::from_filename("Test.esm"), fo4::LocalFormId{0x1234}};
}

fo4::forms::HeadPart head_part(const std::string& id, const std::string& model, std::uint32_t type, bool tri) {
  fo4::forms::HeadPart part;
  part.editor_id = id;
  part.model_entry = model;
  part.part_type = type;
  if (tri) part.tri_parts.push_back({2, "meshes/head.tri"});
  return part;
}

fo4::forms::NpcFaceGen npc_data() {
  fo4::forms::NpcFaceGen data;
  data.npc = npc_key();
  data.head_parts.push_back(head_part("EyeShape", "meshes/eye.nif", 2, false));
  data.head_parts.push_back(head_part("HeadShape", "meshes/head.nif", 1, true));
  fo4::forms::NpcMorphSliderWeight slider;
  slider.tri_morph_name = "Fat";
  slider.tri_weight = 0.5f;
  data.morph_sliders.push_back(slider);
  return data;
}

fo4::forms::FaceGenAssetReader fake_assets() {
  const std::map<std::string, std::vector<std::byte>> files{
      {"meshes/head.nif", head_nif()}, {"meshes/eye.nif", eye_nif()}, {"meshes/head.tri", tri_bytes()}};
  return [files](std::string_view path) -> std::optional<std::vector<std::byte>> {
    const auto found = files.find(std::string(path));
    if (found == files.end()) return std::nullopt;
    return found->second;
  };
}

constexpr const char* k_assets = "meshes/actors/character/characterassets/";

fo4::nif::Transform at(float x, float y, float z) {
  fo4::nif::Transform xf;
  xf.t[0] = x;
  xf.t[1] = y;
  xf.t[2] = z;
  return xf;
}

std::vector<std::byte> bone_rig_nif(std::uint8_t last_bone_index = 1) {
  const std::uint32_t flags = nif_fixture::k_full | nif_fixture::k_has_uv | nif_fixture::k_has_normal |
                              nif_fixture::k_has_tangent | nif_fixture::k_has_colour | nif_fixture::k_has_skin;
  std::vector<std::byte> vertices;
  const std::array<std::array<float, 3>, 2> points{{{2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f}}};
  for (std::uint8_t bone = 0; bone < 2; ++bone) {
    auto vertex = nif_fixture::skinned_vertex(points[bone][0], points[bone][1], points[bone][2], bone == 1 ? last_bone_index : bone);
    vertex.weights[1] = 0;
    vertex.weights[2] = 0;
    const auto bytes = nif_fixture::encode_vertex(vertex);
    vertices.insert(vertices.end(), bytes.begin(), bytes.end());
  }
  nif_fixture::BoneFixture a{"skin_bone_A", {}, 1.0f, {1, 0, 0, 0, 1, 0, 0, 0, 1}, {-1.0f, 0.0f, 0.0f}, 1.0f};
  nif_fixture::BoneFixture b{"skin_bone_B", {}, 1.0f, {1, 0, 0, 0, 1, 0, 0, 0, 1}, {-1.0f, -2.0f, 0.0f}, 1.0f};
  const std::vector<nif_fixture::Block> blocks{
      nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1, 2, 3}),
      nif_fixture::node_block("NiNode", 1, at(1.0f, 0.0f, 0.0f), {}),
      nif_fixture::node_block("NiNode", 2, at(1.0f, 2.0f, 0.0f), {}),
      nif_fixture::shape_block("BSTriShape", 3, fo4::nif::Transform{}, flags, 44, 4, 6, -1, vertices, {0, 1, 0}),
      nif_fixture::skin_instance_block(0, 5, {1, 2}),
      nif_fixture::bone_data_block({a, b}),
      nif_fixture::lighting_shader_block(1, 4, 7, 0x80400201U, 0x21U),
      nif_fixture::texture_set_block({"textures\\head_d.dds", "textures\\n.dds"}),
  };
  return nif_fixture::build_nif({"Root", "skin_bone_A", "skin_bone_B", "HeadShape", "materials\\a.bgsm"}, blocks, {0});
}

std::vector<std::byte> bone_skeleton_nif() {
  const std::vector<nif_fixture::Block> blocks{
      nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1}),
      nif_fixture::node_block("NiNode", 1, fo4::nif::Transform{}, {2}),
      nif_fixture::node_block("NiNode", 2, fo4::nif::Transform{}, {}),
  };
  return nif_fixture::build_nif({"Root", "skin_bone_A", "skin_bone_B"}, blocks, {0});
}

std::string region_json() {
  return R"([{"ID":5,"BonesA":[{"Bone":"bone_A",
    "Maxima":{"Position":{"x":0,"y":0,"z":2},"Rotation":{"x":0,"y":0,"z":90},"Scale":{"x":0.5,"y":0,"z":0}},
    "Minima":{"Position":{"x":0,"y":0,"z":-1},"Rotation":{"x":0,"y":0,"z":-90},"Scale":{"x":-0.5,"y":0,"z":0}}}]}])";
}

std::vector<float> bake(const std::array<float, 7>& values, float intensity, std::uint32_t region = 5) {
  const auto rig = read_nif(bone_rig_nif());
  const auto skeleton = read_nif(bone_skeleton_nif());
  const auto regions = fo4::nif::parse_face_bone_regions(region_json());
  const std::vector<fo4::nif::FaceBoneMorph> morphs{{region, values}};
  const std::vector<float> positions{2.0f, 0.0f, 0.0f, 2.0f, 2.0f, 0.0f};
  const auto out = fo4::nif::apply_face_bones(rig, 3, skeleton, regions, morphs, intensity, positions);
  return out ? *out : std::vector<float>{};
}

void expect_points(const std::vector<float>& actual, const std::vector<float>& expected) {
  ASSERT_EQ(actual.size(), expected.size());
  for (std::size_t i = 0; i < expected.size(); ++i) EXPECT_NEAR(actual[i], expected[i], 1e-4f) << i;
}

fo4::forms::FaceGenAssetReader bone_assets() {
  const std::map<std::string, std::vector<std::byte>> files{
      {std::string(k_assets) + "basemalehead.nif", bone_rig_nif()},
      {std::string(k_assets) + "basemalehead_facebones.nif", bone_rig_nif()},
      {std::string(k_assets) + "skeleton_facebones.nif", bone_skeleton_nif()},
      {std::string(k_assets) + "humanracefacialboneregionsmale.txt", [] {
         const auto json = region_json();
         const auto* data = reinterpret_cast<const std::byte*>(json.data());
         return std::vector<std::byte>(data, data + json.size());
       }()}};
  return [files](std::string_view path) -> std::optional<std::vector<std::byte>> {
    const auto found = files.find(std::string(path));
    if (found == files.end()) return std::nullopt;
    return found->second;
  };
}

fo4::forms::NpcFaceGen bone_npc() {
  fo4::forms::NpcFaceGen data;
  data.npc = npc_key();
  data.head_parts.push_back(head_part("HeadShape", std::string(k_assets) + "basemalehead.nif", 1, false));
  fo4::forms::NpcFaceBoneMorph morph;
  morph.region_index = 5;
  morph.position = {0.0f, 0.0f, 0.5f};
  data.face_bone_morphs.push_back(morph);
  data.facial_morph_intensity = 2.0f;
  return data;
}

const fo4::nif::Shape* find_shape(const std::vector<fo4::nif::Shape>& shapes, const std::string& name) {
  for (const auto& shape : shapes) {
    if (shape.name == name) return &shape;
  }
  return nullptr;
}

}

TEST(FaceGenShape, WritePositionsRoundsHalvesAndKeepsEveryOtherByte) {
  const auto file = head_nif();
  const auto nif = read_nif(file);
  const std::vector<float> moved{0.0f, 0.0f, 0.0f, 1.5f, 0.0f, 0.0f, 0.0f, 2.0f, 0.25f};
  const auto out = fo4::nif::write_shape_positions(nif, 1, moved);
  const auto shape = read_shape(read_nif(out), 1);
  ASSERT_EQ(shape.verts.size(), 9U);
  for (std::size_t i = 0; i < 9; ++i) EXPECT_FLOAT_EQ(shape.verts[i], moved[i]) << i;
  ASSERT_EQ(out.size(), file.size());
  const auto vertices_at = nif.blocks()[1].offset + nif.blocks()[1].size - 6 - 3 * 8;
  for (std::size_t v = 0; v < 3; ++v) {
    EXPECT_EQ(out[vertices_at + v * 8 + 6], file[vertices_at + v * 8 + 6]);
    EXPECT_EQ(out[vertices_at + v * 8 + 7], file[vertices_at + v * 8 + 7]);
  }
  EXPECT_EQ(read_shape(read_nif(out), 1).tris, read_shape(nif, 1).tris);
  EXPECT_THROW(fo4::nif::write_shape_positions(nif, 1, std::vector<float>(6, 0.0f)), std::invalid_argument);
  EXPECT_THROW(fo4::nif::write_shape_positions(nif, 0, moved), std::invalid_argument);
}

TEST(FaceGenShape, MarkSetsDescriptorBit41AndLeavesTheGeometry) {
  const auto file = head_nif();
  const auto nif = read_nif(file);
  const auto out = fo4::nif::mark_facegen_shapes(nif);
  const auto marked = read_nif(out);
  EXPECT_EQ(read_shape(marked, 1).verts, read_shape(nif, 1).verts);
  const auto vertices_at = marked.blocks()[1].offset + marked.blocks()[1].size - 6 - 3 * 8;
  std::uint32_t high = 0;
  for (std::size_t i = 0; i < 4; ++i) high |= std::to_integer<std::uint32_t>(out[vertices_at - 14 + i]) << (8U * i);
  EXPECT_NE(high & (1U << 9), 0U);
  std::uint32_t before = 0;
  for (std::size_t i = 0; i < 4; ++i) before |= std::to_integer<std::uint32_t>(file[vertices_at - 14 + i]) << (8U * i);
  EXPECT_EQ(before & (1U << 9), 0U);
}

TEST(FaceGenExport, BakesTriMorphsMergesPartsAndRepointsTheHeadTextures) {
  const auto result = fo4::forms::build_facegen_nif(npc_data(), fake_assets(), fo4::forms::facegen_texture_stem(npc_key()));
  ASSERT_EQ(result.files.size(), 1U);
  EXPECT_EQ(result.files[0].path, "Meshes/Actors/Character/FaceGenData/FaceGeom/Test.esm/00001234.nif");

  const auto merged = read_nif(result.files[0].bytes);
  const auto shapes = fo4::nif::read_shapes(merged);
  ASSERT_EQ(shapes.size(), 2U);
  const auto* head = find_shape(shapes, "HeadShape");
  const auto* eye = find_shape(shapes, "EyeShape");
  ASSERT_NE(head, nullptr);
  ASSERT_NE(eye, nullptr);
  const std::vector<float> expected{0.0f, 0.0f, 0.0f, 1.0f + 0.5f * 1.0f, 0.0f, 0.0f, 0.0f, 2.0f - 0.5f * 2.0f, 0.5f * 1.0f};
  ASSERT_EQ(head->verts.size(), 9U);
  for (std::size_t i = 0; i < 9; ++i) EXPECT_FLOAT_EQ(head->verts[i], expected[i]) << i;
  EXPECT_FLOAT_EQ(eye->verts[5], 1.0f);
  ASSERT_TRUE(result.head_morph.has_value());
  EXPECT_EQ(result.head_morph->base_positions, read_shape(read_nif(head_nif()), 1).verts);
  EXPECT_EQ(result.head_morph->morphed_positions, head->verts);
  EXPECT_EQ(result.head_morph->tris, head->tris);

  const auto& textures = head->textures;
  ASSERT_GE(textures.size(), 8U);
  const std::string stem = "Data\\Textures\\Actors\\Character\\FaceCustomization\\Test.esm\\00001234";
  EXPECT_EQ(textures[0], stem + "_d.dds");
  EXPECT_EQ(textures[1], stem + "_msn.dds");
  EXPECT_EQ(textures[7], stem + "_s.dds");
  EXPECT_EQ(eye->textures[0], "textures\\eye_d.dds");

  std::uint32_t group = static_cast<std::uint32_t>(merged.blocks().size());
  for (const auto& node : merged.nodes()) {
    if (node.name == "BSFaceGenNiNodeSkinned") group = node.block;
  }
  ASSERT_LT(group, merged.blocks().size());
  std::size_t grouped = 0;
  for (std::uint32_t block = 0; block < merged.blocks().size(); ++block) {
    if (fo4::nif::is_shape_block_type(merged.blocks()[block].type)) {
      EXPECT_EQ(merged.parent(block), static_cast<std::int32_t>(group));
      ++grouped;
    }
  }
  EXPECT_EQ(grouped, 2U);
}

TEST(FaceGenExport, NeedsAHeadPartWithAReadableModel) {
  auto data = npc_data();
  data.head_parts.clear();
  EXPECT_THROW(fo4::forms::build_facegen_nif(data, fake_assets(), "x"), fo4::forms::FaceGenExportError);
  data = npc_data();
  data.head_parts[1].model_entry = "meshes/none.nif";
  EXPECT_THROW(fo4::forms::build_facegen_nif(data, fake_assets(), "x"), fo4::forms::FaceGenExportError);
}

TEST(FaceGenExport, ASliderWithoutAMatchingMorphLeavesThePositionsAlone) {
  auto data = npc_data();
  data.morph_sliders[0].tri_morph_name = "Absent";
  const auto result = fo4::forms::build_facegen_nif(data, fake_assets(), "x");
  const auto shapes = fo4::nif::read_shapes(read_nif(result.files[0].bytes));
  const auto head = find_shape(shapes, "HeadShape");
  ASSERT_NE(head, nullptr);
  EXPECT_FLOAT_EQ(head->verts[3], 1.0f);
  EXPECT_FLOAT_EQ(head->verts[7], 2.0f);
  EXPECT_FALSE(result.head_morph.has_value());
}

TEST(FaceGenBones, ParsesTheRegionTable) {
  const auto regions = fo4::nif::parse_face_bone_regions(region_json());
  ASSERT_EQ(regions.size(), 1U);
  EXPECT_EQ(regions[0].id, 5U);
  ASSERT_EQ(regions[0].bones.size(), 1U);
  EXPECT_EQ(regions[0].bones[0].bone, "bone_A");
  EXPECT_FLOAT_EQ(regions[0].bones[0].maxima.position[2], 2.0f);
  EXPECT_FLOAT_EQ(regions[0].bones[0].minima.rotation[2], -90.0f);
  EXPECT_THROW(fo4::nif::parse_face_bone_regions("{}"), std::invalid_argument);
  EXPECT_THROW(fo4::nif::parse_face_bone_regions("[{\"ID\":1}]"), std::invalid_argument);
}

TEST(FaceGenBones, PositiveValuesUseTheMaximumTimesIntensityAndChildrenFollowTheirParent) {
  expect_points(bake({0, 0, 0.5f, 0, 0, 0, 0}, 2.0f), {2, 0, 2, 2, 2, 2});
}

TEST(FaceGenBones, NegativeValuesUseTheMinimum) {
  expect_points(bake({0, 0, -0.5f, 0, 0, 0, 0}, 1.0f), {2, 0, -0.5f, 2, 2, -0.5f});
}

TEST(FaceGenBones, RotationIsNegatedAboutTheBoneAndInherited) {
  expect_points(bake({0, 0, 0, 0, 0, 1.0f, 0}, 1.0f), {1, -1, 0, 3, -1, 0});
}

TEST(FaceGenBones, ScaleStretchesEachAxisByItsOwnRange) {
  expect_points(bake({0, 0, 0, 0, 0, 0, 1.0f}, 1.0f), {2.5f, 0, 0, 2.5f, 2, 0});
}

TEST(FaceGenBones, UnknownRegionsMoveNothingAndBadShapesThrow) {
  EXPECT_TRUE(bake({0, 0, 0.5f, 0, 0, 0, 0}, 1.0f, 99).empty());
  const auto rig = read_nif(bone_rig_nif());
  const auto skeleton = read_nif(bone_skeleton_nif());
  const std::vector<float> short_positions{2.0f, 0.0f, 0.0f};
  EXPECT_THROW(fo4::nif::apply_face_bones(rig, 3, skeleton, {}, {}, 1.0f, short_positions), std::invalid_argument);
}

TEST(FaceGenBones, ABoneIndexPastTheBoneListIsRefusedBeforeAnyPositionMoves) {
  const auto rig = read_nif(bone_rig_nif(2));
  const auto skeleton = read_nif(bone_skeleton_nif());
  const auto regions = fo4::nif::parse_face_bone_regions(region_json());
  const std::vector<fo4::nif::FaceBoneMorph> morphs{{5, {0, 0, 0.5f, 0, 0, 0, 0}}};
  const std::vector<float> positions{2.0f, 0.0f, 0.0f, 2.0f, 2.0f, 0.0f};
  EXPECT_THROW(fo4::nif::apply_face_bones(rig, 3, skeleton, regions, morphs, 1.0f, positions), std::runtime_error);
}

TEST(FaceGenExport, AppliesFaceBoneMorphsToAHumanraceHead) {
  const auto result = fo4::forms::build_facegen_nif(bone_npc(), bone_assets(), "x");
  const auto shapes = fo4::nif::read_shapes(read_nif(result.files[0].bytes));
  const auto head = find_shape(shapes, "HeadShape");
  ASSERT_NE(head, nullptr);
  expect_points(head->verts, {2, 0, 2, 2, 2, 2});
  for (const auto& note : result.notes) EXPECT_EQ(note.find("face-bone"), std::string::npos) << note;
}

TEST(FaceGenExport, AppliesFaceBoneMorphsToANonHumanRaceWithItsOwnTableOrTheHumanraceOne) {
  auto ghoul = bone_npc();
  ghoul.race_editor_id = "GhoulRace";
  ghoul.head_parts[0].model_entry = std::string(k_assets) + "GhoulHead.nif";
  const auto assets = bone_assets();
  std::string table = region_json();
  table.replace(table.find("\"z\":2"), 5, "\"z\":1");
  const auto read = [&](bool own_table, bool rig) {
    return [&, own_table, rig](std::string_view path) -> std::optional<std::vector<std::byte>> {
      const std::string name(path);
      if (name == std::string(k_assets) + "GhoulHead.nif") return assets(std::string(k_assets) + "basemalehead.nif");
      if (name == std::string(k_assets) + "GhoulHead_facebones.nif") {
        return rig ? assets(std::string(k_assets) + "basemalehead_facebones.nif") : std::nullopt;
      }
      if (name == std::string(k_assets) + "ghoulracefacialboneregionsmale.txt") {
        if (!own_table) return std::nullopt;
        const auto* data = reinterpret_cast<const std::byte*>(table.data());
        return std::vector<std::byte>(data, data + table.size());
      }
      if (name.find("basemalehead") != std::string::npos) return std::nullopt;
      return assets(path);
    };
  };
  const auto shape_of = [](const fo4::forms::FaceGenExport& result) {
    return find_shape(fo4::nif::read_shapes(read_nif(result.files[0].bytes)), "HeadShape")->verts;
  };
  const auto noted = [](const fo4::forms::FaceGenExport& result, const std::string& text) {
    return std::count_if(result.notes.begin(), result.notes.end(), [&](const std::string& note) { return note.find(text) != std::string::npos; });
  };

  const auto own = fo4::forms::build_facegen_nif(ghoul, read(true, true), "x");
  expect_points(shape_of(own), {2, 0, 1, 2, 2, 1});
  EXPECT_EQ(noted(own, "face-bone"), 0);

  const auto borrowed = fo4::forms::build_facegen_nif(ghoul, read(false, true), "x");
  expect_points(shape_of(borrowed), {2, 0, 2, 2, 2, 2});
  EXPECT_EQ(noted(borrowed, "face-bone regions for GhoulRace come from the humanrace table"), 1);

  const auto unrigged = fo4::forms::build_facegen_nif(ghoul, read(true, false), "x");
  expect_points(shape_of(unrigged), {2, 0, 0, 2, 2, 0});
  EXPECT_EQ(noted(unrigged, "no _facebones.nif for HeadShape"), 1);
}

TEST(FaceGenExport, NamesAMissingRegionTable) {
  const auto assets = bone_assets();
  const auto missing = fo4::forms::build_facegen_nif(bone_npc(), [&](std::string_view path) -> std::optional<std::vector<std::byte>> {
    if (path.find("humanrace") != std::string_view::npos) return std::nullopt;
    return assets(path);
  }, "x");
  EXPECT_EQ(std::count_if(missing.notes.begin(), missing.notes.end(),
                          [](const std::string& note) { return note.find("region table") != std::string::npos; }), 1);
  const auto shapes = fo4::nif::read_shapes(read_nif(missing.files[0].bytes));
  const auto head = find_shape(shapes, "HeadShape");
  ASSERT_NE(head, nullptr);
  expect_points(head->verts, {2, 0, 0, 2, 2, 0});
}

TEST(FaceGenExport, RefusesAMissingBadRigOrBadRegionTableWithOneNamedNote) {
  const auto assets = bone_assets();
  const auto notes_with = [](const fo4::forms::FaceGenExport& result, const std::string& text) {
    return std::count_if(result.notes.begin(), result.notes.end(),
                         [&](const std::string& note) { return note.find(text) != std::string::npos; });
  };
  const auto build = [&](const std::string& tail, std::optional<std::vector<std::byte>> replacement) {
    return fo4::forms::build_facegen_nif(bone_npc(), [&](std::string_view path) -> std::optional<std::vector<std::byte>> {
      if (path.find(tail) != std::string_view::npos) return replacement;
      return assets(path);
    }, "x");
  };
  const std::vector<float> unmoved{2, 0, 0, 2, 2, 0};

  const auto no_rig = build("basemalehead_facebones.nif", std::nullopt);
  EXPECT_EQ(notes_with(no_rig, "no _facebones.nif for HeadShape"), 1);
  expect_points(find_shape(fo4::nif::read_shapes(read_nif(no_rig.files[0].bytes)), "HeadShape")->verts, unmoved);

  const auto bad_rig = build("basemalehead_facebones.nif", std::vector<std::byte>(16, std::byte{1}));
  EXPECT_EQ(notes_with(bad_rig, "face-bone morphs left off this part"), 1);
  expect_points(find_shape(fo4::nif::read_shapes(read_nif(bad_rig.files[0].bytes)), "HeadShape")->verts, unmoved);

  const std::string empty_table = "{}";
  const auto* table = reinterpret_cast<const std::byte*>(empty_table.data());
  const auto bad_table = build("humanrace", std::vector<std::byte>(table, table + empty_table.size()));
  EXPECT_EQ(notes_with(bad_table, "face-bone morphs (FMRS) are not applied"), 1);
  expect_points(find_shape(fo4::nif::read_shapes(read_nif(bad_table.files[0].bytes)), "HeadShape")->verts, unmoved);
}

TEST(FaceGenClassify, MissingStaleAndCurrentFollowTheHeadPartShapes) {
  const auto data = npc_data();
  const auto assets = fake_assets();
  EXPECT_EQ(fo4::forms::classify_facegen(data, {}, assets), FaceGenState::missing);
  const auto built = fo4::forms::build_facegen_nif(data, assets, "x").files[0].bytes;
  EXPECT_EQ(fo4::forms::classify_facegen(data, built, assets), FaceGenState::current);
  auto changed = data;
  changed.head_parts.push_back(head_part("Beard", "meshes/beard.nif", 4, false));
  EXPECT_EQ(fo4::forms::classify_facegen(changed, built, assets), FaceGenState::current);
  auto files = std::map<std::string, std::vector<std::byte>>{{"meshes/head.nif", head_nif()}, {"meshes/eye.nif", eye_nif()},
                                                             {"meshes/beard.nif", part_nif("BeardShape", {"textures\\b_d.dds"}, {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}})}};
  const fo4::forms::FaceGenAssetReader withBeard = [files](std::string_view path) -> std::optional<std::vector<std::byte>> {
    const auto found = files.find(std::string(path));
    if (found == files.end()) return std::nullopt;
    return found->second;
  };
  EXPECT_EQ(fo4::forms::classify_facegen(changed, built, withBeard), FaceGenState::stale);
  const std::vector<std::byte> junk(16, std::byte{1});
  EXPECT_EQ(fo4::forms::classify_facegen(data, junk, assets), FaceGenState::stale);
}

TEST(FaceGenClassify, ShapeNamesComeFromTheSourceMeshNotTheHeadPartEditorId) {
  auto data = npc_data();
  data.head_parts[0].editor_id = "HumanEyesMale";
  data.head_parts[1].editor_id = "MaleHeadDefault";
  const auto assets = fake_assets();
  const auto built = fo4::forms::build_facegen_nif(data, assets, "x").files[0].bytes;
  EXPECT_EQ(fo4::forms::classify_facegen(data, built, assets), FaceGenState::current);
}

namespace facegen_tint_tests {

namespace {

using Rgba = std::array<std::uint8_t, 4>;

std::vector<std::byte> dds(std::uint8_t dxgi, int width, int height, const std::vector<std::uint8_t>& blocks, int mips = 1) {
  fo4::texture::DdsInfo info;
  info.width = width;
  info.height = height;
  info.array_size = 1;
  info.depth = 1;
  info.mip_count = mips;
  info.format = *fo4::texture::lookup_format(dxgi);
  auto bytes = fo4::texture::build_dds_header(info);
  bytes.insert(bytes.end(), blocks.begin(), blocks.end());
  const auto* raw = reinterpret_cast<const std::byte*>(bytes.data());
  return std::vector<std::byte>(raw, raw + bytes.size());
}

std::vector<std::byte> bc1_halves(Rgba left, Rgba right) {
  std::vector<std::uint8_t> rgba(8 * 8 * 4);
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      const auto& c = x < 4 ? left : right;
      std::copy(c.begin(), c.end(), rgba.begin() + (y * 8 + x) * 4);
    }
  }
  return dds(71, 8, 8, fo4::texture::encode_bc1(rgba, 8, 8));
}

std::vector<std::byte> bc5_flat(std::uint8_t r, std::uint8_t g) {
  std::vector<std::uint8_t> rgba(8 * 8 * 4);
  for (std::size_t i = 0; i < rgba.size(); i += 4) rgba[i] = r, rgba[i + 1] = g, rgba[i + 3] = 255;
  return dds(83, 8, 8, fo4::texture::encode_bc5(rgba, 8, 8));
}

struct Decoded {
  std::uint32_t width{};
  std::uint32_t height{};
  std::vector<std::uint8_t> rgba;
  int mips{};
  std::uint8_t dxgi{};
};

Decoded decode(const std::vector<std::byte>& bytes) {
  const std::span<const std::uint8_t> view(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
  Decoded out;
  const auto info = fo4::texture::read_dds(view);
  out.mips = info.mip_count;
  out.dxgi = info.dxgi_format();
  out.rgba = fo4::texture::decode_dds_rgba(view, 0, false, out.width, out.height);
  return out;
}

Rgba pixel(const Decoded& image, std::uint32_t x, std::uint32_t y) {
  const auto at = (static_cast<std::size_t>(y) * image.width + x) * 4;
  return {image.rgba[at], image.rgba[at + 1], image.rgba[at + 2], image.rgba[at + 3]};
}

void expect_near(Rgba actual, Rgba expected, int tolerance = 12) {
  for (int c = 0; c < 3; ++c) EXPECT_LE(std::abs(int(actual[c]) - int(expected[c])), tolerance) << "channel " << c;
}

const fo4::forms::FaceGenBaseTextures k_base{"textures/base_d.dds", "textures/base_n.dds", "textures/base_s.dds"};

std::map<std::string, std::vector<std::byte>> base_files() {
  return {
      {"textures/base_d.dds", bc1_halves({200, 100, 50, 255}, {200, 100, 50, 255})},
      {"textures/base_n.dds", bc5_flat(120, 140)},
      {"textures/base_s.dds", bc5_flat(20, 60)},
      {"textures/mask.dds", bc1_halves({255, 255, 255, 255}, {0, 0, 0, 255})},
  };
}

fo4::forms::FaceGenAssetReader reader(std::map<std::string, std::vector<std::byte>> files) {
  return [files = std::move(files)](std::string_view path) -> std::optional<std::vector<std::byte>> {
    const auto found = files.find(std::string(path));
    if (found == files.end()) return std::nullopt;
    return found->second;
  };
}

fo4::forms::NpcTintLayer colour_layer(std::uint8_t value, Rgba color, std::uint32_t blend_op = 0) {
  fo4::forms::NpcTintLayer layer;
  layer.data_type = 1;
  layer.index = 7;
  layer.value = value;
  layer.has_color = true;
  layer.color = color;
  layer.blend_op = blend_op;
  layer.mask_texture = "textures/mask.dds";
  return layer;
}

const std::string k_stem = "Textures/Actors/Character/FaceCustomization/Test.esm/00001234";

constexpr float k_tilt = 0.5235988f;

fo4::forms::FaceGenHeadMorph tilted_left_half() {
  fo4::forms::FaceGenHeadMorph morph;
  morph.base_positions = {0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0};
  morph.morphed_positions = morph.base_positions;
  for (std::size_t v = 0; v < 4; ++v) {
    const float y = morph.base_positions[v * 3 + 1];
    morph.morphed_positions[v * 3 + 1] = y * std::cos(k_tilt);
    morph.morphed_positions[v * 3 + 2] = y * std::sin(k_tilt);
  }
  morph.uvs = {0, 1, 0.5f, 1, 0.5f, 0, 0, 0};
  morph.tris = {0, 1, 2, 0, 2, 3};
  return morph;
}

}

TEST(FaceGenMorphNormals, TexelsUnderTheMeshCarryTheBaseAndTurnedNormalsAndTheRestStayEmpty) {
  const auto morph = tilted_left_half();
  const auto field = fo4::nif::rasterize_morph_normals(morph.base_positions, morph.morphed_positions, morph.uvs, morph.tris, 8);
  ASSERT_EQ(field.size, 8);
  ASSERT_EQ(field.base.size(), 8U * 8U * 3U);
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      const auto at = static_cast<std::size_t>((y * 8 + x) * 3);
      if (x < 4) {
        EXPECT_NEAR(field.base[at + 2], 1.0f, 1e-5f) << x << "," << y;
        EXPECT_NEAR(field.morphed[at + 1], -std::sin(k_tilt), 1e-4f) << x << "," << y;
        EXPECT_NEAR(field.morphed[at + 2], std::cos(k_tilt), 1e-4f) << x << "," << y;
      } else {
        EXPECT_EQ(field.base[at + 2], 0.0f) << x << "," << y;
        EXPECT_EQ(field.morphed[at + 1], 0.0f) << x << "," << y;
      }
    }
  }
  EXPECT_THROW(fo4::nif::rasterize_morph_normals(morph.base_positions, morph.morphed_positions, morph.uvs, std::vector<std::uint16_t>{0, 1, 9}, 8),
               std::invalid_argument);
  EXPECT_THROW(fo4::nif::rasterize_morph_normals(morph.base_positions, morph.uvs, morph.uvs, morph.tris, 8), std::invalid_argument);
}

TEST(FaceGenTint, TheMorphTurnsTheModelSpaceNormalsUnderTheHeadOnly) {
  auto files = base_files();
  files["textures/base_n.dds"] = bc5_flat(128, 128);
  const auto morph = tilted_left_half();
  const auto out = fo4::forms::build_facegen_textures({}, reader(files), k_base, k_stem, &morph);
  const auto msn = decode(out.files[1].bytes);
  const auto turned = pixel(msn, 100, 500);
  EXPECT_NEAR(turned[0], 128, 6);
  EXPECT_NEAR(turned[1], std::lround((1.0f - std::sin(k_tilt)) * 0.5f * 255.0f), 6);
  EXPECT_LE(turned[2], 8);
  const auto untouched = pixel(msn, 900, 500);
  EXPECT_NEAR(untouched[0], 128, 6);
  EXPECT_NEAR(untouched[1], 128, 6);
  const auto unmorphed = fo4::forms::build_facegen_textures({}, reader(files), k_base, k_stem);
  EXPECT_NEAR(pixel(decode(unmorphed.files[1].bytes), 100, 500)[1], 128, 6);
}

TEST(FaceGenTint, ANormalMapNoAxisPairFitsIsLeftUnturnedAndNamed) {
  auto files = base_files();
  files["textures/base_n.dds"] = bc5_flat(255, 255);
  const auto morph = tilted_left_half();
  const auto out = fo4::forms::build_facegen_textures({}, reader(files), k_base, k_stem, &morph);
  const auto msn = decode(out.files[1].bytes);
  EXPECT_GE(pixel(msn, 100, 500)[1], 247);
  EXPECT_TRUE(std::any_of(out.notes.begin(), out.notes.end(), [](const std::string& note) {
    return note.find("no pair of model axes") != std::string::npos;
  }));
}

TEST(FaceGenTint, WritesThreeTexturesWithTheVanillaFormatsAndMipChains) {
  const auto out = fo4::forms::build_facegen_textures({}, reader(base_files()), k_base, k_stem);
  ASSERT_EQ(out.files.size(), 3u);
  EXPECT_EQ(out.files[0].path, k_stem + "_d.dds");
  EXPECT_EQ(out.files[1].path, k_stem + "_msn.dds");
  EXPECT_EQ(out.files[2].path, k_stem + "_s.dds");

  const auto d = decode(out.files[0].bytes);
  EXPECT_EQ(d.dxgi, 71);
  EXPECT_EQ(d.width, 1024u);
  EXPECT_EQ(d.mips, 11);
  expect_near(pixel(d, 10, 10), {200, 100, 50, 255});

  const auto msn = decode(out.files[1].bytes);
  EXPECT_EQ(msn.dxgi, 71);
  EXPECT_EQ(msn.mips, 11);
  EXPECT_LE(pixel(msn, 500, 500)[2], 8);
  EXPECT_NEAR(pixel(msn, 500, 500)[0], 120, 12);
  EXPECT_NEAR(pixel(msn, 500, 500)[1], 140, 12);

  const auto s = decode(out.files[2].bytes);
  EXPECT_EQ(s.dxgi, 83);
  EXPECT_EQ(s.width, 512u);
  EXPECT_EQ(s.mips, 10);
  EXPECT_NEAR(pixel(s, 100, 100)[0], 20, 4);
  EXPECT_NEAR(pixel(s, 100, 100)[1], 60, 4);
}

TEST(FaceGenTint, ABlendedColourLayerOnlyTouchesWhereTheMaskIsWhite) {
  fo4::forms::NpcFaceGen data;
  data.tint_layers.push_back(colour_layer(100, {0, 0, 255, 255}));
  const auto out = fo4::forms::build_facegen_textures(data, reader(base_files()), k_base, k_stem);
  const auto d = decode(out.files[0].bytes);
  expect_near(pixel(d, 2, 500), {0, 0, 255, 255});
  expect_near(pixel(d, 1021, 500), {200, 100, 50, 255});
}

TEST(FaceGenTint, MultiplyAndPartialValueScaleTheColour) {
  fo4::forms::NpcFaceGen data;
  data.tint_layers.push_back(colour_layer(100, {128, 128, 128, 255}, 1));
  const auto multiplied = decode(fo4::forms::build_facegen_textures(data, reader(base_files()), k_base, k_stem).files[0].bytes);
  expect_near(pixel(multiplied, 2, 500), {100, 50, 25, 255});

  data.tint_layers[0] = colour_layer(50, {0, 0, 0, 255});
  const auto half = decode(fo4::forms::build_facegen_textures(data, reader(base_files()), k_base, k_stem).files[0].bytes);
  expect_near(pixel(half, 2, 500), {100, 50, 25, 255});
}

TEST(FaceGenTint, TheSkinTintSoftLightsTheBaseDiffuse) {
  fo4::forms::NpcFaceGen data;
  data.skin_tint = std::array<float, 4>{1.0f, 1.0f, 1.0f, 1.0f};
  const auto lit = decode(fo4::forms::build_facegen_textures(data, reader(base_files()), k_base, k_stem).files[0].bytes);
  expect_near(pixel(lit, 500, 500), {226, 160, 113, 255});

  data.skin_tint = std::array<float, 4>{0.5f, 0.5f, 0.5f, 1.0f};
  const auto flat = decode(fo4::forms::build_facegen_textures(data, reader(base_files()), k_base, k_stem).files[0].bytes);
  expect_near(pixel(flat, 500, 500), {200, 100, 50, 255});
}

TEST(FaceGenTint, ASkinToneLayerIgnoresItsMaskAndReplacesTheSkinTint) {
  fo4::forms::NpcFaceGen data;
  data.skin_tint = std::array<float, 4>{1.0f, 1.0f, 1.0f, 1.0f};
  auto layer = colour_layer(100, {255, 255, 255, 0}, 3);
  layer.slot = 12;
  data.tint_layers.push_back(layer);
  const auto d = decode(fo4::forms::build_facegen_textures(data, reader(base_files()), k_base, k_stem).files[0].bytes);
  expect_near(pixel(d, 2, 500), {226, 160, 113, 255});
  expect_near(pixel(d, 1021, 500), {226, 160, 113, 255});
}

TEST(FaceGenTint, ATextureLayerUsesItsOwnAlpha) {
  auto files = base_files();
  std::vector<std::uint8_t> rgba(8 * 8 * 4);
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      const Rgba c = x < 4 ? Rgba{0, 255, 0, 255} : Rgba{0, 255, 0, 0};
      std::copy(c.begin(), c.end(), rgba.begin() + (y * 8 + x) * 4);
    }
  }
  files["textures/detail.dds"] = dds(77, 8, 8, fo4::texture::encode_bc3(rgba, 8, 8));
  fo4::forms::NpcFaceGen data;
  fo4::forms::NpcTintLayer layer;
  layer.data_type = 2;
  layer.value = 100;
  layer.mask_texture = "textures/detail.dds";
  data.tint_layers.push_back(layer);
  const auto d = decode(fo4::forms::build_facegen_textures(data, reader(files), k_base, k_stem).files[0].bytes);
  expect_near(pixel(d, 2, 500), {0, 255, 0, 255});
  expect_near(pixel(d, 1021, 500), {200, 100, 50, 255});
}

std::map<std::string, std::vector<std::byte>> detail_files() {
  auto files = base_files();
  std::vector<std::uint8_t> rgba(8 * 8 * 4);
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      const Rgba c = x < 4 ? Rgba{0, 255, 0, 255} : Rgba{0, 255, 0, 0};
      std::copy(c.begin(), c.end(), rgba.begin() + (y * 8 + x) * 4);
    }
  }
  files["textures/detail_d.dds"] = dds(77, 8, 8, fo4::texture::encode_bc3(rgba, 8, 8));
  return files;
}

fo4::forms::NpcFaceGen face_detail_data(std::uint8_t value) {
  fo4::forms::NpcFaceGen data;
  fo4::forms::NpcTintLayer layer;
  layer.data_type = 2;
  layer.value = value;
  layer.slot = 22;
  layer.mask_texture = "textures/detail_d.dds";
  data.tint_layers.push_back(layer);
  return data;
}

TEST(FaceGenTint, AFaceDetailLayerBlendsItsNormalMapIntoTheModelSpaceNormals) {
  auto files = detail_files();
  files["textures/detail_n.dds"] = bc5_flat(200, 60);
  const auto out = fo4::forms::build_facegen_textures(face_detail_data(100), reader(files), k_base, k_stem);
  const auto msn = decode(out.files[1].bytes);
  EXPECT_NEAR(pixel(msn, 2, 500)[0], 200, 12);
  EXPECT_NEAR(pixel(msn, 2, 500)[1], 60, 12);
  EXPECT_NEAR(pixel(msn, 1021, 500)[0], 120, 12);
  EXPECT_NEAR(pixel(msn, 1021, 500)[1], 140, 12);
}

TEST(FaceGenTint, AFaceDetailLayerWithoutANormalMapFlattensTheNormalsUnderIt) {
  const auto out = fo4::forms::build_facegen_textures(face_detail_data(100), reader(detail_files()), k_base, k_stem);
  const auto msn = decode(out.files[1].bytes);
  EXPECT_NEAR(pixel(msn, 2, 500)[0], 128, 12);
  EXPECT_NEAR(pixel(msn, 2, 500)[1], 128, 12);
  EXPECT_NEAR(pixel(msn, 1021, 500)[0], 120, 12);
}

TEST(FaceGenTint, AMissingMaskSkipsOnlyThatLayerAndSaysSo) {
  fo4::forms::NpcFaceGen data;
  auto layer = colour_layer(100, {0, 0, 255, 255});
  layer.mask_texture = "textures/nowhere.dds";
  data.tint_layers.push_back(layer);
  const auto out = fo4::forms::build_facegen_textures(data, reader(base_files()), k_base, k_stem);
  ASSERT_EQ(out.files.size(), 3u);
  expect_near(pixel(decode(out.files[0].bytes), 2, 500), {200, 100, 50, 255});
  const bool named = std::any_of(out.notes.begin(), out.notes.end(),
                                 [](const std::string& note) { return note.find("tint layer 7 skipped") != std::string::npos; });
  EXPECT_TRUE(named);
}

TEST(FaceGenTint, AMissingBaseTextureThrows) {
  auto files = base_files();
  files.erase("textures/base_n.dds");
  EXPECT_THROW(fo4::forms::build_facegen_textures({}, reader(files), k_base, k_stem), fo4::forms::FaceGenExportError);
}

namespace orchestration {

namespace fx = npc_visual_fixture;

constexpr std::uint32_t k_txst = 0xA03;
constexpr std::uint32_t k_head_with_set = 0xA10;
constexpr std::uint32_t k_head_without_set = 0xA11;
constexpr std::uint32_t k_race = 0xA20;
constexpr std::uint32_t k_npc_set = 0xA30;
constexpr std::uint32_t k_npc_slots = 0xA31;
constexpr std::uint32_t k_npc_headless = 0xA32;

fx::Rec head_part_record(std::uint32_t id, std::string_view model, std::uint32_t texture_set) {
  fx::Rec rec{"HDPT", id, {{"EDID", fx::zstr("Head")}, {"MODL", fx::zstr(model)}, {"PNAM", fx::words({1})}}};
  if (texture_set != 0) rec.subs.push_back({"TNAM", fx::words({texture_set})});
  return rec;
}

fx::Rec npc_record(std::uint32_t id, std::uint32_t head) {
  fx::Rec rec{"NPC_", id, {{"EDID", fx::zstr("FaceNpc")}, {"ACBS", fx::acbs(0, 0)}, {"RNAM", fx::words({k_race})}}};
  if (head != 0) rec.subs.push_back({"PNAM", fx::words({head})});
  return rec;
}

std::vector<std::byte> plugin_bytes() {
  const std::vector<fx::Rec> records{
      {"TXST", k_txst, {{"EDID", fx::zstr("FaceSet")}, {"TX00", fx::zstr("Actors\\Set_d.dds")},
                        {"TX01", fx::zstr("Actors\\Set_n.dds")}, {"TX07", fx::zstr("Actors\\Set_s.dds")}}},
      head_part_record(k_head_with_set, "Head.nif", k_txst),
      head_part_record(k_head_without_set, "Slots.nif", 0),
      {"RACE", k_race, {{"EDID", fx::zstr("FaceRace")}, {"DATA", fx::race_data(0x2)}}},
      npc_record(k_npc_set, k_head_with_set),
      npc_record(k_npc_slots, k_head_without_set),
      npc_record(k_npc_headless, 0),
  };
  return fx::build({}, 0x1, records);
}

std::vector<std::byte> slots_nif() {
  return part_nif("HeadShape", {"textures\\slot_d.dds", "textures\\slot_n.dds", "", "", "", "", "", "textures\\slot_s.dds"},
                  {{0, 0, 0}, {k_half_one, 0, 0}, {0, k_half_two, 0}});
}

std::map<std::string, std::vector<std::byte>> data_files() {
  auto files = base_files();
  files["meshes/head.nif"] = head_nif();
  files["meshes/slots.nif"] = slots_nif();
  files["textures/actors/set_d.dds"] = files["textures/base_d.dds"];
  files["textures/actors/set_n.dds"] = files["textures/base_n.dds"];
  files["textures/actors/set_s.dds"] = files["textures/base_s.dds"];
  return files;
}

fo4::forms::NpcFaceGen decoded(const fo4::env::Environment& env, std::uint32_t npc) {
  return fo4::forms::decode_npc_facegen(env, *env.winner(fx::key(npc)));
}

class FaceGenOrchestration : public ::testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() /
            ("radicle_facegen_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    for (const auto& [path, bytes] : data_files()) write(path, bytes);
    write("Base.esm", plugin_bytes());
    env_ = fx::make_env({{"Base.esm", plugin_bytes()}});
  }
  void TearDown() override {
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }
  void write(const std::string& path, const std::vector<std::byte>& bytes) const {
    std::filesystem::create_directories((root_ / path).parent_path());
    std::ofstream(root_ / path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  }
  fo4::forms::FaceGenState state(std::uint32_t npc) const {
    const auto assets = fo4::archive::AssetResolver::open(root_, {});
    return fo4::forms::npc_facegen_state(env_, *env_.winner(fx::key(npc)), assets);
  }

  std::filesystem::path root_;
  fo4::env::Environment env_;
};

TEST_F(FaceGenOrchestration, BaseTexturesComeFromTheTextureSetThenTheHeadNifSlots) {
  const auto read = reader(data_files());
  const auto from_set = fo4::forms::facegen_base_textures(env_, decoded(env_, k_npc_set), read);
  EXPECT_EQ(from_set.diffuse, "textures/actors/set_d.dds");
  EXPECT_EQ(from_set.normal, "textures/actors/set_n.dds");
  EXPECT_EQ(from_set.specular, "textures/actors/set_s.dds");
  const auto from_slots = fo4::forms::facegen_base_textures(env_, decoded(env_, k_npc_slots), read);
  EXPECT_EQ(from_slots.diffuse, "textures/slot_d.dds");
  EXPECT_EQ(from_slots.normal, "textures/slot_n.dds");
  EXPECT_EQ(from_slots.specular, "textures/slot_s.dds");

  auto two_slots = data_files();
  two_slots["meshes/slots.nif"] = head_nif();
  EXPECT_THROW(fo4::forms::facegen_base_textures(env_, decoded(env_, k_npc_slots), reader(two_slots)),
               fo4::forms::FaceGenExportError);
  EXPECT_THROW(fo4::forms::facegen_base_textures(env_, decoded(env_, k_npc_headless), read), fo4::forms::FaceGenExportError);
}

TEST_F(FaceGenOrchestration, ExportWritesTheNifAndTexturesThatTheStateThenCallsCurrent) {
  EXPECT_EQ(state(k_npc_set), fo4::forms::FaceGenState::missing);
  const auto assets = fo4::archive::AssetResolver::open(root_, {});
  const auto out = fo4::forms::export_npc_facegen(env_, *env_.winner(fx::key(k_npc_set)), assets);
  ASSERT_EQ(out.files.size(), 4u);
  EXPECT_EQ(out.files[0].path, "Meshes/Actors/Character/FaceGenData/FaceGeom/Base.esm/00000A30.nif");
  const std::string stem = "Textures/Actors/Character/FaceCustomization/Base.esm/00000A30";
  EXPECT_EQ(out.files[1].path, stem + "_d.dds");
  EXPECT_EQ(out.files[2].path, stem + "_msn.dds");
  EXPECT_EQ(out.files[3].path, stem + "_s.dds");
  expect_near(pixel(decode(out.files[1].bytes), 10, 10), {200, 100, 50, 255});

  auto loose = out.files[0].path;
  std::transform(loose.begin(), loose.end(), loose.begin(), [](unsigned char c) { return char(std::tolower(c)); });
  write(loose, out.files[0].bytes);
  EXPECT_EQ(state(k_npc_set), fo4::forms::FaceGenState::current);
  write(loose, eye_nif());
  EXPECT_EQ(state(k_npc_set), fo4::forms::FaceGenState::stale);
}

TEST_F(FaceGenOrchestration, TheCExportsReturnOwnedFilesAndRefuseBadInput) {
  const auto plugin = (root_ / "Base.esm").string();
  const char* paths[] = {plugin.c_str()};
  radicle_env* raw_env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &raw_env), RADICLE_STATUS_OK);
  const std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> env(raw_env, radicle_env_destroy);
  radicle_assets* raw_assets = nullptr;
  ASSERT_EQ(radicle_assets_open(root_.string().c_str(), nullptr, 0, &raw_assets), RADICLE_STATUS_OK);
  const std::unique_ptr<radicle_assets, decltype(&radicle_assets_destroy)> assets(raw_assets, radicle_assets_destroy);
  const auto record = [&](std::uint32_t local) {
    const radicle_record* out = nullptr;
    EXPECT_EQ(radicle_env_winner(env.get(), radicle_form_key{"Base.esm", local}, &out), RADICLE_STATUS_OK);
    return out;
  };

  radicle_facegen_export* exported = nullptr;
  ASSERT_EQ(radicle_npc_facegen_export(env.get(), assets.get(), record(k_npc_set), &exported), RADICLE_STATUS_OK);
  ASSERT_EQ(exported->file_count, 4u);
  EXPECT_STREQ(exported->files[0].path, "Meshes/Actors/Character/FaceGenData/FaceGeom/Base.esm/00000A30.nif");
  const std::vector<std::byte> nif(reinterpret_cast<const std::byte*>(exported->files[0].data),
                                   reinterpret_cast<const std::byte*>(exported->files[0].data) + exported->files[0].size);
  EXPECT_EQ(fo4::nif::read_shapes(read_nif(nif)).front().name, "HeadShape");
  radicle_facegen_export_free(exported);

  std::uint8_t state = 9;
  EXPECT_EQ(radicle_npc_facegen_state(env.get(), assets.get(), record(k_npc_set), &state), RADICLE_STATUS_OK);
  EXPECT_EQ(state, 0u);

  exported = nullptr;
  EXPECT_EQ(radicle_npc_facegen_export(env.get(), assets.get(), record(k_npc_headless), &exported), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(exported, nullptr);
  EXPECT_EQ(radicle_npc_facegen_export(env.get(), assets.get(), record(k_race), &exported), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_facegen_export(env.get(), nullptr, record(k_npc_set), &exported), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_facegen_state(env.get(), assets.get(), record(k_race), &state), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_facegen_export_free(nullptr);
}

}  // namespace orchestration

}  // namespace facegen_tint_tests
