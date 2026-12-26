#include "material_asset_test_support.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/audio/sound_container.hpp"
#include "fo4/audio/voice_effects.hpp"
#include "fo4/audio/voice_library.hpp"
#include "fo4/audio/weapon_sounds.hpp"
#include "fo4/audio/xwma_decoder.hpp"
#include "fo4/c_api_behavior.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_sound.h"
#include "fo4/core/error.hpp"
#include "temp_dir.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace test_sound_container_suite {

using fo4::audio::SoundContainer;
using fo4::audio::parse_sound_container;

namespace {

void append_u16(std::vector<std::byte>& out, std::uint16_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFFu));
  out.push_back(static_cast<std::byte>((value >> 8u) & 0xFFu));
}

void append_u32(std::vector<std::byte>& out, std::uint32_t value) {
  append_u16(out, static_cast<std::uint16_t>(value & 0xFFFFu));
  append_u16(out, static_cast<std::uint16_t>((value >> 16u) & 0xFFFFu));
}

void append_signature(std::vector<std::byte>& out, const char* id) {
  for (int i = 0; i < 4; ++i) {
    out.push_back(static_cast<std::byte>(id[i]));
  }
}

void set_u16(std::vector<std::byte>& bytes, std::size_t offset, std::uint16_t value) {
  bytes[offset] = static_cast<std::byte>(value & 0xFFu);
  bytes[offset + 1] = static_cast<std::byte>((value >> 8u) & 0xFFu);
}

void set_u32(std::vector<std::byte>& bytes, std::size_t offset, std::uint32_t value) {
  bytes[offset] = static_cast<std::byte>(value & 0xFFu);
  bytes[offset + 1] = static_cast<std::byte>((value >> 8u) & 0xFFu);
  bytes[offset + 2] = static_cast<std::byte>((value >> 16u) & 0xFFu);
  bytes[offset + 3] = static_cast<std::byte>((value >> 24u) & 0xFFu);
}

void overwrite_signature(std::vector<std::byte>& bytes, std::size_t offset, const char* id) {
  for (int i = 0; i < 4; ++i) {
    bytes[offset + static_cast<std::size_t>(i)] = static_cast<std::byte>(id[i]);
  }
}

std::size_t find_signature(const std::vector<std::byte>& bytes, const char* id) {
  for (std::size_t i = 0; i + 4 <= bytes.size(); ++i) {
    bool match = true;
    for (int k = 0; k < 4; ++k) {
      if (bytes[i + static_cast<std::size_t>(k)] != static_cast<std::byte>(id[k])) {
        match = false;
        break;
      }
    }
    if (match) {
      return i;
    }
  }
  return bytes.size();
}

std::vector<std::byte> format_payload(std::uint16_t tag = 0x0161,
                                      std::uint16_t channels = 1,
                                      std::uint32_t rate = 44100,
                                      std::uint16_t bits = 16) {
  std::vector<std::byte> out;
  append_u16(out, tag);
  append_u16(out, channels);
  append_u32(out, rate);
  append_u32(out, 8000);
  append_u16(out, 1487);
  append_u16(out, bits);
  append_u16(out, 0);
  return out;
}

void append_chunk(std::vector<std::byte>& out, const char* id, const std::vector<std::byte>& payload) {
  append_signature(out, id);
  append_u32(out, static_cast<std::uint32_t>(payload.size()));
  out.insert(out.end(), payload.begin(), payload.end());
  if ((payload.size() & 1u) != 0) {
    out.push_back(std::byte{0});
  }
}

std::vector<std::byte> make_riff(const std::vector<std::byte>& body) {
  std::vector<std::byte> out;
  append_signature(out, "RIFF");
  append_u32(out, static_cast<std::uint32_t>(body.size() + 4));
  append_signature(out, "XWMA");
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

std::vector<std::byte> make_xwm(std::uint16_t tag = 0x0161,
                                std::uint16_t channels = 1,
                                std::uint32_t rate = 44100,
                                std::uint16_t bits = 16,
                                std::size_t dpds_size = 8,
                                std::size_t data_size = 16) {
  std::vector<std::byte> body;
  append_chunk(body, "fmt ", format_payload(tag, channels, rate, bits));
  append_chunk(body, "dpds", std::vector<std::byte>(dpds_size, std::byte{0}));
  append_chunk(body, "data", std::vector<std::byte>(data_size, std::byte{0x11}));
  return make_riff(body);
}

std::vector<std::byte> wrap_in_fuze(const std::vector<std::byte>& xwm, std::uint32_t lip_size = 8) {
  std::vector<std::byte> out;
  append_signature(out, "FUZE");
  append_u32(out, 1);
  append_u32(out, lip_size);
  out.resize(out.size() + lip_size, std::byte{0x20});
  out.insert(out.end(), xwm.begin(), xwm.end());
  return out;
}

}  // namespace

// Detects: a bare xwm whose format, packet count and payload offsets must be reported exactly.
TEST(SoundContainer, ParsesABareXwmStream) {
  const auto bytes = make_xwm();
  const auto container = parse_sound_container(bytes);
  EXPECT_FALSE(container.fuz);
  EXPECT_EQ(container.lip_offset, 0u);
  EXPECT_EQ(container.lip_size, 0u);
  EXPECT_EQ(container.riff_offset, 0u);
  EXPECT_EQ(container.riff_size, bytes.size() - 8u);
  EXPECT_EQ(container.format.format_tag, 0x0161u);
  EXPECT_EQ(container.format.channels, 1u);
  EXPECT_EQ(container.format.sample_rate, 44100u);
  EXPECT_EQ(container.format.average_bytes_per_second, 8000u);
  EXPECT_EQ(container.format.block_align, 1487u);
  EXPECT_EQ(container.format.bits_per_sample, 16u);
  EXPECT_EQ(container.packet_count, 2u);
  EXPECT_EQ(container.data_size, 16u);
  EXPECT_EQ(container.data_offset + container.data_size, bytes.size());
  EXPECT_EQ(bytes[container.data_offset], std::byte{0x11});
}

