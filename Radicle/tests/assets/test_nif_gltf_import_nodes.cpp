#include "fo4/core/error.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/nif_write.hpp"
#include "gltf_glb_reader.hpp"
#include "nif_build.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace test_nif_gltf_import_suite {

using fo4::nif::ImportOptions;
using fo4::nif::NifFile;
using fo4::nif::Shape;
using fo4::nif::Transform;
using fo4::nif::import_gltf;
using fo4::nif::read_nif;
using fo4::nif::read_shapes;
using gltf_import_test::add_accessor;
using gltf_import_test::add_indices;
using gltf_import_test::add_mesh;
using gltf_import_test::add_node;
using gltf_import_test::add_positions;
using gltf_import_test::empty_gltf;
using gltf_import_test::Gltf;
using gltf_import_test::k_float;
using gltf_import_test::to_glb;

namespace {

constexpr float k_metres = 0.0142875f;
constexpr float k_tolerance = 1e-3f;

std::vector<std::byte> import_glb(Gltf& g, const ImportOptions& options = {}) {
  return import_gltf(to_glb(g), options);
}

const fo4::nif::Node& node_named(const NifFile& nif, std::string_view name) {
  for (const auto& node : nif.nodes()) {
    if (node.name == name) return node;
  }
  throw std::runtime_error("no NIF node named " + std::string(name));
}

std::int32_t node_index(const NifFile& nif, std::string_view name) {
  const auto& found = node_named(nif, name);
  return static_cast<std::int32_t>(&found - nif.nodes().data());
}

std::array<float, 3> apply_rotation(const Transform& xf, const std::array<float, 3>& v) {
  std::array<float, 3> out{};
  for (std::size_t row = 0; row < 3; ++row) {
    out[row] = xf.r[row * 3] * v[0] + xf.r[row * 3 + 1] * v[1] + xf.r[row * 3 + 2] * v[2];
  }
  return out;
}

Shape only_shape(const NifFile& nif) {
  const auto shapes = read_shapes(nif);
  EXPECT_EQ(shapes.size(), 1U);
  return shapes.empty() ? Shape{} : shapes.front();
}

}

TEST(GltfImport, YUpMetresBecomeZUpNifUnitsOnEveryVertex) {
  auto g = empty_gltf();
  const auto positions = add_positions(g, {1.0f, 2.0f, 3.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f});
  const auto mesh = add_mesh(g, "Body", {{{"attributes", {{"POSITION", positions}}}, {"indices", add_indices(g, {0, 1, 2})}}});
  add_node(g, {{"name", "Body"}, {"mesh", mesh}});

  const auto shape = only_shape(read_nif(import_glb(g)));
  ASSERT_EQ(shape.verts.size(), 9U);
  const std::vector<float> expected{1.0f / k_metres, -3.0f / k_metres, 2.0f / k_metres, 0.0f, 0.0f, 0.0f,
                                    0.0f, 0.0f, 1.0f / k_metres};
  for (std::size_t i = 0; i < expected.size(); ++i) EXPECT_NEAR(shape.verts[i], expected[i], k_tolerance) << i;
  EXPECT_EQ(shape.tris, (std::vector<std::uint16_t>{0, 1, 2}));
}

TEST(GltfImport, ChildNodeKeepsItsParentAndItsLocalTransformWithTheScaleKept) {
  auto g = empty_gltf();
  const auto mesh = add_mesh(g, "Leaf", {{{"attributes", {{"POSITION", add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f})}}}}});
  const auto child = add_node(g, {{"name", "Child"}, {"translation", {0.0, 1.0, 0.0}}, {"scale", {2.0, 2.0, 2.0}}, {"mesh", mesh}});
  add_node(g, {{"name", "Parent"}, {"translation", {1.0, 0.0, 0.0}}, {"children", {child}}});

  const auto nif = read_nif(import_glb(g));
  const auto& parent = node_named(nif, "Parent");
  const auto& leaf = node_named(nif, "Child");
  EXPECT_NEAR(parent.local.t[0], 1.0f / k_metres, k_tolerance);
  EXPECT_NEAR(parent.local.t[1], 0.0f, k_tolerance);
  EXPECT_NEAR(leaf.local.t[2], 1.0f / k_metres, k_tolerance);
  EXPECT_NEAR(leaf.local.s, 2.0f, k_tolerance);
  EXPECT_EQ(leaf.parent, node_index(nif, "Parent"));
  EXPECT_EQ(only_shape(nif).parent_node, node_index(nif, "Child"));
}

TEST(GltfImport, TrsRotationOfANodeTurnsItsNifAxesWithTheFrame) {
  auto g = empty_gltf();
  const auto mesh = add_mesh(g, "Turned", {{{"attributes", {{"POSITION", add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f})}}}}});
  const double half = std::sqrt(0.5);
  add_node(g, {{"name", "Turned"}, {"rotation", {0.0, 0.0, half, half}}, {"mesh", mesh}});

  const auto nif = read_nif(import_glb(g));
  const auto& node = node_named(nif, "Turned");
  const auto x = apply_rotation(node.local, {1.0f, 0.0f, 0.0f});
  const auto y = apply_rotation(node.local, {0.0f, 1.0f, 0.0f});
  EXPECT_NEAR(x[2], 1.0f, 1e-4f);
  EXPECT_NEAR(y[0], 0.0f, 1e-4f);
  EXPECT_NEAR(y[1], 1.0f, 1e-4f);
}

TEST(GltfImport, EachPrimitiveBecomesItsOwnShapeUnderTheMeshNode) {
  auto g = empty_gltf();
  const auto positions = add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f});
  const auto normals = add_accessor(g, k_float, 3, "VEC3", gltf_import_test::float_bytes({0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f}));
  const auto mesh = add_mesh(g, "Body",
                             {{{"attributes", {{"POSITION", positions}, {"NORMAL", normals}}}, {"indices", add_indices(g, {0, 1, 2})}},
                              {{"attributes", {{"POSITION", positions}, {"NORMAL", normals}}}, {"indices", add_indices(g, {2, 1, 0})}}});
  add_node(g, {{"name", "Holder"}, {"mesh", mesh}});

  const auto nif = read_nif(import_glb(g));
  const auto shapes = read_shapes(nif);
  ASSERT_EQ(shapes.size(), 2U);
  EXPECT_EQ(shapes[0].name, "Body");
  EXPECT_EQ(shapes[1].name, "Body_1");
  EXPECT_EQ(shapes[0].parent_node, node_index(nif, "Holder"));
  EXPECT_EQ(shapes[1].parent_node, node_index(nif, "Holder"));
  EXPECT_EQ(shapes[1].tris, (std::vector<std::uint16_t>{2, 1, 0}));
}

