#include "fo4/video/bink2.hpp"
#include "fo4/video/bink2_decoder.hpp"
#include "real_data.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <stdexcept>
#include <vector>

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
