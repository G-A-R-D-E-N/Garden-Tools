#include "fo4/hkx/scene_metadata.hpp"

#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/packfile.hpp"
#include "hkx_test_fixture.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using fo4::hkx::HkxAssetSceneMetadata;
using fo4::hkx::HkxClassLayout;
using fo4::hkx::HkxFieldKind;
using fo4::hkx::HkxMemberLayout;
using fo4::hkx::HkxPackfile;
using fo4::hkx::HkxStatus;
using fo4::hkx::HkxUpAxis;
using fo4::hkx::classify_up_axis;
using fo4::hkx::read_packfile;
using fo4::hkx::read_scene_metadata;
using fo4::hkx::rewrite_packfile;
using fo4::hkx::up_axis_name;
using namespace fo4::test::hkx;

constexpr std::uint32_t kTestSceneSig = 0x5C3E0101u;
constexpr std::uint32_t kTestEnvSig = 0x5C3E0102u;
constexpr std::uint32_t kTestEnvVarSig = 0x5C3E0103u;
constexpr std::uint32_t kTestAlignSig = 0x5C3E0104u;
constexpr std::uint32_t kTestNodeSig = 0x5C3E0105u;

std::size_t append_cstr(std::vector<std::byte>& data, std::string_view text) {
  const std::size_t at = data.size();
  for (const char ch : text) data.push_back(static_cast<std::byte>(ch));
  data.push_back(std::byte{0});
  return at;
}

void pad_to_16(std::vector<std::byte>& data) {
  data.resize((data.size() + 15U) / 16U * 16U, std::byte{0});
}

void write_f32_at(std::vector<std::byte>& data, std::size_t at, float value) {
  std::memcpy(data.data() + at, &value, sizeof(value));
}

void write_i32_at(std::vector<std::byte>& data, std::size_t at, std::int32_t value) {
  std::memcpy(data.data() + at, &value, sizeof(value));
}

constexpr HkxMemberLayout kTestSceneMembers[] = {
    {"modeller", 16U, HkxFieldKind::String, HkxFieldKind::Other, "", "stringptr", true, nullptr},
    {"asset", 24U, HkxFieldKind::String, HkxFieldKind::Other, "", "stringptr", true, nullptr},
    {"sceneLength", 32U, HkxFieldKind::Real, HkxFieldKind::Other, "", "real", true, nullptr},
    {"numFrames", 36U, HkxFieldKind::Uint32, HkxFieldKind::Other, "", "uint32", true, nullptr},
    {"rootNode", 40U, HkxFieldKind::Other, HkxFieldKind::Other, "", "pointer of struct", true, nullptr},
    {"appliedTransform", 48U, HkxFieldKind::Matrix3, HkxFieldKind::Other, "", "matrix3", true, nullptr},
};

constexpr HkxMemberLayout kTestEnvMembers[] = {
    {"variables", 16U, HkxFieldKind::Array, HkxFieldKind::Struct, "hkxEnvironmentVariable", "array of struct", true,
     nullptr},
};

constexpr HkxMemberLayout kTestEnvVarMembers[] = {
    {"name", 0U, HkxFieldKind::String, HkxFieldKind::Other, "", "stringptr", true, nullptr},
    {"value", 8U, HkxFieldKind::String, HkxFieldKind::Other, "", "stringptr", true, nullptr},
};

constexpr HkxMemberLayout kTestAlignMembers[] = {
    {"invert", 16U, HkxFieldKind::Bool, HkxFieldKind::Other, "", "bool", true, nullptr},
    {"transformPositionX", 17U, HkxFieldKind::Bool, HkxFieldKind::Other, "", "bool", true, nullptr},
    {"transformPositionY", 18U, HkxFieldKind::Bool, HkxFieldKind::Other, "", "bool", true, nullptr},
    {"transformPositionZ", 19U, HkxFieldKind::Bool, HkxFieldKind::Other, "", "bool", true, nullptr},
    {"transformRotation", 20U, HkxFieldKind::Bool, HkxFieldKind::Other, "", "bool", true, nullptr},
    {"transformScale", 21U, HkxFieldKind::Bool, HkxFieldKind::Other, "", "bool", true, nullptr},
    {"transformSkew", 22U, HkxFieldKind::Bool, HkxFieldKind::Other, "", "bool", true, nullptr},
    {"keyframe", 24U, HkxFieldKind::Int32, HkxFieldKind::Other, "", "int32", true, nullptr},
    {"nodeName", 32U, HkxFieldKind::String, HkxFieldKind::Other, "", "stringptr", true, nullptr},
};

