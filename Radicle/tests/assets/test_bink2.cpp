#include "fo4/c_api_video.h"
#include "fo4/core/error.hpp"
#include "fo4/video/bink2.hpp"
#include "fo4/video/bink2_decoder.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void push_u16(std::vector<std::byte>& out, std::uint16_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFFu));
  out.push_back(static_cast<std::byte>((value >> 8u) & 0xFFu));
}

void push_u32(std::vector<std::byte>& out, std::uint32_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFFu));
  out.push_back(static_cast<std::byte>((value >> 8u) & 0xFFu));
  out.push_back(static_cast<std::byte>((value >> 16u) & 0xFFu));
  out.push_back(static_cast<std::byte>((value >> 24u) & 0xFFu));
}

void write_u32(std::vector<std::byte>& out, std::size_t offset, std::uint32_t value) {
  out[offset] = static_cast<std::byte>(value & 0xFFu);
  out[offset + 1] = static_cast<std::byte>((value >> 8u) & 0xFFu);
  out[offset + 2] = static_cast<std::byte>((value >> 16u) & 0xFFu);
  out[offset + 3] = static_cast<std::byte>((value >> 24u) & 0xFFu);
}

struct SyntheticTrack {
  std::uint32_t max_decoded{154624};
  std::uint16_t sample_rate{48000};
  std::uint16_t flags{0x7000};
  std::uint32_t track_id{0};
};

std::vector<std::byte> make_bk2(char revision,
                                std::uint32_t width,
                                std::uint32_t height,
                                std::uint32_t fps_num,
                                std::uint32_t fps_den,
                                std::uint32_t flags,
                                const std::vector<SyntheticTrack>& tracks,
                                const std::vector<std::vector<std::byte>>& frames,
                                const std::vector<bool>& keyframes) {
  std::vector<std::byte> out;
  out.push_back(static_cast<std::byte>('K'));
  out.push_back(static_cast<std::byte>('B'));
  out.push_back(static_cast<std::byte>('2'));
  out.push_back(static_cast<std::byte>(revision));
  push_u32(out, 0);
  push_u32(out, static_cast<std::uint32_t>(frames.size()));
  std::uint32_t max_frame = 0;
  for (const auto& frame : frames) {
    if (frame.size() > max_frame) max_frame = static_cast<std::uint32_t>(frame.size());
  }
  push_u32(out, max_frame);
  push_u32(out, static_cast<std::uint32_t>(frames.size()));
  push_u32(out, width);
  push_u32(out, height);
  push_u32(out, fps_num);
  push_u32(out, fps_den);
  push_u32(out, flags);
  push_u32(out, static_cast<std::uint32_t>(tracks.size()));

  if (revision == 'i' || revision == 'j' || revision == 'k' || revision == 'n') {
    push_u32(out, 0);
  }

  for (const auto& t : tracks) push_u32(out, t.max_decoded);
  for (const auto& t : tracks) {
    push_u16(out, t.sample_rate);
    push_u16(out, t.flags);
  }
  for (const auto& t : tracks) push_u32(out, t.track_id);

  const std::size_t table_offset = out.size();
  for (std::size_t i = 0; i <= frames.size(); ++i) {
    push_u32(out, 0);
  }

  for (std::size_t i = 0; i < frames.size(); ++i) {
    while ((out.size() & 3u) != 0u) {
      out.push_back(std::byte{0});
    }
    const std::uint32_t pos = static_cast<std::uint32_t>(out.size());
    const std::uint32_t entry = pos | (keyframes[i] ? 1u : 0u);
    write_u32(out, table_offset + i * 4u, entry);
    out.insert(out.end(), frames[i].begin(), frames[i].end());
  }
  while ((out.size() & 3u) != 0u) {
    out.push_back(std::byte{0});
  }
  write_u32(out, table_offset + frames.size() * 4u, static_cast<std::uint32_t>(out.size()));
  write_u32(out, 4, static_cast<std::uint32_t>(out.size() - 8u));
  return out;
}

std::vector<std::byte> make_frame_payload(const std::vector<std::vector<std::byte>>& audio_packets,
                                          const std::vector<std::byte>& video_payload) {
  std::vector<std::byte> out;
  for (const auto& pkt : audio_packets) {
    push_u32(out, static_cast<std::uint32_t>(pkt.size()));
    out.insert(out.end(), pkt.begin(), pkt.end());
  }
  out.insert(out.end(), video_payload.begin(), video_payload.end());
  return out;
}

struct ContainerDeleter {
  void operator()(radicle_bk2_container* ptr) const { radicle_bk2_container_destroy(ptr); }
};

using ContainerHandle = std::unique_ptr<radicle_bk2_container, ContainerDeleter>;

