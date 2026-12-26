#include "assets_test_common.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/shader.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/skin/skin.hpp"
#include "nif_build.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"
#include "real_data_plugins.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_nif_skin_checks_suite {

using fo4::test::assets_common::lower;

using fo4::nif::Transform;
using namespace nif_build;

namespace {

constexpr std::uint32_t k_skin_flags = k_full | k_has_skin;
constexpr std::size_t k_skin_stride = 28;

struct SkinnedVertex {
  float position[3];
  std::uint16_t weights[4];
  std::uint8_t bones[4];
};

const std::vector<SkinnedVertex> k_clean{
    {{0.0f, 0.0f, 0.0f}, {0x3C00, 0, 0, 0}, {0, 0, 0, 0}},
    {{1.0f, 0.0f, 0.0f}, {0x3800, 0x3800, 0, 0}, {0, 1, 0, 0}},
    {{0.0f, 1.0f, 0.0f}, {0x3400, 0x3400, 0x3400, 0x3400}, {0, 1, 0, 1}},
};

std::vector<std::byte> skinned_vertex_bytes(const std::vector<SkinnedVertex>& vertices) {
  Writer w;
  for (const auto& vertex : vertices) {
    for (const float value : vertex.position) w.f32(value);
    w.u32(0);
    for (const auto weight : vertex.weights) w.u16(weight);
    for (const auto bone : vertex.bones) w.u8(bone);
  }
  return w.bytes();
}

Block name_only_block(std::int32_t name) {
  Writer w;
  w.i32(name);
  return Block{"NiStringExtraData", w.bytes()};
}

std::vector<std::byte> skinned_nif(const std::vector<SkinnedVertex>& vertices, std::int32_t data = 5,
                                   const Block& second_bone = named_node_block("NiNode", 3, Transform{}, {}),
                                   std::size_t binds = 2,
                                   const std::vector<std::string>& bone_names = {"Bone0", "Bone1"}) {
  const std::vector<Block> blocks{
      named_node_block("NiNode", 0, Transform{}, {1, 3, 4}),
      shape_with_refs("BSTriShape", 1, Transform{}, k_skin_flags, k_skin_stride, 2, -1, -1,
                      skinned_vertex_bytes(vertices), {0, 1, 2}),
      skin_instance_block(data, {3, 4}),
      named_node_block("NiNode", 2, Transform{}, {}),
      second_bone,
      bone_data_block(binds),
  };
  return build_nif({"Root", "Body", bone_names.at(0), bone_names.at(1)}, blocks, {0});
}

std::vector<std::byte> helper_tree_nif(const std::string& parent = "Pelvis") {
  const std::vector<Block> blocks{
      named_node_block("NiNode", 0, Transform{}, {1}),
      named_node_block("NiNode", 1, Transform{}, {2}),
      named_node_block("NiNode", 2, Transform{}, {}),
  };
  return build_nif({"Root", parent, "Helper"}, blocks, {0});
}

}

TEST(NifSkinChecks, WellWeightedSkinPassesEveryCheck) {
  const auto nif = fo4::nif::read_nif(skinned_nif(k_clean));
  const auto checks = fo4::nif::skin_checks(nif, fo4::nif::read_shapes(nif));
  ASSERT_EQ(checks.size(), 3U);
  for (const auto& check : checks) EXPECT_EQ(check.failure, "") << check.name;
}

TEST(NifSkinChecks, WeightsThatDoNotSumToOneNameTheVertex) {
  auto vertices = k_clean;
  vertices[1].weights[0] = 0x3800;
  vertices[1].weights[1] = 0;
  const auto nif = fo4::nif::read_nif(skinned_nif(vertices));
  const auto checks = fo4::nif::skin_checks(nif, fo4::nif::read_shapes(nif));
  EXPECT_EQ(checks.at(2).failure, "shape 'Body' (block 1) vertex 1 weights sum to 0.500000, not 1");
}

TEST(NifSkinChecks, UnweightedVertexIsNotASumFault) {
  auto vertices = k_clean;
  vertices[1].weights[0] = 0;
  vertices[1].weights[1] = 0;
  const auto nif = fo4::nif::read_nif(skinned_nif(vertices));
  EXPECT_EQ(fo4::nif::skin_checks(nif, fo4::nif::read_shapes(nif)).at(2).failure, "");
}

TEST(NifSkinChecks, NegativeWeightIsReportedBeforeTheSumCancelsIt) {
  auto vertices = k_clean;
  vertices[2].weights[0] = 0xBC00;
  vertices[2].weights[1] = 0x3C00;
  vertices[2].weights[2] = 0;
  vertices[2].weights[3] = 0;
  const auto nif = fo4::nif::read_nif(skinned_nif(vertices));
  const auto checks = fo4::nif::skin_checks(nif, fo4::nif::read_shapes(nif));
  EXPECT_EQ(checks.at(2).failure, "shape 'Body' (block 1) vertex 2 has a negative weight");
}

TEST(NifSkinChecks, NonFiniteWeightIsNamedInsteadOfPassingTheSum) {
  auto vertices = k_clean;
  vertices[1].weights[0] = 0x7E00;
  const auto nif = fo4::nif::read_nif(skinned_nif(vertices));
  EXPECT_EQ(fo4::nif::skin_checks(nif, fo4::nif::read_shapes(nif)).at(2).failure,
            "shape 'Body' (block 1) vertex 1 has a weight that is not a finite number");
}

TEST(NifSkinChecks, SkinWithoutBoneDataFailsTheBindCheck) {
  const auto nif = fo4::nif::read_nif(skinned_nif(k_clean, -1));
  const auto checks = fo4::nif::skin_checks(nif, fo4::nif::read_shapes(nif));
  EXPECT_EQ(checks.at(0).failure,
            "shape 'Body' (block 1) has no bind transforms: its skin holds no BSSkin::BoneData block");
}

TEST(NifSkinChecks, SkinWithAWrongTypeBoneDataFailsTheBindCheck) {
  const auto nif = fo4::nif::read_nif(skinned_nif(k_clean, 3));
  const auto checks = fo4::nif::skin_checks(nif, fo4::nif::read_shapes(nif));
  EXPECT_EQ(checks.at(0).failure,
            "shape 'Body' (block 1) has no bind transforms: its skin holds no BSSkin::BoneData block");
}

