#include "fo4/archive/assets.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include "fo4/archive/texture_scan.hpp"
#include "fo4/environment/strings.hpp"
#include "fo4/localization/strings.hpp"
#include "fo4/video/bink2.hpp"
#include "fo4/video/bink2_decoder.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"
#include "real_data_plugins.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace test_ba2_real_suite {

namespace {

struct RealData {
  std::filesystem::path dir;
  std::vector<std::filesystem::path> archives;
};

std::optional<RealData> real_data() {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) return std::nullopt;
  record_game_build(detect_game_build(dir));
  RealData data{dir, {}};
  const std::vector<std::string> plugins{"Fallout4.esm"};
  data.archives = fo4::archive::archive_load_order(data.dir, {}, plugins);
  if (data.archives.empty()) return std::nullopt;
  return data;
}

bool starts_with(const std::vector<std::byte>& bytes, std::string_view prefix) {
  if (bytes.size() < prefix.size()) return false;
  for (std::size_t i = 0; i < prefix.size(); ++i) {
    if (std::to_integer<char>(bytes[i]) != prefix[i]) return false;
  }
  return true;
}

bool ends_with(std::string_view text, std::string_view suffix) {
  return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

std::string normalized(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) {
    return ch == '\\' ? '/' : static_cast<char>(std::tolower(ch));
  });
  return text;
}

std::optional<fo4::localization::StringTableKind> string_table_kind(const std::string& path) {
  const auto text = normalized(path);
  if (!text.starts_with("strings/")) return std::nullopt;
  if (ends_with(text, ".strings")) return fo4::localization::StringTableKind::strings;
  if (ends_with(text, ".dlstrings")) return fo4::localization::StringTableKind::dlstrings;
  if (ends_with(text, ".ilstrings")) return fo4::localization::StringTableKind::ilstrings;
  return std::nullopt;
}

std::string language_of(const std::string& path) {
  const auto stem = std::filesystem::path(path).stem().string();
  const auto underscore = stem.rfind('_');
  return underscore == std::string::npos ? "none" : stem.substr(underscore + 1);
}

}  // namespace

TEST(Ba2RealData, IndexesVanillaArchivesAndExtractsMeshesAndTextures) {
  const auto data = real_data();
  if (!data) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  const auto assets = fo4::archive::AssetResolver::open({}, data->archives);
  bool saw_mesh = false;
  bool saw_texture = false;
  for (const auto& reader : assets.archives()) {
    EXPECT_TRUE(reader.has_name_table()) << reader.path();
    EXPECT_FALSE(reader.entries().empty()) << reader.path();
    for (std::size_t i = 0; i < reader.entries().size(); ++i) {
      const auto& path = reader.entries()[i].path;
      if (!saw_mesh && reader.kind() == fo4::archive::Ba2Kind::general && ends_with(path, ".nif")) {
        EXPECT_TRUE(starts_with(reader.extract(i), "Gamebryo File Format")) << path;
        saw_mesh = true;
      }
      if (!saw_texture && reader.kind() == fo4::archive::Ba2Kind::texture) {
        EXPECT_TRUE(starts_with(reader.extract(i), "DDS ")) << path;
        saw_texture = true;
      }
    }
  }
  EXPECT_TRUE(saw_mesh);
  EXPECT_TRUE(saw_texture);
}

TEST(Ba2RealData, ResolvesVanillaWorldspaceNameFromArchivedStrings) {
  const auto data = real_data();
  if (!data) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  const std::vector<std::filesystem::path> plugins{data->dir / "Fallout4.esm"};
  if (!std::filesystem::exists(plugins[0])) GTEST_SKIP() << "Fallout4.esm is not present";
  const auto assets = fo4::archive::AssetResolver::open({}, data->archives);
  const auto location = assets.locate_in_archives("Strings/Fallout4_en.STRINGS");
  ASSERT_TRUE(location.has_value());

  const auto env = fo4::env::Environment::load(plugins);
  const auto tables = fo4::env::StringTables::load(env, data->dir / "Strings", "en", &assets);
  const auto* commonwealth = env.winner({fo4::PluginKey::from_filename("Fallout4.esm"), fo4::LocalFormId{0x3C}});
  ASSERT_NE(commonwealth, nullptr);
  EXPECT_EQ(tables.resolve_name(env, *commonwealth), std::optional<std::string_view>{"Commonwealth"});
}

TEST(Ba2RealData, ParsesEveryVanillaStringTableInMastersAndCcArchives) {
  const auto data = real_data();
  if (!data) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  const auto archives = fo4::archive::archive_load_order(data->dir, {}, installed_master_and_cc_plugins(data->dir));
  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::map<std::string, std::size_t> by_extension;
  std::map<std::string, std::size_t> by_language;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); ++i) {
      const auto& path = reader.entries()[i].path;
      const auto kind = string_table_kind(path);
      if (!kind) continue;
      try {
        fo4::localization::read_string_table(reader.extract(i), *kind);
        ++by_extension[normalized(std::filesystem::path(path).extension().string())];
        ++by_language[language_of(path)];
      } catch (const fo4::localization::StringTableError& error) {
        ADD_FAILURE() << path << ": " << error.what();
      }
    }
  }
  EXPECT_TRUE(by_extension.contains(".strings"));
  for (const auto& [extension, count] : by_extension) RecordProperty(extension + "_file_count", std::to_string(count));
  for (const auto& [language, count] : by_language) {
    RecordProperty("language_" + language + "_file_count", std::to_string(count));
  }
}

