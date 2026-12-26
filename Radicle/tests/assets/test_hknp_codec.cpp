#include "fo4/core/error.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "hknp_test_support.hpp"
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
#include <utility>
#include <vector>

namespace test_hknp_decode_suite {

using fo4::nif::HknpPackfile;
using fo4::nif::HknpPackObject;
using namespace fo4::test::hknp;

namespace {

constexpr std::size_t k_data_section_header = 0x40 + 2 * 0x40;

HknpPackfile two_object_packfile() {
  HknpPackfile pack;
  pack.classes = {{0x00C0FFEEu, "hknpPhysicsSystemData"}, {0x0BADF00Du, "hkRefCountedProperties"}};
  HknpPackObject root;
  root.class_name = "hknpPhysicsSystemData";
  root.bytes.assign(32, std::byte{0x11});
  root.local.push_back({0x10, 0x18});
  root.global.push_back({0x08, 1});
  HknpPackObject props;
  props.class_name = "hkRefCountedProperties";
  props.bytes.assign(16, std::byte{0x22});
  pack.objects = {root, props};
  return pack;
}

std::uint32_t read_u32(const std::vector<std::byte>& bytes, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + i])) << (8 * i);
  }
  return value;
}

void write_u32(std::vector<std::byte>& bytes, std::size_t offset, std::uint32_t value) {
  for (std::size_t i = 0; i < 4; ++i) bytes[offset + i] = static_cast<std::byte>((value >> (8 * i)) & 0xFFu);
}

std::size_t data_start(const std::vector<std::byte>& bytes) {
  return read_u32(bytes, k_data_section_header + 0x14);
}

std::size_t data_table(const std::vector<std::byte>& bytes, std::size_t field) {
  return data_start(bytes) + read_u32(bytes, k_data_section_header + field);
}

}

TEST(HknpPackfile, RebuildsAStoredPackfileByteForByte) {
  const auto bytes = fo4::nif::write_hknp_packfile(two_object_packfile());
  const auto pack = fo4::nif::read_hknp_packfile(bytes);
  ASSERT_EQ(pack.objects.size(), 2U);
  EXPECT_EQ(pack.objects[0].class_name, "hknpPhysicsSystemData");
  ASSERT_EQ(pack.objects[0].local.size(), 1U);
  EXPECT_EQ(pack.objects[0].local[0].source, 0x10U);
  EXPECT_EQ(pack.objects[0].local[0].target, 0x18U);
  ASSERT_EQ(pack.objects[0].global.size(), 1U);
  EXPECT_EQ(pack.objects[0].global[0].object, 1U);
  EXPECT_EQ(pack.objects[1].class_name, "hkRefCountedProperties");
  EXPECT_EQ(pack.objects[1].bytes.size(), 16U);
  EXPECT_EQ(fo4::nif::write_hknp_packfile(pack), bytes);
}

TEST(HknpPackfile, KeepsAReservedGlobalFixupSpan) {
  auto pack = two_object_packfile();
  pack.global_fixup_bytes = 48;
  const auto bytes = fo4::nif::write_hknp_packfile(pack);
  const auto back = fo4::nif::read_hknp_packfile(bytes);
  EXPECT_EQ(back.global_fixup_bytes, 48U);
  EXPECT_EQ(fo4::nif::write_hknp_packfile(back), bytes);
}

TEST(HknpPackfile, RejectsEveryTruncatedPrefix) {
  const auto bytes = fo4::nif::write_hknp_packfile(two_object_packfile());
  for (std::size_t length = 0; length < bytes.size(); ++length) {
    const std::vector<std::byte> prefix(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(length));
    nif_build::expect_parse_error([&] { fo4::nif::read_hknp_packfile(prefix); }, "");
  }
}

TEST(HknpPackfile, RejectsAPayloadWithoutThePackfileMagic) {
  const std::vector<std::byte> bytes(0x100, std::byte{0});
  nif_build::expect_parse_error([&] { fo4::nif::read_hknp_packfile(bytes); }, "not a Havok binary packfile");
}

TEST(HknpPackfile, RejectsALocalFixupTargetOutsideItsObject) {
  auto bytes = fo4::nif::write_hknp_packfile(two_object_packfile());
  write_u32(bytes, data_table(bytes, 0x18) + 4, 0x40U);
  nif_build::expect_parse_error([&] { fo4::nif::read_hknp_packfile(bytes); },
                                "local fixup target lies outside its object");
}

TEST(HknpPackfile, RejectsAGlobalFixupThatIsNotAnObjectStart) {
  auto bytes = fo4::nif::write_hknp_packfile(two_object_packfile());
  write_u32(bytes, data_table(bytes, 0x1C) + 8, 4U);
  nif_build::expect_parse_error([&] { fo4::nif::read_hknp_packfile(bytes); },
                                "global fixup target is not an object start");
}