constexpr std::array<HkxClassLayout, 4> kTestLayouts = {{
    {"hkxScene", kTestSceneSig, 96U, kTestSceneMembers, ""},
    {"hkxEnvironment", kTestEnvSig, 32U, kTestEnvMembers, ""},
    {"hkxEnvironmentVariable", kTestEnvVarSig, 16U, kTestEnvVarMembers, ""},
    {"hkAlignSceneToNodeOptions", kTestAlignSig, 48U, kTestAlignMembers, ""},
}};

std::vector<std::byte> build_full_scene_packfile() {
  const auto* root_class = fo4::hkx::find_layout("hkRootLevelContainer");
  const auto* variant_class = fo4::hkx::find_layout("hkRootLevelContainerNamedVariant");

  std::vector<std::byte> names;
  const auto root_name = add_class_name(names, root_class->signature, "hkRootLevelContainer");
  const auto scene_name = add_class_name(names, kTestSceneSig, "hkxScene");
  const auto env_name = add_class_name(names, kTestEnvSig, "hkxEnvironment");
  const auto align_name = add_class_name(names, kTestAlignSig, "hkAlignSceneToNodeOptions");
  const auto node_name = add_class_name(names, kTestNodeSig, "hkxNode");

  std::vector<std::byte> data(root_class->size, std::byte{0});
  std::vector<std::uint32_t> local;

  const std::size_t array_at = member_at("hkRootLevelContainer", "namedVariants");
  const std::size_t name_off = member_at("hkRootLevelContainerNamedVariant", "name");
  const std::size_t class_off = member_at("hkRootLevelContainerNamedVariant", "className");
  const std::size_t variant_off = member_at("hkRootLevelContainerNamedVariant", "variant");

  patch_u32(data, array_at + 8U, 3U);
  const std::size_t entries_at = data.size();
  data.resize(entries_at + 3U * variant_class->size, std::byte{0});
  link(local, array_at, entries_at);

  const std::size_t second = entries_at + variant_class->size;
  const std::size_t third = second + variant_class->size;
  link(local, entries_at + name_off, append_cstr(data, "Scene Data"));
  link(local, entries_at + class_off, append_cstr(data, "hkxScene"));
  link(local, second + name_off, append_cstr(data, "Environment"));
  link(local, second + class_off, append_cstr(data, "hkxEnvironment"));
  link(local, third + name_off, append_cstr(data, "Align Options"));
  link(local, third + class_off, append_cstr(data, "hkAlignSceneToNodeOptions"));
  pad_to_16(data);

  // hkxScene object (96 bytes)
  const std::size_t scene_at = data.size();
  data.resize(scene_at + 96U, std::byte{0});
  link(local, scene_at + 16U, append_cstr(data, "3ds Max 2014"));
  link(local, scene_at + 24U, append_cstr(data, "Data\\Meshes\\Actors\\Character\\Idle.max"));
  write_f32_at(data, scene_at + 32U, 2.5f);
  patch_u32(data, scene_at + 36U, 75U);
  // Havok hkMatrix3 (3 padded hkVector4 columns, 48 bytes): uniform scale 0.0142875, Z-up basis.
  constexpr float kScale = 0.0142875f;
  write_f32_at(data, scene_at + 48U + 0U * 4U, kScale);   // col0.x
  write_f32_at(data, scene_at + 48U + 5U * 4U, kScale);   // col1.y
  write_f32_at(data, scene_at + 48U + 10U * 4U, kScale);  // col2.z
  pad_to_16(data);

  // hkxEnvironment object (32 bytes) + 2 hkxEnvironmentVariable entries (16 bytes each)
  const std::size_t env_at = data.size();
  data.resize(env_at + 32U, std::byte{0});
  const std::size_t vars_at = data.size();
  data.resize(vars_at + 32U, std::byte{0});
  link(local, env_at + 16U, vars_at);
  patch_u32(data, env_at + 16U + 8U, 2U);
  link(local, vars_at + 0U, append_cstr(data, "asset"));
  link(local, vars_at + 8U, append_cstr(data, "Idle.max"));
  link(local, vars_at + 16U, append_cstr(data, "out"));
  link(local, vars_at + 24U, append_cstr(data, "Idle.hkx"));
  pad_to_16(data);

  // hkAlignSceneToNodeOptions object (48 bytes)
  const std::size_t align_at = data.size();
  data.resize(align_at + 48U, std::byte{0});
  data[align_at + 16U] = std::byte{1};  // invert
  data[align_at + 17U] = std::byte{1};  // transformPositionX
  data[align_at + 18U] = std::byte{0};  // transformPositionY
  data[align_at + 19U] = std::byte{1};  // transformPositionZ
  data[align_at + 20U] = std::byte{1};  // transformRotation
  data[align_at + 21U] = std::byte{0};  // transformScale
  data[align_at + 22U] = std::byte{0};  // transformSkew
  write_i32_at(data, align_at + 24U, 12);
  link(local, align_at + 32U, append_cstr(data, "NPC Root [Root]"));
  pad_to_16(data);

  // hkxNode root object (16 bytes)
  const std::size_t node_at = data.size();
  data.resize(node_at + 16U, std::byte{0});

  const auto at32 = [](std::size_t value) { return static_cast<std::uint32_t>(value); };
  return build_packfile({
      TestSection{"__classnames__", names, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{
          "__data__",
          std::move(data),
          std::move(local),
          {at32(entries_at + variant_off), 2U, at32(scene_at), at32(second + variant_off), 2U, at32(env_at),
           at32(third + variant_off), 2U, at32(align_at), at32(scene_at + 40U), 2U, at32(node_at)},
          {0U, 0U, root_name, at32(scene_at), 0U, scene_name, at32(env_at), 0U, env_name, at32(align_at), 0U,
           align_name, at32(node_at), 0U, node_name},
      },
  });
}

TEST(HkxSceneMetadata, UnknownSceneClassesAreReportedWithoutFailing) {
  const auto bytes = build_full_scene_packfile();
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);

  HkxAssetSceneMetadata meta;
  ASSERT_EQ(read_scene_metadata(packfile, meta), HkxStatus::Ok);
  EXPECT_TRUE(meta.structure.has_root);
  EXPECT_FALSE(meta.has_decoded_metadata());
  ASSERT_EQ(meta.scenes.size(), 1U);
  EXPECT_FALSE(meta.scenes[0].layout_known);
  EXPECT_TRUE(meta.scenes[0].modeller.empty());
  EXPECT_FALSE(meta.scenes[0].units.applied_scale.has_value());
  ASSERT_EQ(meta.environments.size(), 1U);
  EXPECT_FALSE(meta.environments[0].layout_known);
  EXPECT_TRUE(meta.environments[0].variables.empty());
  ASSERT_EQ(meta.align_options.size(), 1U);
  EXPECT_FALSE(meta.align_options[0].layout_known);
  EXPECT_EQ(meta.unknown_scene_classes,
            (std::vector<std::string>{"hkxScene", "hkxEnvironment", "hkAlignSceneToNodeOptions"}));
  EXPECT_GE(meta.diagnostics.size(), 3U);
}