TEST(Ba2RealData, ExtractsEveryVanillaEntry) {
  const auto data = real_data();
  if (!data || std::getenv("FO4_BA2_EXTRACT_ALL") == nullptr) {
    GTEST_SKIP() << "set FO4_DATA_DIR and FO4_BA2_EXTRACT_ALL=1 to extract every vanilla BA2 entry";
  }
  const auto assets = fo4::archive::AssetResolver::open({}, data->archives);
  std::size_t extracted = 0;
  for (const auto& reader : assets.archives()) {
    for (std::size_t i = 0; i < reader.entries().size(); ++i) {
      const auto bytes = reader.extract(i);
      if (reader.kind() == fo4::archive::Ba2Kind::general) {
        EXPECT_EQ(bytes.size(), reader.entries()[i].unpacked_size()) << reader.entries()[i].path;
      }
      ++extracted;
    }
  }
  EXPECT_GT(extracted, 0u);
}

// Must catch: a scan rule that flags shipped vanilla textures as errors, which would make every real mod report false crashes.
TEST(Ba2RealData, VanillaTextureArchivesScanWithoutErrors) {
  const auto data = real_data();
  if (!data) GTEST_SKIP() << "set FO4_DATA_DIR to scan the vanilla texture archives";
  std::vector<std::filesystem::path> roots;
  for (const auto& archive : data->archives) {
    if (normalized(archive.filename().string()).find("textures") != std::string::npos) roots.push_back(archive);
  }
  ASSERT_FALSE(roots.empty());
  fo4::archive::TextureScanOptions options;
  options.max_findings = 100000;
  const auto result = fo4::archive::scan_textures(roots, options);
  EXPECT_GT(result.archives_scanned, 0u);
  EXPECT_GT(result.textures_scanned, 0u);
  std::size_t shown = 0;
  for (const auto& finding : result.findings) {
    if (finding.severity != fo4::archive::TextureSeverity::error || shown++ >= 20) continue;
    ADD_FAILURE() << finding.archive << " " << finding.path << " " << finding.code << ": " << finding.message;
  }
  EXPECT_EQ(result.errors, 0u);
  RecordProperty("texture_count", std::to_string(result.textures_scanned));
  RecordProperty("warning_count", std::to_string(result.warnings));
}

}  // namespace test_ba2_real_suite

namespace test_ba2_versions_real_suite {

namespace {

struct NamedArchive {
  const char* filename;
  std::uint32_t version;
  fo4::archive::Ba2Kind kind;
  std::size_t entries;
};

class Ba2NamedRealData : public testing::TestWithParam<NamedArchive> {};

TEST_P(Ba2NamedRealData, ExtractsAndRebuildsOneEntry) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  const auto fixture = GetParam();
  const auto path = std::filesystem::path{dir} / fixture.filename;
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "missing named archive: " << path;
  SCOPED_TRACE(fixture.filename);
  const auto build = detect_game_build(dir);
  record_game_build(build);

  const auto reader = fo4::archive::Ba2Reader::open(path);
  RecordProperty("version", static_cast<int>(reader.version()));
  RecordProperty("entries", static_cast<int>(reader.entries().size()));
  if (exact_counts_known(build)) { ASSERT_EQ(reader.version(), fixture.version); }
  ASSERT_EQ(reader.kind(), fixture.kind);
  if (exact_counts_known(build)) { ASSERT_EQ(reader.entries().size(), fixture.entries); }
  ASSERT_TRUE(reader.has_name_table());
  const auto expected = reader.extract(0);
  ASSERT_FALSE(expected.empty());
  EXPECT_EQ(reader.find(reader.entries()[0].path), 0u);

