#include "fo4/nif/nif_write.hpp"
#include "nif_studio_fixtures.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace test_c_api_nif_studio_ops {

using namespace nif_studio_fixture;

namespace {

const std::vector<std::uint16_t> k_sound{0, 1, 2};
const std::vector<std::uint16_t> k_repeated{0, 1, 1};

nif_fixture::Block tri_shape(std::int32_t name, const std::vector<std::uint16_t>& tris) {
  nif_fixture::Writer writer;
  for (const auto& point : k_body_points) {
    for (const float value : point) writer.f32(value);
    writer.f32(0.0f);
  }
  return nif_fixture::shape_block("BSTriShape", name, fo4::nif::Transform{}, nif_fixture::k_full, 16, -1, -1, -1, writer.bytes(), tris);
}

std::vector<std::byte> pair_file(const std::vector<std::uint16_t>& first, const std::vector<std::uint16_t>& second) {
  return nif_fixture::build_nif(
      {"root", "A", "B"},
      {nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1, 2}), tri_shape(1, first), tri_shape(2, second)}, {0});
}

std::vector<std::string> new_failures(const std::vector<std::byte>& candidate, const std::optional<std::vector<std::byte>>& baseline) {
  const fo4::test::TempDir dir("radicle_new_failures");
  std::string request = "{\"op\":\"new_failures\",\"folder\":" + quoted(dir.path);
  if (baseline) {
    const auto path = dir.path / "base.nif";
    fo4::capi_test::write_bytes_file(path, *baseline);
    request += ",\"baseline\":" + quoted(path);
  }
  request += "}";
  const Handle handle(candidate);
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  std::uint8_t* report = nullptr;
  std::size_t report_size = 0;
  EXPECT_EQ(radicle_nif_block_op_json(handle.nif, request.c_str(), &bytes, &size, &report, &report_size), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(bytes, nullptr);
  return parse_report(report, report_size).at("failures").get<std::vector<std::string>>();
}

bool names(const std::vector<std::string>& failures, const std::string& check) {
  for (const auto& failure : failures) {
    if (failure.rfind(check + ":", 0) == 0) return true;
  }
  return false;
}

}  // namespace

TEST(CApiNifStudioOps, NewFailuresIgnoreBlocksThatOnlyMovedAndStringsLeftBehind) {
  const auto shifted = nif_fixture::build_nif(
      {"root", "A", "B", "extra", "left over"},
      {nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1, 2, 3}),
       nif_fixture::node_block("NiNode", 3, fo4::nif::Transform{}, {}), tri_shape(1, k_repeated), tri_shape(2, k_sound)},
      {0});
  EXPECT_TRUE(new_failures(shifted, pair_file(k_repeated, k_sound)).empty());
}

TEST(CApiNifStudioOps, NewFailuresCountEveryFaultUnderACheck) {
  const auto one_bad = pair_file(k_repeated, k_sound);
  const auto both_bad = pair_file(k_repeated, k_repeated);
  const auto broken = new_failures(both_bad, one_bad);
  ASSERT_EQ(broken.size(), 1U);
  EXPECT_TRUE(names(broken, "no triangles name a vertex twice")) << broken.front();
  EXPECT_TRUE(new_failures(one_bad, both_bad).empty());
}

TEST(CApiNifStudioOps, NewFailuresWithoutABaselineGateStructureButNotLints) {
  EXPECT_FALSE(names(new_failures(pair_file(k_repeated, k_sound), std::nullopt), "no triangles name a vertex twice"));
  const auto two_parents = nif_fixture::build_nif(
      {"root", "A", "inner"},
      {nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1, 2}),
       nif_fixture::node_block("NiNode", 2, fo4::nif::Transform{}, {2}), tri_shape(1, k_sound)},
      {0});
  EXPECT_TRUE(names(new_failures(two_parents, std::nullopt), "each block is listed under one parent only"));
}

TEST(CApiNifStudioOps, NewFailuresRefuseAnUnverifiableFileEvenOverAnUnverifiableSource) {
  const fo4::test::TempDir dir("radicle_unverifiable");
  const std::vector<std::byte> junk(16, std::byte{0});
  const auto baseline = dir.path / "base.nif";
  fo4::capi_test::write_bytes_file(baseline, junk);
  const auto report = fo4::nif::verify_nif_bytes(junk, dir.path);
  EXPECT_TRUE(names(fo4::nif::new_verify_failures(report, baseline), "header parses"));
}

TEST(CApiNifStudioOps, SkinToolOpsReadFilesAndReturnBytesOnlyWhenAVertexMoves) {
  const Studio studio;
  const Handle handle(shape_file("Body", k_body_points));
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  std::uint8_t* report = nullptr;
  std::size_t report_size = 0;
  const auto run = [&](const std::string& request) {
    return radicle_nif_block_op_json(handle.nif, request.c_str(), &bytes, &size, &report, &report_size);
  };
  ASSERT_EQ(run("{\"op\":\"osd_read\",\"path\":" + quoted(studio.osd) + "}"), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(size, 0U);
  EXPECT_EQ(parse_report(report, report_size).at("sets")[0].at("name"), "Lift");

  const auto apply = "{\"op\":\"osd_apply\",\"block\":1,\"data_set\":\"Lift\",\"osd_path\":" + quoted(studio.osd);
  ASSERT_EQ(run(apply + ",\"weight\":0}"), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(size, 0U);
  EXPECT_EQ(parse_report(report, report_size).at("moved"), 0);
  ASSERT_EQ(run(apply + ",\"weight\":1}"), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(parse_report(report, report_size).at("moved"), 3);
  EXPECT_EQ(verts_of(take_bytes(bytes, size))[2], verts_of(shape_file("Body", k_body_points))[2] + 1.0f);

  EXPECT_EQ(run(apply + ",\"weight\":2}"), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifStudioOps, SegmentSsfRefusesAShapeWithoutSegments) {
  const Handle handle(shape_file("Body", k_body_points));
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  std::uint8_t* report = nullptr;
  std::size_t report_size = 0;
  EXPECT_EQ(radicle_nif_block_op_json(handle.nif, "{\"op\":\"segment_ssf\",\"block\":1}", &bytes, &size, &report, &report_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bytes, nullptr);
}

TEST(CApiNifStudioOps, SkinEditOpRefusesOtherKindsAndUnskinnedShapes) {
  const Handle handle(shape_file("Body", k_body_points));
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  std::uint8_t* report = nullptr;
  std::size_t report_size = 0;
  for (const auto* request : {"{\"op\":\"skin_edit\",\"kind\":\"set_influences\",\"block\":1}",
                              "{\"op\":\"skin_edit\",\"kind\":\"copy_bone\",\"block\":1,\"from_bone\":0,\"to_bone\":1}",
                              "{\"op\":\"skin_edit\",\"kind\":\"mirror_weights\",\"block\":1,\"lane\":3}"}) {
    EXPECT_NE(radicle_nif_block_op_json(handle.nif, request, &bytes, &size, &report, &report_size), RADICLE_STATUS_OK) << request;
    EXPECT_EQ(bytes, nullptr);
  }
}

}  // namespace test_c_api_nif_studio_ops