TEST(HknpPackfile, RejectsAnObjectNamingNoClass) {
  auto bytes = fo4::nif::write_hknp_packfile(two_object_packfile());
  write_u32(bytes, data_table(bytes, 0x20) + 8, 0x7777u);
  nif_build::expect_parse_error([&] { fo4::nif::read_hknp_packfile(bytes); },
                                "object names no class in the class table");
}

TEST(HknpPackfile, RejectsASectionRangePastTheEnd) {
  auto bytes = fo4::nif::write_hknp_packfile(two_object_packfile());
  write_u32(bytes, k_data_section_header + 0x20, 0xFFFFFFF0u);
  nif_build::expect_parse_error([&] { fo4::nif::read_hknp_packfile(bytes); },
                                "packfile data section ranges are out of order or past its end");
}

TEST(HknpPackfile, RejectsTrailingBytesAfterThePackfile) {
  auto bytes = fo4::nif::write_hknp_packfile(two_object_packfile());
  bytes.push_back(std::byte{0});
  nif_build::expect_parse_error([&] { fo4::nif::read_hknp_packfile(bytes); },
                                "packfile size does not match its data section");
}

TEST(HknpPackfile, RejectsAClassTableThatNamesOneClassTwice) {
  auto pack = two_object_packfile();
  pack.classes.push_back({0x1234u, "hknpPhysicsSystemData"});
  const auto bytes = fo4::nif::write_hknp_packfile(pack);
  nif_build::expect_parse_error([&] { fo4::nif::read_hknp_packfile(bytes); }, "class table names a class twice");
}

TEST(HknpDecode, ConvexPolytopeKeepsItsVerticesPlanesAndFaces) {
  HknpPackObject shape = make_object("hknpConvexPolytopeShape", 0x100);
  put_f32(shape, 0x14, 0.04f);
  put_array(shape, 0x30, 4, 0x60);
  put_vec3(shape, 0x60, 0.0f, 0.0f, 0.0f);
  put_vec3(shape, 0x70, 1.0f, 0.0f, 0.0f);
  put_vec3(shape, 0x80, 0.0f, 1.0f, 0.0f);
  put_vec3(shape, 0x90, 0.0f, 0.0f, 1.0f);
  put_array(shape, 0x40, 1, 0xA0);
  put_vec3(shape, 0xA0, 0.0f, 0.0f, 1.0f);
  put_f32(shape, 0xAC, -0.5f);
  put_array(shape, 0x44, 1, 0xB0);
  put_u16(shape, 0xB0, 0);
  put_u8(shape, 0xB2, 3);
  put_array(shape, 0x48, 3, 0xC0);
  put_u8(shape, 0xC0, 0);
  put_u8(shape, 0xC1, 1);
  put_u8(shape, 0xC2, 2);
  const auto sys = fo4::nif::decode_hknp_system(system_with_body({shape}));
  ASSERT_EQ(sys.shapes.size(), 1U);
  const auto& decoded = sys.shapes[0];
  EXPECT_EQ(decoded.kind, fo4::nif::HknpShapeKind::convex);
  ASSERT_EQ(decoded.vertices.size(), 4U);
  EXPECT_EQ(decoded.vertices[3], (fo4::nif::HknpVec3{0.0f, 0.0f, 1.0f}));
  ASSERT_EQ(decoded.planes.size(), 1U);
  EXPECT_FLOAT_EQ(decoded.planes[0][3], -0.5f);
  ASSERT_EQ(decoded.faces.size(), 1U);
  EXPECT_EQ(decoded.faces[0], (std::vector<std::uint8_t>{0, 1, 2}));
  EXPECT_FLOAT_EQ(decoded.convex_radius, 0.04f);
}

TEST(HknpDecode, SphereKeepsItsCentreAndRadius) {
  const auto sys = fo4::nif::decode_hknp_system(system_with_body({make_sphere(0.5f, 2.0f, 3.0f, 4.0f)}));
  ASSERT_EQ(sys.shapes.size(), 1U);
  const auto& shape = sys.shapes[0];
  EXPECT_EQ(shape.kind, fo4::nif::HknpShapeKind::sphere);
  EXPECT_EQ(shape.point_a, (fo4::nif::HknpVec3{2.0f, 3.0f, 4.0f}));
  EXPECT_FLOAT_EQ(shape.radius, 0.5f);
  EXPECT_TRUE(shape.vertices.empty());
}

TEST(HknpDecode, CapsuleKeepsItsEndPointsAndOuterRadius) {
  HknpPackObject shape = make_object("hknpCapsuleShape", 0x70);
  put_f32(shape, 0x14, 0.9801f);
  put_vec3(shape, 0x50, 0.0f, 0.0f, 0.0f);
  put_vec3(shape, 0x60, 0.0f, 0.0f, 2.0f);
  const auto sys = fo4::nif::decode_hknp_system(system_with_body({shape}));
  ASSERT_EQ(sys.shapes.size(), 1U);
  EXPECT_EQ(sys.shapes[0].kind, fo4::nif::HknpShapeKind::capsule);
  EXPECT_EQ(sys.shapes[0].point_a, (fo4::nif::HknpVec3{0.0f, 0.0f, 0.0f}));
  EXPECT_EQ(sys.shapes[0].point_b, (fo4::nif::HknpVec3{0.0f, 0.0f, 2.0f}));
  EXPECT_FLOAT_EQ(sys.shapes[0].radius, 1.0f);
}