// Detects: a FUZE wrapper whose lip prefix must stay counted in every reported offset.
TEST(SoundContainer, ParsesAFuzeWrapperAndKeepsTheLipPrefixOffsets) {
  const auto bytes = wrap_in_fuze(make_xwm(), 8);
  const auto container = parse_sound_container(bytes);
  EXPECT_TRUE(container.fuz);
  EXPECT_EQ(container.lip_offset, 12u);
  EXPECT_EQ(container.lip_size, 8u);
  EXPECT_EQ(container.riff_offset, 20u);
  EXPECT_EQ(container.format.sample_rate, 44100u);
  EXPECT_EQ(container.data_offset + container.data_size, bytes.size());
}

// Detects: a zero-length lip, which shipped files must accept and which still reports the wrapper.
TEST(SoundContainer, ParsesAFuzeWrapperWithAnEmptyLip) {
  const auto bytes = wrap_in_fuze(make_xwm(), 0);
  const auto container = parse_sound_container(bytes);
  EXPECT_TRUE(container.fuz);
  EXPECT_EQ(container.lip_offset, 12u);
  EXPECT_EQ(container.lip_size, 0u);
  EXPECT_EQ(container.riff_offset, 12u);
}

// Detects: a FUZE version other than the measured 1, which must be refused.
TEST(SoundContainer, RejectsAnUnsupportedFuzeVersion) {
  auto bytes = wrap_in_fuze(make_xwm());
  set_u32(bytes, 4, 2);
  EXPECT_THROW(parse_sound_container(bytes), fo4::parse_error);
}

// Detects: a lip size that must not be trusted past the end of the buffer.
TEST(SoundContainer, RejectsAFuzeLipSizePastTheEnd) {
  auto bytes = wrap_in_fuze(make_xwm());
  set_u32(bytes, 8, 100000);
  EXPECT_THROW(parse_sound_container(bytes), fo4::parse_error);
}

// Detects: a payload that is neither FUZE nor RIFF and must be refused.
TEST(SoundContainer, RejectsANonRiffPayload) {
  const auto bytes = std::vector<std::byte>(32, std::byte{0});
  EXPECT_THROW(parse_sound_container(bytes), fo4::parse_error);
}

// Detects: a RIFF form other than the measured XWMA, which must be refused.
TEST(SoundContainer, RejectsANonXwmaRiffForm) {
  auto bytes = make_xwm();
  overwrite_signature(bytes, 8, "WAVE");
  EXPECT_THROW(parse_sound_container(bytes), fo4::parse_error);
}

// Detects: a declared RIFF size that must not run past the buffer.
TEST(SoundContainer, RejectsARiffSizePastTheEnd) {
  auto bytes = make_xwm();
  set_u32(bytes, 4, static_cast<std::uint32_t>(bytes.size() + 64));
  EXPECT_THROW(parse_sound_container(bytes), fo4::parse_error);
}

// Detects: trailing bytes that must not follow the declared stream, which the measured files never carry.
TEST(SoundContainer, RejectsTrailingBytesAfterTheRiffStream) {
  auto bytes = make_xwm();
  bytes.push_back(std::byte{0});
  EXPECT_THROW(parse_sound_container(bytes), fo4::parse_error);
}

// Detects: a codec tag that must match the measured WMA v2 tag.
TEST(SoundContainer, RejectsAWrongFormatTag) {
  EXPECT_THROW(parse_sound_container(make_xwm(0x0001)), fo4::parse_error);
}

// Detects: a zero channel count, which must be refused rather than read as an empty stream.
TEST(SoundContainer, RejectsAZeroChannelCount) {
  EXPECT_THROW(parse_sound_container(make_xwm(0x0161, 0)), fo4::parse_error);
}

// Detects: a non-16-bit sample size, which must be refused rather than decoded as 16-bit.
TEST(SoundContainer, RejectsANon16BitSampleSize) {
  EXPECT_THROW(parse_sound_container(make_xwm(0x0161, 1, 44100, 8)), fo4::parse_error);
}

// Detects: a dpds payload that must be a whole number of 4-byte packet sizes.
TEST(SoundContainer, RejectsAnOddDpdsPayload) {
  EXPECT_THROW(parse_sound_container(make_xwm(0x0161, 1, 44100, 16, 6)), fo4::parse_error);
}

// Detects: an empty data payload, which must be refused rather than reported as a valid stream.
TEST(SoundContainer, RejectsAnEmptyDataChunk) {
  EXPECT_THROW(parse_sound_container(make_xwm(0x0161, 1, 44100, 16, 8, 0)), fo4::parse_error);
}

// Detects: a stream missing the fmt chunk, which must be refused.
TEST(SoundContainer, RejectsAMissingFmtChunk) {
  std::vector<std::byte> body;
  append_chunk(body, "dpds", std::vector<std::byte>(8, std::byte{0}));
  append_chunk(body, "data", std::vector<std::byte>(16, std::byte{0x11}));
  EXPECT_THROW(parse_sound_container(make_riff(body)), fo4::parse_error);
}

// Detects: a stream missing the dpds chunk, which must be refused.
TEST(SoundContainer, RejectsAMissingDpdsChunk) {
  std::vector<std::byte> body;
  append_chunk(body, "fmt ", format_payload());
  append_chunk(body, "data", std::vector<std::byte>(16, std::byte{0x11}));
  EXPECT_THROW(parse_sound_container(make_riff(body)), fo4::parse_error);
}

// Detects: a stream missing the data chunk, which must be refused.
TEST(SoundContainer, RejectsAMissingDataChunk) {
  std::vector<std::byte> body;
  append_chunk(body, "fmt ", format_payload());
  append_chunk(body, "dpds", std::vector<std::byte>(8, std::byte{0}));
  EXPECT_THROW(parse_sound_container(make_riff(body)), fo4::parse_error);
}

// Detects: a chunk id outside the measured fmt/dpds/data set, which must be refused.
TEST(SoundContainer, RejectsAnUnknownChunk) {
  std::vector<std::byte> body;
  append_chunk(body, "fmt ", format_payload());
  append_chunk(body, "dpds", std::vector<std::byte>(8, std::byte{0}));
  append_chunk(body, "junk", std::vector<std::byte>(4, std::byte{0}));
  append_chunk(body, "data", std::vector<std::byte>(16, std::byte{0x11}));
  EXPECT_THROW(parse_sound_container(make_riff(body)), fo4::parse_error);
}