TEST(GltfImport, NormalsUvsAndTrianglesKeepTheirValuesInTheNifFrame) {
  auto g = empty_gltf();
  const auto positions = add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f});
  const auto normals = add_accessor(g, k_float, 4, "VEC3", gltf_import_test::float_bytes({0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f}));
  const auto uvs = add_accessor(g, k_float, 4, "VEC2", gltf_import_test::float_bytes({0.0f, 0.0f, 0.5f, 0.25f, 1.0f, 1.0f, 0.0f, 0.5f}));
  const auto mesh = add_mesh(g, "Quad", {{{"attributes", {{"POSITION", positions}, {"NORMAL", normals}, {"TEXCOORD_0", uvs}}},
                                           {"indices", add_indices(g, {0, 1, 2, 0, 2, 3})}}});
  add_node(g, {{"name", "Quad"}, {"mesh", mesh}});

  const auto shape = only_shape(read_nif(import_glb(g)));
  EXPECT_EQ(shape.tris, (std::vector<std::uint16_t>{0, 1, 2, 0, 2, 3}));
  EXPECT_EQ(shape.uvs, (std::vector<float>{0.0f, 0.0f, 0.5f, 0.25f, 1.0f, 1.0f, 0.0f, 0.5f}));
  ASSERT_EQ(shape.normals.size(), 12U);
  for (std::size_t v = 0; v < 4; ++v) {
    EXPECT_NEAR(shape.normals[3 * v + 2], 1.0f, 0.01f) << "vertex " << v;
    EXPECT_NEAR(shape.normals[3 * v + 1], 0.0f, 0.01f) << "vertex " << v;
  }
}

TEST(GltfImport, MissingNormalsAreComputedFromTheFaces) {
  auto g = empty_gltf();
  const auto mesh = add_mesh(g, "Flat", {{{"attributes", {{"POSITION", add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f})}}}}});
  add_node(g, {{"name", "Flat"}, {"mesh", mesh}});

  const auto shape = only_shape(read_nif(import_glb(g)));
  ASSERT_EQ(shape.normals.size(), 9U);
  for (std::size_t v = 0; v < 3; ++v) {
    EXPECT_NEAR(shape.normals[3 * v + 1], -1.0f, 0.01f) << "vertex " << v;
  }
}

TEST(GltfImport, FileTangentIsTheBitangentAndItsSignSetsTheTangent) {
  auto g = empty_gltf();
  const auto positions = add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f});
  const auto normals = add_accessor(g, k_float, 3, "VEC3", gltf_import_test::float_bytes({0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f}));
  const auto tangents = add_accessor(g, k_float, 3, "VEC4", gltf_import_test::float_bytes({1.0f, 0.0f, 0.0f, -1.0f, 1.0f, 0.0f, 0.0f, -1.0f, 0.5f, 0.0f, 0.0f, -1.0f}));
  const auto mesh = add_mesh(g, "Tangent", {{{"attributes", {{"POSITION", positions}, {"NORMAL", normals}, {"TANGENT", tangents}}}, {"indices", add_indices(g, {0, 1, 2})}}});
  add_node(g, {{"name", "Tangent"}, {"mesh", mesh}});

  const auto shape = only_shape(read_nif(import_glb(g)));
  ASSERT_EQ(shape.tangents.size(), 9U);
  ASSERT_EQ(shape.bitangents.size(), 9U);
  EXPECT_NEAR(shape.bitangents[0], 1.0f, 0.01f);
  EXPECT_NEAR(shape.bitangents[1], 0.0f, 0.01f);
  EXPECT_NEAR(shape.tangents[0], 0.0f, 0.01f);
  EXPECT_NEAR(shape.tangents[1], -1.0f, 0.01f);
  EXPECT_NEAR(shape.bitangents[6], 1.0f, 0.01f);
  EXPECT_NEAR(shape.tangents[7], -1.0f, 0.01f);
}

TEST(GltfImport, VertexColoursAreClampedAndWrittenPerVertex) {
  auto g = empty_gltf();
  const auto positions = add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f});
  const auto colours = add_accessor(g, k_float, 3, "VEC4", gltf_import_test::float_bytes({1.0f, 0.5f, 0.0f, 1.0f, 2.0f, -1.0f, 0.25f, 1.0f, 0.0f, 0.0f, 0.0f, 0.5f}));
  const auto mesh = add_mesh(g, "Paint", {{{"attributes", {{"POSITION", positions}, {"COLOR_0", colours}}}, {"indices", add_indices(g, {0, 1, 2})}}});
  add_node(g, {{"name", "Paint"}, {"mesh", mesh}});

  const auto shape = only_shape(read_nif(import_glb(g)));
  ASSERT_EQ(shape.colors.size(), 12U);
  const std::vector<float> expected{1.0f, 0.5f, 0.0f, 1.0f, 1.0f, 0.0f, 0.25f, 1.0f, 0.0f, 0.0f, 0.0f, 0.5f};
  for (std::size_t i = 0; i < expected.size(); ++i) EXPECT_NEAR(shape.colors[i], expected[i], 0.005f) << i;
}