TEST(NifSkinChecks, SkinReferenceThatIsNotASkinInstanceFailsTheBindCheck) {
  const std::vector<Block> blocks{
      named_node_block("NiNode", 0, Transform{}, {1}),
      shape_with_refs("BSTriShape", 1, Transform{}, k_skin_flags, k_skin_stride, 0, -1, -1,
                      skinned_vertex_bytes(k_clean), {0, 1, 2}),
  };
  const auto nif = fo4::nif::read_nif(build_nif({"Root", "Body"}, blocks, {0}));
  const auto checks = fo4::nif::skin_checks(nif, fo4::nif::read_shapes(nif));
  EXPECT_EQ(checks.at(0).failure,
            "shape 'Body' (block 1) has no bind transforms: its skin reference is not a BSSkin::Instance block");
}

TEST(NifSkinChecks, BoneNameThatNamesNoNodeFailsTheResolveCheck) {
  const auto nif = fo4::nif::read_nif(skinned_nif(k_clean, 5, name_only_block(3)));
  const auto checks = fo4::nif::skin_checks(nif, fo4::nif::read_shapes(nif));
  EXPECT_EQ(checks.at(1).failure, "shape 'Body' (block 1) bone 'Bone1' does not name a node in this file");
}

TEST(NifSkinChecks, WeightsOnAShapeWithoutASkinInstanceAreNotChecked) {
  auto vertices = k_clean;
  vertices[1].weights[0] = 0x3800;
  vertices[1].weights[1] = 0;
  const std::vector<Block> blocks{
      named_node_block("NiNode", 0, Transform{}, {1}),
      shape_with_refs("BSTriShape", 1, Transform{}, k_skin_flags, k_skin_stride, -1, -1, -1,
                      skinned_vertex_bytes(vertices), {0, 1, 2}),
  };
  const auto nif = fo4::nif::read_nif(build_nif({"Root", "Body"}, blocks, {0}));
  for (const auto& check : fo4::nif::skin_checks(nif, fo4::nif::read_shapes(nif))) {
    EXPECT_EQ(check.failure, "") << check.name;
  }
}

TEST(NifSkinChecks, BoneIndexPastTheListFailsTheShapeParseCheck) {
  auto vertices = k_clean;
  vertices[0].bones[0] = 5;
  const auto report = fo4::nif::verify_nif(fo4::nif::read_nif(skinned_nif(vertices)));
  EXPECT_EQ(report.checks.at(3).name, "shapes parse");
  EXPECT_NE(report.checks.at(3).failure.find("bone index is past the end of the skin's bone list"), std::string::npos);
}

TEST(NifSkinChecksReal, VanillaSkinnedShapesGiveNoFindings) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::map<std::string, std::size_t> failures;
  std::size_t nifs = 0;
  std::size_t skinned_shapes = 0;
  std::size_t parse_failures = 0;
  std::string first_failure;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); i += 37) {
      const auto& path = reader.entries()[i].path;
      if (lower(std::filesystem::path(path).extension().string()) != ".nif") continue;
      ++nifs;
      try {
        const auto bytes = reader.extract(i);
        const auto nif = fo4::nif::read_nif(bytes);
        const auto shapes = fo4::nif::read_shapes(nif);
        for (const auto& shape : shapes) {
          if (!shape.bones.empty()) ++skinned_shapes;
        }
        for (const auto& check : fo4::nif::skin_checks(nif, shapes)) {
          if (check.failure.empty()) continue;
          ++failures[check.name];
          if (first_failure.empty()) first_failure = path + ": " + check.failure;
        }
      } catch (const fo4::parse_error& error) {
        ++parse_failures;
        ADD_FAILURE() << path << ": " << error.what();
      }
    }
  }

  for (const auto& [name, count] : failures) std::cout << "skin check fires on vanilla: " << name << ": " << count << '\n';
  std::cout << "nifs " << nifs << ", skinned shapes " << skinned_shapes << ", parse failures " << parse_failures << '\n';
  RecordProperty("skinned_shape_count", std::to_string(skinned_shapes));
  RecordProperty("skin_check_nif_count", std::to_string(nifs));
  EXPECT_GT(skinned_shapes, 0U);
  EXPECT_TRUE(failures.empty()) << first_failure;
}

const std::vector<SkinnedVertex> k_clean_two_bone{
    {{0.0f, 0.0f, 0.0f}, {0x3C00, 0, 0, 0}, {0, 0, 0, 0}},
    {{1.0f, 0.0f, 0.0f}, {0x3800, 0x3800, 0, 0}, {0, 1, 0, 0}},
    {{0.0f, 1.0f, 0.0f}, {0x3800, 0x3800, 0, 0}, {1, 0, 0, 0}},
};

std::string describe(const fo4::nif::SkinReport& report) {
  std::string text;
  for (const auto& finding : report.findings) {
    if (!text.empty()) text += "; ";
    text += finding.where + ": " + finding.what;
  }
  return text.empty() ? "no findings" : text;
}

TEST(SkinValidate, WarnsAboutABoneThatMovesNoVertex) {
  const std::vector<SkinnedVertex> one_bone{
      {{0.0f, 0.0f, 0.0f}, {0x3C00, 0, 0, 0}, {0, 0, 0, 0}},
      {{1.0f, 0.0f, 0.0f}, {0x3C00, 0, 0, 0}, {0, 0, 0, 0}},
      {{0.0f, 1.0f, 0.0f}, {0x3C00, 0, 0, 0}, {0, 0, 0, 0}},
  };
  const auto nif = fo4::nif::read_nif(skinned_nif(one_bone));
  const auto report = fo4::nif::validate_skin(nif, fo4::nif::read_shapes(nif).at(0));
  EXPECT_TRUE(report.ok()) << describe(report);
  EXPECT_EQ(report.used_bones, 1U);
  ASSERT_EQ(report.warnings(), 1U);
  EXPECT_EQ(report.findings.at(0).level, fo4::nif::SkinFindingLevel::warning);
  EXPECT_EQ(report.findings.at(0).where, "bones");
  EXPECT_EQ(report.findings.at(0).what, "1 move no vertex of this shape: Bone1");
}

TEST(SkinValidate, ErrorsARepeatedBoneAndAVertexThatMovesNothing) {
  auto vertices = k_clean_two_bone;
  vertices[1].bones[0] = 0;
  vertices[1].bones[1] = 0;
  vertices[2].weights[0] = 0;
  vertices[2].weights[1] = 0;
  const auto nif = fo4::nif::read_nif(skinned_nif(vertices));
  const auto report = fo4::nif::validate_skin(nif, fo4::nif::read_shapes(nif).at(0));
  EXPECT_FALSE(report.ok()) << describe(report);
  ASSERT_EQ(report.errors(), 2U);
  EXPECT_EQ(report.findings.at(0).what, "1 put the same bone in two slots of one vertex");
  EXPECT_EQ(report.findings.at(1).what, "1 have no weight at all, so nothing moves them");
}