TEST(HkxSceneMetadata, DecodesAllThreeSceneClassesWithVerifiedLayouts) {
  const auto bytes = build_full_scene_packfile();
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);

  HkxAssetSceneMetadata meta;
  ASSERT_EQ(read_scene_metadata(packfile, kTestLayouts, meta), HkxStatus::Ok);
  EXPECT_TRUE(meta.has_decoded_metadata());
  EXPECT_TRUE(meta.unknown_scene_classes.empty());

  ASSERT_EQ(meta.scenes.size(), 1U);
  const auto& scene = meta.scenes[0];
  EXPECT_TRUE(scene.layout_known);
  EXPECT_EQ(scene.modeller, "3ds Max 2014");
  EXPECT_EQ(scene.asset, "Data\\Meshes\\Actors\\Character\\Idle.max");
  ASSERT_TRUE(scene.scene_length.has_value());
  EXPECT_NEAR(*scene.scene_length, 2.5f, 1e-5f);
  ASSERT_TRUE(scene.num_frames.has_value());
  EXPECT_EQ(*scene.num_frames, 75U);
  EXPECT_EQ(scene.root_node_object, 4);
  ASSERT_TRUE(scene.units.applied_scale.has_value());
  EXPECT_NEAR(*scene.units.applied_scale, 0.0142875f, 1e-6f);
  ASSERT_TRUE(scene.units.up_axis.has_value());
  EXPECT_NEAR((*scene.units.up_axis)[0], 0.0f, 1e-6f);
  EXPECT_NEAR((*scene.units.up_axis)[1], 0.0f, 1e-6f);
  EXPECT_NEAR((*scene.units.up_axis)[2], 0.0142875f, 1e-6f);
  EXPECT_EQ(scene.units.inferred_up_axis, HkxUpAxis::ZUp);
  ASSERT_TRUE(scene.units.applied_transform.has_value());
  EXPECT_NEAR((*scene.units.applied_transform)[0], 0.0142875f, 1e-6f);
  EXPECT_NEAR((*scene.units.applied_transform)[5], 0.0142875f, 1e-6f);
  EXPECT_NEAR((*scene.units.applied_transform)[10], 0.0142875f, 1e-6f);

  ASSERT_EQ(meta.environments.size(), 1U);
  const auto& env = meta.environments[0];
  EXPECT_TRUE(env.layout_known);
  ASSERT_EQ(env.variables.size(), 2U);
  EXPECT_EQ(env.variables[0].name, "asset");
  EXPECT_EQ(env.variables[0].value, "Idle.max");
  EXPECT_EQ(env.variables[1].name, "out");
  EXPECT_EQ(env.variables[1].value, "Idle.hkx");
  EXPECT_EQ(meta.find_environment_variable("asset"), std::optional<std::string_view>{"Idle.max"});
  EXPECT_EQ(meta.find_environment_variable("missing"), std::nullopt);

  ASSERT_EQ(meta.align_options.size(), 1U);
  const auto& align = meta.align_options[0];
  EXPECT_TRUE(align.layout_known);
  EXPECT_EQ(align.node_name, "NPC Root [Root]");
  EXPECT_EQ(align.invert, std::optional<bool>{true});
  EXPECT_EQ(align.transform_position_x, std::optional<bool>{true});
  EXPECT_EQ(align.transform_position_y, std::optional<bool>{false});
  EXPECT_EQ(align.transform_position_z, std::optional<bool>{true});
  EXPECT_EQ(align.transform_rotation, std::optional<bool>{true});
  EXPECT_EQ(align.transform_scale, std::optional<bool>{false});
  EXPECT_EQ(align.transform_skew, std::optional<bool>{false});
  EXPECT_EQ(align.keyframe, std::optional<std::int32_t>{12});
}

