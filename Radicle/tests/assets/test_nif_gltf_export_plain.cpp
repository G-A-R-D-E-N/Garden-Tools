#include "fo4/hkx/animation.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/nif/structure.hpp"
#include "gltf_glb_reader.hpp"
#include "gltf_validate.hpp"
#include "material_asset_test_support.hpp"
#include "nif_build.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/fbx.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <nlohmann/json.hpp>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_nif_gltf_export_suite {

using fo4::nif::Bone;
using fo4::nif::Transform;
using gltf_test::parse_glb;
using gltf_test::read_accessor;
using namespace nif_build;

namespace {

using Matrix = std::array<double, 16>;

Matrix column_major(const float* rotation, const float* translation, float scale) {
  Matrix m{};
  for (std::size_t col = 0; col < 3; ++col) {
    for (std::size_t row = 0; row < 3; ++row) m[col * 4 + row] = scale * rotation[row * 3 + col];
    m[12 + col] = translation[col];
  }
  m[15] = 1.0;
  return m;
}

Matrix multiply(const Matrix& a, const Matrix& b) {
  Matrix out{};
  for (std::size_t col = 0; col < 4; ++col) {
    for (std::size_t row = 0; row < 4; ++row) {
      for (std::size_t k = 0; k < 4; ++k) out[col * 4 + row] += a[k * 4 + row] * b[col * 4 + k];
    }
  }
  return out;
}

constexpr std::size_t k_no_parent = static_cast<std::size_t>(-1);

Matrix local_matrix(const nlohmann::json& doc, std::size_t node) {
  Matrix m{1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0};
  if (!doc.at("nodes").at(node).contains("matrix")) return m;
  const auto values = doc.at("nodes").at(node).at("matrix").get<std::vector<double>>();
  std::copy(values.begin(), values.end(), m.begin());
  return m;
}

std::size_t parent_of(const nlohmann::json& doc, std::size_t node) {
  for (std::size_t i = 0; i < doc.at("nodes").size(); ++i) {
    for (const auto& child : doc.at("nodes").at(i).value("children", nlohmann::json::array())) {
      if (child.get<std::size_t>() == node) return i;
    }
  }
  return k_no_parent;
}

Matrix world_matrix(const nlohmann::json& doc, std::size_t node) {
  Matrix world = local_matrix(doc, node);
  for (auto parent = parent_of(doc, node); parent != k_no_parent; parent = parent_of(doc, parent)) {
    world = multiply(local_matrix(doc, parent), world);
  }
  return world;
}

std::array<double, 3> apply_point(const Matrix& m, const std::array<double, 3>& p) {
  std::array<double, 3> out{};
  for (std::size_t row = 0; row < 3; ++row) out[row] = m[row] * p[0] + m[4 + row] * p[1] + m[8 + row] * p[2] + m[12 + row];
  return out;
}

Block name_block(std::int32_t name) {
  Writer w;
  w.i32(name);
  return Block{"NiStringExtraData", w.bytes()};
}

Block bone_data(const std::vector<Bone>& bones) {
  Writer w;
  w.u32(static_cast<std::uint32_t>(bones.size()));
  for (const auto& bone : bones) {
    for (const float value : bone.center) w.f32(value);
    w.f32(bone.radius);
    for (const float value : bone.rotation) w.f32(value);
    for (const float value : bone.translation) w.f32(value);
    w.f32(bone.scale);
  }
  return Block{"BSSkin::BoneData", w.bytes()};
}

Bone make_bone(const std::array<float, 3>& translation, const std::array<float, 9>& rotation, float scale) {
  Bone bone;
  bone.center[0] = 0.1f;
  bone.center[1] = 0.2f;
  bone.center[2] = 0.3f;
  bone.radius = 1.5f;
  std::ranges::copy(translation, bone.translation);
  std::ranges::copy(rotation, bone.rotation);
  bone.scale = scale;
  return bone;
}

constexpr std::array<float, 9> k_identity{1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};

std::vector<Bone> skinned_bones() {
  return {make_bone({-2.5f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 0.5f),
          make_bone({1.0f, 2.0f, 3.0f}, k_identity, 2.0f),
          make_bone({0.0f, 0.0f, 0.0f}, k_identity, 1.0f),
          make_bone({7.0f, 8.0f, 9.0f}, k_identity, 0.5f),
          make_bone({3.0f, 3.0f, 3.0f}, k_identity, 1.0f)};
}

fo4::nif::NifFile skinned_fixture(const std::vector<Bone>& bones) {
  const Transform bone_xf{{0.0f, 5.0f, 0.0f}, {0.0f, -1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 2.0f};
  const std::uint32_t flags = k_full | k_has_uv | k_has_normal | k_has_skin;
  const Vert corners[3] = {{{0.0f, 0.0f, 0.0f}, {}}, {{1.0f, 0.0f, 0.0f}, {}}, {{0.0f, 2.0f, 0.0f}, {}}};
  std::vector<std::byte> vertices;
  for (const auto& corner : corners) {
    const auto one = encode_vertex(true, flags, corner);
    vertices.insert(vertices.end(), one.begin(), one.end());
  }
  const auto stride = encode_vertex(true, flags, corners[0]).size();
  return fo4::nif::read_nif(build_nif(
      {"Root", "Bone", "Body", "Hip", "Tail", "Spine"},
      {named_node_block("BSMultiBoundNode", 0, Transform{}, {1, 2}, root_trailer()),
       named_node_block("NiNode", 1, bone_xf, {}),
       shape_with_refs("BSTriShape", 2, Transform{}, flags, stride, 3, -1, -1, vertices, {0, 1, 2}),
       skin_instance_block(4, {1, 5, 0, 6, 7}),
       bone_data(bones),
       name_block(3),
       name_block(4),
       name_block(5)},
      {0}));
}

}  // namespace

TEST(NifGltfExport, SkinnedShapeKeepsVertexCountsNodeNamesAndInverseBinds) {
  const double metres = 0.0142875;
  const Transform root_xf{{10.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 1.0f};
  const Transform bone_xf{{0.0f, 5.0f, 0.0f}, {0.0f, -1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 2.0f};
  const Transform shape_xf{{0.0f, 0.0f, 7.0f}, {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 1.0f};
  const std::vector<Bone> bones{
      make_bone({1.0f, 2.0f, 3.0f}, {0.0f, -1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 2.0f),
      make_bone({-4.0f, 0.0f, 5.0f}, k_identity, 1.0f),
      make_bone({7.0f, 8.0f, 9.0f}, k_identity, 0.5f),
      make_bone({0.5f, -1.5f, 2.25f}, {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, -1.0f, 0.0f, 1.0f, 0.0f}, 1.25f),
      make_bone({3.0f, 3.0f, 3.0f}, k_identity, 1.0f)};

  const std::uint32_t flags = k_full | k_has_uv | k_has_normal | k_has_skin;
  const Vert corners[3] = {{{0.0f, 0.0f, 0.0f}, {}}, {{1.0f, 0.0f, 0.0f}, {}}, {{0.0f, 2.0f, 0.0f}, {}}};
  std::vector<std::byte> vertices;
  for (const auto& corner : corners) {
    const auto one = encode_vertex(true, flags, corner);
    vertices.insert(vertices.end(), one.begin(), one.end());
  }
  const auto stride = encode_vertex(true, flags, corners[0]).size();

  const auto nif = fo4::nif::read_nif(build_nif(
      {"Root", "Bone", "Body", "Hip", "Tail", "Spine"},
      {named_node_block("BSMultiBoundNode", 0, root_xf, {1, 2}, root_trailer()),
       named_node_block("NiNode", 1, bone_xf, {}),
       shape_with_refs("BSTriShape", 2, shape_xf, flags, stride, 3, -1, -1, vertices, {0, 1, 2}),
       skin_instance_block(4, {1, 5, 0, 6, 7}),
       bone_data(bones),
       name_block(3),
       name_block(4),
       name_block(5)},
      {0}));

  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), 1U);
  const auto& shape = shapes.front();
  const auto read_bones = fo4::nif::read_bones(nif, 3);
  ASSERT_EQ(read_bones.size(), bones.size());

  const auto glb = parse_glb(fo4::nif::export_glb(nif).glb);
  const auto& doc = glb.json;

  std::vector<std::string> names;
  for (const auto& node : doc.at("nodes")) names.push_back(node.at("name").get<std::string>());
  EXPECT_EQ(names, (std::vector<std::string>{"nif_units_to_metres_z_up_to_y_up", "Root", "Bone", "Body", "Hip", "Tail", "Spine"}));

  const auto root_matrix = doc.at("nodes").at(0).at("matrix").get<std::vector<double>>();
  const std::vector<double> expected_root{metres, 0.0, 0.0, 0.0, 0.0, 0.0, -metres, 0.0, 0.0, metres, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0};
  ASSERT_EQ(root_matrix.size(), 16U);
  for (std::size_t i = 0; i < 16; ++i) EXPECT_NEAR(root_matrix[i], expected_root[i], 1e-7) << "element " << i;
  const auto bone_matrix = column_major(bone_xf.r, bone_xf.t, bone_xf.s);
  EXPECT_EQ(doc.at("nodes").at(2).at("matrix").get<std::vector<double>>(),
            std::vector<double>(bone_matrix.begin(), bone_matrix.end()));
  EXPECT_EQ(doc.at("nodes").at(1).at("children"), nlohmann::json({2, 3}));
  EXPECT_FALSE(doc.at("nodes").at(3).contains("matrix"));

  ASSERT_EQ(doc.at("meshes").size(), 1U);
  ASSERT_EQ(doc.at("skins").size(), 1U);
  const auto& attributes = doc.at("meshes").at(0).at("primitives").at(0).at("attributes");
  const auto vertex_count = doc.at("accessors").at(attributes.at("POSITION").get<std::size_t>()).at("count");
  EXPECT_EQ(vertex_count.get<std::size_t>(), shape.verts.size() / 3);
  EXPECT_EQ(read_accessor(glb, attributes.at("POSITION").get<std::size_t>()),
            std::vector<double>(shape.verts.begin(), shape.verts.end()));
  EXPECT_EQ(read_accessor(glb, attributes.at("NORMAL").get<std::size_t>()),
            std::vector<double>(shape.normals.begin(), shape.normals.end()));
  EXPECT_EQ(read_accessor(glb, attributes.at("TEXCOORD_0").get<std::size_t>()),
            std::vector<double>(shape.uvs.begin(), shape.uvs.end()));
  EXPECT_EQ(read_accessor(glb, attributes.at("JOINTS_0").get<std::size_t>()),
            std::vector<double>(shape.bone_indices.begin(), shape.bone_indices.end()));
  EXPECT_EQ(read_accessor(glb, attributes.at("WEIGHTS_0").get<std::size_t>()),
            std::vector<double>(shape.weights.begin(), shape.weights.end()));
  const auto index_accessor = doc.at("meshes").at(0).at("primitives").at(0).at("indices").get<std::size_t>();
  EXPECT_EQ(read_accessor(glb, index_accessor), std::vector<double>(shape.tris.begin(), shape.tris.end()));

  const auto& skin = doc.at("skins").at(0);
  const auto& joints = skin.at("joints");
  ASSERT_EQ(joints.size(), bones.size());
  const auto inverse_binds = read_accessor(glb, skin.at("inverseBindMatrices").get<std::size_t>());
  ASSERT_EQ(inverse_binds.size(), 16 * bones.size());
  for (std::size_t k = 0; k < bones.size(); ++k) {
    const auto& joint = doc.at("nodes").at(joints.at(k).get<std::size_t>());
    EXPECT_EQ(joint.at("name").get<std::string>(), read_bones[k].name) << "joint " << k;
    const auto expected = column_major(read_bones[k].rotation, read_bones[k].translation, read_bones[k].scale);
    for (std::size_t i = 0; i < 16; ++i) {
      EXPECT_NEAR(inverse_binds[k * 16 + i], expected[i], 1e-5) << "bone " << k << " element " << i;
    }
  }

  for (const auto& [bone, node] : {std::pair<std::size_t, std::size_t>{1, 4}, {3, 5}, {4, 6}}) {
    EXPECT_EQ(joints.at(bone).get<std::size_t>(), node) << "bone " << bone;
    const auto placed = doc.at("nodes").at(node).at("matrix").get<std::vector<double>>();
    Matrix placed_matrix{};
    std::copy(placed.begin(), placed.end(), placed_matrix.begin());
    Matrix ibm{};
    std::copy(inverse_binds.begin() + static_cast<std::ptrdiff_t>(bone * 16),
              inverse_binds.begin() + static_cast<std::ptrdiff_t>(bone * 16 + 16), ibm.begin());
    const auto identity = multiply(placed_matrix, ibm);
    for (std::size_t i = 0; i < 16; ++i) {
      EXPECT_NEAR(identity[i], (i % 5 == 0) ? 1.0 : 0.0, 1e-5) << "bone " << bone << " element " << i;
    }
  }
}

TEST(NifGltfExport, ShapelessNifWritesOnlyTheNodeTreeWithoutABinChunk) {
  const auto nif = fo4::nif::read_nif(build_nif({"Root"}, {named_node_block("NiNode", 0, Transform{}, {})}, {0}));
  const auto glb = parse_glb(fo4::nif::export_glb(nif).glb);
  EXPECT_TRUE(glb.bin.empty());
  EXPECT_FALSE(glb.json.contains("accessors"));
  EXPECT_EQ(glb.json.at("nodes").size(), 2U);
}

TEST(NifGltfExport, VertexWorldPositionIsStoredTimesMetresWithTheAxisSwap) {
  const double metres = 0.0142875;
  const Transform identity{};
  const Transform group_xf{{2.0f, -3.0f, 4.0f}, {0.0f, -1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 2.0f};
  const Transform nested_xf{{0.5f, 0.25f, -1.0f}, {1.0f, 0.0f, 0.0f, 0.0f, 0.6f, -0.8f, 0.0f, 0.8f, 0.6f}, 1.5f};
  const std::uint32_t flags = k_full;
  const Vert corners[3] = {{{0.0f, 0.0f, 0.0f}, {}}, {{1.0f, 0.0f, 0.0f}, {}}, {{0.0f, 2.0f, 1.5f}, {}}};
  std::vector<std::byte> vertices;
  for (const auto& corner : corners) {
    const auto one = encode_vertex(true, flags, corner);
    vertices.insert(vertices.end(), one.begin(), one.end());
  }
  const auto stride = encode_vertex(true, flags, corners[0]).size();

  const auto nif = fo4::nif::read_nif(build_nif(
      {"Root", "Group", "Direct", "Nested"},
      {named_node_block("BSMultiBoundNode", 0, identity, {1, 2}, root_trailer()),
       named_node_block("NiNode", 1, group_xf, {3}),
       shape_with_refs("BSTriShape", 2, identity, flags, stride, -1, -1, -1, vertices, {0, 1, 2}),
       shape_with_refs("BSTriShape", 3, nested_xf, flags, stride, -1, -1, -1, vertices, {0, 1, 2})},
      {0}));
  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), 2U);

  const auto glb = parse_glb(fo4::nif::export_glb(nif).glb);
  const auto& doc = glb.json;
  ASSERT_EQ(doc.at("nodes").size(), 5U);
  for (std::size_t k = 0; k < shapes.size(); ++k) {
    const std::size_t node = 3 + k;
    ASSERT_EQ(doc.at("nodes").at(node).at("name").get<std::string>(), shapes[k].name);
    const auto transform = fo4::nif::shape_to_global(nif, shapes[k].block);
    const auto& attributes = doc.at("meshes").at(k).at("primitives").at(0).at("attributes");
    const auto positions = read_accessor(glb, attributes.at("POSITION").get<std::size_t>());
    ASSERT_EQ(positions.size(), 9U);
    const auto world = world_matrix(doc, node);
    for (std::size_t v = 0; v < 3; ++v) {
      const std::array<double, 3> stored{positions[v * 3], positions[v * 3 + 1], positions[v * 3 + 2]};
      std::array<double, 3> nif_world{};
      for (std::size_t i = 0; i < 3; ++i) {
        nif_world[i] = transform.s * (transform.r[i * 3] * stored[0] + transform.r[i * 3 + 1] * stored[1] +
                                      transform.r[i * 3 + 2] * stored[2]) + transform.t[i];
      }
      const std::array<double, 3> expected{metres * nif_world[0], metres * nif_world[2], -metres * nif_world[1]};
      const auto got = apply_point(world, stored);
      for (std::size_t i = 0; i < 3; ++i) {
        EXPECT_NEAR(got[i], expected[i], 1e-5) << shapes[k].name << " vertex " << v << " axis " << i;
      }
    }
  }
}

TEST(NifGltfExport, SkinnedJointChainTimesInverseBindIsTheMetresRootMatrix) {
  const double metres = 0.0142875;
  const Matrix expected_root{metres, 0.0, 0.0, 0.0, 0.0, 0.0, -metres, 0.0, 0.0, metres, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0};
  const auto glb = parse_glb(fo4::nif::export_glb(skinned_fixture(skinned_bones())).glb);
  const auto& doc = glb.json;

  const auto& skin = doc.at("skins").at(0);
  const auto& joints = skin.at("joints");
  const auto inverse_binds = read_accessor(glb, skin.at("inverseBindMatrices").get<std::size_t>());
  ASSERT_EQ(joints.size(), 5U);
  ASSERT_EQ(inverse_binds.size(), 16U * 5U);
  for (std::size_t k = 0; k < joints.size(); ++k) {
    Matrix ibm{};
    std::copy(inverse_binds.begin() + static_cast<std::ptrdiff_t>(k * 16),
              inverse_binds.begin() + static_cast<std::ptrdiff_t>(k * 16 + 16), ibm.begin());
    const auto skin_matrix = multiply(world_matrix(doc, joints.at(k).get<std::size_t>()), ibm);
    for (std::size_t i = 0; i < 16; ++i) {
      EXPECT_NEAR(skin_matrix[i], expected_root[i], 1e-5) << "joint " << k << " element " << i;
    }
  }
}

TEST(NifGltfExport, NonFiniteNodeTransformIsRefusedInsteadOfWrittenAsNull) {
  Transform bad{};
  bad.t[0] = std::numeric_limits<float>::quiet_NaN();
  const auto nif = fo4::nif::read_nif(build_nif({"Root", "Node"},
                                                {named_node_block("NiNode", 0, Transform{}, {1}),
                                                 named_node_block("NiNode", 1, bad, {})},
                                                {0}));
  expect_parse_error([&] { static_cast<void>(fo4::nif::export_glb(nif)); }, "transform is not finite");
}

TEST(NifGltfExport, NonFiniteBoneTransformIsRefusedInsteadOfWrittenAsNull) {
  auto bones = skinned_bones();
  bones[1].translation[0] = std::numeric_limits<float>::quiet_NaN();
  const auto nif = skinned_fixture(bones);
  expect_parse_error([&] { static_cast<void>(fo4::nif::export_glb(nif)); }, "transform is not finite");
}

// Detects: a skinned export whose joint, inverse bind or accessor counts must stay consistent, so a bad skin would load as an empty or misbound mesh.
TEST(NifGltfExport, SkinnedExportMustPassTheStructuralValidator) {
  const auto glb = parse_glb(fo4::nif::export_glb(skinned_fixture(skinned_bones())).glb);
  EXPECT_TRUE(gltf_test::validate_glb(glb).empty()) << gltf_test::validate_glb(glb).front();
}

namespace {

std::vector<std::byte> framed_vertex(float x, std::uint8_t bitangent_y) {
  Writer w;
  w.f32(x);
  w.f32(0.0f);
  w.f32(0.0f);
  w.f32(0.0f);
  w.u8(128);
  w.u8(128);
  w.u8(255);
  w.u8(bitangent_y);
  w.u8(255);
  w.u8(128);
  w.u8(128);
  w.u8(128);
  return w.bytes();
}

}  // namespace

// Detects: TANGENT xyz must be the stored bitangent (U) and w must make cross(normal, xyz) * w the stored tangent (V), and tangents=false must leave TANGENT out.
TEST(NifGltfExport, TangentXyzIsTheStoredBitangentAndWMakesTheTangentAgree) {
  const std::uint32_t flags = k_full | k_has_normal | k_has_tangent;
  std::vector<std::byte> vertices;
  for (const auto& one : {framed_vertex(0.0f, 255), framed_vertex(1.0f, 0), framed_vertex(2.0f, 255)}) {
    vertices.insert(vertices.end(), one.begin(), one.end());
  }
  const auto nif = fo4::nif::read_nif(build_nif({"Root", "Shape"},
                                                {named_node_block("BSMultiBoundNode", 0, Transform{}, {1}, root_trailer()),
                                                 shape_with_refs("BSTriShape", 1, Transform{}, flags, 24, -1, -1, -1, vertices,
                                                                 {0, 1, 2})},
                                                {0}));

  const auto glb = parse_glb(fo4::nif::export_glb(nif).glb);
  const auto& attributes = glb.json.at("meshes").at(0).at("primitives").at(0).at("attributes");
  const auto tangents = read_accessor(glb, attributes.at("TANGENT").get<std::size_t>());
  ASSERT_EQ(tangents.size(), 12U);
  const double expected_y[] = {1.0, -1.0, 1.0};
  for (std::size_t v = 0; v < 3; ++v) {
    EXPECT_NEAR(tangents[v * 4], 0.0, 1e-2) << "vertex " << v << " TANGENT x";
    EXPECT_NEAR(tangents[v * 4 + 1], expected_y[v], 1e-2) << "vertex " << v << " TANGENT y";
    EXPECT_NEAR(-tangents[v * 4 + 1] * tangents[v * 4 + 3], 1.0, 1e-2) << "vertex " << v << " glTF bitangent x";
  }
  EXPECT_EQ(tangents[3], -1.0);
  EXPECT_EQ(tangents[7], 1.0);
  EXPECT_EQ(tangents[11], -1.0);

  fo4::nif::GltfOptions off;
  off.tangents = false;
  const auto plain = parse_glb(fo4::nif::export_glb(nif, off).glb);
  EXPECT_FALSE(plain.json.at("meshes").at(0).at("primitives").at(0).at("attributes").contains("TANGENT"));
}

// Detects: a vertex colour that must export as COLOR_0 with the stored RGBA values, and vertex_colours=false that must leave COLOR_0 out.
TEST(NifGltfExport, VertexColoursMustExportAsColor0AndTheOptionMustSkipIt) {
  const std::uint32_t flags = k_full | k_has_colour;
  const Vert corners[3] = {{{0.0f, 0.0f, 0.0f}, {}}, {{1.0f, 0.0f, 0.0f}, {}}, {{0.0f, 2.0f, 0.0f}, {}}};
  std::vector<std::byte> vertices;
  for (const auto& corner : corners) {
    const auto one = encode_vertex(true, flags, corner);
    vertices.insert(vertices.end(), one.begin(), one.end());
  }
  const auto stride = encode_vertex(true, flags, corners[0]).size();
  const auto nif = fo4::nif::read_nif(build_nif({"Root", "Shape"},
                                                {named_node_block("BSMultiBoundNode", 0, Transform{}, {1}, root_trailer()),
                                                 shape_with_refs("BSTriShape", 1, Transform{}, flags, stride, -1, -1, -1,
                                                                 vertices, {0, 1, 2})},
                                                {0}));
  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), 1U);
  ASSERT_EQ(shapes.front().colors.size(), 12U);

  const auto glb = parse_glb(fo4::nif::export_glb(nif).glb);
  const auto& attributes = glb.json.at("meshes").at(0).at("primitives").at(0).at("attributes");
  EXPECT_EQ(read_accessor(glb, attributes.at("COLOR_0").get<std::size_t>()),
            std::vector<double>(shapes.front().colors.begin(), shapes.front().colors.end()));
  EXPECT_NEAR(read_accessor(glb, attributes.at("COLOR_0").get<std::size_t>())[2], 51.0 / 255.0, 1e-6);

  fo4::nif::GltfOptions off;
  off.vertex_colours = false;
  const auto plain = parse_glb(fo4::nif::export_glb(nif, off).glb);
  EXPECT_FALSE(plain.json.at("meshes").at(0).at("primitives").at(0).at("attributes").contains("COLOR_0"));
}

namespace {

fo4::nif::NifFile skinned_shape_nif(const Block& skin, const std::vector<Block>& tail = {}) {
  const std::uint32_t flags = k_full | k_has_uv | k_has_normal | k_has_skin;
  const Vert corners[3] = {{{0.0f, 0.0f, 0.0f}, {}}, {{1.0f, 0.0f, 0.0f}, {}}, {{0.0f, 2.0f, 0.0f}, {}}};
  std::vector<std::byte> vertices;
  for (const auto& corner : corners) {
    const auto one = encode_vertex(true, flags, corner);
    vertices.insert(vertices.end(), one.begin(), one.end());
  }
  const auto stride = encode_vertex(true, flags, corners[0]).size();
  std::vector<Block> blocks{
      named_node_block("BSMultiBoundNode", 0, Transform{}, {1, 2}, root_trailer()),
      named_node_block("NiNode", 1, Transform{}, {}),
      shape_with_refs("BSTriShape", 2, Transform{}, flags, stride, 3, -1, -1, vertices, {0, 1, 2}),
      skin,
  };
  blocks.insert(blocks.end(), tail.begin(), tail.end());
  return fo4::nif::read_nif(build_nif({"Root", "Bone", "Body"}, blocks, {0}));
}

}  // namespace

// Detects: two nodes sharing the name Bone must bind by block, so the joint is the node the skin references and never the first name match.
TEST(NifGltfExport, SameNamedBonesMustBindByBlockNotByName) {
  const Transform first{{0.0f, 9.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 1.0f};
  const Transform second{{4.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 1.0f};
  const std::uint32_t flags = k_full | k_has_uv | k_has_normal | k_has_skin;
  const Vert corners[3] = {{{0.0f, 0.0f, 0.0f}, {}}, {{1.0f, 0.0f, 0.0f}, {}}, {{0.0f, 2.0f, 0.0f}, {}}};
  std::vector<std::byte> vertices;
  for (const auto& corner : corners) {
    auto one = encode_vertex(true, flags, corner);
    one.resize(one.size() - 12);
    Writer influence;
    influence.u16(0x3C00);
    for (int i = 0; i < 3; ++i) influence.u16(0);
    for (int i = 0; i < 4; ++i) influence.u8(0);
    const auto tail = influence.bytes();
    one.insert(one.end(), tail.begin(), tail.end());
    vertices.insert(vertices.end(), one.begin(), one.end());
  }
  const auto stride = encode_vertex(true, flags, corners[0]).size();
  const auto nif = fo4::nif::read_nif(build_nif(
      {"Root", "Bone", "Body"},
      {named_node_block("BSMultiBoundNode", 0, Transform{}, {1, 2, 3}, root_trailer()),
       named_node_block("NiNode", 1, first, {}),
       named_node_block("NiNode", 1, second, {}),
       shape_with_refs("BSTriShape", 2, Transform{}, flags, stride, 4, -1, -1, vertices, {0, 1, 2}),
       skin_instance_block(5, {2}),
       bone_data({make_bone({4.0f, 0.0f, 0.0f}, k_identity, 1.0f)})},
      {0}));

  const auto glb = parse_glb(fo4::nif::export_glb(nif).glb);
  const auto& doc = glb.json;
  const auto& joints = doc.at("skins").at(0).at("joints");
  ASSERT_EQ(joints.size(), 1U);
  EXPECT_EQ(doc.at("nodes").size(), 5U);
  const auto expected = column_major(second.r, second.t, second.s);
  EXPECT_EQ(doc.at("nodes").at(joints.at(0).get<std::size_t>()).at("matrix").get<std::vector<double>>(),
            std::vector<double>(expected.begin(), expected.end()));
}

// Detects: a skin that lists no bones must refuse export with its warning, so its weights are never exported as rigid.
TEST(NifGltfExport, SkinWithNoBonesIsRefusedInsteadOfExportedRigid) {
  const auto nif = skinned_shape_nif(skin_instance_block(4, {}), {bone_data({})});
  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), 1U);
  EXPECT_TRUE(shapes.front().skin_lost);
  EXPECT_EQ(shapes.front().warning, "the skin lists no bones, so its weights were dropped");
  expect_parse_error([&] { static_cast<void>(fo4::nif::export_glb(nif)); },
                     "shape \"Body\" (block 2) lost its skin data: the skin lists no bones, so its weights were dropped");
}

// Detects: a skin whose bone data is missing, out of range or the wrong type must refuse export, so its bind transforms are never read as identity.
TEST(NifGltfExport, SkinWithBadBoneDataIsRefusedInsteadOfBoundToIdentity) {
  const std::vector<std::pair<std::int32_t, std::string>> cases{
      {-1, "skin has no bone data block, or its reference is out of range"},
      {999, "skin has no bone data block, or its reference is out of range"},
      {1, "skin bone data is a NiNode block, not BSSkin::BoneData"},
  };
  for (const auto& [data, reason] : cases) {
    const auto nif = skinned_shape_nif(skin_instance_block(data, {1}));
    const auto shapes = fo4::nif::read_shapes(nif);
    ASSERT_EQ(shapes.size(), 1U);
    EXPECT_TRUE(shapes.front().skin_lost) << "data " << data;
    EXPECT_NE(shapes.front().warning.find(reason), std::string::npos) << "data " << data << ": " << shapes.front().warning;
    expect_parse_error([&] { static_cast<void>(fo4::nif::read_bones(nif, 3)); }, reason);
    expect_parse_error([&] { static_cast<void>(fo4::nif::export_glb(nif)); }, "lost its skin data");
  }
}

}  // namespace test_nif_gltf_export_suite

