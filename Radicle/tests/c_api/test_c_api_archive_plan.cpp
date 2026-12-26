#include "fo4/archive/ba2_mod_export.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include "fo4/audio/sound_container.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_archive_ops.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_sound.h"
#include "fo4/io/atomic_write.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/texture/dds.hpp"
#include "temp_dir.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <vector>

namespace {

using nlohmann::json;
namespace fs = std::filesystem;

std::string take_text(uint8_t* bytes, size_t size) {
  std::string out;
  if (bytes != nullptr && size != 0) out.assign(reinterpret_cast<const char*>(bytes), size);
  radicle_free_bytes(bytes);
  return out;
}

std::string g_export_error;

void write_text(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  const auto* begin = reinterpret_cast<const std::byte*>(text.data());
  fo4::io::write_file_atomic(path, std::vector<std::byte>(begin, begin + text.size()));
}

std::string classify(const char* path) {
  const char* category = nullptr;
  EXPECT_EQ(radicle_asset_classify_path(path, &category), RADICLE_STATUS_OK) << radicle_last_error();
  return category == nullptr ? std::string{} : std::string(category);
}

bool matches(const char* path, const char* filter, const char* mode) {
  int32_t out = -1;
  EXPECT_EQ(radicle_ba2_path_matches(path, filter, mode, &out), RADICLE_STATUS_OK) << radicle_last_error();
  return out == 1;
}

json collect(const json& sources, const std::string& root, radicle_status expected = RADICLE_STATUS_OK) {
  uint8_t* bytes = nullptr;
  size_t size = 0;
  const auto text = sources.dump();
  EXPECT_EQ(radicle_ba2_collect_pack_sources(text.c_str(), root.empty() ? nullptr : root.c_str(), &bytes, &size), expected)
      << radicle_last_error();
  const auto out = take_text(bytes, size);
  return out.empty() ? json{} : json::parse(out);
}

json export_call(radicle_status (*call)(const char*, uint8_t**, size_t*), const json& request,
                 radicle_status expected = RADICLE_STATUS_OK) {
  uint8_t* bytes = nullptr;
  size_t size = 0;
  const auto text = request.dump();
  EXPECT_EQ(call(text.c_str(), &bytes, &size), expected) << radicle_last_error();
  g_export_error = radicle_last_error();
  const auto out = take_text(bytes, size);
  return out.empty() ? json{} : json::parse(out);
}

json export_request(const fs::path& dir, const std::string& mod_name) {
  const auto source = dir / "src";
  fs::create_directories(source);
  write_text(source / "Mod.esp", "plugin");
  write_text(source / "a.nif", "mesh");
  write_text(source / "b.dds", "dds");
  write_text(source / "c.png", "png");
  return json{{"modName", mod_name},
              {"outputDir", (dir / "out").string()},
              {"plugins", json::array({json{{"name", "Mod.esp"}, {"sourcePath", (source / "Mod.esp").string()}}})},
              {"assets", json::array({json{{"sourcePath", (source / "a.nif").string()}, {"relativePath", "meshes/a.nif"}},
                                      json{{"sourcePath", (source / "b.dds").string()}, {"relativePath", "textures/b.dds"}},
                                      json{{"sourcePath", (source / "c.png").string()}, {"relativePath", "textures/c.png"}}})}};
}

std::vector<std::byte> minimal_wav() {
  fo4::audio::SoundPcm pcm;
  pcm.sample_rate = 16000;
  pcm.channels = 1;
  pcm.bits_per_sample = 16;
  pcm.pcm.resize(1600 * 2, std::byte{0x10});
  return fo4::audio::encode_wav(pcm);
}

radicle_status resolve(radicle_ba2_kind kind, uint32_t version, const char* mode, int32_t compress, int32_t share,
                       uint64_t split_mb, radicle_ba2_pack_options* options, radicle_ba2_compression* file_compression) {
  const radicle_ba2_pack_settings settings{kind, version, mode, compress, share, split_mb};
  return radicle_ba2_resolve_pack_options(&settings, options, file_compression);
}

}  // namespace