TEST(GltfImport, BoxCollisionCoversTheWorldPositionOfAMovedNode) {
  auto g = empty_gltf();
  const auto mesh = add_mesh(g, "Moved", {{{"attributes", {{"POSITION", add_positions(g, {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f})}}}, {"indices", add_indices(g, {0, 1, 2})}}});
  add_node(g, {{"name", "Moved"}, {"translation", {1.0, 0.0, 0.0}}, {"mesh", mesh}});
  ImportOptions options;
  options.box_collision = true;

  const auto nif = read_nif(import_glb(g, options));
  const auto blobs = fo4::nif::read_collision_blobs(nif);
  ASSERT_EQ(blobs.size(), 1U);
  const auto system = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blobs[0].bytes));
  ASSERT_EQ(system.bodies.size(), 1U);
  const auto& shape = system.shapes[static_cast<std::size_t>(system.bodies[0].shape)];
  const auto scale = fo4::nif::k_hknp_game_units_per_metre;
  const std::array<float, 3> low{70.0f, -70.0f, 0.0f};
  const std::array<float, 3> high{70.0f, 0.0f, 70.0f};
  for (std::size_t k = 0; k < 3; ++k) {
    float vmin = shape.vertices[0][k];
    float vmax = shape.vertices[0][k];
    for (const auto& v : shape.vertices) {
      vmin = std::min(vmin, v[k]);
      vmax = std::max(vmax, v[k]);
    }
    if (k == 0) continue;
    EXPECT_NEAR((vmin - shape.convex_radius) * scale, low[k], 1.0f) << "axis " << k;
    EXPECT_NEAR((vmax + shape.convex_radius) * scale, high[k], 1.0f) << "axis " << k;
  }
}

TEST(GltfImport, HullMeshAndMassOptionsMatchObjCollisionParity) {
  auto make_tetra = [] {
    auto g = empty_gltf();
    const auto positions = add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f});
    const auto indices = add_indices(g, {0, 2, 1, 0, 1, 3, 1, 2, 3, 0, 3, 2});
    const auto mesh = add_mesh(g, "Tetra", {{{"attributes", {{"POSITION", positions}}}, {"indices", indices}}});
    add_node(g, {{"name", "Tetra"}, {"mesh", mesh}});
    return g;
  };

  {
    auto g = make_tetra();
    ImportOptions options;
    options.hull_collision = true;
    options.body_mass = 4.5f;
    const auto nif = read_nif(import_glb(g, options));
    const auto blobs = fo4::nif::read_collision_blobs(nif);
    ASSERT_EQ(blobs.size(), 1U);
    const auto system = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blobs[0].bytes));
    ASSERT_EQ(system.bodies.size(), 1U);
    EXPECT_TRUE(system.bodies[0].dynamic);
    EXPECT_EQ(system.shapes[static_cast<std::size_t>(system.bodies[0].shape)].kind, fo4::nif::HknpShapeKind::convex);
    const auto plain = fo4::nif::build_plain_collision(blobs);
    ASSERT_EQ(plain.bodies.size(), 1U);
    EXPECT_TRUE(plain.bodies[0].has_mass);
    EXPECT_NEAR(plain.bodies[0].mass, 4.5f, 1e-2f);
  }
  {
    auto g = make_tetra();
    ImportOptions options;
    options.mesh_collision = true;
    const auto nif = read_nif(import_glb(g, options));
    const auto blobs = fo4::nif::read_collision_blobs(nif);
    ASSERT_EQ(blobs.size(), 1U);
    const auto system = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blobs[0].bytes));
    ASSERT_EQ(system.bodies.size(), 1U);
    EXPECT_FALSE(system.bodies[0].dynamic);
    EXPECT_EQ(system.shapes[static_cast<std::size_t>(system.bodies[0].shape)].kind, fo4::nif::HknpShapeKind::compressed_mesh);
  }
  {
    auto g = make_tetra();
    ImportOptions conflict;
    conflict.box_collision = true;
    conflict.hull_collision = true;
    EXPECT_THROW(static_cast<void>(import_glb(g, conflict)), std::invalid_argument);

    ImportOptions mass_without_collision;
    mass_without_collision.body_mass = 2.0f;
    EXPECT_THROW(static_cast<void>(import_glb(g, mass_without_collision)), std::invalid_argument);

    ImportOptions dynamic_mesh;
    dynamic_mesh.mesh_collision = true;
    dynamic_mesh.body_mass = 2.0f;
    EXPECT_THROW(static_cast<void>(import_glb(g, dynamic_mesh)), std::invalid_argument);
  }
}

TEST(GltfImport, SkinnedCollisionUsesSkeletonSkinToModelTransformsAndPreservesSharedVerticesWithoutNormals) {
  const Transform bone_a{{0.0f, 140.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 1.0f};
  const auto skeleton = nif_build::build_nif(
      {"Root", "Bone_A"},
      {nif_build::named_node_block("NiNode", 0, Transform{}, {1}),
       nif_build::named_node_block("NiNode", 1, bone_a, {})},
      {0});

  auto make_skinned_tetra = [] {
    auto g = empty_gltf();
    const auto positions = add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f});
    const auto joints = add_accessor(g, gltf_import_test::k_u8, 4, "VEC4",
                                     gltf_import_test::u8_bytes(std::vector<std::uint8_t>(16, 0)));
    const auto weights = add_accessor(g, k_float, 4, "VEC4",
                                      gltf_import_test::float_bytes({1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f,
                                                                     1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f}));
    const auto indices = add_indices(g, {0, 2, 1, 0, 1, 3, 1, 2, 3, 0, 3, 2});
    const auto mesh = add_mesh(
        g, "SkinnedTetra",
        {{{"attributes", {{"POSITION", positions}, {"JOINTS_0", joints}, {"WEIGHTS_0", weights}}},
          {"indices", indices}}});
    const auto joint_a = add_node(g, {{"name", "Bone_A"}});
    add_node(g, {{"name", "SkinnedTetra"}, {"translation", {10.0, 0.0, 0.0}}, {"mesh", mesh}, {"skin", 0}});
    g.json["skins"] = nlohmann::json::array({{{"joints", {joint_a}}}});
    return g;
  };

  const float scale = fo4::nif::k_hknp_game_units_per_metre;
  const std::array<float, 3> expected_low{0.0f, 70.0f, 0.0f};
  const std::array<float, 3> expected_high{70.0f, 140.0f, 70.0f};

  {
    auto g = make_skinned_tetra();
    ImportOptions options;
    options.skeleton = skeleton;
    options.mesh_collision = true;
    const auto nif = read_nif(import_glb(g, options));
    EXPECT_EQ(only_shape(nif).verts.size(), 36U);
    const auto blobs = fo4::nif::read_collision_blobs(nif);
    ASSERT_EQ(blobs.size(), 1U);
    const auto system = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blobs[0].bytes));
    ASSERT_EQ(system.bodies.size(), 1U);
    const auto& shape = system.shapes[static_cast<std::size_t>(system.bodies[0].shape)];
    EXPECT_EQ(shape.kind, fo4::nif::HknpShapeKind::compressed_mesh);
    ASSERT_EQ(shape.mesh_vertices.size(), 4U);
    EXPECT_EQ(shape.mesh_triangles.size(), 4U);
    for (std::size_t k = 0; k < 3; ++k) {
      float vmin = shape.mesh_vertices[0][k];
      float vmax = shape.mesh_vertices[0][k];
      for (const auto& v : shape.mesh_vertices) {
        vmin = std::min(vmin, v[k]);
        vmax = std::max(vmax, v[k]);
      }
      EXPECT_NEAR(vmin * scale, expected_low[k], 1.0f) << "axis " << k;
      EXPECT_NEAR(vmax * scale, expected_high[k], 1.0f) << "axis " << k;
    }
  }
  {
    auto g = make_skinned_tetra();
    ImportOptions options;
    options.skeleton = skeleton;
    options.box_collision = true;
    const auto nif = read_nif(import_glb(g, options));
    const auto blobs = fo4::nif::read_collision_blobs(nif);
    ASSERT_EQ(blobs.size(), 1U);
    const auto system = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blobs[0].bytes));
    ASSERT_EQ(system.bodies.size(), 1U);
    const auto& shape = system.shapes[static_cast<std::size_t>(system.bodies[0].shape)];
    EXPECT_EQ(shape.kind, fo4::nif::HknpShapeKind::convex);
    ASSERT_FALSE(shape.vertices.empty());
    for (std::size_t k = 0; k < 3; ++k) {
      float vmin = shape.vertices[0][k];
      float vmax = shape.vertices[0][k];
      for (const auto& v : shape.vertices) {
        vmin = std::min(vmin, v[k]);
        vmax = std::max(vmax, v[k]);
      }
      EXPECT_NEAR((vmin - shape.convex_radius) * scale, expected_low[k], 1.0f) << "axis " << k;
      EXPECT_NEAR((vmax + shape.convex_radius) * scale, expected_high[k], 1.0f) << "axis " << k;
    }
  }
}