TEST(HknpDecode, CompoundKeepsAnUnsupportedChildAndItsSiblings) {
  HknpPackObject compound = make_object("hknpStaticCompoundShape", 0x180);
  put_local(compound, 0x60, 0x80);
  put_u32(compound, 0x68, 2);
  put_global(compound, 0xD0, 2);
  put_global(compound, 0x150, 3);
  HknpPackObject height_field = make_object("hknpHeightFieldShape", 0x20);
  HknpPackObject scaled = make_object("hknpScaledConvexShape", 0x50);
  put_vec3(scaled, 0x40, 2.0f, 2.0f, 2.0f);
  put_global(scaled, 0x30, 4);
  const auto sys = fo4::nif::decode_hknp_system(system_with_body({compound, height_field, scaled, make_sphere(0.25f)}));
  ASSERT_EQ(sys.unsupported.size(), 1U);
  EXPECT_EQ(sys.unsupported[0].class_name, "hknpHeightFieldShape");
  EXPECT_EQ(sys.unsupported[0].object, 2U);
  ASSERT_EQ(sys.bodies.size(), 1U);
  const auto& shape = sys.shapes[static_cast<std::size_t>(sys.bodies[0].shape)];
  EXPECT_EQ(shape.kind, fo4::nif::HknpShapeKind::compound);
  ASSERT_EQ(shape.instances.size(), 2U);
  EXPECT_EQ(shape.instances[0].child_object, 2U);
  EXPECT_EQ(shape.instances[0].shape, -1);
  ASSERT_NE(shape.instances[1].shape, -1);
  const auto& wrapper = sys.shapes[static_cast<std::size_t>(shape.instances[1].shape)];
  EXPECT_EQ(wrapper.kind, fo4::nif::HknpShapeKind::scaled_convex);
  EXPECT_FLOAT_EQ(wrapper.scale[0], 2.0f);
  ASSERT_NE(wrapper.child, -1);
  EXPECT_EQ(sys.shapes[static_cast<std::size_t>(wrapper.child)].kind, fo4::nif::HknpShapeKind::sphere);
}

TEST(HknpDecode, ConvexShapeCarriesItsMassProperties) {
  HknpPackObject shape = make_object("hknpConvexShape", 0x40);
  put_array(shape, 0x30, 0, 0x60);
  put_global(shape, 0x20, 2);
  HknpPackObject reference = make_object("hkRefCountedProperties", 0x20);
  put_global(reference, 0x10, 3);
  HknpPackObject mass = make_object("hknpShapeMassProperties", 0x30);
  put_u16(mass, 0x10, 0x4000);
  put_u16(mass, 0x12, 0);
  put_u16(mass, 0x14, 0);
  put_u16(mass, 0x16, 0x3000);
  put_u16(mass, 0x18, 0x4000);
  put_u16(mass, 0x1a, 0x4000);
  put_u16(mass, 0x1c, 0x4000);
  put_u16(mass, 0x1e, 0x3000);
  put_f32(mass, 0x28, 3.0f);
  put_f32(mass, 0x2c, 2.0f);
  const auto sys = fo4::nif::decode_hknp_system(system_with_body({shape, reference, mass}));
  ASSERT_EQ(sys.shapes.size(), 1U);
  const auto& decoded = sys.shapes[0];
  ASSERT_TRUE(decoded.has_mass_properties);
  EXPECT_FLOAT_EQ(decoded.mass_properties.center[0], 0.5f);
  EXPECT_FLOAT_EQ(decoded.mass_properties.inertia_raw[1], 0.5f);
  EXPECT_FLOAT_EQ(decoded.mass_properties.volume, 2.0f);
  EXPECT_FLOAT_EQ(decoded.mass_properties.mass, 3.0f);
}

