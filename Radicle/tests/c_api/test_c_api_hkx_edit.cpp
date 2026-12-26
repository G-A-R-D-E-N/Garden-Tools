#include "c_api_test_common.hpp"
#include "fo4/c_api_hkx_edit.h"
#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/behavior_graph.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/hkx/physics.hpp"
#include "fo4/hkx/platform_layout.hpp"
#include "fo4/hkx/skeleton.hpp"
#include "hkx_behavior_graph_fixture.hpp"
#include "hkx_clip_fixture.hpp"
#include "hkx_edit_fixture.hpp"
#include "hkx_mapper_fixture.hpp"
#include "hkx_physics_fixture.hpp"

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace part_test_c_api_hkx_edit {
using namespace fo4::test::hkx;
using fo4::capi_test::as_u8;
using Json = nlohmann::json;

namespace {

struct Out {
  uint8_t* data{nullptr};
  size_t size{0};
  ~Out() { radicle_free_bytes(data); }
  std::vector<std::byte> bytes() const {
    const auto* first = reinterpret_cast<const std::byte*>(data);
    return data ? std::vector<std::byte>(first, first + size) : std::vector<std::byte>{};
  }
  Json json() const { return data ? Json::parse(std::string(reinterpret_cast<const char*>(data), size)) : Json(); }
  std::string text() const { return data ? std::string(reinterpret_cast<const char*>(data), size) : std::string(); }
};

std::string failure() {
  const char* message = radicle_last_error();
  return message ? message : "";
}

std::vector<std::byte> stamped(std::vector<std::byte> file) {
  const std::string version = "hk_2014.1.0-r1";
  for (std::size_t i = 0; i < version.size(); ++i) file[0x28 + i] = static_cast<std::byte>(version[i]);
  return file;
}

fo4::hkx::HkxPackfile pack_of(const std::vector<std::byte>& bytes) {
  fo4::hkx::HkxPackfile packfile;
  EXPECT_EQ(fo4::hkx::read_packfile(bytes, packfile), fo4::hkx::HkxStatus::Ok);
  return packfile;
}

fo4::hkx::HkxSkeleton skeleton_of(const std::vector<std::byte>& bytes) {
  fo4::hkx::HkxSkeleton skeleton;
  EXPECT_EQ(fo4::hkx::read_skeleton(pack_of(bytes), skeleton), fo4::hkx::HkxStatus::Ok);
  return skeleton;
}

std::vector<fo4::hkx::HkxSkeletonMapper> mappers_of(const std::vector<std::byte>& bytes) {
  std::vector<fo4::hkx::HkxSkeletonMapper> mappers;
  EXPECT_EQ(fo4::hkx::read_skeleton_mappers(pack_of(bytes), mappers), fo4::hkx::HkxStatus::Ok);
  return mappers;
}

fo4::hkx::HkxRagdollModel ragdoll_of(const std::vector<std::byte>& bytes) {
  fo4::hkx::HkxRagdollModel model;
  fo4::hkx::HkxPhysicsLoadReport report;
  EXPECT_EQ(fo4::hkx::read_ragdoll(bytes, model, report), fo4::hkx::HkxStatus::Ok);
  return model;
}

fo4::hkx::HkxRagdollMeasures ragdoll_measures_of(const std::vector<std::byte>& bytes) {
  fo4::hkx::HkxRagdollMeasures measures;
  EXPECT_EQ(fo4::hkx::read_ragdoll_measures(pack_of(bytes), measures), fo4::hkx::HkxStatus::Ok);
  return measures;
}

fo4::hkx::HkxGraphModel behavior_of(const std::vector<std::byte>& bytes) {
  fo4::hkx::HkxGraphModel model;
  EXPECT_EQ(fo4::hkx::read_behavior_model(pack_of(bytes), model), fo4::hkx::HkxStatus::Ok);
  return model;
}

PhysicsSpec ragdoll_spec() {
  PhysicsSpec spec = default_physics_spec();
  spec.inverse_masses = {0.5f, 0.25f};
  spec.inverse_inertias = {{1.0f, 2.0f, 3.0f}, {4.0f, 5.0f, 6.0f}};
  spec.shapes[0].a = {0.0f, 0.0f, -1.0f};
  spec.shapes[0].b = {0.0f, 0.0f, 1.0f};
  spec.shapes[0].radius = 0.25f;
  return spec;
}

PhysicsSpec previewable_spec() {
  PhysicsSpec spec = ragdoll_spec();
  spec.shapes[1] = spec.shapes[0];
  const std::vector<float> identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  spec.constraints[0].frame_a = identity;
  spec.constraints[0].frame_b = identity;
  return spec;
}

radicle_status skeleton_edit(const std::vector<std::byte>& file, const char* edits, Out& out, int32_t& changed) {
  return radicle_hkx_skeleton_edit(as_u8(file), file.size(), edits, &out.data, &out.size, &changed);
}

radicle_status mapper_edit(const std::vector<std::byte>& file, size_t index, const char* edits, Out& out) {
  return radicle_hkx_mapper_edit(as_u8(file), file.size(), index, edits, &out.data, &out.size);
}

radicle_status ragdoll_edit(const std::vector<std::byte>& file, const char* edits, Out& out) {
  return radicle_hkx_ragdoll_edit(as_u8(file), file.size(), edits, &out.data, &out.size);
}

radicle_status clip_edit(const std::vector<std::byte>& file, const char* request, Out& out, Out& report) {
  return radicle_hkx_clip_edit(as_u8(file), file.size(), request, &out.data, &out.size, &report.data, &report.size);
}

radicle_status behavior_edit(const std::vector<std::byte>& file, const char* edits, Out& out, Out& report) {
  return radicle_hkx_behavior_edit(as_u8(file), file.size(), edits, &out.data, &out.size, &report.data, &report.size);
}

}  // namespace

TEST(CApiHkxEdit, SkeletonEditRenamesAndPosesBonesAndReadsBackThroughTheReader) {
  const auto source = clip_packfile(true);
  Out out;
  int32_t changed = 0;
  ASSERT_EQ(skeleton_edit(source, R"([{"kind":"rename","bone":1,"name":"Spine2"},
      {"kind":"set_pose","bone":2,"translation":[1,2,3],"rotation":[0,0,0,1],"scale":[1,1,1]}])", out, changed),
            RADICLE_STATUS_OK) << failure();
  EXPECT_EQ(changed, 1);
  ASSERT_FALSE(out.bytes().empty());
  const auto after = skeleton_of(out.bytes());
  EXPECT_EQ(after.bone_names, (std::vector<std::string>{"Root", "Spine2", "Head"}));
  EXPECT_EQ(after.reference_pose[2].translation, (std::array<float, 3>{1.0f, 2.0f, 3.0f}));
  EXPECT_EQ(skeleton_of(source).bone_names[1], "Spine");

  Out again;
  int32_t second = 0;
  ASSERT_EQ(skeleton_edit(out.bytes(), R"([{"kind":"rename","bone":1,"name":"Spine"}])", again, second), RADICLE_STATUS_OK);
  EXPECT_EQ(second, 1);
  EXPECT_EQ(skeleton_of(again.bytes()).bone_names[1], "Spine");
}

