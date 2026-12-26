#include "c_api_test_common.hpp"
#include "fo4/c_api_nif.h"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/nif/nif.hpp"
#include "nif_build.hpp"

namespace test_c_api_nif_collision_ops {
namespace {

using nif_build::Block;
using nif_build::Writer;

constexpr std::uint32_t k_box_crc = 0x064003D4U;

std::vector<std::byte> box_packfile() {
  return fo4::nif::write_hknp_packfile(fo4::nif::author_hknp_static_body(
      fo4::nif::make_hknp_box({0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, k_box_crc), {}));
}

Block named_node(std::int32_t name, std::int32_t collision, const std::vector<std::int32_t>& extras,
                 const std::vector<std::int32_t>& children, const fo4::nif::Transform& xf = {}) {
  Writer w;
  w.i32(name);
  w.u32(static_cast<std::uint32_t>(extras.size()));
  for (const auto extra : extras) w.i32(extra);
  w.i32(-1);
  w.u32(0);
  w.transform(xf);
  w.i32(collision);
  w.u32(static_cast<std::uint32_t>(children.size()));
  for (const auto child : children) w.i32(child);
  return Block{"NiNode", w.bytes()};
}

Block object_block(std::int32_t target, std::int32_t data, std::uint32_t body) {
  Writer w;
  w.i32(target);
  w.u16(0x80);
  w.i32(data);
  w.u32(body);
  return Block{"bhkNPCollisionObject", w.bytes()};
}

Block system_block(const std::vector<std::byte>& packfile) {
  Writer w;
  w.u32(static_cast<std::uint32_t>(packfile.size()));
  w.append(packfile);
  return Block{"bhkPhysicsSystem", w.bytes()};
}

Block bsx_block(std::uint32_t flags) {
  Writer w;
  w.i32(-1);
  w.u32(flags);
  return Block{"BSXFlags", w.bytes()};
}

Block tetrahedron_block() {
  Writer w;
  const float positions[12] = {0.0f, 0.0f, 0.0f, 70.0f, 0.0f, 0.0f, 0.0f, 70.0f, 0.0f, 0.0f, 0.0f, 70.0f};
  for (std::size_t i = 0; i < 12; ++i) {
    w.f32(positions[i]);
    if (i % 3 == 2) w.u32(0);
  }
  return nif_build::shape_block("BSTriShape", 0, fo4::nif::Transform{}, nif_build::k_full, 16, w.bytes(),
                                {0, 2, 1, 0, 1, 3, 0, 3, 2, 1, 2, 3});
}

std::vector<std::byte> collision_file() {
  return nif_build::build_nif({"root", "col", "other", "tri"},
                              {named_node(0, -1, {6}, {1, 2, 5}), named_node(1, 3, {}, {}), named_node(2, -1, {}, {}),
                               object_block(1, 4, 0), system_block(box_packfile()),
                               nif_build::triangle_block("BSTriShape", fo4::nif::Transform{}), bsx_block(2)},
                              {0});
}

struct Handle {
  radicle_nif* nif{nullptr};
  explicit Handle(const std::vector<std::byte>& bytes) {
    EXPECT_EQ(radicle_nif_read(fo4::capi_test::as_u8(bytes), bytes.size(), &nif), RADICLE_STATUS_OK) << radicle_last_error();
  }
  Handle(const Handle&) = delete;
  Handle& operator=(const Handle&) = delete;
  ~Handle() { radicle_nif_destroy(nif); }
};

std::vector<std::byte> take_bytes(std::uint8_t* bytes, std::size_t size) {
  std::vector<std::byte> out(reinterpret_cast<const std::byte*>(bytes), reinterpret_cast<const std::byte*>(bytes) + size);
  radicle_free_bytes(bytes);
  return out;
}

std::vector<std::byte> generate(const std::vector<std::byte>& file, const char* node, const char* kind) {
  Handle handle(file);
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_nif_collision_generate(handle.nif, node, kind, 0.0f, &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  return take_bytes(bytes, size);
}

fo4::nif::HknpSystem only_system(const std::vector<std::byte>& file) {
  const auto blobs = fo4::nif::read_collision_blobs(fo4::nif::read_nif(file));
  EXPECT_EQ(blobs.size(), 1U);
  return fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blobs.at(0).bytes));
}

}  // namespace

TEST(CApiNifCollisionOps, RemoveStripsTheCollisionAndSetPutsItBack) {
  const auto original = collision_file();
  const Handle handle(original);
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_nif_collision_remove(handle.nif, "col", &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto stripped = take_bytes(bytes, size);
  EXPECT_TRUE(fo4::nif::read_collision_blobs(fo4::nif::read_nif(stripped)).empty());

  const auto pack = box_packfile();
  const Handle bare(stripped);
  ASSERT_EQ(radicle_nif_collision_set(bare.nif, "col", fo4::capi_test::as_u8(pack), pack.size(), 0, &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto rebuilt = fo4::nif::read_nif(take_bytes(bytes, size));
  EXPECT_EQ(fo4::nif::read_collision_blobs(rebuilt).size(), 1U);
}

TEST(CApiNifCollisionOps, MissingNodesAndBadArgumentsAreRefused) {
  const Handle handle(collision_file());
  const auto pack = box_packfile();
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  EXPECT_NE(radicle_nif_collision_remove(handle.nif, "nowhere", &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(bytes, nullptr);
  EXPECT_NE(radicle_nif_collision_set(handle.nif, "nowhere", fo4::capi_test::as_u8(pack), pack.size(), 0, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_nif_collision_set(handle.nif, "col", nullptr, 0, 0, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_remove(nullptr, "col", &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifCollisionOps, SettingCollisionOnAnUnflaggedNifRaisesTheHavokFlag) {
  Handle handle(nif_build::build_nif({"root"}, {named_node(0, -1, {}, {})}, {0}));
  const auto pack = box_packfile();
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_nif_collision_set(handle.nif, "root", fo4::capi_test::as_u8(pack), pack.size(), 0, &bytes, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_TRUE(fo4::nif::lint_collision(fo4::nif::read_nif(take_bytes(bytes, size))).empty());
}

TEST(CApiNifCollisionOps, GenerationSkipsHiddenAndEditorMarkerShapes) {
  const auto triangle = [](std::int32_t name, std::uint32_t av_flags) {
    return nif_build::shape_block("BSTriShape", name, fo4::nif::Transform{}, nif_build::k_full, 16,
                                  nif_build::triangle_vertices(), {0, 1, 2}, av_flags);
  };
  Handle handle(nif_build::build_nif({"root", "EditorMarker", "tri"},
                                     {named_node(0, -1, {}, {1, 2}), triangle(1, 0), triangle(2, 1)}, {0}));
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  EXPECT_NE(radicle_nif_collision_generate(handle.nif, "root", "box", 0.0f, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_NE(std::string(radicle_last_error()).find("no visible shape geometry"), std::string::npos)
      << radicle_last_error();
}

TEST(CApiNifCollisionOps, GenerationRefusesASkinnedShape) {
  Handle handle(nif_build::build_nif(
      {"root"},
      {named_node(0, -1, {}, {1}),
       nif_build::shape_with_refs("BSTriShape", 0, fo4::nif::Transform{}, nif_build::k_full, 16, 0, -1, -1,
                                  nif_build::triangle_vertices(), {0, 1, 2})},
      {0}));
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  EXPECT_NE(radicle_nif_collision_generate(handle.nif, "root", "box", 0.0f, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_NE(std::string(radicle_last_error()).find("skinned"), std::string::npos) << radicle_last_error();
}

TEST(CApiNifCollisionOps, ReplacingARagdollBodyIsRefused) {
  auto ragdoll = system_block(box_packfile());
  ragdoll.type = "bhkRagdollSystem";
  Handle handle(nif_build::build_nif({"root"}, {named_node(0, 1, {}, {}), object_block(0, 2, 0), ragdoll}, {0}));
  const auto pack = box_packfile();
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  EXPECT_NE(radicle_nif_collision_set(handle.nif, "root", fo4::capi_test::as_u8(pack), pack.size(), 0, &bytes, &size),
            RADICLE_STATUS_OK);
  EXPECT_NE(std::string(radicle_last_error()).find("ragdoll"), std::string::npos) << radicle_last_error();
  EXPECT_EQ(bytes, nullptr);
}

TEST(CApiNifCollisionOps, RemovingFromARagdollIsRefusedUntilItsLastOwner) {
  auto ragdoll = system_block(box_packfile());
  ragdoll.type = "bhkRagdollSystem";
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  Handle shared(nif_build::build_nif(
      {"root", "a", "b"},
      {named_node(0, -1, {}, {1, 2}), named_node(1, 3, {}, {}), named_node(2, 4, {}, {}), object_block(1, 5, 0),
       object_block(2, 5, 0), ragdoll},
      {0}));
  EXPECT_NE(radicle_nif_collision_remove(shared.nif, "a", &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_NE(std::string(radicle_last_error()).find("ragdoll"), std::string::npos) << radicle_last_error();
  EXPECT_EQ(bytes, nullptr);

  Handle last(nif_build::build_nif({"root"}, {named_node(0, 1, {}, {}), object_block(0, 2, 0), ragdoll}, {0}));
  ASSERT_EQ(radicle_nif_collision_remove(last.nif, "root", &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_TRUE(fo4::nif::read_collision_blobs(fo4::nif::read_nif(take_bytes(bytes, size))).empty());
}

TEST(CApiNifCollisionOps, GenerationSkipsShapesUnderAnEditorMarkerNode) {
  Handle handle(nif_build::build_nif(
      {"root", "EditorMarker"},
      {named_node(0, -1, {}, {1}), named_node(1, -1, {}, {2}), nif_build::triangle_block("BSTriShape", fo4::nif::Transform{})},
      {0}));
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  EXPECT_NE(radicle_nif_collision_generate(handle.nif, "root", "box", 0.0f, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_NE(std::string(radicle_last_error()).find("no visible shape geometry"), std::string::npos)
      << radicle_last_error();
}

TEST(CApiNifCollisionOps, GeneratesAHullAndAMeshAndReplacesWithoutOrphans) {
  const auto source = nif_build::build_nif({"root"}, {named_node(0, -1, {}, {1}), tetrahedron_block()}, {0});
  const auto mesh = generate(source, "root", "mesh");
  const auto mesh_system = only_system(mesh);
  const auto& mesh_shape = mesh_system.shapes.at(static_cast<std::size_t>(mesh_system.bodies.at(0).shape));
  EXPECT_EQ(mesh_shape.kind, fo4::nif::HknpShapeKind::compressed_mesh);
  EXPECT_FALSE(mesh_shape.mesh_triangles.empty());

  const auto hull = generate(mesh, "root", "hull");
  const auto hull_system = only_system(hull);
  const auto& hull_shape = hull_system.shapes.at(static_cast<std::size_t>(hull_system.bodies.at(0).shape));
  EXPECT_EQ(hull_shape.kind, fo4::nif::HknpShapeKind::convex);
  EXPECT_GE(hull_shape.vertices.size(), 4U);

  EXPECT_EQ(fo4::nif::read_nif(hull).blocks().size(), fo4::nif::read_nif(mesh).blocks().size());
  EXPECT_TRUE(fo4::nif::lint_collision(fo4::nif::read_nif(hull)).empty());
}

TEST(CApiNifCollisionOps, GeneratedBoxFollowsARotatedAndScaledParentInNodeSpace) {
  const fo4::nif::Transform mid{{10.0f, 20.0f, 30.0f}, {0.0f, -1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 2.0f};
  const auto source = nif_build::build_nif(
      {"root", "mid"}, {named_node(0, -1, {}, {1}), named_node(1, -1, {}, {2}, mid), tetrahedron_block()}, {0});
  const auto expect_center = [&source](const char* node, const std::array<float, 3>& game_units) {
    const auto system = only_system(generate(source, node, "box"));
    const auto& vertices = system.shapes.at(static_cast<std::size_t>(system.bodies.at(0).shape)).vertices;
    for (std::size_t axis = 0; axis < 3; ++axis) {
      float sum = 0.0f;
      for (const auto& vertex : vertices) sum += vertex[axis];
      EXPECT_NEAR(sum / static_cast<float>(vertices.size()),
                  game_units[axis] / fo4::nif::k_hknp_game_units_per_metre, 1e-3f)
          << node << " axis " << axis;
    }
  };
  expect_center("root", {-60.0f, 90.0f, 100.0f});
  expect_center("mid", {35.0f, 35.0f, 35.0f});
}

TEST(CApiNifCollisionOps, GeneratesABoxAroundTheMovedShapeAndRefusesWhatItCannotBuild) {
  const auto center_x = [](float shift) {
    fo4::nif::Transform xf{};
    xf.t[0] = shift;
    const auto file = nif_build::build_nif(
        {"root"}, {named_node(0, -1, {}, {1}), nif_build::triangle_block("BSTriShape", xf)}, {0});
    Handle handle(file);
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    EXPECT_EQ(radicle_nif_collision_generate(handle.nif, "root", "box", 0.0f, &bytes, &size), RADICLE_STATUS_OK)
        << radicle_last_error();
    const auto nif = fo4::nif::read_nif(take_bytes(bytes, size));
    const auto blobs = fo4::nif::read_collision_blobs(nif);
    EXPECT_EQ(blobs.size(), 1U);
    EXPECT_TRUE(fo4::nif::lint_collision(nif).empty());
    float sum = 0.0f;
    const auto system = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blobs.at(0).bytes));
    const auto& vertices = system.shapes.at(0).vertices;
    for (const auto& vertex : vertices) sum += vertex[0];
    return sum / static_cast<float>(vertices.size());
  };
  EXPECT_NEAR(center_x(700.0f) - center_x(0.0f), 700.0f / fo4::nif::k_hknp_game_units_per_metre, 1e-3f);

  Handle handle(collision_file());
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  EXPECT_NE(radicle_nif_collision_generate(handle.nif, "root", "sphere", 0.0f, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_NE(radicle_nif_collision_generate(handle.nif, "root", "mesh", 1.0f, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_NE(radicle_nif_collision_generate(handle.nif, "other", "box", 0.0f, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_nif_collision_generate(handle.nif, "root", nullptr, 0.0f, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bytes, nullptr);
}

TEST(CApiNifCollisionOps, ConnectPointEditsWithNoOpsReturnTheFileUnchanged) {
  const auto original = collision_file();
  const Handle handle(original);
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_nif_connect_points_apply_json(handle.nif, "[]", &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(take_bytes(bytes, size), original);
  EXPECT_NE(radicle_nif_connect_points_apply_json(handle.nif, "{not json", &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_nif_connect_points_apply_json(handle.nif, nullptr, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

}  // namespace test_c_api_nif_collision_ops