TEST(HknpDecode, BodyTakesItsMotionAndPropertyRecords) {
  auto pack = system_with_body({make_sphere(0.5f)});
  auto& root = pack.objects[0];
  put_u32(root, 0x8c, 0);
  put_local(root, 0x20, 0x100);
  put_u32(root, 0x28, 1);
  put_local(root, 0x30, 0x140);
  put_u32(root, 0x38, 1);
  put_local(root, 0x10, 0x180);
  put_u32(root, 0x18, 1);
  put_f32(root, 0x108, 0.5f);
  put_f32(root, 0x144, 0.25f);
  put_f32(root, 0x148, 2.0f);
  put_vec3(root, 0x160, 0.1f, 0.2f, 0.3f);
  put_u16(root, 0x192, 0x3F00);
  put_u16(root, 0x196, 0x3E80);
  put_u32(root, 0x18c, 0x200000U);
  put_u8(root, 0x190, 2);
  const auto sys = fo4::nif::decode_hknp_system(pack);
  ASSERT_EQ(sys.bodies.size(), 1U);
  EXPECT_TRUE(sys.bodies[0].dynamic);
  EXPECT_EQ(sys.bodies[0].motion_index, 0U);
  EXPECT_FLOAT_EQ(sys.bodies[0].friction, 0.5f);
  EXPECT_FLOAT_EQ(sys.bodies[0].restitution, 0.25f);
  EXPECT_EQ(sys.bodies[0].material_flags, 0x200000U);
  EXPECT_EQ(sys.bodies[0].trigger_type, 2U);
  ASSERT_EQ(sys.motions.size(), 1U);
  EXPECT_FLOAT_EQ(sys.motions[0].gravity_factor, 0.5f);
  ASSERT_EQ(sys.inertias.size(), 1U);
  EXPECT_FLOAT_EQ(sys.inertias[0].inverse_mass, 0.25f);
  EXPECT_FLOAT_EQ(sys.inertias[0].mass, 4.0f);
  EXPECT_FLOAT_EQ(sys.inertias[0].density, 2.0f);
  EXPECT_FLOAT_EQ(sys.inertias[0].inverse_inertia[2], 0.3f);
}

TEST(HknpDecode, ConstraintBindingsDecodeFramesLimitsAndBreakableWrappers) {
  HknpPackObject root = make_object("hknpRagdollData", 0x200);
  put_local(root, 0x50, 0x100);
  put_u32(root, 0x58, 2);
  put_global(root, 0x100, 1);
  put_u32(root, 0x108, 1);
  put_u32(root, 0x10c, 0);
  put_global(root, 0x118, 2);
  put_u32(root, 0x120, 2);
  put_u32(root, 0x124, 0);
  HknpPackObject hinge = make_object("hkpLimitedHingeConstraintData", 0x100);
  put_u16(hinge, 0x20, 0x02);
  put_vec3(hinge, 0x30, 1.0f, 0.0f, 0.0f);
  put_vec3(hinge, 0x60, 0.0f, 0.0f, 0.0f);
  put_vec3(hinge, 0xA0, 0.0f, 0.0f, 0.5f);
  put_u16(hinge, 0xB0, 0x0e);
  put_f32(hinge, 0xB4, -0.5f);
  put_f32(hinge, 0xB8, 1.0f);
  put_f32(hinge, 0xBC, 1.0f);
  HknpPackObject wrapper = make_object("hknpBreakableConstraintData", 0x40);
  put_global(wrapper, 0x30, 1);
  put_f32(wrapper, 0x20, 0.01f);
  HknpPackfile pack;
  pack.objects = {root, hinge, wrapper};
  const auto sys = fo4::nif::decode_hknp_system(pack);
  ASSERT_EQ(sys.constraints.size(), 2U);
  const auto& plain = sys.constraints[0];
  EXPECT_EQ(plain.kind, "hkpLimitedHingeConstraintData");
  EXPECT_EQ(plain.child_body, 1);
  EXPECT_EQ(plain.parent_body, 0);
  EXPECT_TRUE(plain.has_frames);
  EXPECT_EQ(plain.rotation_a[0], (fo4::nif::HknpVec3{1.0f, 0.0f, 0.0f}));
  EXPECT_EQ(plain.pivot_b, (fo4::nif::HknpVec3{0.0f, 0.0f, 0.5f}));
  EXPECT_TRUE(plain.hinge.present);
  EXPECT_FLOAT_EQ(plain.hinge.min, -0.5f);
  EXPECT_FLOAT_EQ(plain.hinge.max, 1.0f);
  EXPECT_FALSE(plain.breakable);
  EXPECT_EQ(plain.unread_atom, 0U);
  const auto& broken = sys.constraints[1];
  EXPECT_TRUE(broken.breakable);
  EXPECT_FLOAT_EQ(broken.break_threshold, 0.01f);
  EXPECT_EQ(broken.object, 1U);
  EXPECT_EQ(broken.kind, "hkpLimitedHingeConstraintData");
  EXPECT_EQ(broken.child_body, 2);
  EXPECT_FLOAT_EQ(broken.hinge.min, -0.5f);
}

TEST(HknpDecode, SkeletonKeepsParentsAndReferencePose) {
  HknpPackObject root = make_object("hknpRagdollData", 0x200);
  HknpPackObject skeleton = make_object("hkaSkeleton", 0x100);
  put_local(skeleton, 0x18, 0x40);
  put_u32(skeleton, 0x20, 2);
  put_u16(skeleton, 0x40, 0xFFFF);
  put_u16(skeleton, 0x42, 0);
  put_local(skeleton, 0x38, 0x80);
  put_vec3(skeleton, 0x80, 1.0f, 2.0f, 3.0f);
  put_f32(skeleton, 0x9C, 1.0f);
  put_vec3(skeleton, 0xA0, 1.0f, 1.0f, 1.0f);
  put_vec3(skeleton, 0xB0, 4.0f, 5.0f, 6.0f);
  put_f32(skeleton, 0xCC, 1.0f);
  put_vec3(skeleton, 0xD0, 1.0f, 1.0f, 1.0f);
  HknpPackfile pack;
  pack.objects = {root, skeleton};
  const auto sys = fo4::nif::decode_hknp_system(pack);
  ASSERT_EQ(sys.bones.size(), 2U);
  EXPECT_EQ(sys.bones[0].parent, -1);
  EXPECT_EQ(sys.bones[1].parent, 0);
  EXPECT_EQ(sys.bones[0].translation, (fo4::nif::HknpVec3{1.0f, 2.0f, 3.0f}));
  EXPECT_EQ(sys.bones[1].translation, (fo4::nif::HknpVec3{4.0f, 5.0f, 6.0f}));
  EXPECT_FLOAT_EQ(sys.bones[1].rotation[3], 1.0f);
}

