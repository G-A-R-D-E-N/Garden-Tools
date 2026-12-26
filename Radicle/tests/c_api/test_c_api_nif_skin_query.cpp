#include "c_api_test_common.hpp"
#include "fo4/c_api_nif.h"
#include "fo4/c_api_nif_skin_tools.h"
#include "nif_fixture.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <cstdlib>
#include <filesystem>

namespace part_test_c_api_nif_skin_query {

namespace {

using Weights = std::array<std::uint16_t, 4>;
using Bones = std::array<std::uint8_t, 4>;

constexpr std::uint16_t k_one = 0x3C00;
constexpr std::uint16_t k_half = 0x3800;
constexpr std::uint16_t k_quarter = 0x3400;
constexpr std::uint16_t k_three_quarters = 0x3A00;

struct NifHandle {
  explicit NifHandle(const std::vector<std::byte>& bytes) {
    EXPECT_EQ(radicle_nif_read(fo4::capi_test::as_u8(bytes), bytes.size(), &raw), RADICLE_STATUS_OK)
        << radicle_last_error();
  }
  ~NifHandle() { radicle_nif_destroy(raw); }
  NifHandle(const NifHandle&) = delete;
  NifHandle& operator=(const NifHandle&) = delete;
  radicle_nif* raw{nullptr};
};

void append_vertex(nif_fixture::Writer& writer, float x, float y, float z, Weights weights, Bones bones) {
  writer.f32(x);
  writer.f32(y);
  writer.f32(z);
  writer.f32(0.0f);
  for (const auto weight : weights) writer.u16(weight);
  for (const auto bone : bones) writer.u8(bone);
}

nif_fixture::Block identity_bone_data() {
  const nif_fixture::BoneFixture identity{"", {0.0f, 0.0f, 0.0f}, 0.0f,
                                          {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f},
                                          {0.0f, 0.0f, 0.0f}, 1.0f};
  return nif_fixture::bone_data_block({identity, identity});
}

std::vector<std::byte> skinned_file(const nif_fixture::Writer& writer, const std::vector<std::uint16_t>& triangles,
                                    const std::vector<std::string>& names) {
  const std::vector<nif_fixture::Block> blocks{
      nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1}),
      nif_fixture::shape_block("BSTriShape", 1, fo4::nif::Transform{}, nif_fixture::k_full | nif_fixture::k_has_skin,
                               28, 2, -1, -1, writer.bytes(), triangles),
      nif_fixture::skin_instance_block(0, 5, {3, 4}),
      nif_fixture::node_block("NiNode", 2, fo4::nif::Transform{}, {}),
      nif_fixture::node_block("NiNode", 3, fo4::nif::Transform{}, {}),
      identity_bone_data(),
  };
  return nif_fixture::build_nif(names, blocks, {0});
}

std::vector<std::byte> triangle_file() {
  nif_fixture::Writer writer;
  append_vertex(writer, 0, 0, 0, {k_half, k_quarter, 0, 0}, {0, 1, 0, 0});
  append_vertex(writer, 1, 0, 0, {k_one, 0, 0, 0}, {0, 0, 0, 0});
  append_vertex(writer, 0, 1, 0, {k_half, k_half, 0, 0}, {0, 0, 0, 0});
  return skinned_file(writer, {0, 1, 2}, {"root", "body", "Spine", "Arm"});
}

std::vector<std::byte> mirror_file() {
  nif_fixture::Writer writer;
  append_vertex(writer, -1, 0, 0, {k_half, k_half, 0, 0}, {1, 0, 0, 0});
  append_vertex(writer, 1, 0, 0, {k_one, 0, 0, 0}, {0, 0, 0, 0});
  append_vertex(writer, -1, 1, 0, {k_half, k_half, 0, 0}, {1, 0, 0, 0});
  append_vertex(writer, 1, 1, 0, {k_three_quarters, k_quarter, 0, 0}, {0, 1, 0, 0});
  return skinned_file(writer, {0, 1, 2, 1, 3, 2}, {"root", "body", "Arm_L", "Arm_R"});
}

struct Slots {
  std::vector<std::uint8_t> bones;
  std::vector<float> weights;
};

Slots read_slots(const radicle_nif* nif) {
  uint8_t* bones = nullptr;
  float* weights = nullptr;
  size_t count = 0;
  EXPECT_EQ(radicle_nif_skin_read(nif, 1, &bones, &weights, &count), RADICLE_STATUS_OK) << radicle_last_error();
  Slots slots;
  if (count != 0) {
    slots.bones.assign(bones, bones + count * 4);
    slots.weights.assign(weights, weights + count * 4);
  }
  radicle_free_bytes(bones);
  radicle_free_floats(weights);
  return slots;
}