TEST(CApiArchivePlan, ClassifiesAssetPathsByExtensionAndFomodFolder) {
  EXPECT_EQ(classify("meshes/props/crate.nif"), "nif");
  EXPECT_EQ(classify("Meshes\\Props\\Crate.TRI"), "nif");
  EXPECT_EQ(classify("interface/hud.swf"), "swf");
  EXPECT_EQ(classify("textures/a.dds"), "textures");
  EXPECT_EQ(classify("textures/a.png"), "textures");
  EXPECT_EQ(classify("materials/a.bgsm"), "materials");
  EXPECT_EQ(classify("materials/a.bgem"), "materials");
  EXPECT_EQ(classify("sound/fx/a.xwm"), "audio");
  EXPECT_EQ(classify("sound/voice/a.fuz"), "audio");
  EXPECT_EQ(classify("meshes/a.hkx"), "hkx");
  EXPECT_EQ(classify("scripts/a.pex"), "scripts");
  EXPECT_EQ(classify("Mod - Main.ba2"), "ba2");
  EXPECT_EQ(classify("fomod/ModuleConfig.xml"), "fomod");
  EXPECT_EQ(classify("Pack/FOMOD/images/a.dds"), "fomod");
  EXPECT_EQ(classify("readme"), "other");
  EXPECT_EQ(classify("textures.d/readme"), "other");
  EXPECT_EQ(classify(".nif"), "other");
  const char* category = nullptr;
  EXPECT_EQ(radicle_asset_classify_path(nullptr, &category), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiArchivePlan, ResolvesPackOptionsAndRejectsBadSettings) {
  radicle_ba2_pack_options options{};
  radicle_ba2_compression file_compression = RADICLE_BA2_COMPRESS_STORED;
  ASSERT_EQ(resolve(RADICLE_BA2_GENERAL, 0, nullptr, 1, 0, 0, &options, &file_compression), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(options.kind, RADICLE_BA2_GENERAL);
  EXPECT_EQ(options.version, 1u);
  EXPECT_EQ(options.compress, 1);
  EXPECT_EQ(options.share_data, 0);
  EXPECT_EQ(options.split_bytes, 0u);
  EXPECT_EQ(file_compression, RADICLE_BA2_COMPRESS_AUTO);

  ASSERT_EQ(resolve(RADICLE_BA2_TEXTURE, 8, "ALL", 1, 1, 2, &options, &file_compression), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(options.kind, RADICLE_BA2_TEXTURE);
  EXPECT_EQ(options.version, 8u);
  EXPECT_EQ(options.share_data, 1);
  EXPECT_EQ(options.split_bytes, uint64_t{2} << 20);
  EXPECT_EQ(file_compression, RADICLE_BA2_COMPRESS_DEFLATE);

  ASSERT_EQ(resolve(RADICLE_BA2_GENERAL, 7, "none", 1, 0, 0, &options, &file_compression), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(options.compress, 0);
  EXPECT_EQ(file_compression, RADICLE_BA2_COMPRESS_STORED);

  EXPECT_EQ(resolve(RADICLE_BA2_GENERAL, 2, nullptr, 1, 0, 0, &options, &file_compression), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(resolve(RADICLE_BA2_GENERAL, 1, "zip", 1, 0, 0, &options, &file_compression), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(resolve(RADICLE_BA2_GENERAL, 1, nullptr, 1, 0, (uint64_t{1} << 20) + 1, &options, &file_compression),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(resolve(RADICLE_BA2_GENERAL, 1, nullptr, 1, 0, uint64_t{1} << 20, &options, &file_compression), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_ba2_resolve_pack_options(nullptr, &options, &file_compression), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiArchivePlan, NamesSplitParts) {
  const fs::path base = fs::path("out") / "Mod - Main.ba2";
  uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_ba2_split_path(base.string().c_str(), 0, &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(fs::path(take_text(bytes, size)), base);
  ASSERT_EQ(radicle_ba2_split_path(base.string().c_str(), 1, &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(fs::path(take_text(bytes, size)), fs::path("out") / "Mod - Main2.ba2");
  ASSERT_EQ(radicle_ba2_split_path(base.string().c_str(), 2, &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(fs::path(take_text(bytes, size)).filename().string(), "Mod - Main3.ba2");
}

TEST(CApiArchivePlan, MatchesPathsInSimpleWildcardAndRegexModes) {
  EXPECT_TRUE(matches("Meshes\\Gun01.nif", "GUN", "simple"));
  EXPECT_TRUE(matches("Meshes\\Gun01.nif", "  gun  ", nullptr));
  EXPECT_TRUE(matches("Meshes\\Gun01.nif", "meshes/gun", "simple"));
  EXPECT_TRUE(matches("meshes\\a.nif", "Meshes/*.nif", "wildcard"));
  EXPECT_TRUE(matches("meshes\\a.nif", "meshes\\*.nif", "wildcard"));
  EXPECT_FALSE(matches("textures\\meshes\\a.nif", "meshes/*.nif", "wildcard"));
  EXPECT_FALSE(matches("meshes\\a.nif.txt", "*.nif", "wildcard"));
  EXPECT_TRUE(matches("meshes\\a.nif", "meshes?a.nif", "wildcard"));
  EXPECT_TRUE(matches("anything", "", "wildcard"));
  EXPECT_TRUE(matches("meshes\\a.nif", "^meshes.+nif$", "regex"));
  int32_t out = 0;
  EXPECT_EQ(radicle_ba2_path_matches("a", "a", "glob", &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_ba2_path_matches("a", "a", "simple", nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiArchivePlan, FiltersArchiveEntriesWithOneMatcher) {
  fo4::test::TempDir temp("radicle_filter_entries");
  fo4::archive::Ba2Packer packer(fo4::archive::Ba2PackOptions{.kind = fo4::archive::Ba2Kind::general, .version = 1});
  const std::string payload = "data";
  for (const char* path : {"meshes\\a.nif", "meshes\\b.nif", "scripts\\c.pex"}) {
    packer.add(path, std::as_bytes(std::span<const char>(payload.data(), payload.size())));
  }
  const auto parts = packer.finish();
  ASSERT_EQ(parts.size(), 1u);
  const auto archive_path = temp.path / "filter.ba2";
  fo4::io::write_file_atomic(archive_path, parts[0].bytes);

  radicle_ba2* ba2 = nullptr;
  ASSERT_EQ(radicle_ba2_open(archive_path.string().c_str(), &ba2), RADICLE_STATUS_OK) << radicle_last_error();
  const auto filter = [&](const char* text, const char* mode, size_t limit, radicle_status expected = RADICLE_STATUS_OK) {
    uint8_t* bytes = nullptr;
    size_t size = 0;
    EXPECT_EQ(radicle_ba2_filter_entries(ba2, text, mode, limit, &bytes, &size), expected) << radicle_last_error();
    const auto out = take_text(bytes, size);
    return out.empty() ? json{} : json::parse(out);
  };

  const auto all = filter("", nullptr, 10);
  EXPECT_EQ(all["total"].get<size_t>(), 3u);
  EXPECT_EQ(all["indices"].size(), 3u);
  const auto nifs = filter("meshes/*.nif", "wildcard", 1);
  EXPECT_EQ(nifs["total"].get<size_t>(), 2u);
  EXPECT_EQ(nifs["indices"].size(), 1u);
  const auto none = filter("PEX", "simple", 0);
  EXPECT_EQ(none["total"].get<size_t>(), 1u);
  EXPECT_TRUE(none["indices"].empty());
  filter("x", "glob", 1, RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_ba2_close(ba2);
}

TEST(CApiArchivePlan, ListsTheAssetCategories) {
  uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_asset_categories(&bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto categories = json::parse(take_text(bytes, size));
  ASSERT_EQ(categories.size(), 10u);
  EXPECT_EQ(categories[0].get<std::string>(), "nif");
  EXPECT_EQ(categories[9].get<std::string>(), "other");
}

TEST(CApiArchivePlan, CollectsPackSourcesRelativeToTheRoot) {
  fo4::test::TempDir temp("radicle_pack_sources");
  const auto root = temp.path / "data";
  write_text(root / "meshes" / "a.nif", "a");
  write_text(root / "textures" / "b.dds", "b");
  write_text(temp.path / "loose.txt", "c");

  const auto rooted = collect(json::array({(root / "meshes").string(), (root / "textures").string()}), root.string());
  ASSERT_EQ(rooted.size(), 2u);
  EXPECT_EQ(rooted[0]["relativePath"].get<std::string>(), "meshes\\a.nif");
  EXPECT_EQ(rooted[1]["relativePath"].get<std::string>(), "textures\\b.dds");

  const auto own_root = collect(json::array({(root / "meshes").string()}), "");
  ASSERT_EQ(own_root.size(), 1u);
  EXPECT_EQ(own_root[0]["relativePath"].get<std::string>(), "a.nif");

  const auto single = collect(json::array({(temp.path / "loose.txt").string()}), "");
  ASSERT_EQ(single.size(), 1u);
  EXPECT_EQ(single[0]["relativePath"].get<std::string>(), "loose.txt");

  write_text(temp.path / " spaced" / "c.nif", "c");
  const auto spaced = collect(json::array({(temp.path / " spaced").string()}), "");
  ASSERT_EQ(spaced.size(), 1u);
  EXPECT_EQ(spaced[0]["relativePath"].get<std::string>(), "c.nif");

  const auto folded = collect(json::array({(root / "meshes").string(), (root / "meshes" / "a.nif").string()}), root.string());
  EXPECT_EQ(folded.size(), 1u);

  collect(json::array({(temp.path / "loose.txt").string()}), root.string(), RADICLE_STATUS_INVALID_ARGUMENT);
  collect(json::array({(temp.path / "missing").string()}), "", RADICLE_STATUS_NOT_FOUND);
  collect(json::array(), "", RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiArchivePlan, PlansTheMainAndTexturesArchivesAndCopies) {
  fo4::test::TempDir temp("radicle_mod_plan");
  auto request = export_request(temp.path, "Mod");
  request["splitMb"] = 4;
  request["shareData"] = true;

  const auto plan = export_call(radicle_ba2_plan_mod_export, request);
  EXPECT_EQ(plan["format"].get<std::string>(), "ba2");
  EXPECT_EQ(plan["pluginCount"].get<int>(), 1);
  ASSERT_EQ(plan["copies"].size(), 1u);
  EXPECT_EQ(plan["copies"][0]["kind"].get<std::string>(), "plugin");
  ASSERT_EQ(plan["archives"].size(), 2u);
  EXPECT_EQ(plan["archives"][0]["kind"].get<std::string>(), "main");
  EXPECT_EQ(fs::path(plan["archives"][0]["path"].get<std::string>()).filename().string(), "Mod - Main.ba2");
  ASSERT_EQ(plan["archives"][0]["files"].size(), 2u);
  EXPECT_EQ(plan["archives"][0]["files"][0]["relativePath"].get<std::string>(), "meshes\\a.nif");
  EXPECT_EQ(plan["archives"][0]["files"][1]["relativePath"].get<std::string>(), "textures\\c.png");
  EXPECT_EQ(plan["archives"][1]["kind"].get<std::string>(), "textures");
  EXPECT_EQ(fs::path(plan["archives"][1]["path"].get<std::string>()).filename().string(), "Mod - Textures.ba2");
  ASSERT_EQ(plan["archives"][1]["files"].size(), 1u);
  EXPECT_EQ(plan["archives"][1]["files"][0]["relativePath"].get<std::string>(), "textures\\b.dds");
  EXPECT_EQ(plan["options"]["splitBytes"].get<uint64_t>(), uint64_t{4} << 20);
  EXPECT_TRUE(plan["options"]["shareData"].get<bool>());
  EXPECT_FALSE(fs::exists(temp.path / "out"));

  request["format"] = "loose";
  const auto loose = export_call(radicle_ba2_plan_mod_export, request);
  EXPECT_EQ(loose["format"].get<std::string>(), "loose");
  EXPECT_EQ(loose["copies"].size(), 4u);
  EXPECT_TRUE(loose["archives"].empty());
}

TEST(CApiArchivePlan, RejectsBadModExportRequests) {
  fo4::test::TempDir temp("radicle_mod_plan_bad");
  const auto request = export_request(temp.path, "Mod");

  auto bad_name = request;
  bad_name["modName"] = "a/b";
  export_call(radicle_ba2_plan_mod_export, bad_name, RADICLE_STATUS_INVALID_ARGUMENT);

  auto official = request;
  official["modName"] = "Fallout4";
  export_call(radicle_ba2_plan_mod_export, official, RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(g_export_error.find("OfficialArchiveProtected"), std::string::npos);

  auto bad_format = request;
  bad_format["format"] = "zip";
  export_call(radicle_ba2_plan_mod_export, bad_format, RADICLE_STATUS_INVALID_ARGUMENT);

  auto escaping = request;
  escaping["assets"][0]["relativePath"] = "../evil.nif";
  export_call(radicle_ba2_plan_mod_export, escaping, RADICLE_STATUS_INVALID_ARGUMENT);

  auto missing = request;
  missing["assets"][0]["sourcePath"] = (temp.path / "nope.nif").string();
  export_call(radicle_ba2_plan_mod_export, missing, RADICLE_STATUS_NOT_FOUND);

  auto wrong_type = request;
  wrong_type["overwrite"] = "yes";
  export_call(radicle_ba2_plan_mod_export, wrong_type, RADICLE_STATUS_INVALID_ARGUMENT);

  auto bad_compression = request;
  bad_compression["compressionMode"] = "zip";
  export_call(radicle_ba2_plan_mod_export, bad_compression, RADICLE_STATUS_INVALID_ARGUMENT);

  auto wide_version = request;
  wide_version["version"] = uint64_t{4294967297};
  export_call(radicle_ba2_plan_mod_export, wide_version, RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiArchivePlan, RefusesCollidingAndProtectedModOutputs) {
  fo4::test::TempDir temp("radicle_mod_plan_outputs");
  auto loose = export_request(temp.path, "Mod");
  loose["format"] = "loose";
  loose["assets"].push_back(json{{"sourcePath", (temp.path / "src" / "a.nif").string()}, {"relativePath", "meshes/./a.nif"}});
  const auto plan = export_call(radicle_ba2_plan_mod_export, loose);
  EXPECT_EQ(plan["copies"].size(), 4u);

  loose["assets"] = json::array({json{{"sourcePath", (temp.path / "src" / "a.nif").string()}, {"relativePath", "Fallout4 - Main.ba2"}}});
  export_call(radicle_ba2_plan_mod_export, loose, RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(g_export_error.find("OfficialArchiveProtected"), std::string::npos);

  auto colliding = export_request(temp.path, "Mod");
  colliding["plugins"][0]["name"] = "Mod - Main.ba2";
  export_call(radicle_ba2_plan_mod_export, colliding, RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(g_export_error.find("ModOutputExists"), std::string::npos);
}

TEST(CApiArchivePlan, RefusesToExportThroughASymlinkedFolder) {
  fo4::test::TempDir temp("radicle_mod_symlink_escape");
  auto request = export_request(temp.path, "Mod");
  request["format"] = "loose";
  fs::create_directories(temp.path / "out");
  fs::create_directories(temp.path / "outside");
  std::error_code ec;
  fs::create_directory_symlink(temp.path / "outside", temp.path / "out" / "meshes", ec);
  if (ec) GTEST_SKIP() << "directory symlinks are not available here: " << ec.message();

  export_call(radicle_ba2_run_mod_export, request, RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(g_export_error.find("ModPathInvalid"), std::string::npos);
  EXPECT_FALSE(fs::exists(temp.path / "outside" / "a.nif"));
}

TEST(CApiArchivePlan, RunsALooseExportAndRefusesToOverwrite) {
  fo4::test::TempDir temp("radicle_mod_run_loose");
  auto request = export_request(temp.path, "Mod");
  request["format"] = "loose";

  const auto result = export_call(radicle_ba2_run_mod_export, request);
  EXPECT_EQ(result["looseFileCount"].get<int>(), 3);
  EXPECT_TRUE(fs::is_regular_file(temp.path / "out" / "Mod.esp"));
  EXPECT_TRUE(fs::is_regular_file(temp.path / "out" / "meshes" / "a.nif"));
  EXPECT_TRUE(fs::is_regular_file(temp.path / "out" / "textures" / "b.dds"));

  export_call(radicle_ba2_run_mod_export, request, RADICLE_STATUS_INVALID_ARGUMENT);
  request["overwrite"] = true;
  export_call(radicle_ba2_run_mod_export, request);
}

TEST(CApiArchivePlan, RefusesCopiesOverNumberedPartsAndAliasedProtectedNames) {
  fo4::test::TempDir temp("radicle_mod_plan_parts");
  auto request = export_request(temp.path, "Mod");
  request["plugins"][0]["name"] = "Mod - Main2.ba2";
  export_call(radicle_ba2_plan_mod_export, request);
  request["splitMb"] = 1;
  export_call(radicle_ba2_plan_mod_export, request, RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(g_export_error.find("ModOutputExists"), std::string::npos);

  auto aliased = export_request(temp.path, "Mod");
  aliased["format"] = "loose";
  aliased["assets"] = json::array({aliased["assets"][0]});
  aliased["assets"][0]["relativePath"] = "Fallout4 - Main.ba2.";
  export_call(radicle_ba2_plan_mod_export, aliased, RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(g_export_error.find("InvalidArchivePath"), std::string::npos);
}

TEST(CApiArchivePlan, StoresTexturesUncompressedWhenCompressionIsNone) {
  fo4::test::TempDir temp("radicle_mod_texture_none");
  auto request = export_request(temp.path, "Mod");
  const auto format = fo4::texture::lookup_format(71);
  ASSERT_TRUE(format.has_value());
  auto dds = fo4::texture::build_dds_header(fo4::texture::DdsInfo{256, 256, 1, false, 1, 1, 148, *format});
  dds.resize(dds.size() + 32768);
  write_text(temp.path / "src" / "b.dds", std::string(reinterpret_cast<const char*>(dds.data()), dds.size()));
  request["assets"] = json::array({request["assets"][1]});
  request["overwrite"] = true;

  const auto packed = [&] {
    export_call(radicle_ba2_run_mod_export, request);
    const auto reader = fo4::archive::Ba2Reader::open(temp.path / "out" / "Mod - Textures.ba2");
    return reader.entries()[0].chunks[0].packed_size != 0;
  };
  EXPECT_TRUE(packed());
  request["compressionMode"] = "none";
  EXPECT_FALSE(packed());
}

TEST(CApiArchivePlan, RefusesToReplaceAnOfficialPlugin) {
  fo4::test::TempDir temp("radicle_mod_official_plugin");
  auto request = export_request(temp.path, "Mod");
  request["plugins"][0]["name"] = "Fallout4.esm";
  request["overwrite"] = true;
  export_call(radicle_ba2_plan_mod_export, request);

  write_text(temp.path / "out" / "Fallout4.esm", "game");
  export_call(radicle_ba2_run_mod_export, request, RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(g_export_error.find("OfficialPluginProtected"), std::string::npos);
  EXPECT_EQ(fs::file_size(temp.path / "out" / "Fallout4.esm"), 4u);
}

TEST(CApiArchivePlan, RefusesAnAssetNameTheArchiveCannotHoldBeforeReplacingAnything) {
  fo4::test::TempDir temp("radicle_mod_unhashable");
  auto request = export_request(temp.path, "Mod");
  request["overwrite"] = true;
  request["assets"][0]["relativePath"] = "meshes/Caf\xC3\xA9.nif";
  write_text(temp.path / "out" / "Mod.esp", "old");

  export_call(radicle_ba2_run_mod_export, request, RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(g_export_error.find("InvalidArchivePath"), std::string::npos);
  EXPECT_EQ(fs::file_size(temp.path / "out" / "Mod.esp"), 3u);
}

TEST(CApiArchivePlan, RefusesACopyNamedLikeABackupBeforeReplacingAnything) {
  fo4::test::TempDir temp("radicle_mod_backup_name");
  auto request = export_request(temp.path, "Mod");
  request["format"] = "loose";
  request["overwrite"] = true;
  request["assets"] = json::array({request["assets"][0], request["assets"][0]});
  request["assets"][0]["relativePath"] = "a.nif";
  request["assets"][1]["relativePath"] = "a.nif.radicle-backup0";
  write_text(temp.path / "out" / "a.nif", "old");

  export_call(radicle_ba2_run_mod_export, request, RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(g_export_error.find("ModPathInvalid"), std::string::npos);
  EXPECT_EQ(fs::file_size(temp.path / "out" / "a.nif"), 3u);

  request["assets"][1]["relativePath"] = "a.nif.radicle-backup0/child.nif";
  export_call(radicle_ba2_run_mod_export, request, RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(g_export_error.find("ModPathInvalid"), std::string::npos);
  EXPECT_EQ(fs::file_size(temp.path / "out" / "a.nif"), 3u);

  request["assets"][1]["relativePath"] = "meshes.radicle-backup-old/child.nif";
  export_call(radicle_ba2_run_mod_export, request);
  EXPECT_TRUE(fs::exists(temp.path / "out" / "meshes.radicle-backup-old" / "child.nif"));
}

TEST(CApiArchivePlan, RestoresReplacedFilesWhenPackingFailsAndLeavesNoBackups) {
  fo4::test::TempDir temp("radicle_mod_restore");
  auto request = export_request(temp.path, "Mod");
  request["overwrite"] = true;
  const auto out = temp.path / "out";
  write_text(out / "Mod.esp", "old plugin");
  write_text(out / "Mod - Main.ba2", "old archive");
  const auto contents = [](const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  };
  const auto file_count = [&] { return std::distance(fs::directory_iterator(out), fs::directory_iterator{}); };

  export_call(radicle_ba2_run_mod_export, request, RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(contents(out / "Mod.esp"), "old plugin");
  EXPECT_EQ(contents(out / "Mod - Main.ba2"), "old archive");
  EXPECT_EQ(file_count(), 2);

  request["assets"] = json::array({request["assets"][0]});
  export_call(radicle_ba2_run_mod_export, request);
  EXPECT_EQ(contents(out / "Mod.esp"), "plugin");
  EXPECT_NE(contents(out / "Mod - Main.ba2"), "old archive");
  EXPECT_EQ(file_count(), 2);
}

TEST(CApiArchivePlan, KeepsUnlistedNumberedArchivesWhenOverwriting) {
  fo4::test::TempDir temp("radicle_mod_keeps_siblings");
  auto request = export_request(temp.path, "Mod");
  request["assets"] = json::array({request["assets"][0]});
  request["overwrite"] = true;
  write_text(temp.path / "out" / "Mod - Main2.ba2", "not ours");

  export_call(radicle_ba2_run_mod_export, request);
  EXPECT_TRUE(fs::is_regular_file(temp.path / "out" / "Mod - Main2.ba2"));
}

TEST(CApiArchivePlan, ExportsALooseAssetWithANameOutsideTheAnsiCodePage) {
  fo4::test::TempDir temp("radicle_mod_loose_utf8");
  write_text(temp.path / "a.nif", "mesh");
  const auto name = fs::path(u8"\u4F53.nif");

  fo4::archive::ModExportRequest request;
  request.mod_name = "Mod";
  request.loose = true;
  request.output_dir = temp.path / "out";
  request.assets = {{temp.path / "a.nif", "meshes/" + fo4::io::utf8(name)}};
  const auto result = fo4::archive::run_mod_export(request);
  ASSERT_TRUE(result.has_value()) << result.error().message;
  EXPECT_TRUE(fs::is_regular_file(temp.path / "out" / "meshes" / name));
}

TEST(CApiArchivePlan, DiscardsOnlyTheFilesAndFoldersTheRunStillOwns) {
  fo4::test::TempDir temp("radicle_mod_discard");
  write_text(temp.path / "a.nif", "mesh");
  const auto out = temp.path / "out";
  fs::create_directories(out / "textures");

  fo4::archive::ModExportRequest request;
  request.mod_name = "Mod";
  request.loose = true;
  request.output_dir = out;
  request.assets = {{temp.path / "a.nif", "meshes/a.nif"},
                    {temp.path / "a.nif", "meshes/b.nif"},
                    {temp.path / "a.nif", "textures/c.nif"}};
  const auto result = fo4::archive::run_mod_export(request);
  ASSERT_TRUE(result.has_value()) << result.error().message;
  const auto stamp = fs::last_write_time(out / "meshes" / "a.nif");
  std::ofstream(out / "meshes" / "a.nif", std::ios::binary) << "edit";
  fs::last_write_time(out / "meshes" / "a.nif", stamp);

  fo4::archive::discard_mod_export(*result);
  EXPECT_TRUE(fs::is_regular_file(out / "meshes" / "a.nif"));
  EXPECT_FALSE(fs::exists(out / "meshes" / "b.nif"));
  EXPECT_FALSE(fs::exists(out / "textures" / "c.nif"));
  EXPECT_TRUE(fs::is_directory(out / "textures"));
}

TEST(CApiArchivePlan, RollsBackWhenACopyIsRefusedDuringTheRun) {
  fo4::test::TempDir temp("radicle_mod_refused_copy");
  auto request = export_request(temp.path, "Mod");
  request["format"] = "loose";
  request["assets"] = json::array({request["assets"][0], request["assets"][0]});
  request["assets"][1]["relativePath"] = "alias/a.nif";
  fs::create_directories(temp.path / "out" / "meshes");
  std::error_code ec;
  fs::create_directory_symlink(temp.path / "out" / "meshes", temp.path / "out" / "alias", ec);
  if (ec) GTEST_SKIP() << "directory symlinks are not available here: " << ec.message();

  export_call(radicle_ba2_run_mod_export, request, RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(g_export_error.find("ModOutputExists"), std::string::npos);
  EXPECT_FALSE(fs::exists(temp.path / "out" / "meshes" / "a.nif"));
  EXPECT_FALSE(fs::exists(temp.path / "out" / "Mod.esp"));
  EXPECT_TRUE(fs::is_symlink(temp.path / "out" / "alias"));
}

TEST(CApiArchivePlan, RefusesPackSourcesThatLinkOutsideTheirRoot) {
  fo4::test::TempDir temp("radicle_pack_link");
  write_text(temp.path / "secret.txt", "secret");
  write_text(temp.path / "root" / "meshes" / "a.nif", "mesh");
  std::error_code ec;
  fs::create_symlink(temp.path / "secret.txt", temp.path / "root" / "meshes" / "leak.nif", ec);
  if (ec) GTEST_SKIP() << "file symlinks are not available here: " << ec.message();

  collect(json::array({(temp.path / "root").string()}), "", RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiArchivePlan, RejectsMistypedSplitSizesAndRowLists) {
  fo4::test::TempDir temp("radicle_mod_mistyped");
  const auto request = export_request(temp.path, "Mod");

  auto fraction = request;
  fraction["splitMb"] = 1.5;
  export_call(radicle_ba2_plan_mod_export, fraction, RADICLE_STATUS_INVALID_ARGUMENT);

  auto negative = request;
  negative["splitMb"] = -1;
  export_call(radicle_ba2_plan_mod_export, negative, RADICLE_STATUS_INVALID_ARGUMENT);

  for (const auto* key : {"plugins", "assets"}) {
    auto keyed = request;
    keyed[key] = json::object();
    export_call(radicle_ba2_plan_mod_export, keyed, RADICLE_STATUS_INVALID_ARGUMENT);
  }
}

TEST(CApiArchivePlan, CollectsARelativeSourceUnderAnAbsoluteRoot) {
  fo4::test::TempDir temp("radicle_pack_relative");
  write_text(temp.path / "data" / "meshes" / "a.nif", "mesh");
  const auto before = fs::current_path();
  fs::current_path(temp.path);
  const auto rows = collect(json::array({"data/meshes/a.nif"}), (fs::current_path() / "data").string());
  fs::current_path(before);
  ASSERT_EQ(rows.size(), 1u);
  EXPECT_EQ(rows[0]["relativePath"].get<std::string>(), "meshes\\a.nif");
}

TEST(CApiArchivePlan, RefusesACopyOverAPartOfALinkedArchive) {
  fo4::test::TempDir temp("radicle_mod_linked_archive");
  auto request = export_request(temp.path, "Mod");
  request["plugins"][0]["name"] = "Mod - Main2.ba2";
  request["splitMb"] = 1;
  request["overwrite"] = true;
  write_text(temp.path / "out" / "renamed.ba2", "old");
  std::error_code ec;
  fs::create_symlink(temp.path / "out" / "renamed.ba2", temp.path / "out" / "Mod - Main.ba2", ec);
  if (ec) GTEST_SKIP() << "file symlinks are not available here: " << ec.message();

  export_call(radicle_ba2_plan_mod_export, request, RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(g_export_error.find("ModOutputExists"), std::string::npos);
}

TEST(CApiArchivePlan, RefusesACopyThatIsAlsoAFolderOfAnother) {
  fo4::test::TempDir temp("radicle_mod_nested_copy");
  auto request = export_request(temp.path, "Mod");
  request["format"] = "loose";
  request["assets"] = json::array({request["assets"][0], request["assets"][0]});
  request["assets"][0]["relativePath"] = "node";
  request["assets"][1]["relativePath"] = "node/child.nif";
  export_call(radicle_ba2_plan_mod_export, request, RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(g_export_error.find("ModOutputExists"), std::string::npos);

  std::swap(request["assets"][0], request["assets"][1]);
  export_call(radicle_ba2_plan_mod_export, request, RADICLE_STATUS_INVALID_ARGUMENT);

  request["assets"][1]["relativePath"] = "node/other.nif";
  export_call(radicle_ba2_plan_mod_export, request);
}

TEST(CApiArchivePlan, RunsAMainArchiveExportAndRollsBackOnFailure) {
  fo4::test::TempDir temp("radicle_mod_run_ba2");
  auto request = export_request(temp.path, "Mod");
  request["assets"] = json::array({request["assets"][0]});

  const auto result = export_call(radicle_ba2_run_mod_export, request);
  EXPECT_TRUE(fs::is_regular_file(temp.path / "out" / "Mod.esp"));
  EXPECT_TRUE(fs::is_regular_file(temp.path / "out" / "Mod - Main.ba2"));
  EXPECT_FALSE(fs::exists(temp.path / "out" / "Mod - Textures.ba2"));
  ASSERT_EQ(result["writtenFiles"].size(), 2u);
  EXPECT_EQ(result["writtenFiles"][1]["kind"].get<std::string>(), "ba2-main");

  fo4::test::TempDir clean("radicle_mod_run_rollback");
  auto failing = export_request(clean.path, "Mod");
  failing["assets"] = json::array({failing["assets"][1]});
  export_call(radicle_ba2_run_mod_export, failing, RADICLE_STATUS_IO_ERROR);
  EXPECT_FALSE(fs::exists(clean.path / "out"));
}

TEST(CApiArchivePlan, EncodesPcmToWav) {
  const auto wav = minimal_wav();
  std::vector<uint8_t> pcm(1600 * 2, 0x10);
  uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_audio_pcm_to_wav(pcm.data(), pcm.size(), 16000, 1, 16, &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto out = take_text(bytes, size);
  ASSERT_EQ(out.size(), wav.size());
  EXPECT_EQ(std::memcmp(out.data(), wav.data(), wav.size()), 0);

  pcm.push_back(0x01);
  ASSERT_EQ(radicle_audio_pcm_to_wav(pcm.data(), pcm.size(), 16000, 1, 16, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size).size(), wav.size());

  EXPECT_EQ(radicle_audio_pcm_to_wav(pcm.data(), pcm.size(), 16000, 1, 24, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_audio_pcm_to_wav(pcm.data(), pcm.size(), 0, 1, 16, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_audio_pcm_to_wav(pcm.data(), pcm.size(), 16000, 0, 16, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_audio_pcm_to_wav(pcm.data(), pcm.size(), 16000, 65535, 16, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_audio_pcm_to_wav(pcm.data(), pcm.size(), 0x40000000u, 2, 16, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);

  const std::vector<uint8_t> odd(3, 0x80);
  ASSERT_EQ(radicle_audio_pcm_to_wav(odd.data(), odd.size(), 8000, 1, 8, &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto odd_wav = take_text(bytes, size);
  ASSERT_EQ(odd_wav.size(), 48u);
  EXPECT_EQ(static_cast<uint8_t>(odd_wav[4]), 40u);
  EXPECT_EQ(static_cast<uint8_t>(odd_wav[40]), 3u);
  EXPECT_EQ(odd_wav[47], '\0');
}

TEST(CApiArchivePlan, DecodesAChunkOfSound) {
  const auto wav = minimal_wav();
  const auto* data = reinterpret_cast<const uint8_t*>(wav.data());
  radicle_audio_chunk chunk{};

  ASSERT_EQ(radicle_audio_decode_chunk(data, wav.size(), 0.05, 10.0, &chunk), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(chunk.wav_size, 44u + 800u * 2u);
  radicle_free_bytes(chunk.wav);
  EXPECT_DOUBLE_EQ(chunk.start_seconds, 0.05);
  EXPECT_DOUBLE_EQ(chunk.seconds, 0.05);
  EXPECT_DOUBLE_EQ(chunk.total_seconds, 0.1);
  EXPECT_EQ(chunk.end_of_stream, 1);
  EXPECT_EQ(chunk.sample_rate, 16000u);
  EXPECT_EQ(chunk.channels, 1u);

  ASSERT_EQ(radicle_audio_decode_chunk(data, wav.size(), -3.0, 0.04, &chunk), RADICLE_STATUS_OK);
  EXPECT_EQ(chunk.wav_size, 44u + 640u * 2u);
  radicle_free_bytes(chunk.wav);
  EXPECT_DOUBLE_EQ(chunk.start_seconds, 0.0);
  EXPECT_EQ(chunk.end_of_stream, 0);

  ASSERT_EQ(radicle_audio_decode_chunk(data, wav.size(), 99.0, 10.0, &chunk), RADICLE_STATUS_OK);
  EXPECT_EQ(chunk.wav_size, 44u);
  radicle_free_bytes(chunk.wav);
  EXPECT_DOUBLE_EQ(chunk.start_seconds, 0.1);
  EXPECT_DOUBLE_EQ(chunk.seconds, 0.0);
  EXPECT_EQ(chunk.end_of_stream, 1);

  EXPECT_EQ(radicle_audio_decode_chunk(nullptr, 0, 0, 1, &chunk), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiArchivePlan, OptimizesAFolderAsADryRunAndRefusesAnOutputInsideTheInput) {
  fo4::test::TempDir temp("radicle_optimize_folder");
  const auto in = temp.path / "in";
  write_text(in / "textures/junk.dds", std::string(200, 'U'));

  const auto report = export_call(radicle_asset_optimize_folder,
                                  {{"inputDir", in.generic_string()}, {"outputDir", (temp.path / "out").generic_string()}});
  EXPECT_EQ(report.at("ddsFiles"), 1);
  EXPECT_EQ(report.at("failed"), 1);
  EXPECT_EQ(report.at("written"), 0);
  EXPECT_FALSE(fs::exists(temp.path / "out"));

  export_call(radicle_asset_optimize_folder,
              {{"inputDir", in.generic_string()}, {"outputDir", (in / "out").generic_string()}, {"apply", true}},
              RADICLE_STATUS_INVALID_ARGUMENT);
}