TEST(SkinValidate, AcceptsACleanTwoBoneSkin) {
  const auto nif = fo4::nif::read_nif(skinned_nif(k_clean_two_bone));
  const auto report = fo4::nif::validate_skin(nif, fo4::nif::read_shapes(nif).at(0));
  EXPECT_TRUE(report.ok()) << describe(report);
  EXPECT_EQ(report.findings.size(), 0U);
  EXPECT_EQ(report.used_bones, 2U);
  EXPECT_EQ(report.bind_transforms, 2U);
}

TEST(SkinBinding, NamesMatchTheSkeletonIgnoringCaseAndCountBoundVertices) {
  const auto nif = fo4::nif::read_nif(skinned_nif(k_clean_two_bone));
  const std::vector<std::string> skeleton{"BONE1", "bone0", "Spine"};
  const auto report = fo4::nif::bind_skin_to_skeleton(fo4::nif::read_shapes(nif).at(0), skeleton);
  ASSERT_EQ(report.bones.size(), 2U);
  EXPECT_EQ(report.bones[0].match, fo4::nif::SkinBoneMatch::exact);
  EXPECT_EQ(report.bones[0].skeleton_bone, 1);
  EXPECT_EQ(report.bones[1].skeleton_bone, 0);
  EXPECT_EQ(report.exact, 2U);
  EXPECT_TRUE(report.complete());
  EXPECT_EQ(report.fully_bound_vertices, 3U);
  EXPECT_EQ(report.warning, "");
}

TEST(SkinBinding, UnmatchedBoneIsNamedWithTheVerticesItMoves) {
  const auto nif = fo4::nif::read_nif(skinned_nif(k_clean_two_bone));
  const std::vector<std::string> skeleton{"Bone0", "Spine"};
  const auto report = fo4::nif::bind_skin_to_skeleton(fo4::nif::read_shapes(nif).at(0), skeleton);
  EXPECT_EQ(report.exact, 1U);
  EXPECT_EQ(report.unmatched, 1U);
  EXPECT_FALSE(report.complete());
  EXPECT_EQ(report.bones[1].match, fo4::nif::SkinBoneMatch::unmatched);
  EXPECT_EQ(report.bones[1].skeleton_bone, -1);
  EXPECT_EQ(report.bones[0].weighted_vertices, 3U);
  EXPECT_EQ(report.bones[1].weighted_vertices, 2U);
  EXPECT_EQ(report.fully_bound_vertices, 1U);
  EXPECT_NE(report.warning.find("1 bone matches no skeleton bone and no helper node: Bone1"), std::string::npos)
      << report.warning;
}

TEST(SkinBinding, SkinSuffixOnlyApproximatesAndNeverBeatsAnExactName) {
  const auto nif = fo4::nif::read_nif(
      skinned_nif(k_clean_two_bone, 5, named_node_block("NiNode", 3, Transform{}, {}), 2, {"Thigh_skin", "Calf"}));
  const auto shape = fo4::nif::read_shapes(nif).at(0);

  const std::vector<std::string> plain{"Thigh", "Calf"};
  const auto guess = fo4::nif::bind_skin_to_skeleton(shape, plain);
  EXPECT_EQ(guess.bones[0].match, fo4::nif::SkinBoneMatch::skin_parent);
  EXPECT_EQ(guess.bones[0].skeleton_bone, 0);
  EXPECT_EQ(guess.skin_parent, 1U);
  EXPECT_EQ(guess.exact, 1U);
  EXPECT_FALSE(guess.complete());
  EXPECT_EQ(guess.fully_bound_vertices, 0U);
  EXPECT_NE(guess.warning.find("Thigh_skin"), std::string::npos);

  const std::vector<std::string> skinned{"Thigh", "Thigh_skin", "Calf"};
  const auto exact = fo4::nif::bind_skin_to_skeleton(shape, skinned);
  EXPECT_EQ(exact.bones[0].match, fo4::nif::SkinBoneMatch::exact);
  EXPECT_EQ(exact.bones[0].skeleton_bone, 1);
  EXPECT_EQ(exact.skin_parent, 0U);
}

TEST(SkinBinding, HelperNodeResolvesThroughItsParentChainInASkeletonNif) {
  const auto nif = fo4::nif::read_nif(
      skinned_nif(k_clean_two_bone, 5, named_node_block("NiNode", 3, Transform{}, {}), 2, {"Helper", "Bone1"}));
  const auto tree = fo4::nif::read_nif(helper_tree_nif());
  const std::vector<std::string> skeleton{"Pelvis", "Bone1"};
  const std::vector<fo4::nif::SkinNodeSource> sources{{&tree, "skeleton.nif"}};

  const auto without = fo4::nif::bind_skin_to_skeleton(fo4::nif::read_shapes(nif).at(0), skeleton);
  EXPECT_EQ(without.bones[0].match, fo4::nif::SkinBoneMatch::unmatched);

  const auto report = fo4::nif::bind_skin_to_skeleton(fo4::nif::read_shapes(nif).at(0), skeleton, sources);
  EXPECT_EQ(report.bones[0].match, fo4::nif::SkinBoneMatch::node_chain);
  EXPECT_EQ(report.bones[0].skeleton_bone, 0);
  EXPECT_EQ(report.bones[0].via, "Pelvis");
  EXPECT_EQ(report.bones[0].source, "skeleton.nif");
  EXPECT_EQ(report.node_chain, 1U);
  EXPECT_EQ(report.unmatched, 0U);
  EXPECT_EQ(report.fully_bound_vertices, 0U);
}

TEST(SkinBinding, RepeatedSkeletonNameBindsTheFirstBoneAndIsFlagged) {
  const auto nif = fo4::nif::read_nif(skinned_nif(k_clean_two_bone));
  const std::vector<std::string> skeleton{"Bone0", "Bone0", "Bone1"};
  const auto report = fo4::nif::bind_skin_to_skeleton(fo4::nif::read_shapes(nif).at(0), skeleton);
  EXPECT_EQ(report.bones[0].skeleton_bone, 0);
  EXPECT_TRUE(report.bones[0].ambiguous);
  EXPECT_FALSE(report.bones[1].ambiguous);
  EXPECT_EQ(report.ambiguous, 1U);
  EXPECT_NE(report.warning.find("Bone0 matches more than one skeleton bone or helper node"), std::string::npos)
      << report.warning;
}

