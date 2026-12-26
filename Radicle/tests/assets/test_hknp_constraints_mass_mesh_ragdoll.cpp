#include "fo4/core/error.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "hknp_test_support.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace test_hknp_constraints_suite {

namespace {

using fo4::nif::HknpConstraint;
using fo4::nif::HknpPackfile;
using fo4::nif::HknpPackObject;
using fo4::nif::HknpVec4;

HknpPackObject make_object(std::string class_name, std::size_t size) {
  HknpPackObject object;
  object.class_name = std::move(class_name);
  object.bytes.assign(size, std::byte{0});
  return object;
}

void put_u8(HknpPackObject& object, std::size_t at, std::uint8_t value) {
  object.bytes[at] = std::byte{value};
}

void put_u16(HknpPackObject& object, std::size_t at, std::uint16_t value) {
  object.bytes[at] = std::byte{static_cast<std::uint8_t>(value & 0xFFu)};
  object.bytes[at + 1] = std::byte{static_cast<std::uint8_t>(value >> 8)};
}

void put_u32(HknpPackObject& object, std::size_t at, std::uint32_t value) {
  for (std::size_t i = 0; i < 4; ++i) object.bytes[at + i] = static_cast<std::byte>((value >> (8 * i)) & 0xFFu);
}

void put_f32(HknpPackObject& object, std::size_t at, float value) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof bits);
  put_u32(object, at, bits);
}

void put_vec4(HknpPackObject& object, std::size_t at, const HknpVec4& value) {
  for (std::size_t k = 0; k < 4; ++k) put_f32(object, at + 4 * k, value[k]);
}

void put_local(HknpPackObject& object, std::size_t source, std::size_t target) {
  object.local.push_back({static_cast<std::uint32_t>(source), static_cast<std::uint32_t>(target)});
}

void put_global(HknpPackObject& object, std::size_t source, std::size_t target_object) {
  object.global.push_back({static_cast<std::uint32_t>(source), static_cast<std::uint32_t>(target_object)});
}

HknpPackfile binding_system(std::vector<HknpPackObject> objects) {
  HknpPackObject root = make_object("hknpRagdollData", 0x200);
  put_local(root, 0x50, 0x100);
  put_u32(root, 0x58, 1);
  put_global(root, 0x100, 1);
  put_u32(root, 0x108, 1);
  put_u32(root, 0x10c, 0);
  HknpPackfile pack;
  pack.objects.push_back(std::move(root));
  for (auto& object : objects) pack.objects.push_back(std::move(object));
  return pack;
}

HknpConstraint decode_binding(std::vector<HknpPackObject> objects) {
  return fo4::nif::decode_hknp_system(binding_system(std::move(objects))).constraints.at(0);
}

HknpPackObject object_from_bytes(std::string class_name, const std::vector<std::byte>& bytes) {
  HknpPackObject object;
  object.class_name = std::move(class_name);
  object.bytes = bytes;
  return object;
}

float f32_in(const std::vector<std::byte>& bytes, std::size_t at) {
  std::uint32_t bits = 0;
  for (std::size_t i = 0; i < 4; ++i) bits |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[at + i])) << (8 * i);
  float value = 0.0f;
  std::memcpy(&value, &bits, sizeof value);
  return value;
}

}

TEST(HknpConstraintAtoms, PrismaticChainKeepsItsLinearLimitMotorAndAtomOrder) {
  HknpPackObject prismatic = make_object("hkpPrismaticConstraintData", 288);
  put_u16(prismatic, 0x20, 0x02);
  put_u16(prismatic, 0xB0, 0x0b);
  put_u8(prismatic, 0xB2, 1);
  put_u16(prismatic, 0xC8, 0x0a);
  put_u16(prismatic, 0xD8, 0x0d);
  put_u16(prismatic, 0xE8, 0x07);
  put_u16(prismatic, 0xF8, 0x07);
  put_u16(prismatic, 0x108, 0x09);
  put_f32(prismatic, 0x10C, -0.5f);
  put_f32(prismatic, 0x110, 1.5f);
  const auto decoded = decode_binding({prismatic});
  EXPECT_EQ(decoded.atom_types, (std::vector<std::uint16_t>{0x02, 0x0b, 0x0a, 0x0d, 0x07, 0x07, 0x09}));
  EXPECT_TRUE(decoded.linear_limit.present);
  EXPECT_FLOAT_EQ(decoded.linear_limit.min, -0.5f);
  EXPECT_FLOAT_EQ(decoded.linear_limit.max, 1.5f);
  EXPECT_TRUE(decoded.linear_motor_enabled);
  EXPECT_EQ(decoded.unread_atom, 0U);
}

TEST(HknpConstraintAtoms, BallAndSocketTranslationsKeepTheirFourWords) {
  HknpPackObject socket = make_object("hkpBallAndSocketConstraintData", 112);
  put_u16(socket, 0x20, 0x03);
  put_vec4(socket, 0x30, HknpVec4{1.0f, 2.0f, 3.0f, 0.5f});
  put_vec4(socket, 0x40, HknpVec4{-1.0f, 0.0f, 0.25f, -2.0f});
  put_u16(socket, 0x50, 0x17);
  put_u16(socket, 0x60, 0x05);
  put_u8(socket, 0x62, 0);
  const auto decoded = decode_binding({socket});
  EXPECT_EQ(decoded.atom_types, (std::vector<std::uint16_t>{0x03, 0x17, 0x05}));
  EXPECT_EQ(decoded.translation_a, (HknpVec4{1.0f, 2.0f, 3.0f, 0.5f}));
  EXPECT_EQ(decoded.translation_b, (HknpVec4{-1.0f, 0.0f, 0.25f, -2.0f}));
  EXPECT_EQ(decoded.ball_socket_method, 0);
}