TEST(HknpDecode, SkeletonWithBonesButNoParentArrayRaisesParseError) {
  HknpPackObject root = make_object("hknpRagdollData", 0x200);
  HknpPackObject skeleton = make_object("hkaSkeleton", 0x100);
  put_u32(skeleton, 0x20, 2);
  HknpPackfile pack;
  pack.objects = {root, skeleton};
  EXPECT_THROW(fo4::nif::decode_hknp_system(pack), fo4::parse_error);
}

TEST(HknpDecode, TruncatedShapeObjectRaisesParseError) {
  for (const std::size_t length : {std::size_t{0}, std::size_t{0x20}, std::size_t{0x40}, std::size_t{0x80},
                                   std::size_t{0x90}}) {
    HknpPackObject shape = make_sphere(0.5f);
    shape.bytes.resize(length);
    const auto pack = system_with_body({shape});
    EXPECT_THROW(fo4::nif::decode_hknp_system(pack), fo4::parse_error) << "truncated to " << length << " bytes";
  }
}

TEST(HknpDecode, FixupsOutsideTheirObjectRaiseParseError) {
  auto local_past_end = system_with_body({make_sphere(0.5f)});
  local_past_end.objects[0].local[0].target = 0x300;
  EXPECT_THROW(fo4::nif::decode_hknp_system(local_past_end), fo4::parse_error);
  auto global_to_nothing = system_with_body({make_sphere(0.5f)});
  global_to_nothing.objects[0].global[0].object = 9;
  EXPECT_THROW(fo4::nif::decode_hknp_system(global_to_nothing), fo4::parse_error);
}

TEST(HknpDecode, ScaledShapeChainDeeperThanTheCapRaisesParseError) {
  std::vector<HknpPackObject> shapes;
  for (std::size_t k = 0; k < 64; ++k) {
    HknpPackObject scaled = make_object("hknpScaledConvexShape", 0x50);
    put_vec3(scaled, 0x40, 1.0f, 1.0f, 1.0f);
    put_global(scaled, 0x30, k + 2);
    shapes.push_back(std::move(scaled));
  }
  shapes.push_back(make_sphere(0.5f));
  EXPECT_THROW(fo4::nif::decode_hknp_system(system_with_body(std::move(shapes))), fo4::parse_error);
}

}  // namespace test_hknp_decode_suite

namespace test_hknp_encode_suite {

using namespace fo4::test::hknp;

namespace {

float distance_to_segment(const fo4::nif::HknpVec3& p, const fo4::nif::HknpVec3& a, const fo4::nif::HknpVec3& b) {
  std::array<float, 3> ab{};
  std::array<float, 3> ap{};
  float len_sq = 0.0f;
  float ap_dot_ab = 0.0f;
  for (std::size_t k = 0; k < 3; ++k) {
    ab[k] = b[k] - a[k];
    ap[k] = p[k] - a[k];
    len_sq += ab[k] * ab[k];
    ap_dot_ab += ap[k] * ab[k];
  }
  const float t = len_sq > 0.0f ? std::clamp(ap_dot_ab / len_sq, 0.0f, 1.0f) : 0.0f;
  float sum = 0.0f;
  for (std::size_t k = 0; k < 3; ++k) {
    const float d = ap[k] - t * ab[k];
    sum += d * d;
  }
  return std::sqrt(sum);
}

fo4::nif::HknpSystem decoded_after_rebuild(const fo4::nif::HknpShape& shape) {
  const auto bytes = fo4::nif::write_hknp_packfile(fo4::nif::author_hknp_static_body(shape, {}));
  return fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(bytes));
}

}

