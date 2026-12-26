#include "c_api_test_common.hpp"
#include "fo4/c_api_collision_names.h"
#include "fo4/c_api_collision_plain.h"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "nif_fixture.hpp"
#include "plugin_bytes.hpp"
#include <cmath>

namespace part_test_c_api_collision_plain {
namespace {

using nif_fixture::Block;
using nif_fixture::Writer;

class Nif {
public:
  explicit Nif(const std::vector<std::byte>& bytes) {
    const auto status = radicle_nif_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &handle_);
    EXPECT_EQ(status, RADICLE_STATUS_OK) << radicle_last_error();
  }
  ~Nif() { radicle_nif_destroy(handle_); }
  Nif(const Nif&) = delete;
  Nif& operator=(const Nif&) = delete;

  radicle_nif* get() const { return handle_; }

private:
  radicle_nif* handle_{nullptr};
};

class Plain {
public:
  explicit Plain(const radicle_nif* nif) {
    const auto status = radicle_nif_collision_plain(nif, &handle_);
    EXPECT_EQ(status, RADICLE_STATUS_OK) << radicle_last_error();
  }
  ~Plain() { radicle_collision_plain_destroy(handle_); }
  Plain(const Plain&) = delete;
  Plain& operator=(const Plain&) = delete;

  radicle_collision_plain* get() const { return handle_; }

private:
  radicle_collision_plain* handle_{nullptr};
};

Block system_block(const fo4::nif::HknpPackfile& pack) {
  const auto payload = fo4::nif::write_hknp_packfile(pack);
  Writer w;
  w.u32(static_cast<std::uint32_t>(payload.size()));
  for (const auto value : payload) w.u8(std::to_integer<std::uint8_t>(value));
  return Block{"bhkPhysicsSystem", w.bytes()};
}

std::vector<std::byte> nif_with(const std::vector<Block>& blocks) { return nif_fixture::build_nif({}, blocks, {}); }

constexpr float k_units = 69.99125F;

fo4::nif::Transform xf(const std::array<float, 3>& t, const std::array<float, 9>& r, float s) {
  fo4::nif::Transform out;
  std::copy(t.begin(), t.end(), out.t);
  std::copy(r.begin(), r.end(), out.r);
  out.s = s;
  return out;
}

Block object_block(std::int32_t target, std::int32_t data, std::uint32_t body_id) {
  Writer w;
  w.i32(target);
  w.u16(0);
  w.i32(data);
  w.u32(body_id);
  return Block{"bhkNPCollisionObject", w.bytes()};
}

constexpr std::array<float, 9> k_identity{1, 0, 0, 0, 1, 0, 0, 0, 1};
constexpr std::array<float, 9> k_quarter_turn_z{0, -1, 0, 1, 0, 0, 0, 0, 1};

std::vector<std::byte> owned_nif(const std::vector<Block>& objects) {
  std::vector<Block> blocks{
      nif_fixture::node_block("NiNode", 0, xf({1000, 2000, 3000}, k_identity, 5.0F), {1}),
      nif_fixture::node_block("NiNode", 0, xf({2 * k_units, 0, 0}, k_quarter_turn_z, 1.0F), {2}),
      nif_fixture::node_block("NiNode", 0, xf({k_units, 0, 3 * k_units}, k_identity, 2.0F), {}),
      system_block(fo4::nif::author_hknp_static_body(fo4::nif::make_hknp_box({1, 2, 3}, {0.5F, 0.25F, 0.125F}, 77U), {})),
  };
  blocks.insert(blocks.end(), objects.begin(), objects.end());
  return nif_fixture::build_nif({"node"}, blocks, {0});
}

struct OwnerFrame {
  std::array<float, 3> translation{};
  std::array<float, 9> rotation{};
  float scale{0.0F};
};

void expect_frame(const OwnerFrame& frame, const std::array<float, 3>& translation, const std::array<float, 9>& rotation,
                  float scale) {
  for (std::size_t i = 0; i < 3; ++i) EXPECT_NEAR(frame.translation[i], translation[i], 1.0e-4F) << "translation " << i;
  for (std::size_t i = 0; i < 9; ++i) EXPECT_NEAR(frame.rotation[i], rotation[i], 1.0e-5F) << "rotation " << i;
  EXPECT_NEAR(frame.scale, scale, 1.0e-6F);
}

const std::array<float, 3> k_leaf_translation{2.0F, 3.0F, -1.0F};
const std::array<float, 9> k_leaf_rotation{0, 0, 1, 0, 1, 0, -1, 0, 0};

}