TEST(SkinBinding, NodeChainsToDifferentBonesAreFlaggedAndTheFirstSourceWins) {
  const auto nif = fo4::nif::read_nif(
      skinned_nif(k_clean_two_bone, 5, named_node_block("NiNode", 3, Transform{}, {}), 2, {"Helper", "Bone1"}));
  const auto shape = fo4::nif::read_shapes(nif).at(0);
  const auto under_pelvis = fo4::nif::read_nif(helper_tree_nif("Pelvis"));
  const auto under_spine = fo4::nif::read_nif(helper_tree_nif("Spine"));
  const std::vector<std::string> skeleton{"Pelvis", "Spine", "Bone1"};

  const std::vector<fo4::nif::SkinNodeSource> pelvis_first{{&under_pelvis, "a.nif"}, {&under_spine, "b.nif"}};
  const auto first = fo4::nif::bind_skin_to_skeleton(shape, skeleton, pelvis_first);
  EXPECT_EQ(first.bones[0].match, fo4::nif::SkinBoneMatch::node_chain);
  EXPECT_EQ(first.bones[0].skeleton_bone, 0);
  EXPECT_EQ(first.bones[0].via, "Pelvis");
  EXPECT_EQ(first.bones[0].source, "a.nif");
  EXPECT_TRUE(first.bones[0].ambiguous);
  EXPECT_EQ(first.ambiguous, 1U);
  EXPECT_NE(first.warning.find("Helper matches more than one skeleton bone or helper node"), std::string::npos)
      << first.warning;

  const std::vector<fo4::nif::SkinNodeSource> spine_first{{&under_spine, "b.nif"}, {&under_pelvis, "a.nif"}};
  const auto second = fo4::nif::bind_skin_to_skeleton(shape, skeleton, spine_first);
  EXPECT_EQ(second.bones[0].skeleton_bone, 1);
  EXPECT_EQ(second.bones[0].via, "Spine");
  EXPECT_EQ(second.bones[0].source, "b.nif");
  EXPECT_TRUE(second.bones[0].ambiguous);

  const std::vector<fo4::nif::SkinNodeSource> agree{{&under_pelvis, "a.nif"}, {&under_pelvis, "c.nif"}};
  EXPECT_FALSE(fo4::nif::bind_skin_to_skeleton(shape, skeleton, agree).bones[0].ambiguous);
}

TEST(SkinBinding, NodeChainOntoARepeatedSkeletonNameKeepsTheFirstBoneIndexAndIsFlagged) {
  const auto nif = fo4::nif::read_nif(
      skinned_nif(k_clean_two_bone, 5, named_node_block("NiNode", 3, Transform{}, {}), 2, {"Helper", "Bone1"}));
  const auto tree = fo4::nif::read_nif(helper_tree_nif("Pelvis"));
  const std::vector<std::string> skeleton{"Spine", "Pelvis", "Pelvis", "Bone1"};
  const std::vector<fo4::nif::SkinNodeSource> sources{{&tree, "skeleton.nif"}};
  const auto report = fo4::nif::bind_skin_to_skeleton(fo4::nif::read_shapes(nif).at(0), skeleton, sources);
  EXPECT_EQ(report.bones[0].match, fo4::nif::SkinBoneMatch::node_chain);
  EXPECT_EQ(report.bones[0].skeleton_bone, 1);
  EXPECT_TRUE(report.bones[0].ambiguous);
}

TEST(SkinBinding, ANonFiniteWeightOnAnUnmatchedBoneStillCountsAsWeighted) {
  const auto nif = fo4::nif::read_nif(skinned_nif(k_clean_two_bone));
  auto shape = fo4::nif::read_shapes(nif).at(0);
  for (std::size_t slot = 0; slot < 4; ++slot) {
    shape.weights[slot] = slot == 0 ? 1.0f : 0.0f;
    shape.bone_indices[slot] = 0;
  }
  const std::vector<std::string> skeleton{"Bone0"};
  const auto before = fo4::nif::bind_skin_to_skeleton(shape, skeleton);
  EXPECT_EQ(before.bones[1].weighted_vertices, 2U);
  EXPECT_EQ(before.fully_bound_vertices, 1U);

  shape.weights[1] = std::numeric_limits<float>::quiet_NaN();
  shape.bone_indices[1] = 1;
  const auto report = fo4::nif::bind_skin_to_skeleton(shape, skeleton);
  EXPECT_EQ(report.bones[1].match, fo4::nif::SkinBoneMatch::unmatched);
  EXPECT_EQ(report.bones[1].weighted_vertices, 3U);
  EXPECT_EQ(report.fully_bound_vertices, 0U);
}

TEST(SkinBinding, RefusesAShapeThatIsNotReadablySkinned) {
  const std::vector<std::string> skeleton{"Bone0"};

  const fo4::nif::Shape plain;
  EXPECT_THROW(fo4::nif::bind_skin_to_skeleton(plain, skeleton), std::invalid_argument);

  const auto nif = fo4::nif::read_nif(skinned_nif(k_clean_two_bone));
  auto lost = fo4::nif::read_shapes(nif).at(0);
  lost.skin_lost = true;
  EXPECT_THROW(fo4::nif::bind_skin_to_skeleton(lost, skeleton), std::invalid_argument);
  lost.warning = "skin instance type is not supported";
  try {
    fo4::nif::bind_skin_to_skeleton(lost, skeleton);
    ADD_FAILURE() << "a lost skin must be refused";
  } catch (const std::invalid_argument& error) {
    EXPECT_NE(std::string(error.what()).find("skin instance type is not supported"), std::string::npos)
        << error.what();
  }

  auto short_weights = fo4::nif::read_shapes(nif).at(0);
  short_weights.weights.pop_back();
  EXPECT_THROW(fo4::nif::bind_skin_to_skeleton(short_weights, skeleton), std::invalid_argument);

  auto stray_index = fo4::nif::read_shapes(nif).at(0);
  stray_index.bone_indices[0] = 9;
  EXPECT_THROW(fo4::nif::bind_skin_to_skeleton(stray_index, skeleton), std::invalid_argument);
}

}  // namespace test_nif_skin_checks_suite

