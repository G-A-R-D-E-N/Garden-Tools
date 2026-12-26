#include "fo4/c_api_nif.h"
#include "fo4/core/error.hpp"
#include "fo4/nif/nif.hpp"
#include "nif_build.hpp"
#include "fo4/weapon/weapon_fit.hpp"
#include "hkx_clip_fixture.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <nlohmann/json.hpp>
#include <zlib.h>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using fo4::nif::apply_connect_point_edits_json;
using fo4::nif::ConnectParentResolution;
using fo4::nif::ConnectPoint;
using fo4::nif::connect_parent_resolution;
using fo4::nif::connect_point_world_position;
using fo4::nif::NifFile;
using fo4::nif::read_connect_children;
using fo4::nif::read_connect_parents;
using fo4::nif::read_nif;
using nif_build::Block;
using nif_build::expect_parse_error;
using nif_build::Writer;

struct PointSpec {
  std::string parent;
  std::string name;
  float rotation[4];
  float translation[3];
  float scale;
};

Block named_node(std::uint32_t name, const std::vector<std::int32_t>& children,
                 const fo4::nif::Transform& transform = {}) {
  Writer w;
  w.i32(static_cast<std::int32_t>(name));
  w.u32(0);
  w.i32(-1);
  w.u32(0);
  w.transform(transform);
  w.i32(-1);
  w.u32(static_cast<std::uint32_t>(children.size()));
  for (const auto child : children) w.i32(child);
  return Block{"NiNode", w.bytes()};
}

Block parents_block(std::int32_t name, const std::vector<PointSpec>& points,
                    const std::vector<std::byte>& trailing = {}) {
  Writer w;
  w.i32(name);
  w.u32(static_cast<std::uint32_t>(points.size()));
  for (const auto& point : points) {
    w.sized(point.parent);
    w.sized(point.name);
    for (const float value : point.rotation) w.f32(value);
    for (const float value : point.translation) w.f32(value);
    w.f32(point.scale);
  }
  w.append(trailing);
  return Block{"BSConnectPoint::Parents", w.bytes()};
}

Block children_block(std::int32_t name, bool skinned, const std::vector<std::string>& names) {
  Writer w;
  w.i32(name);
  w.u8(static_cast<std::uint8_t>(skinned ? 1 : 0));
  w.u32(static_cast<std::uint32_t>(names.size()));
  for (const auto& value : names) w.sized(value);
  return Block{"BSConnectPoint::Children", w.bytes()};
}

PointSpec muzzle() {
  return PointSpec{"Chest", "P-Muzzle", {1.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 2.0f, 3.0f}, 1.0f};
}

PointSpec grip() {
  return PointSpec{"", "P-Grip", {0.5f, 0.5f, 0.5f, 0.5f}, {-4.0f, 0.25f, 8.0f}, 2.0f};
}

// Invariant: block 0 is the root, block 1 is the node named Chest, block 2 is the CPA block and block 3 is the CPT block.
std::vector<std::byte> sample_nif(std::vector<std::byte> trailing = {}) {
  const std::vector<std::string> strings{"Root", "Chest", "CPA", "CPT"};
  std::vector<Block> blocks{
      named_node(0, {1}),
      named_node(1, {}),
      parents_block(2, {muzzle(), grip()}, trailing),
      children_block(3, true, {"C-Barrel", "C-Grip"}),
  };
  return nif_build::build_nif(strings, blocks, {0});
}

std::span<const std::byte> block_span(const std::vector<std::byte>& file, const NifFile& nif, std::uint32_t block) {
  const auto& info = nif.blocks()[block];
  return std::span<const std::byte>(file).subspan(info.offset, info.size);
}

bool same(std::span<const std::byte> left, std::span<const std::byte> right) {
  return left.size() == right.size() && std::equal(left.begin(), left.end(), right.begin());
}

void expect_point(const ConnectPoint& point, const PointSpec& expected) {
  EXPECT_EQ(point.parent, expected.parent);
  EXPECT_EQ(point.name, expected.name);
  for (std::size_t i = 0; i < 4; ++i) EXPECT_FLOAT_EQ(point.rotation[i], expected.rotation[i]);
  for (std::size_t i = 0; i < 3; ++i) EXPECT_FLOAT_EQ(point.translation[i], expected.translation[i]);
  EXPECT_FLOAT_EQ(point.scale, expected.scale);
}

}  // namespace

TEST(NifConnectPoints, ReadsParentsBlockFieldsInNifXmlOrder) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  const auto value = read_connect_parents(nif, 2);
  EXPECT_EQ(value.name, "CPA");
  ASSERT_EQ(value.points.size(), 2U);
  expect_point(value.points[0], muzzle());
  expect_point(value.points[1], grip());
}

TEST(NifConnectPoints, ReadsChildrenBlockFieldsInNifXmlOrder) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  const auto value = read_connect_children(nif, 3);
  EXPECT_EQ(value.name, "CPT");
  EXPECT_TRUE(value.skinned);
  EXPECT_EQ(value.names, (std::vector<std::string>{"C-Barrel", "C-Grip"}));
}

TEST(NifConnectPoints, WorldPositionAddsTheNamedParentTranslationOrNothingForAnEmptyParent) {
  fo4::nif::Transform chest;
  chest.t[0] = 10.0f;
  const std::vector<std::string> strings{"Root", "Chest", "CPA"};
  const std::vector<Block> blocks{
      named_node(0, {1}),
      named_node(1, {}, chest),
      parents_block(2, {muzzle(), grip()}),
  };
  const auto bytes = nif_build::build_nif(strings, blocks, {0});
  const auto nif = read_nif(bytes);
  const auto points = read_connect_parents(nif, 2).points;
  ASSERT_EQ(points.size(), 2U);
  EXPECT_EQ(connect_point_world_position(nif, points[0]), (std::array<float, 3>{11.0f, 2.0f, 3.0f}));
  EXPECT_EQ(connect_point_world_position(nif, points[1]), (std::array<float, 3>{-4.0f, 0.25f, 8.0f}));
}

TEST(NifConnectPoints, ListsConnectPointBlocksInFileOrder) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  EXPECT_EQ(fo4::nif::connect_point_blocks(nif), (std::vector<std::uint32_t>{2, 3}));
}

TEST(NifConnectPoints, ReadRefusesMissingAndWrongBlocks) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  expect_parse_error([&] { read_connect_parents(nif, 99); }, "is not in the file");
  expect_parse_error([&] { read_connect_parents(nif, 3); }, "is BSConnectPoint::Children, not BSConnectPoint::Parents");
  expect_parse_error([&] { read_connect_children(nif, 2); }, "is BSConnectPoint::Parents, not BSConnectPoint::Children");
}

TEST(NifConnectPoints, EmptyOpsReturnTheFileUnchanged) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  EXPECT_EQ(apply_connect_point_edits_json(nif, "[]"), bytes);
}