TEST(HknpConstraintAtoms, UnknownAtomTypeStopsTheWalkAndIsReported) {
  HknpPackObject socket = make_object("hkpBallAndSocketConstraintData", 112);
  put_u16(socket, 0x20, 0x1d);
  const auto decoded = decode_binding({socket});
  EXPECT_EQ(decoded.unread_atom, 0x1dU);
  EXPECT_TRUE(decoded.atom_types.empty());
}

TEST(HknpConstraintWriters, RagdollFieldsSurviveWriteThenDecode) {
  HknpConstraint fields;
  fields.frame_a = {HknpVec4{1.0f, 0.0f, 0.0f, 0.5f}, HknpVec4{0.0f, 1.0f, 0.0f, -0.25f},
                    HknpVec4{0.0f, 0.0f, 1.0f, 0.75f}, HknpVec4{0.5f, -1.0f, 2.0f, 0.125f}};
  fields.frame_b = {HknpVec4{0.0f, 0.0f, 1.0f, 0.0f}, HknpVec4{1.0f, 0.0f, 0.0f, 0.0f},
                    HknpVec4{0.0f, 1.0f, 0.0f, 0.0f}, HknpVec4{-3.0f, 4.0f, -5.0f, 0.5f}};
  fields.friction = 0.5f;
  fields.motor_enabled = true;
  fields.setup_stabilization = true;
  fields.ball_socket_method = 0;
  fields.twist = {true, -0.5f, 0.5f, 0.25f};
  fields.cone = {true, -1.0f, 1.0f, 0.75f};
  fields.plane = {true, -0.125f, 0.25f, 1.0f};
  const auto written = fo4::nif::encode_ragdoll_constraint(fields);
  ASSERT_EQ(written.size(), 416U);
  const auto decoded = decode_binding({object_from_bytes("hkpRagdollConstraintData", written)});
  EXPECT_EQ(decoded.frame_a, fields.frame_a);
  EXPECT_EQ(decoded.frame_b, fields.frame_b);
  EXPECT_FLOAT_EQ(decoded.friction, 0.5f);
  EXPECT_TRUE(decoded.motor_enabled);
  EXPECT_TRUE(decoded.setup_stabilization);
  EXPECT_EQ(decoded.ball_socket_method, 0);
  EXPECT_FLOAT_EQ(decoded.twist.min, -0.5f);
  EXPECT_FLOAT_EQ(decoded.twist.max, 0.5f);
  EXPECT_FLOAT_EQ(decoded.twist.tau, 0.25f);
  EXPECT_FLOAT_EQ(decoded.cone.max, 1.0f);
  EXPECT_FLOAT_EQ(decoded.plane.min, -0.125f);
  EXPECT_FLOAT_EQ(decoded.plane.tau, 1.0f);
  EXPECT_EQ(decoded.atom_types, (std::vector<std::uint16_t>{0x02, 0x17, 0x13, 0x11, 0x0f, 0x10, 0x10, 0x05}));
  EXPECT_EQ(decoded.unread_atom, 0U);
}

TEST(HknpConstraintWriters, LimitedHingeFieldsSurviveWriteThenDecode) {
  HknpConstraint fields;
  fields.frame_a[3] = HknpVec4{0.0f, 0.0f, 0.5f, 0.0f};
  fields.friction = 0.25f;
  fields.motor_enabled = true;
  fields.hinge = {true, -0.5f, 1.0f, 0.5f};
  fields.ball_socket_method = 1;
  const auto written = fo4::nif::encode_limited_hinge_constraint(fields);
  ASSERT_EQ(written.size(), 304U);
  const auto decoded = decode_binding({object_from_bytes("hkpLimitedHingeConstraintData", written)});
  EXPECT_EQ(decoded.frame_a[3], fields.frame_a[3]);
  EXPECT_FLOAT_EQ(decoded.friction, 0.25f);
  EXPECT_TRUE(decoded.motor_enabled);
  EXPECT_FLOAT_EQ(decoded.hinge.min, -0.5f);
  EXPECT_FLOAT_EQ(decoded.hinge.max, 1.0f);
  EXPECT_FLOAT_EQ(decoded.hinge.tau, 0.5f);
  EXPECT_EQ(decoded.atom_types, (std::vector<std::uint16_t>{0x02, 0x17, 0x12, 0x11, 0x0e, 0x0c, 0x05}));
}

TEST(HknpConstraintWriters, BallAndSocketAndPrismaticFieldsSurviveWriteThenDecode) {
  HknpConstraint socket;
  socket.translation_a = HknpVec4{1.0f, 2.0f, 3.0f, 0.5f};
  socket.translation_b = HknpVec4{-1.0f, 0.0f, 0.25f, -2.0f};
  const auto socket_bytes = fo4::nif::encode_ball_and_socket_constraint(socket);
  ASSERT_EQ(socket_bytes.size(), 112U);
  const auto socket_read = decode_binding({object_from_bytes("hkpBallAndSocketConstraintData", socket_bytes)});
  EXPECT_EQ(socket_read.translation_a, socket.translation_a);
  EXPECT_EQ(socket_read.translation_b, socket.translation_b);

  HknpConstraint prismatic;
  prismatic.linear_motor_enabled = true;
  prismatic.linear_limit = {true, -0.25f, 2.0f, 0.0f};
  const auto prismatic_bytes = fo4::nif::encode_prismatic_constraint(prismatic);
  ASSERT_EQ(prismatic_bytes.size(), 288U);
  const auto prismatic_read = decode_binding({object_from_bytes("hkpPrismaticConstraintData", prismatic_bytes)});
  EXPECT_TRUE(prismatic_read.linear_motor_enabled);
  EXPECT_FLOAT_EQ(prismatic_read.linear_limit.min, -0.25f);
  EXPECT_FLOAT_EQ(prismatic_read.linear_limit.max, 2.0f);
}