TEST(HknpEncode, BoxAuthoredBytesSurviveReadThenWriteAndDecodeToItsMass) {
  const auto shape = fo4::nif::make_hknp_box({1.0f, 2.0f, 3.0f}, {2.0f, 1.0f, 0.5f}, 0x064003D4U);
  const auto bytes = fo4::nif::write_hknp_packfile(fo4::nif::author_hknp_static_body(shape, {}));
  EXPECT_EQ(fo4::nif::write_hknp_packfile(fo4::nif::read_hknp_packfile(bytes)), bytes);
  const auto sys = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(bytes));
  ASSERT_EQ(sys.bodies.size(), 1U);
  EXPECT_FALSE(sys.bodies[0].dynamic);
  EXPECT_EQ(sys.bodies[0].packed_filter, 1U);
  ASSERT_EQ(sys.shapes.size(), 1U);
  const auto& decoded = sys.shapes[0];
  EXPECT_EQ(decoded.kind, fo4::nif::HknpShapeKind::convex);
  EXPECT_EQ(decoded.vertices.size(), 8U);
  EXPECT_EQ(decoded.faces.size(), 6U);
  EXPECT_EQ(decoded.planes.size(), 8U);
  ASSERT_TRUE(decoded.has_mass_properties);
  EXPECT_FLOAT_EQ(decoded.mass_properties.volume, 8.0f);
  EXPECT_FLOAT_EQ(decoded.mass_properties.mass, 8.0f);
  EXPECT_NEAR(decoded.mass_properties.center[0], 1.0f, 1e-3f);
  EXPECT_NEAR(decoded.mass_properties.center[1], 2.0f, 1e-3f);
  EXPECT_NEAR(decoded.mass_properties.center[2], 3.0f, 1e-3f);
}

TEST(HknpEncode, BoxPlanesWindingAndRadiusAgreeForAnOffCentreBox) {
  const fo4::nif::HknpVec3 center{3.0f, -2.0f, 1.0f};
  const fo4::nif::HknpVec3 half{0.5f, 2.0f, 0.25f};
  const auto box = fo4::nif::make_hknp_box(center, half, 7U);
  ASSERT_EQ(box.faces.size(), 6U);
  ASSERT_EQ(box.planes.size(), 8U);
  EXPECT_FLOAT_EQ(box.convex_radius, 0.01f);
  for (std::size_t f = 0; f < box.faces.size(); ++f) {
    const auto& plane = box.planes[f];
    const auto& loop = box.faces[f];
    for (const auto index : loop) {
      const auto& v = box.vertices[index];
      EXPECT_NEAR(plane[0] * v[0] + plane[1] * v[1] + plane[2] * v[2] + plane[3], 0.0f, 1e-5f);
    }
    const auto& p0 = box.vertices[loop[0]];
    const auto& p1 = box.vertices[loop[1]];
    const auto& p2 = box.vertices[loop[2]];
    const fo4::nif::HknpVec3 e1{p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
    const fo4::nif::HknpVec3 e2{p2[0] - p1[0], p2[1] - p1[1], p2[2] - p1[2]};
    const fo4::nif::HknpVec3 normal_of_winding{e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2],
                                               e1[0] * e2[1] - e1[1] * e2[0]};
    EXPECT_GT(normal_of_winding[0] * plane[0] + normal_of_winding[1] * plane[1] + normal_of_winding[2] * plane[2],
              0.0f);
  }
  for (std::size_t k = 0; k < 3; ++k) {
    float high = box.vertices[0][k];
    float low = box.vertices[0][k];
    for (const auto& v : box.vertices) {
      high = std::max(high, v[k]);
      low = std::min(low, v[k]);
    }
    EXPECT_NEAR(high - center[k] + box.convex_radius, half[k], 1e-5f);
    EXPECT_NEAR(center[k] - low + box.convex_radius, half[k], 1e-5f);
  }
  EXPECT_FLOAT_EQ(fo4::nif::make_hknp_box({}, {0.005f, 0.005f, 0.005f}, 1U).convex_radius, 0.0025f);
  EXPECT_THROW(fo4::nif::make_hknp_box({}, {0.0f, 1.0f, 1.0f}, 1U), std::invalid_argument);
  EXPECT_THROW(fo4::nif::make_hknp_box({}, {1.0f, std::numeric_limits<float>::quiet_NaN(), 1.0f}, 1U),
               std::invalid_argument);
}