TEST(NifConnectPoints, RewritingCurrentValuesIsByteIdentical) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  const std::string ops = R"([
    {"op":"set","block":2,"index":0,"field":"parent","value":"Chest"},
    {"op":"set","block":2,"index":0,"field":"name","value":"P-Muzzle"},
    {"op":"set","block":2,"index":1,"field":"rotation","value":[0.5,0.5,0.5,0.5]},
    {"op":"set","block":2,"index":1,"field":"translation","value":[-4,0.25,8]},
    {"op":"set","block":2,"index":1,"field":"scale","value":2},
    {"op":"set","block":3,"field":"skinned","value":true},
    {"op":"set","block":3,"index":0,"field":"name","value":"C-Barrel"}
  ])";
  EXPECT_EQ(apply_connect_point_edits_json(nif, ops), bytes);
}

TEST(NifConnectPoints, RewritingAStoredNearUnitRotationAndDuplicateParentIsByteIdentical) {
  const std::vector<std::string> strings{"Root", "Chest", "CPA"};
  const std::vector<Block> blocks{
      named_node(0, {1, 2}),
      named_node(1, {}),
      named_node(1, {}),
      parents_block(2, {PointSpec{"Chest", "P-Off", {0.5f, 0.5f, 0.5f, 0.5001f}, {1.0f, 2.0f, 3.0f}, 1.0f}, grip()}),
  };
  const auto bytes = nif_build::build_nif(strings, blocks, {0});
  const auto nif = read_nif(bytes);
  EXPECT_EQ(apply_connect_point_edits_json(nif, R"([
    {"op":"set","block":3,"index":0,"field":"parent","value":"Chest"},
    {"op":"set","block":3,"index":0,"field":"rotation","value":[0.5,0.5,0.5,0.5001]}
  ])"),
            bytes);
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"set","block":3,"index":1,"field":"parent","value":"Chest"}])"); },
      "the parent is ambiguous");
}

TEST(NifConnectPoints, SetFieldsRewritesOnlyThatBlockAndKeepsTheRest) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  const std::string ops = R"([
    {"op":"set","block":2,"index":0,"field":"parent","value":"Root"},
    {"op":"set","block":2,"index":0,"field":"name","value":"P-Renamed"},
    {"op":"set","block":2,"index":0,"field":"rotation","value":[0,1,0,0]},
    {"op":"set","block":2,"index":0,"field":"translation","value":[9,8,7]},
    {"op":"set","block":2,"index":0,"field":"scale","value":0.5}
  ])";
  const auto edited = apply_connect_point_edits_json(nif, ops);
  const auto after = read_nif(edited);
  const auto value = read_connect_parents(after, 2);
  ASSERT_EQ(value.points.size(), 2U);
  EXPECT_EQ(value.points[0].parent, "Root");
  EXPECT_EQ(value.points[0].name, "P-Renamed");
  EXPECT_FLOAT_EQ(value.points[0].rotation[1], 1.0f);
  EXPECT_FLOAT_EQ(value.points[0].translation[0], 9.0f);
  EXPECT_FLOAT_EQ(value.points[0].scale, 0.5f);
  expect_point(value.points[1], grip());
  EXPECT_EQ(read_connect_children(after, 3).names, (std::vector<std::string>{"C-Barrel", "C-Grip"}));
  EXPECT_TRUE(same(block_span(edited, after, 0), block_span(bytes, nif, 0)));
  EXPECT_TRUE(same(block_span(edited, after, 1), block_span(bytes, nif, 1)));
  EXPECT_TRUE(same(block_span(edited, after, 3), block_span(bytes, nif, 3)));
}

TEST(NifConnectPoints, AddAndRemovePointsChangeTheBlockSize) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  const std::string ops = R"([
    {"op":"add","block":2,"index":0,"value":{"parent":"Chest","name":"P-New","scale":3}},
    {"op":"remove","block":2,"index":2}
  ])";
  const auto edited = apply_connect_point_edits_json(nif, ops);
  const auto after = read_nif(edited);
  const auto value = read_connect_parents(after, 2);
  ASSERT_EQ(value.points.size(), 2U);
  EXPECT_EQ(value.points[0].name, "P-New");
  EXPECT_EQ(value.points[0].parent, "Chest");
  EXPECT_FLOAT_EQ(value.points[0].scale, 3.0f);
  EXPECT_FLOAT_EQ(value.points[0].rotation[0], 1.0f);
  expect_point(value.points[1], muzzle());
}

TEST(NifConnectPoints, AppendsAPointWhenIndexIsOmitted) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  const auto edited = apply_connect_point_edits_json(nif, R"([{"op":"add","block":2,"value":{"name":"P-Tail"}}])");
  const auto value = read_connect_parents(read_nif(edited), 2);
  ASSERT_EQ(value.points.size(), 3U);
  EXPECT_EQ(value.points[2].name, "P-Tail");
  EXPECT_EQ(value.points[2].parent, "");
  EXPECT_FLOAT_EQ(value.points[2].scale, 1.0f);
}

TEST(NifConnectPoints, EditsChildrenListAndSkinnedFlag) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  const std::string ops = R"([
    {"op":"add","block":3,"index":1,"value":"C-Sight"},
    {"op":"remove","block":3,"index":0},
    {"op":"set","block":3,"index":1,"field":"name","value":"C-Scope"},
    {"op":"set","block":3,"field":"skinned","value":false}
  ])";
  const auto edited = apply_connect_point_edits_json(nif, ops);
  const auto value = read_connect_children(read_nif(edited), 3);
  EXPECT_FALSE(value.skinned);
  EXPECT_EQ(value.names, (std::vector<std::string>{"C-Sight", "C-Scope"}));
}

TEST(NifConnectPoints, TrailingBytesAfterTheListSurviveAnEdit) {
  const std::vector<std::byte> trailing{std::byte{0xAA}, std::byte{0xBB}};
  const auto bytes = sample_nif(trailing);
  const auto nif = read_nif(bytes);
  const auto edited = apply_connect_point_edits_json(nif, R"([{"op":"set","block":2,"index":0,"field":"name","value":"X"}])");
  const auto after = read_nif(edited);
  const auto block = block_span(edited, after, 2);
  ASSERT_GE(block.size(), 2U);
  EXPECT_EQ(block[block.size() - 2], std::byte{0xAA});
  EXPECT_EQ(block[block.size() - 1], std::byte{0xBB});
  EXPECT_EQ(read_connect_parents(after, 2).points[0].name, "X");
}

TEST(NifConnectPoints, RefusesAMissingBlock) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"remove","block":40,"index":0}])"); },
      "targets block 40, which is not in the file");
}

TEST(NifConnectPoints, RefusesABlockOfAnotherType) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"set","block":1,"index":0,"field":"name","value":"x"}])"); },
      "is NiNode, not a connect point block");
}