namespace test_nif_mesh_plain_suite {

namespace {

static_assert(fo4::hkx::k_plain_units_per_metre == fo4::nif::k_hknp_game_units_per_metre);

using namespace mesh_plain_fixture;
using fo4::nif::PlainAlphaMode;
using fo4::nif::PlainMaterialKind;
using fo4::nif::PlainMeshOptions;

fo4::nif::PlainMesh read(const std::vector<std::byte>& bytes, bool flip = false) {
  const auto nif = fo4::nif::read_nif(bytes);
  PlainMeshOptions options;
  options.units_per_metre = k_units;
  options.flip_winding = flip;
  return fo4::nif::read_plain_mesh(nif, options);
}

std::array<float, 3> engine_direction(const std::array<float, 9>& r, const float* v) {
  const float x = r[0] * v[0] + r[1] * v[1] + r[2] * v[2];
  const float y = r[3] * v[0] + r[4] * v[1] + r[5] * v[2];
  const float z = r[6] * v[0] + r[7] * v[1] + r[8] * v[2];
  const float length = std::sqrt(x * x + y * y + z * z);
  return {x / length, z / length, -y / length};
}

std::vector<float> triple(const float* values) { return {values, values + 3}; }

}

TEST(NifMeshPlain, RigidShapeLandsInEngineAxesAndMetres) {
  const auto mesh = read(rigid_nif(rotated_z_xf()));
  ASSERT_EQ(mesh.parts.size(), 1U);
  const auto& part = mesh.parts[0];
  expect_floats(part.positions, {1.0f, 3.0f, -2.0f, 1.0f, 3.0f, -2.2f, 0.8f, 3.0f, -2.0f});
  EXPECT_EQ(part.indices, (std::vector<std::uint32_t>{0, 1, 2}));
  expect_floats(triple(part.bounds_min), {0.8f, 3.0f, -2.2f});
  expect_floats(triple(part.bounds_max), {1.0f, 3.0f, -2.0f});
  expect_floats(triple(part.bounds_center), {0.9f, 3.0f, -2.1f});
  EXPECT_NEAR(part.bounds_radius, 0.1414214f, 1e-5);
  EXPECT_TRUE(part.normals.empty());
  EXPECT_TRUE(part.tangents.empty());
  EXPECT_TRUE(part.uv0.empty());
  EXPECT_FALSE(part.skin.has_value());
  EXPECT_EQ(part.material, -1);
  EXPECT_TRUE(mesh.materials.empty());
}

TEST(NifMeshPlain, DefaultUnitsUseTheHavokGameUnitsPerMetre) {
  const auto nif = fo4::nif::read_nif(rigid_nif(rotated_z_xf()));
  const auto mesh = fo4::nif::read_plain_mesh(nif);
  ASSERT_EQ(mesh.parts.size(), 1U);
  EXPECT_NEAR(mesh.parts[0].positions[0], 10.0f / 69.99125f, 1e-6);
  PlainMeshOptions bad;
  bad.units_per_metre = -1.0f;
  EXPECT_THROW(fo4::nif::read_plain_mesh(nif, bad), std::invalid_argument);
}

TEST(NifMeshPlain, WindingFollowsTheFlipOptionAndMirroredTransforms) {
  const Transform mirrored{{}, {-1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 1.0f};
  const std::vector<std::uint32_t> kept{0, 1, 2};
  const std::vector<std::uint32_t> flipped{0, 2, 1};
  EXPECT_EQ(read(rigid_nif(Transform{}), false).parts.at(0).indices, kept);
  EXPECT_EQ(read(rigid_nif(Transform{}), true).parts.at(0).indices, flipped);
  EXPECT_EQ(read(rigid_nif(mirrored), false).parts.at(0).indices, flipped);
  EXPECT_EQ(read(rigid_nif(mirrored), true).parts.at(0).indices, kept);
}

TEST(NifMeshPlain, NormalsAndTangentsFollowTheShapeTransformAndMirrorSign) {
  const auto xf = rotated_z_xf();
  const auto bytes = rigid_nif(xf, k_frame_flags, k_frame_stride, frame_vertices());
  const auto stored = fo4::nif::read_shapes(fo4::nif::read_nif(bytes)).at(0);
  const auto mesh = read(bytes);
  const auto& part = mesh.parts.at(0);
  ASSERT_EQ(part.normals.size(), 9U);
  ASSERT_EQ(part.tangents.size(), 12U);
  const std::array<float, 9> r{0.0f, -1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
  for (std::size_t v = 0; v < 3; ++v) {
    const auto n = engine_direction(r, &stored.normals[v * 3]);
    const auto b = engine_direction(r, &stored.bitangents[v * 3]);
    for (std::size_t i = 0; i < 3; ++i) {
      EXPECT_NEAR(part.normals[v * 3 + i], n[i], 1e-5);
      EXPECT_NEAR(part.tangents[v * 4 + i], b[i], 1e-5);
    }
    EXPECT_FLOAT_EQ(std::fabs(part.tangents[v * 4 + 3]), 1.0f);
  }
  const Transform mirrored{{}, {-1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 1.0f};
  const auto left = read(rigid_nif(Transform{}, k_frame_flags, k_frame_stride, frame_vertices())).parts.at(0);
  const auto right = read(rigid_nif(mirrored, k_frame_flags, k_frame_stride, frame_vertices())).parts.at(0);
  EXPECT_FLOAT_EQ(left.tangents[3], -right.tangents[3]);
}

TEST(NifMeshPlain, SkinnedShapeIsInSkinSpaceWithInverseBindsRelativeToIt) {
  const auto mesh = read(skinned_nif());
  ASSERT_EQ(mesh.parts.size(), 1U);
  const auto& part = mesh.parts[0];
  expect_floats(part.positions, {0.1f, 0.5f, -0.2f, 0.4f, 0.8f, -0.5f, 0.4f, 0.8f, -0.5f});
  ASSERT_TRUE(part.skin.has_value());
  const auto& skin = *part.skin;
  ASSERT_EQ(skin.bone_names.size(), 5U);
  EXPECT_EQ(skin.bone_names[0], "Bone");
  ASSERT_EQ(skin.inverse_binds.size(), 5U);
  for (const auto& bind : skin.inverse_binds) {
    expect_floats({bind.basis, bind.basis + 9}, {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f});
    expect_floats(triple(bind.origin), {0.0f, -0.5f, 0.0f});
  }
  ASSERT_EQ(skin.bone_indices.size(), 12U);
  EXPECT_EQ(skin.bone_indices[0], 1U);
  EXPECT_EQ(skin.bone_indices[1], 2U);
  ASSERT_EQ(skin.bone_weights.size(), 12U);
  EXPECT_NEAR(skin.bone_weights[0], 4.0f / 7.0f, 1e-3);
  EXPECT_NEAR(skin.bone_weights[1], 2.0f / 7.0f, 1e-3);
  EXPECT_NEAR(skin.bone_weights[2], 1.0f / 7.0f, 1e-3);
  EXPECT_FLOAT_EQ(skin.bone_weights[3], 0.0f);
  EXPECT_EQ(skin.bone_indices[3], 0U);
}

TEST(NifMeshPlain, MaterialsCarryTexturesAlphaAndNamedFlagsAndAreShared) {
  const auto mesh = read(material_nif());
  ASSERT_EQ(mesh.parts.size(), 5U);
  ASSERT_EQ(mesh.materials.size(), 3U);
  EXPECT_EQ(mesh.parts[0].material, 0);
  EXPECT_EQ(mesh.parts[1].material, 0);
  EXPECT_EQ(mesh.parts[2].material, 1);
  EXPECT_EQ(mesh.parts[3].material, 2);
  EXPECT_EQ(mesh.parts[4].material, -1);

  const auto& lit = mesh.materials[0];
  EXPECT_EQ(lit.kind, PlainMaterialKind::lighting);
  EXPECT_EQ(lit.key, "materials/test.bgsm");
  EXPECT_EQ(lit.diffuse, "d.dds");
  EXPECT_EQ(lit.normal, "n.dds");
  EXPECT_EQ(lit.glow, "g.dds");
  EXPECT_EQ(lit.greyscale, "grey.dds");
  EXPECT_EQ(lit.cubemap, "cube.dds");
  EXPECT_EQ(lit.env_mask, "env.dds");
  EXPECT_EQ(lit.smooth_spec, "spec.dds");
  EXPECT_EQ(lit.alpha_mode, PlainAlphaMode::blend);
  EXPECT_TRUE(lit.flags.specular);
  EXPECT_TRUE(lit.flags.vertex_alpha);
  EXPECT_TRUE(lit.flags.decal);
  EXPECT_TRUE(lit.flags.two_sided);
  EXPECT_TRUE(lit.flags.glow_map);
  EXPECT_FALSE(lit.flags.z_write);
  EXPECT_FALSE(lit.flags.vertex_colors);
  EXPECT_FALSE(lit.flags.cast_shadows);
  EXPECT_FALSE(lit.flags.own_emit);
  EXPECT_FALSE(lit.flags.hair);

  const auto& effect = mesh.materials[1];
  EXPECT_EQ(effect.kind, PlainMaterialKind::effect);
  EXPECT_EQ(effect.key, "materials/fx.bgem");
  EXPECT_EQ(effect.shader_kind, "Effect");
  EXPECT_EQ(effect.diffuse, "src.dds");
  EXPECT_EQ(effect.greyscale, "grey.dds");
  EXPECT_EQ(effect.cubemap, "cube.dds");
  EXPECT_EQ(effect.normal, "norm.dds");
  EXPECT_EQ(effect.env_mask, "envm.dds");
  EXPECT_EQ(effect.alpha_mode, PlainAlphaMode::opaque);
  EXPECT_TRUE(effect.flags.vertex_colors);

  const auto& masked = mesh.materials[2];
  EXPECT_EQ(masked.key, "materials/test.bgsm");
  EXPECT_EQ(masked.alpha_mode, PlainAlphaMode::mask);
  EXPECT_NEAR(masked.alpha_cutoff, 128.0f / 255.0f, 1e-5);
}

TEST(NifMeshPlain, LightingMaterialCarriesTheRawShaderBlockValues) {
  const auto mesh = read(material_nif());
  const auto& lit = mesh.materials.at(0);
  EXPECT_EQ(lit.shader_type, 1U);
  EXPECT_EQ(lit.shader_flags1, 0x04000009U);
  EXPECT_EQ(lit.shader_flags2, 0x50U);
  EXPECT_EQ(lit.texture_clamp, 3U);
  EXPECT_EQ(lit.root_material, "materials/wet.bgsm");
  expect_floats({lit.emissive_color, lit.emissive_color + 3}, {0.5f, 0.25f, 0.125f});
  EXPECT_FLOAT_EQ(lit.emissive_multiple, 4.0f);
  EXPECT_TRUE(lit.has_env_map);
  EXPECT_FLOAT_EQ(lit.env_map_scale, 1.5f);
  const auto& values = lit.lighting;
  EXPECT_FLOAT_EQ(values.glossiness, 0.75f);
  expect_floats({values.specular_color, values.specular_color + 3}, {0.1f, 0.2f, 0.3f});
  EXPECT_FLOAT_EQ(values.specular_strength, 0.875f);
  EXPECT_FLOAT_EQ(values.alpha, 0.5f);
  EXPECT_FLOAT_EQ(values.fresnel_power, 7.5f);
  EXPECT_FLOAT_EQ(values.subsurface_rolloff, 0.125f);
  EXPECT_EQ(values.rimlight_power, std::numeric_limits<float>::max());
  EXPECT_TRUE(values.has_backlight);
  EXPECT_FLOAT_EQ(values.backlight_power, 2.5f);
  EXPECT_TRUE(values.has_grayscale_to_palette_scale);
  EXPECT_FLOAT_EQ(values.grayscale_to_palette_scale, 0.625f);
  EXPECT_FLOAT_EQ(lit.effect.base_color_scale, 0.0f);
}

TEST(NifMeshPlain, AlphaPropertyIsReportedWhenPresentAndAbsentOtherwise) {
  const auto mesh = read(material_nif());
  const auto& blended = mesh.materials.at(0);
  EXPECT_TRUE(blended.alpha_property.present);
  EXPECT_EQ(blended.alpha_property.source_blend, 0U);
  EXPECT_EQ(blended.alpha_property.destination_blend, 0U);
  EXPECT_EQ(blended.alpha_property.threshold, 0U);

  const auto& effect = mesh.materials.at(1);
  EXPECT_FALSE(effect.alpha_property.present);

  const auto& masked = mesh.materials.at(2);
  EXPECT_TRUE(masked.alpha_property.present);
  EXPECT_EQ(masked.alpha_property.threshold, 128U);
}

TEST(NifMeshPlain, AdditiveBlendFactorsAreDecodedFromTheAlphaFlags) {
  const auto nif_bytes = build_nif({"Root", "Shape", "m.bgsm"},
                                   {node_block("NiNode", Transform{}, {1}),
                                    shape_with_refs("BSTriShape", 1, Transform{}, k_full, 16, -1, 2, 3, triangle_vertices(),
                                                    {0, 1, 2}),
                                    full_lighting_shader_block(LightingFields{}), alpha_block(0x20D, 77)},
                                   {0});
  const auto mesh = read(nif_bytes);
  ASSERT_EQ(mesh.materials.size(), 1U);
  const auto& material = mesh.materials[0];
  EXPECT_EQ(material.alpha_mode, PlainAlphaMode::blend);
  EXPECT_EQ(material.alpha_property.source_blend, 6U);
  EXPECT_EQ(material.alpha_property.destination_blend, 0U);
  EXPECT_EQ(material.alpha_property.threshold, 77U);
}

TEST(NifMeshPlain, EffectMaterialCarriesBaseColourFalloffSoftDepthAndEnvMapScale) {
  const auto mesh = read(material_nif());
  const auto& effect = mesh.materials.at(1);
  EXPECT_EQ(effect.shader_type, 0U);
  EXPECT_EQ(effect.shader_flags1, 0x80000000U);
  EXPECT_EQ(effect.shader_flags2, 0x20U);
  EXPECT_EQ(effect.texture_clamp, 3U);
  EXPECT_TRUE(effect.has_env_map);
  EXPECT_FLOAT_EQ(effect.env_map_scale, 1.75f);
  const auto& values = effect.effect;
  expect_floats({values.base_color, values.base_color + 4}, {0.4f, 0.3f, 0.2f, 0.6f});
  EXPECT_FLOAT_EQ(values.base_color_scale, 1.5f);
  EXPECT_FLOAT_EQ(values.falloff_start_angle, 1.0f);
  EXPECT_FLOAT_EQ(values.falloff_stop_angle, 0.5f);
  EXPECT_FLOAT_EQ(values.falloff_start_opacity, 0.75f);
  EXPECT_FLOAT_EQ(values.falloff_stop_opacity, 0.25f);
  EXPECT_FLOAT_EQ(values.soft_falloff_depth, 100.0f);
  expect_floats({effect.emissive_color, effect.emissive_color + 3}, {0.4f, 0.3f, 0.2f});
  EXPECT_FLOAT_EQ(effect.emissive_multiple, 1.5f);
  EXPECT_FLOAT_EQ(effect.lighting.glossiness, 0.0f);
  EXPECT_TRUE(effect.root_material.empty());
}

}  // namespace test_nif_mesh_plain_suite

// testdata/fbx holds Blender 5.2 exports with default axes: a 10 unit quad is 0.142875 m.
namespace test_nif_fbx_suite {

using fo4::nif::FbxImportOptions;
using fo4::nif::NifFile;
using fo4::nif::Shape;
using fo4::nif::Transform;
using fo4::nif::export_fbx;
using fo4::nif::import_fbx;
using fo4::nif::read_nif;
using fo4::nif::read_shapes;

namespace {

constexpr float k_tolerance = 1e-3f;
using Points = std::vector<std::array<float, 3>>;

std::vector<std::byte> fixture(const std::string& name) {
  std::ifstream file(std::filesystem::path{FO4_TESTDATA_DIR} / "fbx" / name, std::ios::binary);
  std::vector<std::byte> out;
  for (char ch = 0; file.get(ch);) out.push_back(static_cast<std::byte>(ch));
  if (out.empty()) throw std::logic_error("missing fixture " + name);
  return out;
}

std::vector<std::byte> skeleton() {
  Transform bone;
  bone.t[2] = 10.0f;
  return nif_build::build_nif(
      {"Root", "Bone_A"},
      {nif_build::named_node_block("NiNode", 0, Transform{}, {1}), nif_build::named_node_block("NiNode", 1, bone, {})},
      {0});
}

Shape shape_named(const NifFile& nif, std::string_view name) {
  for (auto& shape : read_shapes(nif)) {
    if (shape.name == name) return shape;
  }
  throw std::runtime_error("no NIF shape named " + std::string(name));
}

std::array<float, 3> placed(const Transform& xf, const float* p) {
  std::array<float, 3> out{};
  for (std::size_t i = 0; i < 3; ++i) {
    out[i] = xf.t[i] + xf.s * (xf.r[i * 3] * p[0] + xf.r[i * 3 + 1] * p[1] + xf.r[i * 3 + 2] * p[2]);
  }
  return out;
}

Points world_points(const NifFile& nif, const Shape& shape) {
  const auto xf = fo4::nif::shape_to_world(nif, shape.block);
  Points out;
  for (std::size_t v = 0; v + 2 < shape.verts.size(); v += 3) out.push_back(placed(xf, &shape.verts[v]));
  return out;
}

void expect_points(const Points& actual, const Points& expected) {
  ASSERT_EQ(actual.size(), expected.size());
  for (const auto& point : expected) {
    EXPECT_TRUE(std::ranges::any_of(actual, [&](const auto& found) {
      return std::fabs(found[0] - point[0]) < k_tolerance && std::fabs(found[1] - point[1]) < k_tolerance &&
             std::fabs(found[2] - point[2]) < k_tolerance;
    })) << point[0] << ' ' << point[1] << ' ' << point[2];
  }
}

std::size_t nodes_named(const NifFile& nif, std::string_view name) {
  return static_cast<std::size_t>(std::ranges::count_if(nif.nodes(), [&](const auto& node) { return node.name == name; }));
}

const Points k_paint{{20, 10, 10}, {20, 20, 10}, {20, 20, 20}, {20, 10, 20}};
const Points k_glass{{20, 30, 10}, {20, 40, 10}, {20, 40, 20}, {20, 30, 20}};

}  // namespace

// Regression: wrong axis or unit conversion, a lost child transform, or materials merged into one shape.
TEST(NifFbxImport, PlacesBlenderPartsInNifSpaceWithOneShapePerMaterial) {
  const auto result = import_fbx(fixture("parts.fbx"), {});
  const auto nif = read_nif(result.bytes);
  EXPECT_EQ(nodes_named(nif, "Chassis"), 1u);
  EXPECT_EQ(nodes_named(nif, "Door"), 1u);
  ASSERT_EQ(read_shapes(nif).size(), 2u);

  const auto paint = shape_named(nif, "Door_paint");
  expect_points(world_points(nif, paint), k_paint);
  expect_points(world_points(nif, shape_named(nif, "Door_glass")), k_glass);
  ASSERT_FALSE(paint.textures.empty());
  EXPECT_EQ(paint.textures[0], "Textures\\test\\body_d.dds");
  EXPECT_EQ(shape_named(nif, "Door_glass").material, "test\\glass.bgsm");

  const auto xf = fo4::nif::shape_to_world(nif, paint.block);
  ASSERT_GE(paint.normals.size(), 3u);
  const float facing = xf.r[0] * paint.normals[0] + xf.r[1] * paint.normals[1] + xf.r[2] * paint.normals[2];
  EXPECT_NEAR(facing, 1.0f, 0.02f);
  ASSERT_EQ(paint.uvs.size(), 8u);
  for (std::size_t v = 0; v < 4; ++v) {
    const auto point = placed(xf, &paint.verts[v * 3]);
    EXPECT_NEAR(paint.uvs[v * 2], (point[1] - 10.0f) / 10.0f, k_tolerance);
    EXPECT_NEAR(paint.uvs[v * 2 + 1], (20.0f - point[2]) / 10.0f, k_tolerance);
  }
}

// Regression: the turn or ground choice ignored, or applied before the axis conversion.
TEST(NifFbxImport, TurnsAboutTheUpAxisThenRestsTheModelOnTheGround) {
  FbxImportOptions options;
  options.yaw_degrees = 90.0f;
  options.drop_to_ground = true;
  const auto nif = read_nif(import_fbx(fixture("parts.fbx"), options).bytes);
  expect_points(world_points(nif, shape_named(nif, "Door_paint")),
                {{-10, 20, 0}, {-20, 20, 0}, {-20, 20, 10}, {-10, 20, 10}});
}

// Regression: the collision choice not reaching the FBX meshes.
TEST(NifFbxImport, BuildsMeshCollisionFromTheModel) {
  FbxImportOptions options;
  options.nif.mesh_collision = true;
  const auto nif = read_nif(import_fbx(fixture("parts.fbx"), options).bytes);
  EXPECT_EQ(fo4::nif::read_collision_blobs(nif).size(), 1u);
}

// Regression: cluster matrices read so the skinned mesh moves, or FBX bones duplicated beside the skeleton's.
TEST(NifFbxImport, BindsASkinnedMeshToTheChosenSkeleton) {
  EXPECT_THROW(import_fbx(fixture("skinned.fbx"), {}), std::runtime_error);

  FbxImportOptions options;
  options.nif.skeleton = skeleton();
  const auto nif = read_nif(import_fbx(fixture("skinned.fbx"), options).bytes);
  const auto body = shape_named(nif, "Body");
  ASSERT_EQ(body.bones.size(), 1u);
  EXPECT_EQ(body.bones[0].name, "Bone_A");
  EXPECT_EQ(nodes_named(nif, "Bone_A"), 1u);
  expect_points(world_points(nif, body), {{0, 0, 0}, {10, 0, 0}, {10, 0, 10}, {0, 0, 10}});
  ASSERT_EQ(body.weights.size(), 16u);
  EXPECT_NEAR(body.weights[0], 1.0f, k_tolerance);
}

// Regression: an export the importer reads back with moved geometry or without its materials and textures.
TEST(NifFbxExport, RoundTripsPartsThroughFbx) {
  const auto first = read_nif(import_fbx(fixture("parts.fbx"), {}).bytes);
  const auto exported = export_fbx(first);
  EXPECT_TRUE(exported.warnings.empty());
  const auto second = read_nif(import_fbx(exported.bytes, {}).bytes);

  expect_points(world_points(second, shape_named(second, "Door_paint")), k_paint);
  expect_points(world_points(second, shape_named(second, "Door_glass")), k_glass);
  EXPECT_EQ(shape_named(second, "Door_paint").textures, shape_named(first, "Door_paint").textures);
  EXPECT_EQ(shape_named(second, "Door_glass").material, "test\\glass.bgsm");
  EXPECT_EQ(shape_named(second, "Door_paint").uvs.size(), 8u);
}

// Regression: skin clusters written so a re-import loses the bones or moves the mesh.
TEST(NifFbxExport, RoundTripsASkinnedShapeThroughFbx) {
  FbxImportOptions options;
  options.nif.skeleton = skeleton();
  const auto first = read_nif(import_fbx(fixture("skinned.fbx"), options).bytes);
  const auto second = read_nif(import_fbx(export_fbx(first).bytes, options).bytes);

  const auto body = shape_named(second, "Body");
  ASSERT_EQ(body.bones.size(), 1u);
  EXPECT_EQ(body.bones[0].name, "Bone_A");
  EXPECT_EQ(nodes_named(second, "Root"), 1u);
  expect_points(world_points(second, body), {{0, 0, 0}, {10, 0, 0}, {10, 0, 10}, {0, 0, 10}});
}

// Regression: a text or cut-off file read past its end instead of being refused.
TEST(NifFbxImport, RefusesAsciiAndTruncatedFiles) {
  const std::string ascii = "; FBX 7.4.0 project file\nFBXHeaderExtension:  {\n}\n";
  EXPECT_THROW(import_fbx(std::as_bytes(std::span(ascii)), {}), std::runtime_error);

  const auto whole = fixture("parts.fbx");
  for (const std::size_t size : {std::size_t{0}, std::size_t{27}, whole.size() / 4, whole.size() / 2}) {
    EXPECT_THROW(import_fbx(std::span(whole).first(size), {}), std::runtime_error) << size;
  }
}

}  // namespace test_nif_fbx_suite
