#include "fo4/hkx/physics.hpp"
#include "hkx_physics_fixture.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <span>
#include <vector>

namespace {

using namespace fo4::hkx;
using namespace fo4::test::hkx;

HkxRagdollModel model_of(const std::vector<std::byte>& bytes) {
  HkxRagdollModel model;
  HkxPhysicsLoadReport report;
  EXPECT_EQ(read_ragdoll(std::span<const std::byte>(bytes), model, report), HkxStatus::Ok);
  return model;
}

TEST(HkxRagdollBodies, TakeTheirMassFromTheMotionAndTheirBoneFromTheMap) {
  PhysicsSpec spec = default_physics_spec();
  spec.inverse_masses = {0.0f, 0.25f};
  spec.bone_map = {-1, 0};
  const HkxRagdollModel model = model_of(physics_packfile(spec));
  ASSERT_EQ(model.bodies.size(), 2u);
  EXPECT_FLOAT_EQ(model.bodies[0].mass, 4.0f);
  EXPECT_FLOAT_EQ(model.bodies[1].mass, 0.0f);
  EXPECT_EQ(model.bodies[0].bone_index, 1);
  EXPECT_EQ(model.bodies[1].bone_index, -1);
}

TEST(HkxRagdollBodies, MassAndBoneMapEditsReadBack) {
  PhysicsSpec spec = default_physics_spec();
  spec.inverse_masses = {0.5f, 0.25f};
  spec.inverse_inertias = {{1.0f, 2.0f, 3.0f}, {4.0f, 5.0f, 6.0f}};

  HkxRagdollEdits edits;
  HkxRagdollBodyEdit body;
  body.body = 0;
  body.mass = 8.0f;
  edits.bodies.push_back(body);
  edits.bone_map.push_back({0, 1});

  const HkxRagdollEditResult result = apply_ragdoll_edits(physics_packfile(spec), edits);
  ASSERT_EQ(result.status, HkxRagdollEditStatus::Ok) << result.message;
  const HkxRagdollModel model = model_of(result.bytes);
  ASSERT_EQ(model.bodies.size(), 2u);
  EXPECT_FLOAT_EQ(model.bodies[0].mass, 8.0f);
  EXPECT_EQ(model.bodies[0].bone_index, -1);
  EXPECT_EQ(model.bodies[1].bone_index, 0);
}

}