TEST(NifConnectPoints, RefusesABadIndex) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"remove","block":2,"index":2}])"); },
      "connect point index 2 is out of range");
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"add","block":2,"index":3,"value":{"name":"x"}}])"); },
      "connect point index 3 is out of range");
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"set","block":2,"index":-1,"field":"name","value":"x"}])"); },
      "connect point index -1 is out of range");
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"set","block":3,"index":2,"field":"name","value":"x"}])"); },
      "connect point index 2 is out of range");
}

TEST(NifConnectPoints, RefusesNonFiniteValues) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"set","block":2,"index":0,"field":"scale","value":1e39}])"); },
      "must be a finite 32-bit float");
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"set","block":2,"index":0,"field":"translation","value":[1e39,0,0]}])"); },
      "must be a finite 32-bit float");
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"set","block":2,"index":0,"field":"scale","value":1e400}])"); },
      "connect point ops are not valid JSON");
}

TEST(NifConnectPoints, RefusesAParentThatIsNotANode) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"set","block":2,"index":0,"field":"parent","value":"Ghost"}])"); },
      "connect point parent 'Ghost' is not a node in this NIF");
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"add","block":2,"value":{"parent":"Ghost"}}])"); },
      "connect point parent 'Ghost' is not a node in this NIF");
}

TEST(NifConnectPoints, RefusesAZeroOrNonFiniteRotationOnAddAndSet) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"add","block":2,"value":{"rotation":[0,0,0,0]}}])"); },
      "connect point rotation must not be zero");
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"set","block":2,"index":0,"field":"rotation","value":[0,0,0,0]}])"); },
      "connect point rotation must not be zero");
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"set","block":2,"index":0,"field":"rotation","value":[1e39,0,0,0]}])"); },
      "must be a finite 32-bit float");
}

TEST(NifConnectPoints, NormalisesANonUnitRotationOnAddAndSet) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  const auto edited = apply_connect_point_edits_json(nif, R"([
    {"op":"add","block":2,"index":0,"value":{"rotation":[0,3,4,0]}},
    {"op":"set","block":2,"index":2,"field":"rotation","value":[2,0,0,0]}
  ])");
  const auto value = read_connect_parents(read_nif(edited), 2);
  ASSERT_EQ(value.points.size(), 3U);
  const float expected_added[4]{0.0f, 0.6f, 0.8f, 0.0f};
  const float expected_set[4]{1.0f, 0.0f, 0.0f, 0.0f};
  for (std::size_t i = 0; i < 4; ++i) {
    EXPECT_FLOAT_EQ(value.points[0].rotation[i], expected_added[i]);
    EXPECT_FLOAT_EQ(value.points[2].rotation[i], expected_set[i]);
  }
}

TEST(NifConnectPoints, DuplicateNodeNamesMakeTheParentAmbiguousInEitherOrder) {
  fo4::nif::Transform near_chest;
  near_chest.t[0] = 10.0f;
  fo4::nif::Transform far_chest;
  far_chest.t[0] = -20.0f;
  const std::vector<std::string> strings{"Root", "Chest", "CPA"};
  for (const bool swapped : {false, true}) {
    const std::vector<Block> blocks{
        named_node(0, {1, 2}),
        named_node(1, {}, swapped ? far_chest : near_chest),
        named_node(1, {}, swapped ? near_chest : far_chest),
        parents_block(2, {grip()}),
    };
    const auto bytes = nif_build::build_nif(strings, blocks, {0});
    const auto nif = read_nif(bytes);
    ConnectPoint point;
    point.parent = "Chest";
    EXPECT_EQ(connect_parent_resolution(nif, point), ConnectParentResolution::ambiguous);
    EXPECT_THROW(connect_point_world_position(nif, point), fo4::parse_error);
    expect_parse_error(
        [&] { apply_connect_point_edits_json(nif, R"([{"op":"add","block":3,"value":{"parent":"Chest"}}])"); },
        "connect point parent 'Chest' names 2 nodes in this NIF; the parent is ambiguous");
    expect_parse_error(
        [&] { apply_connect_point_edits_json(nif, R"([{"op":"set","block":3,"index":0,"field":"parent","value":"Chest"}])"); },
        "the parent is ambiguous");
  }
}

TEST(NifConnectPoints, MissingParentIsUnresolvedAndSeparateFromLocalAndWorkshopParents) {
  const std::vector<std::string> strings{"Root", "Chest", "CPA"};
  const std::vector<Block> blocks{
      named_node(0, {1}),
      named_node(1, {}),
      parents_block(2, {PointSpec{"Ghost", "P-Stored", {1.0f, 0.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, 1.0f}, grip(),
                        PointSpec{"WorkshopConnectPoints", "P-Shop", {1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f}}),
  };
  const auto bytes = nif_build::build_nif(strings, blocks, {0});
  const auto nif = read_nif(bytes);
  const auto points = read_connect_parents(nif, 2).points;
  ASSERT_EQ(points.size(), 3U);
  EXPECT_EQ(connect_parent_resolution(nif, points[0]), ConnectParentResolution::unresolved);
  EXPECT_EQ(connect_parent_resolution(nif, points[1]), ConnectParentResolution::local);
  EXPECT_EQ(connect_parent_resolution(nif, points[2]), ConnectParentResolution::local);
  EXPECT_THROW(connect_point_world_position(nif, points[0]), fo4::parse_error);
  EXPECT_EQ(connect_point_world_position(nif, points[1]), (std::array<float, 3>{-4.0f, 0.25f, 8.0f}));
  EXPECT_EQ(connect_point_world_position(nif, points[2]), (std::array<float, 3>{0.0f, 0.0f, 0.0f}));
}

TEST(NifConnectPoints, AcceptsAnEmptyParentAndTheWorkshopParentName) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  const auto edited = apply_connect_point_edits_json(
      nif, R"([{"op":"set","block":2,"index":0,"field":"parent","value":"WorkshopConnectPoints"},)"
           R"({"op":"set","block":2,"index":1,"field":"parent","value":"Chest"}])");
  const auto value = read_connect_parents(read_nif(edited), 2);
  EXPECT_EQ(value.points[0].parent, "WorkshopConnectPoints");
  EXPECT_EQ(value.points[1].parent, "Chest");
  const auto cleared = apply_connect_point_edits_json(
      nif, R"([{"op":"set","block":2,"index":0,"field":"parent","value":""}])");
  EXPECT_EQ(read_connect_parents(read_nif(cleared), 2).points[0].parent, "");
}

TEST(NifConnectPoints, RefusesAnUnknownOpFieldOrKey) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"rotate","block":2,"index":0}])"); },
      "connect point op 'rotate' is not add, remove or set");
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"set","block":2,"index":0,"field":"flags","value":1}])"); },
      "connect point field 'flags' is not editable");
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"add","block":2,"value":{"rotaton":[1,0,0,0]}}])"); },
      "connect point value has no field 'rotaton'");
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"set","block":2,"index":0,"field":"rotation","value":[1,0,0]}])"); },
      "needs 4 numbers");
}