namespace test_nif_audit_suite {

using fo4::nif::NifAuditFinding;
using fo4::nif::Transform;
using namespace nif_build;

namespace {

std::vector<fo4::nif::NifAuditFinding> audit_bytes(const std::vector<std::byte>& bytes) {
  return fo4::nif::audit_nif(fo4::nif::read_nif(std::span<const std::byte>(bytes)));
}

Block texture_set_block(const std::vector<std::string>& paths) {
  Writer writer;
  writer.u32(static_cast<std::uint32_t>(paths.size()));
  for (const auto& path : paths) writer.sized(path);
  return Block{"BSShaderTextureSet", writer.bytes()};
}

Block node_with_extras(std::string type, std::int32_t name, const Transform& xf,
                       const std::vector<std::int32_t>& children,
                       const std::vector<std::int32_t>& extras) {
  Writer writer;
  writer.i32(name);
  writer.u32(static_cast<std::uint32_t>(extras.size()));
  for (const auto ref : extras) writer.i32(ref);
  writer.i32(-1);
  writer.u32(0);
  writer.transform(xf);
  writer.i32(-1);
  writer.u32(static_cast<std::uint32_t>(children.size()));
  for (const auto child : children) writer.i32(child);
  return Block{std::move(type), writer.bytes()};
}

std::vector<std::string> clean_texture_paths() {
  std::vector<std::string> paths(10, "textures\\clean.dds");
  return paths;
}

const NifAuditFinding* find_rule(const std::vector<NifAuditFinding>& findings,
                                 std::string_view rule) {
  const auto found = std::find_if(findings.begin(), findings.end(),
                                  [&](const NifAuditFinding& finding) {
                                    return finding.rule == rule;
                                  });
  return found == findings.end() ? nullptr : &*found;
}

}

TEST(NifAudit, CleanFallout4NifHasNoFindings) {
  const auto nif = build_nif({"root", "shape", "material"},
                             {node_block("BSFadeNode", Transform{}, {1}),
                              shape_with_refs("BSTriShape", 1, Transform{}, k_full, 16, -1, 2, -1,
                                              triangle_vertices(), {0, 1, 2}),
                              lighting_shader_block(2, 3), texture_set_block(clean_texture_paths())},
                             {0});
  EXPECT_TRUE(audit_bytes(nif).empty());
}

TEST(NifAudit, DetectsZeroAndTwoRoots) {
  const auto none = build_nif({"root"}, {node_block("BSFadeNode", Transform{}, {})}, {});
  const auto zero = audit_bytes(none);
  ASSERT_NE(find_rule(zero, fo4::nif::k_audit_root_count), nullptr);

  const auto two = build_nif({"a", "b"},
                             {node_block("BSFadeNode", Transform{}, {}),
                              node_block("BSFadeNode", Transform{}, {})},
                             {0, 1});
  const auto both = audit_bytes(two);
  const auto* finding = find_rule(both, fo4::nif::k_audit_root_count);
  ASSERT_NE(finding, nullptr);
  EXPECT_NE(finding->message.find("2"), std::string::npos);
}

TEST(NifAudit, DetectsRootThatIsNotANode) {
  const auto nif = build_nif({"shape"}, {triangle_block("BSTriShape", Transform{})}, {0});
  const auto findings = audit_bytes(nif);
  const auto* finding = find_rule(findings, fo4::nif::k_audit_root_not_node);
  ASSERT_NE(finding, nullptr);
  EXPECT_EQ(finding->block, 0U);
}

TEST(NifAudit, DetectsShapeOutsideAnyNode) {
  const auto nif = build_nif({"root"},
                             {node_block("BSFadeNode", Transform{}, {}),
                              shape_block("BSTriShape", 0, Transform{}, k_full, 16,
                                          triangle_vertices(), {0, 1, 2})},
                             {0});
  const auto findings = audit_bytes(nif);
  const auto* finding = find_rule(findings, fo4::nif::k_audit_shape_outside_node);
  ASSERT_NE(finding, nullptr);
  EXPECT_EQ(finding->block, 1U);
}

TEST(NifAudit, DetectsExtraDataReferenceOutsideTheBlockTable) {
  const auto nif = build_nif({"root"},
                             {node_with_extras("BSFadeNode", 0, Transform{}, {}, {99})}, {0});
  const auto findings = audit_bytes(nif);
  const auto* finding = find_rule(findings, fo4::nif::k_audit_extra_ref);
  ASSERT_NE(finding, nullptr);
  EXPECT_EQ(finding->block, 0U);
}

TEST(NifAudit, DetectsOlderGameGeometryBlock) {
  const auto nif = build_nif({"root"},
                             {node_block("BSFadeNode", Transform{}, {1}),
                              shape_block("NiTriShape", 0, Transform{}, k_full, 16,
                                          triangle_vertices(), {0, 1, 2})},
                             {0});
  const auto findings = audit_bytes(nif);
  const auto* finding = find_rule(findings, fo4::nif::k_audit_geometry_not_fo4);
  ASSERT_NE(finding, nullptr);
  EXPECT_EQ(finding->block, 1U);
}

TEST(NifAudit, DetectsShapeShaderThatIsNotFallout4) {
  const auto nif = build_nif({"root", "shape"},
                             {node_block("BSFadeNode", Transform{}, {1}),
                              shape_with_refs("BSTriShape", 1, Transform{}, k_full, 16, -1, 2, -1,
                                              triangle_vertices(), {0, 1, 2}),
                              Block{"BSShaderPPLightingProperty", {}}},
                             {0});
  const auto findings = audit_bytes(nif);
  const auto* finding = find_rule(findings, fo4::nif::k_audit_shader_not_fo4);
  ASSERT_NE(finding, nullptr);
  EXPECT_EQ(finding->block, 1U);
}

TEST(NifAudit, DetectsTextureSetWithAForeignSlotCount) {
  const auto nif = build_nif({"root", "shape", "material"},
                             {node_block("BSFadeNode", Transform{}, {1}),
                              shape_with_refs("BSTriShape", 1, Transform{}, k_full, 16, -1, 2, -1,
                                              triangle_vertices(), {0, 1, 2}),
                              lighting_shader_block(2, 3),
                              texture_set_block({"textures\\a.dds", "textures\\b.dds"})},
                             {0});
  const auto findings = audit_bytes(nif);
  const auto* finding = find_rule(findings, fo4::nif::k_audit_texture_slots);
  ASSERT_NE(finding, nullptr);
  EXPECT_EQ(finding->block, 3U);
  EXPECT_NE(finding->message.find("2"), std::string::npos);
}

TEST(NifAudit, ReportsATextureSetPastTheReaderSlotCap) {
  const auto nif = build_nif({"root", "shape", "material"},
                             {node_block("BSFadeNode", Transform{}, {1}),
                              shape_with_refs("BSTriShape", 1, Transform{}, k_full, 16, -1, 2, -1,
                                              triangle_vertices(), {0, 1, 2}),
                              lighting_shader_block(2, 3),
                              texture_set_block(std::vector<std::string>(4097, std::string{}))},
                             {0});
  const auto findings = audit_bytes(nif);
  const auto* finding = find_rule(findings, fo4::nif::k_audit_texture_slots);
  ASSERT_NE(finding, nullptr);
  EXPECT_EQ(finding->block, 3U);
  EXPECT_NE(finding->message.find("4,096"), std::string::npos);
}

TEST(NifAudit, DetectsShaderNameWithSurroundingWhitespace) {
  const auto nif = build_nif({"root", "shape", " material "},
                             {node_block("BSFadeNode", Transform{}, {1}),
                              shape_with_refs("BSTriShape", 1, Transform{}, k_full, 16, -1, 2, -1,
                                              triangle_vertices(), {0, 1, 2}),
                              lighting_shader_block(2, 3), texture_set_block(clean_texture_paths())},
                             {0});
  const auto findings = audit_bytes(nif);
  const auto* finding = find_rule(findings, fo4::nif::k_audit_shader_name_space);
  ASSERT_NE(finding, nullptr);
  EXPECT_EQ(finding->block, 2U);
}

TEST(NifAudit, DetectsTexturePathsThatAreNotRelativeDataPaths) {
  auto paths = clean_texture_paths();
  paths[0] = " textures\\padded.dds ";
  paths[1] = "C:\\absolute\\path.dds";
  paths[2] = "..\\escape.dds";
  const auto nif = build_nif({"root", "shape", "material"},
                             {node_block("BSFadeNode", Transform{}, {1}),
                              shape_with_refs("BSTriShape", 1, Transform{}, k_full, 16, -1, 2, -1,
                                              triangle_vertices(), {0, 1, 2}),
                              lighting_shader_block(2, 3), texture_set_block(paths)},
                             {0});
  const auto findings = audit_bytes(nif);
  const auto* padded = find_rule(findings, fo4::nif::k_audit_texture_path_space);
  ASSERT_NE(padded, nullptr);
  EXPECT_EQ(padded->block, 3U);
  const auto* absolute = find_rule(findings, fo4::nif::k_audit_texture_path_absolute);
  ASSERT_NE(absolute, nullptr);
  EXPECT_NE(absolute->message.find("slot 1"), std::string::npos);
  const auto* parent = find_rule(findings, fo4::nif::k_audit_texture_path_parent);
  ASSERT_NE(parent, nullptr);
  EXPECT_NE(parent->message.find("slot 2"), std::string::npos);
}

TEST(NifAudit, DetectsAChildReferenceBelowTheNullSentinel) {
  const auto negative = build_nif({"root"}, {node_block("BSFadeNode", Transform{}, {-2})}, {0});
  const auto audit_below = audit_bytes(negative);
  const auto* below = find_rule(audit_below, fo4::nif::k_audit_child_below_null);
  ASSERT_NE(below, nullptr);
  EXPECT_EQ(below->block, 0U);
  EXPECT_NE(below->message.find("-2"), std::string::npos);
}

TEST(NifAudit, DetectsADuplicateChildReference) {
  const auto nif = build_nif({"root", "child"},
                             {node_block("BSFadeNode", Transform{}, {1, 1}),
                              node_block("NiNode", Transform{}, {})},
                             {0});
  const auto audit_finding = audit_bytes(nif);
  const auto* finding = find_rule(audit_finding, fo4::nif::k_audit_child_duplicate);
  ASSERT_NE(finding, nullptr);
  EXPECT_EQ(finding->block, 0U);
}

TEST(NifAudit, DetectsAChildCycle) {
  const auto nif = build_nif({"root", "a", "b", "c"},
                             {node_block("BSFadeNode", Transform{}, {1}),
                              node_block("NiNode", Transform{}, {2}),
                              node_block("NiNode", Transform{}, {3}),
                              node_block("NiNode", Transform{}, {1})},
                             {0});
  const auto audit_finding = audit_bytes(nif);
  const auto* finding = find_rule(audit_finding, fo4::nif::k_audit_child_cycle);
  ASSERT_NE(finding, nullptr);
}

TEST(NifAudit, DetectsMultipleParentsForOneBlock) {
  const auto nif = build_nif({"root", "left", "right", "shared"},
                             {node_block("BSFadeNode", Transform{}, {1, 2}),
                              node_block("NiNode", Transform{}, {3}),
                              node_block("NiNode", Transform{}, {3}),
                              node_block("NiNode", Transform{}, {})},
                             {0});
  const auto audit_finding = audit_bytes(nif);
  const auto* finding = find_rule(audit_finding, fo4::nif::k_audit_child_multiple_parents);
  ASSERT_NE(finding, nullptr);
  EXPECT_EQ(finding->block, 3U);
}

TEST(NifAudit, DetectsShapeReferencesOutsideTheBlockTable) {
  const auto nif = build_nif({"root", "shape"},
                             {node_block("BSFadeNode", Transform{}, {1}),
                              shape_with_refs("BSTriShape", 1, Transform{}, k_full, 16, 9, 9, 9,
                                              triangle_vertices(), {0, 1, 2})},
                             {0});
  const auto findings = audit_bytes(nif);
  const auto* finding = find_rule(findings, fo4::nif::k_audit_shape_reference);
  ASSERT_NE(finding, nullptr);
  EXPECT_EQ(finding->block, 1U);
  EXPECT_NE(finding->message.find("outside the block table"), std::string::npos);
}

TEST(NifAudit, DetectsSkinBoneReferenceThatIsNotANode) {
  const auto nif = build_nif({"root"},
                             {node_block("BSFadeNode", Transform{}, {}),
                              skin_instance_block(2, {0, 9}),
                              bone_data_block(2)},
                             {0});
  const auto audit_finding = audit_bytes(nif);
  const auto* finding = find_rule(audit_finding, fo4::nif::k_audit_skin_bone);
  ASSERT_NE(finding, nullptr);
  EXPECT_EQ(finding->block, 1U);
  EXPECT_NE(finding->message.find("9"), std::string::npos);
}

TEST(NifAudit, DetectsSkinDataReferenceThatIsNotBoneData) {
  const auto wrong_type = build_nif({"root"},
                                    {node_block("BSFadeNode", Transform{}, {}),
                                     skin_instance_block(0, {0})},
                                    {0});
  const auto audit_wrong = audit_bytes(wrong_type);
  const auto* wrong = find_rule(audit_wrong, fo4::nif::k_audit_skin_data);
  ASSERT_NE(wrong, nullptr);
  EXPECT_NE(wrong->message.find("BSSkin::BoneData"), std::string::npos);

  const auto beyond = build_nif({"root"},
                                {node_block("BSFadeNode", Transform{}, {}),
                                 skin_instance_block(9, {0})},
                                {0});
  const auto audit_out_of_range = audit_bytes(beyond);
  const auto* out_of_range = find_rule(audit_out_of_range, fo4::nif::k_audit_skin_data);
  ASSERT_NE(out_of_range, nullptr);
  EXPECT_NE(out_of_range->message.find("outside the block table"), std::string::npos);
}

TEST(NifAudit, DetectsSkinBoneCountMismatch) {
  const auto nif = build_nif({"root"},
                             {node_block("BSFadeNode", Transform{}, {}),
                              skin_instance_block(2, {0, 0}),
                              bone_data_block(1)},
                             {0});
  const auto audit_finding = audit_bytes(nif);
  const auto* finding = find_rule(audit_finding, fo4::nif::k_audit_skin_bone_count);
  ASSERT_NE(finding, nullptr);
  EXPECT_EQ(finding->block, 1U);
  EXPECT_NE(finding->message.find("2 bone references"), std::string::npos);
}

namespace {

Block multi_bound_node_block(std::int32_t bound) {
  Writer writer;
  writer.i32(0);
  writer.u32(0);
  writer.i32(-1);
  writer.u32(0);
  writer.transform(Transform{});
  writer.i32(-1);
  writer.u32(0);
  writer.i32(bound);
  return Block{"BSMultiBoundNode", writer.bytes()};
}

Block multi_bound_block(std::int32_t data) {
  Writer writer;
  writer.i32(data);
  return Block{"BSMultiBound", writer.bytes()};
}

Block multi_bound_data_block(std::string_view type) {
  Writer writer;
  for (int index = 0; index < 8; ++index) writer.f32(0.0f);
  return Block{std::string{type}, writer.bytes()};
}

}

TEST(NifAudit, AcceptsASkinReferenceToAnInstance) {
  const auto nif = build_nif({"root", "shape"},
                             {node_block("BSFadeNode", Transform{}, {1}),
                              shape_with_refs("BSTriShape", 1, Transform{}, k_full, 16, 2, -1, -1,
                                              triangle_vertices(), {0, 1, 2}),
                              skin_instance_block(3, {0}), bone_data_block(1)},
                             {0});
  EXPECT_TRUE(audit_bytes(nif).empty());
}

TEST(NifAudit, DetectsASkinReferenceThatIsNotAnInstance) {
  const auto nif = build_nif({"root", "shape"},
                             {node_block("BSFadeNode", Transform{}, {1}),
                              shape_with_refs("BSTriShape", 1, Transform{}, k_full, 16, 0, -1, -1,
                                              triangle_vertices(), {0, 1, 2})},
                             {0});
  const auto audit_finding = audit_bytes(nif);
  const auto* finding = find_rule(audit_finding, fo4::nif::k_audit_skin_reference);
  ASSERT_NE(finding, nullptr);
  EXPECT_EQ(finding->block, 1U);
  EXPECT_NE(finding->message.find("BSSkin::Instance"), std::string::npos);
}

TEST(NifAudit, AcceptsABoundChainWithObbData) {
  const auto nif = build_nif({"root"},
                             {node_block("BSFadeNode", Transform{}, {1}),
                              multi_bound_node_block(2), multi_bound_block(3),
                              multi_bound_data_block("BSMultiBoundOBB")},
                             {0});
  EXPECT_TRUE(audit_bytes(nif).empty());
}

TEST(NifAudit, DetectsABoundReferenceThatIsNotABound) {
  const auto nif = build_nif({"root"},
                             {node_block("BSFadeNode", Transform{}, {1}),
                              multi_bound_node_block(0), multi_bound_block(3),
                              multi_bound_data_block("BSMultiBoundAABB")},
                             {0});
  const auto audit_finding = audit_bytes(nif);
  const auto* finding = find_rule(audit_finding, fo4::nif::k_audit_multi_bound);
  ASSERT_NE(finding, nullptr);
  EXPECT_EQ(finding->block, 1U);
}

TEST(NifAudit, DetectsBoundDataThatIsNotABoundDataBlock) {
  const auto nif = build_nif({"root"},
                             {node_block("BSFadeNode", Transform{}, {1}),
                              multi_bound_node_block(2), multi_bound_block(0),
                              multi_bound_data_block("BSMultiBoundAABB")},
                             {0});
  const auto audit_finding = audit_bytes(nif);
  const auto* finding = find_rule(audit_finding, fo4::nif::k_audit_multi_bound);
  ASSERT_NE(finding, nullptr);
  EXPECT_EQ(finding->block, 2U);
}

TEST(NifAudit, DetectsAChildReferenceOutsideTheBlockTable) {
  const auto nif = build_nif({"root"}, {node_block("BSMasterParticleSystem", Transform{}, {5})}, {0});
  const auto findings = audit_bytes(nif);
  const auto* finding = find_rule(findings, fo4::nif::k_audit_child_outside);
  ASSERT_NE(finding, nullptr);
  EXPECT_EQ(finding->block, 0U);
  EXPECT_NE(finding->message.find("5"), std::string::npos);
}

// Detects: a shape, shader or skin block too short to read being skipped silently, so the audit reports a clean file.
TEST(NifAudit, ReportsABlockItCannotReadOnce) {
  Writer short_block;
  short_block.u32(0);
  const auto nif = build_nif({"root"},
                             {node_block("BSFadeNode", Transform{}, {1}),
                              Block{"BSTriShape", short_block.bytes()},
                              Block{"BSLightingShaderProperty", short_block.bytes()},
                              Block{"BSSkin::Instance", short_block.bytes()}},
                             {0});
  const auto findings = audit_bytes(nif);
  std::vector<std::uint32_t> unreadable;
  for (const auto& finding : findings) {
    if (finding.rule == fo4::nif::k_audit_block_unreadable) unreadable.push_back(finding.block);
  }
  std::ranges::sort(unreadable);
  EXPECT_EQ(unreadable, (std::vector<std::uint32_t>{1U, 2U, 3U}));
}

}  // namespace test_nif_audit_suite