class TempFile {
 public:
  explicit TempFile(std::string name, const std::vector<std::byte>& bytes)
      : path_(std::filesystem::temp_directory_path() / std::move(name)) {
    std::ofstream stream(path_, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }

  ~TempFile() {
    std::error_code ec;
    std::filesystem::remove(path_, ec);
  }

  [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

 private:
  std::filesystem::path path_;
};

}

TEST(Bink2Container, ParsesKb2gHeaderTracksAndFrameTable) {
  const std::vector<SyntheticTrack> tracks = {
      {154624u, 48000u, 0x7000u, 0u},
      {77312u, 44100u, 0x1000u, 1u},
  };
  const auto frame0 = make_frame_payload(
      {{std::byte{0x11}, std::byte{0x22}}, {}},
      {std::byte{0xAA}, std::byte{0xBB}, std::byte{0xCC}, std::byte{0xEE}, std::byte{0x12}, std::byte{0x34}});
  const auto frame1 = make_frame_payload(
      {{std::byte{0x33}}, {std::byte{0x44}, std::byte{0x55}}},
      {std::byte{0xDD}, std::byte{0xEF}, std::byte{0x01}, std::byte{0x02}, std::byte{0x03}});

  const auto bytes = make_bk2(
      'g', 1920u, 1080u, 24000u, 1001u, fo4::video::kBink2FlagAlpha,
      tracks, {frame0, frame1}, {true, false});

  const auto info = fo4::video::parse_bk2_header(bytes, true);
  EXPECT_EQ(info.revision(), 'g');
  EXPECT_EQ(info.width, 1920u);
  EXPECT_EQ(info.height, 1080u);
  EXPECT_EQ(info.frame_count, 2u);
  EXPECT_EQ(info.fps_num, 24000u);
  EXPECT_EQ(info.fps_den, 1001u);
  EXPECT_TRUE(info.has_alpha);
  EXPECT_EQ(info.file_size, bytes.size());
  ASSERT_EQ(info.audio_tracks.size(), 2u);
  EXPECT_EQ(info.audio_tracks[0].sample_rate, 48000u);
  EXPECT_EQ(info.audio_tracks[0].channels(), 2u);
  EXPECT_TRUE(info.audio_tracks[0].uses_dct());
  EXPECT_EQ(info.audio_tracks[1].sample_rate, 44100u);
  EXPECT_EQ(info.audio_tracks[1].channels(), 1u);
  EXPECT_TRUE(info.audio_tracks[1].uses_dct());
  ASSERT_EQ(info.frames.size(), 2u);
  EXPECT_TRUE(info.frames[0].keyframe);
  EXPECT_FALSE(info.frames[1].keyframe);
  EXPECT_EQ(info.frames[0].size, frame0.size());
  EXPECT_EQ(info.frames[1].size, frame1.size());
  EXPECT_EQ(info.data_offset, info.frames[0].offset);

  const auto f0_span = std::span<const std::byte>(bytes).subspan(info.frames[0].offset, info.frames[0].size);
  const auto demuxed = fo4::video::demux_bk2_frame(f0_span, info.audio_tracks.size());
  ASSERT_EQ(demuxed.audio_packets.size(), 2u);
  EXPECT_EQ(demuxed.audio_packets[0].size(), 2u);
  EXPECT_TRUE(demuxed.audio_packets[1].empty());
  ASSERT_EQ(demuxed.video_packet.size(), 6u);
  EXPECT_EQ(demuxed.video_packet[0], std::byte{0xAA});
}

TEST(Bink2Container, ParsesExtendedKb2jHeaderAndZeroTrackFiles) {
  const auto frame0 = make_frame_payload({}, {std::byte{0x01}, std::byte{0x02}, std::byte{0x03}, std::byte{0x04}});
  const auto bytes = make_bk2('j', 1280u, 720u, 30u, 1u, 0x10u, {}, {frame0}, {true});

  const auto info = fo4::video::parse_bk2_header(bytes, true);
  EXPECT_EQ(info.revision(), 'j');
  EXPECT_EQ(info.width, 1280u);
  EXPECT_EQ(info.height, 720u);
  EXPECT_FALSE(info.has_alpha);
  EXPECT_TRUE(info.audio_tracks.empty());
  ASSERT_EQ(info.frames.size(), 1u);
  EXPECT_EQ(info.frames[0].offset, 56u);
  EXPECT_EQ(info.frames[0].size, 4u);
}

TEST(Bink2Container, ReadsFileInfoFromDiskWithoutLoadingWholePayload) {
  const auto frame0 = make_frame_payload({}, {std::byte{0x10}, std::byte{0x20}, std::byte{0x30}, std::byte{0x40}});
  const auto bytes = make_bk2('g', 640u, 360u, 60u, 1u, 0u, {}, {frame0}, {true});
  const TempFile file("radicle_bk2_test.bk2", bytes);

  const auto info = fo4::video::read_bk2_file_info(file.path(), true);
  EXPECT_EQ(info.width, 640u);
  EXPECT_EQ(info.height, 360u);
  ASSERT_EQ(info.frames.size(), 1u);
  EXPECT_EQ(info.frames[0].size, 4u);
}

TEST(Bink2Container, RejectsMalformedContainersAndTruncatedFrames) {
  const std::vector<std::byte> junk(64, std::byte{0x41});
  EXPECT_THROW((void)fo4::video::parse_bk2_header(junk, false), fo4::parse_error);

  const auto frame0 = make_frame_payload({}, {std::byte{0x01}});
  auto bad_dims = make_bk2('g', 0u, 1080u, 30u, 1u, 0u, {}, {frame0}, {true});
  EXPECT_THROW((void)fo4::video::parse_bk2_header(bad_dims, false), fo4::parse_error);

  auto bad_fps = make_bk2('g', 640u, 480u, 30u, 0u, 0u, {}, {frame0}, {true});
  EXPECT_THROW((void)fo4::video::parse_bk2_header(bad_fps, false), fo4::parse_error);

  auto bad_tracks = make_bk2('g', 640u, 480u, 30u, 1u, 0u, {}, {frame0}, {true});
  write_u32(bad_tracks, 40, 257u);
  EXPECT_THROW((void)fo4::video::parse_bk2_header(bad_tracks, false), fo4::parse_error);

  auto past_end = make_bk2('g', 640u, 480u, 30u, 1u, 0u, {}, {frame0}, {true});
  write_u32(past_end, 48, static_cast<std::uint32_t>(past_end.size() + 4u));
  EXPECT_THROW((void)fo4::video::parse_bk2_header(past_end, true), fo4::parse_error);

  auto truncated_memory = make_bk2('g', 640u, 480u, 30u, 1u, 0u, {}, {frame0}, {true});
  truncated_memory.resize(truncated_memory.size() - 2u);
  EXPECT_THROW((void)fo4::video::parse_bk2_header(truncated_memory, true), fo4::parse_error);
  EXPECT_NO_THROW((void)fo4::video::parse_bk2_header(truncated_memory, false));

  const auto frame1 = make_frame_payload({}, {std::byte{0x02}});
  auto backwards = make_bk2('g', 640u, 480u, 30u, 1u, 0u, {}, {frame0, frame1}, {true, false});
  write_u32(backwards, 48, 44u);
  EXPECT_THROW((void)fo4::video::parse_bk2_header(backwards, true), fo4::parse_error);

  const std::vector<std::byte> bad_frame = {std::byte{0x10}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00}};
  EXPECT_THROW((void)fo4::video::demux_bk2_frame(bad_frame, 1u), fo4::parse_error);
}

TEST(Bink2Decoder, ReportsUnavailableRuntimeCleanlyWhenLibraryIsMissing) {
  EXPECT_FALSE(fo4::video::bink2_runtime_available("nonexistent_bink2w64_missing.dll"));
  EXPECT_FALSE(fo4::video::bink2_runtime_available("nonexistent_bink2w64_missing.dll"));

  const auto frame0 = make_frame_payload({}, {std::byte{0x01}, std::byte{0x02}});
  const auto bytes = make_bk2('g', 320u, 240u, 30u, 1u, 0u, {}, {frame0}, {true});
  EXPECT_THROW(
      (void)fo4::video::Bink2Decoder::open_memory(bytes, "nonexistent_bink2w64_missing.dll"),
      fo4::video::bink2_unavailable_error);
}