// Detects: a chunk size that must not run past the declared stream end.
TEST(SoundContainer, RejectsAChunkThatRunsPastTheStream) {
  auto bytes = make_xwm();
  const auto data_header = find_signature(bytes, "data");
  ASSERT_LT(data_header, bytes.size());
  set_u32(bytes, data_header + 4, static_cast<std::uint32_t>(bytes.size()));
  EXPECT_THROW(parse_sound_container(bytes), fo4::parse_error);
}

// Detects: a second fmt chunk, which must be refused instead of silently overwriting the format.
TEST(SoundContainer, RejectsADuplicateFmtChunk) {
  std::vector<std::byte> body;
  append_chunk(body, "fmt ", format_payload());
  append_chunk(body, "fmt ", format_payload());
  append_chunk(body, "dpds", std::vector<std::byte>(8, std::byte{0}));
  append_chunk(body, "data", std::vector<std::byte>(16, std::byte{0x11}));
  EXPECT_THROW(parse_sound_container(make_riff(body)), fo4::parse_error);
}

TEST(SoundContainer, RejectsANonZeroWaveFormatExtensionLength) {
  auto bytes = make_xwm();
  const auto fmt_header = find_signature(bytes, "fmt ");
  ASSERT_LT(fmt_header, bytes.size());
  set_u16(bytes, fmt_header + 8 + 16, 4);
  EXPECT_THROW(parse_sound_container(bytes), fo4::parse_error);
}

// Detects: an empty buffer, which must be refused without reading past it.
TEST(SoundContainer, RejectsAnEmptyBuffer) {
  EXPECT_THROW(parse_sound_container(std::vector<std::byte>{}), fo4::parse_error);
}

}  // namespace test_sound_container_suite

namespace test_sound_pcm_suite {

using ba2_fixture::Ba2ReaderTest;
using ba2_fixture::general;
using fo4::audio::SoundContainerKind;
using fo4::audio::decode_sound;
using fo4::audio::decode_wav;
using fo4::audio::read_sound;
using fo4::audio::sound_path_candidates;

namespace {

using Bytes = std::vector<std::byte>;

void put_u16(Bytes& out, std::uint16_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFFu));
  out.push_back(static_cast<std::byte>((value >> 8u) & 0xFFu));
}

void put_u32(Bytes& out, std::uint32_t value) {
  put_u16(out, static_cast<std::uint16_t>(value & 0xFFFFu));
  put_u16(out, static_cast<std::uint16_t>((value >> 16u) & 0xFFFFu));
}

void put_tag(Bytes& out, const char* tag) {
  for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::byte>(tag[i]));
}

void put_chunk(Bytes& out, const char* tag, const Bytes& body) {
  put_tag(out, tag);
  put_u32(out, static_cast<std::uint32_t>(body.size()));
  out.insert(out.end(), body.begin(), body.end());
  if ((body.size() & 1u) != 0) out.push_back(std::byte{0});
}

Bytes fmt_body(std::uint16_t format, std::uint16_t channels, std::uint32_t rate, std::uint16_t bits, bool extensible) {
  Bytes fmt;
  const auto align = static_cast<std::uint16_t>(channels * (bits / 8u));
  put_u16(fmt, extensible ? std::uint16_t{0xFFFE} : format);
  put_u16(fmt, channels);
  put_u32(fmt, rate);
  put_u32(fmt, rate * align);
  put_u16(fmt, align);
  put_u16(fmt, bits);
  if (extensible) {
    put_u16(fmt, 22);
    put_u16(fmt, bits);
    put_u32(fmt, 3);
    put_u16(fmt, format);
    for (int i = 0; i < 14; ++i) fmt.push_back(std::byte{0});
  }
  return fmt;
}

Bytes make_wav(std::uint16_t channels, std::uint32_t rate, std::uint16_t bits, const std::vector<std::uint8_t>& samples,
               bool extensible = false, bool with_odd_chunk = false, std::uint16_t format = 1) {
  Bytes body;
  put_tag(body, "WAVE");
  put_chunk(body, "fmt ", fmt_body(format, channels, rate, bits, extensible));
  if (with_odd_chunk) put_chunk(body, "LIST", Bytes(3, std::byte{0x41}));
  Bytes data;
  for (const auto value : samples) data.push_back(static_cast<std::byte>(value));
  put_chunk(body, "data", data);
  Bytes wav;
  put_tag(wav, "RIFF");
  put_u32(wav, static_cast<std::uint32_t>(body.size()));
  wav.insert(wav.end(), body.begin(), body.end());
  return wav;
}

std::string_view view_of(const Bytes& bytes) {
  return std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

std::vector<std::uint8_t> raw_of(const Bytes& bytes) {
  std::vector<std::uint8_t> out;
  for (const auto b : bytes) out.push_back(std::to_integer<std::uint8_t>(b));
  return out;
}

}  // namespace

TEST(SoundPcm, SixteenBitStereoWavKeepsItsSamplesAndFormat) {
  const std::vector<std::uint8_t> samples{1, 2, 3, 4, 5, 6, 7, 8};
  const auto sound = decode_wav(make_wav(2, 22050, 16, samples));
  EXPECT_EQ(sound.container, SoundContainerKind::wav);
  EXPECT_EQ(sound.sample_rate, 22050u);
  EXPECT_EQ(sound.channels, 2u);
  EXPECT_EQ(sound.bits_per_sample, 16u);
  EXPECT_EQ(sound.bad_packets, 0u);
  EXPECT_EQ(raw_of(sound.pcm), samples);
}

TEST(SoundPcm, EightBitWavStaysUnsignedAndEightBit) {
  const std::vector<std::uint8_t> samples{0, 128, 255, 127};
  const auto sound = decode_wav(make_wav(1, 11025, 8, samples));
  EXPECT_EQ(sound.bits_per_sample, 8u);
  EXPECT_EQ(sound.channels, 1u);
  EXPECT_EQ(raw_of(sound.pcm), samples);
}

TEST(SoundPcm, TwentyFourBitWavKeepsTheHighTwoBytesOfEverySample) {
  const std::vector<std::uint8_t> samples{0x01, 0x02, 0x03, 0x11, 0x12, 0x13, 0x21, 0x22, 0x23, 0x31, 0x32, 0x33};
  const auto sound = decode_wav(make_wav(2, 44100, 24, samples));
  EXPECT_EQ(sound.bits_per_sample, 16u);
  EXPECT_EQ(raw_of(sound.pcm), (std::vector<std::uint8_t>{0x02, 0x03, 0x12, 0x13, 0x22, 0x23, 0x32, 0x33}));
}