namespace test_nif_skin_stroke_cases {
namespace {

using fo4::nif::BrushMode;
using fo4::nif::Point;
using fo4::nif::VertexWeights;
using fo4::nif::WeightBrush;

VertexWeights vw(std::array<std::uint8_t, 4> bones, std::array<float, 4> weights) {
  VertexWeights record;
  record.bone = bones;
  record.weight = weights;
  return record;
}

float weight_for(const VertexWeights& record, std::uint8_t bone) {
  float total = 0.0f;
  for (std::size_t k = 0; k < 4; ++k) {
    if (record.weight[k] > 0.0f && record.bone[k] == bone) total += record.weight[k];
  }
  return total;
}

WeightBrush brush_for(BrushMode mode, std::uint32_t bone, float strength) {
  WeightBrush brush;
  brush.mode = mode;
  brush.bone = bone;
  brush.strength = strength;
  brush.falloff = fo4::nif::BrushFalloff::constant;
  return brush;
}

fo4::nif::WeightBrushReport stroke(std::vector<VertexWeights>& vertices, const std::vector<Point>& positions,
                                   const WeightBrush& brush, const std::vector<std::uint16_t>& triangles = {}) {
  return fo4::nif::apply_weight_brush(positions, triangles, vertices, brush, {});
}

}  // namespace

TEST(WeightBrush, BlurReachesTwoEdgesAndCrossesASeamThatSmoothDoesNot) {
  const auto root = vw({0, 0, 0, 0}, {1.0f, 0.0f, 0.0f, 0.0f});
  const auto other = vw({1, 0, 0, 0}, {1.0f, 0.0f, 0.0f, 0.0f});
  const std::vector<Point> positions{Point{0.0f, 0.0f, 0.0f}, Point{1.0f, 0.0f, 0.0f}, Point{0.0f, 1.0f, 0.0f},
                                     Point{1.0f, 0.0f, 0.0f}, Point{2.0f, 0.0f, 0.0f}, Point{2.0f, 1.0f, 0.0f}};
  const std::vector<std::uint16_t> triangles{0, 1, 2, 3, 4, 5};
  std::vector<VertexWeights> blurred{root, root, root, root, other, other};
  auto smoothed = blurred;
  auto brush = brush_for(BrushMode::blur, 0, 1.0f);
  brush.radius = 0.5f;
  stroke(blurred, positions, brush, triangles);
  brush.mode = BrushMode::smooth;
  stroke(smoothed, positions, brush, triangles);
  EXPECT_NEAR(weight_for(blurred[0], 1), 0.4f, 1e-5f);
  EXPECT_FLOAT_EQ(weight_for(smoothed[0], 1), 0.0f);
}

TEST(WeightBrush, GradientRampsFromTheStartWeightToTheTargetAlongTheLine) {
  const auto root = vw({0, 0, 0, 0}, {1.0f, 0.0f, 0.0f, 0.0f});
  std::vector<VertexWeights> vertices{root, root, root, root};
  const std::vector<Point> positions{Point{0.0f, 0.0f, 0.0f}, Point{0.5f, 0.0f, 0.0f}, Point{1.0f, 0.0f, 0.0f},
                                     Point{0.5f, 1.0f, 0.0f}};
  auto brush = brush_for(BrushMode::gradient, 1, 1.0f);
  brush.radius = 0.25f;
  brush.end = {1.0f, 0.0f, 0.0f};
  stroke(vertices, positions, brush);
  EXPECT_FLOAT_EQ(weight_for(vertices[0], 1), 0.0f);
  EXPECT_NEAR(weight_for(vertices[1], 1), 0.5f, 1e-5f);
  EXPECT_NEAR(weight_for(vertices[2], 1), 1.0f, 1e-5f);
  EXPECT_FLOAT_EQ(weight_for(vertices[3], 1), 0.0f);
  brush.end = brush.center;
  EXPECT_THROW(stroke(vertices, positions, brush), std::invalid_argument);
}

TEST(WeightBrush, FloodStopsAtTheConnectedPieceAndAtMaskedVertices) {
  const auto root = vw({0, 0, 0, 0}, {1.0f, 0.0f, 0.0f, 0.0f});
  const std::vector<Point> positions{Point{0.0f, 0.0f, 0.0f}, Point{1.0f, 0.0f, 0.0f}, Point{2.0f, 0.0f, 0.0f},
                                     Point{3.0f, 0.0f, 0.0f}, Point{4.0f, 0.0f, 0.0f}, Point{0.0f, 0.1f, 0.0f},
                                     Point{1.0f, 0.1f, 0.0f}, Point{2.0f, 0.1f, 0.0f}};
  const std::vector<std::uint16_t> triangles{0, 1, 2, 2, 3, 4, 5, 6, 7};
  auto brush = brush_for(BrushMode::flood, 1, 1.0f);
  brush.radius = 0.5f;
  std::vector<VertexWeights> vertices(positions.size(), root);
  const auto open = stroke(vertices, positions, brush, triangles);
  EXPECT_EQ(open.changed, 5U);
  EXPECT_FLOAT_EQ(weight_for(vertices[4], 1), 1.0f);
  EXPECT_FLOAT_EQ(weight_for(vertices[5], 1), 0.0f);

  std::vector<VertexWeights> fenced(positions.size(), root);
  const std::vector<std::uint32_t> mask{2};
  const auto report = fo4::nif::apply_weight_stroke(positions, triangles, fenced, brush,
                                                    std::span(&brush.center, 1), {}, mask);
  EXPECT_EQ(report.changed, 2U);
  EXPECT_FLOAT_EQ(weight_for(fenced[2], 1), 0.0f);
  EXPECT_FLOAT_EQ(weight_for(fenced[4], 1), 0.0f);
}

TEST(WeightBrush, AStrokeAccumulatesItsPointsAndLeavesMaskedVerticesAlone) {
  const auto root = vw({0, 0, 0, 0}, {1.0f, 0.0f, 0.0f, 0.0f});
  std::vector<VertexWeights> vertices{root, root};
  const std::vector<Point> positions{Point{0.0f, 0.0f, 0.0f}, Point{0.1f, 0.0f, 0.0f}};
  const std::vector<Point> centers{Point{0.0f, 0.0f, 0.0f}, Point{0.0f, 0.0f, 0.0f}};
  const std::vector<std::uint32_t> mask{1};
  const auto report = fo4::nif::apply_weight_stroke(positions, {}, vertices, brush_for(BrushMode::add, 1, 0.2f),
                                                    centers, {}, mask);
  EXPECT_EQ(report.in_reach, 2U);
  EXPECT_EQ(report.changed, 1U);
  EXPECT_EQ(report.skipped, 1U);
  EXPECT_NEAR(weight_for(vertices[0], 1), 0.4f, 1e-5f);
  EXPECT_FLOAT_EQ(weight_for(vertices[1], 1), 0.0f);
}

}  // namespace test_nif_skin_stroke_cases