TEST(NifConnectPoints, RefusesMalformedOpText) {
  const auto bytes = sample_nif();
  const auto nif = read_nif(bytes);
  expect_parse_error([&] { apply_connect_point_edits_json(nif, "{}"); }, "must be a JSON array");
  expect_parse_error([&] { apply_connect_point_edits_json(nif, "[{"); }, "not valid JSON");
}

TEST(NifConnectPoints, SetParentToAParentAlreadyStoredInTheBlockSkipsTheNodeCheck) {
  const std::vector<std::string> strings{"Root", "Chest", "CPA"};
  const std::vector<Block> blocks{
      named_node(0, {1}),
      named_node(1, {}),
      parents_block(2, {muzzle(), PointSpec{"Ghost", "P-B", {1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f},
                        PointSpec{"Ghost", "P-C", {1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f}}),
  };
  const auto bytes = nif_build::build_nif(strings, blocks, {0});
  const auto nif = read_nif(bytes);
  const std::string ops = R"([
    {"op":"set","block":2,"index":1,"field":"parent","value":"Ghost"},
    {"op":"set","block":2,"index":1,"field":"name","value":"P-C"},
    {"op":"remove","block":2,"index":2}
  ])";
  const auto edited = apply_connect_point_edits_json(nif, ops);
  const auto value = read_connect_parents(read_nif(edited), 2);
  ASSERT_EQ(value.points.size(), 2U);
  EXPECT_EQ(value.points[1].parent, "Ghost");
  EXPECT_EQ(value.points[1].name, "P-C");
}

TEST(NifConnectPoints, ParentsCountLargerThanTheBlockThrows) {
  Writer w;
  w.i32(2);
  w.u32(0xFFFFFFFFU);
  const std::vector<std::string> strings{"Root", "Chest", "CPA"};
  const std::vector<Block> blocks{
      named_node(0, {1}),
      named_node(1, {}),
      Block{"BSConnectPoint::Parents", w.bytes()},
  };
  const auto bytes = nif_build::build_nif(strings, blocks, {0});
  const auto nif = read_nif(bytes);
  expect_parse_error([&] { read_connect_parents(nif, 2); }, "connect point count is larger than the block");
  expect_parse_error(
      [&] { apply_connect_point_edits_json(nif, R"([{"op":"set","block":2,"index":0,"field":"name","value":"x"}])"); },
      "connect point count is larger than the block");
}

TEST(NifConnectPoints, SkinnedByteOtherThanZeroOrOneIsWrittenBackAsOne) {
  Writer w;
  w.i32(3);
  w.u8(2);
  w.u32(1);
  w.sized("C-Barrel");
  const std::vector<std::string> strings{"Root", "Chest", "CPA", "CPT"};
  const std::vector<Block> blocks{
      named_node(0, {1}),
      named_node(1, {}),
      parents_block(2, {muzzle(), grip()}),
      Block{"BSConnectPoint::Children", w.bytes()},
  };
  const auto bytes = nif_build::build_nif(strings, blocks, {0});
  const auto nif = read_nif(bytes);
  EXPECT_TRUE(read_connect_children(nif, 3).skinned);
  const auto edited = apply_connect_point_edits_json(
      nif, R"([{"op":"set","block":3,"index":0,"field":"name","value":"C-Barrel"}])");
  const auto after = read_nif(edited);
  const auto block = block_span(edited, after, 3);
  ASSERT_GT(block.size(), 4U);
  EXPECT_EQ(block[4], std::byte{1});
  EXPECT_TRUE(read_connect_children(after, 3).skinned);
}

TEST(NifConnectPoints, CApiDecodesCpaParentsAndChildrenSnapPoints) {
  const auto bytes = sample_nif();
  radicle_nif* nif = nullptr;
  ASSERT_EQ(radicle_nif_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &nif),
            RADICLE_STATUS_OK);
  ASSERT_NE(nif, nullptr);

  const radicle_nif_connect_point_list* list = nullptr;
  ASSERT_EQ(radicle_nif_connect_points_decode(nif, &list), RADICLE_STATUS_OK);
  ASSERT_NE(list, nullptr);
  ASSERT_EQ(list->point_count, 2u);
  EXPECT_STREQ(list->points[0].block_name, "CPA");
  EXPECT_STREQ(list->points[0].parent, "Chest");
  EXPECT_STREQ(list->points[0].name, "P-Muzzle");
  EXPECT_EQ(list->points[0].resolution, RADICLE_NIF_CONNECT_RESOLVED);
  EXPECT_EQ(list->points[0].is_cpa, 1u);
  EXPECT_STREQ(list->points[1].name, "P-Grip");
  EXPECT_EQ(list->points[1].resolution, RADICLE_NIF_CONNECT_LOCAL);
  EXPECT_EQ(list->points[1].is_cpa, 1u);
  ASSERT_EQ(list->child_target_count, 2u);
  EXPECT_STREQ(list->child_targets[0], "C-Barrel");
  EXPECT_STREQ(list->child_targets[1], "C-Grip");
  EXPECT_EQ(list->has_skinned_children, 1u);

  radicle_nif_connect_points_free(list);
  radicle_nif_destroy(nif);
}