TEST(HkxSceneMetadata, SignatureMismatchKeepsObjectOpaque) {
  const auto bytes = build_full_scene_packfile();
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);

  auto wrong_layouts = kTestLayouts;
  wrong_layouts[0].signature = 0xDEADBEEFu;

  HkxAssetSceneMetadata meta;
  ASSERT_EQ(read_scene_metadata(packfile, wrong_layouts, meta), HkxStatus::Ok);
  ASSERT_EQ(meta.scenes.size(), 1U);
  EXPECT_FALSE(meta.scenes[0].layout_known);
  EXPECT_EQ(meta.unknown_scene_classes, (std::vector<std::string>{"hkxScene"}));
  ASSERT_EQ(meta.environments.size(), 1U);
  EXPECT_TRUE(meta.environments[0].layout_known);
}

TEST(HkxSceneMetadata, ClassifyUpAxisHandlesCanonicalAndEdgeCases) {
  EXPECT_EQ(classify_up_axis({1.0f, 0.0f, 0.0f}), HkxUpAxis::XUp);
  EXPECT_EQ(classify_up_axis({0.0f, -2.0f, 0.0f}), HkxUpAxis::YUp);
  EXPECT_EQ(classify_up_axis({0.0f, 0.0f, 0.0142875f}), HkxUpAxis::ZUp);
  EXPECT_EQ(classify_up_axis({0.707f, 0.707f, 0.0f}), HkxUpAxis::Custom);
  EXPECT_EQ(classify_up_axis({0.0f, 0.0f, 0.0f}), HkxUpAxis::Unknown);
  EXPECT_EQ(classify_up_axis({std::numeric_limits<float>::quiet_NaN(), 0.0f, 1.0f}), HkxUpAxis::Unknown);
  EXPECT_EQ(up_axis_name(HkxUpAxis::ZUp), "Z-up");
  EXPECT_EQ(up_axis_name(HkxUpAxis::YUp), "Y-up");
  EXPECT_EQ(up_axis_name(HkxUpAxis::Unknown), "unknown");
}