std::vector<std::byte> edited_bytes(const radicle_nif_skin_edit_result& result) {
  const auto* first = reinterpret_cast<const std::byte*>(result.bytes);
  return {first, first + result.size};
}

void free_edit(radicle_nif_skin_edit_result& result) {
  radicle_free_bytes(result.bytes);
  radicle_free_string_array(result.skipped, result.skipped_count);
}

void expect_no_edit(const radicle_nif_skin_edit_result& result) {
  EXPECT_EQ(result.bytes, nullptr);
  EXPECT_EQ(result.size, 0u);
  EXPECT_EQ(result.skipped, nullptr);
}

}  // namespace

TEST(CApiNifSkinQuery, ValidateListsErrorsBeforeWarningsWithTheirCounts) {
  const auto bytes = triangle_file();
  NifHandle nif(bytes);
  radicle_nif_skin_report_info info{};
  uint8_t* levels = nullptr;
  size_t count = 0;
  char** where = nullptr;
  char** what = nullptr;
  ASSERT_EQ(radicle_nif_skin_validate(nif.raw, 1, &info, &levels, &count, &where, &what), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(info.block, 1u);
  EXPECT_EQ(info.bones, 2u);
  EXPECT_EQ(info.used_bones, 2u);
  EXPECT_EQ(info.errors, 1u);
  EXPECT_EQ(info.warnings, 1u);
  ASSERT_EQ(count, 2u);
  EXPECT_EQ(levels[0], 0);
  EXPECT_EQ(levels[1], 1);
  EXPECT_STREQ(where[0], "weights");
  EXPECT_STREQ(where[1], "vertices");
  EXPECT_NE(std::string(what[0]).find("same bone"), std::string::npos);
  radicle_free_bytes(levels);
  radicle_free_string_array(where, count);
  radicle_free_string_array(what, count);
}

TEST(CApiNifSkinQuery, ValidateRefusesABlockThatIsNotAShape) {
  const auto bytes = triangle_file();
  NifHandle nif(bytes);
  radicle_nif_skin_report_info info{};
  uint8_t* levels = nullptr;
  size_t count = 0;
  char** where = nullptr;
  char** what = nullptr;
  EXPECT_EQ(radicle_nif_skin_validate(nif.raw, 0, &info, &levels, &count, &where, &what),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_skin_validate(nif.raw, 99, &info, &levels, &count, &where, &what),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_skin_validate(nullptr, 1, &info, &levels, &count, &where, &what),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(levels, nullptr);
  EXPECT_EQ(count, 0u);
}

TEST(CApiNifSkinQuery, VertexInfluencesComeBackHeaviestFirst) {
  const auto bytes = triangle_file();
  NifHandle nif(bytes);
  uint8_t* bones = nullptr;
  float* weights = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_nif_skin_vertex_influences(nif.raw, 1, 0, &bones, &weights, &count), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(count, 2u);
  EXPECT_EQ(bones[0], 0);
  EXPECT_EQ(bones[1], 1);
  EXPECT_FLOAT_EQ(weights[0], 0.5f);
  EXPECT_FLOAT_EQ(weights[1], 0.25f);
  radicle_free_bytes(bones);
  radicle_free_floats(weights);
  EXPECT_EQ(radicle_nif_skin_vertex_influences(nif.raw, 1, 3, &bones, &weights, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bones, nullptr);
  EXPECT_EQ(count, 0u);
}

TEST(CApiNifSkinQuery, BoneVerticesHonourTheMinimumAndReportBoundsAndWeight) {
  const auto bytes = triangle_file();
  NifHandle nif(bytes);
  radicle_nif_bone_influence_info info{};
  uint32_t* vertices = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_nif_skin_bone_vertices(nif.raw, 1, 0, 0.0f, &info, &vertices, &count), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(count, 3u);
  EXPECT_EQ(vertices[0], 0u);
  EXPECT_EQ(vertices[1], 1u);
  EXPECT_EQ(vertices[2], 2u);
  EXPECT_FLOAT_EQ(info.weight, 2.0f);
  EXPECT_FLOAT_EQ(info.bounds_max[0], 1.0f);
  EXPECT_FLOAT_EQ(info.bounds_max[1], 1.0f);
  radicle_free_node_refs(vertices);

  ASSERT_EQ(radicle_nif_skin_bone_vertices(nif.raw, 1, 0, 0.75f, &info, &vertices, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 1u);
  EXPECT_EQ(vertices[0], 1u);
  EXPECT_FLOAT_EQ(info.weight, 1.0f);
  EXPECT_FLOAT_EQ(info.bounds_min[0], 1.0f);
  EXPECT_FLOAT_EQ(info.bounds_max[0], 1.0f);
  radicle_free_node_refs(vertices);

  EXPECT_EQ(radicle_nif_skin_bone_vertices(nif.raw, 1, 0, -1.0f, &info, &vertices, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifSkinQuery, CopyBoneMovesTheWeightOntoTheOtherBone) {
  const auto bytes = triangle_file();
  NifHandle nif(bytes);
  const radicle_nif_skin_copy_request request{0, 1, 0};
  radicle_nif_skin_edit_result result{};
  ASSERT_EQ(radicle_nif_skin_copy_bone(nif.raw, 1, &request, &result), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(result.report.vertices_changed, 3u);
  EXPECT_EQ(result.skipped_count, 0u);
  NifHandle after(edited_bytes(result));
  free_edit(result);
  const auto slots = read_slots(after.raw);
  ASSERT_EQ(slots.bones.size(), 12u);
  EXPECT_EQ(slots.bones[0], 1);
  EXPECT_FLOAT_EQ(slots.weights[0], 0.75f);
  EXPECT_EQ(slots.bones[4], 1);
  EXPECT_FLOAT_EQ(slots.weights[4], 1.0f);
}

TEST(CApiNifSkinQuery, CopyBoneRefusesABoneThatIsNotInTheShapeOrTheSameBone) {
  const auto bytes = triangle_file();
  NifHandle nif(bytes);
  for (const auto& request : {radicle_nif_skin_copy_request{0, 5, 0}, radicle_nif_skin_copy_request{1, 1, 0},
                              radicle_nif_skin_copy_request{0, 1, 2}}) {
    radicle_nif_skin_edit_result result{};
    EXPECT_EQ(radicle_nif_skin_copy_bone(nif.raw, 1, &request, &result), RADICLE_STATUS_INVALID_ARGUMENT);
    expect_no_edit(result);
  }
  radicle_nif_skin_edit_result result{};
  EXPECT_EQ(radicle_nif_skin_copy_bone(nif.raw, 1, nullptr, &result), RADICLE_STATUS_INVALID_ARGUMENT);
  expect_no_edit(result);
}

TEST(CApiNifSkinQuery, MirrorWeightsRewritesTheNegativeSideFromItsPositivePartners) {
  const auto bytes = mirror_file();
  NifHandle nif(bytes);
  const radicle_nif_skin_mirror_request request{0, 1, 0.001f, 0.0f};
  radicle_nif_skin_edit_result result{};
  ASSERT_EQ(radicle_nif_skin_mirror_weights(nif.raw, 1, &request, &result), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(result.report.mirrored, 2u);
  EXPECT_EQ(result.report.no_partner_vertex, 0u);
  EXPECT_EQ(result.skipped_count, 0u);
  NifHandle after(edited_bytes(result));
  free_edit(result);
  const auto slots = read_slots(after.raw);
  ASSERT_EQ(slots.bones.size(), 16u);
  EXPECT_EQ(slots.bones[0], 1);
  EXPECT_FLOAT_EQ(slots.weights[0], 1.0f);
  EXPECT_EQ(slots.bones[8], 1);
  EXPECT_FLOAT_EQ(slots.weights[8], 0.75f);
  EXPECT_EQ(slots.bones[9], 0);
  EXPECT_FLOAT_EQ(slots.weights[9], 0.25f);
}

TEST(CApiNifSkinQuery, MirrorWeightsRefusesBadArgumentsAndAnEditThatWritesNothing) {
  const auto bytes = mirror_file();
  NifHandle nif(bytes);
  for (const auto& request :
       {radicle_nif_skin_mirror_request{3, 1, 0.001f, 0.0f}, radicle_nif_skin_mirror_request{0, 1, 0.0f, 0.0f},
        radicle_nif_skin_mirror_request{0, 2, 0.001f, 0.0f}, radicle_nif_skin_mirror_request{2, 1, 0.001f, 0.0f}}) {
    radicle_nif_skin_edit_result result{};
    EXPECT_EQ(radicle_nif_skin_mirror_weights(nif.raw, 1, &request, &result), RADICLE_STATUS_INVALID_ARGUMENT);
    expect_no_edit(result);
  }
}

TEST(CApiNifSkinQuery, SkinEditsNeverPairABoneIndexAboveThe255ASlotCanHold) {
  nif_fixture::Writer writer;
  append_vertex(writer, -1, 0, 0, {k_half, k_half, 0, 0}, {2, 1, 0, 0});
  append_vertex(writer, 1, 0, 0, {k_half, k_half, 0, 0}, {1, 2, 0, 0});
  append_vertex(writer, -1, 1, 0, {k_one, 0, 0, 0}, {0, 0, 0, 0});
  append_vertex(writer, 1, 1, 0, {k_one, 0, 0, 0}, {0, 0, 0, 0});
  std::vector<std::int32_t> refs(257, 5);
  refs.front() = 3;
  refs.back() = 4;
  const nif_fixture::BoneFixture identity{"", {0.0f, 0.0f, 0.0f}, 0.0f,
                                          {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f},
                                          {0.0f, 0.0f, 0.0f}, 1.0f};
  const std::vector<nif_fixture::Block> blocks{
      nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1}),
      nif_fixture::shape_block("BSTriShape", 1, fo4::nif::Transform{}, nif_fixture::k_full | nif_fixture::k_has_skin,
                               28, 2, -1, -1, writer.bytes(), {0, 1, 2, 1, 3, 2}),
      nif_fixture::skin_instance_block(0, 6, refs),
      nif_fixture::node_block("NiNode", 2, fo4::nif::Transform{}, {}),
      nif_fixture::node_block("NiNode", 3, fo4::nif::Transform{}, {}),
      nif_fixture::node_block("NiNode", 4, fo4::nif::Transform{}, {}),
      nif_fixture::bone_data_block(std::vector<nif_fixture::BoneFixture>(257, identity)),
  };
  const auto bytes = nif_fixture::build_nif({"root", "body", "Arm_L", "Arm_R", "Spine"}, blocks, {0});
  NifHandle nif(bytes);

  const radicle_nif_skin_copy_request copy{0, 256, 0};
  radicle_nif_skin_edit_result copied{};
  EXPECT_EQ(radicle_nif_skin_copy_bone(nif.raw, 1, &copy, &copied), RADICLE_STATUS_INVALID_ARGUMENT);
  expect_no_edit(copied);

  const radicle_nif_skin_mirror_request mirror{0, 1, 0.001f, 0.0f};
  radicle_nif_skin_edit_result mirrored{};
  ASSERT_EQ(radicle_nif_skin_mirror_weights(nif.raw, 1, &mirror, &mirrored), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(mirrored.report.mirrored, 1u);
  EXPECT_EQ(mirrored.report.no_partner_bone, 1u);
  ASSERT_EQ(mirrored.skipped_count, 1u);
  EXPECT_STREQ(mirrored.skipped[0], "Arm_L");
  free_edit(mirrored);
}

TEST(CApiNifSkinQuery, UvWriteReplacesTheFirstChannelAndRefusesWhatTheShapeCannotHold) {
  const auto bytes = nif_fixture::full_nif();
  NifHandle nif(bytes);
  const std::array<float, 4> uvs{0.25f, 0.75f, 0.75f, 0.25f};
  uint8_t* edited = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_nif_shape_uv_write(nif.raw, 1, 0, uvs.data(), 2, &edited, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  const std::vector<std::byte> out(reinterpret_cast<const std::byte*>(edited),
                                   reinterpret_cast<const std::byte*>(edited) + size);
  radicle_free_bytes(edited);
  NifHandle after(out);
  float* values = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_nif_shape_uvs(after.raw, 0, &values, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 4u);
  for (size_t i = 0; i < 4; ++i) EXPECT_NEAR(values[i], uvs[i], 1e-3f) << i;
  radicle_free_floats(values);

  ASSERT_EQ(radicle_nif_shape_uvs2(after.raw, 0, &values, &count), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(count, 0u);
  radicle_free_floats(values);
  EXPECT_NE(radicle_nif_shape_uvs2(after.raw, 99, &values, &count), RADICLE_STATUS_OK);

  EXPECT_EQ(radicle_nif_shape_uv_write(nif.raw, 1, 1, uvs.data(), 2, &edited, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_shape_uv_write(nif.raw, 1, 0, uvs.data(), 1, &edited, &size), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_nif_shape_uv_write(nif.raw, 1, 2, uvs.data(), 2, &edited, &size), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_nif_shape_uv_write(nif.raw, 0, 0, uvs.data(), 2, &edited, &size), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_nif_shape_uv_write(nif.raw, 1, 0, nullptr, 2, &edited, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(edited, nullptr);
  EXPECT_EQ(size, 0u);
}

TEST(CApiNifSkinQuery, VerifyChecksListEveryCheckAndAgreeWithTheTextReportOnTheFailureCount) {
  const auto path = std::filesystem::temp_directory_path() / "radicle_verify_checks.nif";
  fo4::capi_test::write_bytes_file(path, nif_fixture::full_nif());
  const auto utf8 = path.string();
  char** names = nullptr;
  char** failures = nullptr;
  uint8_t* fixable = nullptr;
  size_t count = 0;
  const auto status = radicle_nif_verify_file_checks(utf8.c_str(), &names, &failures, &fixable, &count);
  ASSERT_EQ(status, RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_GT(count, 0u);
  size_t failed = 0;
  for (size_t i = 0; i < count; ++i) {
    EXPECT_NE(std::string(names[i]), "");
    if (*failures[i] != '\0') ++failed;
  }
  radicle_free_string_array(names, count);
  radicle_free_string_array(failures, count);
  radicle_free_bytes(fixable);

  uint8_t* text = nullptr;
  size_t text_size = 0;
  size_t text_failed = 0;
  ASSERT_EQ(radicle_nif_verify_file_text(utf8.c_str(), &text, &text_size, &text_failed), RADICLE_STATUS_OK);
  radicle_free_bytes(text);
  EXPECT_EQ(failed, text_failed);
  std::filesystem::remove(path);
}

TEST(CApiNifSkinQuery, VerifyChecksRefuseAMissingFileAndNullArguments) {
  char** names = nullptr;
  char** failures = nullptr;
  uint8_t* fixable = nullptr;
  size_t count = 0;
  EXPECT_NE(radicle_nif_verify_file_checks("no/such/file.nif", &names, &failures, &fixable, &count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(names, nullptr);
  EXPECT_EQ(radicle_nif_verify_file_checks(nullptr, &names, &failures, &fixable, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifSkinQuery, VerifyChecksReportAnUnreadablePathAsAnIoError) {
  char** names = nullptr;
  char** failures = nullptr;
  uint8_t* fixable = nullptr;
  size_t count = 0;
  EXPECT_EQ(radicle_nif_verify_file_checks(".", &names, &failures, &fixable, &count), RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(names, nullptr);
  EXPECT_EQ(count, 0u);
}

TEST(CApiNifSkinQuery, JsonRepliesCarryTheFieldsTheEditorReads) {
  const auto bytes = triangle_file();
  NifHandle nif(bytes);
  const auto take = [](radicle_status status, uint8_t* out, size_t size) {
    EXPECT_EQ(status, RADICLE_STATUS_OK) << radicle_last_error();
    const std::string text(reinterpret_cast<const char*>(out), size);
    radicle_free_bytes(out);
    return nlohmann::json::parse(text, nullptr, false);
  };
  uint8_t* out = nullptr;
  size_t size = 0;

  auto status = radicle_nif_skin_influences_json(nif.raw, 1, 1, &out, &size);
  const auto vertex = take(status, out, size);
  EXPECT_EQ(vertex.at("bones"), nlohmann::json::array({"Spine", "Arm"}));
  EXPECT_EQ(vertex.at("influences").at(0).at("name"), "Spine");

  status = radicle_nif_skin_influenced_by_json(nif.raw, 1, 1, 0.01f, &out, &size);
  const auto bone = take(status, out, size);
  EXPECT_EQ(bone.at("bone_name"), "Arm");
  EXPECT_EQ(bone.at("vertices"), nlohmann::json::array({0}));

  status = radicle_nif_skin_report_json(nif.raw, 1, &out, &size);
  const auto report = take(status, out, size);
  EXPECT_TRUE(report.at("ok").is_boolean());
  EXPECT_EQ(report.at("findings").size(),
            report.at("errors").get<std::size_t>() + report.at("warnings").get<std::size_t>());

  EXPECT_NE(radicle_nif_skin_influences_json(nif.raw, 1, 3, &out, &size), RADICLE_STATUS_OK);
  EXPECT_NE(radicle_nif_skin_report_json(nif.raw, 0, &out, &size), RADICLE_STATUS_OK);
  // Sentinels: the refused call must clear both outputs itself.
  out = reinterpret_cast<uint8_t*>(1);
  size = 1;
  EXPECT_EQ(radicle_nif_skin_binding_json(nif.raw, nullptr, "", nullptr, &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out, nullptr);
  EXPECT_EQ(size, 0u);
  EXPECT_NE(radicle_nif_skin_binding_json(nif.raw, nullptr, "missing_skeleton.hkx", nullptr, &out, &size),
            RADICLE_STATUS_OK);
  EXPECT_EQ(out, nullptr);
}

}  // namespace part_test_c_api_nif_skin_query