TEST(GltfImport, NoNormalMeshAndHullCollisionPreserveSharedVertices) {
  auto make_tetra = [] {
    auto g = empty_gltf();
    const auto positions = add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f});
    const auto indices = add_indices(g, {0, 2, 1, 0, 1, 3, 1, 2, 3, 0, 3, 2});
    const auto mesh = add_mesh(g, "NoNormals", {{{"attributes", {{"POSITION", positions}}}, {"indices", indices}}});
    add_node(g, {{"name", "NoNormals"}, {"mesh", mesh}});
    return g;
  };

  {
    auto g = make_tetra();
    ImportOptions options;
    options.mesh_collision = true;
    const auto nif = read_nif(import_glb(g, options));
    EXPECT_EQ(only_shape(nif).verts.size(), 36U);
    const auto blobs = fo4::nif::read_collision_blobs(nif);
    ASSERT_EQ(blobs.size(), 1U);
    const auto system = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blobs[0].bytes));
    ASSERT_EQ(system.bodies.size(), 1U);
    const auto& shape = system.shapes[static_cast<std::size_t>(system.bodies[0].shape)];
    EXPECT_EQ(shape.kind, fo4::nif::HknpShapeKind::compressed_mesh);
    EXPECT_EQ(shape.mesh_vertices.size(), 4U);
    EXPECT_EQ(shape.mesh_triangles.size(), 4U);
  }
  {
    auto g = make_tetra();
    ImportOptions options;
    options.hull_collision = true;
    const auto nif = read_nif(import_glb(g, options));
    EXPECT_EQ(only_shape(nif).verts.size(), 36U);
    const auto blobs = fo4::nif::read_collision_blobs(nif);
    ASSERT_EQ(blobs.size(), 1U);
    const auto system = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blobs[0].bytes));
    ASSERT_EQ(system.bodies.size(), 1U);
    const auto& shape = system.shapes[static_cast<std::size_t>(system.bodies[0].shape)];
    EXPECT_EQ(shape.kind, fo4::nif::HknpShapeKind::convex);
    EXPECT_EQ(shape.vertices.size(), 4U);
  }
}

TEST(GltfImport, MixedExporterRootAndIndependentGltfRootIsRefused) {
  const float m = k_metres;
  auto g = empty_gltf();
  const auto mesh = add_mesh(g, "UnderExporter",
                             {{{"attributes", {{"POSITION", add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f})}}},
                               {"indices", add_indices(g, {0, 1, 2})}}});
  const auto body = add_node(g, {{"name", "Body"}, {"mesh", mesh}});
  const auto scene = add_node(g, {{"name", "Scene Root"}, {"children", {body}}});
  const auto nif_root = add_node(g, {{"name", "nif_units_to_metres_z_up_to_y_up"},
                                    {"matrix", {m, 0.0, 0.0, 0.0, 0.0, 0.0, -m, 0.0, 0.0, m, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0}},
                                    {"children", {scene}}});
  const auto extra_mesh = add_mesh(g, "Solo",
                                 {{{"attributes", {{"POSITION", add_positions(g, {0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f})}}},
                                   {"indices", add_indices(g, {0, 1, 2})}}});
  const auto solo = add_node(g, {{"name", "Solo"}, {"mesh", extra_mesh}});
  g.json["scenes"] = nlohmann::json::array({{{"nodes", {nif_root, solo}}}});
  g.json["scene"] = 0;
  try {
    static_cast<void>(import_glb(g));
    FAIL() << "expected a refusal for mixed scene roots";
  } catch (const std::runtime_error& error) {
    EXPECT_NE(std::string(error.what()).find("mixes an exporter NIF-units root"), std::string::npos) << error.what();
  }
}

TEST(GltfImport, ExporterNifUnitsRootIsReadRawSoRoundTripPositionsAreUnchanged) {
  const float m = k_metres;
  auto g = empty_gltf();
  const auto mesh = add_mesh(g, "Raw", {{{"attributes", {{"POSITION", add_positions(g, {0.0f, 0.0f, 7.0f, 1.0f, 0.0f, 0.0f, 0.0f, 2.0f, 0.0f})}}}, {"indices", add_indices(g, {0, 1, 2})}}});
  const auto body = add_node(g, {{"name", "Body"}, {"mesh", mesh}});
  const auto scene = add_node(g, {{"name", "Scene Root"}, {"children", {body}}});
  add_node(g, {{"name", "nif_units_to_metres_z_up_to_y_up"},
               {"matrix", {m, 0.0, 0.0, 0.0, 0.0, 0.0, -m, 0.0, 0.0, m, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0}},
               {"children", {scene}}});

  const auto nif = read_nif(import_glb(g));
  EXPECT_EQ(only_shape(nif).verts, (std::vector<float>{0.0f, 0.0f, 7.0f, 1.0f, 0.0f, 0.0f, 0.0f, 2.0f, 0.0f}));
  EXPECT_EQ(node_named(nif, "Body").local.s, 1.0f);
}