TEST(SoundPcm, ThirtyTwoBitWavKeepsTheHighTwoBytesOfEverySample) {
  const std::vector<std::uint8_t> samples{0x01, 0x02, 0x03, 0x04, 0x11, 0x12, 0x13, 0x14};
  const auto sound = decode_wav(make_wav(1, 48000, 32, samples));
  EXPECT_EQ(sound.bits_per_sample, 16u);
  EXPECT_EQ(raw_of(sound.pcm), (std::vector<std::uint8_t>{0x03, 0x04, 0x13, 0x14}));
}

TEST(SoundPcm, PartialTrailingFrameIsDropped) {
  const auto sound = decode_wav(make_wav(2, 22050, 16, {1, 2, 3, 4, 5, 6}));
  EXPECT_EQ(sound.pcm.size(), 4u);
}

TEST(SoundPcm, ExtensiblePcmAndOddSizedChunksBeforeDataDecode) {
  const std::vector<std::uint8_t> samples{9, 8, 7, 6};
  const auto sound = decode_wav(make_wav(1, 32000, 16, samples, true, true));
  EXPECT_EQ(sound.sample_rate, 32000u);
  EXPECT_EQ(raw_of(sound.pcm), samples);
}

TEST(SoundPcm, MalformedWavIsAParseError) {
  const auto good = make_wav(1, 22050, 16, {1, 2, 3, 4});
  Bytes truncated(good.begin(), good.end() - 2);
  EXPECT_THROW(decode_wav(truncated), fo4::parse_error);
  EXPECT_THROW(decode_wav(Bytes{}), fo4::parse_error);
  EXPECT_THROW(decode_wav(make_wav(1, 22050, 16, {1, 2}, false, false, 3)), fo4::parse_error);
  EXPECT_THROW(decode_wav(make_wav(0, 22050, 16, {1, 2})), fo4::parse_error);
  EXPECT_THROW(decode_wav(make_wav(1, 0, 16, {1, 2})), fo4::parse_error);
  EXPECT_THROW(decode_wav(make_wav(1, 22050, 12, {1, 2})), fo4::parse_error);

  Bytes no_fmt;
  Bytes body;
  put_tag(body, "WAVE");
  put_chunk(body, "data", Bytes(4, std::byte{1}));
  put_tag(no_fmt, "RIFF");
  put_u32(no_fmt, static_cast<std::uint32_t>(body.size()));
  no_fmt.insert(no_fmt.end(), body.begin(), body.end());
  EXPECT_THROW(decode_wav(no_fmt), fo4::parse_error);

  Bytes no_data;
  Bytes body2;
  put_tag(body2, "WAVE");
  put_chunk(body2, "fmt ", fmt_body(1, 1, 22050, 16, false));
  put_tag(no_data, "RIFF");
  put_u32(no_data, static_cast<std::uint32_t>(body2.size()));
  no_data.insert(no_data.end(), body2.begin(), body2.end());
  EXPECT_THROW(decode_wav(no_data), fo4::parse_error);
}

TEST(SoundPcm, DecodeSoundRoutesWavAndRejectsUnknownContainers) {
  const auto sound = decode_sound(make_wav(1, 22050, 16, {1, 2, 3, 4}));
  EXPECT_EQ(sound.container, SoundContainerKind::wav);
  EXPECT_EQ(sound.pcm.size(), 4u);
  EXPECT_THROW(decode_sound(Bytes(32, std::byte{0x55})), fo4::parse_error);
  EXPECT_THROW(decode_sound(Bytes{}), fo4::parse_error);
  Bytes fuz;
  put_tag(fuz, "FUZE");
  fuz.resize(32, std::byte{0});
  EXPECT_THROW(decode_sound(fuz), std::exception);
}

// Detects: a preview WAV must keep the canonical header and the decoded sample bytes.
TEST(SoundPcm, EncodeWavRoundTripsThroughDecodeWavAndWritesTheCanonicalHeader) {
  const std::vector<std::uint8_t> samples{1, 2, 3, 4, 5, 6, 7, 8};
  const auto decoded = decode_wav(make_wav(2, 22050, 16, samples));
  const auto wav = fo4::audio::encode_wav(decoded);
  ASSERT_EQ(wav.size(), 44u + samples.size());
  EXPECT_EQ(view_of(wav).substr(0, 4), "RIFF");
  EXPECT_EQ(view_of(wav).substr(8, 8), "WAVEfmt ");
  const auto again = decode_wav(wav);
  EXPECT_EQ(again.sample_rate, 22050u);
  EXPECT_EQ(again.channels, 2u);
  EXPECT_EQ(again.bits_per_sample, 16u);
  EXPECT_EQ(raw_of(again.pcm), samples);
}

TEST(SoundPcm, EncodeWavDropsAPartialFrameAndRefusesUnencodableSound) {
  auto sound = decode_wav(make_wav(1, 44100, 16, {1, 2, 3, 4}));
  sound.pcm.push_back(std::byte{9});
  EXPECT_EQ(fo4::audio::encode_wav(sound).size(), 44u + 4u);
  auto wide = sound;
  wide.bits_per_sample = 24;
  EXPECT_THROW(fo4::audio::encode_wav(wide), fo4::parse_error);
  auto silent = sound;
  silent.channels = 0;
  EXPECT_THROW(fo4::audio::encode_wav(silent), fo4::parse_error);
}

TEST(SoundPcm, PathCandidatesTryTheGivenExtensionThenWavXwmFuzUnderEachRoot) {
  EXPECT_EQ(sound_path_candidates("data\\Sound\\FX\\UI\\a.wav"),
            (std::vector<std::string>{"Sound\\FX\\UI\\a.wav", "Sound\\FX\\UI\\a.xwm", "Sound\\FX\\UI\\a.fuz"}));
  EXPECT_EQ(sound_path_candidates("/ui/b.xwm"),
            (std::vector<std::string>{"ui\\b.xwm", "ui\\b.wav", "ui\\b.fuz", "sound\\ui\\b.xwm", "sound\\ui\\b.wav",
                                      "sound\\ui\\b.fuz", "sound\\fx\\ui\\b.xwm", "sound\\fx\\ui\\b.wav",
                                      "sound\\fx\\ui\\b.fuz"}));
  const auto bare = sound_path_candidates("ui\\c");
  ASSERT_EQ(bare.size(), 12u);
  EXPECT_EQ(bare.front(), "ui\\c");
  EXPECT_EQ(bare[1], "ui\\c.wav");
  EXPECT_EQ(bare.back(), "sound\\fx\\ui\\c.fuz");
}

