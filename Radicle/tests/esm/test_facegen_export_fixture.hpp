#pragma once
#include "esm_test_helpers.hpp"
#include "fo4/forms/facegen_export.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/shape/shape_mesh.hpp"
#include "fo4/nif/structure.hpp"
#include "fo4/texture/dds.hpp"
#include "nif_fixture.hpp"
#include "npc_visual_fixture.hpp"
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>

namespace test_facegen_export_shared {
using fo4::forms::FaceGenState;
using fo4::nif::read_nif;
using fo4::nif::read_shape;
constexpr std::uint16_t k_half_one = 0x3C00;
constexpr std::uint16_t k_half_two = 0x4000;
inline std::vector<std::byte> half_vertices(const std::vector<std::array<std::uint16_t, 3>>& positions) {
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
      nif_fixture::shape_block("BSTriShape", 1, fo4::nif::Transform{}, 1U, 8, -1, 2, -1, half_vertices(positions), {0, 1, 2}),
      nif_fixture::lighting_shader_block(1, 2, 3, 0x80400201U, 0x21U), nif_fixture::texture_set_block(textures), };
  return nif_fixture::build_nif({"Root", shape_name, "materials\\a.bgsm", "textures\\a_d.dds"}, blocks, {0});
}
inline std::vector<std::byte> head_nif() { return part_nif("HeadShape", {"textures\\head_d.dds", "textures\\n.dds"}, {{0, 0, 0}, {k_half_one, 0, 0}, {0, k_half_two, 0}}); }
inline std::vector<std::byte> eye_nif() { return part_nif("EyeShape", {"textures\\eye_d.dds", "textures\\n.dds"}, {{0, 0, 0}, {0, 0, k_half_one}, {k_half_one, k_half_one, 0}}); }
inline std::vector<std::byte> tri_bytes() {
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
inline fo4::FormKey npc_key() {
  return fo4::FormKey{fo4::PluginKey::from_filename("Test.esm"), fo4::LocalFormId{0x1234}};
}
inline fo4::forms::HeadPart head_part(const std::string& id, const std::string& model, std::uint32_t type, bool tri) {
  fo4::forms::HeadPart part;
  part.editor_id = id;
  part.model_entry = model;
  part.part_type = type;
  if (tri) part.tri_parts.push_back({2, "meshes/head.tri"});
  return part;
}
inline fo4::forms::NpcFaceGen npc_data() {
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
inline fo4::forms::FaceGenAssetReader fake_assets() {
  const std::map<std::string, std::vector<std::byte>> files{
      {"meshes/head.nif", head_nif()}, {"meshes/eye.nif", eye_nif()}, {"meshes/head.tri", tri_bytes()}};
  return [files](std::string_view path) -> std::optional<std::vector<std::byte>> {
    const auto found = files.find(std::string(path));
    if (found == files.end()) return std::nullopt;
    return found->second;
  };
}
constexpr const char* k_assets = "meshes/actors/character/characterassets/";
inline fo4::nif::Transform at(float x, float y, float z) {
  fo4::nif::Transform xf;
  xf.t[0] = x;
  xf.t[1] = y;
  xf.t[2] = z;
  return xf;
}
inline std::vector<std::byte> bone_rig_nif(std::uint8_t last_bone_index = 1) {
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
      nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1, 2, 3}), nif_fixture::node_block("NiNode", 1, at(1.0f, 0.0f, 0.0f), {}),
      nif_fixture::node_block("NiNode", 2, at(1.0f, 2.0f, 0.0f), {}),
      nif_fixture::shape_block("BSTriShape", 3, fo4::nif::Transform{}, flags, 44, 4, 6, -1, vertices, {0, 1, 0}),
      nif_fixture::skin_instance_block(0, 5, {1, 2}), nif_fixture::bone_data_block({a, b}), nif_fixture::lighting_shader_block(1, 4, 7, 0x80400201U, 0x21U),
      nif_fixture::texture_set_block({"textures\\head_d.dds", "textures\\n.dds"}), };
  return nif_fixture::build_nif({"Root", "skin_bone_A", "skin_bone_B", "HeadShape", "materials\\a.bgsm"}, blocks, {0});
}
inline std::vector<std::byte> bone_skeleton_nif() {
  const std::vector<nif_fixture::Block> blocks{
      nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1}), nif_fixture::node_block("NiNode", 1, fo4::nif::Transform{}, {2}),
      nif_fixture::node_block("NiNode", 2, fo4::nif::Transform{}, {}), };
  return nif_fixture::build_nif({"Root", "skin_bone_A", "skin_bone_B"}, blocks, {0});
}
inline std::string region_json() {
  return R"([{"ID":5,"BonesA":[{"Bone":"bone_A",
    "Maxima":{"Position":{"x":0,"y":0,"z":2},"Rotation":{"x":0,"y":0,"z":90},"Scale":{"x":0.5,"y":0,"z":0}},
    "Minima":{"Position":{"x":0,"y":0,"z":-1},"Rotation":{"x":0,"y":0,"z":-90},"Scale":{"x":-0.5,"y":0,"z":0}}}]}])";
}
inline std::vector<float> bake(const std::array<float, 7>& values, float intensity, std::uint32_t region = 5) {
  const auto rig = read_nif(bone_rig_nif());
  const auto skeleton = read_nif(bone_skeleton_nif());
  const auto regions = fo4::nif::parse_face_bone_regions(region_json());
  const std::vector<fo4::nif::FaceBoneMorph> morphs{{region, values}};
  const std::vector<float> positions{2.0f, 0.0f, 0.0f, 2.0f, 2.0f, 0.0f};
  const auto out = fo4::nif::apply_face_bones(rig, 3, skeleton, regions, morphs, intensity, positions);
  return out ? *out : std::vector<float>{};
}
inline void expect_points(const std::vector<float>& actual, const std::vector<float>& expected) {
  ASSERT_EQ(actual.size(), expected.size());
  for (std::size_t i = 0; i < expected.size(); ++i) EXPECT_NEAR(actual[i], expected[i], 1e-4f) << i;
}
inline fo4::forms::FaceGenAssetReader bone_assets() {
  const std::map<std::string, std::vector<std::byte>> files{
      {std::string(k_assets) + "basemalehead.nif", bone_rig_nif()}, {std::string(k_assets) + "basemalehead_facebones.nif", bone_rig_nif()},
      {std::string(k_assets) + "skeleton_facebones.nif", bone_skeleton_nif()}, {std::string(k_assets) + "humanracefacialboneregionsmale.txt", [] {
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
inline fo4::forms::NpcFaceGen bone_npc() {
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
inline const fo4::nif::Shape* find_shape(const std::vector<fo4::nif::Shape>& shapes, const std::string& name) {
  for (const auto& shape : shapes) { if (shape.name == name) return &shape; }
  return nullptr;
}
}  // namespace test_facegen_export_shared