TEST(GltfImport, NonUniformScaleIsRefusedByName) {
  auto g = empty_gltf();
  const auto mesh = add_mesh(g, "Stretched", {{{"attributes", {{"POSITION", add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f})}}}, {"indices", add_indices(g, {0, 1, 2})}}});
  add_node(g, {{"name", "Stretched"}, {"scale", {1.0, 2.0, 1.0}}, {"mesh", mesh}});
  try {
    static_cast<void>(import_glb(g));
    FAIL() << "expected a refusal for a non-uniform scale";
  } catch (const std::runtime_error& error) {
    EXPECT_NE(std::string(error.what()).find("non-uniform scale"), std::string::npos) << error.what();
  }
}

TEST(GltfImport, MirroredNodeIsRefusedByName) {
  auto g = empty_gltf();
  const auto mesh = add_mesh(g, "Mirror", {{{"attributes", {{"POSITION", add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f})}}}, {"indices", add_indices(g, {0, 1, 2})}}});
  add_node(g, {{"name", "Mirror"}, {"scale", {-1.0, 1.0, 1.0}}, {"mesh", mesh}});
  try {
    static_cast<void>(import_glb(g));
    FAIL() << "expected a refusal for a mirrored node";
  } catch (const std::runtime_error& error) {
    EXPECT_NE(std::string(error.what()).find("mirrored"), std::string::npos) << error.what();
  }
}

TEST(GltfImport, FileWithNoMeshesIsRefused) {
  auto g = empty_gltf();
  add_node(g, {{"name", "Empty"}});
  EXPECT_THROW(static_cast<void>(import_glb(g)), std::runtime_error);
}

TEST(GltfImport, GltfJsonWithADataUriBufferImportsLikeTheGlb) {
  auto g = empty_gltf();
  const auto mesh = add_mesh(g, "Json", {{{"attributes", {{"POSITION", add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f})}}}, {"indices", add_indices(g, {0, 1, 2})}}});
  add_node(g, {{"name", "Json"}, {"mesh", mesh}});
  const auto text = gltf_import_test::to_gltf_text(g);

  const auto from_text = read_nif(import_gltf(gltf_import_test::bytes_of(text), {}));
  EXPECT_EQ(only_shape(from_text).tris, (std::vector<std::uint16_t>{0, 1, 2}));
}

TEST(GltfImport, ExternalBufferWithoutALoaderIsRefusedByName) {
  auto g = empty_gltf();
  const auto mesh = add_mesh(g, "External", {{{"attributes", {{"POSITION", add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f})}}}, {"indices", add_indices(g, {0, 1, 2})}}});
  add_node(g, {{"name", "External"}, {"mesh", mesh}});
  g.json["buffers"] = nlohmann::json::array({{{"byteLength", g.bin.size()}, {"uri", "scene.bin"}}});
  const auto text = g.json.dump();
  try {
    static_cast<void>(import_gltf(gltf_import_test::bytes_of(text), {}));
    FAIL() << "expected a refusal for an external buffer";
  } catch (const std::runtime_error& error) {
    EXPECT_NE(std::string(error.what()).find("external file"), std::string::npos) << error.what();
  }
}

TEST(GltfImport, ExternalBufferIsReadThroughTheLoader) {
  auto g = empty_gltf();
  const auto mesh = add_mesh(g, "Loaded", {{{"attributes", {{"POSITION", add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f})}}}, {"indices", add_indices(g, {0, 1, 2})}}});
  add_node(g, {{"name", "Loaded"}, {"mesh", mesh}});
  const auto bin = g.bin;
  g.json["buffers"] = nlohmann::json::array({{{"byteLength", bin.size()}, {"uri", "my%20scene.bin"}}});
  std::string requested;
  const fo4::nif::GltfUriLoader loader = [&](std::string_view uri) {
    requested = std::string(uri);
    return bin;
  };

  const auto nif = read_nif(import_gltf(gltf_import_test::bytes_of(g.json.dump()), {}, loader));
  EXPECT_EQ(requested, "my scene.bin");
  EXPECT_EQ(only_shape(nif).tris, (std::vector<std::uint16_t>{0, 1, 2}));
}

TEST(GltfImport, AccessorCountPastItsBufferIsRefusedBeforeReading) {
  auto g = empty_gltf();
  const auto positions = add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f});
  g.json["accessors"][positions]["count"] = 1000000;
  const auto mesh = add_mesh(g, "Corrupt", {{{"attributes", {{"POSITION", positions}}}, {"indices", add_indices(g, {0, 1, 2})}}});
  add_node(g, {{"name", "Corrupt"}, {"mesh", mesh}});
  try {
    static_cast<void>(import_glb(g));
    FAIL() << "expected a refusal for an accessor past its buffer";
  } catch (const std::runtime_error& error) {
    EXPECT_NE(std::string(error.what()).find("runs past the end of its buffer"), std::string::npos) << error.what();
  }
}

TEST(GltfImport, SecondVertexColourSetIsRefusedByName) {
  auto g = empty_gltf();
  const auto positions = add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f});
  const auto mesh = add_mesh(g, "Paint", {{{"attributes", {{"POSITION", positions}, {"COLOR_1", positions}}}, {"indices", add_indices(g, {0, 1, 2})}}});
  add_node(g, {{"name", "Paint"}, {"mesh", mesh}});
  try {
    static_cast<void>(import_glb(g));
    FAIL() << "expected a refusal for a second colour set";
  } catch (const std::runtime_error& error) {
    EXPECT_NE(std::string(error.what()).find("second vertex colour set"), std::string::npos) << error.what();
  }
}