TEST_F(Ba2ReaderTest, ReadSoundResolvesByExtensionAndRootFallbackAndPrefersLooseFiles) {
  const auto archive_wav = make_wav(2, 22050, 16, {1, 2, 3, 4});
  const auto archive = write_general("Sounds.ba2", {general("Sound\\FX\\UI\\a.wav", view_of(archive_wav)),
                                                    general("sound\\fx\\ui\\d.wav", view_of(archive_wav))});
  const auto loose_wav = make_wav(1, 11025, 8, {200, 100});
  write_file(data() / "sound" / "fx" / "ui" / "a.wav", loose_wav);
  const std::vector<std::filesystem::path> archives{archive};
  const auto assets = fo4::archive::AssetResolver::open(data(), archives);

  const auto loose = read_sound(assets, "data\\Sound\\FX\\UI\\a.wav");
  ASSERT_TRUE(loose.has_value());
  EXPECT_EQ(loose->path, "Sound\\FX\\UI\\a.wav");
  EXPECT_EQ(loose->pcm.sample_rate, 11025u);
  EXPECT_EQ(loose->pcm.bits_per_sample, 8u);

  const auto archived = read_sound(assets, "ui\\d.xwm");
  ASSERT_TRUE(archived.has_value());
  EXPECT_EQ(archived->path, "sound\\fx\\ui\\d.wav");
  EXPECT_EQ(archived->pcm.container, SoundContainerKind::wav);
  EXPECT_EQ(archived->pcm.sample_rate, 22050u);
  EXPECT_EQ(archived->pcm.channels, 2u);

  EXPECT_FALSE(read_sound(assets, "ui\\none.wav").has_value());
}

TEST_F(Ba2ReaderTest, CApiDecodesSoundBytesAndReadsANamedSoundThroughTheResolver) {
  const auto wav = make_wav(2, 22050, 16, {1, 2, 3, 4, 5, 6, 7, 8});
  const auto raw = raw_of(wav);
  std::uint8_t* pcm = nullptr;
  std::size_t pcm_size = 0;
  std::uint32_t rate = 0;
  std::uint16_t channels = 0, bits = 0;
  std::int32_t container = -1;
  std::size_t bad = 99;
  ASSERT_EQ(radicle_audio_decode_sound(raw.data(), raw.size(), &pcm, &pcm_size, &rate, &channels, &bits, &container, &bad),
            RADICLE_STATUS_OK);
  EXPECT_EQ(pcm_size, 8u);
  EXPECT_EQ(rate, 22050u);
  EXPECT_EQ(channels, 2u);
  EXPECT_EQ(bits, 16u);
  EXPECT_EQ(container, 0);
  EXPECT_EQ(bad, 0u);
  ASSERT_NE(pcm, nullptr);
  EXPECT_EQ(pcm[7], 8u);
  radicle_free_bytes(pcm);

  const std::uint8_t junk[4] = {1, 2, 3, 4};
  EXPECT_EQ(radicle_audio_decode_sound(junk, sizeof junk, &pcm, &pcm_size, &rate, &channels, &bits, &container, &bad),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(pcm, nullptr);
  EXPECT_EQ(radicle_audio_decode_sound(nullptr, 0, &pcm, &pcm_size, &rate, &channels, &bits, &container, &bad),
            RADICLE_STATUS_INVALID_ARGUMENT);

  const auto archive = write_general("Sounds.ba2", {general("sound\\fx\\ui\\e.wav", view_of(wav))});
  const std::string data_dir = data().string();
  const std::string archive_path = archive.string();
  const char* archive_paths[] = {archive_path.c_str()};
  radicle_assets* assets = nullptr;
  ASSERT_EQ(radicle_assets_open(data_dir.c_str(), archive_paths, 1, &assets), RADICLE_STATUS_OK);
  std::uint8_t* path = nullptr;
  std::size_t path_size = 0;
  ASSERT_EQ(radicle_assets_read_sound(assets, "ui\\e.xwm", &path, &path_size, &pcm, &pcm_size, &rate, &channels, &bits,
                                      &container, &bad),
            RADICLE_STATUS_OK);
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(path), path_size), "sound\\fx\\ui\\e.wav");
  EXPECT_EQ(pcm_size, 8u);
  EXPECT_EQ(rate, 22050u);
  radicle_free_bytes(path);
  radicle_free_bytes(pcm);
  EXPECT_EQ(radicle_assets_read_sound(assets, "ui\\missing.wav", &path, &path_size, &pcm, &pcm_size, &rate, &channels,
                                      &bits, &container, &bad),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(path, nullptr);
  EXPECT_EQ(pcm, nullptr);
  EXPECT_EQ(radicle_assets_read_sound(nullptr, "x", &path, &path_size, &pcm, &pcm_size, &rate, &channels, &bits,
                                      &container, &bad),
            RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_assets_destroy(assets);
}

TEST(SoundPcm, PackageProcedureNamesFollowTheNativeTableAndEndAtTheLastEntry) {
  EXPECT_STREQ(radicle_package_procedure_name(0), "Travel");
  EXPECT_STREQ(radicle_package_procedure_name(29), "Say");
  EXPECT_STREQ(radicle_package_procedure_name(30), "UseItemAt");
  EXPECT_STREQ(radicle_package_procedure_name(31), "Dialogue");
  EXPECT_EQ(radicle_package_procedure_name(32), nullptr);
}

}  // namespace test_sound_pcm_suite

namespace test_xwma_decoder_suite {

using fo4::audio::decode_xwma;

namespace {

void append_u16(std::vector<std::byte>& out, std::uint16_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFFu));
  out.push_back(static_cast<std::byte>((value >> 8u) & 0xFFu));
}

void append_u32(std::vector<std::byte>& out, std::uint32_t value) {
  append_u16(out, static_cast<std::uint16_t>(value & 0xFFFFu));
  append_u16(out, static_cast<std::uint16_t>((value >> 16u) & 0xFFFFu));
}