TEST(HkxSceneMetadata, SceneContainersSurviveRewritePackfile) {
  const auto bytes = build_full_scene_packfile();
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);

  std::vector<std::byte> rewritten;
  ASSERT_EQ(rewrite_packfile(bytes, packfile, rewritten), HkxStatus::Ok);

  HkxPackfile reread;
  ASSERT_EQ(read_packfile(rewritten, reread), HkxStatus::Ok);

  HkxAssetSceneMetadata before;
  HkxAssetSceneMetadata after;
  ASSERT_EQ(read_scene_metadata(packfile, kTestLayouts, before), HkxStatus::Ok);
  ASSERT_EQ(read_scene_metadata(reread, kTestLayouts, after), HkxStatus::Ok);

  ASSERT_EQ(after.scenes.size(), before.scenes.size());
  EXPECT_EQ(after.scenes[0].modeller, before.scenes[0].modeller);
  EXPECT_EQ(after.scenes[0].asset, before.scenes[0].asset);
  EXPECT_EQ(after.scenes[0].root_node_object, before.scenes[0].root_node_object);
  ASSERT_EQ(after.environments.size(), before.environments.size());
  ASSERT_EQ(after.environments[0].variables.size(), before.environments[0].variables.size());
  EXPECT_EQ(after.environments[0].variables[0].value, before.environments[0].variables[0].value);
  ASSERT_EQ(after.align_options.size(), before.align_options.size());
  EXPECT_EQ(after.align_options[0].node_name, before.align_options[0].node_name);
  EXPECT_EQ(after.align_options[0].keyframe, before.align_options[0].keyframe);
}

TEST(HkxSceneMetadata, AppliedTransformUsesPaddedHkMatrix3Stride) {
  static constexpr HkxMemberLayout kMatrixSceneMembers[] = {
      {"appliedTransform", 16U, HkxFieldKind::Matrix3, HkxFieldKind::Other, "", "matrix3", true, nullptr},
  };
  static constexpr std::array<HkxClassLayout, 1> kLayouts = {{
      {"hkxScene", kTestSceneSig, 64U, kMatrixSceneMembers, ""},
  }};

  std::vector<std::byte> names;
  const auto scene_name = add_class_name(names, kTestSceneSig, "hkxScene");

  // Orthogonal Y-up rotation scaled by kScale in Havok hkMatrix3 layout (3 padded hkVector4 columns):
  // col0 = {kScale, 0, 0} (pad=0), col1 = {0, 0, -kScale} (pad=0), col2 = {0, kScale, 0} (pad=0).
  // A packed 3x3 reader reading [6..8] would see {-kScale, 0, 0} (X-up) instead of col2 [8..10] = {0, kScale, 0} (Y-up).
  constexpr float kScale = 0.0142875f;
  std::vector<std::byte> data(64U, std::byte{0});
  write_f32_at(data, 16U + 0U * 4U, kScale);    // col0.x
  write_f32_at(data, 16U + 6U * 4U, -kScale);   // col1.z
  write_f32_at(data, 16U + 9U * 4U, kScale);    // col2.y

  const auto bytes = build_packfile({
      TestSection{"__classnames__", names, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", std::move(data), {}, {}, {0U, 0U, scene_name}},
  });

  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);

  HkxAssetSceneMetadata meta;
  ASSERT_EQ(read_scene_metadata(packfile, kLayouts, meta), HkxStatus::Ok);
  ASSERT_EQ(meta.scenes.size(), 1U);
  const auto& units = meta.scenes[0].units;
  ASSERT_TRUE(units.applied_scale.has_value());
  EXPECT_NEAR(*units.applied_scale, kScale, 1e-6f);
  ASSERT_TRUE(units.up_axis.has_value());
  EXPECT_NEAR((*units.up_axis)[0], 0.0f, 1e-6f);
  EXPECT_NEAR((*units.up_axis)[1], kScale, 1e-6f);
  EXPECT_NEAR((*units.up_axis)[2], 0.0f, 1e-6f);
  EXPECT_EQ(units.inferred_up_axis, HkxUpAxis::YUp);
  ASSERT_TRUE(units.applied_transform.has_value());
  EXPECT_NEAR((*units.applied_transform)[0], kScale, 1e-6f);
  EXPECT_NEAR((*units.applied_transform)[6], -kScale, 1e-6f);
  EXPECT_NEAR((*units.applied_transform)[9], kScale, 1e-6f);
}

