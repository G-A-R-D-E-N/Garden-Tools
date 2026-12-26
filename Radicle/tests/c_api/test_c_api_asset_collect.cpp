#include "fo4/c_api.h"
#include "fo4/c_api_archive_ops.h"
#include "fo4/io/path_text.hpp"
#include "plugin_bytes.hpp"
#include "temp_dir.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using nlohmann::json;
namespace fs = std::filesystem;

void put(const fs::path& path, const void* data, std::size_t size) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
}

std::vector<std::byte> three_model_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(3);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "STAT", 0);
  const auto present = fo4::test::begin_record(out, "STAT", 0, 0x000800);
  fo4::test::write_subrecord(out, "MODL", std::string_view{"Props\\here.nif\0", 15});
  fo4::test::end_record(out, present);
  const auto absent = fo4::test::begin_record(out, "STAT", 0, 0x000801);
  fo4::test::write_subrecord(out, "MODL", std::string_view{"Props\\gone.nif\0", 15});
  fo4::test::end_record(out, absent);
  const auto unresolved = fo4::test::begin_record(out, "STAT", 0, 0x000802);
  fo4::test::write_subrecord(out, "MODL", std::string_view{"Props\\lost.nif\0", 15});
  fo4::test::end_record(out, unresolved);
  fo4::test::end_group(out, group);
  return out.bytes;
}

}  // namespace

TEST(CApiAssetCollect, ListsThePluginsOwnLooseFilesForPackingAndWritesNothing) {
  fo4::test::TempDir temp("radicle_collect_plugin");
  const auto mod = temp.path / "mod";
  const auto other = temp.path / "other";
  const auto bytes = three_model_plugin();
  put(mod / "Mod.esp", bytes.data(), bytes.size());
  put(mod / "meshes/props/here.nif", "mesh", 4);
  put(other / "meshes/props/gone.nif", "mesh", 4);

  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(fo4::io::utf8(mod / "Mod.esp").c_str(), &plugin), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto request =
      json{{"pluginFolder", fo4::io::utf8(mod)}, {"roots", json::array({fo4::io::utf8(other)})}}.dump();
  uint8_t* out = nullptr;
  size_t size = 0;
  const auto status = radicle_asset_collect_plugin(plugin, request.c_str(), &out, &size);
  radicle_plugin_destroy(plugin);
  ASSERT_EQ(status, RADICLE_STATUS_OK) << radicle_last_error();
  const auto report = json::parse(std::string(reinterpret_cast<const char*>(out), size));
  radicle_free_bytes(out);

  EXPECT_EQ(report.at("plugin"), "Mod.esp");
  EXPECT_EQ(report.at("nativeRecords"), 3);
  EXPECT_EQ(report.at("packable"), 1);
  EXPECT_EQ(report.at("outsidePluginFolder"), 1);
  EXPECT_EQ(report.at("outsideAssets").at(0).at("path"), "meshes/props/gone.nif");
  EXPECT_EQ(report.at("pack").size(), 1u);
  EXPECT_EQ(report.at("missing"), 1);
  EXPECT_EQ(report.at("missingAssets").at(0).at("recordCount"), 1);
  EXPECT_EQ(report.at("pack").at(0).at("relativePath"), "meshes/props/here.nif");
  EXPECT_EQ(report.at("mainArchive").at("name"), "Mod - Main.ba2");
  EXPECT_EQ(report.at("mainArchive").at("entries"), 1);
  std::size_t files = 0;
  for (const auto& entry : fs::recursive_directory_iterator(temp.path)) files += entry.is_regular_file() ? 1 : 0;
  EXPECT_EQ(files, 3u);
}