TEST(GltfImport, BufferUriThatClimbsOutOfTheFolderIsRefusedBeforeTheLoaderRuns) {
  for (const std::string uri : {"../outside.bin", "%2E%2E%2Foutside.bin", "..%5Coutside.bin", "sub/../../outside.bin"}) {
    auto g = empty_gltf();
    const auto mesh = add_mesh(g, "External", {{{"attributes", {{"POSITION", add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f})}}}, {"indices", add_indices(g, {0, 1, 2})}}});
    add_node(g, {{"name", "External"}, {"mesh", mesh}});
    g.json["buffers"] = nlohmann::json::array({{{"byteLength", g.bin.size()}, {"uri", uri}}});
    bool requested = false;
    const fo4::nif::GltfUriLoader loader = [&](std::string_view) {
      requested = true;
      return g.bin;
    };
    try {
      static_cast<void>(import_gltf(gltf_import_test::bytes_of(g.json.dump()), {}, loader));
      FAIL() << uri << " was imported";
    } catch (const std::runtime_error& error) {
      EXPECT_NE(std::string(error.what()).find("climbs out of its folder"), std::string::npos) << error.what();
    }
    EXPECT_FALSE(requested) << uri;
  }
}

TEST(GltfImport, NonFiniteVertexAttributesAreRefusedBeforeConversion) {
  constexpr float nan = std::numeric_limits<float>::quiet_NaN();
  constexpr float inf = std::numeric_limits<float>::infinity();
  struct Case {
    std::string key;
    std::string type;
    std::vector<float> values;
  };
  const std::vector<Case> cases{
      {"POSITION", "VEC3", {nan, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f}},
      {"NORMAL", "VEC3", {0.0f, 0.0f, 1.0f, nan, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f}},
      {"TEXCOORD_0", "VEC2", {0.0f, 0.0f, 1.0f, inf, 0.0f, 1.0f}},
      {"TANGENT", "VEC4", {1.0f, 0.0f, 0.0f, 1.0f, 0.0f, nan, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f}},
      {"TANGENT", "VEC4", {1.0f, 0.0f, 0.0f, 1.0f, 3.0e38f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f}},
      {"COLOR_0", "VEC4", {1.0f, 1.0f, 1.0f, 1.0f, 0.0f, inf, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f}},
  };
  for (const auto& c : cases) {
    auto g = empty_gltf();
    nlohmann::json attributes{{"POSITION", add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f})},
                              {"NORMAL", add_accessor(g, k_float, 3, "VEC3", gltf_import_test::float_bytes({0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f}))}};
    attributes[c.key] = add_accessor(g, k_float, 3, c.type.c_str(), gltf_import_test::float_bytes(c.values));
    const auto mesh = add_mesh(g, "Bad", {{{"attributes", attributes}, {"indices", add_indices(g, {0, 1, 2})}}});
    add_node(g, {{"name", "Bad"}, {"mesh", mesh}});
    try {
      static_cast<void>(import_glb(g));
      FAIL() << c.key << " with a non-finite value was imported";
    } catch (const std::runtime_error& error) {
      EXPECT_NE(std::string(error.what()).find("non-finite"), std::string::npos) << c.key << ": " << error.what();
    }
  }
}

TEST(GltfImport, MissingNormalsAreFlatPerFaceWithSharedVerticesSplit) {
  auto g = empty_gltf();
  const auto positions = add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f});
  const auto mesh = add_mesh(g, "Crease", {{{"attributes", {{"POSITION", positions}}}, {"indices", add_indices(g, {0, 1, 2, 0, 2, 3})}}});
  add_node(g, {{"name", "Crease"}, {"mesh", mesh}});

  const auto shape = only_shape(read_nif(import_glb(g)));
  EXPECT_EQ(shape.tris, (std::vector<std::uint16_t>{0, 1, 2, 3, 4, 5}));
  ASSERT_EQ(shape.verts.size(), 18U);
  ASSERT_EQ(shape.normals.size(), 18U);
  for (std::size_t v = 0; v < 6; ++v) {
    const std::array<float, 3> expected = v < 3 ? std::array<float, 3>{0.0f, -1.0f, 0.0f} : std::array<float, 3>{1.0f, 0.0f, 0.0f};
    for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(shape.normals[3 * v + k], expected[k], 0.01f) << "vertex " << v << " axis " << k;
  }
}

TEST(GltfImport, SuppliedTangentsAreIgnoredWhenNormalsAreMissing) {
  const auto import_with = [](bool with_tangent) {
    auto g = empty_gltf();
    nlohmann::json attributes{{"POSITION", add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f})}};
    if (with_tangent) {
      attributes["TANGENT"] = add_accessor(g, k_float, 3, "VEC4", gltf_import_test::float_bytes({0.0f, 1.0f, 0.0f, -1.0f, 0.0f, 1.0f, 0.0f, -1.0f, 0.0f, 1.0f, 0.0f, -1.0f}));
    }
    const auto mesh = add_mesh(g, "Tangent", {{{"attributes", attributes}, {"indices", add_indices(g, {0, 1, 2})}}});
    add_node(g, {{"name", "Tangent"}, {"mesh", mesh}});
    return only_shape(read_nif(import_glb(g)));
  };
  const auto plain = import_with(false);
  const auto supplied = import_with(true);
  ASSERT_EQ(plain.tangents.size(), 9U);
  EXPECT_EQ(supplied.tangents, plain.tangents);
  EXPECT_EQ(supplied.bitangents, plain.bitangents);
}

TEST(GltfImport, NodeChainPastTheDepthCapIsRefusedInsteadOfOverflowingTheStack) {
  constexpr std::size_t cap = 256;
  for (const std::size_t depth : {cap, cap + 1}) {
    auto g = empty_gltf();
    const auto mesh = add_mesh(g, "Leaf", {{{"attributes", {{"POSITION", add_positions(g, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f})}}}, {"indices", add_indices(g, {0, 1, 2})}}});
    auto link = add_node(g, {{"name", "Leaf"}, {"mesh", mesh}});
    for (std::size_t level = 1; level < depth; ++level) {
      link = add_node(g, {{"name", "Link" + std::to_string(level)}, {"children", {link}}});
    }
    if (depth == cap) {
      EXPECT_EQ(only_shape(read_nif(import_glb(g))).tris, (std::vector<std::uint16_t>{0, 1, 2}));
      continue;
    }
    try {
      static_cast<void>(import_glb(g));
      FAIL() << "expected a refusal for a node chain of " << depth << " levels";
    } catch (const std::runtime_error& error) {
      EXPECT_NE(std::string(error.what()).find("deeper than 256 levels"), std::string::npos) << error.what();
    }
  }
}

}  // namespace test_nif_gltf_import_suite