TEST(CapiCollisionPlain, ReadsABoxBodyAndShapeInEngineAxes) {
  const auto bytes = nif_with(
      {system_block(fo4::nif::author_hknp_static_body(fo4::nif::make_hknp_box({1, 2, 3}, {0.5f, 0.25f, 0.125f}, 77U), {}))});
  Nif nif(bytes);
  Plain plain(nif.get());
  ASSERT_NE(plain.get(), nullptr);

  size_t bodies = 99;
  size_t shapes = 99;
  ASSERT_EQ(radicle_collision_plain_body_count(plain.get(), &bodies), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_collision_plain_shape_count(plain.get(), &shapes), RADICLE_STATUS_OK);
  EXPECT_EQ(bodies, 1U);
  EXPECT_EQ(shapes, 1U);

  radicle_collision_plain_body body{};
  ASSERT_EQ(radicle_collision_plain_read_body(plain.get(), 0, &body), RADICLE_STATUS_OK);
  EXPECT_EQ(body.collision_index, 0U);
  EXPECT_EQ(body.body, 0U);
  EXPECT_EQ(body.first_shape, 0U);
  EXPECT_EQ(body.shape_count, 1U);
  EXPECT_EQ(body.skipped_shapes, 0U);
  EXPECT_EQ(body.has_mass, 0);

  radicle_collision_plain_shape shape{};
  ASSERT_EQ(radicle_collision_plain_read_shape(plain.get(), 0, &shape), RADICLE_STATUS_OK);
  EXPECT_EQ(shape.kind, static_cast<uint32_t>(RADICLE_COLLISION_SHAPE_BOX));
  EXPECT_EQ(shape.material, 77U);
  EXPECT_NEAR(shape.origin[0], 1.0f, 1.0e-4f);
  EXPECT_NEAR(shape.origin[1], 3.0f, 1.0e-4f);
  EXPECT_NEAR(shape.origin[2], -2.0f, 1.0e-4f);
  EXPECT_NEAR(shape.half_extents[0], 0.5f, 1.0e-4f);
  EXPECT_NEAR(shape.half_extents[1], 0.125f, 1.0e-4f);
  EXPECT_NEAR(shape.half_extents[2], 0.25f, 1.0e-4f);
  EXPECT_EQ(shape.point_count, 0U);

  float* points = reinterpret_cast<float*>(0x1);
  size_t count = 99;
  ASSERT_EQ(radicle_collision_plain_shape_points(plain.get(), 0, &points, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(points, nullptr);
  EXPECT_EQ(count, 0U);

  uint32_t skipped = 99;
  uint32_t undecodable = 99;
  ASSERT_EQ(radicle_collision_plain_counts(plain.get(), &skipped, &undecodable), RADICLE_STATUS_OK);
  EXPECT_EQ(skipped, 0U);
  EXPECT_EQ(undecodable, 0U);
}

TEST(CapiCollisionPlain, HandsBackHullPointsAsCallerOwnedFloats) {
  fo4::nif::HknpShape convex;
  convex.kind = fo4::nif::HknpShapeKind::convex;
  convex.class_name = "hknpConvexShape";
  convex.shape_flags = 0x01000143U;
  convex.convex_radius = 0.04f;
  convex.vertices = {{0, 0, 0}, {1, 0, 0}, {0, 2, 0}, {0, 0, 3}};
  const auto bytes = nif_with({system_block(fo4::nif::author_hknp_static_body(convex, {}))});
  Nif nif(bytes);
  Plain plain(nif.get());

  radicle_collision_plain_shape shape{};
  ASSERT_EQ(radicle_collision_plain_read_shape(plain.get(), 0, &shape), RADICLE_STATUS_OK);
  EXPECT_EQ(shape.kind, static_cast<uint32_t>(RADICLE_COLLISION_SHAPE_CONVEX_HULL));
  EXPECT_EQ(shape.point_count, 4U);
  EXPECT_FLOAT_EQ(shape.margin, 0.04f);

  float* points = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_collision_plain_shape_points(plain.get(), 0, &points, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 12U);
  ASSERT_NE(points, nullptr);
  EXPECT_FLOAT_EQ(points[8], -2.0f);
  EXPECT_FLOAT_EQ(points[10], 3.0f);
  radicle_free_floats(points);

  uint32_t* indices = reinterpret_cast<uint32_t*>(0x1);
  size_t index_count = 99;
  ASSERT_EQ(radicle_collision_plain_shape_indices(plain.get(), 0, &indices, &index_count), RADICLE_STATUS_OK);
  EXPECT_EQ(indices, nullptr);
  EXPECT_EQ(index_count, 0U);
}

TEST(CapiCollisionPlain, ANifWithoutCollisionHasNoBodies) {
  const auto bytes = nif_with({});
  Nif nif(bytes);
  Plain plain(nif.get());
  size_t bodies = 99;
  ASSERT_EQ(radicle_collision_plain_body_count(plain.get(), &bodies), RADICLE_STATUS_OK);
  EXPECT_EQ(bodies, 0U);
}

TEST(CapiCollisionPlain, RejectsMissingArgumentsAndOutOfRangeIndexes) {
  const auto bytes = nif_with({system_block(fo4::nif::author_hknp_static_body(fo4::nif::make_hknp_box({}, {1, 1, 1}, 1U), {}))});
  Nif nif(bytes);
  Plain plain(nif.get());

  radicle_collision_plain* out = reinterpret_cast<radicle_collision_plain*>(0x1);
  EXPECT_EQ(radicle_nif_collision_plain(nullptr, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out, nullptr);
  EXPECT_EQ(radicle_nif_collision_plain(nif.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  size_t count = 0;
  EXPECT_EQ(radicle_collision_plain_body_count(nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_plain_body_count(plain.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_plain_shape_count(nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_collision_plain_body body{};
  EXPECT_EQ(radicle_collision_plain_read_body(plain.get(), 1, &body), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_plain_read_body(plain.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_collision_plain_shape shape{};
  EXPECT_EQ(radicle_collision_plain_read_shape(plain.get(), 1, &shape), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_plain_read_shape(plain.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  float* points = nullptr;
  EXPECT_EQ(radicle_collision_plain_shape_points(plain.get(), 1, &points, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_plain_shape_points(plain.get(), 0, nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  uint32_t* values = nullptr;
  EXPECT_EQ(radicle_collision_plain_shape_triangle_materials(plain.get(), 0, &values, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);

  uint32_t skipped = 0;
  EXPECT_EQ(radicle_collision_plain_counts(plain.get(), &skipped, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_collision_plain_destroy(nullptr);
}

TEST(CapiCollisionPlain, ReadsBodyPhysicsMatchingTheDecodedSystem) {
  fo4::nif::HknpSystemBody ground;
  ground.shape = fo4::nif::make_hknp_box({}, {1.0F, 1.0F, 1.0F}, 1U);
  fo4::nif::HknpSystemBody moving;
  moving.shape = fo4::nif::make_hknp_box({}, {0.5F, 0.5F, 0.5F}, 2U);
  moving.mass = 4.0F;
  const auto pack = fo4::nif::author_hknp_system({ground, moving});
  const auto system = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(fo4::nif::write_hknp_packfile(pack)));
  ASSERT_EQ(system.bodies.size(), 2U);
  ASSERT_FALSE(system.bodies[0].dynamic);
  ASSERT_TRUE(system.bodies[1].dynamic);
  ASSERT_LT(system.bodies[1].motion_index, system.motions.size());
  const auto& motion = system.motions[system.bodies[1].motion_index];
  ASSERT_GT(motion.gravity_factor, 0.0F);

  const auto bytes = nif_with({system_block(pack)});
  Nif nif(bytes);
  Plain plain(nif.get());

  radicle_collision_plain_physics fixed{};
  ASSERT_EQ(radicle_collision_plain_body_physics(plain.get(), 0, &fixed), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(fixed.friction, system.bodies[0].friction);
  EXPECT_EQ(fixed.static_friction, system.bodies[0].static_friction);
  EXPECT_EQ(fixed.restitution, system.bodies[0].restitution);
  EXPECT_EQ(fixed.has_motion, 0);
  EXPECT_EQ(fixed.gravity_factor, 0.0F);
  EXPECT_EQ(fixed.max_linear_velocity, 0.0F);

  radicle_collision_plain_physics dynamic{};
  ASSERT_EQ(radicle_collision_plain_body_physics(plain.get(), 1, &dynamic), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(dynamic.friction, system.bodies[1].friction);
  EXPECT_EQ(dynamic.static_friction, system.bodies[1].static_friction);
  EXPECT_EQ(dynamic.restitution, system.bodies[1].restitution);
  EXPECT_EQ(dynamic.has_motion, 1);
  EXPECT_EQ(dynamic.gravity_factor, motion.gravity_factor);
  EXPECT_EQ(dynamic.linear_damping, motion.linear_damping);
  EXPECT_EQ(dynamic.angular_damping, motion.angular_damping);
  EXPECT_EQ(dynamic.max_linear_velocity, motion.max_linear_velocity);
  EXPECT_EQ(dynamic.max_angular_velocity, motion.max_angular_velocity);

  EXPECT_EQ(radicle_collision_plain_body_physics(nullptr, 0, &dynamic), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_plain_body_physics(plain.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_plain_body_physics(plain.get(), 2, &dynamic), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CapiCollisionPlain, OwnerTransformIsTheNodeChainWithoutTheRootInEngineAxesAndMetres) {
  const auto bytes = owned_nif({object_block(2, 3, 0)});
  Nif nif(bytes);
  OwnerFrame frame;
  ASSERT_EQ(radicle_nif_collision_owner_transform(nif.get(), 0, 0, frame.translation.data(), frame.rotation.data(), &frame.scale),
            RADICLE_STATUS_OK) << radicle_last_error();
  expect_frame(frame, k_leaf_translation, k_leaf_rotation, 2.0F);
}

TEST(CapiCollisionPlain, ABodyCarriesItsFirstOwnersFrame) {
  const auto bytes = owned_nif({object_block(2, 3, 0), object_block(1, 3, 0)});
  Nif nif(bytes);
  Plain plain(nif.get());
  OwnerFrame frame;
  int32_t owner_block = -2;
  int32_t target_node = -2;
  ASSERT_EQ(radicle_collision_plain_body_owner(plain.get(), 0, &owner_block, &target_node, frame.translation.data(),
                                               frame.rotation.data(), &frame.scale),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(owner_block, 4);
  EXPECT_EQ(target_node, 2);
  expect_frame(frame, k_leaf_translation, k_leaf_rotation, 2.0F);
}

TEST(CapiCollisionPlain, AnUnownedBodyIsKeptWithNoOwnerAndAnIdentityFrame) {
  const auto bytes = owned_nif({});
  Nif nif(bytes);
  Plain plain(nif.get());
  size_t bodies = 0;
  ASSERT_EQ(radicle_collision_plain_body_count(plain.get(), &bodies), RADICLE_STATUS_OK);
  ASSERT_EQ(bodies, 1U);
  OwnerFrame frame;
  int32_t owner_block = -2;
  int32_t target_node = -2;
  ASSERT_EQ(radicle_collision_plain_body_owner(plain.get(), 0, &owner_block, &target_node, frame.translation.data(),
                                               frame.rotation.data(), &frame.scale),
            RADICLE_STATUS_OK);
  EXPECT_EQ(owner_block, -1);
  EXPECT_EQ(target_node, -1);
  expect_frame(frame, {0, 0, 0}, k_identity, 1.0F);
}

TEST(CapiCollisionPlain, ARootOrNonNodeTargetGivesAnIdentityFrame) {
  const auto bytes = owned_nif({object_block(0, 3, 0), object_block(-1, 3, 0), object_block(3, 3, 0)});
  Nif nif(bytes);
  for (size_t owner = 0; owner < 3; ++owner) {
    OwnerFrame frame;
    ASSERT_EQ(radicle_nif_collision_owner_transform(nif.get(), 0, owner, frame.translation.data(), frame.rotation.data(),
                                                    &frame.scale),
              RADICLE_STATUS_OK) << radicle_last_error();
    expect_frame(frame, {0, 0, 0}, k_identity, 1.0F);
  }
}

TEST(CapiCollisionPlain, OwnerExportsRejectMissingArgumentsAndOutOfRangeIndexes) {
  const auto bytes = owned_nif({object_block(2, 3, 0)});
  Nif nif(bytes);
  Plain plain(nif.get());
  OwnerFrame f;
  EXPECT_EQ(radicle_nif_collision_owner_transform(nif.get(), 1, 0, f.translation.data(), f.rotation.data(), &f.scale),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_owner_transform(nif.get(), 0, 1, f.translation.data(), f.rotation.data(), &f.scale),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_owner_transform(nullptr, 0, 0, f.translation.data(), f.rotation.data(), &f.scale),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_owner_transform(nif.get(), 0, 0, nullptr, f.rotation.data(), &f.scale),
            RADICLE_STATUS_INVALID_ARGUMENT);
  int32_t block = 0;
  int32_t node = 0;
  EXPECT_EQ(radicle_collision_plain_body_owner(plain.get(), 1, &block, &node, f.translation.data(), f.rotation.data(), &f.scale),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_plain_body_owner(nullptr, 0, &block, &node, f.translation.data(), f.rotation.data(), &f.scale),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_plain_body_owner(plain.get(), 0, &block, &node, f.translation.data(), nullptr, &f.scale),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CapiCollisionPlain, ReadsBodyDetailsInertiaAllOwnersAndRejectsBadArgs) {
  auto object_with_flags = [](std::int32_t target, std::uint16_t flags, std::int32_t data, std::uint32_t body_id) {
    Writer w;
    w.i32(target);
    w.u16(flags);
    w.i32(data);
    w.u32(body_id);
    return Block{"bhkNPCollisionObject", w.bytes()};
  };

  fo4::nif::HknpSystemBody ground;
  ground.shape = fo4::nif::make_hknp_box({}, {1.0F, 1.0F, 1.0F}, 11U);
  fo4::nif::HknpSystemBody moving;
  moving.shape = fo4::nif::make_hknp_box({0.25F, 0.5F, 0.75F}, {0.5F, 0.5F, 0.5F}, 22U);
  moving.mass = 4.0F;
  const auto pack = fo4::nif::author_hknp_system({ground, moving});
  const auto bytes = nif_fixture::build_nif(
      {"node"},
      {
          nif_fixture::node_block("NiNode", 0, xf({0, 0, 0}, k_identity, 1.0F), {1}),
          nif_fixture::node_block("NiNode", 0, xf({k_units, 0, 0}, k_identity, 1.0F), {}),
          system_block(pack),
          object_with_flags(1, 0x0080U, 2, 1),
          object_with_flags(0, 0x0180U, 2, 1),
      },
      {0});
  Nif nif(bytes);
  Plain plain(nif.get());

  radicle_collision_plain_body_details details{};
  ASSERT_EQ(radicle_collision_plain_body_details_read(plain.get(), 1, &details), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(details.layer, details.packed_filter & 0x7FU);
  EXPECT_EQ(details.biped_part, static_cast<uint8_t>((details.packed_filter >> 8) & 0x1FU));
  EXPECT_EQ(details.no_collide_cc, (details.packed_filter & 0x8000U) != 0U ? 1 : 0);
  EXPECT_EQ(details.system_group, static_cast<uint16_t>((details.packed_filter >> 16) & 0xFFFFU));
  EXPECT_EQ(details.resolved_material_crc, 22U);

  radicle_collision_plain_inertia static_inertia{};
  ASSERT_EQ(radicle_collision_plain_body_inertia(plain.get(), 0, &static_inertia), RADICLE_STATUS_OK);
  EXPECT_EQ(static_inertia.has_inertia, 0);

  radicle_collision_plain_inertia dyn_inertia{};
  ASSERT_EQ(radicle_collision_plain_body_inertia(plain.get(), 1, &dyn_inertia), RADICLE_STATUS_OK);
  EXPECT_EQ(dyn_inertia.has_inertia, 1);
  EXPECT_NEAR(dyn_inertia.mass, 4.0F, 1.0e-3F);
  EXPECT_GT(dyn_inertia.inverse_mass, 0.0F);

  size_t owner_count = 0;
  ASSERT_EQ(radicle_collision_plain_body_owner_count(plain.get(), 1, &owner_count), RADICLE_STATUS_OK);
  ASSERT_EQ(owner_count, 2U);

  radicle_collision_plain_owner_info first_owner{};
  radicle_collision_plain_owner_info second_owner{};
  ASSERT_EQ(radicle_collision_plain_body_owner_read(plain.get(), 1, 0, &first_owner), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_collision_plain_body_owner_read(plain.get(), 1, 1, &second_owner), RADICLE_STATUS_OK);
  EXPECT_EQ(first_owner.owner_block, 3);
  EXPECT_EQ(first_owner.target_node, 1);
  EXPECT_EQ(first_owner.flags, 0x0080U);
  EXPECT_EQ(second_owner.owner_block, 4);
  EXPECT_EQ(second_owner.target_node, 0);
  EXPECT_EQ(second_owner.flags, 0x0180U);

  size_t constraint_count = 99;
  size_t bone_count = 99;
  size_t map_count = 99;
  ASSERT_EQ(radicle_collision_plain_constraint_count(plain.get(), &constraint_count), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_collision_plain_bone_count(plain.get(), &bone_count), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_collision_plain_system_bone_to_body_count(plain.get(), 0, &map_count), RADICLE_STATUS_OK);
  EXPECT_EQ(constraint_count, 0U);
  EXPECT_EQ(bone_count, 0U);
  EXPECT_EQ(map_count, 0U);

  EXPECT_EQ(radicle_collision_plain_body_details_read(nullptr, 0, &details), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_plain_body_details_read(plain.get(), 2, &details), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_plain_body_inertia(plain.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_plain_body_owner_count(plain.get(), 2, &owner_count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_plain_body_owner_read(plain.get(), 1, 2, &first_owner), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_collision_plain_constraint c{};
  EXPECT_EQ(radicle_collision_plain_read_constraint(plain.get(), 0, &c), RADICLE_STATUS_INVALID_ARGUMENT);
  uint8_t* kind = nullptr;
  size_t kind_size = 0;
  EXPECT_EQ(radicle_collision_plain_constraint_kind(plain.get(), 0, &kind, &kind_size), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_collision_plain_bone bn{};
  EXPECT_EQ(radicle_collision_plain_read_bone(plain.get(), 0, &bn), RADICLE_STATUS_INVALID_ARGUMENT);
  int32_t mapped = 0;
  EXPECT_EQ(radicle_collision_plain_system_bone_to_body_count(plain.get(), 1, &map_count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_plain_system_bone_to_body_at(plain.get(), 0, 0, &mapped), RADICLE_STATUS_INVALID_ARGUMENT);
}
}  // namespace part_test_c_api_collision_plain

namespace part_test_c_api_collision_names {
namespace {

constexpr std::uint32_t k_wood_crate_crc = 341181474U;
constexpr std::uint32_t k_metal_crc = 0x064003D4U;

void layer_record(fo4::test::ByteWriter& out, std::uint32_t form_id, std::uint32_t index, std::string_view name) {
  const auto record = fo4::test::begin_record(out, "COLL", 0, form_id);
  fo4::test::ByteWriter bnam;
  bnam.u32(index);
  fo4::test::write_subrecord(out, "BNAM", bnam.bytes);
  const std::string text = std::string(name) + '\0';
  fo4::test::write_subrecord(out, "MNAM", std::string_view{text});
  fo4::test::end_record(out, record);
}

void listing_layer_record(fo4::test::ByteWriter& out, std::uint32_t form_id, std::uint32_t index, std::string_view name,
                          const std::vector<std::uint32_t>& collides_with) {
  const auto record = fo4::test::begin_record(out, "COLL", 0, form_id);
  fo4::test::ByteWriter bnam;
  bnam.u32(index);
  fo4::test::write_subrecord(out, "BNAM", bnam.bytes);
  const std::string text = std::string(name) + '\0';
  fo4::test::write_subrecord(out, "MNAM", std::string_view{text});
  if (!collides_with.empty()) {
    fo4::test::ByteWriter cnam;
    for (const auto id : collides_with) cnam.u32(id);
    fo4::test::write_subrecord(out, "CNAM", cnam.bytes);
  }
  fo4::test::end_record(out, record);
}

void material_record(fo4::test::ByteWriter& out, std::uint32_t form_id, std::string_view editor_id) {
  const auto record = fo4::test::begin_record(out, "MATT", 0, form_id);
  const std::string text = std::string(editor_id) + '\0';
  fo4::test::write_subrecord(out, "EDID", std::string_view{text});
  fo4::test::end_record(out, record);
}

void material_record_with_buoyancy(fo4::test::ByteWriter& out, std::uint32_t form_id, std::string_view editor_id,
                                   float buoyancy) {
  const auto record = fo4::test::begin_record(out, "MATT", 0, form_id);
  const std::string text = std::string(editor_id) + '\0';
  fo4::test::write_subrecord(out, "EDID", std::string_view{text});
  std::uint32_t bits = 0;
  std::memcpy(&bits, &buoyancy, 4);
  fo4::test::ByteWriter bnam;
  bnam.u32(bits);
  fo4::test::write_subrecord(out, "BNAM", bnam.bytes);
  fo4::test::end_record(out, record);
}

std::vector<std::byte> base_plugin() {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {});
  const auto layers = fo4::test::begin_group(out, "COLL", 0);
  layer_record(out, 0x800, 0, "L_UNIDENTIFIED");
  layer_record(out, 0x801, 1, "L_STATIC");
  layer_record(out, 0x802, 3, "L_CLUTTER");
  fo4::test::end_group(out, layers);
  const auto materials = fo4::test::begin_group(out, "MATT", 0);
  material_record(out, 0x803, "MaterialWoodCrate");
  material_record(out, 0x804, "Metal");
  fo4::test::end_group(out, materials);
  return out.bytes;
}

std::vector<std::byte> collides_plugin() {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {});
  const auto layers = fo4::test::begin_group(out, "COLL", 0);
  listing_layer_record(out, 0x800, 0, "L_UNIDENTIFIED", {0x801});
  listing_layer_record(out, 0x801, 1, "L_STATIC", {0x800, 0x802});
  listing_layer_record(out, 0x802, 3, "L_CLUTTER", {});
  listing_layer_record(out, 0x805, 5, "L_NAVCUT", {});
  fo4::test::end_group(out, layers);
  return out.bytes;
}

std::vector<std::byte> collides_patch_plugin() {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {"Base.esm"});
  const auto layers = fo4::test::begin_group(out, "COLL", 0);
  listing_layer_record(out, 0x00000805, 5, "L_NAVCUT", {0x00000801});
  fo4::test::end_group(out, layers);
  return out.bytes;
}

std::vector<std::byte> messy_plugin() {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {});
  const auto layers = fo4::test::begin_group(out, "COLL", 0);
  listing_layer_record(out, 0x800, 0, "L_A", {0x801, 0x899, 0x800, 0x801});
  listing_layer_record(out, 0x801, 1, "L_B", {});
  fo4::test::end_group(out, layers);
  return out.bytes;
}

std::vector<std::byte> patch_plugin() {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {"Base.esm"});
  const auto layers = fo4::test::begin_group(out, "COLL", 0);
  layer_record(out, 0x00000801, 1, "L_STATIC_PATCHED");
  fo4::test::end_group(out, layers);
  return out.bytes;
}

std::vector<std::byte> empty_plugin() {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {});
  return out.bytes;
}

struct TempRoot {
  std::filesystem::path path;
  TempRoot() {
    path = std::filesystem::temp_directory_path() /
           ("radicle_c_collision_names_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(path);
  }
  ~TempRoot() {
    std::error_code error;
    std::filesystem::remove_all(path, error);
  }
  std::string write(const std::string& name, const std::vector<std::byte>& bytes) const {
    std::ofstream(path / name, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return (path / name).string();
  }
};

struct Env {
  radicle_env* value{nullptr};
  explicit Env(const std::vector<std::string>& files) {
    std::vector<const char*> paths;
    for (const auto& file : files) paths.push_back(file.c_str());
    EXPECT_EQ(radicle_env_load(paths.data(), paths.size(), &value), RADICLE_STATUS_OK) << radicle_last_error();
  }
  ~Env() { radicle_env_destroy(value); }
};

struct Names {
  radicle_collision_names* value{nullptr};
  explicit Names(const radicle_env* env) {
    EXPECT_EQ(radicle_collision_names_build(env, &value), RADICLE_STATUS_OK) << radicle_last_error();
  }
  ~Names() { radicle_collision_names_destroy(value); }
};

const char* layer(const Names& names, std::uint32_t id) {
  const char* name = nullptr;
  EXPECT_EQ(radicle_collision_names_layer(names.value, id, &name), RADICLE_STATUS_OK);
  return name;
}

bool collides_with_nothing(const Names& names, std::uint32_t id) {
  std::int32_t flag = -1;
  EXPECT_EQ(radicle_collision_names_layer_collides_with_nothing(names.value, id, &flag), RADICLE_STATUS_OK);
  return flag == 1;
}

std::vector<std::uint32_t> collides_with(const Names& names, std::uint32_t id) {
  const std::uint32_t* values = reinterpret_cast<const std::uint32_t*>(1);
  size_t count = 7;
  EXPECT_EQ(radicle_collision_names_layer_collides_with(names.value, id, &values, &count), RADICLE_STATUS_OK);
  if (count == 0) {
    EXPECT_EQ(values, nullptr);
    return {};
  }
  return {values, values + count};
}

const char* material(const Names& names, std::uint32_t id) {
  const char* name = nullptr;
  EXPECT_EQ(radicle_collision_names_material(names.value, id, &name), RADICLE_STATUS_OK);
  return name;
}

}  // namespace

TEST(CapiCollisionNames, NamesLayersByIndexAndLeavesGapsEmpty) {
  const TempRoot root;
  const Env env({root.write("Base.esm", base_plugin())});
  const Names names(env.value);
  ASSERT_NE(names.value, nullptr);
  EXPECT_STREQ(layer(names, 0), "L_UNIDENTIFIED");
  EXPECT_STREQ(layer(names, 1), "L_STATIC");
  EXPECT_EQ(layer(names, 2), nullptr);
  EXPECT_STREQ(layer(names, 3), "L_CLUTTER");
  EXPECT_EQ(layer(names, 4), nullptr);
  EXPECT_EQ(layer(names, 4000), nullptr);
  size_t layers = 0;
  size_t materials = 0;
  ASSERT_EQ(radicle_collision_names_counts(names.value, &layers, &materials), RADICLE_STATUS_OK);
  EXPECT_EQ(layers, 4u);
  EXPECT_EQ(materials, 2u);
}

// Detects (invariant): the collides-with-nothing flag being read from the name table, set for a layer with a CollidesWith list, or set for an empty-list layer another layer still lists; only an empty list that nobody lists (the L_NAVCUT shape) is flagged, a gap or an index past the table is not, and an override that gives the flagged layer a list clears it.
TEST(CapiCollisionNames, FlagsOnlyALayerWithAnEmptyListThatNoOtherLayerLists) {
  const TempRoot root;
  {
    const Env env({root.write("Base.esm", collides_plugin())});
    const Names names(env.value);
    EXPECT_FALSE(collides_with_nothing(names, 0));
    EXPECT_FALSE(collides_with_nothing(names, 1));
    EXPECT_FALSE(collides_with_nothing(names, 2));
    EXPECT_FALSE(collides_with_nothing(names, 3));
    EXPECT_FALSE(collides_with_nothing(names, 4));
    EXPECT_TRUE(collides_with_nothing(names, 5));
    EXPECT_FALSE(collides_with_nothing(names, 4000));
  }
  const Env patched({root.write("Base.esm", collides_plugin()), root.write("Patch.esp", collides_patch_plugin())});
  const Names names(patched.value);
  EXPECT_FALSE(collides_with_nothing(names, 5));
  EXPECT_STREQ(layer(names, 5), "L_NAVCUT");
}

// Detects (invariant): the per-layer CollidesWith read resolving entries to the wrong layer index, leaking an empty list as non-null, keeping a gap, an unnamed layer or an index past the table non-empty, or not following a winning override.
TEST(CapiCollisionNames, ReturnsTheWinningCollidesWithListAsLayerIndexes) {
  const TempRoot root;
  {
    const Env env({root.write("Base.esm", collides_plugin())});
    const Names names(env.value);
    EXPECT_EQ(collides_with(names, 0), (std::vector<std::uint32_t>{1}));
    EXPECT_EQ(collides_with(names, 1), (std::vector<std::uint32_t>{0, 3}));
    EXPECT_TRUE(collides_with(names, 2).empty());
    EXPECT_TRUE(collides_with(names, 3).empty());
    EXPECT_TRUE(collides_with(names, 4).empty());
    EXPECT_TRUE(collides_with(names, 5).empty());
    EXPECT_TRUE(collides_with(names, 4000).empty());
  }
  const Env patched({root.write("Base.esm", collides_plugin()), root.write("Patch.esp", collides_patch_plugin())});
  const Names names(patched.value);
  EXPECT_EQ(collides_with(names, 5), (std::vector<std::uint32_t>{1}));
  EXPECT_EQ(collides_with(names, 1), (std::vector<std::uint32_t>{0, 3}));
}

// Detects (invariant): a duplicate entry returned twice, a self entry dropped, a list entry that names no named winning COLL record kept, or the list not ascending.
TEST(CapiCollisionNames, DropsDanglingEntriesAndSortsAndDeduplicatesTheList) {
  const TempRoot root;
  const Env env({root.write("Base.esm", messy_plugin())});
  const Names names(env.value);
  EXPECT_EQ(collides_with(names, 0), (std::vector<std::uint32_t>{0, 1}));
  EXPECT_TRUE(collides_with(names, 1).empty());
  EXPECT_FALSE(collides_with_nothing(names, 0));
  EXPECT_FALSE(collides_with_nothing(names, 1));
}

TEST(CapiCollisionNames, NamesMaterialsFromHashedEditorIds) {
  const TempRoot root;
  const Env env({root.write("Base.esm", base_plugin())});
  const Names names(env.value);
  EXPECT_STREQ(material(names, k_wood_crate_crc), "MaterialWoodCrate");
  EXPECT_STREQ(material(names, k_metal_crc), "Metal");
  EXPECT_EQ(material(names, 1u), nullptr);
  EXPECT_EQ(material(names, 0u), nullptr);
}

TEST(CapiCollisionNames, WinningOverrideRenamesALayer) {
  const TempRoot root;
  const Env env({root.write("Base.esm", base_plugin()), root.write("Patch.esp", patch_plugin())});
  const Names names(env.value);
  EXPECT_STREQ(layer(names, 1), "L_STATIC_PATCHED");
  EXPECT_STREQ(layer(names, 0), "L_UNIDENTIFIED");
}

TEST(CapiCollisionNames, AnEnvironmentWithoutCollOrMattHasEmptyTables) {
  const TempRoot root;
  const Env env({root.write("Empty.esm", empty_plugin())});
  const Names names(env.value);
  ASSERT_NE(names.value, nullptr);
  EXPECT_EQ(layer(names, 0), nullptr);
  EXPECT_EQ(material(names, k_metal_crc), nullptr);
  size_t layers = 1;
  size_t materials = 1;
  ASSERT_EQ(radicle_collision_names_counts(names.value, &layers, &materials), RADICLE_STATUS_OK);
  EXPECT_EQ(layers, 0u);
  EXPECT_EQ(materials, 0u);
}

TEST(CapiCollisionNames, EnumeratesMaterialsByIndexWithTheirCrcIds) {
  const TempRoot root;
  const Env env({root.write("Base.esm", base_plugin())});
  const Names names(env.value);
  ASSERT_NE(names.value, nullptr);
  size_t layers = 0;
  size_t materials = 0;
  ASSERT_EQ(radicle_collision_names_counts(names.value, &layers, &materials), RADICLE_STATUS_OK);
  ASSERT_GT(materials, 0u);
  for (size_t index = 0; index < materials; ++index) {
    std::uint32_t id = 0;
    const char* name = nullptr;
    ASSERT_EQ(radicle_collision_names_material_at(names.value, index, &id, &name), RADICLE_STATUS_OK);
    ASSERT_NE(name, nullptr);
    EXPECT_STREQ(material(names, id), name);
  }
  std::uint32_t id = 7;
  const char* name = reinterpret_cast<const char*>(1);
  EXPECT_EQ(radicle_collision_names_material_at(names.value, materials, &id, &name), RADICLE_STATUS_OK);
  EXPECT_EQ(id, 0u);
  EXPECT_EQ(name, nullptr);
  EXPECT_EQ(radicle_collision_names_material_at(nullptr, 0, &id, &name), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CapiCollisionNames, ReportsMaterialBuoyancyFromBnamAndDefaultsWhenAbsent) {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {});
  const auto materials_group = fo4::test::begin_group(out, "MATT", 0);
  material_record_with_buoyancy(out, 0x803, "MaterialWoodCrate", 0.75f);
  material_record(out, 0x804, "Metal");
  fo4::test::end_group(out, materials_group);

  const TempRoot root;
  const Env env({root.write("Buoyancy.esm", out.bytes)});
  const Names names(env.value);
  ASSERT_NE(names.value, nullptr);

  float buoyancy = -1.0f;
  std::int32_t found = 0;
  ASSERT_EQ(radicle_collision_names_material_buoyancy(
                names.value, fo4::nif::havok_material_crc("MaterialWoodCrate"), &buoyancy, &found),
            RADICLE_STATUS_OK);
  EXPECT_EQ(found, 1);
  EXPECT_FLOAT_EQ(buoyancy, 0.75f);

  buoyancy = -1.0f;
  found = 0;
  ASSERT_EQ(radicle_collision_names_material_buoyancy(names.value, k_metal_crc, &buoyancy, &found),
            RADICLE_STATUS_OK);
  EXPECT_EQ(found, 1);
  EXPECT_FLOAT_EQ(buoyancy, 0.0f);

  buoyancy = 9.0f;
  found = 1;
  ASSERT_EQ(radicle_collision_names_material_buoyancy(names.value, 0xdeadbeefu, &buoyancy, &found),
            RADICLE_STATUS_OK);
  EXPECT_EQ(found, 0);
  EXPECT_FLOAT_EQ(buoyancy, 0.0f);

  buoyancy = 9.0f;
  found = 1;
  EXPECT_EQ(radicle_collision_names_material_buoyancy(nullptr, k_metal_crc, &buoyancy, &found),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_FLOAT_EQ(buoyancy, 0.0f);
  EXPECT_EQ(found, 0);
  EXPECT_EQ(radicle_collision_names_material_buoyancy(names.value, k_metal_crc, nullptr, &found),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_names_material_buoyancy(names.value, k_metal_crc, &buoyancy, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CapiCollisionNames, RejectsMissingArguments) {
  const TempRoot root;
  const Env env({root.write("Base.esm", base_plugin())});
  const Names names(env.value);
  radicle_collision_names* out = reinterpret_cast<radicle_collision_names*>(1);
  EXPECT_EQ(radicle_collision_names_build(nullptr, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out, nullptr);
  EXPECT_EQ(radicle_collision_names_build(env.value, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  const char* name = reinterpret_cast<const char*>(1);
  EXPECT_EQ(radicle_collision_names_layer(nullptr, 0, &name), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(name, nullptr);
  EXPECT_EQ(radicle_collision_names_layer(names.value, 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  std::int32_t flag = 7;
  EXPECT_EQ(radicle_collision_names_layer_collides_with_nothing(nullptr, 0, &flag), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(flag, 0);
  EXPECT_EQ(radicle_collision_names_layer_collides_with_nothing(names.value, 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  const std::uint32_t* values = reinterpret_cast<const std::uint32_t*>(1);
  size_t count = 7;
  EXPECT_EQ(radicle_collision_names_layer_collides_with(nullptr, 0, &values, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(values, nullptr);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_collision_names_layer_collides_with(names.value, 0, nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_names_layer_collides_with(names.value, 0, &values, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_names_material(nullptr, 0, &name), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_names_material(names.value, 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  size_t layers = 0;
  size_t materials = 0;
  EXPECT_EQ(radicle_collision_names_counts(nullptr, &layers, &materials), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_names_counts(names.value, nullptr, &materials), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_collision_names_counts(names.value, &layers, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_collision_names_destroy(nullptr);
}
}  // namespace part_test_c_api_collision_names