namespace test_nif_weapon_fit_suite {

namespace {

using fo4::nif::block_transform;
using fo4::nif::NifFile;
using fo4::nif::read_nif;
using fo4::nif::Transform;
using fo4::weapon::weapon_export;
using fo4::weapon::weapon_report_json;
using fo4::weapon::weapon_sheet;
using fo4::weapon::WeaponFiles;
using nif_build::Block;
using nif_build::build_nif;
using nif_build::named_node_block;
using nif_build::Writer;
using nlohmann::json;

using Point = std::array<float, 3>;

Transform at(float x, float y, float z) {
  Transform out;
  out.t[0] = x;
  out.t[1] = y;
  out.t[2] = z;
  return out;
}

Block mesh(std::int32_t name, const Transform& transform, const std::vector<Point>& points,
           const std::vector<std::uint16_t>& tris = {0, 1, 2}) {
  Writer w;
  for (const auto& point : points) {
    for (const float value : point) w.f32(value);
    w.f32(0.0f);
  }
  return nif_build::shape_block("BSTriShape", name, transform, nif_build::k_full, 16, w.bytes(), tris);
}

Block box(std::int32_t name, const Point& low, const Point& high) {
  std::vector<Point> corners;
  for (int i = 0; i < 8; ++i) {
    corners.push_back({(i & 1) != 0 ? high[0] : low[0], (i & 2) != 0 ? high[1] : low[1], (i & 4) != 0 ? high[2] : low[2]});
  }
  return mesh(name, {}, corners, {0, 2, 3, 0, 3, 1, 4, 5, 7, 4, 7, 6, 0, 1, 5, 0, 5, 4,
                                  2, 6, 7, 2, 7, 3, 0, 4, 6, 0, 6, 2, 1, 3, 7, 1, 7, 5});
}

const std::vector<Point> k_triangle{{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}};

Block skinned_mesh(std::int32_t name, std::int32_t skin, const std::vector<Point>& points) {
  Writer w;
  for (const auto& point : points) {
    for (const float value : point) w.f32(value);
    w.f32(0.0f);
    for (const std::uint16_t weight : std::initializer_list<std::uint16_t>{0x3C00, 0, 0, 0}) w.u16(weight);
    for (int i = 0; i < 4; ++i) w.u8(0);
  }
  return nif_build::shape_with_refs("BSTriShape", name, {}, nif_build::k_full | nif_build::k_has_skin, 28, skin, -1, -1,
                                    w.bytes(), {0, 1, 2});
}

Block parents_block(const std::string& name, const Point& translation, const std::string& parent = "") {
  Writer w;
  w.i32(0);
  w.u32(1);
  w.sized(parent);
  w.sized(name);
  for (const float value : {1.0f, 0.0f, 0.0f, 0.0f}) w.f32(value);
  for (const float value : translation) w.f32(value);
  w.f32(1.0f);
  return Block{"BSConnectPoint::Parents", w.bytes()};
}

Block children_block(const std::string& name) {
  Writer w;
  w.i32(0);
  w.u8(0);
  w.u32(1);
  w.sized(name);
  return Block{"BSConnectPoint::Children", w.bytes()};
}

std::uint32_t block_named(const NifFile& nif, std::string_view type, std::string_view name) {
  for (std::uint32_t block = 0; block < nif.blocks().size(); ++block) {
    if (nif.blocks()[block].type != type) continue;
    const auto offset = nif.blocks()[block].offset;
    std::uint32_t index = 0;
    for (std::size_t i = 0; i < 4; ++i) index |= std::to_integer<std::uint32_t>(nif.bytes()[offset + i]) << (8 * i);
    if (index < nif.strings().size() && nif.strings()[index] == name) return block;
  }
  ADD_FAILURE() << "no " << type << " named " << name;
  return 0;
}

json report(const WeaponFiles& files, const json& request) {
  return json::parse(weapon_report_json(files, request.dump()));
}

void expect_translation(const Transform& transform, const Point& expected) {
  for (std::size_t i = 0; i < 3; ++i) EXPECT_NEAR(transform.t[i], expected[i], 1.0e-4f) << "axis " << i;
}

void expect_matrix_translation(const json& shape, const Point& expected) {
  for (std::size_t i = 0; i < 3; ++i) {
    EXPECT_NEAR(shape.at("matrix").at(i * 4 + 3).get<float>(), expected[i], 1.0e-4f) << "axis " << i;
  }
}

TEST(NifWeaponFit, ScopeExportOffsetsTheRootChildrenAndConnectPoints) {
  const auto scope = build_nif({"Scope", "Body"},
                               {named_node_block("NiNode", 0, {}, {1}), mesh(1, at(1.0f, 0.0f, 0.0f), k_triangle),
                                parents_block("P-Laser", {1.0f, 0.0f, 0.0f})},
                               {0});

  const auto result = weapon_export(
      {.attachment = scope},
      R"({"mode":"scope","offset":{"translation":[0,2,0],"rotation":[0,0,90],"scale":2}})");

  const auto out = read_nif(result.nif);
  expect_translation(block_transform(out, 0), {0.0f, 0.0f, 0.0f});
  const auto moved = block_transform(out, 1);
  expect_translation(moved, {0.0f, 4.0f, 0.0f});
  EXPECT_NEAR(moved.r[1], -1.0f, 1.0e-4f);
  EXPECT_NEAR(moved.r[3], 1.0f, 1.0e-4f);
  EXPECT_NEAR(moved.s, 2.0f, 1.0e-4f);
  const auto points = fo4::nif::read_connect_parents(out, 2).points;
  ASSERT_EQ(points.size(), 1U);
  EXPECT_NEAR(points[0].translation[0], 0.0f, 1.0e-4f);
  EXPECT_NEAR(points[0].translation[1], 4.0f, 1.0e-4f);
}

TEST(NifWeaponFit, ScopeExportMovesOnlyTheNamedPart) {
  const auto scope = build_nif(
      {"Scope", "Rail", "Body", "Lens"},
      {named_node_block("NiNode", 0, {}, {1, 2}), named_node_block("NiNode", 1, at(1.0f, 0.0f, 0.0f), {3}),
       mesh(2, at(2.0f, 0.0f, 0.0f), k_triangle), mesh(3, at(0.0f, 1.0f, 0.0f), k_triangle)},
      {0});

  const auto result =
      weapon_export({.attachment = scope}, R"({"mode":"scope","target":"rail","offset":{"translation":[0,0,5]}})");

  const auto out = read_nif(result.nif);
  expect_translation(block_transform(out, 1), {1.0f, 0.0f, 5.0f});
  expect_translation(block_transform(out, 2), {2.0f, 0.0f, 0.0f});
  expect_translation(block_transform(out, 3), {0.0f, 1.0f, 0.0f});
  EXPECT_THROW(weapon_export({.attachment = scope}, R"({"mode":"scope","target":"Nope"})"), std::invalid_argument);
}

TEST(NifWeaponFit, ScopeSitsAtTheMatchingConnectPoint) {
  const auto weapon = build_nif(
      {"Rifle", "Frame"},
      {named_node_block("NiNode", 0, {}, {1}), mesh(1, {}, k_triangle), parents_block("P-Scope", {4.0f, 0.0f, 2.0f})},
      {0});
  const auto scope = build_nif(
      {"Scope", "Body"},
      {named_node_block("NiNode", 0, {}, {1}), mesh(1, {}, k_triangle), children_block("C-Scope")}, {0});
  const WeaponFiles files{.weapon = weapon, .attachment = scope};

  const auto automatic = report(files, {{"mode", "scope"}});
  const auto origin = report(files, {{"mode", "scope"}, {"connect_point", ""}});

  EXPECT_EQ(automatic.at("connect_point").get<std::string>(), "P-Scope");
  expect_matrix_translation(automatic.at("attachment_shapes").at(0), {4.0f, 0.0f, 2.0f});
  expect_matrix_translation(origin.at("attachment_shapes").at(0), {0.0f, 0.0f, 0.0f});
  EXPECT_THROW(report(files, {{"mode", "scope"}, {"connect_point", "P-Nope"}}), std::invalid_argument);
}

TEST(NifWeaponFit, PreviewFollowsTheSkeletonAndClip) {
  const auto weapon = build_nif({"Rifle", "Frame", "Head"},
                                {named_node_block("NiNode", 0, {}, {1, 2}), mesh(1, {}, k_triangle),
                                 named_node_block("NiNode", 2, at(10.0f, 0.0f, 0.0f), {3}), mesh(1, {}, k_triangle)},
                                {0});
  const auto scope = build_nif({"Scope", "Body"}, {named_node_block("NiNode", 0, {}, {1}), mesh(1, {}, k_triangle)}, {0});
  const auto rig = fo4::test::hkx::clip_packfile(true, {-1, 0, 1}, true, 2, 0);
  const WeaponFiles files{.weapon = weapon, .attachment = scope, .skeleton = rig, .clip = rig};
  json request{{"mode", "scope"}, {"attach_bone", "Spine"}, {"camera_bone", "Spine"}, {"time", 0}};

  const auto start = report(files, request);
  request["time"] = 1;
  const auto end = report(files, request);

  EXPECT_TRUE(start.at("rig").at("animated").get<bool>());
  EXPECT_NEAR(start.at("rig").at("duration").get<float>(), 1.0f, 1.0e-4f);
  expect_matrix_translation(start.at("weapon_shapes").at(0), {2.0f, 0.0f, 0.0f});
  expect_matrix_translation(start.at("weapon_shapes").at(1), {102.0f, 1.0f, 0.0f});
  expect_matrix_translation(end.at("weapon_shapes").at(0), {3.0f, 0.0f, 0.0f});
  expect_matrix_translation(end.at("attachment_shapes").at(0), {3.0f, 0.0f, 0.0f});
  EXPECT_NEAR(end.at("rig").at("camera").at(3).get<float>(), 3.0f, 1.0e-4f);
}

TEST(NifWeaponFit, AnAdditiveClipIsLayeredOntoTheBasePose) {
  const auto weapon = build_nif({"Rifle", "Frame"}, {named_node_block("NiNode", 0, {}, {1}), mesh(1, {}, k_triangle)}, {0});
  const auto scope = build_nif({"Scope", "Body"}, {named_node_block("NiNode", 0, {}, {1}), mesh(1, {}, k_triangle)}, {0});
  const auto additive = fo4::test::hkx::clip_packfile(true);
  const auto full = fo4::test::hkx::clip_packfile(true, {-1, 0, 1}, true, 2, 0);
  const json request{{"mode", "scope"}, {"attach_bone", "Root"}, {"camera_bone", "Root"}, {"time", 0}};

  const auto over_reference = report({.weapon = weapon, .attachment = scope, .skeleton = full, .clip = additive}, request);
  const auto over_base =
      report({.weapon = weapon, .attachment = scope, .skeleton = full, .clip = additive, .base_clip = full}, request);
  const auto replaced = report({.weapon = weapon, .attachment = scope, .skeleton = full, .clip = full}, request);

  expect_matrix_translation(replaced.at("weapon_shapes").at(0), {0.0f, 0.0f, 0.0f});
  expect_matrix_translation(over_reference.at("weapon_shapes").at(0), {1.0f, 0.0f, 0.0f});
  expect_matrix_translation(over_base.at("weapon_shapes").at(0), {0.0f, 0.0f, 0.0f});
  EXPECT_FALSE(over_reference.at("warnings").empty());
}

TEST(NifWeaponFit, FitHangsAShapeUnderTheReferenceNodeAndKeepsItsPlace) {
  const auto reference = build_nif(
      {"Vanilla", "WeaponBolt", "Bolt"},
      {named_node_block("NiNode", 0, {}, {1}), named_node_block("NiNode", 1, at(0.0f, 10.0f, 0.0f), {2}),
       mesh(2, {}, k_triangle)},
      {0});
  const auto fresh = build_nif(
      {"Mine", "WeaponBolt:0"}, {named_node_block("NiNode", 0, {}, {1}), mesh(1, at(0.0f, 12.0f, 0.0f), k_triangle)},
      {0});

  const auto result = weapon_export({.weapon = reference, .attachment = fresh}, R"({"mode":"fit"})");

  const auto out = read_nif(result.nif);
  const auto node = block_named(out, "NiNode", "WeaponBolt");
  const auto shape = block_named(out, "BSTriShape", "WeaponBolt:0");
  EXPECT_EQ(out.parent(shape), static_cast<std::int32_t>(node));
  expect_translation(block_transform(out, node), {0.0f, 10.0f, 0.0f});
  expect_translation(block_transform(out, shape), {0.0f, 2.0f, 0.0f});
  EXPECT_THROW(
      weapon_export({.weapon = reference, .attachment = fresh}, R"({"mode":"fit","parts":[{"block":1,"node":"Nope"}]})"),
      std::invalid_argument);
}

TEST(NifWeaponFit, FitCopiesTheReferenceConnectPointsItDoesNotHave) {
  const auto reference = build_nif(
      {"Vanilla", "WeaponBolt"},
      {named_node_block("NiNode", 0, {}, {1}), named_node_block("NiNode", 1, at(0.0f, 10.0f, 0.0f), {}),
       parents_block("P-Casing", {1.0f, 0.0f, 0.0f}, "WeaponBolt")},
      {0});
  const auto fresh = build_nif(
      {"Mine", "Body"}, {named_node_block("NiNode", 0, {}, {1}), mesh(1, {}, k_triangle)}, {0});
  const WeaponFiles files{.weapon = reference, .attachment = fresh};

  const auto out = read_nif(weapon_export(files, R"({"mode":"fit"})").nif);
  const auto skipped = read_nif(weapon_export(files, R"({"mode":"fit","copy_points":false})").nif);

  const auto points = fo4::nif::read_connect_parents(out);
  ASSERT_EQ(points.size(), 1U);
  EXPECT_EQ(points[0].name, "P-Casing");
  EXPECT_EQ(points[0].parent, "WeaponBolt");
  EXPECT_NEAR(points[0].translation[0], 1.0f, 1.0e-4f);
  expect_translation(block_transform(out, block_named(out, "NiNode", "WeaponBolt")), {0.0f, 10.0f, 0.0f});
  EXPECT_TRUE(fo4::nif::connect_point_blocks(skipped).empty());
}

TEST(NifWeaponFit, FitCopiesTheReferenceChildConnectPointNamesItDoesNotHave) {
  const auto reference = build_nif(
      {"Vanilla"}, {named_node_block("NiNode", 0, {}, {}), children_block("C-Receiver")}, {0});
  const auto bare = build_nif({"Mine", "Body"}, {named_node_block("NiNode", 0, {}, {1}), mesh(1, {}, k_triangle)}, {0});
  const auto named = build_nif(
      {"Mine", "Body"},
      {named_node_block("NiNode", 0, {}, {1}), mesh(1, {}, k_triangle), children_block("C-Scope")}, {0});
  const auto children = [](const NifFile& nif) {
    std::vector<std::string> names;
    for (const auto block : fo4::nif::connect_point_blocks(nif)) {
      for (const auto& name : fo4::nif::read_connect_children(nif, block).names) names.push_back(name);
    }
    return names;
  };

  const auto fresh = read_nif(weapon_export({.weapon = reference, .attachment = bare}, R"({"mode":"fit"})").nif);
  const auto merged = read_nif(weapon_export({.weapon = reference, .attachment = named}, R"({"mode":"fit"})").nif);
  const auto skipped = read_nif(
      weapon_export({.weapon = reference, .attachment = bare}, R"({"mode":"fit","copy_points":false})").nif);

  EXPECT_EQ(children(fresh), (std::vector<std::string>{"C-Receiver"}));
  EXPECT_EQ(children(merged), (std::vector<std::string>{"C-Scope", "C-Receiver"}));
  EXPECT_TRUE(children(skipped).empty());
}

TEST(NifWeaponFit, FitRebindsASkinnedShapeSoItStaysInPlaceWhenItsBoneMoves) {
  const auto reference = build_nif(
      {"Vanilla", "WeaponBolt"},
      {named_node_block("NiNode", 0, {}, {1}), named_node_block("NiNode", 1, at(0.0f, 10.0f, 0.0f), {})}, {0});
  const auto fresh = build_nif(
      {"Mine", "WeaponBolt", "Body"},
      {named_node_block("NiNode", 0, {}, {1, 2}), named_node_block("NiNode", 1, at(0.0f, 4.0f, 0.0f), {}),
       skinned_mesh(2, 3, k_triangle), nif_build::skin_instance_block(4, {1}), nif_build::bone_data_block(1)},
      {0});
  const WeaponFiles files{.weapon = reference, .attachment = fresh};

  const auto out = read_nif(weapon_export(files, R"({"mode":"fit"})").nif);
  const auto preview = report(files, {{"mode", "fit"}});

  const auto node = block_named(out, "NiNode", "WeaponBolt");
  expect_translation(block_transform(out, node), {0.0f, 10.0f, 0.0f});
  const auto shape = fo4::nif::read_shape(out, block_named(out, "BSTriShape", "Body"));
  ASSERT_EQ(shape.bones.size(), 1U);
  EXPECT_NEAR(shape.bones[0].translation[1], -6.0f, 1.0e-4f);
  EXPECT_NEAR(preview.at("attachment_shapes").at(0).at("positions").at(1).get<float>(), 4.0f, 1.0e-4f);
}

TEST(NifWeaponFit, ProposalTurnsTheLongAxisOntoTheReference) {
  const auto reference = build_nif(
      {"Vanilla", "Body"}, {named_node_block("NiNode", 0, {}, {1}), box(1, {-2.0f, -1.0f, -2.0f}, {8.0f, 1.0f, 2.0f})},
      {0});
  const auto fresh = build_nif(
      {"Mine", "Gun"}, {named_node_block("NiNode", 0, {}, {1}), box(1, {-1.0f, 0.0f, -2.0f}, {1.0f, 10.0f, 2.0f})}, {0});

  const auto out = report({.weapon = reference, .attachment = fresh}, {{"mode", "propose"}});

  const auto& offset = out.at("offset");
  EXPECT_NEAR(offset.at("rotation").at(2).get<float>(), 90.0f, 1.0e-3f);
  EXPECT_NEAR(offset.at("translation").at(0).get<float>(), 8.0f, 1.0e-4f);
  EXPECT_NEAR(offset.at("translation").at(1).get<float>(), 0.0f, 1.0e-4f);
  EXPECT_NEAR(offset.at("scale").get<float>(), 1.0f, 1.0e-4f);
}

TEST(NifWeaponFit, ClippingReportsAMovingPartThatEntersAnother) {
  const auto reference = build_nif(
      {"Vanilla", "Head"}, {named_node_block("NiNode", 0, {}, {1}), named_node_block("NiNode", 1, at(60.0f, 0.0f, 0.0f), {})},
      {0});
  const std::vector<Point> bolt{{-49.95f, -0.475f, 0.01f}, {-49.92f, -0.475f, 0.01f}, {-49.95f, -0.445f, 0.02f}};
  const auto fresh = build_nif({"Mine", "Box", "Head:0"},
                               {named_node_block("NiNode", 0, {}, {1, 2}), box(1, {-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}),
                                mesh(2, at(60.0f, 0.0f, 0.0f), bolt)},
                               {0});
  const auto rig = fo4::test::hkx::clip_packfile(true, {-1, 0, 1}, true, 2, 0);

  const auto out = report({.weapon = reference, .attachment = fresh, .skeleton = rig, .clip = rig},
                          {{"mode", "clipping"}, {"attach_bone", "Spine"}, {"frames", 2}});

  ASSERT_EQ(out.at("frames").size(), 2U);
  const auto& first = out.at("frames").at(0);
  EXPECT_EQ(first.at("part_vertices").get<int>(), 3);
  EXPECT_EQ(first.at("part_pair").get<std::string>(), "Head:0 into Box");
  EXPECT_GT(first.at("part_depth").get<float>(), 0.8f);
  EXPECT_FALSE(out.at("body_checked").get<bool>());
}

TEST(NifWeaponFit, RefusesRequestsItCannotServe) {
  const auto scope = build_nif({"Scope", "Body"}, {named_node_block("NiNode", 0, {}, {1}), mesh(1, {}, k_triangle)}, {0});

  EXPECT_THROW(weapon_export({.attachment = scope}, R"({"mode":"propose"})"), std::invalid_argument);
  EXPECT_THROW(weapon_export({.attachment = scope}, R"({"mode":"scope","offset":{"scale":0}})"), std::invalid_argument);
  EXPECT_THROW(weapon_report_json({.attachment = scope}, R"({"mode":"scope"})"), std::invalid_argument);
  EXPECT_THROW(weapon_report_json({.attachment = scope}, "[]"), std::invalid_argument);
}

std::size_t pixels_coloured(const std::vector<std::uint8_t>& png, const std::string& hex) {
  const auto word = [&](std::size_t at) {
    return (std::uint32_t{png.at(at)} << 24) | (std::uint32_t{png.at(at + 1)} << 16) |
           (std::uint32_t{png.at(at + 2)} << 8) | std::uint32_t{png.at(at + 3)};
  };
  const std::size_t width = word(16);
  const std::size_t height = word(20);
  std::vector<std::uint8_t> rows((width * 4 + 1) * height);
  auto size = static_cast<uLongf>(rows.size());
  if (uncompress(rows.data(), &size, png.data() + 41, static_cast<uLong>(word(33))) != Z_OK || size != rows.size()) {
    ADD_FAILURE() << "the PNG pixels do not unpack";
    return 0;
  }
  const auto wanted = static_cast<std::uint32_t>(std::stoul(hex.substr(1), nullptr, 16));
  std::size_t out = 0;
  for (std::size_t y = 0; y < height; ++y) {
    for (std::size_t x = 0; x < width; ++x) {
      const std::size_t at = y * (width * 4 + 1) + 1 + x * 4;
      const std::uint32_t colour = (std::uint32_t{rows[at]} << 16) | (std::uint32_t{rows[at + 1]} << 8) | rows[at + 2];
      if (colour == wanted) ++out;
    }
  }
  return out;
}

json entry_named(const json& list, std::string_view name) {
  for (const auto& entry : list) {
    if (entry.at("name").get<std::string>() == name) return entry;
  }
  ADD_FAILURE() << "no entry named " << name;
  return json::object();
}

const std::string k_blue_only = "#4682e6";
const std::string k_orange_only = "#f08c28";

std::vector<std::byte> sheet_reference() {
  return build_nif({"Vanilla", "WeaponMagazine", "Clip", "Receiver"},
                   {named_node_block("NiNode", 0, {}, {1, 3}), named_node_block("NiNode", 1, at(0.0f, 4.0f, 0.0f), {2}),
                    box(2, {-1.0f, -1.0f, -4.0f}, {1.0f, 1.0f, 0.0f}), box(3, {-1.0f, -5.0f, 0.0f}, {1.0f, 15.0f, 3.0f}),
                    parents_block("P-Muzzle", {0.0f, 15.0f, 2.0f})},
                   {0});
}

std::vector<std::byte> sheet_new_weapon() {
  return build_nif({"Mine", "WeaponMagazine:0", "Receiver"},
                   {named_node_block("NiNode", 0, {}, {1, 2}), box(1, {-1.0f, 6.0f, -4.0f}, {1.0f, 8.0f, 0.0f}),
                    box(2, {-1.0f, -5.0f, 0.0f}, {1.0f, 20.0f, 3.0f}), parents_block("P-Muzzle", {0.0f, 20.0f, 2.0f})},
                   {0});
}

TEST(NifWeaponFit, SheetDrawsBothWeaponsWithSharedPartColoursAndMarkers) {
  const auto reference = sheet_reference();
  const auto fresh = sheet_new_weapon();
  const WeaponFiles files{.weapon = reference, .attachment = fresh};

  const auto sheet = weapon_sheet(files, R"({"base_name":"Vanilla rifle","new_name":"Mine"})");
  const auto again = weapon_sheet(files, R"({"base_name":"Vanilla rifle","new_name":"Mine"})");

  EXPECT_EQ(sheet.png, again.png);
  EXPECT_EQ(sheet.report, again.report);
  ASSERT_GT(sheet.png.size(), 41U);
  EXPECT_EQ((std::vector<std::uint8_t>(sheet.png.begin(), sheet.png.begin() + 4)),
            (std::vector<std::uint8_t>{0x89, 'P', 'N', 'G'}));
  const auto out = json::parse(sheet.report);
  EXPECT_EQ((std::uint32_t{sheet.png[18]} << 8) | sheet.png[19], out.at("width").get<std::uint32_t>());
  EXPECT_EQ((std::uint32_t{sheet.png[22]} << 8) | sheet.png[23], out.at("height").get<std::uint32_t>());
  EXPECT_EQ(out.at("base_name").get<std::string>(), "Vanilla rifle");
  EXPECT_EQ(out.at("new_name").get<std::string>(), "Mine");
  ASSERT_EQ(out.at("views").size(), 3U);
  EXPECT_EQ(out.at("views").at(0).at("name").get<std::string>(), "side");
  EXPECT_EQ(out.at("views").at(1).at("name").get<std::string>(), "top");
  EXPECT_EQ(out.at("views").at(2).at("name").get<std::string>(), "front");

  ASSERT_EQ(out.at("parts").size(), 2U);
  for (const char* name : {"WeaponMagazine", "Receiver"}) {
    const auto part = entry_named(out.at("parts"), name);
    EXPECT_TRUE(part.at("base").get<bool>()) << name;
    EXPECT_TRUE(part.at("new").get<bool>()) << name;
    EXPECT_GT(pixels_coloured(sheet.png, part.at("color").get<std::string>()), 100U) << name;
  }

  const auto muzzle = entry_named(out.at("markers"), "P-Muzzle");
  EXPECT_EQ(muzzle.at("kind").get<std::string>(), "connect point");
  EXPECT_NEAR(muzzle.at("delta").at(1).get<float>(), 5.0f, 1.0e-4f);
  EXPECT_NEAR(muzzle.at("distance").get<float>(), 5.0f, 1.0e-4f);
  const auto magazine = entry_named(out.at("markers"), "WeaponMagazine");
  EXPECT_EQ(magazine.at("kind").get<std::string>(), "attach node");
  EXPECT_NEAR(magazine.at("base").at(1).get<float>(), 4.0f, 1.0e-4f);
  EXPECT_TRUE(magazine.at("new").is_null());

  EXPECT_GT(pixels_coloured(sheet.png, k_blue_only), 100U);
  EXPECT_GT(pixels_coloured(sheet.png, k_orange_only), 100U);
}

TEST(NifWeaponFit, SheetShowsNoDifferenceForTheSameWeaponAndFollowsTheOffset) {
  const auto reference = sheet_reference();
  const auto fresh = sheet_new_weapon();

  const auto same = weapon_sheet({.weapon = reference, .attachment = reference}, "{}");
  const auto moved = weapon_sheet({.weapon = reference, .attachment = fresh},
                                  R"({"mode":"fit","offset":{"translation":[0,-5,0]}})");

  EXPECT_EQ(pixels_coloured(same.png, k_blue_only), 0U);
  EXPECT_EQ(pixels_coloured(same.png, k_orange_only), 0U);
  const auto out = json::parse(moved.report);
  EXPECT_NEAR(entry_named(out.at("markers"), "P-Muzzle").at("distance").get<float>(), 0.0f, 1.0e-4f);
  EXPECT_NEAR(out.at("bounds").at("new").at("high").at(1).get<float>(), 15.0f, 1.0e-4f);
}

TEST(NifWeaponFit, SheetRefusesRequestsItCannotDraw) {
  const auto reference = sheet_reference();
  const auto empty = build_nif({"Empty"}, {named_node_block("NiNode", 0, {}, {})}, {0});

  EXPECT_THROW(weapon_sheet({.weapon = reference, .attachment = reference}, R"({"mode":"scope"})"),
               std::invalid_argument);
  EXPECT_THROW(weapon_sheet({.weapon = reference}, "{}"), std::invalid_argument);
  EXPECT_THROW(weapon_sheet({.weapon = empty, .attachment = empty}, "{}"), std::invalid_argument);
  const auto lone = json::parse(weapon_sheet({.weapon = reference, .attachment = empty}, "{}").report);
  EXPECT_FALSE(lone.at("warnings").empty());
  EXPECT_TRUE(lone.at("bounds").at("new").is_null());
}

}  // namespace

}  // namespace test_nif_weapon_fit_suite