namespace test_nif_nodes_suite {

using fo4::nif::Shape;
using fo4::nif::Transform;
using namespace nif_build;

TEST(NifNodes, ExposesTheNodeTreeWithParentsChildrenAndLocalTransforms) {
  const Transform root{{1.0f, 2.0f, 3.0f}, {0.0f, -1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 2.0f};
  const Transform child{{4.0f, 5.0f, 6.0f}, {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 3.0f};
  const auto nif = fo4::nif::read_nif(build_nif(
      {"root", "child"},
      {named_node_block("BSFadeNode", 0, root, {1, 3}, root_trailer()),
       named_node_block("NiNode", 1, child, {2}), triangle_block("BSTriShape", Transform{}),
       named_node_block("BSValueNode", -1, Transform{}, {})},
      {0}));

  const auto& nodes = nif.nodes();
  ASSERT_EQ(nodes.size(), 3U);

  EXPECT_EQ(nodes[0].block, 0U);
  EXPECT_EQ(nodes[0].type, "BSFadeNode");
  EXPECT_EQ(nodes[0].name, "root");
  EXPECT_EQ(nodes[0].parent, -1);
  EXPECT_EQ(nodes[0].children, (std::vector<std::uint32_t>{1, 3}));
  expect_floats({nodes[0].local.t[0], nodes[0].local.t[1], nodes[0].local.t[2]}, {1.0f, 2.0f, 3.0f});
  EXPECT_FLOAT_EQ(nodes[0].local.s, 2.0f);
  EXPECT_EQ(nodes[0].local.r[1], -1.0f);

  EXPECT_EQ(nodes[1].block, 1U);
  EXPECT_EQ(nodes[1].type, "NiNode");
  EXPECT_EQ(nodes[1].name, "child");
  EXPECT_EQ(nodes[1].parent, 0);
  EXPECT_EQ(nodes[1].children, (std::vector<std::uint32_t>{2}));
  expect_floats({nodes[1].local.t[0], nodes[1].local.t[1], nodes[1].local.t[2]}, {4.0f, 5.0f, 6.0f});
  EXPECT_FLOAT_EQ(nodes[1].local.s, 3.0f);

  EXPECT_EQ(nodes[2].block, 3U);
  EXPECT_EQ(nodes[2].type, "BSValueNode");
  EXPECT_EQ(nodes[2].name, "");
  EXPECT_EQ(nodes[2].parent, 0);
  EXPECT_TRUE(nodes[2].children.empty());

  EXPECT_EQ(nif.node_for_block(0), 0);
  EXPECT_EQ(nif.node_for_block(1), 1);
  EXPECT_EQ(nif.node_for_block(2), -1);
  EXPECT_EQ(nif.node_for_block(3), 2);
  EXPECT_EQ(nif.node_for_block(4), -1);

  EXPECT_EQ(fo4::nif::shape_parent_node(nif, 2), 1);
  EXPECT_EQ(fo4::nif::shape_parent_node(nif, 1), 0);
  EXPECT_EQ(fo4::nif::shape_parent_node(nif, 0), -1);
}

TEST(NifNodes, DoesNotTreatFurnitureMarkerNodesAsSceneNodes) {
  Writer w;
  w.u32(1);
  w.f32(1.0f);
  w.f32(2.0f);
  w.f32(3.0f);
  w.u32(0);
  const Block markers{"BSFurnitureMarkerNode", w.bytes()};
  const auto nif =
      fo4::nif::read_nif(build_nif({"root"}, {node_block("NiNode", Transform{}, {1}), markers}, {0}));
  ASSERT_EQ(nif.nodes().size(), 1U);
  EXPECT_EQ(nif.nodes()[0].children, (std::vector<std::uint32_t>{1}));
  EXPECT_EQ(nif.parent(1), 0);
  EXPECT_EQ(nif.node_for_block(1), -1);
}

TEST(NifGeometry, WarnsOnABadShaderBlockAndKeepsTheGeometry) {
  const auto nif = fo4::nif::read_nif(build_nif(
      {"shape"},
      {shape_with_refs("BSTriShape", 0, Transform{}, k_full, 16, -1, 1, -1, triangle_vertices(), {0, 1, 2}),
       lighting_shader_block(-1, 99)},
      {0}));
  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), 1U);
  const auto& shape = shapes[0];
  EXPECT_TRUE(shape.material.empty());
  EXPECT_TRUE(shape.textures.empty());
  EXPECT_NE(shape.warning.find("texture set reference is out of range"), std::string::npos) << shape.warning;
  expect_floats(shape.verts, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f});
  EXPECT_EQ(shape.tris, (std::vector<std::uint16_t>{0, 1, 2}));
  EXPECT_EQ(shape.shader_ref, 1);
}

TEST(NifGeometry, ReadsAMaterialThroughAHealthyShaderBlock) {
  const auto nif = fo4::nif::read_nif(build_nif(
      {"shape", "materials\\body.bgsm"},
      {shape_with_refs("BSTriShape", 0, Transform{}, k_full, 16, -1, 1, -1, triangle_vertices(), {0, 1, 2}),
       lighting_shader_block(1, -1)},
      {0}));
  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), 1U);
  EXPECT_EQ(shapes[0].material, "materials\\body.bgsm");
  EXPECT_TRUE(shapes[0].warning.empty());
}

TEST(NifSkin, RejectsBoneDataWhoseCountDisagreesWithTheSkin) {
  const auto nif = fo4::nif::read_nif(build_nif(
      {"shape"},
      {shape_with_refs("BSTriShape", 0, Transform{}, k_has_skin, 20, 1, -1, -1, skinned_vertices(2), {}),
       skin_instance_block(2, {3, 3}), bone_data_block(1), named_node_block("NiNode", -1, Transform{}, {})},
      {0}));
  expect_parse_error([&] { fo4::nif::read_shapes(nif); }, "bone data holds 1 transforms for a skin with 2 bones");
}

