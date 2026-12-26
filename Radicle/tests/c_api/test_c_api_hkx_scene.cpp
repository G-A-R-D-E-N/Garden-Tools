#include "c_api_test_common.hpp"
#include "fo4/c_api_hkx_edit.h"
#include "fo4/io/path_text.hpp"
#include "hkx_clip_fixture.hpp"
#include "temp_data_dir.hpp"

#include <nlohmann/json.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace part_test_c_api_hkx_scene {
using namespace fo4::test::hkx;
using fo4::capi_test::as_u8;
using Json = nlohmann::json;

namespace {

struct Out {
  uint8_t* data{nullptr};
  size_t size{0};
  ~Out() { radicle_free_bytes(data); }
  Json json() const { return data ? Json::parse(std::string(reinterpret_cast<const char*>(data), size)) : Json(); }
};

std::vector<std::byte> raw(std::string_view text) {
  const auto* first = reinterpret_cast<const std::byte*>(text.data());
  return {first, first + text.size()};
}

Json save_report(const std::string& buffer_uri, fo4::test::TempDataDir& dir) {
  dir.write("anim/clip.gltf",
            raw(R"({"asset":{"version":"2.0"},"buffers":[{"uri":")" + buffer_uri + R"(","byteLength":4}]})"), 0);
  const auto source = clip_packfile(true);
  const auto gltf = fo4::io::utf8(dir.path() / "anim" / "clip.gltf");
  Out bytes;
  Out report;
  EXPECT_EQ(radicle_hkx_gltf_save(as_u8(source), source.size(), as_u8(source), source.size(), gltf.c_str(), nullptr,
                                  &bytes.data, &bytes.size, &report.data, &report.size),
            RADICLE_STATUS_OK);
  EXPECT_EQ(bytes.data, nullptr);
  return report.json();
}

}  // namespace

TEST(CApiHkxScene, GltfExportWritesAGlbAndRefusesAnAdditiveClip) {
  const auto source = clip_packfile(true, {-1, 0, 1}, true, 2, 0);
  Out glb;
  Out report;
  ASSERT_EQ(radicle_hkx_gltf_export(as_u8(source), source.size(), as_u8(source), source.size(), nullptr, &glb.data,
                                    &glb.size, &report.data, &report.size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto reply = report.json();
  ASSERT_TRUE(reply["ok"].get<bool>()) << reply.dump();
  EXPECT_EQ(reply["report"]["animated"], 2);
  EXPECT_EQ(reply["report"]["frames"], 2);
  EXPECT_EQ(reply["report"]["annotations_written"], 2);
  EXPECT_EQ(reply["report"]["float_tracks"], 1);
  ASSERT_GT(glb.size, 4U);
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(glb.data), 4), "glTF");

  const auto additive = clip_packfile(true);
  Out none;
  Out refused;
  ASSERT_EQ(radicle_hkx_gltf_export(as_u8(additive), additive.size(), as_u8(additive), additive.size(), nullptr,
                                    &none.data, &none.size, &refused.data, &refused.size),
            RADICLE_STATUS_OK);
  EXPECT_EQ(none.data, nullptr);
  EXPECT_EQ(refused.json()["error"], "HkxGltfExport");
  EXPECT_NE(refused.json()["message"].get<std::string>().find("AdditiveClip"), std::string::npos);
}

TEST(CApiHkxScene, SceneJsonCountsObjectsAndSaysTheMetadataIsNotDecoded) {
  const auto source = clip_packfile(true);
  Out out;
  ASSERT_EQ(radicle_hkx_scene_json(as_u8(source), source.size(), &out.data, &out.size), RADICLE_STATUS_OK);
  const auto scene = out.json();
  EXPECT_GT(scene["object_count"].get<std::size_t>(), 0U);
  EXPECT_TRUE(scene["variants"].is_array());
  EXPECT_FALSE(scene["metadata"]["decoded"].get<bool>());

  Out refused;
  const auto junk = raw("not a packfile");
  EXPECT_NE(radicle_hkx_scene_json(as_u8(junk), junk.size(), &refused.data, &refused.size), RADICLE_STATUS_OK);
  EXPECT_EQ(refused.data, nullptr);
}

TEST(CApiHkxScene, GltfSaveReadsBuffersBesideTheGltfOnlyAndReportsAnImportRefusal) {
  fo4::test::TempDataDir dir;
  dir.write("anim/inside.bin", std::vector<std::byte>(4, std::byte{0}), 0);
  dir.write("outside.bin", std::vector<std::byte>(4, std::byte{0}), 0);

  const auto inside = save_report("inside.bin", dir);
  EXPECT_EQ(inside["ok"], false);
  EXPECT_EQ(inside["error"], "HkxGltfImport");
  EXPECT_EQ(inside["message"].get<std::string>().rfind("NoSkin", 0), 0U) << inside["message"];

  const auto outside = save_report("../outside.bin", dir);
  EXPECT_EQ(outside["error"], "HkxGltfImport");
  EXPECT_NE(outside["message"].get<std::string>().rfind("NoSkin", 0), 0U) << outside["message"];
}

}  // namespace part_test_c_api_hkx_scene