  if (fixture.kind == fo4::archive::Ba2Kind::general) {
    auto archive = fo4::archive::read_ba2_general_file(path);
    if (exact_counts_known(build)) { ASSERT_EQ(archive.entries.size(), fixture.entries); }
    EXPECT_EQ(fo4::archive::extract_ba2_general_entry(archive.entries[0]), expected);
    archive.entries.resize(1);
    const auto rebuilt = fo4::archive::read_ba2_general(fo4::archive::write_ba2_general(archive));
    ASSERT_EQ(rebuilt.entries.size(), 1u);
    EXPECT_EQ(rebuilt.version, reader.version());
    EXPECT_EQ(rebuilt.entries[0].path, archive.entries[0].path);
    EXPECT_EQ(rebuilt.entries[0].unknown, archive.entries[0].unknown);
    EXPECT_EQ(rebuilt.entries[0].name_hash, archive.entries[0].name_hash);
    EXPECT_EQ(rebuilt.entries[0].extension_hash, archive.entries[0].extension_hash);
    EXPECT_EQ(rebuilt.entries[0].directory_hash, archive.entries[0].directory_hash);
    EXPECT_EQ(fo4::archive::extract_ba2_general_entry(rebuilt.entries[0]), expected);
  } else {
    ASSERT_GE(expected.size(), 128u);
    EXPECT_EQ(std::to_integer<char>(expected[0]), 'D');
    EXPECT_EQ(std::to_integer<char>(expected[1]), 'D');
    EXPECT_EQ(std::to_integer<char>(expected[2]), 'S');
    EXPECT_EQ(std::to_integer<char>(expected[3]), ' ');
    auto archive = fo4::archive::read_ba2_texture_file(path);
    if (exact_counts_known(build)) { ASSERT_EQ(archive.entries.size(), fixture.entries); }
    EXPECT_EQ(fo4::archive::extract_ba2_texture_entry(archive.entries[0]), expected);
    archive.entries.resize(1);
    const auto rebuilt = fo4::archive::read_ba2_texture(fo4::archive::write_ba2_texture(archive));
    ASSERT_EQ(rebuilt.entries.size(), 1u);
    EXPECT_EQ(rebuilt.version, reader.version());
    EXPECT_EQ(rebuilt.entries[0].path, archive.entries[0].path);
    EXPECT_EQ(rebuilt.entries[0].unknown, archive.entries[0].unknown);
    EXPECT_EQ(rebuilt.entries[0].name_hash, archive.entries[0].name_hash);
    EXPECT_EQ(rebuilt.entries[0].extension_hash, archive.entries[0].extension_hash);
    EXPECT_EQ(rebuilt.entries[0].directory_hash, archive.entries[0].directory_hash);
    const auto& before = archive.entries[0];
    const auto& after = rebuilt.entries[0];
    EXPECT_EQ(after.texture.height, before.texture.height);
    EXPECT_EQ(after.texture.width, before.texture.width);
    EXPECT_EQ(after.texture.mip_count, before.texture.mip_count);
    EXPECT_EQ(after.texture.dxgi_format, before.texture.dxgi_format);
    EXPECT_EQ(after.texture.flags, before.texture.flags);
    EXPECT_EQ(after.texture.tile_mode, before.texture.tile_mode);
    ASSERT_EQ(after.chunks.size(), before.chunks.size());
    for (std::size_t i = 0; i < before.chunks.size(); ++i) {
      SCOPED_TRACE(i);
      EXPECT_EQ(after.chunks[i].mip_first, before.chunks[i].mip_first);
      EXPECT_EQ(after.chunks[i].mip_last, before.chunks[i].mip_last);
    }
    EXPECT_EQ(fo4::archive::extract_ba2_texture_entry(rebuilt.entries[0]), expected);
  }
}

INSTANTIATE_TEST_SUITE_P(
    InstalledVersions, Ba2NamedRealData,
    testing::Values(
        NamedArchive{"Fallout4 - Nvflex.ba2", 1, fo4::archive::Ba2Kind::general, 32},
        NamedArchive{"DLCworkshop02 - Textures.ba2", 1, fo4::archive::Ba2Kind::texture, 171},
        NamedArchive{"DLCRobot - Voices_en.ba2", 7, fo4::archive::Ba2Kind::general, 6112},
        NamedArchive{"DLCworkshop01 - Textures.ba2", 7, fo4::archive::Ba2Kind::texture, 32},
        NamedArchive{"ccBGSFO4001-PipBoy(Black) - Main.ba2", 8, fo4::archive::Ba2Kind::general, 41},
        NamedArchive{"ccBGSFO4001-PipBoy(Black) - Textures.ba2", 8, fo4::archive::Ba2Kind::texture, 4}));

}

}  // namespace test_ba2_versions_real_suite

namespace test_bink2_real_suite {

TEST(Bink2RealData, ReadsInstalledVideoHeadersAndDecodesFirstFrameWhenRuntimeExists) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const std::filesystem::path data{dir};
  const std::filesystem::path game_intro = data / "Video" / "GameIntro_V3_B.bk2";
  if (!std::filesystem::exists(game_intro)) {
    GTEST_SKIP() << "no Video/GameIntro_V3_B.bk2 in FO4_DATA_DIR";
  }

  const auto info = fo4::video::read_bk2_file_info(game_intro, true);
  EXPECT_EQ(info.revision(), 'g');
  EXPECT_EQ(info.width, 1920u);
  EXPECT_EQ(info.height, 1080u);
  EXPECT_EQ(info.frame_count, 262u);
  EXPECT_EQ(info.frames.size(), 262u);
  EXPECT_FALSE(info.audio_tracks.empty());

  const std::filesystem::path dll_path = data.parent_path() / "bink2w64.dll";
  if (!std::filesystem::exists(dll_path)) {
    GTEST_SKIP() << "bink2w64.dll runtime not present alongside FO4_DATA_DIR";
  }
  ASSERT_TRUE(fo4::video::bink2_runtime_available(dll_path)) << "bink2w64.dll exists but failed to load";

  auto decoder = fo4::video::Bink2Decoder::open_file(game_intro, dll_path, 0);
  EXPECT_EQ(decoder->width(), 1920u);
  EXPECT_EQ(decoder->height(), 1080u);
  EXPECT_EQ(decoder->frame_count(), 262u);
  EXPECT_EQ(decoder->audio_sample_rate(), 48000u);
  EXPECT_EQ(decoder->audio_channels(), 2u);
  EXPECT_EQ(decoder->audio_bits_per_sample(), 16u);
  EXPECT_GT(decoder->audio_max_packet_size(), 0u);

  std::vector<std::byte> rgba(static_cast<std::size_t>(decoder->width()) * decoder->height() * 4u);
  std::vector<std::byte> pcm(decoder->audio_max_packet_size());
  std::size_t pcm_bytes = 0;