TEST(CApiHkxEdit, SkeletonEditReportsNoChangeAndRefusesBadEditsWithTheReasonAndNoBytes) {
  const auto source = clip_packfile(true);
  Out unchanged;
  int32_t changed = 7;
  ASSERT_EQ(skeleton_edit(source, R"([{"kind":"rename","bone":1,"name":"Spine"}])", unchanged, changed), RADICLE_STATUS_OK);
  EXPECT_EQ(changed, 0);
  EXPECT_EQ(unchanged.data, nullptr);

  Out duplicate;
  EXPECT_EQ(skeleton_edit(source, R"([{"kind":"rename","bone":1,"name":"Head"}])", duplicate, changed), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("edit 1"), std::string::npos) << failure();
  EXPECT_EQ(duplicate.data, nullptr);
  EXPECT_EQ(changed, 0);

  Out misc;
  EXPECT_EQ(skeleton_edit(source, R"([{"kind":"explode","bone":1}])", misc, changed), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("kind must be"), std::string::npos) << failure();
  EXPECT_EQ(skeleton_edit(source, "[{", misc, changed), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(skeleton_edit(source, "[]", misc, changed), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(skeleton_edit(std::vector<std::byte>(16, std::byte{0}), R"([{"kind":"remove","bone":1}])", misc, changed),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_hkx_skeleton_edit(nullptr, 0, "[]", &misc.data, &misc.size, &changed), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_skeleton_edit(as_u8(source), source.size(), nullptr, &misc.data, &misc.size, &changed),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiHkxEdit, SkeletonPreviewListsBonesAppliesEditsAndSaysWhetherTheyCanBeSaved) {
  const auto source = clip_packfile(true);
  Out plain;
  ASSERT_EQ(radicle_hkx_skeleton_preview_json(as_u8(source), source.size(), nullptr, &plain.data, &plain.size), RADICLE_STATUS_OK)
      << failure();
  const Json base = plain.json();
  EXPECT_EQ(base["name"], "Rig");
  EXPECT_EQ(base["bone_count"], 3);
  EXPECT_EQ(base["bones"][1]["name"], "Spine");
  EXPECT_EQ(base["bones"][1]["parent"], 0);
  EXPECT_EQ(base["bones"][2]["depth"], 2);
  EXPECT_EQ(base["changed"], false);
  EXPECT_EQ(base["saveable"], false);

  Out edited;
  const char* edits = R"([{"kind":"rename","bone":2,"name":"Skull"},{"kind":"set_lock","bone":1,"locked":true}])";
  ASSERT_EQ(radicle_hkx_skeleton_preview_json(as_u8(source), source.size(), edits, &edited.data, &edited.size), RADICLE_STATUS_OK)
      << failure();
  const Json preview = edited.json();
  EXPECT_EQ(preview["bones"][2]["name"], "Skull");
  EXPECT_EQ(preview["bones"][1]["lock"], true);
  EXPECT_EQ(preview["changed"], true);
  EXPECT_EQ(preview["saveable"], true) << preview["save_refusal"];
  EXPECT_EQ(preview["edit_count"], 2);

  Out refused;
  EXPECT_EQ(radicle_hkx_skeleton_preview_json(as_u8(source), source.size(), R"([{"kind":"reparent","bone":0,"parent":2}])",
                                              &refused.data, &refused.size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(refused.data, nullptr);
  EXPECT_FALSE(failure().empty());
}

TEST(CApiHkxEdit, MappersJsonListsRowsAndChainsAndRecomputeAddsTheDerivedRow) {
  const auto source = mapper_packfile(default_mapper_spec());
  Out plain;
  ASSERT_EQ(radicle_hkx_mappers_json(as_u8(source), source.size(), 0, &plain.data, &plain.size), RADICLE_STATUS_OK) << failure();
  const Json listed = plain.json();
  ASSERT_EQ(listed["mapper_count"], 1);
  const Json& mapper = listed["mappers"][0];
  EXPECT_EQ(mapper["row_total"], 2);
  EXPECT_EQ(mapper["chain_total"], 1);
  EXPECT_EQ(mapper["mapping_type"], 1);
  EXPECT_EQ(mapper["keep_unmapped_local"], true);
  EXPECT_EQ(mapper["rows"][1]["bone_a_name"], "Child");
  EXPECT_FLOAT_EQ(mapper["rows"][1]["transform"]["translation"][1].get<float>(), 1.0f);
  EXPECT_FALSE(mapper["rows"][1].contains("recomputed"));

  Out derived;
  ASSERT_EQ(radicle_hkx_mappers_json(as_u8(source), source.size(), 1, &derived.data, &derived.size), RADICLE_STATUS_OK);
  const Json derived_json = derived.json();
  const Json& row = derived_json["mappers"][0]["rows"][1];
  EXPECT_FALSE(row.contains("recompute_error")) << row["recompute_error"];
  ASSERT_TRUE(row.contains("recomputed"));
  EXPECT_TRUE(row.contains("translation_delta"));

  Out none;
  EXPECT_EQ(radicle_hkx_mappers_json(nullptr, 0, 0, &none.data, &none.size), RADICLE_STATUS_INVALID_ARGUMENT);
  const auto no_mapper = clip_packfile(true);
  EXPECT_EQ(radicle_hkx_mappers_json(as_u8(no_mapper), no_mapper.size(), 0, &none.data, &none.size), RADICLE_STATUS_NOT_FOUND);
}

TEST(CApiHkxEdit, MapperEditChangesATransformRemovesARowAndTheWriterReadsItBack) {
  const auto source = mapper_packfile(default_mapper_spec());
  Out moved;
  ASSERT_EQ(mapper_edit(source, 0, R"([{"kind":"set_row_transform","row":1,"transform":{"translation":[0,1.5,0]}}])", moved),
            RADICLE_STATUS_OK) << failure();
  auto mappers = mappers_of(moved.bytes());
  ASSERT_EQ(mappers.size(), 1u);
  ASSERT_EQ(mappers[0].rows.size(), 2u);
  EXPECT_FLOAT_EQ(mappers[0].rows[1].a_from_b.translation()[1], 1.5f);
  EXPECT_FLOAT_EQ(mappers_of(source)[0].rows[1].a_from_b.translation()[1], 1.0f);

  Out removed;
  ASSERT_EQ(mapper_edit(source, 0, R"([{"kind":"remove_row","row":0},{"kind":"set_mapping_type","mapping_type":0},
      {"kind":"set_keep_unmapped_local","value":false}])", removed), RADICLE_STATUS_OK) << failure();
  mappers = mappers_of(removed.bytes());
  ASSERT_EQ(mappers[0].rows.size(), 1u);
  EXPECT_EQ(mappers[0].rows[0].bone_a, 1);
  EXPECT_EQ(mappers[0].mapping_type, 0);
  EXPECT_FALSE(mappers[0].keep_unmapped_local);

  Out inserted;
  ASSERT_EQ(mapper_edit(source, 0, R"([{"kind":"insert_row_with_transform","bone_a":2,"bone_b":2,
      "transform":{"translation":[0,0,3],"rotation":[0,0,0,1]}}])", inserted), RADICLE_STATUS_OK) << failure();
  mappers = mappers_of(inserted.bytes());
  ASSERT_EQ(mappers[0].rows.size(), 3u);
  EXPECT_EQ(mappers[0].rows[2].bone_b, 2);
  EXPECT_FLOAT_EQ(mappers[0].rows[2].a_from_b.translation()[2], 3.0f);
}

TEST(CApiHkxEdit, MapperEditRefusesBadRowsKindsAndIndexesNamingTheEditAndWritingNothing) {
  const auto source = mapper_packfile(default_mapper_spec());
  Out out;
  EXPECT_EQ(mapper_edit(source, 0, R"([{"kind":"remove_row","row":9}])", out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("edit 1: remove_row"), std::string::npos) << failure();
  EXPECT_EQ(mapper_edit(source, 0, R"([{"kind":"set_row_bones","row":0,"bone_a":99,"bone_b":0}])", out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(mapper_edit(source, 0, R"([{"kind":"nope"}])", out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(mapper_edit(source, 5, R"([{"kind":"remove_row","row":0}])", out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("no mapper 5"), std::string::npos) << failure();
  EXPECT_EQ(mapper_edit(source, 0, "[]", out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(mapper_edit(source, 0, R"([{"kind":"set_row_transform","row":0,"transform":{"translation":[0,"x",0]}}])", out),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out.data, nullptr);
}

TEST(CApiHkxEdit, RagdollJsonDescribesBodiesAndConstraintsAndAnUnloadableFileStillAnswers) {
  const auto source = physics_packfile(ragdoll_spec());
  Out out;
  ASSERT_EQ(radicle_hkx_ragdoll_json(as_u8(source), source.size(), &out.data, &out.size), RADICLE_STATUS_OK) << failure();
  const Json ragdoll = out.json();
  EXPECT_EQ(ragdoll["loaded"], true);
  EXPECT_TRUE(ragdoll["measures_error"].is_null());
  ASSERT_EQ(ragdoll["bodies"].size(), 2u);
  EXPECT_EQ(ragdoll["bodies"][0]["position"][0], 1.0);
  ASSERT_EQ(ragdoll["constraints"].size(), 1u);
  EXPECT_EQ(ragdoll["constraints"][0]["kind"], "ragdoll");
  EXPECT_FLOAT_EQ(ragdoll["constraints"][0]["cone_max_angle"].get<float>(), 0.625f);
  ASSERT_EQ(ragdoll["capsules"].size(), 2u);
  EXPECT_FLOAT_EQ(ragdoll["capsules"][0]["radius"].get<float>(), 0.25f);

  const auto skeleton_only = clip_packfile(true);
  Out unloaded;
  ASSERT_EQ(radicle_hkx_ragdoll_json(as_u8(skeleton_only), skeleton_only.size(), &unloaded.data, &unloaded.size), RADICLE_STATUS_OK);
  EXPECT_EQ(unloaded.json()["loaded"], false);
  EXPECT_FALSE(unloaded.json()["headline"].get<std::string>().empty());
}

TEST(CApiHkxEdit, RagdollJsonGivesEachConstraintFrameInBodyAndReferenceSpace) {
  PhysicsSpec spec = ragdoll_spec();
  spec.bodies[1].rotation = {0.0f, 0.0f, 0.70710678f, 0.70710678f};
  spec.constraints[0].frame_a = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0.5f, 1.0f, 1.5f, 1};
  const auto source = physics_packfile(spec);
  Out out;
  ASSERT_EQ(radicle_hkx_ragdoll_json(as_u8(source), source.size(), &out.data, &out.size), RADICLE_STATUS_OK) << failure();
  const Json row = out.json()["constraints"][0];
  EXPECT_FLOAT_EQ(row["frame_a"]["pivot"][2].get<float>(), 1.5f);
  EXPECT_FLOAT_EQ(row["frame_a"]["axes"][0][0].get<float>(), 1.0f);
  EXPECT_NEAR(row["frame_a"]["world_pivot"][0].get<float>(), 3.0f, 1.0e-4f);
  EXPECT_NEAR(row["frame_a"]["world_pivot"][1].get<float>(), 5.5f, 1.0e-4f);
  EXPECT_NEAR(row["frame_a"]["world_pivot"][2].get<float>(), 7.5f, 1.0e-4f);
  EXPECT_NEAR(row["frame_a"]["world_axes"][0][1].get<float>(), 1.0f, 1.0e-4f);
  EXPECT_FLOAT_EQ(row["frame_b"]["pivot"][0].get<float>(), 0.25f);
  EXPECT_EQ(row["twist_axis"], 2);
  EXPECT_EQ(row["cone_ref_axis"], 2);
}

TEST(CApiHkxEdit, RagdollEditWritesBodyAndConstraintValuesAndRefusesWhatTheWriterRefuses) {
  const auto source = physics_packfile(ragdoll_spec());
  Out edited;
  ASSERT_EQ(ragdoll_edit(source, R"({"bodies":[{"body":0,"position":[7,8,9],"mass":8.0}],
      "constraints":[{"constraint":0,"cone_max":0.5,"twist_min":-0.25}]})", edited), RADICLE_STATUS_OK) << failure();
  ASSERT_EQ(edited.size, source.size());
  const auto model = ragdoll_of(edited.bytes());
  EXPECT_EQ(model.bodies[0].position, (fo4::hkx::HkxVec3{7.0f, 8.0f, 9.0f}));
  EXPECT_FLOAT_EQ(*model.constraints[0].cone_max_angle, 0.5f);
  EXPECT_FLOAT_EQ(*model.constraints[0].twist_min_angle, -0.25f);
  EXPECT_EQ(ragdoll_of(source).bodies[0].position, (fo4::hkx::HkxVec3{1.0f, 2.0f, 3.0f}));
  const auto measures = ragdoll_measures_of(edited.bytes());
  ASSERT_FALSE(measures.bodies.empty());
  EXPECT_FLOAT_EQ(measures.bodies[0].inverse_mass, 0.125f);
  EXPECT_EQ(measures.bodies[0].inverse_inertia, (fo4::hkx::HkxVec3{2.0f, 2.5f, 3.0f}));
  const auto original = ragdoll_measures_of(source);
  EXPECT_FLOAT_EQ(original.bodies[0].inverse_mass, 0.25f);
  EXPECT_EQ(original.bodies[0].inverse_inertia, (fo4::hkx::HkxVec3{4.0f, 5.0f, 6.0f}));

  Out refused;
  EXPECT_EQ(ragdoll_edit(source, R"({"bodies":[{"body":9,"position":[0,0,0]}]})", refused), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("nothing was written"), std::string::npos) << failure();
  EXPECT_EQ(ragdoll_edit(source, R"({"bodies":[{"body":0,"mass":"heavy"}]})", refused), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(ragdoll_edit(source, "[1]", refused), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(ragdoll_edit(clip_packfile(true), R"({"bodies":[{"body":0,"mass":1}]})", refused), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(refused.data, nullptr);
}

TEST(CApiHkxEdit, RagdollPreviewRunsTheSimulationOnAPrivateCopyAndRefusesBadOptions) {
  const auto source = physics_packfile(previewable_spec());
  Out out;
  ASSERT_EQ(radicle_hkx_ragdoll_preview_json(as_u8(source), source.size(), R"({"steps":30,"frames":3,"ground":false,"gravity":9.81})",
                                             &out.data, &out.size),
            RADICLE_STATUS_OK) << failure();
  const Json preview = out.json();
  EXPECT_EQ(preview["previewed"], true);
  EXPECT_EQ(preview["steps"], 30);
  EXPECT_GE(preview["frames"].size(), 2u);
  EXPECT_EQ(preview["bodies"].size(), 2u);
  EXPECT_EQ(preview["constraints"].size(), 1u);
  Out weightless;
  ASSERT_EQ(radicle_hkx_ragdoll_preview_json(as_u8(source), source.size(), R"({"steps":30,"frames":3,"ground":false,"gravity":0})",
                                             &weightless.data, &weightless.size),
            RADICLE_STATUS_OK) << failure();
  const float drop = weightless.json()["bodies"][0]["position"][2].get<float>() - preview["bodies"][0]["position"][2].get<float>();
  EXPECT_GT(drop, 0.25f);
  EXPECT_LT(drop, 0.40f);

  Out refused;
  EXPECT_EQ(radicle_hkx_ragdoll_preview_json(as_u8(source), source.size(), R"({"steps":99999})", &refused.data, &refused.size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_ragdoll_preview_json(as_u8(source), source.size(), R"({"gravity":"down"})", &refused.data, &refused.size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_ragdoll_preview_json(as_u8(source), source.size(), R"({"impulses":[{"body":50,"linear":[1,0,0]}]})",
                                              &refused.data, &refused.size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("impulse names an unknown body"), std::string::npos) << failure();
  const auto skeleton_only = clip_packfile(true);
  EXPECT_EQ(radicle_hkx_ragdoll_preview_json(as_u8(skeleton_only), skeleton_only.size(), nullptr, &refused.data, &refused.size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(refused.data, nullptr);
}

TEST(CApiHkxEdit, ClipEditTrimsAnnotatesAndSavesAClipThatReopensWithTheEdit) {
  const auto source = editable_packfile();
  fo4::hkx::HkxClipEdit before;
  ASSERT_EQ(fo4::hkx::open_clip_edit(source, before), fo4::hkx::HkxEditStatus::Ok);
  ASSERT_EQ(before.animation.frame_count, kEditFrames);

  Out out;
  Out report;
  ASSERT_EQ(clip_edit(source, R"({"ops":[{"op":"trim","first":1,"last":3},
      {"op":"add_annotation","track_name":"Events","time":0.5,"text":"Hit"}]})", out, report), RADICLE_STATUS_OK)
      << failure();
  const Json summary = report.json();
  EXPECT_EQ(summary["frame_count"], 3);
  EXPECT_EQ(summary["ops"], 2);
  EXPECT_EQ(summary["bytes"], out.size);

  fo4::hkx::HkxClipEdit after;
  ASSERT_EQ(fo4::hkx::open_clip_edit(out.bytes(), after), fo4::hkx::HkxEditStatus::Ok);
  EXPECT_EQ(after.animation.frame_count, 3u);
  ASSERT_FALSE(after.animation.annotation_tracks.empty());
  EXPECT_EQ(after.animation.annotation_tracks.back().name, "Events");
  EXPECT_EQ(after.animation.annotation_tracks.back().annotations.size(), 1u);
}

TEST(CApiHkxEdit, ClipEditSetsAKeyAndRetimesWithOptionsReadFromJson) {
  const auto source = editable_packfile();
  Out keyed;
  Out report;
  ASSERT_EQ(clip_edit(source, R"({"ops":[{"op":"set_key","track":0,"frame":2,"translation":[4,5,6]}],"spline":false,"max_position_error":0.5})",
                      keyed, report), RADICLE_STATUS_OK) << failure();
  fo4::hkx::HkxClipEdit clip;
  ASSERT_EQ(fo4::hkx::open_clip_edit(keyed.bytes(), clip), fo4::hkx::HkxEditStatus::Ok);
  EXPECT_EQ(report.json()["spline"], false);
  ASSERT_GT(clip.animation.tracks.size(), 0u);
  ASSERT_GT(clip.animation.tracks[0].translations.size(), 2u);
  EXPECT_NEAR(clip.animation.tracks[0].translations[2][0], 4.0f, 1e-3f);
  EXPECT_NEAR(clip.animation.tracks[0].translations[2][1], 5.0f, 1e-3f);
  EXPECT_NEAR(clip.animation.tracks[0].translations[2][2], 6.0f, 1e-3f);

  Out retimed;
  Out retime_report;
  ASSERT_EQ(clip_edit(source, R"({"ops":[{"op":"retime","duration":8.0}]})", retimed, retime_report), RADICLE_STATUS_OK) << failure();
  EXPECT_FLOAT_EQ(retime_report.json()["duration"].get<float>(), 8.0f);
  fo4::hkx::HkxClipEdit reopened;
  ASSERT_EQ(fo4::hkx::open_clip_edit(retimed.bytes(), reopened), fo4::hkx::HkxEditStatus::Ok);
  EXPECT_NEAR(reopened.animation.duration, 8.0f, 1e-3f);
}

TEST(CApiHkxEdit, ClipEditRefusesBadOpsOptionsAndSourcesNamingTheOpAndWritingNothing) {
  const auto source = editable_packfile();
  Out out;
  Out report;
  EXPECT_EQ(clip_edit(source, R"({"ops":[{"op":"trim","first":3,"last":1}]})", out, report), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("op 0 refused"), std::string::npos) << failure();
  EXPECT_EQ(clip_edit(source, R"({"ops":[{"op":"explode"}]})", out, report), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("unknown op"), std::string::npos) << failure();
  EXPECT_EQ(clip_edit(source, R"({"ops":[{"op":"trim","first":0,"last":2,"extra":1}]})", out, report), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("unknown field"), std::string::npos) << failure();
  EXPECT_EQ(clip_edit(source, R"({"ops":[{"op":"retime","scale":2,"duration":3}]})", out, report), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(clip_edit(source, R"({"ops":[]})", out, report), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(clip_edit(source, R"({"spline":false})", out, report), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("non-empty"), std::string::npos) << failure();
  EXPECT_EQ(clip_edit(source, R"({"ops":[{"op":"loop","blend_frames":1}],"max_position_error":-1})", out, report),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(clip_edit(source, "[1]", out, report), RADICLE_STATUS_INVALID_ARGUMENT);
  EditSpec floats;
  floats.float_track = true;
  EXPECT_EQ(clip_edit(editable_packfile(floats), R"({"ops":[{"op":"trim","first":0,"last":2}]})", out, report),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("clip open refused"), std::string::npos) << failure();
  EXPECT_EQ(out.data, nullptr);
  EXPECT_EQ(report.data, nullptr);
}

TEST(CApiHkxEdit, RiggedClipEditMirrorsAPoseAndThePlainEditRefusesTheOp) {
  EditSpec normal;
  normal.blend_hint = 0;
  const auto source = editable_packfile(normal);
  const auto rig = clip_packfile(true, {-1, 0, 0}, true, 2, 1, {"Root", "LArm", "RArm"});
  const char* request = R"({"ops":[{"op":"mirror_pose","from":0,"to":1}],"spline":false})";
  Out out;
  Out report;
  EXPECT_EQ(clip_edit(source, request, out, report), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("needs the clip's skeleton"), std::string::npos) << failure();

  ASSERT_EQ(radicle_hkx_clip_edit_rigged(as_u8(source), source.size(), as_u8(rig), rig.size(), request, &out.data,
                                         &out.size, &report.data, &report.size),
            RADICLE_STATUS_OK)
      << failure();
  const Json summary = report.json();
  EXPECT_EQ(summary["report"]["mirrored_pairs"], 1);
  EXPECT_EQ(summary["report"]["mirror_unwritten"], Json::array({"LArm"}));
  fo4::hkx::HkxClipEdit after;
  EXPECT_EQ(fo4::hkx::open_clip_edit(out.bytes(), after), fo4::hkx::HkxEditStatus::Ok);

  const auto unsided = clip_packfile(true);
  Out refused;
  Out refused_report;
  EXPECT_EQ(radicle_hkx_clip_edit_rigged(as_u8(source), source.size(), as_u8(unsided), unsided.size(), request,
                                         &refused.data, &refused.size, &refused_report.data, &refused_report.size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("NoMirrorPairs"), std::string::npos) << failure();
  EXPECT_EQ(refused.data, nullptr);
}

TEST(CApiHkxEdit, BehaviorEditAddsAndRenamesEventsAndTheReportCarriesBothValidations) {
  const auto source = behavior_graph_packfile();
  ASSERT_EQ(behavior_of(source).events.size(), 3u);
  Out out;
  Out report;
  ASSERT_EQ(behavior_edit(source, R"([{"kind":"add_event","name":"Jump"},{"kind":"rename_event","index":1,"name":"Halt"}])", out, report),
            RADICLE_STATUS_OK) << failure();
  const Json summary = report.json();
  EXPECT_EQ(summary["ok"], true);
  EXPECT_EQ(summary["applied"], 2);
  EXPECT_EQ(summary["size"], out.size);
  EXPECT_EQ(summary["after"]["errors"], summary["before"]["errors"]);
  const auto model = behavior_of(out.bytes());
  ASSERT_EQ(model.events.size(), 4u);
  EXPECT_EQ(model.events[1].name, "Halt");
  EXPECT_EQ(model.events[3].name, "Jump");
  EXPECT_EQ(behavior_of(source).events[1].name, "Stop");
}

TEST(CApiHkxEdit, BehaviorEditEditsATransitionAndRefusesInvalidEditsWithTheEditNumber) {
  const auto source = behavior_graph_packfile();
  const auto before = behavior_of(source);
  Out out;
  Out report;
  ASSERT_EQ(behavior_edit(source, R"([{"kind":"set_transition","state_machine":0,"state":0,"index":0,
      "transition":{"event_id":0,"to_state_id":7,"from_nested_state_id":0,"to_nested_state_id":0,"priority":3,"flags":0,
      "effect_node":-1,"trigger_interval":{"enter_event_id":-1,"exit_event_id":-1,"enter_time":0,"exit_time":0},
      "initiate_interval":{"enter_event_id":-1,"exit_event_id":-1,"enter_time":0,"exit_time":0}}}])", out, report),
            RADICLE_STATUS_OK) << failure();
  const auto after = behavior_of(out.bytes());
  ASSERT_FALSE(before.transitions.empty());
  EXPECT_EQ(after.transitions[0].priority, 3);

  Out refused;
  Out refused_report;
  EXPECT_EQ(behavior_edit(source, R"([{"kind":"rename_event","index":1,"name":"Go"}])", refused, refused_report),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("edit 0:"), std::string::npos) << failure();
  EXPECT_EQ(behavior_edit(source, R"([{"kind":"add_event","name":"Ok"},{"kind":"rename_event","index":99,"name":"X"}])", refused,
                          refused_report),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("edit 1:"), std::string::npos) << failure();
  EXPECT_EQ(behavior_edit(source, R"([{"kind":"nope"}])", refused, refused_report), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("unknown kind"), std::string::npos) << failure();
  EXPECT_EQ(behavior_edit(source, R"([{"kind":"rename_event","index":"1","name":"X"}])", refused, refused_report),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(behavior_edit(source, "[]", refused, refused_report), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(behavior_edit(clip_packfile(true), R"([{"kind":"add_event","name":"X"}])", refused, refused_report),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(refused.data, nullptr);
  EXPECT_EQ(refused_report.data, nullptr);
}

TEST(CApiHkxEdit, SetGeneratorFieldTakesTheOperandThatMatchesTheMember) {
  const auto source = behavior_graph_packfile();
  Out refused;
  Out refused_report;
  EXPECT_EQ(behavior_edit(source, R"([{"kind":"set_generator_field","flags":5,"index":0,"name":"mode","real":3}])", refused,
                          refused_report),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("takes an integer in value"), std::string::npos) << failure();
  EXPECT_EQ(behavior_edit(source, R"([{"kind":"set_generator_field","flags":5,"index":0,"name":"playbackSpeed","value":2}])", refused,
                          refused_report),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(failure().find("finite real number"), std::string::npos) << failure();
  EXPECT_EQ(refused.data, nullptr);

  Out out;
  Out report;
  ASSERT_EQ(behavior_edit(source, R"([{"kind":"set_generator_field","flags":5,"index":0,"name":"mode","value":0}])", out, report),
            RADICLE_STATUS_OK)
      << failure();
  EXPECT_EQ(report.json()["applied"], 1);
}

TEST(CApiHkxEdit, ProbeVersionReadsTheHeaderToken) {
  const auto file = stamped(clip_packfile(true));
  Out version;
  ASSERT_EQ(radicle_hkx_probe_version(as_u8(file), file.size(), &version.data, &version.size), RADICLE_STATUS_OK);
  EXPECT_EQ(version.text(), "hk_2014.1.0-r1");
  Out none;
  const std::vector<std::byte> blank(200, std::byte{0});
  EXPECT_EQ(radicle_hkx_probe_version(as_u8(blank), blank.size(), &none.data, &none.size), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(none.data, nullptr);
  EXPECT_EQ(radicle_hkx_probe_version(nullptr, 0, &none.data, &none.size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiHkxEdit, ConvertReturnsTheSameVersionFileAndAReportAndAnUnsupportedPairIsAReportNotABlob) {
  const auto file = stamped(clip_packfile(false, {-1, 0, 1}, false));
  Out bytes;
  Out report;
  ASSERT_EQ(radicle_hkx_convert(as_u8(file), file.size(), R"({"target_version":"hk_2014.1.0-r1","pointer_size":0})", &bytes.data,
                                &bytes.size, &report.data, &report.size),
            RADICLE_STATUS_OK) << failure();
  Json same = report.json();
  EXPECT_EQ(same["ok"], true) << same.dump();
  EXPECT_EQ(same["same_version"], true);
  EXPECT_EQ(same["changed_total"], 0);
  EXPECT_EQ(bytes.bytes(), file);

  Out empty_target;
  Out empty_report;
  ASSERT_EQ(radicle_hkx_convert(as_u8(file), file.size(), nullptr, &empty_target.data, &empty_target.size, &empty_report.data,
                                &empty_report.size),
            RADICLE_STATUS_OK) << failure();
  EXPECT_EQ(empty_report.json()["target_version"], "hk_2014.1.0-r1");

  Out refused_bytes;
  Out refused;
  ASSERT_EQ(radicle_hkx_convert(as_u8(file), file.size(), R"({"target_version":"hk_2012.2.1-r1"})", &refused_bytes.data,
                                &refused_bytes.size, &refused.data, &refused.size),
            RADICLE_STATUS_OK);
  EXPECT_EQ(refused.json()["ok"], false);
  EXPECT_EQ(refused.json()["status"], "unsupported-pair");
  EXPECT_EQ(refused_bytes.data, nullptr);
  EXPECT_FALSE(refused.json()["reason"].get<std::string>().empty());

  Out bad_bytes;
  Out bad_report;
  EXPECT_EQ(radicle_hkx_convert(as_u8(file), file.size(), R"({"target_version":"hk_2014.1.0-r1","pointer_size":3})", &bad_bytes.data,
                                &bad_bytes.size, &bad_report.data, &bad_report.size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_convert(as_u8(file), file.size(), R"({"target_version":"hk_2012.2.1-r1","pointer_size":8})", &bad_bytes.data,
                                &bad_bytes.size, &bad_report.data, &bad_report.size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_convert(nullptr, 0, nullptr, &bad_bytes.data, &bad_bytes.size, &bad_report.data, &bad_report.size),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiHkxEdit, BehaviorValidateMatchesTheModelValidation) {
  const auto file = behavior_graph_packfile();
  Out report;
  ASSERT_EQ(radicle_hkx_behavior_validate(as_u8(file), file.size(), &report.data, &report.size), RADICLE_STATUS_OK)
      << failure();
  const auto expected = fo4::hkx::validate_behavior_model(behavior_of(file));
  EXPECT_EQ(report.json()["errors"], expected.errors);
  EXPECT_EQ(report.json()["warnings"], expected.warnings);
  EXPECT_EQ(report.json()["issue_total"], expected.issues.size());

  Out refused;
  const auto clip = clip_packfile(true);
  EXPECT_NE(radicle_hkx_behavior_validate(as_u8(clip), 8, &refused.data, &refused.size), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_hkx_behavior_validate(nullptr, 0, &refused.data, &refused.size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_validate(as_u8(file), file.size(), nullptr, &refused.size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(refused.data, nullptr);
}

// Detects limbs, a calibration pair or a PS4 clip that the ABI drops, and a refusal that loses its reason.
TEST(CApiHkxEdit, RetargetTakesLimbsACalibrationPairAndPs4AndNamesWhatItRefuses) {
  const auto rig = clip_packfile(true);
  EditSpec spec;
  spec.blend_hint = 0;
  spec.partitioned = false;
  spec.extra_reference = false;
  const auto clip = stamped(editable_packfile(spec));
  const auto ps4 = fo4::hkx::convert_packfile_platform(clip, fo4::hkx::HkxPlatform::Ps4);
  ASSERT_EQ(ps4.status, fo4::hkx::HkxPackfileConvertStatus::Ok) << ps4.reason;
  const std::vector<std::byte> none;
  const auto run = [&](const std::vector<std::byte>& input, const std::vector<std::byte>& source_pose,
                       const std::vector<std::byte>& target_pose, const char* options, Out& out, Out& report) {
    return radicle_hkx_retarget(as_u8(input), input.size(), as_u8(rig), rig.size(), as_u8(rig), rig.size(),
                                as_u8(source_pose), source_pose.size(), as_u8(target_pose), target_pose.size(), options,
                                &out.data, &out.size, &report.data, &report.size);
  };

  Out moved;
  Out report;
  ASSERT_EQ(run(ps4.bytes, clip, clip, R"({"feet":[{"root":"Root","middle":"Spine","end":"Head"}]})", moved, report),
            RADICLE_STATUS_OK)
      << failure();
  EXPECT_EQ(report.json().value("ok", false), true) << report.text();
  EXPECT_EQ(report.json().value("converted_from_ps4", false), true);
  EXPECT_EQ(report.json().value("clips", 0), 1);
  EXPECT_EQ(report.json().value("unreached", 99), 0);
  EXPECT_FALSE(moved.bytes().empty());

  Out unused;
  Out refused;
  const char* bad_grip = R"({"grips":[{"root":"Root","middle":"Spine","end":"Head","anchor":"Head"}]})";
  ASSERT_EQ(run(clip, none, none, bad_grip, unused, refused), RADICLE_STATUS_OK) << failure();
  EXPECT_EQ(refused.json().value("status", ""), "BadLimb") << refused.text();
  EXPECT_TRUE(unused.bytes().empty());

  Out half;
  Out half_report;
  EXPECT_EQ(run(clip, clip, none, nullptr, half, half_report), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(run(clip, none, none, R"({"grips":[{"root":"Root","middle":"Spine","end":"Head","anchor":"Root","hold":1}]})",
                half, half_report),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

}  // namespace part_test_c_api_hkx_edit