TEST(HknpEncode, SphereCapsuleAndConvexAuthoredValuesDecodeBack) {
  fo4::nif::HknpShape sphere;
  sphere.kind = fo4::nif::HknpShapeKind::sphere;
  sphere.class_name = "hknpSphereShape";
  sphere.radius = 0.5f;
  sphere.point_a = {2.0f, 3.0f, 4.0f};
  const auto sphere_sys = decoded_after_rebuild(sphere);
  ASSERT_EQ(sphere_sys.shapes.size(), 1U);
  EXPECT_EQ(sphere_sys.shapes[0].kind, fo4::nif::HknpShapeKind::sphere);
  EXPECT_EQ(sphere_sys.shapes[0].point_a, (fo4::nif::HknpVec3{2.0f, 3.0f, 4.0f}));
  EXPECT_FLOAT_EQ(sphere_sys.shapes[0].radius, 0.5f);

  fo4::nif::HknpShape capsule;
  capsule.kind = fo4::nif::HknpShapeKind::capsule;
  capsule.class_name = "hknpCapsuleShape";
  capsule.radius = 0.5f;
  capsule.point_a = {0.0f, 0.0f, 0.0f};
  capsule.point_b = {0.0f, 0.0f, 2.0f};
  const auto capsule_sys = decoded_after_rebuild(capsule);
  ASSERT_EQ(capsule_sys.shapes.size(), 1U);
  EXPECT_EQ(capsule_sys.shapes[0].kind, fo4::nif::HknpShapeKind::capsule);
  EXPECT_EQ(capsule_sys.shapes[0].point_a, capsule.point_a);
  EXPECT_EQ(capsule_sys.shapes[0].point_b, capsule.point_b);
  EXPECT_NEAR(capsule_sys.shapes[0].radius, 0.5f, 1e-6f);
  const auto& capsule_object = capsule_sys.packfile.objects[capsule_sys.shapes[0].object];
  const float pad = f32_in_object(capsule_object, 0x14) / 99.0f;
  for (std::size_t i = 0; i < 8; ++i) {
    EXPECT_LE(distance_to_segment(vec3_in_object(capsule_object, 0x70 + 16 * i), capsule.point_a, capsule.point_b),
              2.0f * pad);
  }

  fo4::nif::HknpShape convex;
  convex.kind = fo4::nif::HknpShapeKind::convex;
  convex.class_name = "hknpConvexShape";
  convex.shape_flags = 0x01000143U;
  convex.convex_radius = 0.04f;
  convex.vertices = {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
  const auto convex_sys = decoded_after_rebuild(convex);
  ASSERT_EQ(convex_sys.shapes.size(), 1U);
  EXPECT_EQ(convex_sys.shapes[0].kind, fo4::nif::HknpShapeKind::convex);
  EXPECT_EQ(convex_sys.shapes[0].vertices, convex.vertices);
  EXPECT_FLOAT_EQ(convex_sys.shapes[0].convex_radius, 0.04f);
}

TEST(HknpEncode, AuthorRejectsCompoundKindAndNonFiniteGeometry) {
  fo4::nif::HknpShape compound;
  compound.kind = fo4::nif::HknpShapeKind::compound;
  compound.class_name = "hknpStaticCompoundShape";
  EXPECT_THROW(fo4::nif::author_hknp_static_body(compound, {}), std::invalid_argument);

  auto box = fo4::nif::make_hknp_box({}, {1.0f, 1.0f, 1.0f}, 1U);
  box.vertices[2][1] = std::numeric_limits<float>::quiet_NaN();
  EXPECT_THROW(fo4::nif::author_hknp_static_body(box, {}), std::invalid_argument);

  fo4::nif::HknpShape sphere;
  sphere.kind = fo4::nif::HknpShapeKind::sphere;
  sphere.class_name = "hknpSphereShape";
  EXPECT_THROW(fo4::nif::author_hknp_static_body(sphere, {}), std::invalid_argument);
}

TEST(HknpEncode, AuthorAcceptsNonFiniteBytesOnlyInThePlanePaddingSlots) {
  auto box = fo4::nif::make_hknp_box({}, {1.0f, 1.0f, 1.0f}, 1U);
  box.planes.resize(box.faces.size() + 2);
  box.planes.back()[0] = std::numeric_limits<float>::quiet_NaN();
  EXPECT_NO_THROW(fo4::nif::author_hknp_static_body(box, {}));

  box.planes.front()[0] = std::numeric_limits<float>::quiet_NaN();
  EXPECT_THROW(fo4::nif::author_hknp_static_body(box, {}), std::invalid_argument);
}

TEST(HknpEncode, ShapeObjectsCarryTheMeasuredLayoutBytes) {
  fo4::nif::HknpShape sphere;
  sphere.kind = fo4::nif::HknpShapeKind::sphere;
  sphere.class_name = "hknpSphereShape";
  sphere.radius = 0.5f;
  sphere.point_a = {2.0f, 3.0f, 4.0f};
  const auto sphere_pack = fo4::nif::author_hknp_static_body(sphere, {});
  ASSERT_EQ(sphere_pack.objects[0].bytes.size(), 0x140U);
  EXPECT_EQ(u32_in_object(sphere_pack.objects[0], 0xe4), 1U);
  const auto& sphere_object = sphere_pack.objects[1];
  ASSERT_EQ(sphere_object.bytes.size(), 0x80U);
  EXPECT_EQ(u32_in_object(sphere_object, 0x10), 0x01000111U);
  EXPECT_EQ(u32_in_object(sphere_object, 0x30), 0x00100004U);
  for (std::size_t i = 0; i < 4; ++i) {
    EXPECT_EQ(vec3_in_object(sphere_object, 0x40 + 16 * i), sphere.point_a);
    EXPECT_EQ(u32_in_object(sphere_object, 0x4c + 16 * i), 0x3f000000U);
  }

  fo4::nif::HknpShape capsule;
  capsule.kind = fo4::nif::HknpShapeKind::capsule;
  capsule.class_name = "hknpCapsuleShape";
  capsule.radius = 0.5f;
  capsule.point_a = {0.0f, 0.0f, 0.0f};
  capsule.point_b = {0.0f, 0.0f, 2.0f};
  const auto capsule_pack = fo4::nif::author_hknp_static_body(capsule, {});
  const auto& capsule_object = capsule_pack.objects[1];
  ASSERT_EQ(capsule_object.bytes.size(), 0x1b0U);
  EXPECT_EQ(u32_in_object(capsule_object, 0x10), 0x010001c3U);
  EXPECT_EQ(u32_in_object(capsule_object, 0x15c), 0xff7fffeeU);
  EXPECT_EQ(u32_in_object(capsule_object, 0x16c), 0xff7fffeeU);
  EXPECT_EQ(u32_in_object(capsule_object, 0x174), 0x04040004U);
  EXPECT_EQ(u32_in_object(capsule_object, 0x190), 0x03020607U);
  EXPECT_EQ(u32_in_object(capsule_object, 0x1a5), 0x00000406U);

  const auto box = fo4::nif::make_hknp_box({}, {1.0f, 1.0f, 1.0f}, 1U);
  const auto box_pack = fo4::nif::author_hknp_static_body(box, {});
  const auto& box_object = box_pack.objects[1];
  ASSERT_EQ(box_object.bytes.size(), 0x190U);
  EXPECT_EQ(u32_in_object(box_object, 0x30), 0x00200008U);
  EXPECT_EQ(u32_in_object(box_object, 0x40), 0x00900008U);
  EXPECT_EQ(u32_in_object(box_object, 0x44), 0x010c0006U);
  EXPECT_EQ(u32_in_object(box_object, 0x48), 0x01280018U);
  EXPECT_EQ(u32_in_object(box_pack.objects[2], 24), 0xF100U);
}

TEST(HknpEncode, MassPropertiesStoreMassBeforeVolume) {
  auto box = fo4::nif::make_hknp_box({}, {1.0f, 1.0f, 1.0f}, 1U);
  box.mass_properties.mass = 5.0f;
  const auto pack = fo4::nif::author_hknp_static_body(box, {});
  const auto mass = std::find_if(pack.objects.begin(), pack.objects.end(),
                                 [](const auto& object) { return object.class_name == "hknpShapeMassProperties"; });
  ASSERT_NE(mass, pack.objects.end());
  EXPECT_EQ(u32_in_object(*mass, 0x28), 0x40a00000U);
  EXPECT_EQ(u32_in_object(*mass, 0x2c), 0x41000000U);
  const auto sys = fo4::nif::decode_hknp_system(pack);
  ASSERT_EQ(sys.shapes.size(), 1U);
  EXPECT_FLOAT_EQ(sys.shapes[0].mass_properties.mass, 5.0f);
  EXPECT_FLOAT_EQ(sys.shapes[0].mass_properties.volume, 8.0f);
}

}  // namespace test_hknp_encode_suite