  ASSERT_TRUE(decoder->decode_next_frame(rgba, pcm, pcm_bytes));
  EXPECT_EQ(decoder->current_frame(), 1u);
  EXPECT_GT(pcm_bytes, 0u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(rgba[3]), 255u);
  const bool has_non_zero_rgb = std::any_of(rgba.begin(), rgba.end(), [](std::byte b) {
    return b != std::byte{0} && b != std::byte{0xFF};
  });
  EXPECT_TRUE(has_non_zero_rgb);

  decoder->seek_frame(261u);
  EXPECT_EQ(decoder->current_frame(), 261u);
  ASSERT_TRUE(decoder->decode_next_frame(rgba, pcm, pcm_bytes));
  EXPECT_FALSE(decoder->decode_next_frame(rgba, pcm, pcm_bytes));
}

TEST(Bink2RealData, ReopensFromMutedMainMenuLoopToAudioIntroWithoutCrashing) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const std::filesystem::path data{dir};
  const std::filesystem::path menu_loop = data / "Video" / "MainMenuLoop.bk2";
  const std::filesystem::path intro = data / "Video" / "Intro.bk2";
  const std::filesystem::path dll_path = data.parent_path() / "bink2w64.dll";
  if (!std::filesystem::exists(menu_loop) || !std::filesystem::exists(intro)) {
    GTEST_SKIP() << "MainMenuLoop.bk2 or Intro.bk2 not present in FO4_DATA_DIR/Video";
  }
  if (!std::filesystem::exists(dll_path)) {
    GTEST_SKIP() << "bink2w64.dll runtime not present alongside FO4_DATA_DIR";
  }

  ASSERT_TRUE(fo4::video::bink2_runtime_available(data.parent_path()));
  ASSERT_TRUE(fo4::video::bink2_runtime_available(dll_path));

  for (int cycle = 0; cycle < 2; ++cycle) {
    {
      auto menu_decoder = fo4::video::Bink2Decoder::open_file(menu_loop, dll_path, -1);
      EXPECT_EQ(menu_decoder->active_audio_track(), -1);
      std::vector<std::byte> rgba(static_cast<std::size_t>(menu_decoder->width()) * menu_decoder->height() * 4u);
      for (int frame = 0; frame < 5; ++frame) {
        std::size_t pcm_bytes = 1u;
        ASSERT_TRUE(menu_decoder->decode_next_frame(rgba, {}, pcm_bytes));
        EXPECT_EQ(pcm_bytes, 0u);
      }
    }

    {
      auto intro_decoder = fo4::video::Bink2Decoder::open_file(intro, dll_path, 0);
      EXPECT_EQ(intro_decoder->active_audio_track(), 0);
      EXPECT_EQ(intro_decoder->audio_sample_rate(), 48000u);
      EXPECT_EQ(intro_decoder->audio_channels(), 2u);
      EXPECT_EQ(intro_decoder->audio_bits_per_sample(), 16u);
      ASSERT_GT(intro_decoder->audio_max_packet_size(), 0u);

      std::vector<std::byte> rgba(static_cast<std::size_t>(intro_decoder->width()) * intro_decoder->height() * 4u);
      std::vector<std::byte> pcm(intro_decoder->audio_max_packet_size());
      std::size_t total_pcm_bytes = 0;
      for (int frame = 0; frame < 5; ++frame) {
        std::size_t pcm_bytes = 0;
        ASSERT_TRUE(intro_decoder->decode_next_frame(rgba, pcm, pcm_bytes));
        total_pcm_bytes += pcm_bytes;
      }
      EXPECT_GT(total_pcm_bytes, 0u);
    }
  }
}

TEST(Bink2RealData, DecodesUnalignedCallerBuffersAndOverlappingSessionsWithoutCrashing) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const std::filesystem::path data{dir};
  const std::filesystem::path menu_loop = data / "Video" / "MainMenuLoop.bk2";
  const std::filesystem::path intro = data / "Video" / "Intro.bk2";
  const std::filesystem::path dll_path = data.parent_path() / "bink2w64.dll";
  if (!std::filesystem::exists(menu_loop) || !std::filesystem::exists(intro)) {
    GTEST_SKIP() << "MainMenuLoop.bk2 or Intro.bk2 not present in FO4_DATA_DIR/Video";
  }
  if (!std::filesystem::exists(dll_path)) {
    GTEST_SKIP() << "bink2w64.dll runtime not present alongside FO4_DATA_DIR";
  }

  auto menu_decoder = fo4::video::Bink2Decoder::open_file(menu_loop, dll_path, -1);
  auto intro_decoder = fo4::video::Bink2Decoder::open_file(intro, dll_path, 0);

  const std::size_t menu_rgba_size = static_cast<std::size_t>(menu_decoder->width()) * menu_decoder->height() * 4u;
  const std::size_t intro_rgba_size = static_cast<std::size_t>(intro_decoder->width()) * intro_decoder->height() * 4u;
  const std::size_t intro_pcm_size = intro_decoder->audio_max_packet_size();
  ASSERT_GT(intro_pcm_size, 0u);

  std::vector<std::byte> menu_rgba_backing(menu_rgba_size + 64u);
  std::vector<std::byte> intro_rgba_backing(intro_rgba_size + 64u);
  std::vector<std::byte> intro_pcm_backing(intro_pcm_size + 64u);

  auto make_offset_span = [](std::vector<std::byte>& backing, std::size_t size, std::size_t misalignment) {
    const auto base = reinterpret_cast<std::uintptr_t>(backing.data());
    const auto aligned = (base + 31u) & ~std::uintptr_t{31};
    return std::span<std::byte>(reinterpret_cast<std::byte*>(aligned + misalignment), size);
  };

  for (const std::size_t misalignment : {std::size_t{8}, std::size_t{1}}) {
    auto menu_rgba = make_offset_span(menu_rgba_backing, menu_rgba_size, misalignment);
    auto intro_rgba = make_offset_span(intro_rgba_backing, intro_rgba_size, misalignment);
    auto intro_pcm = make_offset_span(intro_pcm_backing, intro_pcm_size, misalignment);

    std::size_t menu_pcm_bytes = 1u;
    ASSERT_TRUE(menu_decoder->decode_next_frame(menu_rgba, {}, menu_pcm_bytes));
    EXPECT_EQ(menu_pcm_bytes, 0u);

    std::size_t intro_pcm_bytes = 0u;
    ASSERT_TRUE(intro_decoder->decode_next_frame(intro_rgba, intro_pcm, intro_pcm_bytes));
    EXPECT_GT(intro_pcm_bytes, 0u);
    EXPECT_LE(intro_pcm_bytes, intro_pcm_size);
  }
}