void append_signature(std::vector<std::byte>& out, const char* id) {
  for (int i = 0; i < 4; ++i) {
    out.push_back(static_cast<std::byte>(id[i]));
  }
}

void append_chunk(std::vector<std::byte>& out, const char* id, const std::vector<std::byte>& payload) {
  append_signature(out, id);
  append_u32(out, static_cast<std::uint32_t>(payload.size()));
  out.insert(out.end(), payload.begin(), payload.end());
  if ((payload.size() & 1u) != 0) {
    out.push_back(std::byte{0});
  }
}

constexpr std::uint16_t k_block_align = 64;

std::vector<std::byte> make_xwm(const std::vector<std::byte>& data, std::uint16_t channels = 1,
                                std::uint32_t rate = 44100) {
  std::vector<std::byte> fmt;
  append_u16(fmt, 0x0161);
  append_u16(fmt, channels);
  append_u32(fmt, rate);
  append_u32(fmt, 8000);
  append_u16(fmt, k_block_align);
  append_u16(fmt, 16);
  append_u16(fmt, 0);
  std::vector<std::byte> body;
  append_chunk(body, "fmt ", fmt);
  append_chunk(body, "dpds", std::vector<std::byte>(8, std::byte{0}));
  append_chunk(body, "data", data);
  std::vector<std::byte> out;
  append_signature(out, "RIFF");
  append_u32(out, static_cast<std::uint32_t>(body.size() + 4));
  append_signature(out, "XWMA");
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

std::vector<std::byte> silent_packets(std::size_t count) {
  std::vector<std::byte> data(count * k_block_align, std::byte{0});
  for (std::size_t i = 0; i < count; ++i) {
    data[i * k_block_align] = static_cast<std::byte>(i == 0 ? 0x02 : 0x01);
  }
  return data;
}

}  // namespace

TEST(XwmaDecoder, RejectsBytesThatAreNotAContainer) {
  const std::vector<std::byte> junk(32, std::byte{0x5A});
  EXPECT_THROW(decode_xwma(junk), fo4::parse_error);
}

TEST(XwmaDecoder, RejectsMoreThanTwoChannels) {
  EXPECT_THROW(decode_xwma(make_xwm(silent_packets(2), 6)), fo4::parse_error);
}

TEST(XwmaDecoder, CountsUndecodablePacketsInsteadOfThrowing) {
  const auto pcm = decode_xwma(make_xwm(std::vector<std::byte>(3 * k_block_align, std::byte{0})));
  EXPECT_EQ(pcm.bad_packets, 3u);
  EXPECT_EQ(pcm.sample_rate, 44100u);
  EXPECT_EQ(pcm.channels, 1u);
}

TEST(XwmaDecoder, ZeroPadsAShortFinalPacket) {
  auto data = silent_packets(2);
  data.resize(data.size() - 10);
  const auto pcm = decode_xwma(make_xwm(data));
  EXPECT_EQ(pcm.bad_packets, 0u);
}

TEST(XwmaDecoder, SilentFramesDecodeToExactlyTheExpectedSilentSampleCount) {
  constexpr std::size_t packets = 3;
  const auto pcm = decode_xwma(make_xwm(silent_packets(packets)));
  EXPECT_EQ(pcm.bad_packets, 0u);
  EXPECT_EQ(pcm.samples.size(), (packets - 1) * 2048u);
  EXPECT_TRUE(std::all_of(pcm.samples.begin(), pcm.samples.end(), [](std::int16_t v) { return v == 0; }));
}

}  // namespace test_xwma_decoder_suite