namespace test_hknp_packfile_header_suite {

namespace {

fo4::nif::HknpPackfile tailed_packfile() {
  fo4::nif::HknpPackfile pack;
  pack.classes = {{0x00C0FFEEu, "hclClothData"}, {0x0BADF00Du, "hkaSkeleton"}};
  fo4::nif::HknpPackObject root;
  root.class_name = "hclClothData";
  root.bytes.assign(32, std::byte{0x11});
  root.local.push_back({0x10, 0x18});
  fo4::nif::HknpPackObject skeleton;
  skeleton.class_name = "hkaSkeleton";
  skeleton.bytes.assign(16, std::byte{0x22});
  pack.objects = {root, skeleton};
  pack.header_tail.assign(16, std::byte{0x5A});
  pack.header_tail[0] = std::byte{0x14};
  return pack;
}

}

TEST(HknpPackfileHeader, CarriesAHeaderTailAndRebuildsTheSameBytes) {
  const auto bytes = fo4::nif::write_hknp_packfile(tailed_packfile());
  ASSERT_GE(bytes.size(), 0x50U);
  EXPECT_EQ(std::to_integer<unsigned>(bytes[0x3E]), 0x10U);
  EXPECT_EQ(std::to_integer<unsigned>(bytes[0x3F]), 0U);
  EXPECT_EQ(std::string_view(reinterpret_cast<const char*>(bytes.data()) + 0x50, 14), "__classnames__");
  const auto pack = fo4::nif::read_hknp_packfile(bytes);
  EXPECT_EQ(pack.header_tail, tailed_packfile().header_tail);
  ASSERT_EQ(pack.objects.size(), 2U);
  EXPECT_EQ(pack.objects[1].class_name, "hkaSkeleton");
  EXPECT_EQ(fo4::nif::write_hknp_packfile(pack), bytes);
}

TEST(HknpPackfileHeader, RejectsEveryPrefixThatEndsInsideTheTailOrSectionTable) {
  const auto bytes = fo4::nif::write_hknp_packfile(tailed_packfile());
  for (std::size_t length = 0x40; length < 0x110; ++length) {
    EXPECT_THROW(fo4::nif::read_hknp_packfile(std::span<const std::byte>(bytes.data(), length)), fo4::parse_error)
        << "prefix of " << length << " bytes";
  }
}

}  // namespace test_hknp_packfile_header_suite