TEST(Bink2RealData, PureCppBinkAudioDecodesFullGameIntroTrack) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const std::filesystem::path data{dir};
  const std::filesystem::path game_intro = data / "Video" / "GameIntro_V3_B.bk2";
  if (!std::filesystem::exists(game_intro)) {
    GTEST_SKIP() << "no Video/GameIntro_V3_B.bk2 in FO4_DATA_DIR";
  }

  std::ifstream stream(game_intro, std::ios::binary | std::ios::ate);
  ASSERT_TRUE(stream.is_open());
  const auto file_size = static_cast<std::size_t>(stream.tellg());
  stream.seekg(0, std::ios::beg);
  std::vector<std::byte> file_bytes(file_size);
  ASSERT_TRUE(stream.read(reinterpret_cast<char*>(file_bytes.data()), static_cast<std::streamsize>(file_size)));

  const auto info = fo4::video::parse_bk2_header(file_bytes, true);
  ASSERT_FALSE(info.audio_tracks.empty());
  const auto& track = info.audio_tracks[0];
  ASSERT_EQ(track.sample_rate, 48000u);
  ASSERT_EQ(track.channels(), 2u);
  ASSERT_TRUE(track.uses_dct());

  fo4::video::Bink2AudioDecoder pure_decoder(track.sample_rate, track.channels(), track.uses_dct());
  std::size_t total_samples = 0u;
  double sum_sq = 0.0;
  for (std::uint32_t f = 0u; f < info.frame_count; ++f) {
    const auto& entry = info.frames[f];
    const auto frame_span = std::span<const std::byte>(file_bytes).subspan(entry.offset, entry.size);
    const auto packets = fo4::video::demux_bk2_frame(frame_span, info.audio_tracks.size());
    ASSERT_FALSE(packets.audio_packets.empty());
    std::vector<std::int16_t> pure_pcm;
    ASSERT_TRUE(pure_decoder.decode_packet(packets.audio_packets[0], pure_pcm))
        << "pure decoder failed on frame " << f;
    total_samples += pure_pcm.size();
    for (std::int16_t sample : pure_pcm) {
      const double v = static_cast<double>(sample);
      sum_sq += v * v;
    }
  }

  EXPECT_EQ(total_samples, 1049048u);
  const double rms = std::sqrt(sum_sq / static_cast<double>(total_samples));
  EXPECT_GT(rms, 100.0);
  EXPECT_LT(rms, 10000.0);
}