TEST(HknpConstraintWriters, BreakableThresholdAndPositionMotorFloatsRoundTrip) {
  HknpConstraint breakable;
  breakable.break_threshold = 0.25f;
  HknpPackObject wrapper = object_from_bytes("hknpBreakableConstraintData", fo4::nif::encode_breakable_constraint(breakable));
  put_global(wrapper, 0x30, 2);
  ASSERT_EQ(wrapper.bytes.size(), 48U);
  HknpPackObject socket = object_from_bytes("hkpBallAndSocketConstraintData", fo4::nif::encode_ball_and_socket_constraint({}));
  const auto decoded = decode_binding({wrapper, socket});
  EXPECT_TRUE(decoded.breakable);
  EXPECT_FLOAT_EQ(decoded.break_threshold, 0.25f);
  EXPECT_EQ(decoded.kind, "hkpBallAndSocketConstraintData");

  const fo4::nif::HknpPositionMotor motor{};
  const auto motor_bytes = fo4::nif::encode_position_motor(motor);
  ASSERT_EQ(motor_bytes.size(), 48U);
  EXPECT_FLOAT_EQ(f32_in(motor_bytes, 32), 0.8f);
  EXPECT_FLOAT_EQ(f32_in(motor_bytes, 36), 1.0f);
  EXPECT_FLOAT_EQ(f32_in(motor_bytes, 40), 5.0f);
  EXPECT_FLOAT_EQ(f32_in(motor_bytes, 44), 0.2f);
}

}  // namespace test_hknp_constraints_suite