TEST(Bink2CApi, ExposesContainerAndGracefulRuntimeProbes) {
  const std::vector<SyntheticTrack> tracks = {{8192u, 44100u, 0x7000u, 7u}};
  const auto frame0 = make_frame_payload({{std::byte{0x01}}}, {std::byte{0x02}, std::byte{0x03}, std::byte{0x04}});
  const auto bytes = make_bk2('g', 800u, 600u, 30u, 1u, 0u, tracks, {frame0}, {true});

  radicle_bk2_info info{};
  ASSERT_EQ(radicle_bk2_read_info(
                reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &info),
            RADICLE_STATUS_OK);
  EXPECT_EQ(info.signature[0], 'K');
  EXPECT_EQ(info.signature[3], 'g');
  EXPECT_EQ(info.width, 800u);
  EXPECT_EQ(info.height, 600u);
  EXPECT_EQ(info.audio_track_count, 1u);

  radicle_bk2_container* raw = nullptr;
  ASSERT_EQ(radicle_bk2_container_open(
                reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &raw),
            RADICLE_STATUS_OK);
  ContainerHandle container(raw);

  radicle_bk2_audio_track* c_tracks = nullptr;
  size_t track_count = 0;
  ASSERT_EQ(radicle_bk2_container_audio_tracks(container.get(), &c_tracks, &track_count), RADICLE_STATUS_OK);
  ASSERT_EQ(track_count, 1u);
  EXPECT_EQ(c_tracks[0].track_id, 7u);
  EXPECT_EQ(c_tracks[0].sample_rate, 44100u);
  EXPECT_EQ(c_tracks[0].channels, 2u);
  EXPECT_EQ(c_tracks[0].uses_dct, 1u);
  radicle_free_bk2_audio_tracks(c_tracks);

  radicle_bk2_frame_entry* c_frames = nullptr;
  size_t frame_count = 0;
  ASSERT_EQ(radicle_bk2_container_frames(container.get(), &c_frames, &frame_count), RADICLE_STATUS_OK);
  ASSERT_EQ(frame_count, 1u);
  EXPECT_EQ(c_frames[0].size, frame0.size());
  EXPECT_EQ(c_frames[0].is_keyframe, 1);
  radicle_free_bk2_frames(c_frames);

  int32_t available = 1;
  ASSERT_EQ(radicle_bk2_runtime_available("nonexistent_bink2w64_missing.dll", &available), RADICLE_STATUS_OK);
  EXPECT_EQ(available, 0);

  radicle_bk2_decoder* decoder = reinterpret_cast<radicle_bk2_decoder*>(0x1);
  EXPECT_EQ(radicle_bk2_decoder_open_memory(
                reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(),
                "nonexistent_bink2w64_missing.dll", 0, &decoder),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(decoder, nullptr);

  EXPECT_EQ(radicle_bk2_read_info(nullptr, 0, &info), RADICLE_STATUS_INVALID_ARGUMENT);
}

namespace {

class SyntheticBitWriter {
 public:
  void write_bit(std::uint32_t bit) { write_bits(bit & 1u, 1); }

  void write_bits(std::uint32_t value, int count) {
    for (int i = 0; i < count; ++i) {
      const std::size_t byte_index = bit_pos_ >> 3u;
      const unsigned int bit_offset = static_cast<unsigned int>(bit_pos_ & 7u);
      if (byte_index >= bytes_.size()) {
        bytes_.push_back(0u);
      }
      if (((value >> i) & 1u) != 0u) {
        bytes_[byte_index] |= static_cast<std::uint8_t>(1u << bit_offset);
      }
      ++bit_pos_;
    }
  }

  void align_32() {
    const std::size_t rem = bit_pos_ & 31u;
    if (rem != 0u) {
      write_bits(0u, static_cast<int>(32u - rem));
    }
  }

  [[nodiscard]] const std::vector<std::uint8_t>& bytes() const noexcept { return bytes_; }

 private:
  std::vector<std::uint8_t> bytes_;
  std::size_t bit_pos_{0};
};

void write_bink_float(SyntheticBitWriter& writer, float value) {
  const std::uint32_t sign = value < 0.0f ? 1u : 0u;
  const float abs_val = std::fabs(value);
  if (abs_val == 0.0f) {
    writer.write_bits(0u, 5);
    writer.write_bits(0u, 23);
    writer.write_bit(0u);
    return;
  }
  int exp = 0;
  const float norm = std::frexp(abs_val, &exp);
  const int clamped_exp = exp < 0 ? 0 : (exp > 31 ? 31 : exp);
  const std::uint32_t mantissa = static_cast<std::uint32_t>(
      std::nearbyint(std::ldexp(norm, 23 + (exp - clamped_exp))));
  writer.write_bits(static_cast<std::uint32_t>(clamped_exp), 5);
  writer.write_bits(mantissa & 0x7FFFFFu, 23);
  writer.write_bit(sign);
}

void write_zero_tail(SyntheticBitWriter& writer, std::uint32_t frame_len) {
  std::uint32_t i = 2u;
  while (i < frame_len) {
    writer.write_bit(1u);
    writer.write_bits(15u, 4);
    writer.write_bits(0u, 4);
    i += 64u * 8u;
  }
}

std::vector<std::uint8_t> build_synthetic_audio_packet(std::uint32_t sample_rate,
                                                       std::uint16_t channels,
                                                       bool use_dct,
                                                       int blocks,
                                                       float c0_left,
                                                       float c1_left,
                                                       float c0_right,
                                                       float c1_right,
                                                       std::uint32_t reported_bytes_override = 0u) {
  const fo4::video::Bink2AudioDecoder probe(sample_rate, channels, use_dct);
  const std::uint32_t transform_channels = use_dct ? channels : 1u;
  const std::uint32_t reported_bytes =
      reported_bytes_override != 0u
          ? reported_bytes_override
          : static_cast<std::uint32_t>(blocks) * probe.block_size() * 2u;

  SyntheticBitWriter writer;
  writer.write_bits(reported_bytes, 32);

  for (int b = 0; b < blocks; ++b) {
    if (use_dct) {
      writer.write_bits(0u, 2);
    }
    for (std::uint32_t ch = 0u; ch < transform_channels; ++ch) {
      const float c0 = (ch == 0u) ? c0_left : c0_right;
      const float c1 = (ch == 0u) ? c1_left : c1_right;
      write_bink_float(writer, c0);
      write_bink_float(writer, c1);
      for (std::uint32_t band = 0u; band < probe.band_count(); ++band) {
        writer.write_bits(0u, 8);
      }
      write_zero_tail(writer, probe.frame_len());
    }
    writer.align_32();
  }
  return writer.bytes();
}

}

TEST(Bink2AudioBitReader, ReadsLsbBitsAndAlignsTo32Bits) {
  const std::vector<std::uint8_t> data = {0xD5u, 0xA3u, 0x0Fu, 0xF0u, 0x5Au, 0x00u, 0x00u, 0x00u};
  fo4::video::BitReader reader(data);

  std::uint32_t v = 0u;
  ASSERT_TRUE(reader.read_bit(v));
  EXPECT_EQ(v, 1u);
  ASSERT_TRUE(reader.read_bits(3, v));
  EXPECT_EQ(v, 2u);
  ASSERT_TRUE(reader.read_bits(4, v));
  EXPECT_EQ(v, 0xDu);
  ASSERT_TRUE(reader.read_bits(8, v));
  EXPECT_EQ(v, 0xA3u);
  EXPECT_EQ(reader.bit_position(), 16u);

  reader.align_32();
  EXPECT_EQ(reader.bit_position(), 32u);
  ASSERT_TRUE(reader.read_bits(8, v));
  EXPECT_EQ(v, 0x5Au);

  EXPECT_FALSE(reader.read_bits(32, v));
  EXPECT_FALSE(reader.ok());
}

TEST(Bink2AudioDecoder, ConfiguresFrameGeometryAcrossSampleRates) {
  const fo4::video::Bink2AudioDecoder dct_48k(48000u, 2u, true);
  EXPECT_EQ(dct_48k.frame_len(), 2048u);
  EXPECT_EQ(dct_48k.overlap_len(), 128u);
  EXPECT_EQ(dct_48k.block_size(), 3840u);
  EXPECT_EQ(dct_48k.band_count(), 25u);

  const fo4::video::Bink2AudioDecoder dct_22k(22050u, 1u, true);
  EXPECT_EQ(dct_22k.frame_len(), 1024u);
  EXPECT_EQ(dct_22k.overlap_len(), 64u);
  EXPECT_EQ(dct_22k.block_size(), 960u);

  const fo4::video::Bink2AudioDecoder dct_11k(11025u, 1u, true);
  EXPECT_EQ(dct_11k.frame_len(), 512u);
  EXPECT_EQ(dct_11k.overlap_len(), 32u);
  EXPECT_EQ(dct_11k.block_size(), 480u);

  const fo4::video::Bink2AudioDecoder rdft_48k(48000u, 2u, false);
  EXPECT_EQ(rdft_48k.frame_len(), 2048u);
  EXPECT_EQ(rdft_48k.overlap_len(), 128u);
  EXPECT_EQ(rdft_48k.block_size(), 1920u);

  EXPECT_THROW((void)fo4::video::Bink2AudioDecoder(0u, 2u, true), std::invalid_argument);
  EXPECT_THROW((void)fo4::video::Bink2AudioDecoder(48000u, 0u, true), std::invalid_argument);
  EXPECT_THROW((void)fo4::video::Bink2AudioDecoder(48000u, 3u, true), std::invalid_argument);
}

TEST(Bink2AudioDecoder, DecodesSyntheticDctStereoSilenceAndDcTone) {
  fo4::video::Bink2AudioDecoder decoder(48000u, 2u, true);

  const auto silence_pkt = build_synthetic_audio_packet(48000u, 2u, true, 2, 0.0f, 0.0f, 0.0f, 0.0f);
  std::vector<std::int16_t> pcm;
  ASSERT_TRUE(decoder.decode_packet(silence_pkt, pcm));
  ASSERT_EQ(pcm.size(), 7680u);
  for (std::int16_t s : pcm) {
    EXPECT_EQ(s, 0);
  }

  decoder.reset();
  const auto dc_pkt = build_synthetic_audio_packet(48000u, 2u, true, 2, 10000.0f, 0.0f, -5000.0f, 0.0f);
  ASSERT_TRUE(decoder.decode_packet(dc_pkt, pcm));
  ASSERT_EQ(pcm.size(), 7680u);

  EXPECT_GT(pcm[256], 0);
  EXPECT_LT(pcm[257], 0);

  const std::vector<std::int16_t> first_run = pcm;
  decoder.reset();
  ASSERT_TRUE(decoder.decode_packet(dc_pkt, pcm));
  EXPECT_EQ(pcm, first_run);
}

TEST(Bink2AudioDecoder, DecodesSyntheticRdftMonoAndStereoPackets) {
  fo4::video::Bink2AudioDecoder mono_decoder(22050u, 1u, false);
  const auto mono_pkt = build_synthetic_audio_packet(22050u, 1u, false, 2, 16000.0f, 0.0f, 0.0f, 0.0f);
  std::vector<std::int16_t> pcm;
  ASSERT_TRUE(mono_decoder.decode_packet(mono_pkt, pcm));
  ASSERT_EQ(pcm.size(), 1920u);
  EXPECT_GT(pcm[128], 0);

  fo4::video::Bink2AudioDecoder stereo_decoder(48000u, 2u, false);
  const auto stereo_pkt = build_synthetic_audio_packet(48000u, 2u, false, 2, 16000.0f, 0.0f, 0.0f, 0.0f);
  ASSERT_TRUE(stereo_decoder.decode_packet(stereo_pkt, pcm));
  ASSERT_EQ(pcm.size(), 3840u);
  EXPECT_GT(pcm[128], 0);
}

TEST(Bink2AudioDecoder, RejectsTruncatedAndCorruptPacketsGracefully) {
  fo4::video::Bink2AudioDecoder decoder(48000u, 2u, true);
  std::vector<std::int16_t> pcm = {1, 2, 3};

  EXPECT_TRUE(decoder.decode_packet(std::span<const std::uint8_t>{}, pcm));
  EXPECT_TRUE(pcm.empty());

  const std::vector<std::uint8_t> too_short = {0x01u, 0x02u};
  EXPECT_FALSE(decoder.decode_packet(too_short, pcm));
  EXPECT_TRUE(pcm.empty());

  const std::vector<std::uint8_t> bad_align = {0x03u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u};
  EXPECT_FALSE(decoder.decode_packet(bad_align, pcm));
  EXPECT_TRUE(pcm.empty());

  const std::vector<std::uint8_t> truncated_body = {
      0x00u, 0x1Eu, 0x00u, 0x00u, 0xFFu, 0xFFu, 0xFFu, 0xFFu,
  };
  EXPECT_FALSE(decoder.decode_packet(truncated_body, pcm));
  EXPECT_TRUE(pcm.empty());

  const std::uint32_t two_block_bytes = decoder.block_size() * 2u * 2u;
  const auto short_pkt = build_synthetic_audio_packet(
      48000u, 2u, true, 1, 10000.0f, 0.0f, -5000.0f, 0.0f, two_block_bytes);
  EXPECT_FALSE(decoder.decode_packet(short_pkt, pcm));
  EXPECT_TRUE(pcm.empty());
}

TEST(Bink2AudioDecoder, PreservesDecoderStateAfterMidBlockAndMultiBlockFailures) {
  fo4::video::Bink2AudioDecoder tested(48000u, 2u, true);
  fo4::video::Bink2AudioDecoder reference(48000u, 2u, true);

  const auto warmup_pkt = build_synthetic_audio_packet(48000u, 2u, true, 1, 10000.0f, 0.0f, -5000.0f, 0.0f);
  std::vector<std::int16_t> tested_pcm;
  std::vector<std::int16_t> reference_pcm;
  ASSERT_TRUE(tested.decode_packet(warmup_pkt, tested_pcm));
  ASSERT_TRUE(reference.decode_packet(warmup_pkt, reference_pcm));
  ASSERT_EQ(tested_pcm, reference_pcm);

  auto mid_block_truncated = build_synthetic_audio_packet(48000u, 2u, true, 1, -12000.0f, 0.0f, 8000.0f, 0.0f);
  ASSERT_GT(mid_block_truncated.size(), 16u);
  mid_block_truncated.resize(4u + ((mid_block_truncated.size() - 4u) * 3u) / 4u);
  EXPECT_FALSE(tested.decode_packet(mid_block_truncated, tested_pcm));
  EXPECT_TRUE(tested_pcm.empty());

  auto multi_block_truncated = build_synthetic_audio_packet(48000u, 2u, true, 2, -12000.0f, 0.0f, 8000.0f, 0.0f);
  ASSERT_GT(multi_block_truncated.size(), 16u);
  multi_block_truncated.resize(multi_block_truncated.size() - 8u);
  EXPECT_FALSE(tested.decode_packet(multi_block_truncated, tested_pcm));
  EXPECT_TRUE(tested_pcm.empty());

  const std::uint32_t two_block_bytes = tested.block_size() * 2u * 2u;
  const auto short_pkt = build_synthetic_audio_packet(
      48000u, 2u, true, 1, -12000.0f, 0.0f, 8000.0f, 0.0f, two_block_bytes);
  EXPECT_FALSE(tested.decode_packet(short_pkt, tested_pcm));
  EXPECT_TRUE(tested_pcm.empty());

  const auto next_pkt = build_synthetic_audio_packet(48000u, 2u, true, 1, 6000.0f, 0.0f, -3000.0f, 0.0f);
  ASSERT_TRUE(tested.decode_packet(next_pkt, tested_pcm));
  ASSERT_TRUE(reference.decode_packet(next_pkt, reference_pcm));
  EXPECT_EQ(tested_pcm, reference_pcm);
}

namespace {

std::vector<std::uint8_t> build_synthetic_kb2g_flat_keyframe(std::uint32_t frame_flags,
                                                             bool with_alpha,
                                                             int y_dc_delta) {
  SyntheticBitWriter writer;
  writer.write_bits(frame_flags, 32);
  writer.write_bit(1u);
  const int planes = with_alpha ? 4 : 3;
  for (int p = 0; p < planes; ++p) {
    if (p == 1 || p == 2) {
      writer.write_bit(1u);
      writer.write_bit(0u);
    } else {
      writer.write_bit(1u);
      if ((frame_flags & 0x40000u) == 0u) {
        writer.write_bit(0u);
      }
      if (p == 0 && y_dc_delta != 0) {
        writer.write_bit(1u);
        const int abs_d = std::abs(y_dc_delta);
        for (int b = 0; b < 16; ++b) {
          if (b == 0) {
            for (int k = 0; k < abs_d; ++k) {
              writer.write_bit(1u);
            }
            writer.write_bit(0u);
            writer.write_bit(y_dc_delta < 0 ? 1u : 0u);
          } else {
            writer.write_bit(0u);
          }
        }
      } else {
        writer.write_bit(0u);
      }
    }
  }
  writer.align_32();
  return writer.bytes();
}

std::vector<std::uint8_t> build_synthetic_kb2g_skip_pframe(std::uint32_t frame_flags) {
  SyntheticBitWriter writer;
  writer.write_bits(frame_flags, 32);
  writer.write_bits(0u, 3);
  writer.align_32();
  return writer.bytes();
}

}

TEST(Bink2VideoBitReader, ReadsOnesZerosPeekSkipAndByteSeek) {
  const std::vector<std::uint8_t> data = {0xF7u, 0x10u, 0xABu, 0xCDu};
  fo4::video::BitReader reader(data);

  EXPECT_EQ(reader.peek_bits(4), 0x7u);
  std::uint32_t v = 0u;
  ASSERT_TRUE(reader.read_ones(12u, v));
  EXPECT_EQ(v, 3u);
  EXPECT_EQ(reader.bit_position(), 4u);

  ASSERT_TRUE(reader.read_ones(3u, v));
  EXPECT_EQ(v, 3u);
  EXPECT_EQ(reader.bit_position(), 7u);

  reader.align_8();
  EXPECT_EQ(reader.bit_position(), 8u);

  ASSERT_TRUE(reader.read_zeros(12u, v));
  EXPECT_EQ(v, 4u);
  EXPECT_EQ(reader.bit_position(), 13u);

  ASSERT_TRUE(reader.seek_byte(2u));
  ASSERT_TRUE(reader.read_bits(8, v));
  EXPECT_EQ(v, 0xABu);
  ASSERT_TRUE(reader.skip_bits(8u));
  EXPECT_EQ(reader.bits_remaining(), 0u);
  EXPECT_FALSE(reader.skip_bits(1u));
  EXPECT_FALSE(reader.seek_byte(5u));
}

TEST(Bink2VideoDecoder, ValidatesConstructorParametersAndGeometry) {
  const fo4::video::Bink2VideoDecoder dec('g', 1920u, 1080u, 0u);
  EXPECT_EQ(dec.revision(), 'g');
  EXPECT_EQ(dec.width(), 1920u);
  EXPECT_EQ(dec.height(), 1080u);
  EXPECT_EQ(dec.aligned_width(), 1920u);
  EXPECT_EQ(dec.aligned_height(), 1088u);
  EXPECT_FALSE(dec.has_alpha());
  EXPECT_FALSE(dec.has_reference());

  const fo4::video::Bink2VideoDecoder dec_alpha('h', 64u, 48u, fo4::video::kBink2FlagAlpha);
  EXPECT_TRUE(dec_alpha.has_alpha());
  EXPECT_EQ(dec_alpha.aligned_width(), 64u);
  EXPECT_EQ(dec_alpha.aligned_height(), 64u);

  EXPECT_THROW((void)fo4::video::Bink2VideoDecoder('f', 320u, 240u, 0u), std::invalid_argument);
  EXPECT_THROW((void)fo4::video::Bink2VideoDecoder('g', 0u, 240u, 0u), std::invalid_argument);
  EXPECT_THROW((void)fo4::video::Bink2VideoDecoder('g', 8000u, 240u, 0u), std::invalid_argument);
  EXPECT_THROW((void)fo4::video::Bink2VideoDecoder('g', 320u, 5000u, 0u), std::invalid_argument);
}

TEST(Bink2VideoDecoder, DecodesSyntheticKb2gKeyframeSkipAndAlphaFrames) {
  fo4::video::Bink2VideoDecoder decoder('g', 32u, 32u, 0u);
  const auto kf_pkt = build_synthetic_kb2g_flat_keyframe(0xC000u, false, 2);

  fo4::video::Bink2VideoFrame kf;
  ASSERT_TRUE(decoder.decode_frame(kf_pkt, true, kf));
  EXPECT_TRUE(decoder.has_reference());
  EXPECT_EQ(decoder.last_frame_flags(), 0xC000u);
  EXPECT_EQ(kf.width, 32u);
  EXPECT_EQ(kf.height, 32u);
  EXPECT_EQ(kf.chroma_width, 16u);
  EXPECT_EQ(kf.chroma_height, 16u);
  EXPECT_TRUE(kf.keyframe);
  EXPECT_FALSE(kf.has_alpha());
  ASSERT_EQ(kf.y.size(), 1024u);
  ASSERT_EQ(kf.cb.size(), 256u);
  ASSERT_EQ(kf.cr.size(), 256u);
  EXPECT_EQ(kf.y[0], 132u);
  EXPECT_EQ(kf.cb[0], 128u);
  EXPECT_EQ(kf.cr[0], 128u);

  const auto skip_pkt = build_synthetic_kb2g_skip_pframe(0xC000u);
  fo4::video::Bink2VideoFrame pf;
  ASSERT_TRUE(decoder.decode_frame(skip_pkt, false, pf));
  EXPECT_FALSE(pf.keyframe);
  EXPECT_EQ(pf.y, kf.y);
  EXPECT_EQ(pf.cb, kf.cb);
  EXPECT_EQ(pf.cr, kf.cr);

  fo4::video::Bink2VideoDecoder alpha_decoder('g', 32u, 32u, fo4::video::kBink2FlagAlpha);
  const auto alpha_pkt = build_synthetic_kb2g_flat_keyframe(0xC000u, true, 0);
  fo4::video::Bink2VideoFrame alpha_frame;
  ASSERT_TRUE(alpha_decoder.decode_frame(alpha_pkt, true, alpha_frame));
  EXPECT_TRUE(alpha_frame.has_alpha());
  ASSERT_EQ(alpha_frame.alpha.size(), 1024u);
  EXPECT_EQ(alpha_frame.alpha[0], 128u);
}

TEST(Bink2VideoDecoder, RejectsMalformedPacketsAndPreservesReferenceState) {
  fo4::video::Bink2VideoDecoder decoder('g', 32u, 32u, 0u);
  fo4::video::Bink2VideoFrame frame;

  const auto skip_pkt = build_synthetic_kb2g_skip_pframe(0xC000u);
  EXPECT_FALSE(decoder.decode_frame(skip_pkt, false, frame));
  EXPECT_TRUE(frame.empty());
  EXPECT_FALSE(decoder.has_reference());

  const std::vector<std::uint8_t> short_pkt = {0x01u, 0x02u};
  EXPECT_FALSE(decoder.decode_frame(short_pkt, true, frame));
  EXPECT_TRUE(frame.empty());

  const auto valid_kf = build_synthetic_kb2g_flat_keyframe(0xC000u, false, 1);
  fo4::video::Bink2VideoFrame kf;
  ASSERT_TRUE(decoder.decode_frame(valid_kf, true, kf));
  ASSERT_TRUE(decoder.has_reference());

  const std::vector<std::uint8_t> truncated_p = {0x00u, 0xC0u, 0x00u, 0x00u};
  EXPECT_FALSE(decoder.decode_frame(truncated_p, false, frame));
  EXPECT_TRUE(frame.empty());
  EXPECT_TRUE(decoder.has_reference());
  EXPECT_EQ(decoder.last_frame_flags(), 0xC000u);

  fo4::video::Bink2VideoFrame pf;
  ASSERT_TRUE(decoder.decode_frame(skip_pkt, false, pf));
  EXPECT_EQ(pf.y, kf.y);
  EXPECT_EQ(pf.cb, kf.cb);
  EXPECT_EQ(pf.cr, kf.cr);

  fo4::video::Bink2VideoDecoder hd_decoder('g', 1920u, 1080u, 0u);
  const std::vector<std::uint8_t> bad_slice_offset = {
      0x00u, 0xC0u, 0x00u, 0x00u,
      0xFFu, 0x00u, 0x00u, 0x00u,
      0x00u, 0x00u,
  };
  EXPECT_FALSE(hd_decoder.decode_frame(bad_slice_offset, true, frame));
  EXPECT_TRUE(frame.empty());
}

TEST(Bink2VideoDecoder, RejectsSliceOverrunIntoNextSliceWithoutCorruptingReference) {
  auto write_flat_intra_mb = [](SyntheticBitWriter& writer, std::uint32_t frame_flags) {
    writer.write_bit(1u);
    for (int p = 0; p < 3; ++p) {
      if (p == 1 || p == 2) {
        writer.write_bit(1u);
        writer.write_bit(0u);
      } else {
        writer.write_bit(1u);
        if ((frame_flags & 0x40000u) == 0u) {
          writer.write_bit(0u);
        }
        writer.write_bit(0u);
      }
    }
  };

  auto build_two_slice_kf = [&](std::uint32_t frame_flags, std::uint32_t slice0_end_override) {
    SyntheticBitWriter slice0;
    write_flat_intra_mb(slice0, frame_flags);
    write_flat_intra_mb(slice0, frame_flags);
    slice0.align_32();

    SyntheticBitWriter slice1;
    write_flat_intra_mb(slice1, frame_flags);
    write_flat_intra_mb(slice1, frame_flags);
    slice1.align_32();

    const std::uint32_t slice0_end =
        (slice0_end_override != 0u) ? slice0_end_override : static_cast<std::uint32_t>(8u + slice0.bytes().size());

    SyntheticBitWriter pkt;
    pkt.write_bits(frame_flags, 32);
    pkt.write_bits(slice0_end, 32);
    std::vector<std::uint8_t> out = pkt.bytes();
    out.insert(out.end(), slice0.bytes().begin(), slice0.bytes().end());
    out.insert(out.end(), slice1.bytes().begin(), slice1.bytes().end());
    return out;
  };

  auto build_two_slice_skip = [](std::uint32_t frame_flags) {
    SyntheticBitWriter slice0;
    slice0.write_bits(0u, 3);
    slice0.write_bits(0u, 3);
    slice0.align_32();

    SyntheticBitWriter slice1;
    slice1.write_bits(0u, 3);
    slice1.write_bits(0u, 3);
    slice1.align_32();

    const std::uint32_t slice0_end = static_cast<std::uint32_t>(8u + slice0.bytes().size());
    SyntheticBitWriter pkt;
    pkt.write_bits(frame_flags, 32);
    pkt.write_bits(slice0_end, 32);
    std::vector<std::uint8_t> out = pkt.bytes();
    out.insert(out.end(), slice0.bytes().begin(), slice0.bytes().end());
    out.insert(out.end(), slice1.bytes().begin(), slice1.bytes().end());
    return out;
  };

  fo4::video::Bink2VideoDecoder decoder('g', 32u, 128u, 0u);
  const auto valid_kf_pkt = build_two_slice_kf(0xC000u, 0u);
  fo4::video::Bink2VideoFrame kf;
  ASSERT_TRUE(decoder.decode_frame(valid_kf_pkt, true, kf));
  EXPECT_TRUE(decoder.last_slices_in_sync());
  ASSERT_EQ(kf.y.size(), 32u * 128u);

  const auto overrun_pkt = build_two_slice_kf(0xC001u, 9u);
  fo4::video::Bink2VideoFrame bad_frame;
  EXPECT_FALSE(decoder.decode_frame(overrun_pkt, true, bad_frame));
  EXPECT_TRUE(bad_frame.empty());
  EXPECT_TRUE(decoder.has_reference());
  EXPECT_EQ(decoder.last_frame_flags(), 0xC000u);

  const auto skip_pkt = build_two_slice_skip(0xC000u);
  fo4::video::Bink2VideoFrame pf;
  ASSERT_TRUE(decoder.decode_frame(skip_pkt, false, pf));
  EXPECT_TRUE(decoder.last_slices_in_sync());
  EXPECT_EQ(pf.y, kf.y);
  EXPECT_EQ(pf.cb, kf.cb);
  EXPECT_EQ(pf.cr, kf.cr);
}

TEST(Bink2VideoColorConversion, ConvertsYCbCr420ToRgba8AndValidatesBounds) {
  fo4::video::Bink2VideoFrame frame;
  frame.width = 4u;
  frame.height = 4u;
  frame.chroma_width = 2u;
  frame.chroma_height = 2u;
  frame.y.assign(16u, 128u);
  frame.cb.assign(4u, 128u);
  frame.cr.assign(4u, 128u);

  std::vector<std::uint8_t> rgba;
  fo4::video::convert_bink2_frame_to_rgba8(frame, rgba);
  ASSERT_EQ(rgba.size(), 64u);
  for (std::size_t i = 0; i < 16u; ++i) {
    EXPECT_EQ(rgba[i * 4u + 0u], 128u);
    EXPECT_EQ(rgba[i * 4u + 1u], 128u);
    EXPECT_EQ(rgba[i * 4u + 2u], 128u);
    EXPECT_EQ(rgba[i * 4u + 3u], 255u);
  }

  frame.alpha.assign(16u, 77u);
  frame.y.assign(16u, 76u);
  frame.cb.assign(4u, 84u);
  frame.cr.assign(4u, 255u);
  fo4::video::convert_bink2_frame_to_rgba8(frame, rgba);
  EXPECT_GT(rgba[0], 245u);
  EXPECT_LT(rgba[1], 10u);
  EXPECT_LT(rgba[2], 10u);
  EXPECT_EQ(rgba[3], 77u);

  std::vector<std::uint8_t> too_small(8u);
  EXPECT_THROW(fo4::video::convert_bink2_frame_to_rgba8(frame, std::span<std::uint8_t>(too_small)),
               std::invalid_argument);
}

TEST(Bink2CApi, NativeDecoderDecodesMemoryFileAudioAndSeeksWithoutExternalDll) {
  const std::vector<std::byte> kf_video = {
      std::byte{0x00}, std::byte{0xC0}, std::byte{0x00}, std::byte{0x00},
      std::byte{0x0C}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
      std::byte{0x53}, std::byte{0x53}, std::byte{0x00}, std::byte{0x00},
      std::byte{0x53}, std::byte{0x53}, std::byte{0x00}, std::byte{0x00},
  };
  const std::vector<std::byte> skip_video = {
      std::byte{0x00}, std::byte{0xC0}, std::byte{0x00}, std::byte{0x00},
      std::byte{0x0C}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
      std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
      std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
  };

  const auto audio_u8 = build_synthetic_audio_packet(48000u, 2u, true, 1, 100.0f, 0.0f, -100.0f, 0.0f);
  std::vector<std::byte> audio_pkt(audio_u8.size());
  for (std::size_t i = 0; i < audio_u8.size(); ++i) {
    audio_pkt[i] = static_cast<std::byte>(audio_u8[i]);
  }

  const std::vector<SyntheticTrack> tracks = {{32768u, 48000u, 0x7000u, 0u}};
  const auto frame0 = make_frame_payload({audio_pkt}, kf_video);
  const auto frame1 = make_frame_payload({audio_pkt}, skip_video);
  const auto bk2 = make_bk2('g', 32u, 128u, 30u, 1u, 0u, tracks, {frame0, frame1}, {true, false});

  struct DecoderDeleter {
    void operator()(radicle_bk2_decoder* ptr) const { radicle_bk2_decoder_destroy(ptr); }
  };
  using DecoderHandle = std::unique_ptr<radicle_bk2_decoder, DecoderDeleter>;

  radicle_bk2_decoder* raw = nullptr;
  ASSERT_EQ(radicle_bk2_decoder_open_memory_native(
                reinterpret_cast<const uint8_t*>(bk2.data()), bk2.size(), 0, &raw),
            RADICLE_STATUS_OK);
  DecoderHandle decoder(raw);

  radicle_bk2_decoder_info info{};
  ASSERT_EQ(radicle_bk2_decoder_get_info(decoder.get(), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.width, 32u);
  EXPECT_EQ(info.height, 128u);
  EXPECT_EQ(info.frame_count, 2u);
  EXPECT_EQ(info.current_frame, 0u);
  EXPECT_EQ(info.fps_num, 30u);
  EXPECT_EQ(info.fps_den, 1u);
  EXPECT_EQ(info.audio_track_count, 1u);
  EXPECT_EQ(info.active_audio_track, 0);
  EXPECT_EQ(info.audio_sample_rate, 48000u);
  EXPECT_EQ(info.audio_channels, 2u);
  EXPECT_EQ(info.audio_bits_per_sample, 16u);
  EXPECT_EQ(info.audio_max_packet_size, 32768u);

  std::vector<uint8_t> rgba0(static_cast<std::size_t>(info.width) * info.height * 4u);
  std::vector<uint8_t> rgba1(rgba0.size());
  std::vector<uint8_t> pcm(info.audio_max_packet_size);
  size_t pcm_bytes = 0u;
  int32_t eof = 1;

  ASSERT_EQ(radicle_bk2_decoder_decode_next_frame(
                decoder.get(), rgba0.data(), rgba0.size(), pcm.data(), pcm.size(), &pcm_bytes, &eof),
            RADICLE_STATUS_OK);
  EXPECT_EQ(eof, 0);
  EXPECT_GT(pcm_bytes, 0u);
  EXPECT_EQ(rgba0[3], 255u);

  ASSERT_EQ(radicle_bk2_decoder_decode_next_frame(
                decoder.get(), rgba1.data(), rgba1.size(), pcm.data(), pcm.size(), &pcm_bytes, &eof),
            RADICLE_STATUS_OK);
  EXPECT_EQ(eof, 0);
  EXPECT_GT(pcm_bytes, 0u);
  EXPECT_EQ(rgba1, rgba0);

  ASSERT_EQ(radicle_bk2_decoder_decode_next_frame(
                decoder.get(), rgba1.data(), rgba1.size(), pcm.data(), pcm.size(), &pcm_bytes, &eof),
            RADICLE_STATUS_OK);
  EXPECT_EQ(eof, 1);
  EXPECT_EQ(pcm_bytes, 0u);

  ASSERT_EQ(radicle_bk2_decoder_seek(decoder.get(), 1u), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_bk2_decoder_decode_next_frame(
                decoder.get(), rgba1.data(), rgba1.size(), nullptr, 0u, &pcm_bytes, &eof),
            RADICLE_STATUS_OK);
  EXPECT_EQ(eof, 0);
  EXPECT_EQ(pcm_bytes, 0u);
  EXPECT_EQ(rgba1, rgba0);

  EXPECT_EQ(radicle_bk2_decoder_seek(decoder.get(), 2u), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_bk2_decoder_decode_next_frame(
                decoder.get(), rgba0.data(), 8u, nullptr, 0u, &pcm_bytes, &eof),
            RADICLE_STATUS_OK);

  ASSERT_EQ(radicle_bk2_decoder_seek(decoder.get(), 0u), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_bk2_decoder_decode_next_frame(
                decoder.get(), rgba0.data(), 8u, nullptr, 0u, &pcm_bytes, &eof),
            RADICLE_STATUS_INVALID_ARGUMENT);

  const TempFile file("radicle_bk2_native_capi_test.bk2", bk2);
  radicle_bk2_decoder* file_raw = nullptr;
  ASSERT_EQ(radicle_bk2_decoder_open_file_native(file.path().string().c_str(), -1, &file_raw),
            RADICLE_STATUS_OK);
  DecoderHandle file_decoder(file_raw);
  ASSERT_EQ(radicle_bk2_decoder_get_info(file_decoder.get(), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.active_audio_track, -1);
  ASSERT_EQ(radicle_bk2_decoder_decode_next_frame(
                file_decoder.get(), rgba1.data(), rgba1.size(), nullptr, 0u, &pcm_bytes, &eof),
            RADICLE_STATUS_OK);
  EXPECT_EQ(eof, 0);
  EXPECT_EQ(pcm_bytes, 0u);
  EXPECT_EQ(rgba1, rgba0);

  radicle_bk2_decoder* bad = reinterpret_cast<radicle_bk2_decoder*>(0x1);
  EXPECT_EQ(radicle_bk2_decoder_open_memory_native(nullptr, 0u, 0, &bad), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bad, nullptr);
  EXPECT_EQ(radicle_bk2_decoder_open_memory_native(
                reinterpret_cast<const uint8_t*>(bk2.data()), bk2.size(), 5, &bad),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_bk2_decoder_open_file_native("nonexistent_radicle_video_missing.bk2", 0, &bad),
            RADICLE_STATUS_IO_ERROR);
}