TEST(Bink2RealData, PureCppBinkAudioMatchesNativeDllOnGameIntro) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const std::filesystem::path data{dir};
  const std::filesystem::path game_intro = data / "Video" / "GameIntro_V3_B.bk2";
  const std::filesystem::path dll_path = data.parent_path() / "bink2w64.dll";
  if (!std::filesystem::exists(game_intro)) {
    GTEST_SKIP() << "no Video/GameIntro_V3_B.bk2 in FO4_DATA_DIR";
  }
  if (!std::filesystem::exists(dll_path)) {
    GTEST_SKIP() << "bink2w64.dll runtime not present alongside FO4_DATA_DIR";
  }
  if (!fo4::video::bink2_runtime_available(dll_path)) {
    GTEST_SKIP() << "bink2w64.dll runtime could not be loaded in this environment";
  }

  std::ifstream stream(game_intro, std::ios::binary | std::ios::ate);
  ASSERT_TRUE(stream.is_open());
  const auto file_size = static_cast<std::size_t>(stream.tellg());
  stream.seekg(0, std::ios::beg);
  std::vector<std::byte> file_bytes(file_size);
  ASSERT_TRUE(stream.read(reinterpret_cast<char*>(file_bytes.data()), static_cast<std::streamsize>(file_size)));

  const auto info = fo4::video::parse_bk2_header(file_bytes, true);
  ASSERT_FALSE(info.audio_tracks.empty());
  const auto& track = info.audio_tracks[0];
  ASSERT_EQ(track.sample_rate, 48000u);
  ASSERT_EQ(track.channels(), 2u);
  ASSERT_TRUE(track.uses_dct());

  auto dll_decoder = fo4::video::Bink2Decoder::open_file(game_intro, dll_path, 0);
  fo4::video::Bink2AudioDecoder pure_decoder(track.sample_rate, track.channels(), track.uses_dct());

  std::vector<std::byte> rgba(static_cast<std::size_t>(dll_decoder->width()) * dll_decoder->height() * 4u);
  std::vector<std::byte> dll_pcm_bytes(dll_decoder->audio_max_packet_size());

  std::vector<std::int16_t> dll_all;
  std::vector<std::int16_t> pure_all;
  const std::uint32_t frames_to_check = (std::min)(info.frame_count, 30u);

  for (std::uint32_t f = 0u; f < frames_to_check; ++f) {
    std::size_t got_bytes = 0u;
    ASSERT_TRUE(dll_decoder->decode_next_frame(rgba, dll_pcm_bytes, got_bytes));
    const std::size_t dll_samples = got_bytes / 2u;
    const auto* dll_ptr = reinterpret_cast<const std::int16_t*>(dll_pcm_bytes.data());
    dll_all.insert(dll_all.end(), dll_ptr, dll_ptr + dll_samples);

    const auto& entry = info.frames[f];
    const auto frame_span = std::span<const std::byte>(file_bytes).subspan(entry.offset, entry.size);
    const auto packets = fo4::video::demux_bk2_frame(frame_span, info.audio_tracks.size());
    ASSERT_FALSE(packets.audio_packets.empty());

    std::vector<std::int16_t> pure_pcm;
    ASSERT_TRUE(pure_decoder.decode_packet(packets.audio_packets[0], pure_pcm))
        << "pure decoder failed on frame " << f;
    EXPECT_EQ(pure_pcm.size(), dll_samples) << "sample count mismatch on frame " << f;
    pure_all.insert(pure_all.end(), pure_pcm.begin(), pure_pcm.end());
  }

  ASSERT_FALSE(dll_all.empty());
  const std::size_t count = (std::min)(dll_all.size(), pure_all.size());
  double sum_x = 0.0;
  double sum_y = 0.0;
  double sum_xx = 0.0;
  double sum_yy = 0.0;
  double sum_xy = 0.0;
  double sum_sq_err = 0.0;
  int max_abs_err = 0;

  for (std::size_t i = 0; i < count; ++i) {
    const double x = static_cast<double>(dll_all[i]);
    const double y = static_cast<double>(pure_all[i]);
    sum_x += x;
    sum_y += y;
    sum_xx += x * x;
    sum_yy += y * y;
    sum_xy += x * y;
    const double diff = x - y;
    sum_sq_err += diff * diff;
    const int abs_err = std::abs(static_cast<int>(dll_all[i]) - static_cast<int>(pure_all[i]));
    if (abs_err > max_abs_err) {
      max_abs_err = abs_err;
    }
  }

  const double n = static_cast<double>(count);
  const double mean_x = sum_x / n;
  const double mean_y = sum_y / n;
  const double var_x = sum_xx / n - mean_x * mean_x;
  const double var_y = sum_yy / n - mean_y * mean_y;
  const double cov_xy = sum_xy / n - mean_x * mean_y;
  const double corr = (var_x > 0.0 && var_y > 0.0) ? (cov_xy / std::sqrt(var_x * var_y)) : 0.0;
  const double rmse = std::sqrt(sum_sq_err / n);

  EXPECT_GT(corr, 0.9999) << "corr=" << corr << " rmse=" << rmse << " max_abs_err=" << max_abs_err;
  EXPECT_LT(rmse, 2.0) << "corr=" << corr << " rmse=" << rmse << " max_abs_err=" << max_abs_err;
  EXPECT_LE(max_abs_err, 5) << "corr=" << corr << " rmse=" << rmse << " max_abs_err=" << max_abs_err;
}

TEST(Bink2RealData, PureCppKb2gVideoDecodesGameIntroAndMainMenuLoop) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const std::filesystem::path data{dir};

  auto verify_file = [&](const std::filesystem::path& path, std::uint32_t max_frames) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    ASSERT_TRUE(stream.is_open()) << path.string();
    const auto file_size = static_cast<std::size_t>(stream.tellg());
    stream.seekg(0, std::ios::beg);
    std::vector<std::byte> file_bytes(file_size);
    ASSERT_TRUE(stream.read(reinterpret_cast<char*>(file_bytes.data()), static_cast<std::streamsize>(file_size)));

    const auto info = fo4::video::parse_bk2_header(file_bytes, true);
    ASSERT_EQ(info.revision(), 'g');
    fo4::video::Bink2VideoDecoder decoder(info);

    const std::uint32_t count = (std::min)(info.frame_count, max_frames);
    std::uint8_t global_min_y = 255u;
    std::uint8_t global_max_y = 0u;
    std::vector<std::uint8_t> rgba;

    for (std::uint32_t f = 0u; f < count; ++f) {
      const auto& entry = info.frames[f];
      const auto frame_span = std::span<const std::byte>(file_bytes).subspan(entry.offset, entry.size);
      const auto packets = fo4::video::demux_bk2_frame(frame_span, info.audio_tracks.size());
      fo4::video::Bink2VideoFrame frame;
      ASSERT_TRUE(decoder.decode_frame(packets.video_packet, entry.keyframe, frame))
          << path.filename().string() << " failed on frame " << f;
      EXPECT_TRUE(decoder.last_slices_in_sync())
          << path.filename().string() << " slice desync on frame " << f;
      EXPECT_EQ(frame.width, info.width);
      EXPECT_EQ(frame.height, info.height);
      EXPECT_EQ(frame.y.size(), static_cast<std::size_t>(info.width) * info.height);
      EXPECT_EQ(frame.cb.size(), static_cast<std::size_t>((info.width + 1u) / 2u) * ((info.height + 1u) / 2u));
      EXPECT_EQ(frame.cr.size(), frame.cb.size());

      const auto [mn, mx] = std::minmax_element(frame.y.begin(), frame.y.end());
      global_min_y = (std::min)(global_min_y, *mn);
      global_max_y = (std::max)(global_max_y, *mx);

      if (f == count - 1u) {
        fo4::video::convert_bink2_frame_to_rgba8(frame, rgba);
        ASSERT_EQ(rgba.size(), static_cast<std::size_t>(info.width) * info.height * 4u);
        EXPECT_EQ(rgba[3], 255u);
      }
    }

    EXPECT_GT(static_cast<int>(global_max_y) - static_cast<int>(global_min_y), 32)
        << path.filename().string() << " decoded frames appear flat or black";
  };

  const std::filesystem::path game_intro = data / "Video" / "GameIntro_V3_B.bk2";
  if (!std::filesystem::exists(game_intro)) {
    GTEST_SKIP() << "no Video/GameIntro_V3_B.bk2 in FO4_DATA_DIR";
  }
  verify_file(game_intro, 30u);

  const std::filesystem::path main_menu = data / "Video" / "MainMenuLoop.bk2";
  if (std::filesystem::exists(main_menu)) {
    verify_file(main_menu, 15u);
  }
}