namespace test_hknp_mass_suite {

namespace {

using fo4::nif::HknpMat3;
using fo4::nif::HknpSolidMass;
using fo4::nif::HknpVec3;

constexpr double k_relative = 1.0e-4;

double sphere_volume(double radius) { return 4.0 / 3.0 * std::numbers::pi * radius * radius * radius; }

}

TEST(HknpMass, SphereMatchesClosedForm) {
  const HknpSolidMass sphere = fo4::nif::sphere_solid({1.0f, -2.0f, 3.0f}, 0.75f);
  const double volume = sphere_volume(0.75);
  const double moment = 2.0 / 5.0 * volume * 0.75 * 0.75;
  EXPECT_NEAR(sphere.volume, volume, k_relative * volume);
  EXPECT_NEAR(sphere.centre[0], 1.0f, 1e-6f);
  EXPECT_NEAR(sphere.centre[1], -2.0f, 1e-6f);
  EXPECT_NEAR(sphere.centre[2], 3.0f, 1e-6f);
  for (std::size_t i = 0; i < 3; ++i) {
    EXPECT_NEAR(sphere.inertia[i][i], moment, k_relative * moment);
    for (std::size_t j = 0; j < 3; ++j) {
      if (i != j) {
        EXPECT_EQ(sphere.inertia[i][j], 0.0f);
      }
    }
  }
}

TEST(HknpMass, BoxStoredInertiaIsOneAndAHalfPhysical) {
  const HknpVec3 half{0.5f, 1.0f, 2.0f};
  const fo4::nif::HknpShape box = fo4::nif::make_hknp_box({0.0f, 0.0f, 0.0f}, half, 0U);
  const double a = 0.5;
  const double b = 1.0;
  const double c = 2.0;
  const double volume = 8.0 * a * b * c;
  const std::array<double, 3> expected{volume * (b * b + c * c) / 2.0, volume * (a * a + c * c) / 2.0,
                                       volume * (a * a + b * b) / 2.0};
  ASSERT_TRUE(box.has_mass_properties);
  EXPECT_NEAR(box.mass_properties.volume, volume, k_relative * volume);
  EXPECT_NEAR(box.mass_properties.mass, volume, k_relative * volume);
  for (std::size_t k = 0; k < 3; ++k) {
    EXPECT_NEAR(box.mass_properties.inertia_raw[k], expected[k], k_relative * expected[k]);
  }
}

TEST(HknpMass, CapsuleInertiaMatchesSliceIntegration) {
  const double radius = 0.5;
  const double half_length = 1.0;
  const double top = half_length + radius;
  const int steps = 400000;
  const double h = 2.0 * top / steps;
  double volume = 0.0;
  double axial = 0.0;
  double transverse = 0.0;
  for (int i = 0; i < steps; ++i) {
    const double z = -top + (i + 0.5) * h;
    const double beyond = std::max(0.0, std::fabs(z) - half_length);
    const double rho2 = radius * radius - beyond * beyond;
    const double area = std::numbers::pi * rho2;
    volume += area * h;
    axial += area * rho2 / 2.0 * h;
    transverse += area * (z * z + rho2 / 4.0) * h;
  }
  const HknpSolidMass capsule = fo4::nif::capsule_solid({0.0f, 0.0f, -1.0f}, {0.0f, 0.0f, 1.0f}, 0.5f);
  EXPECT_NEAR(capsule.volume, volume, k_relative * volume);
  EXPECT_NEAR(capsule.inertia[0][0], transverse, k_relative * transverse);
  EXPECT_NEAR(capsule.inertia[1][1], transverse, k_relative * transverse);
  EXPECT_NEAR(capsule.inertia[2][2], axial, k_relative * axial);
}

TEST(HknpMass, CapsuleWithCoincidentEndsIsASphere) {
  const HknpSolidMass capsule = fo4::nif::capsule_solid({2.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, 0.3f);
  const HknpSolidMass sphere = fo4::nif::sphere_solid({2.0f, 0.0f, 0.0f}, 0.3f);
  EXPECT_NEAR(capsule.volume, sphere.volume, k_relative * sphere.volume);
  for (std::size_t i = 0; i < 3; ++i) {
    EXPECT_NEAR(capsule.inertia[i][i], sphere.inertia[i][i], k_relative * sphere.inertia[i][i]);
  }
}

TEST(HknpMass, CapsuleMomentsAreInvariantUnderRotation) {
  const HknpSolidMass along_z = fo4::nif::capsule_solid({0.0f, 0.0f, -1.0f}, {0.0f, 0.0f, 1.0f}, 0.5f);
  const HknpSolidMass diagonal =
      fo4::nif::capsule_solid({-0.57735027f, -0.57735027f, -0.57735027f}, {0.57735027f, 0.57735027f, 0.57735027f}, 0.5f);
  const fo4::nif::HknpPrincipalAxes a = fo4::nif::principal_axes(along_z.inertia);
  const fo4::nif::HknpPrincipalAxes b = fo4::nif::principal_axes(diagonal.inertia);
  for (std::size_t k = 0; k < 3; ++k) {
    EXPECT_NEAR(b.moments[k], a.moments[k], 1e-3f * a.moments[k]);
  }
}

TEST(HknpMass, PrincipalAxesRebuildTheInputTensor) {
  const HknpMat3 input{{{2.0f, 0.5f, 0.1f}, {0.5f, 3.0f, 0.2f}, {0.1f, 0.2f, 4.0f}}};
  const fo4::nif::HknpPrincipalAxes axes = fo4::nif::principal_axes(input);
  EXPECT_LE(axes.moments[0], axes.moments[1]);
  EXPECT_LE(axes.moments[1], axes.moments[2]);
  for (std::size_t i = 0; i < 3; ++i) {
    for (std::size_t j = 0; j < 3; ++j) {
      float rebuilt = 0.0f;
      for (std::size_t k = 0; k < 3; ++k) rebuilt += axes.moments[k] * axes.axes[k][i] * axes.axes[k][j];
      EXPECT_NEAR(rebuilt, input[i][j], 1e-4f);
    }
  }
  for (std::size_t k = 0; k < 3; ++k) {
    float length = 0.0f;
    for (std::size_t i = 0; i < 3; ++i) length += axes.axes[k][i] * axes.axes[k][i];
    EXPECT_NEAR(length, 1.0f, 1e-5f);
  }
}

TEST(HknpMass, ComposeAppliesDensityAndTheStoredInertiaFactor) {
  const HknpSolidMass sphere = fo4::nif::sphere_solid({0.0f, 0.0f, 0.0f}, 1.0f);
  const fo4::nif::HknpMassProperties mass = fo4::nif::compose_mass_properties(sphere, 2.0f, 0x123456789ABCDEF0ULL);
  const double volume = sphere_volume(1.0);
  EXPECT_NEAR(mass.volume, volume, k_relative * volume);
  EXPECT_NEAR(mass.mass, 2.0 * volume, k_relative * volume * 2.0);
  const double expected = 1.5 * 2.0 * 2.0 / 5.0 * volume;
  for (std::size_t k = 0; k < 3; ++k) {
    EXPECT_NEAR(mass.inertia_raw[k], expected, k_relative * expected);
  }
  EXPECT_EQ(mass.packed_orientation, 0x123456789ABCDEF0ULL);
}

TEST(HknpMass, DynInertiaInvertsDensityAndStoredInertia) {
  const HknpSolidMass sphere = fo4::nif::sphere_solid({0.0f, 0.0f, 0.0f}, 0.5f);
  const fo4::nif::HknpVec4 identity{{0.0f, 0.0f, 0.0f, 1.0f}};
  const fo4::nif::HknpDynInertia dyn = fo4::nif::compose_dyn_inertia(sphere, 4.0f, identity);
  const double volume = sphere_volume(0.5);
  EXPECT_EQ(dyn.density, 4.0f);
  EXPECT_NEAR(dyn.mass, 4.0 * volume, k_relative * 4.0 * volume);
  EXPECT_NEAR(dyn.inverse_mass * dyn.mass, 1.0f, 1.0e-5f);
  const double stored = 1.5 * 2.0 / 5.0 * volume * 0.25;
  for (std::size_t k = 0; k < 3; ++k) {
    EXPECT_NEAR(dyn.inverse_inertia[k], 1.0 / (4.0 * stored), k_relative / (4.0 * stored));
  }
  EXPECT_EQ(dyn.orientation, identity);
}

TEST(HknpMass, RefusesNonFiniteAndNonPositiveInput) {
  const float nan = std::numeric_limits<float>::quiet_NaN();
  EXPECT_THROW(fo4::nif::sphere_solid({0.0f, 0.0f, 0.0f}, 0.0f), std::invalid_argument);
  EXPECT_THROW(fo4::nif::sphere_solid({nan, 0.0f, 0.0f}, 1.0f), std::invalid_argument);
  EXPECT_THROW(fo4::nif::capsule_solid({0.0f, 0.0f, 0.0f}, {nan, 0.0f, 0.0f}, 1.0f), std::invalid_argument);
  EXPECT_THROW(fo4::nif::capsule_solid({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, -1.0f), std::invalid_argument);
  const HknpMat3 bad{{{nan, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}};
  EXPECT_THROW(fo4::nif::principal_axes(bad), std::invalid_argument);
  const HknpSolidMass sphere = fo4::nif::sphere_solid({0.0f, 0.0f, 0.0f}, 1.0f);
  EXPECT_THROW(fo4::nif::compose_mass_properties(sphere, 0.0f, 0), std::invalid_argument);
}

TEST(HknpMass, RefusesSolidsAndBodiesWhoseValuesLeaveSinglePrecision) {
  EXPECT_THROW(fo4::nif::sphere_solid({0.0f, 0.0f, 0.0f}, 1.0e-20f), std::invalid_argument);
  EXPECT_THROW(fo4::nif::sphere_solid({0.0f, 0.0f, 0.0f}, 1.0e20f), std::invalid_argument);
  const HknpSolidMass sphere = fo4::nif::sphere_solid({0.0f, 0.0f, 0.0f}, 1.0f);
  const fo4::nif::HknpVec4 identity{{0.0f, 0.0f, 0.0f, 1.0f}};
  EXPECT_THROW(fo4::nif::compose_dyn_inertia(sphere, 1.0e38f, identity), std::invalid_argument);
  EXPECT_THROW(fo4::nif::compose_dyn_inertia(sphere, 1.0e-40f, identity), std::invalid_argument);
  EXPECT_THROW(fo4::nif::compose_mass_properties(sphere, 1.0e38f, 0), std::invalid_argument);
}

}  // namespace test_hknp_mass_suite

namespace test_hknp_mesh_decode_suite {

namespace {

using fo4::nif::HknpGlobalFixup;
using fo4::nif::HknpLocalFixup;
using fo4::nif::HknpPackfile;
using fo4::nif::HknpPackObject;
using fo4::nif::HknpShapeKind;

constexpr std::size_t k_data_sections = 0xD0;
constexpr std::size_t k_data_primitives = 0x130;
constexpr std::size_t k_data_shared_index = 0x138;
constexpr std::size_t k_data_packed = 0x140;
constexpr std::size_t k_data_shared = 0x150;
constexpr std::size_t k_data_runs = 0x158;
constexpr std::size_t k_data_size = 0x15C;
constexpr std::uint32_t k_run_material_crc = 0x12345678U;
constexpr std::uint32_t k_shape_material_crc = 0x0BADF00DU;

HknpPackObject make_object(std::string class_name, std::size_t size) {
  HknpPackObject object;
  object.class_name = std::move(class_name);
  object.bytes.assign(size, std::byte{0});
  return object;
}

void put_le(HknpPackObject& object, std::size_t offset, std::uint32_t value, std::size_t width) {
  for (std::size_t i = 0; i < width; ++i) {
    object.bytes.at(offset + i) = static_cast<std::byte>((value >> (8 * i)) & 0xFFU);
  }
}

void put_u8(HknpPackObject& object, std::size_t offset, std::uint8_t value) {
  object.bytes.at(offset) = std::byte{value};
}

void put_u16(HknpPackObject& object, std::size_t offset, std::uint16_t value) {
  put_le(object, offset, value, 2);
}

void put_u32(HknpPackObject& object, std::size_t offset, std::uint32_t value) {
  put_le(object, offset, value, 4);
}

void put_u64(HknpPackObject& object, std::size_t offset, std::uint64_t value) {
  put_u32(object, offset, static_cast<std::uint32_t>(value));
  put_u32(object, offset + 4, static_cast<std::uint32_t>(value >> 32U));
}

void put_f32(HknpPackObject& object, std::size_t offset, float value) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof bits);
  put_u32(object, offset, bits);
}

void put_vec3(HknpPackObject& object, std::size_t offset, float x, float y, float z) {
  put_f32(object, offset, x);
  put_f32(object, offset + 4, y);
  put_f32(object, offset + 8, z);
}

void put_array(HknpPackObject& object, std::size_t field, std::uint32_t count, std::size_t payload) {
  put_u32(object, field + 8, count);
  object.local.push_back(HknpLocalFixup{static_cast<std::uint32_t>(field), static_cast<std::uint32_t>(payload)});
}

void put_global(HknpPackObject& object, std::size_t source, std::size_t target) {
  object.global.push_back(HknpGlobalFixup{static_cast<std::uint32_t>(source), static_cast<std::uint32_t>(target)});
}

HknpPackfile system_with_shape(std::vector<HknpPackObject> shapes) {
  HknpPackObject root = make_object("hknpPhysicsSystemData", 0x200);
  put_array(root, 0x40, 1, 0x80);
  put_global(root, 0x80, 1);
  put_u32(root, 0x8c, 0x7fffffffU);
  HknpPackfile pack;
  pack.objects.push_back(std::move(root));
  for (auto& shape : shapes) {
    pack.objects.push_back(std::move(shape));
  }
  return pack;
}

HknpPackfile single_section_system() {
  HknpPackObject shape = make_object("hknpCompressedMeshShape", 0xA0);
  put_u32(shape, 0x18, k_shape_material_crc);
  put_global(shape, 0x20, 2);
  put_global(shape, 0x60, 4);
  HknpPackObject reference = make_object("hkReferencedObject", 0x20);
  put_global(reference, 0x10, 3);
  HknpPackObject materials = make_object("hknpBSMaterialProperties", 0x38);
  put_array(materials, 0x10, 1, 0x20);
  put_u32(materials, 0x34, k_run_material_crc);
  HknpPackObject data = make_object("hknpCompressedMeshShapeData", k_data_size);
  put_vec3(data, 0x20, 0.0f, 0.0f, 0.0f);
  put_vec3(data, 0x30, 4.0f, 4.0f, 4.0f);
  put_array(data, 0x50, 1, k_data_sections);
  put_array(data, 0x60, 2, k_data_primitives);
  put_array(data, 0x70, 1, k_data_shared_index);
  put_array(data, 0x80, 4, k_data_packed);
  put_array(data, 0x90, 1, k_data_shared);
  put_array(data, 0xA0, 1, k_data_runs);
  const std::size_t section = k_data_sections;
  put_vec3(data, section + 0x30, 1.0f, 2.0f, 3.0f);
  put_vec3(data, section + 0x3c, 0.5f, 0.25f, 0.125f);
  put_u32(data, section + 0x50, 2U);
  put_u32(data, section + 0x54, 1U);
  put_u8(data, section + 0x58, 4);
  put_u8(data, k_data_primitives + 0, 0);
  put_u8(data, k_data_primitives + 1, 1);
  put_u8(data, k_data_primitives + 2, 2);
  put_u8(data, k_data_primitives + 3, 3);
  put_u8(data, k_data_primitives + 4, 0);
  put_u8(data, k_data_primitives + 5, 1);
  put_u8(data, k_data_primitives + 6, 4);
  put_u8(data, k_data_primitives + 7, 4);
  put_u16(data, k_data_shared_index, 0);
  put_u32(data, k_data_packed + 0, 2U | (4U << 11U) | (8U << 22U));
  put_u32(data, k_data_packed + 4, 0U);
  put_u32(data, k_data_packed + 8, 4U);
  put_u32(data, k_data_packed + 12, 8U << 11U);
  put_u64(data, k_data_shared, 0x1FFFFFULL | (0x3FFFFFULL << 42U));
  put_u8(data, k_data_runs + 0, 0);
  put_u8(data, k_data_runs + 2, 0);
  put_u8(data, k_data_runs + 3, 2);
  return system_with_shape({std::move(shape), std::move(reference), std::move(materials), std::move(data)});
}

}

TEST(HknpMeshDecode, SingleSectionDecodesCodecValuesQuadTriangleAndSharedVertex) {
  const auto sys = fo4::nif::decode_hknp_system(single_section_system());
  ASSERT_EQ(sys.shapes.size(), 1U);
  const auto& shape = sys.shapes[0];
  EXPECT_EQ(shape.kind, HknpShapeKind::compressed_mesh);
  EXPECT_EQ(shape.aabb_max, (fo4::nif::HknpVec3{4.0f, 4.0f, 4.0f}));
  ASSERT_EQ(shape.mesh_vertices.size(), 5U);
  EXPECT_EQ(shape.mesh_vertices[0], (fo4::nif::HknpVec3{2.0f, 3.0f, 4.0f}));
  EXPECT_EQ(shape.mesh_vertices[1], (fo4::nif::HknpVec3{1.0f, 2.0f, 3.0f}));
  EXPECT_EQ(shape.mesh_vertices[2], (fo4::nif::HknpVec3{3.0f, 2.0f, 3.0f}));
  EXPECT_EQ(shape.mesh_vertices[3], (fo4::nif::HknpVec3{1.0f, 4.0f, 3.0f}));
  EXPECT_EQ(shape.mesh_vertices[4], (fo4::nif::HknpVec3{4.0f, 0.0f, 4.0f}));
  ASSERT_EQ(shape.mesh_triangles.size(), 2U);
  EXPECT_TRUE(shape.mesh_triangles[0].quad);
  EXPECT_EQ(shape.mesh_triangles[0].indices, (std::array<std::uint32_t, 4>{0, 1, 2, 3}));
  EXPECT_FALSE(shape.mesh_triangles[1].quad);
  EXPECT_EQ(shape.mesh_triangles[1].indices, (std::array<std::uint32_t, 4>{0, 1, 4, 0}));
  EXPECT_EQ(shape.mesh_triangles[0].material_crc, k_run_material_crc);
  EXPECT_EQ(shape.mesh_triangles[1].material_crc, k_run_material_crc);
  EXPECT_EQ(shape.mesh_material_table, (std::vector<std::uint32_t>{k_run_material_crc}));
  EXPECT_EQ(shape.mesh_section_counts, (std::vector<std::uint32_t>{2U}));
}

TEST(HknpMeshDecode, CompressedMeshWithoutDataIsListedAsUnsupported) {
  HknpPackObject shape = make_object("hknpCompressedMeshShape", 0xA0);
  const auto sys = fo4::nif::decode_hknp_system(system_with_shape({shape}));
  EXPECT_TRUE(sys.shapes.empty());
  ASSERT_EQ(sys.unsupported.size(), 1U);
  EXPECT_EQ(sys.unsupported[0].class_name, "hknpCompressedMeshShape");
  EXPECT_EQ(sys.unsupported[0].object, 1U);
}

TEST(HknpMeshDecode, TruncatedMeshDataRaisesParseError) {
  for (const std::size_t length : {std::size_t{0x20}, std::size_t{0x90}, k_data_sections, k_data_primitives,
                                   k_data_runs}) {
    auto pack = single_section_system();
    pack.objects[4].bytes.resize(length);
    EXPECT_THROW(fo4::nif::decode_hknp_system(pack), fo4::parse_error) << "truncated to " << length << " bytes";
  }
}

TEST(HknpMeshDecode, SectionPackedRangePastTheArrayRaisesParseError) {
  auto out_of_range_section = single_section_system();
  put_u8(out_of_range_section.objects[4], k_data_sections + 0x58, 5);
  EXPECT_THROW(fo4::nif::decode_hknp_system(out_of_range_section), fo4::parse_error);
}

TEST(HknpMeshDecode, BodyKeepsItsQualityAndSlotAndTakesTheShapeCrc) {
  auto pack = single_section_system();
  put_u8(pack.objects[0], 0x90, 4);
  put_u16(pack.objects[0], 0x92, 0x0102);
  const auto sys = fo4::nif::decode_hknp_system(pack);
  ASSERT_EQ(sys.bodies.size(), 1U);
  EXPECT_EQ(sys.bodies[0].quality, 4);
  EXPECT_EQ(sys.bodies[0].material_slot, 0x0102);
  EXPECT_EQ(sys.bodies[0].resolved_material_crc, k_shape_material_crc);
}

TEST(HknpMeshDecode, UnresolvedSharedValueListsTheShapeAsUnsupported) {
  auto unresolved = single_section_system();
  put_u16(unresolved.objects[4], k_data_shared_index, 7);
  const auto sys = fo4::nif::decode_hknp_system(unresolved);
  EXPECT_TRUE(sys.shapes.empty());
  ASSERT_EQ(sys.unsupported.size(), 1U);
  EXPECT_EQ(sys.unsupported[0].class_name, "hknpCompressedMeshShape");
}

TEST(HknpMeshDecode, BadMaterialRunsRaiseParseError) {
  auto bad_material = single_section_system();
  put_u8(bad_material.objects[4], k_data_runs, 1);
  EXPECT_THROW(fo4::nif::decode_hknp_system(bad_material), fo4::parse_error);
  auto short_run = single_section_system();
  put_u8(short_run.objects[4], k_data_runs + 3, 1);
  EXPECT_THROW(fo4::nif::decode_hknp_system(short_run), fo4::parse_error);
}

}  // namespace test_hknp_mesh_decode_suite

namespace test_hknp_ragdoll_encode_suite {

using namespace fo4::test::hknp;

namespace {

using fo4::nif::HknpClassName;
using fo4::nif::HknpPackfile;
using fo4::nif::HknpSystem;

constexpr std::size_t k_root_size = 0x90;
constexpr std::size_t k_skeleton_size = 0x88;
constexpr std::size_t k_ragdoll_constraint_size = 416;

std::vector<HknpClassName> ragdoll_classes() {
  return {{3700367531U, "hknpRagdollData"},
          {1948160018U, "hknpSphereShape"},
          {3078430774U, "hkpRagdollConstraintData"},
          {1374314554U, "hkpLimitedHingeConstraintData"},
          {339596288U, "hkpPositionConstraintMotor"},
          {4274114267U, "hkaSkeleton"},
          {3288630727U, "hknpBreakableConstraintData"}};
}

HknpSystem ragdoll_kit(std::size_t bodies, std::size_t bones) {
  HknpSystem sys;
  sys.root_class = "hknpRagdollData";
  sys.packfile.classes = ragdoll_classes();
  sys.packfile.objects.push_back(make_object("hknpRagdollData", k_root_size));
  for (std::size_t b = 0; b < bodies; ++b) {
    sys.packfile.objects.push_back(make_sphere(0.1f + 0.05f * static_cast<float>(b)));
  }
  for (std::size_t k = 1; k < bones; ++k) {
    sys.packfile.objects.push_back(make_object("hkpRagdollConstraintData", k_ragdoll_constraint_size));
  }
  sys.skeleton_object = sys.packfile.objects.size();
  sys.packfile.objects.push_back(make_object("hkaSkeleton", k_skeleton_size));

  for (std::size_t b = 0; b < bodies; ++b) {
    fo4::nif::HknpBody body;
    body.shape_object = 1 + b;
    body.motion_index = static_cast<std::uint32_t>(b);
    body.material_slot = static_cast<std::uint16_t>(bodies - 1 - b);
    body.friction = 0.25f * static_cast<float>(1 + b % 3);
    body.static_friction = body.friction;
    body.restitution = 0.5f;
    body.packed_filter = 0x00080000U + static_cast<std::uint32_t>(b);
    body.flags = 0x80U;
    body.position = {static_cast<float>(b), 2.0f * static_cast<float>(b), 3.0f};
    body.position_w = 0.5f * static_cast<float>(b);
    sys.bodies.push_back(body);

    fo4::nif::HknpDynMotion motion;
    motion.gravity_factor = 1.0f;
    motion.max_linear_velocity = 104.375f;
    motion.max_angular_velocity = 31.5703125f;
    motion.linear_damping = 0.125f;
    motion.angular_damping = 0.0625f;
    sys.motions.push_back(motion);

    fo4::nif::HknpDynInertia inertia;
    inertia.inverse_mass = 0.5f;
    inertia.density = 2.0f;
    inertia.inverse_inertia = {1.0f, 2.0f, 3.0f};
    inertia.inverse_inertia_w = 1.0f;
    inertia.center = {0.25f, 0.5f, 0.75f};
    inertia.center_w = 0.0f;
    inertia.motion_properties_id = static_cast<std::uint16_t>(b);
    sys.inertias.push_back(inertia);
  }

  for (std::size_t k = 0; k < bones; ++k) {
    fo4::nif::HknpBone bone;
    bone.parent = k == 0 ? -1 : static_cast<int>(k) - 1;
    bone.translation = {0.5f * static_cast<float>(k), 0.0f, 0.0f};
    bone.translation_w = 0.25f * static_cast<float>(k);
    bone.scale_w = k % 2 == 0 ? 1.0f : 0.0f;
    bone.lock_translation = k % 2 == 1;
    sys.bones.push_back(bone);
    sys.bone_to_body.push_back(static_cast<std::int32_t>(bodies - 1 - k));
  }

  for (std::size_t k = 1; k < bones; ++k) {
    fo4::nif::HknpConstraint constraint;
    constraint.kind = "hkpRagdollConstraintData";
    constraint.object = bodies + k;
    constraint.binding_object = constraint.object;
    constraint.child_body = sys.bone_to_body[k];
    constraint.parent_body = sys.bone_to_body[k - 1];
    constraint.friction = 0.5f;
    constraint.twist = {true, -0.5f, 0.5f, 0.25f};
    sys.constraints.push_back(constraint);
  }

  for (std::size_t b = 0; b < bodies; ++b) sys.referenced_objects.push_back(1 + (bodies - 1 - b));
  return sys;
}

std::vector<std::byte> written(const HknpSystem& sys) {
  return fo4::nif::write_hknp_packfile(fo4::nif::encode_hknp_ragdoll(sys));
}

HknpSystem decoded(const std::vector<std::byte>& bytes) {
  return fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(bytes));
}

void expect_kit_round_trips(std::size_t bodies, std::size_t bones) {
  const auto sys = ragdoll_kit(bodies, bones);
  const auto bytes = written(sys);
  const auto back = decoded(bytes);
  ASSERT_EQ(back.bodies.size(), bodies);
  ASSERT_EQ(back.bones.size(), bones);
  ASSERT_EQ(back.constraints.size(), bones - 1);
  EXPECT_EQ(back.bone_to_body, sys.bone_to_body);
  EXPECT_EQ(back.referenced_objects, sys.referenced_objects);
  EXPECT_EQ(back.motions.size(), bodies);
  EXPECT_EQ(back.inertias.size(), bodies);
  for (std::size_t b = 0; b < bodies; ++b) {
    EXPECT_EQ(back.bodies[b].material_slot, sys.bodies[b].material_slot) << "body " << b;
    EXPECT_FLOAT_EQ(back.bodies[b].friction, sys.bodies[b].friction) << "body " << b;
    EXPECT_FLOAT_EQ(back.bodies[b].static_friction, sys.bodies[b].static_friction) << "body " << b;
    EXPECT_FLOAT_EQ(back.bodies[b].position_w, sys.bodies[b].position_w) << "body " << b;
    EXPECT_EQ(back.bodies[b].motion_index, static_cast<std::uint32_t>(b)) << "body " << b;
  }
  for (std::size_t k = 0; k < bones; ++k) {
    EXPECT_EQ(back.bones[k].parent, sys.bones[k].parent) << "bone " << k;
    EXPECT_FLOAT_EQ(back.bones[k].translation_w, sys.bones[k].translation_w) << "bone " << k;
    EXPECT_FLOAT_EQ(back.bones[k].scale_w, sys.bones[k].scale_w) << "bone " << k;
    EXPECT_EQ(back.bones[k].lock_translation, sys.bones[k].lock_translation) << "bone " << k;
  }
  for (std::size_t k = 0; k + 1 < bones; ++k) {
    EXPECT_EQ(back.constraints[k].child_body, sys.constraints[k].child_body) << "constraint " << k;
    EXPECT_EQ(back.constraints[k].parent_body, sys.constraints[k].parent_body) << "constraint " << k;
  }
  EXPECT_EQ(fo4::nif::write_hknp_packfile(fo4::nif::encode_hknp_ragdoll(back)), bytes);
}

}

TEST(HknpRagdollEncode, SkeletonRefKitWithMoreBodiesThanBonesRoundTrips) {
  expect_kit_round_trips(48, 11);
}

TEST(HknpRagdollEncode, SentryBodyPartKitWithMoreBodiesThanBonesRoundTrips) {
  expect_kit_round_trips(24, 9);
}

TEST(HknpRagdollEncode, TurretMountedKitWithMoreBodiesThanBonesRoundTrips) {
  expect_kit_round_trips(5, 4);
}

TEST(HknpRagdollEncode, StaticTurretBodyWithAnInertiaButNoMotionRoundTrips) {
  auto sys = ragdoll_kit(2, 2);
  sys.motions.resize(1);
  sys.inertias[0].motion_properties_id = 0xFFFFU;
  sys.inertias[0].inverse_mass = 0.0f;
  sys.inertias[0].inverse_inertia = {0.0f, 0.0f, 0.0f};
  sys.inertias[0].inverse_inertia_w = 0.0f;
  sys.inertias[0].center = {0.0f, 0.0f, 0.0f};
  sys.inertias[0].center_w = 0.0f;
  sys.inertias[1].motion_properties_id = 0U;
  const auto back = decoded(written(sys));
  ASSERT_EQ(back.motions.size(), 1U);
  ASSERT_EQ(back.inertias.size(), 2U);
  EXPECT_EQ(back.inertias[0].motion_properties_id, 0xFFFFU);
  EXPECT_FLOAT_EQ(back.inertias[0].inverse_inertia_w, 0.0f);
  EXPECT_EQ(back.inertias[1].motion_properties_id, 0U);
  EXPECT_FLOAT_EQ(back.inertias[1].inverse_mass, 0.5f);
}

TEST(HknpRagdollEncode, BreakableBindingKeepsItsWrapperAndThreshold) {
  auto sys = ragdoll_kit(2, 2);
  auto wrapper = make_object("hknpBreakableConstraintData", 48);
  put_global(wrapper, 0x18, 3);
  sys.packfile.objects.push_back(std::move(wrapper));
  sys.constraints[0].breakable = true;
  sys.constraints[0].break_threshold = 0.25f;
  sys.constraints[0].binding_object = sys.packfile.objects.size() - 1;
  const auto back = decoded(written(sys));
  ASSERT_EQ(back.constraints.size(), 1U);
  EXPECT_TRUE(back.constraints[0].breakable);
  EXPECT_FLOAT_EQ(back.constraints[0].break_threshold, 0.25f);
  EXPECT_EQ(back.constraints[0].object, 3U);
  EXPECT_EQ(back.constraints[0].binding_object, 5U);
  EXPECT_EQ(back.constraints[0].kind, "hkpRagdollConstraintData");
}

TEST(HknpRagdollEncode, FrictionIsRoundedToTheNearestBfloat16) {
  auto sys = ragdoll_kit(1, 1);
  sys.bodies[0].friction = 0.4f;
  sys.bodies[0].static_friction = 0.4f;
  const auto back = decoded(written(sys));
  ASSERT_EQ(back.bodies.size(), 1U);
  EXPECT_FLOAT_EQ(back.bodies[0].friction, 0.400390625f);
  EXPECT_TRUE(back.constraints.empty());
}

TEST(HknpRagdollEncode, RefusesMaterialIdsThatAreNotAPermutationOfTheBodies) {
  auto sys = ragdoll_kit(3, 2);
  sys.bodies[1].material_slot = sys.bodies[0].material_slot;
  EXPECT_THROW(fo4::nif::encode_hknp_ragdoll(sys), std::invalid_argument);
}

TEST(HknpRagdollEncode, RefusesABoneToBodyMapThatDoesNotMatchTheBones) {
  auto sys = ragdoll_kit(3, 2);
  sys.bone_to_body.pop_back();
  EXPECT_THROW(fo4::nif::encode_hknp_ragdoll(sys), std::invalid_argument);
}

}  // namespace test_hknp_ragdoll_encode_suite
