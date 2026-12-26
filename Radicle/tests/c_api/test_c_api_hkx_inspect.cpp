#include "c_api_test_common.hpp"
#include "fo4/c_api_hkx_inspect.h"
#include "hkx_behavior_graph_fixture.hpp"
#include "hkx_clip_fixture.hpp"
#include "temp_data_dir.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace part_test_c_api_hkx_inspect {
using Json = nlohmann::json;
using fo4::capi_test::as_u8;

namespace {

struct Out {
  uint8_t* data{nullptr};
  size_t size{0};
  ~Out() { radicle_free_bytes(data); }
  Json json() const { return data ? Json::parse(std::string(reinterpret_cast<const char*>(data), size)) : Json(); }
};

std::vector<std::byte> junk() {
  const std::string_view text = "not an hkx";
  const auto* first = reinterpret_cast<const std::byte*>(text.data());
  return {first, first + text.size()};
}

}  // namespace

TEST(CApiHkxInspect, ListsObjectsLooksOneUpAndWalksTheTree) {
  const auto bytes = fo4::test::hkx::behavior_graph_packfile();

  Out list;
  ASSERT_EQ(radicle_hkx_inspect_objects(as_u8(bytes), bytes.size(), "hkbStateMachine", 0, 0, &list.data, &list.size),
            RADICLE_STATUS_OK);
  ASSERT_FALSE(list.json()["objects"].empty());
  const std::size_t machine = list.json()["objects"][0]["index"].get<std::size_t>();
  const std::size_t total = list.json()["object_count"].get<std::size_t>();

  Out one;
  ASSERT_EQ(radicle_hkx_inspect_object(as_u8(bytes), bytes.size(), machine, 1, &one.data, &one.size), RADICLE_STATUS_OK);
  EXPECT_EQ(one.json()["object"], machine);
  EXPECT_EQ(one.json()["fields"].size(), 1u);
  EXPECT_GT(one.json()["field_total"].get<std::size_t>(), 1u);
  EXPECT_EQ(one.json()["truncated"], true);
  EXPECT_EQ(one.json()["signature"].get<std::string>().substr(0, 2), "0x");

  Out missing;
  EXPECT_EQ(radicle_hkx_inspect_object(as_u8(bytes), bytes.size(), total, 0, &missing.data, &missing.size),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(missing.data, nullptr);

  Out tree;
  ASSERT_EQ(radicle_hkx_object_tree(as_u8(bytes), bytes.size(), 0, 1, &tree.data, &tree.size), RADICLE_STATUS_OK);
  EXPECT_EQ(tree.json()["nodes"].size(), 1u);
  EXPECT_EQ(tree.json()["truncated"], true);

  Out usage;
  ASSERT_EQ(radicle_hkx_symbol_usage(as_u8(bytes), bytes.size(), 2, &usage.data, &usage.size), RADICLE_STATUS_OK);
  EXPECT_EQ(usage.json()["graph_name"], "TestGraph");
  EXPECT_EQ(usage.json()["events"].size(), 2u);
  EXPECT_EQ(usage.json()["event_total"], 3);
}

TEST(CApiHkxInspect, AnUnreadablePackfileIsReportedByDiagnosticsAndRefusedElsewhere) {
  const auto bytes = junk();

  Out report;
  ASSERT_EQ(radicle_hkx_packfile_diagnostics(as_u8(bytes), bytes.size(), &report.data, &report.size), RADICLE_STATUS_OK);
  EXPECT_EQ(report.json()["readable"], false);
  EXPECT_EQ(report.json()["issues"].size(), 1u);

  Out repack;
  ASSERT_EQ(radicle_hkx_repack_check(as_u8(bytes), bytes.size(), &repack.data, &repack.size), RADICLE_STATUS_OK);
  EXPECT_EQ(repack.json()["verdict"], "read_failed");
  EXPECT_EQ(repack.json()["model_equal"], false);

  Out tree;
  EXPECT_EQ(radicle_hkx_object_tree(as_u8(bytes), bytes.size(), 0, 0, &tree.data, &tree.size), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(tree.data, nullptr);
}

TEST(CApiHkxInspect, SummaryRendersTheSkeletonClipAndBindingAndRefusesAnUnreadableFile) {
  const auto bytes = fo4::test::hkx::clip_packfile(true);

  Out summary;
  ASSERT_EQ(radicle_hkx_summary(as_u8(bytes), bytes.size(), 0, &summary.data, &summary.size), RADICLE_STATUS_OK);
  EXPECT_EQ(summary.json()["summary"],
            "objects 3\n"
            "skeleton Rig bones 3\n"
            "bone 0 Root parent -1\n"
            "bone 1 Spine parent 0\n"
            "bone 2 Head parent 1\n"
            "clips 1\n"
            "clip hkaInterleavedUncompressedAnimation kind interleaved duration 1.0000"
            " frames 2 tracks 2 annotations 2\n"
            "undecoded 0\n"
            "bindings 1\n"
            "binding Rig\n");
  EXPECT_EQ(summary.json()["bone_total"], 3);
  EXPECT_EQ(summary.json()["truncated"], false);

  Out capped;
  ASSERT_EQ(radicle_hkx_summary(as_u8(bytes), bytes.size(), 1, &capped.data, &capped.size), RADICLE_STATUS_OK);
  const auto text = capped.json()["summary"].get<std::string>();
  EXPECT_NE(text.find("skeleton Rig bones 3\nbone 0 Root parent -1\nclips 1\n"), std::string::npos) << text;
  EXPECT_EQ(capped.json()["bone_total"], 3);
  EXPECT_EQ(capped.json()["truncated"], true);

  const auto unreadable = junk();
  Out refused;
  EXPECT_EQ(radicle_hkx_summary(as_u8(unreadable), unreadable.size(), 0, &refused.data, &refused.size),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(refused.data, nullptr);
  EXPECT_EQ(radicle_hkx_summary(nullptr, 0, 0, &refused.data, &refused.size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiHkxInspect, SearchAndAuditWalkAFolderAndCountWhatTheyCannotRead) {
  fo4::test::TempDataDir dir;
  dir.write("a/graph.hkx", fo4::test::hkx::behavior_graph_packfile(), 0);
  dir.write("junk.HKX", junk(), 0);
  dir.write("notes.txt", junk(), 0);
  const std::string root = dir.path().string();

  Out hits;
  ASSERT_EQ(radicle_hkx_search(root.c_str(), " Wave ", 0, &hits.data, &hits.size), RADICLE_STATUS_OK);
  EXPECT_EQ(hits.json()["query"], "Wave");
  EXPECT_EQ(hits.json()["file_count"], 2);
  EXPECT_EQ(hits.json()["skipped"], 1);
  EXPECT_GE(hits.json()["hit_count"].get<std::size_t>(), 1u);

  Out capped;
  ASSERT_EQ(radicle_hkx_search(root.c_str(), "a", 1, &capped.data, &capped.size), RADICLE_STATUS_OK);
  EXPECT_EQ(capped.json()["hit_count"], 1);
  EXPECT_EQ(capped.json()["truncated"], true);

  fo4::test::TempDataDir clips;
  const auto skeleton = fo4::test::hkx::clip_packfile(true);
  clips.write("clip.hkx", skeleton, 0);
  clips.write("junk.hkx", junk(), 0);
  const std::string animations = clips.path().string();

  Out audit;
  ASSERT_EQ(radicle_hkx_audit_channels(as_u8(skeleton), skeleton.size(), animations.c_str(), 0, &audit.data, &audit.size),
            RADICLE_STATUS_OK);
  EXPECT_EQ(audit.json()["skeleton"], "Rig");
  EXPECT_EQ(audit.json()["audited"], 1);
  EXPECT_EQ(audit.json()["skipped"], 1);
  EXPECT_EQ(audit.json()["skipped_files"].size(), 1u);

  Out absent;
  const std::string missing = (dir.path() / "no-such-folder").string();
  EXPECT_EQ(radicle_hkx_search(missing.c_str(), "a", 0, &absent.data, &absent.size), RADICLE_STATUS_NOT_FOUND);
}

}  // namespace part_test_c_api_hkx_inspect