TEST(Bink2RealData, PureCppKb2gVideoMatchesNativeDllOnGameIntro) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const std::filesystem::path data{dir};
  const std::filesystem::path game_intro = data / "Video" / "GameIntro_V3_B.bk2";
  const std::filesystem::path dll_path = data.parent_path() / "bink2w64.dll";
  if (!std::filesystem::exists(game_intro)) {
    GTEST_SKIP() << "no Video/GameIntro_V3_B.bk2 in FO4_DATA_DIR";
  }
  if (!std::filesystem::exists(dll_path)) {
    GTEST_SKIP() << "bink2w64.dll runtime not present alongside FO4_DATA_DIR";
  }
  ASSERT_TRUE(fo4::video::bink2_runtime_available(dll_path)) << "bink2w64.dll exists but failed to load";

  std::ifstream stream(game_intro, std::ios::binary | std::ios::ate);
  ASSERT_TRUE(stream.is_open());
  const auto file_size = static_cast<std::size_t>(stream.tellg());
  stream.seekg(0, std::ios::beg);
  std::vector<std::byte> file_bytes(file_size);
  ASSERT_TRUE(stream.read(reinterpret_cast<char*>(file_bytes.data()), static_cast<std::streamsize>(file_size)));

  const auto info = fo4::video::parse_bk2_header(file_bytes, true);
  auto dll_decoder = fo4::video::Bink2Decoder::open_file(game_intro, dll_path, -1);
  fo4::video::Bink2VideoDecoder pure_decoder(info);

  const std::size_t rgba_bytes = static_cast<std::size_t>(info.width) * info.height * 4u;
  std::vector<std::byte> dll_rgba(rgba_bytes);
  std::vector<std::uint8_t> pure_rgba(rgba_bytes);

  const std::uint32_t frames_to_check = (std::min)(info.frame_count, 20u);
  double worst_rmse = 0.0;
  for (std::uint32_t f = 0u; f < frames_to_check; ++f) {
    std::size_t pcm_bytes = 0u;
    ASSERT_TRUE(dll_decoder->decode_next_frame(dll_rgba, {}, pcm_bytes));

    const auto& entry = info.frames[f];
    const auto frame_span = std::span<const std::byte>(file_bytes).subspan(entry.offset, entry.size);
    const auto packets = fo4::video::demux_bk2_frame(frame_span, info.audio_tracks.size());
    fo4::video::Bink2VideoFrame frame;
    ASSERT_TRUE(pure_decoder.decode_frame(packets.video_packet, entry.keyframe, frame))
        << "pure video decoder failed on frame " << f;
    fo4::video::convert_bink2_frame_to_rgba8(frame, std::span<std::uint8_t>(pure_rgba));

    double sum_sq = 0.0;
    const std::size_t pixels = static_cast<std::size_t>(info.width) * info.height;
    for (std::size_t i = 0; i < pixels; ++i) {
      for (std::size_t c = 0; c < 3u; ++c) {
        const double d = static_cast<double>(std::to_integer<std::uint8_t>(dll_rgba[i * 4u + c])) -
                         static_cast<double>(pure_rgba[i * 4u + c]);
        sum_sq += d * d;
      }
    }
    const double rmse = std::sqrt(sum_sq / static_cast<double>(pixels * 3u));
    worst_rmse = (std::max)(worst_rmse, rmse);
    EXPECT_LT(rmse, 4.0) << "frame " << f << " RGB RMSE=" << rmse;
  }
  EXPECT_LT(worst_rmse, 4.0);
}