TEST(NifSkin, RejectsABoneIndexOfAVertexPastTheEndOfTheSkin) {
  const auto nif = fo4::nif::read_nif(build_nif(
      {"shape"},
      {shape_with_refs("BSTriShape", 0, Transform{}, k_has_skin, 20, 1, -1, -1, skinned_vertices(2), {}),
       skin_instance_block(2, {3, 3, 3, 3}), bone_data_block(4), named_node_block("NiNode", -1, Transform{}, {})},
      {0}));
  expect_parse_error([&] { fo4::nif::read_shapes(nif); },
                     "bone index is past the end of the skin's bone list");
}

TEST(NifSkin, ReadsABoneListTheVertexIndicesStayInside) {
  const auto nif = fo4::nif::read_nif(build_nif(
      {"shape"},
      {shape_with_refs("BSTriShape", 0, Transform{}, k_has_skin, 20, 1, -1, -1, skinned_vertices(2), {}),
       skin_instance_block(2, {3, 3, 3, 3, 3}), bone_data_block(5),
       named_node_block("NiNode", -1, Transform{}, {})},
      {0}));
  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), 1U);
  EXPECT_EQ(shapes[0].bones.size(), 5U);
  EXPECT_EQ(shapes[0].bone_indices, (std::vector<std::uint8_t>{1, 2, 3, 4, 1, 2, 3, 4}));
  EXPECT_TRUE(shapes[0].warning.empty());
}
TEST(NifNodes, RejectsANodeThatIsItsOwnChild) {
  const auto bytes = build_nif({"node"}, {node_block("NiNode", Transform{}, {0}, root_trailer())}, {0});
  expect_parse_error([&] { fo4::nif::read_nif(bytes); }, "node parent chain contains a cycle");
}

TEST(NifNodes, RejectsTwoNodesThatParentEachOther) {
  const auto bytes = build_nif(
      {"node"}, {node_block("NiNode", Transform{}, {1}, root_trailer()), node_block("NiNode", Transform{}, {0})}, {0});
  expect_parse_error([&] { fo4::nif::read_nif(bytes); }, "node parent chain contains a cycle");
}

TEST(NifNodes, ReadsAVeryDeepAcyclicChain) {
  constexpr std::int32_t depth = 10000;
  std::vector<Block> blocks;
  blocks.reserve(depth);
  for (std::int32_t i = 0; i < depth; ++i) {
    const std::vector<std::int32_t> children = i + 1 < depth ? std::vector<std::int32_t>{i + 1} : std::vector<std::int32_t>{};
    blocks.push_back(node_block("NiNode", Transform{}, children, i == 0 ? root_trailer() : std::vector<std::byte>{}));
  }
  const auto nif = fo4::nif::read_nif(build_nif({"node"}, blocks, {0}));
  ASSERT_EQ(nif.nodes().size(), static_cast<std::size_t>(depth));
  EXPECT_EQ(nif.nodes().back().parent, depth - 2);
}

TEST(NifSkin, DropsTheWeightsOfASkinThatListsNoBones) {
  const auto nif = fo4::nif::read_nif(build_nif(
      {"shape"},
      {shape_with_refs("BSTriShape", 0, Transform{}, k_has_skin, 20, 1, -1, -1, skinned_vertices(2), {}),
       skin_instance_block(2, {}), bone_data_block(0)},
      {0}));
  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), 1U);
  EXPECT_TRUE(shapes[0].bones.empty());
  EXPECT_TRUE(shapes[0].weights.empty());
  EXPECT_TRUE(shapes[0].bone_indices.empty());
  EXPECT_NE(shapes[0].warning.find("lists no bones"), std::string::npos);
}

namespace {

std::vector<std::byte> value_trailer(std::uint32_t value, std::uint8_t flags) {
  Writer w;
  w.u32(value);
  w.u8(flags);
  return w.bytes();
}

}  // namespace

TEST(NifNodes, ReadsTheValueOfABSValueNodeFromItsFiveByteTrailer) {
  const auto nif = fo4::nif::read_nif(
      build_nif({"node"}, {named_node_block("BSValueNode", 0, Transform{}, {}, value_trailer(0x01020304, 1))}, {0}));
  ASSERT_EQ(nif.nodes().size(), 1U);
  ASSERT_TRUE(nif.nodes()[0].value.has_value());
  EXPECT_EQ(*nif.nodes()[0].value, 0x01020304);
}

TEST(NifNodes, KeepsAZeroValueAsPresent) {
  const auto nif = fo4::nif::read_nif(
      build_nif({"node"}, {named_node_block("BSValueNode", 0, Transform{}, {}, value_trailer(0, 0))}, {0}));
  ASSERT_EQ(nif.nodes().size(), 1U);
  ASSERT_TRUE(nif.nodes()[0].value.has_value());
  EXPECT_EQ(*nif.nodes()[0].value, 0);
}

TEST(NifNodes, NeverGivesANiNodeAValueEvenWithTheSameTrailingBytes) {
  const auto nif = fo4::nif::read_nif(
      build_nif({"node"}, {named_node_block("NiNode", 0, Transform{}, {}, value_trailer(817, 1))}, {0}));
  ASSERT_EQ(nif.nodes().size(), 1U);
  EXPECT_FALSE(nif.nodes()[0].value.has_value());
}

TEST(NifNodes, ReadsABSValueNodeWithNoTrailerAsHavingNoValue) {
  const auto nif = fo4::nif::read_nif(build_nif({"node"}, {named_node_block("BSValueNode", 0, Transform{}, {})}, {0}));
  ASSERT_EQ(nif.nodes().size(), 1U);
  EXPECT_FALSE(nif.nodes()[0].value.has_value());
}

TEST(NifNodes, ReadsAValueFromFourBytesAndNoneFromThree) {
  Writer four;
  four.u32(7);
  const auto with_value = fo4::nif::read_nif(
      build_nif({"node"}, {named_node_block("BSValueNode", 0, Transform{}, {}, four.bytes())}, {0}));
  ASSERT_EQ(with_value.nodes().size(), 1U);
  EXPECT_EQ(with_value.nodes()[0].value, 7);

  const auto without_value = fo4::nif::read_nif(
      build_nif({"node"}, {named_node_block("BSValueNode", 0, Transform{}, {}, std::vector<std::byte>(3))}, {0}));
  ASSERT_EQ(without_value.nodes().size(), 1U);
  EXPECT_FALSE(without_value.nodes()[0].value.has_value());
}

}  // namespace test_nif_nodes_suite