TEST(HkxSceneMetadata, ExplicitUnitScaleAndUpAxisOverrideAppliedTransform) {
  static constexpr HkxMemberLayout kExplicitUnitSceneMembers[] = {
      {"unitScale", 16U, HkxFieldKind::Real, HkxFieldKind::Other, "", "real", true, nullptr},
      {"upAxis", 32U, HkxFieldKind::Vector4, HkxFieldKind::Other, "", "vector4", true, nullptr},
      {"appliedTransform", 48U, HkxFieldKind::Matrix3, HkxFieldKind::Other, "", "matrix3", true, nullptr},
  };
  static constexpr std::array<HkxClassLayout, 1> kLayouts = {{
      {"hkxScene", kTestSceneSig, 96U, kExplicitUnitSceneMembers, ""},
  }};

  std::vector<std::byte> names;
  const auto scene_name = add_class_name(names, kTestSceneSig, "hkxScene");

  std::vector<std::byte> data(96U, std::byte{0});
  // Explicit unitScale = 0.01 and upAxis = (0, 1, 0) (Y-up).
  write_f32_at(data, 16U, 0.01f);
  write_f32_at(data, 32U + 0U * 4U, 0.0f);
  write_f32_at(data, 32U + 1U * 4U, 1.0f);
  write_f32_at(data, 32U + 2U * 4U, 0.0f);
  // appliedTransform with a different scale (2.0) and Z-up basis; explicit members must win.
  write_f32_at(data, 48U + 0U * 4U, 2.0f);   // col0.x
  write_f32_at(data, 48U + 5U * 4U, 2.0f);   // col1.y
  write_f32_at(data, 48U + 10U * 4U, 2.0f);  // col2.z

  const auto bytes = build_packfile({
      TestSection{"__classnames__", names, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", std::move(data), {}, {}, {0U, 0U, scene_name}},
  });

  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);

  HkxAssetSceneMetadata meta;
  ASSERT_EQ(read_scene_metadata(packfile, kLayouts, meta), HkxStatus::Ok);
  ASSERT_EQ(meta.scenes.size(), 1U);
  const auto& units = meta.scenes[0].units;
  ASSERT_TRUE(units.applied_scale.has_value());
  EXPECT_NEAR(*units.applied_scale, 0.01f, 1e-6f);
  ASSERT_TRUE(units.up_axis.has_value());
  EXPECT_NEAR((*units.up_axis)[0], 0.0f, 1e-6f);
  EXPECT_NEAR((*units.up_axis)[1], 1.0f, 1e-6f);
  EXPECT_NEAR((*units.up_axis)[2], 0.0f, 1e-6f);
  EXPECT_EQ(units.inferred_up_axis, HkxUpAxis::YUp);
  ASSERT_TRUE(units.applied_transform.has_value());
  EXPECT_NEAR((*units.applied_transform)[0], 2.0f, 1e-6f);
  EXPECT_NEAR((*units.applied_transform)[5], 2.0f, 1e-6f);
  EXPECT_NEAR((*units.applied_transform)[10], 2.0f, 1e-6f);
}

}  // namespace