namespace test_pitch_shift_suite {

using fo4::audio::PitchShiftSettings;
using fo4::audio::pitch_shift;

namespace {

constexpr double k_sample_rate = 44100.0;
constexpr double k_pi = 3.14159265358979323846;

std::vector<float> sine(double frequency, std::size_t length) {
  std::vector<float> samples(length);
  for (std::size_t index = 0; index < length; ++index) {
    samples[index] = static_cast<float>(
        std::sin(2.0 * k_pi * frequency * static_cast<double>(index) / k_sample_rate));
  }
  return samples;
}

double frequency_of(const std::vector<float>& samples) {
  std::size_t crossings = 0;
  for (std::size_t index = 1; index < samples.size(); ++index) {
    if (samples[index - 1] < 0.0f && samples[index] >= 0.0f) ++crossings;
  }
  return static_cast<double>(crossings) * k_sample_rate / static_cast<double>(samples.size());
}

double interior_mean(const std::vector<float>& samples) {
  const auto begin = samples.size() / 4;
  const auto end = samples.size() - begin;
  double total = 0.0;
  for (auto index = begin; index < end; ++index) total += static_cast<double>(samples[index]);
  return total / static_cast<double>(end - begin);
}

bool all_finite(const std::vector<float>& samples) {
  for (const auto sample : samples) {
    if (!std::isfinite(sample)) return false;
  }
  return true;
}

}  // namespace

// Detects: a zero shift that must return the input bytes unchanged instead of running the resampler.
TEST(PitchShift, ZeroSemitonesReturnsTheInputUnchanged) {
  const auto input = sine(220.0, 4410);
  PitchShiftSettings settings;
  settings.semitones = 0.0;
  EXPECT_EQ(pitch_shift(input, settings), input);
}

// Detects: an output that must hold the input length for every shift direction.
TEST(PitchShift, PreservesTheOutputLength) {
  const auto input = sine(220.0, 22051);
  for (const double semitones : {12.0, -12.0, 5.0, -5.0, 48.0, -48.0}) {
    PitchShiftSettings settings;
    settings.semitones = semitones;
    EXPECT_EQ(pitch_shift(input, settings).size(), input.size()) << semitones;
  }
}

// Detects: a shifter that must double the frequency at one octave up.
TEST(PitchShift, RaisesTheFrequencyByAnOctave) {
  const auto input = sine(220.0, 44100);
  PitchShiftSettings settings;
  settings.semitones = 12.0;
  const auto output = pitch_shift(input, settings);
  const auto frequency = frequency_of(output);
  EXPECT_NEAR(frequency, 440.0, 44.0);
}

// Detects: a shifter that must halve the frequency at one octave down.
TEST(PitchShift, LowersTheFrequencyByAnOctave) {
  const auto input = sine(220.0, 44100);
  PitchShiftSettings settings;
  settings.semitones = -12.0;
  const auto output = pitch_shift(input, settings);
  const auto frequency = frequency_of(output);
  EXPECT_NEAR(frequency, 110.0, 11.0);
}

// Detects: a normalised overlap-add that must keep a constant signal constant in the interior.
TEST(PitchShift, KeepsAConstantSignalConstantInTheInterior) {
  const std::vector<float> input(22050, 0.5f);
  PitchShiftSettings settings;
  settings.semitones = 7.0;
  const auto output = pitch_shift(input, settings);
  EXPECT_NEAR(interior_mean(output), 0.5, 0.02);
}

TEST(PitchShift, DoesNotForceTheEdgeSamplesToZero) {
  const std::vector<float> input(4096, 0.5f);
  PitchShiftSettings settings;
  settings.semitones = 7.0;
  const auto output = pitch_shift(input, settings);
  ASSERT_FALSE(output.empty());
  EXPECT_NE(output.front(), 0.0f);
  EXPECT_NE(output.back(), 0.0f);
  EXPECT_NEAR(output.front(), 0.5f, 0.05f);
  EXPECT_NEAR(output.back(), 0.5f, 0.05f);
}

// Detects: extreme shifts that must stay finite instead of overflowing the resampler.
TEST(PitchShift, ProducesFiniteSamplesAtTheRangeLimits) {
  const auto input = sine(220.0, 44100);
  for (const double semitones : {48.0, -48.0}) {
    PitchShiftSettings settings;
    settings.semitones = semitones;
    EXPECT_TRUE(all_finite(pitch_shift(input, settings))) << semitones;
  }
}

// Detects: an input shorter than the window that must still be shifted, not returned as the unshifted input.
TEST(PitchShift, ShiftsAShortInputWithAShrunkWindow) {
  const auto input = sine(220.0, 100);
  PitchShiftSettings settings;
  settings.semitones = 12.0;
  const auto output = pitch_shift(input, settings);
  EXPECT_EQ(output.size(), input.size());
  EXPECT_NE(output, input);
}

// Detects: an input shorter than the minimum grain, which must be refused rather than returned unshifted.
TEST(PitchShift, RefusesInputShorterThanTheMinimumGrain) {
  const auto input = sine(220.0, 10);
  PitchShiftSettings settings;
  settings.semitones = 12.0;
  EXPECT_THROW(pitch_shift(input, settings), std::invalid_argument);
}

// Detects: an empty input that must return empty output.
TEST(PitchShift, HandlesEmptyInput) {
  PitchShiftSettings settings;
  settings.semitones = 12.0;
  EXPECT_TRUE(pitch_shift({}, settings).empty());
}

// Detects: settings that must be refused instead of producing a degenerate grain or an overflow.
TEST(PitchShift, RejectsInvalidSettings) {
  const auto input = sine(220.0, 44100);
  PitchShiftSettings settings;
  settings.semitones = std::numeric_limits<double>::quiet_NaN();
  EXPECT_THROW(pitch_shift(input, settings), std::invalid_argument);
  settings.semitones = 49.0;
  EXPECT_THROW(pitch_shift(input, settings), std::invalid_argument);
  settings.semitones = 12.0;
  settings.window = 15;
  EXPECT_THROW(pitch_shift(input, settings), std::invalid_argument);
  settings.window = 1024;
  settings.hop = 0;
  EXPECT_THROW(pitch_shift(input, settings), std::invalid_argument);
  settings.hop = 600;
  EXPECT_THROW(pitch_shift(input, settings), std::invalid_argument);
}

}  // namespace test_pitch_shift_suite

namespace test_voice_studio_suite {

using fo4::audio::AudioBuffer;
using fo4::audio::apply_effect_chain;
using fo4::audio::parse_effect_chain;

namespace {

AudioBuffer decaying_tone(std::size_t frames) {
  AudioBuffer buffer{8000, 1, std::vector<float>(frames)};
  for (std::size_t i = 0; i < frames; ++i) {
    const double fade = 1.0 - static_cast<double>(i) / static_cast<double>(frames);
    buffer.samples[i] = static_cast<float>(0.5 * fade * std::sin(static_cast<double>(i) * 0.35));
  }
  return buffer;
}

void write_file(const std::filesystem::path& path) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary) << "x";
}

}  // namespace

TEST(VoiceEffects, LiveBlocksKeepTheirPhaseAndMatchTheOfflineRenderAfterTheLookahead) {
  constexpr std::uint32_t rate = 8000;
  constexpr std::size_t block = 512;
  constexpr std::size_t window = 3000;
  constexpr std::size_t lookahead = 160;
  const auto chain = fo4::audio::parse_effect_chain(
      R"({"effects":[{"type":"pitchShift","params":{"semitones":-3}},{"type":"tremolo","params":{"rateHz":1.3,"depth":1}},{"type":"normalize"}]})");
  fo4::audio::AudioBuffer offline{rate, 1, std::vector<float>(block * 24)};
  std::vector<std::byte> captured;
  for (std::size_t n = 0; n < offline.samples.size(); ++n) {
    const auto word = static_cast<std::int16_t>(std::lround(12000.0 * std::sin(0.21 * static_cast<double>(n))));
    offline.samples[n] = word / 32768.0f;
    captured.push_back(static_cast<std::byte>(static_cast<std::uint16_t>(word) & 0xFFu));
    captured.push_back(static_cast<std::byte>(static_cast<std::uint16_t>(word) >> 8u));
  }
  fo4::audio::apply_effect_chain(offline, std::span(chain).first(2));
  for (std::size_t end = block; end <= offline.samples.size(); end += block) {
    const std::size_t from = end > window ? end - window : 0;
    const auto out = fo4::audio::monitor_effect_chain(std::span(captured).subspan(from * 2, (end - from) * 2), rate,
                                                      from, block, chain);
    ASSERT_EQ(out.size(), block * 2);
    for (std::size_t i = 0; i < block; ++i) {
      if (end - block + i < lookahead) continue;
      const auto word = static_cast<std::int16_t>(static_cast<std::uint16_t>(
          std::to_integer<unsigned>(out[i * 2]) | (std::to_integer<unsigned>(out[i * 2 + 1]) << 8u)));
      ASSERT_NEAR(word, offline.samples[end - block + i - lookahead] * 32768.0f, 2.0f) << "block ending " << end;
    }
  }
}