namespace {

double rgb_rmse(std::span<const std::byte> a, std::span<const std::byte> b, std::size_t pixels) {
  double sum_sq = 0.0;
  for (std::size_t i = 0; i < pixels; ++i) {
    for (std::size_t c = 0; c < 3u; ++c) {
      const double d = static_cast<double>(std::to_integer<std::uint8_t>(a[i * 4u + c])) -
                       static_cast<double>(std::to_integer<std::uint8_t>(b[i * 4u + c]));
      sum_sq += d * d;
    }
  }
  return std::sqrt(sum_sq / static_cast<double>(pixels * 3u));
}

void expect_native_matches_dll(fo4::video::Bink2Decoder& dll,
                               fo4::video::Bink2Decoder& native,
                               const fo4::video::Bink2Info& info,
                               std::uint32_t frames,
                               const char* label) {
  const std::size_t pixels = static_cast<std::size_t>(info.width) * info.height;
  std::vector<std::byte> dll_rgba(pixels * 4u);
  std::vector<std::byte> native_rgba(pixels * 4u);
  std::vector<std::byte> dll_pcm((std::max)(dll.audio_max_packet_size(), 1u));
  std::vector<std::byte> native_pcm((std::max)(native.audio_max_packet_size(), 1u));
  const bool with_audio = native.active_audio_track() >= 0;

  double worst_rmse = 0.0;
  double worst_ms = 0.0;
  double total_ms = 0.0;
  std::uint32_t decoded = 0u;
  for (std::uint32_t i = 0u; i < frames && native.current_frame() < info.frame_count; ++i) {
    const std::uint32_t f = native.current_frame();
    std::size_t dll_pcm_bytes = 0u;
    std::size_t native_pcm_bytes = 0u;
    ASSERT_TRUE(dll.decode_next_frame(dll_rgba, with_audio ? std::span<std::byte>(dll_pcm) : std::span<std::byte>{},
                                      dll_pcm_bytes));
    const auto t0 = std::chrono::steady_clock::now();
    bool ok = false;
    try {
      ok = native.decode_next_frame(
          native_rgba, with_audio ? std::span<std::byte>(native_pcm) : std::span<std::byte>{}, native_pcm_bytes);
    } catch (const std::exception& e) {
      FAIL() << label << " frame " << f << " (keyframe=" << info.frames[f].keyframe
             << "): pure-C++ decode failed: " << e.what();
    }
    const double ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    ASSERT_TRUE(ok) << label << " frame " << f;
    worst_ms = (std::max)(worst_ms, ms);
    total_ms += ms;
    ++decoded;

    const double rmse = rgb_rmse(dll_rgba, native_rgba, pixels);
    worst_rmse = (std::max)(worst_rmse, rmse);
    ASSERT_LT(rmse, 4.0) << label << " first diverging frame " << f << " (keyframe=" << info.frames[f].keyframe
                         << ") RGB RMSE=" << rmse;
    if (with_audio) {
      EXPECT_EQ(native_pcm_bytes, dll_pcm_bytes) << label << " PCM size mismatch on frame " << f;
    }
    EXPECT_LT(ms, 50.0) << label << " frame " << f << " (keyframe=" << info.frames[f].keyframe
                        << ") took " << ms << " ms";
  }
  std::printf("[bink2] %s: %u frames, worst RMSE %.3f, decode+convert mean %.2f ms, worst %.2f ms\n", label,
              decoded, worst_rmse, decoded ? total_ms / decoded : 0.0, worst_ms);
}

}  // namespace

TEST(Bink2RealData, PureCppKb2gVideoMatchesNativeDllOnMenuLoopAndIntro) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const std::filesystem::path data{dir};
  const std::filesystem::path dll_path = data.parent_path() / "bink2w64.dll";
  const std::filesystem::path menu_loop = data / "Video" / "MainMenuLoop.bk2";
  const std::filesystem::path intro = data / "Video" / "Intro.bk2";
  if (!std::filesystem::exists(menu_loop) || !std::filesystem::exists(intro)) {
    GTEST_SKIP() << "MainMenuLoop.bk2 or Intro.bk2 not present in FO4_DATA_DIR/Video";
  }
  if (!std::filesystem::exists(dll_path) || !fo4::video::bink2_runtime_available(dll_path)) {
    GTEST_SKIP() << "bink2w64.dll runtime not available alongside FO4_DATA_DIR";
  }

  {
    const auto info = fo4::video::read_bk2_file_info(menu_loop, true);
    auto dll = fo4::video::Bink2Decoder::open_file(menu_loop, dll_path, -1);
    auto native = fo4::video::Bink2Decoder::open_file_native(menu_loop, -1);
    expect_native_matches_dll(*dll, *native, info, 180u, "MainMenuLoop");
    if (HasFatalFailure()) return;

    std::uint32_t kf = 90u;
    while (kf > 0u && !info.frames[kf].keyframe) --kf;
    for (const std::uint32_t target : {kf, kf + 5u, 0u}) {
      dll->seek_frame(target);
      native->seek_frame(target);
      expect_native_matches_dll(*dll, *native, info, 15u, "MainMenuLoop after seek");
      if (HasFatalFailure()) return;
    }
  }

  {
    const auto info = fo4::video::read_bk2_file_info(intro, true);
    ASSERT_FALSE(info.audio_tracks.empty());
    auto dll = fo4::video::Bink2Decoder::open_file(intro, dll_path, 0);
    auto native = fo4::video::Bink2Decoder::open_file_native(intro, 0);
    expect_native_matches_dll(*dll, *native, info, 360u, "Intro");
  }
}

}  // namespace test_bink2_real_suite