TEST(VoiceEffects, EveryBuiltInPresetIsAChainTheStudioAcceptsAndThatChangesTheSound) {
  const auto presets = nlohmann::json::parse(fo4::audio::effect_catalog_json()).at("presets");
  ASSERT_FALSE(presets.empty());
  for (const auto& preset : presets) {
    fo4::audio::AudioBuffer buffer{22050, 1, std::vector<float>(4410)};
    for (std::size_t n = 0; n < buffer.samples.size(); ++n) {
      buffer.samples[n] = 0.4f * std::sin(0.11f * static_cast<float>(n)) + 0.2f * std::sin(0.9f * static_cast<float>(n));
    }
    const auto before = buffer.samples;
    const auto chain = fo4::audio::parse_effect_chain(nlohmann::json{{"effects", preset.at("effects")}}.dump());
    ASSERT_FALSE(chain.empty()) << preset.at("name");
    fo4::audio::apply_effect_chain(buffer, chain);
    EXPECT_NE(buffer.samples, before) << preset.at("name");
  }
}

TEST(VoiceEffects, DropsDisabledStepsAndRejectsAMisspeltParameterInsteadOfIgnoringIt) {
  const auto steps = parse_effect_chain(
      R"({"effects":[{"type":"speed","enabled":false,"params":{"factor":2}},{"type":"normalize","params":{"peakDb":-6}}]})");
  ASSERT_EQ(steps.size(), 1u);
  AudioBuffer buffer{8000, 1, {0.1f, -0.2f, 0.05f, 0.0f}};
  apply_effect_chain(buffer, steps);
  ASSERT_EQ(buffer.frames(), 4u);
  EXPECT_NEAR(buffer.samples[1], -std::pow(10.0, -6.0 / 20.0), 1e-4);
  EXPECT_THROW(parse_effect_chain(R"({"effects":[{"type":"gain","params":{"dB":3}}]})"), std::invalid_argument);
}

TEST(VoiceEffects, EveryCatalogEntryRunsWithItsOwnDefaultsAndStaysFinite) {
  const auto catalog = nlohmann::json::parse(fo4::audio::effect_catalog_json());
  ASSERT_FALSE(catalog.at("effects").empty());
  for (const auto& effect : catalog.at("effects")) {
    auto params = nlohmann::json::object();
    for (const auto& param : effect.at("params")) params[param.at("key").get<std::string>()] = param.at("default");
    nlohmann::json chain;
    chain["effects"] = nlohmann::json::array({{{"type", effect.at("type")}, {"params", params}}});
    AudioBuffer buffer = decaying_tone(4000);
    apply_effect_chain(buffer, parse_effect_chain(chain.dump()));
    EXPECT_GT(buffer.frames(), 0u) << chain.dump();
    EXPECT_TRUE(std::all_of(buffer.samples.begin(), buffer.samples.end(), [](float v) { return std::isfinite(v); }))
        << chain.dump();
  }
}

TEST(WeaponSounds, GunLoopLengthFollowsTheRateOfFireSoTheLoopStaysInTime) {
  fo4::audio::GunFireParams params;
  params.rpm = 600.0;
  params.shots = 4;
  const auto sounds = fo4::audio::generate_gun_fire(decaying_tone(2000), params);
  EXPECT_EQ(sounds.loop.frames(), 3200u);
  EXPECT_GT(sounds.tail.frames(), 0u);
  EXPECT_THROW(fo4::audio::parse_gun_fire_params(R"({"rpm":0})"), std::invalid_argument);
}

TEST(WeaponSounds, LaserPartsHaveTheRequestedDurations) {
  fo4::audio::LaserParams params;
  params.loop_seconds = 1.0;
  const auto sounds = fo4::audio::generate_laser(decaying_tone(4000), params);
  EXPECT_EQ(sounds.loop.frames(), 8000u);
  EXPECT_EQ(sounds.start.frames(), 1200u);
  EXPECT_EQ(sounds.end.frames(), 2400u);
}

TEST(VoiceLibrary, ListsVoiceAudioByPluginAndPageAndLeavesLipFilesOut) {
  fo4::test::TempDir dir{"voice_library"};
  write_file(dir.path / "Sound/Voice/a.esp/MaleBoston/0012ABCD_1.fuz");
  write_file(dir.path / "Sound/Voice/a.esp/MaleBoston/0012ABCD_2.wav");
  write_file(dir.path / "Sound/Voice/a.esp/MaleBoston/0012ABCD_1.lip");
  write_file(dir.path / "Sound/Voice/b.esm/FemaleBoston/00000001_1.xwm");
  const std::vector<std::filesystem::path> roots{dir.path};
  const auto assets = fo4::archive::AssetResolver::open_roots(roots, std::vector<std::filesystem::path>{});
  const auto listing = nlohmann::json::parse(
      fo4::audio::list_voice_files_json(assets, R"({"plugin":"a.esp","offset":1,"limit":1})"));
  EXPECT_EQ(listing.at("total"), 2);
  ASSERT_EQ(listing.at("rows").size(), 1u);
  EXPECT_EQ(listing.at("rows")[0].at("formId"), "0012ABCD");
  EXPECT_EQ(listing.at("rows")[0].at("response"), 2);
  EXPECT_EQ(listing.at("plugins").size(), 2u);
  EXPECT_EQ(listing.at("voiceTypes").size(), 1u);
  EXPECT_THROW(fo4::audio::list_voice_files_json(assets, "[]"), std::invalid_argument);

  const nlohmann::json lines{{fo4::audio::voice_line_key("A.esp", 0x0712ABCD, 2), "Halt right there"}};
  const auto spoken = nlohmann::json::parse(
      fo4::audio::list_voice_files_json(assets, R"({"plugin":"a.esp","search":"right there"})", lines.dump()));
  ASSERT_EQ(spoken.at("total"), 1);
  EXPECT_EQ(spoken.at("rows").at(0).at("text"), "Halt right there");
  EXPECT_EQ(spoken.at("rows").at(0).at("response"), 2);
}

}  // namespace test_voice_studio_suite
