#include "fo4/video/bink2.hpp"

#include "fo4/core/error.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace fo4::video {

namespace {

constexpr std::size_t kCoreHeaderBytes = 44;
constexpr std::uint32_t kMaxFrames = 1000000u;
constexpr std::uint32_t kMaxAudioTracks = 256u;
constexpr std::uint32_t kMaxWidth = 7680u;
constexpr std::uint32_t kMaxHeight = 4800u;

std::uint16_t read_u16_le(std::span<const std::byte> bytes, std::size_t offset) {
  return static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(bytes[offset])) |
         static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(bytes[offset + 1]) << 8u);
}

std::uint32_t read_u32_le(std::span<const std::byte> bytes, std::size_t offset) {
  return static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset])) |
         (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + 1])) << 8u) |
         (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + 2])) << 16u) |
         (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + 3])) << 24u);
}

bool is_supported_revision(char rev) noexcept {
  return rev >= 'a' && rev <= 'z';
}

bool has_extended_header_field(char rev) noexcept {
  return rev == 'i' || rev == 'j' || rev == 'k' || rev == 'n';
}

Bink2Info parse_core_and_tracks(std::span<const std::byte> bytes, std::size_t& cursor) {
  if (bytes.size() < kCoreHeaderBytes) {
    throw fo4::parse_error(bytes.size(), "truncated Bink 2 header");
  }
  const auto c0 = static_cast<char>(std::to_integer<unsigned char>(bytes[0]));
  const auto c1 = static_cast<char>(std::to_integer<unsigned char>(bytes[1]));
  const auto c2 = static_cast<char>(std::to_integer<unsigned char>(bytes[2]));
  const auto c3 = static_cast<char>(std::to_integer<unsigned char>(bytes[3]));
  if (c0 != 'K' || c1 != 'B' || c2 != '2' || !is_supported_revision(c3)) {
    throw fo4::parse_error(0, "not a Bink 2 (KB2) container");
  }

  const std::uint32_t raw_size = read_u32_le(bytes, 4);
  if (raw_size > (std::numeric_limits<std::uint32_t>::max)() - 8u) {
    throw fo4::parse_error(4, "Bink 2 file size overflows 32 bits");
  }
  const std::uint32_t file_size = raw_size + 8u;
  const std::uint32_t frame_count = read_u32_le(bytes, 8);
  const std::uint32_t max_frame_size = read_u32_le(bytes, 12);
  const std::uint32_t width = read_u32_le(bytes, 20);
  const std::uint32_t height = read_u32_le(bytes, 24);
  const std::uint32_t fps_num = read_u32_le(bytes, 28);
  const std::uint32_t fps_den = read_u32_le(bytes, 32);
  const std::uint32_t flags = read_u32_le(bytes, 36);
  const std::uint32_t track_count = read_u32_le(bytes, 40);

  if (frame_count == 0 || frame_count > kMaxFrames) {
    throw fo4::parse_error(8, "invalid Bink 2 frame count");
  }
  if (max_frame_size > file_size) {
    throw fo4::parse_error(12, "Bink 2 max frame size exceeds file size");
  }
  if (width == 0 || width > kMaxWidth || height == 0 || height > kMaxHeight) {
    throw fo4::parse_error(20, "invalid Bink 2 frame dimensions");
  }
  if (fps_num == 0 || fps_den == 0) {
    throw fo4::parse_error(28, "invalid Bink 2 frame rate");
  }
  if (track_count > kMaxAudioTracks) {
    throw fo4::parse_error(40, "invalid Bink 2 audio track count");
  }

  cursor = kCoreHeaderBytes;
  if (has_extended_header_field(c3)) {
    if (bytes.size() < cursor + 4u) {
      throw fo4::parse_error(cursor, "truncated Bink 2 extended header");
    }
    cursor += 4u;
  }

  Bink2Info info;
  info.signature = {c0, c1, c2, c3};
  info.file_size = file_size;
  info.frame_count = frame_count;
  info.max_frame_size = max_frame_size;
  info.width = width;
  info.height = height;
  info.fps_num = fps_num;
  info.fps_den = fps_den;
  info.flags = flags;
  info.has_alpha = (flags & kBink2FlagAlpha) != 0;

  if (track_count > 0) {
    const std::size_t track_bytes = static_cast<std::size_t>(track_count) * 12u;
    if (bytes.size() < cursor + track_bytes) {
      throw fo4::parse_error(cursor, "truncated Bink 2 audio track table");
    }
    info.audio_tracks.resize(track_count);
    const std::size_t max_sizes_off = cursor;
    const std::size_t rates_flags_off = max_sizes_off + static_cast<std::size_t>(track_count) * 4u;
    const std::size_t ids_off = rates_flags_off + static_cast<std::size_t>(track_count) * 4u;
    for (std::uint32_t i = 0; i < track_count; ++i) {
      auto& track = info.audio_tracks[i];
      track.max_decoded_size = read_u32_le(bytes, max_sizes_off + i * 4u);
      track.sample_rate = read_u16_le(bytes, rates_flags_off + i * 4u);
      track.flags = read_u16_le(bytes, rates_flags_off + i * 4u + 2u);
      track.track_id = read_u32_le(bytes, ids_off + i * 4u);
    }
    cursor += track_bytes;
  }

  info.data_offset = static_cast<std::uint32_t>(
      cursor + (static_cast<std::size_t>(frame_count) + 1u) * 4u);
  return info;
}

void parse_frame_table(std::span<const std::byte> bytes, std::size_t cursor, Bink2Info& info) {
  const std::size_t entry_count = static_cast<std::size_t>(info.frame_count) + 1u;
  const std::size_t table_bytes = entry_count * 4u;
  if (bytes.size() < cursor + table_bytes) {
    throw fo4::parse_error(cursor, "truncated Bink 2 frame offset table");
  }

  info.frames.reserve(info.frame_count);
  std::uint32_t next_raw = read_u32_le(bytes, cursor);
  bool next_keyframe = true;
  for (std::uint32_t i = 0; i < info.frame_count; ++i) {
    const std::uint32_t pos = next_raw & ~1u;
    const bool keyframe = next_keyframe || (i == 0 && (next_raw & 1u) != 0);
    next_raw = read_u32_le(bytes, cursor + (static_cast<std::size_t>(i) + 1u) * 4u);
    next_keyframe = (next_raw & 1u) != 0;
    const std::uint32_t end = next_raw & ~1u;
    if (end <= pos || end > info.file_size || pos < cursor + table_bytes) {
      throw fo4::parse_error(cursor + static_cast<std::size_t>(i) * 4u, "invalid Bink 2 frame offset table");
    }
    info.frames.push_back(Bink2FrameEntry{pos, end - pos, keyframe});
  }
}

}

Bink2Info parse_bk2_header(std::span<const std::byte> bytes, bool include_frames) {
  std::size_t cursor = 0;
  Bink2Info info = parse_core_and_tracks(bytes, cursor);
  if (include_frames) {
    if (bytes.size() < info.file_size) {
      throw fo4::parse_error(bytes.size(), "truncated Bink 2 memory stream");
    }
    parse_frame_table(bytes, cursor, info);
  }
  return info;
}

Bink2Info read_bk2_file_info(const std::filesystem::path& path, bool include_frames) {
  std::error_code ec;
  const auto disk_size = std::filesystem::file_size(path, ec);
  if (ec) {
    throw std::filesystem::filesystem_error("failed to stat Bink 2 file", path, ec);
  }
  if (disk_size < kCoreHeaderBytes) {
    throw fo4::parse_error(static_cast<std::size_t>(disk_size), "truncated Bink 2 file");
  }

  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw std::filesystem::filesystem_error(
        "failed to open Bink 2 file", path, std::make_error_code(std::errc::io_error));
  }

  const std::size_t initial_read = static_cast<std::size_t>((std::min<std::uintmax_t>)(disk_size, 4096u));
  std::vector<std::byte> buffer(initial_read);
  if (!stream.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()))) {
    throw std::filesystem::filesystem_error(
        "failed to read Bink 2 header", path, std::make_error_code(std::errc::io_error));
  }

  std::size_t cursor = 0;
  Bink2Info info = parse_core_and_tracks(buffer, cursor);
  if (disk_size < info.file_size) {
    throw fo4::parse_error(4, "Bink 2 file is smaller than its header file_size");
  }

  if (!include_frames) {
    return info;
  }

  const std::size_t table_end = cursor + (static_cast<std::size_t>(info.frame_count) + 1u) * 4u;
  if (table_end > disk_size) {
    throw fo4::parse_error(cursor, "truncated Bink 2 frame offset table");
  }
  if (table_end > buffer.size()) {
    const std::size_t prev_size = buffer.size();
    buffer.resize(table_end);
    if (!stream.read(reinterpret_cast<char*>(buffer.data() + prev_size),
                     static_cast<std::streamsize>(table_end - prev_size))) {
      throw std::filesystem::filesystem_error(
          "failed to read Bink 2 frame table", path, std::make_error_code(std::errc::io_error));
    }
  }
  parse_frame_table(buffer, cursor, info);
  return info;
}

Bink2FramePackets demux_bk2_frame(std::span<const std::byte> frame_bytes,
                                                std::size_t audio_track_count) {
  Bink2FramePackets packets;
  packets.audio_packets.reserve(audio_track_count);
  std::size_t offset = 0;
  for (std::size_t i = 0; i < audio_track_count; ++i) {
    if (offset + 4u > frame_bytes.size()) {
      throw fo4::parse_error(offset, "truncated Bink 2 audio packet header");
    }
    const std::uint32_t audio_size = read_u32_le(frame_bytes, offset);
    offset += 4u;
    if (static_cast<std::size_t>(audio_size) > frame_bytes.size() - offset) {
      throw fo4::parse_error(offset, "Bink 2 audio packet exceeds frame size");
    }
    packets.audio_packets.push_back(frame_bytes.subspan(offset, audio_size));
    offset += audio_size;
  }
  packets.video_packet = frame_bytes.subspan(offset);
  return packets;
}

namespace {

constexpr std::array<std::uint32_t, 25> kCriticalFreqs = {
    100u,  200u,  300u,  400u,  510u,  630u,  770u,  920u,  1080u,
    1270u, 1480u, 1720u, 2000u, 2320u, 2700u, 3150u, 3700u, 4400u,
    5300u, 6400u, 7700u, 9500u, 12000u, 15500u, 24500u,
};

constexpr std::array<std::uint32_t, 16> kRleLengthTab = {
    2u, 3u, 4u, 5u, 6u, 8u, 9u, 10u, 11u, 12u, 13u, 14u, 15u, 16u, 32u, 64u,
};

constexpr double kPi = 3.14159265358979323846264338327950288;
constexpr double kQuantLogStep = 0.15289164787221953823;
constexpr std::uint32_t kMaxReportedPacketBytes = 64u * 1024u * 1024u;

std::uint32_t read_u32_le_u8(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept {
  return static_cast<std::uint32_t>(bytes[offset]) |
         (static_cast<std::uint32_t>(bytes[offset + 1u]) << 8u) |
         (static_cast<std::uint32_t>(bytes[offset + 2u]) << 16u) |
         (static_cast<std::uint32_t>(bytes[offset + 3u]) << 24u);
}

std::int16_t clamp_pcm16(float value) noexcept {
  if (!std::isfinite(value)) {
    return 0;
  }
  const float rounded = std::nearbyint(value);
  if (rounded <= -32768.0f) {
    return -32768;
  }
  if (rounded >= 32767.0f) {
    return 32767;
  }
  return static_cast<std::int16_t>(rounded);
}

void fft_inplace(std::span<std::complex<double>> data, bool inverse) {
  const std::size_t n = data.size();
  for (std::size_t i = 1, j = 0; i < n; ++i) {
    std::size_t bit = n >> 1u;
    for (; (j & bit) != 0u; bit >>= 1u) {
      j ^= bit;
    }
    j ^= bit;
    if (i < j) {
      std::swap(data[i], data[j]);
    }
  }

  for (std::size_t len = 2; len <= n; len <<= 1u) {
    const double angle = (inverse ? 2.0 : -2.0) * kPi / static_cast<double>(len);
    const std::complex<double> wlen(std::cos(angle), std::sin(angle));
    const std::size_t half = len >> 1u;
    for (std::size_t i = 0; i < n; i += len) {
      std::complex<double> w(1.0, 0.0);
      for (std::size_t j = 0; j < half; ++j) {
        const std::complex<double> u = data[i + j];
        const std::complex<double> v = data[i + j + half] * w;
        data[i + j] = u + v;
        data[i + j + half] = u - v;
        w *= wlen;
      }
    }
  }
}

}

BitReader::BitReader(std::span<const std::uint8_t> data) noexcept
    : data_(data.data()), size_(data.size()), total_bits_(data.size() * 8u) {}

BitReader::BitReader(std::span<const std::byte> data) noexcept
    : data_(reinterpret_cast<const std::uint8_t*>(data.data())),
      size_(data.size()),
      total_bits_(data.size() * 8u) {}

bool BitReader::read_bit(std::uint32_t& out) noexcept {
  if (overread_ || bit_pos_ >= total_bits_) {
    overread_ = true;
    out = 0u;
    return false;
  }
  const std::size_t byte_index = bit_pos_ >> 3u;
  const unsigned int bit_offset = static_cast<unsigned int>(bit_pos_ & 7u);
  out = (static_cast<std::uint32_t>(data_[byte_index]) >> bit_offset) & 1u;
  ++bit_pos_;
  return true;
}

bool BitReader::read_bits(int count, std::uint32_t& out) noexcept {
  if (count < 0 || count > 32) {
    overread_ = true;
    out = 0u;
    return false;
  }
  if (count == 0) {
    out = 0u;
    return !overread_;
  }
  if (overread_ || static_cast<std::size_t>(count) > bits_remaining()) {
    overread_ = true;
    out = 0u;
    return false;
  }

  std::uint32_t value = 0u;
  int filled = 0;
  while (filled < count) {
    const std::size_t byte_index = bit_pos_ >> 3u;
    const int bit_offset = static_cast<int>(bit_pos_ & 7u);
    const int take = (std::min)(count - filled, 8 - bit_offset);
    const std::uint32_t mask = (1u << take) - 1u;
    const std::uint32_t chunk = (static_cast<std::uint32_t>(data_[byte_index]) >> bit_offset) & mask;
    value |= chunk << filled;
    bit_pos_ += static_cast<std::size_t>(take);
    filled += take;
  }
  out = value;
  return true;
}

void BitReader::align_32() noexcept {
  const std::size_t rem = bit_pos_ & 31u;
  if (rem != 0u) {
    const std::size_t pad = 32u - rem;
    if (pad > bits_remaining()) {
      bit_pos_ = total_bits_;
    } else {
      bit_pos_ += pad;
    }
  }
}

std::uint32_t BitReader::peek_bits(int count) const noexcept {
  if (count <= 0 || count > 32) {
    return 0u;
  }
  const std::size_t byte_index = bit_pos_ >> 3u;
  const unsigned int shift = static_cast<unsigned int>(bit_pos_ & 7u);
  std::uint64_t acc = 0u;
  for (std::size_t i = 0; i < 5u; ++i) {
    const std::size_t idx = byte_index + i;
    const std::uint64_t b = (idx < size_) ? static_cast<std::uint64_t>(data_[idx]) : 0u;
    acc |= b << (8u * i);
  }
  const std::uint64_t shifted = acc >> shift;
  const std::uint64_t mask = (count == 32) ? 0xFFFFFFFFu : ((std::uint64_t{1} << count) - 1u);
  return static_cast<std::uint32_t>(shifted & mask);
}

bool BitReader::skip_bits(std::size_t count) noexcept {
  if (overread_ || count > bits_remaining()) {
    overread_ = true;
    return false;
  }
  bit_pos_ += count;
  return true;
}

bool BitReader::seek_byte(std::size_t byte_offset) noexcept {
  if (byte_offset > size_) {
    overread_ = true;
    return false;
  }
  bit_pos_ = byte_offset * 8u;
  overread_ = false;
  return true;
}

bool BitReader::read_ones(std::uint32_t max_count, std::uint32_t& out) noexcept {
  std::uint32_t count = 0u;
  while (count < max_count) {
    std::uint32_t b = 0u;
    if (!read_bit(b)) {
      out = 0u;
      return false;
    }
    if (b == 0u) {
      break;
    }
    ++count;
  }
  out = count;
  return true;
}

bool BitReader::read_zeros(std::uint32_t max_count, std::uint32_t& out) noexcept {
  std::uint32_t count = 0u;
  while (count < max_count) {
    std::uint32_t b = 0u;
    if (!read_bit(b)) {
      out = 0u;
      return false;
    }
    if (b != 0u) {
      break;
    }
    ++count;
  }
  out = count;
  return true;
}

void BitReader::align_8() noexcept {
  const std::size_t rem = bit_pos_ & 7u;
  if (rem != 0u) {
    const std::size_t pad = 8u - rem;
    if (pad > bits_remaining()) {
      bit_pos_ = total_bits_;
    } else {
      bit_pos_ += pad;
    }
  }
}

Bink2AudioDecoder::Bink2AudioDecoder(std::uint32_t sample_rate,
                                     std::uint16_t channels,
                                     bool use_dct)
    : sample_rate_(sample_rate), channels_(channels), use_dct_(use_dct) {
  if (sample_rate == 0u) {
    throw std::invalid_argument("sample_rate must be non-zero");
  }
  if (channels != 1u && channels != 2u) {
    throw std::invalid_argument("channels must be 1 or 2");
  }

  std::uint32_t effective_rate = sample_rate;
  if (use_dct_) {
    transform_channels_ = channels_;
  } else {
    transform_channels_ = 1u;
    effective_rate = sample_rate * static_cast<std::uint32_t>(channels_);
  }

  unsigned int frame_len_bits = 11u;
  if (effective_rate < 22050u) {
    frame_len_bits = 9u;
  } else if (effective_rate < 44100u) {
    frame_len_bits = 10u;
  }

  frame_len_ = 1u << frame_len_bits;
  overlap_len_ = frame_len_ / 16u;
  block_size_ = (frame_len_ - overlap_len_) * static_cast<std::uint32_t>(transform_channels_);

  const std::uint32_t sample_rate_half = (effective_rate + 1u) / 2u;
  num_bands_ = 1u;
  for (; num_bands_ < static_cast<std::uint32_t>(kCriticalFreqs.size()); ++num_bands_) {
    if (sample_rate_half <= kCriticalFreqs[num_bands_ - 1u]) {
      break;
    }
  }

  bands_.resize(static_cast<std::size_t>(num_bands_) + 1u);
  bands_[0] = 2u;
  for (std::uint32_t i = 1u; i < num_bands_; ++i) {
    const std::uint64_t scaled =
        (static_cast<std::uint64_t>(kCriticalFreqs[i - 1u]) * (frame_len_ / 2u)) / sample_rate_half;
    const std::uint32_t boundary = static_cast<std::uint32_t>(scaled * 2u);
    bands_[i] = std::clamp(boundary, bands_[i - 1u], frame_len_);
  }
  bands_[num_bands_] = frame_len_;

  if (use_dct_) {
    root_ = 2.0 / std::sqrt(static_cast<double>(frame_len_));
  } else {
    root_ = 1.0 / std::sqrt(static_cast<double>(frame_len_));
  }

  quant_table_.resize(96u);
  for (std::size_t i = 0; i < quant_table_.size(); ++i) {
    quant_table_[i] = static_cast<float>(std::exp(static_cast<double>(i) * kQuantLogStep));
  }

  previous_.assign(transform_channels_, std::vector<float>(overlap_len_, 0.0f));
  coeffs_.assign(frame_len_, 0.0f);
  quant_.assign(num_bands_, 0.0f);
  channel_pcm_.assign(transform_channels_, std::vector<float>(frame_len_ - overlap_len_, 0.0f));
}

void Bink2AudioDecoder::reset() noexcept {
  first_ = true;
  for (auto& prev : previous_) {
    std::fill(prev.begin(), prev.end(), 0.0f);
  }
}

bool Bink2AudioDecoder::read_float(BitReader& reader, float& out) const noexcept {
  std::uint32_t power = 0u;
  std::uint32_t mantissa = 0u;
  std::uint32_t sign = 0u;
  if (!reader.read_bits(5, power) || !reader.read_bits(23, mantissa) || !reader.read_bit(sign)) {
    out = 0.0f;
    return false;
  }
  float value = std::ldexp(static_cast<float>(mantissa), static_cast<int>(power) - 23);
  if (sign != 0u) {
    value = -value;
  }
  out = value;
  return true;
}

void Bink2AudioDecoder::inverse_dct_iii(std::span<float> coeffs) const {
  const std::size_t n = coeffs.size();
  std::vector<std::complex<double>> spectrum(n);
  spectrum[0] = std::complex<double>(0.5 * static_cast<double>(coeffs[0]), 0.0);
  for (std::size_t k = 1; k < n; ++k) {
    const double angle = kPi * static_cast<double>(k) / (2.0 * static_cast<double>(n));
    const double c = static_cast<double>(coeffs[k]);
    spectrum[k] = std::complex<double>(c * std::cos(angle), c * std::sin(angle));
  }

  fft_inplace(spectrum, true);

  const std::size_t half = n / 2u;
  for (std::size_t r = 0; r < half; ++r) {
    coeffs[2u * r] = static_cast<float>(spectrum[r].real());
  }
  for (std::size_t r = half; r < n; ++r) {
    coeffs[2u * n - 1u - 2u * r] = static_cast<float>(spectrum[r].real());
  }
}

void Bink2AudioDecoder::inverse_rdft(std::span<float> coeffs) const {
  const std::size_t n = coeffs.size();
  const std::size_t half = n / 2u;
  std::vector<std::complex<double>> spectrum(n);
  spectrum[0] = std::complex<double>(static_cast<double>(coeffs[0]), 0.0);
  spectrum[half] = std::complex<double>(static_cast<double>(coeffs[1]), 0.0);
  for (std::size_t k = 1; k < half; ++k) {
    const double re = static_cast<double>(coeffs[2u * k]);
    const double im = static_cast<double>(coeffs[2u * k + 1u]);
    spectrum[k] = std::complex<double>(re, im);
    spectrum[n - k] = std::complex<double>(re, -im);
  }

  fft_inplace(spectrum, true);

  const double scale = 0.5;
  for (std::size_t i = 0; i < n; ++i) {
    coeffs[i] = static_cast<float>(spectrum[i].real() * scale);
  }
}

bool Bink2AudioDecoder::decode_block(BitReader& reader, std::vector<std::int16_t>& out_pcm) {
  if (use_dct_) {
    std::uint32_t skip = 0u;
    if (!reader.read_bits(2, skip)) {
      return false;
    }
  }

  const std::size_t out_samples_per_ch = frame_len_ - overlap_len_;

  for (std::uint16_t ch = 0u; ch < transform_channels_; ++ch) {
    float c0 = 0.0f;
    float c1 = 0.0f;
    if (!read_float(reader, c0) || !read_float(reader, c1)) {
      return false;
    }
    coeffs_[0] = static_cast<float>(static_cast<double>(c0) * root_);
    coeffs_[1] = static_cast<float>(static_cast<double>(c1) * root_);

    for (std::uint32_t b = 0u; b < num_bands_; ++b) {
      std::uint32_t v = 0u;
      if (!reader.read_bits(8, v)) {
        return false;
      }
      const std::size_t idx = static_cast<std::size_t>((std::min)(v, 95u));
      quant_[b] = static_cast<float>(static_cast<double>(quant_table_[idx]) * root_);
    }

    std::uint32_t k = 0u;
    float q = 0.0f;
    std::uint32_t i = 2u;
    while (i < frame_len_) {
      std::uint32_t is_rle = 0u;
      if (!reader.read_bit(is_rle)) {
        return false;
      }
      std::uint32_t j = 0u;
      if (is_rle != 0u) {
        std::uint32_t rle_idx = 0u;
        if (!reader.read_bits(4, rle_idx)) {
          return false;
        }
        j = i + kRleLengthTab[rle_idx] * 8u;
      } else {
        j = i + 8u;
      }
      if (j > frame_len_) {
        j = frame_len_;
      }

      std::uint32_t width = 0u;
      if (!reader.read_bits(4, width)) {
        return false;
      }
      if (width == 0u) {
        std::fill(coeffs_.begin() + static_cast<std::ptrdiff_t>(i),
                  coeffs_.begin() + static_cast<std::ptrdiff_t>(j),
                  0.0f);
        i = j;
        while (k < num_bands_ && bands_[k] < i) {
          q = quant_[k++];
        }
      } else {
        while (i < j) {
          while (k < num_bands_ && bands_[k] <= i) {
            q = quant_[k++];
          }
          std::uint32_t coeff = 0u;
          if (!reader.read_bits(static_cast<int>(width), coeff)) {
            return false;
          }
          if (coeff != 0u) {
            std::uint32_t sign = 0u;
            if (!reader.read_bit(sign)) {
              return false;
            }
            const float mag = q * static_cast<float>(coeff);
            coeffs_[i] = sign != 0u ? -mag : mag;
          } else {
            coeffs_[i] = 0.0f;
          }
          ++i;
        }
      }
    }

    if (use_dct_) {
      coeffs_[0] /= 0.5f;
      inverse_dct_iii(coeffs_);
    } else {
      inverse_rdft(coeffs_);
    }

    auto& dst = channel_pcm_[ch];
    auto& prev = previous_[ch];
    if (!first_) {
      const float inv_overlap = 1.0f / static_cast<float>(overlap_len_);
      for (std::uint32_t s = 0u; s < overlap_len_; ++s) {
        const float w_prev = static_cast<float>(overlap_len_ - s) * inv_overlap;
        const float w_curr = static_cast<float>(s) * inv_overlap;
        dst[s] = prev[s] * w_prev + coeffs_[s] * w_curr;
      }
    } else {
      std::copy_n(coeffs_.begin(), overlap_len_, dst.begin());
    }
    std::copy(coeffs_.begin() + static_cast<std::ptrdiff_t>(overlap_len_),
              coeffs_.begin() + static_cast<std::ptrdiff_t>(out_samples_per_ch),
              dst.begin() + static_cast<std::ptrdiff_t>(overlap_len_));
    std::copy_n(coeffs_.begin() + static_cast<std::ptrdiff_t>(out_samples_per_ch),
                overlap_len_,
                prev.begin());
  }

  reader.align_32();
  first_ = false;

  if (transform_channels_ == 1u) {
    const auto& mono = channel_pcm_[0];
    for (std::size_t s = 0; s < out_samples_per_ch; ++s) {
      out_pcm.push_back(clamp_pcm16(mono[s]));
    }
  } else {
    const auto& left = channel_pcm_[0];
    const auto& right = channel_pcm_[1];
    for (std::size_t s = 0; s < out_samples_per_ch; ++s) {
      out_pcm.push_back(clamp_pcm16(left[s]));
      out_pcm.push_back(clamp_pcm16(right[s]));
    }
  }
  return true;
}

bool Bink2AudioDecoder::decode_packet(std::span<const std::uint8_t> packet,
                                      std::vector<std::int16_t>& out_pcm) {
  out_pcm.clear();
  if (packet.empty()) {
    return true;
  }
  if (packet.size() < 4u) {
    return false;
  }

  const std::uint32_t reported_bytes = read_u32_le_u8(packet, 0u);
  if (reported_bytes > kMaxReportedPacketBytes) {
    return false;
  }
  const std::size_t frame_sample_align = static_cast<std::size_t>(channels_) * 2u;
  if ((reported_bytes % frame_sample_align) != 0u) {
    return false;
  }
  if (reported_bytes == 0u) {
    return true;
  }

  const std::size_t target_samples = static_cast<std::size_t>(reported_bytes) / 2u;
  out_pcm.reserve(target_samples);

  const bool saved_first = first_;
  const auto saved_previous = previous_;
  auto rollback = [&]() {
    first_ = saved_first;
    previous_ = saved_previous;
    out_pcm.clear();
  };

  BitReader reader(packet.subspan(4u));
  while (out_pcm.size() < target_samples && reader.bits_remaining() >= 32u) {
    if (!decode_block(reader, out_pcm)) {
      rollback();
      return false;
    }
  }

  if (out_pcm.size() < target_samples) {
    rollback();
    return false;
  }

  if (out_pcm.size() > target_samples) {
    out_pcm.resize(target_samples);
  }
  return true;
}

bool Bink2AudioDecoder::decode_packet(std::span<const std::byte> packet,
                                      std::vector<std::int16_t>& out_pcm) {
  const auto bytes = std::span<const std::uint8_t>(
      reinterpret_cast<const std::uint8_t*>(packet.data()), packet.size());
  return decode_packet(bytes, out_pcm);
}

namespace {

constexpr std::size_t kPlaneMargin = 32u;
constexpr std::int32_t kMaxVideoQ = 36;

constexpr std::uint8_t kMbIntra = 0u;
constexpr std::uint8_t kMbSkip = 1u;
constexpr std::uint8_t kMbMotion = 2u;
constexpr std::uint8_t kMbResidue = 3u;

using MotionVector = std::array<std::int32_t, 2>;

constexpr std::array<std::uint8_t, 16> kZOrder = {
    0u, 1u, 4u, 5u, 2u, 3u, 6u, 7u, 8u, 9u, 12u, 13u, 10u, 11u, 14u, 15u,
};

constexpr std::array<std::uint8_t, 16> kInvZOrder = {
    0u, 1u, 4u, 5u, 2u, 3u, 6u, 7u, 8u, 9u, 12u, 13u, 10u, 11u, 14u, 15u,
};

constexpr std::array<std::uint8_t, 64> kScanG = {
    0u,  8u,  1u,  2u,  9u,  16u, 24u, 17u, 10u, 3u,  4u,  11u, 18u, 25u, 32u, 40u,
    33u, 26u, 19u, 12u, 5u,  6u,  13u, 20u, 27u, 34u, 41u, 48u, 56u, 49u, 42u, 35u,
    28u, 21u, 14u, 7u,  15u, 22u, 29u, 36u, 43u, 50u, 57u, 58u, 51u, 44u, 37u, 30u,
    23u, 31u, 38u, 45u, 52u, 59u, 60u, 53u, 46u, 39u, 47u, 54u, 61u, 62u, 55u, 63u,
};

constexpr std::array<std::array<std::int32_t, 64>, 4> kQmGLumaIntra = {{
    {1024, 1432, 1506, 1181, 1843, 2025, 5271, 8592, 1313, 1669, 1630, 1672, 2625, 3442, 8023, 12794,
     1076, 1755, 1808, 1950, 3980, 4875, 8813, 11909, 1350, 1868, 2127, 2016, 4725, 4450, 7712, 9637,
     2458, 3103, 4303, 4303, 6963, 6835, 11079, 13365, 3375, 5704, 5052, 6049, 9198, 7232, 10725, 9834,
     5486, 7521, 7797, 7091, 11079, 10016, 13559, 12912, 7279, 7649, 7020, 6097, 9189, 9047, 12661, 13768},
    {1218, 1703, 1791, 1405, 2192, 2408, 6268, 10218, 1561, 1985, 1938, 1988, 3122, 4093, 9541, 15215,
     1279, 2087, 2150, 2319, 4733, 5798, 10481, 14162, 1606, 2222, 2530, 2398, 5619, 5292, 9171, 11460,
     2923, 3690, 5117, 5118, 8281, 8128, 13176, 15894, 4014, 6783, 6008, 7194, 10938, 8600, 12755, 11694,
     6524, 8944, 9272, 8433, 13176, 11911, 16125, 15354, 8657, 9096, 8348, 7250, 10927, 10759, 15056, 16373},
    {1448, 2025, 2130, 1671, 2607, 2864, 7454, 12151, 1856, 2360, 2305, 2364, 3713, 4867, 11346, 18094,
     1521, 2482, 2557, 2758, 5628, 6894, 12464, 16841, 1909, 2642, 3008, 2852, 6683, 6293, 10906, 13629,
     3476, 4388, 6085, 6086, 9847, 9666, 15668, 18901, 4773, 8066, 7145, 8555, 13007, 10227, 15168, 13907,
     7758, 10637, 11026, 10028, 15668, 14165, 19175, 18259, 10294, 10817, 9927, 8622, 12995, 12794, 17905, 19470},
    {1722, 2408, 2533, 1987, 3100, 3406, 8864, 14450, 2208, 2807, 2741, 2811, 4415, 5788, 13493, 21517,
     1809, 2951, 3041, 3280, 6693, 8199, 14822, 20028, 2271, 3142, 3578, 3391, 7947, 7484, 12969, 16207,
     4133, 5218, 7236, 7238, 11711, 11495, 18633, 22478, 5677, 9592, 8497, 10174, 15469, 12162, 18038, 16538,
     9226, 12649, 13112, 11926, 18633, 16845, 22804, 21715, 12242, 12864, 11806, 10254, 15454, 15215, 21293, 23155},
}};

constexpr std::array<std::array<std::int32_t, 64>, 4> kQmGChromaIntra = {{
    {1024, 1193, 1434, 2203, 5632, 4641, 5916, 6563, 1193, 1622, 1811, 3606, 6563, 5408, 6894, 7649,
     1434, 1811, 3515, 4875, 5916, 4875, 6215, 6894, 2203, 3606, 4875, 3824, 4641, 3824, 4875, 5408,
     5632, 6563, 5916, 4641, 5632, 4641, 5916, 6563, 4641, 5408, 4875, 3824, 4641, 3824, 4875, 5408,
     5916, 6894, 6215, 4875, 5916, 4875, 6215, 6894, 6563, 7649, 6894, 5408, 6563, 5408, 6894, 7649},
    {1218, 1419, 1706, 2620, 6698, 5519, 7035, 7805, 1419, 1929, 2153, 4288, 7805, 6432, 8199, 9096,
     1706, 2153, 4180, 5798, 7035, 5798, 7390, 8199, 2620, 4288, 5798, 4548, 5519, 4548, 5798, 6432,
     6698, 7805, 7035, 5519, 6698, 5519, 7035, 7805, 5519, 6432, 5798, 4548, 5519, 4548, 5798, 6432,
     7035, 8199, 7390, 5798, 7035, 5798, 7390, 8199, 7805, 9096, 8199, 6432, 7805, 6432, 8199, 9096},
    {1448, 1688, 2028, 3116, 7965, 6563, 8367, 9282, 1688, 2294, 2561, 5099, 9282, 7649, 9750, 10817,
     2028, 2561, 4971, 6894, 8367, 6894, 8789, 9750, 3116, 5099, 6894, 5408, 6563, 5408, 6894, 7649,
     7965, 9282, 8367, 6563, 7965, 6563, 8367, 9282, 6563, 7649, 6894, 5408, 6563, 5408, 6894, 7649,
     8367, 9750, 8789, 6894, 8367, 6894, 8789, 9750, 9282, 10817, 9750, 7649, 9282, 7649, 9750, 10817},
    {1722, 2007, 2412, 3706, 9472, 7805, 9950, 11038, 2007, 2729, 3045, 6064, 11038, 9096, 11595, 12864,
     2412, 3045, 5912, 8199, 9950, 8199, 10452, 11595, 3706, 6064, 8199, 6432, 7805, 6432, 8199, 9096,
     9472, 11038, 9950, 7805, 9472, 7805, 9950, 11038, 7805, 9096, 8199, 6432, 7805, 6432, 8199, 9096,
     9950, 11595, 10452, 8199, 9950, 8199, 10452, 11595, 11038, 12864, 11595, 9096, 11038, 9096, 11595, 12864},
}};

constexpr std::array<std::array<std::int32_t, 64>, 4> kQmGInter = {{
    {1024, 1193, 1076, 844, 1052, 914, 1225, 1492, 1193, 1391, 1254, 983, 1227, 1065, 1463, 1816,
     1076, 1254, 1161, 936, 1195, 1034, 1444, 1741, 844, 983, 936, 811, 1055, 927, 1305, 1584,
     1052, 1227, 1195, 1055, 1451, 1336, 1912, 2354, 914, 1065, 1034, 927, 1336, 1313, 1945, 2486,
     1225, 1463, 1444, 1305, 1912, 1945, 3044, 4039, 1492, 1816, 1741, 1584, 2354, 2486, 4039, 5679},
    {1218, 1419, 1279, 1003, 1252, 1087, 1457, 1774, 1419, 1654, 1491, 1169, 1459, 1267, 1739, 2159,
     1279, 1491, 1381, 1113, 1421, 1230, 1717, 2070, 1003, 1169, 1113, 965, 1254, 1103, 1552, 1884,
     1252, 1459, 1421, 1254, 1725, 1589, 2274, 2799, 1087, 1267, 1230, 1103, 1589, 1562, 2313, 2956,
     1457, 1739, 1717, 1552, 2274, 2313, 3620, 4803, 1774, 2159, 2070, 1884, 2799, 2956, 4803, 6753},
    {1448, 1688, 1521, 1193, 1488, 1293, 1732, 2110, 1688, 1967, 1773, 1391, 1735, 1507, 2068, 2568,
     1521, 1773, 1642, 1323, 1690, 1462, 2042, 2462, 1193, 1391, 1323, 1147, 1492, 1311, 1845, 2241,
     1488, 1735, 1690, 1492, 2052, 1889, 2704, 3328, 1293, 1507, 1462, 1311, 1889, 1857, 2751, 3515,
     1732, 2068, 2042, 1845, 2704, 2751, 4306, 5712, 2110, 2568, 2462, 2241, 3328, 3515, 5712, 8031},
    {1722, 2007, 1809, 1419, 1770, 1537, 2060, 2509, 2007, 2339, 2108, 1654, 2063, 1792, 2460, 3054,
     1809, 2108, 1953, 1574, 2010, 1739, 2428, 2928, 1419, 1654, 1574, 1364, 1774, 1559, 2195, 2664,
     1770, 2063, 2010, 1774, 2440, 2247, 3216, 3958, 1537, 1792, 1739, 1559, 2247, 2209, 3271, 4181,
     2060, 2460, 2428, 2195, 3216, 3271, 5120, 6793, 2509, 3054, 2928, 2664, 3958, 4181, 6793, 9550},
}};

constexpr std::array<std::int32_t, 37> kDcScale = {
    1024,   1218,   1448,   1722,   2048,   2435,   2896,   3444,   4096,   4871,
    5793,   6889,   8192,   9742,   11585,  13777,  16384,  19484,  23170,  27555,
    32768,  38968,  46341,  55109,  65536,  77936,  92682,  110218, 131072, 155872,
    185364, 220436, 262144, 311744, 370728, 440872, 524288,
};

constexpr std::array<std::string_view, 14> kGSkip0Codes = {
    "1",         "000",       "0010",      "001101000", "001101100", "0011000", "0011001",
    "001101010", "00110111",  "001101001", "001101101", "001101011", "01",      "00111",
};

constexpr std::array<std::string_view, 14> kGSkip1Codes = {
    "1",       "001",     "0000",     "0001",     "01000",   "0100110", "01010",
    "010010",  "0101110", "01011110", "01011111", "0100111", "011",     "010110",
};

constexpr std::array<std::string_view, 16> kGMvCodes = {
    "1",       "011",     "00110",   "00111",   "0001100", "0001110", "0001101", "0001111",
    "0001011", "0001001", "0001010", "0001000", "00101",   "00100",   "010",     "0000",
};

class VlcTable {
 public:
  explicit VlcTable(std::span<const std::string_view> codes) {
    int max_len = 0;
    for (const auto code : codes) {
      max_len = (std::max)(max_len, static_cast<int>(code.size()));
    }
    max_len_ = max_len;
    lut_.assign(std::size_t{1} << max_len_, Entry{0u, 0u});
    for (std::size_t sym = 0; sym < codes.size(); ++sym) {
      std::uint32_t val = 0u;
      const auto code = codes[sym];
      for (std::size_t i = 0; i < code.size(); ++i) {
        if (code[i] == '1') {
          val |= std::uint32_t{1} << i;
        }
      }
      const std::size_t len = code.size();
      const std::size_t step = std::size_t{1} << len;
      for (std::size_t idx = val; idx < lut_.size(); idx += step) {
        lut_[idx] = Entry{static_cast<std::uint8_t>(sym), static_cast<std::uint8_t>(len)};
      }
    }
  }

  bool read(BitReader& br, std::uint32_t& out_sym) const noexcept {
    const std::uint32_t idx = br.peek_bits(max_len_);
    const Entry entry = lut_[idx];
    if (entry.len == 0u) {
      out_sym = 0u;
      return false;
    }
    if (!br.skip_bits(entry.len)) {
      out_sym = 0u;
      return false;
    }
    out_sym = entry.sym;
    return true;
  }

 private:
  struct Entry {
    std::uint8_t sym{0u};
    std::uint8_t len{0u};
  };

  int max_len_{0};
  std::vector<Entry> lut_;
};

const VlcTable& g_skip0_vlc() {
  static const VlcTable table(kGSkip0Codes);
  return table;
}

const VlcTable& g_skip1_vlc() {
  static const VlcTable table(kGSkip1Codes);
  return table;
}

const VlcTable& g_mv_vlc() {
  static const VlcTable table(kGMvCodes);
  return table;
}

inline std::uint8_t clip8(std::int32_t v) noexcept {
  return static_cast<std::uint8_t>(std::clamp(v, 0, 255));
}

inline std::int32_t median3(std::int32_t a, std::int32_t b, std::int32_t c) noexcept {
  const std::int32_t lo = (a < b) ? a : b;
  const std::int32_t hi = (a < b) ? b : a;
  if (c < lo) {
    return lo;
  }
  if (c > hi) {
    return hi;
  }
  return c;
}

inline std::int32_t safe_clamp(std::int32_t v, std::int32_t lo, std::int32_t hi) noexcept {
  const std::int32_t clamped_lo = (v < lo) ? lo : v;
  return (clamped_lo > hi) ? hi : clamped_lo;
}

inline std::int32_t wrapping_add_i32(std::int32_t a, std::int32_t b) noexcept {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}

inline std::uint32_t ceil_to_u32(std::uint32_t v, std::uint32_t n) noexcept {
  return ((v + n - 1u) / n) * n;
}

inline bool is_chroma_plane(std::size_t plane_idx) noexcept {
  return plane_idx == 1u || plane_idx == 2u;
}

struct PlaneBuf {
  std::size_t w{0};
  std::size_t h{0};
  std::size_t stride{0};
  std::vector<std::uint8_t> data;

  void allocate(std::size_t width, std::size_t height, std::uint8_t fill) {
    w = width;
    h = height;
    stride = width + 2u * kPlaneMargin;
    data.assign(stride * (height + 2u * kPlaneMargin), fill);
  }

  [[nodiscard]] bool contains(std::int64_t x, std::int64_t y, std::size_t bw, std::size_t bh) const noexcept {
    const std::int64_t m = static_cast<std::int64_t>(kPlaneMargin);
    return x >= -m && y >= -m &&
           x + static_cast<std::int64_t>(bw) <= static_cast<std::int64_t>(w) + m &&
           y + static_cast<std::int64_t>(bh) <= static_cast<std::int64_t>(h) + m;
  }

  [[nodiscard]] std::size_t idx(std::int64_t x, std::int64_t y) const noexcept {
    return static_cast<std::size_t>(y + static_cast<std::int64_t>(kPlaneMargin)) * stride +
           static_cast<std::size_t>(x + static_cast<std::int64_t>(kPlaneMargin));
  }

  void extend_edges() noexcept {
    if (w == 0u || h == 0u) {
      return;
    }
    for (std::size_t y = 0; y < h; ++y) {
      const std::size_t row = (y + kPlaneMargin) * stride;
      const std::uint8_t left = data[row + kPlaneMargin];
      const std::uint8_t right = data[row + kPlaneMargin + w - 1u];
      std::fill_n(data.data() + row, kPlaneMargin, left);
      std::fill_n(data.data() + row + kPlaneMargin + w, kPlaneMargin, right);
    }
    const std::size_t first_row = kPlaneMargin * stride;
    const std::size_t last_row = (kPlaneMargin + h - 1u) * stride;
    for (std::size_t y = 0; y < kPlaneMargin; ++y) {
      std::memcpy(data.data() + y * stride, data.data() + first_row, stride);
      std::memcpy(data.data() + (kPlaneMargin + h + y) * stride, data.data() + last_row, stride);
    }
  }

  void crop_into(std::size_t out_w, std::size_t out_h, std::vector<std::uint8_t>& out) const {
    const std::size_t cw = (std::min)(out_w, w);
    const std::size_t ch = (std::min)(out_h, h);
    out.resize(cw * ch);
    for (std::size_t y = 0; y < ch; ++y) {
      const std::size_t src_off = idx(0, static_cast<std::int64_t>(y));
      std::memcpy(out.data() + y * cw, data.data() + src_off, cw);
    }
  }
};

struct VideoFrameBuf {
  std::vector<PlaneBuf> planes;

  void allocate(std::size_t aligned_w, std::size_t aligned_h, bool has_alpha) {
    planes.resize(has_alpha ? 4u : 3u);
    planes[0].allocate(aligned_w, aligned_h, 0u);
    planes[1].allocate(aligned_w / 2u, aligned_h / 2u, 128u);
    planes[2].allocate(aligned_w / 2u, aligned_h / 2u, 128u);
    if (has_alpha) {
      planes[3].allocate(aligned_w, aligned_h, 255u);
    }
  }

  void extend_edges() noexcept {
    for (auto& p : planes) {
      p.extend_edges();
    }
  }
};

struct BlockFilterInfo {
  bool intra{false};
  std::uint8_t s{0u};
  std::int32_t dc{0};
  MotionVector mv{0, 0};

  [[nodiscard]] std::int16_t word() const noexcept {
    if (!intra) {
      return 0;
    }
    const std::uint16_t packed = static_cast<std::uint16_t>(
        0x8000u |
        ((static_cast<std::uint16_t>(s) & 3u) << 13u) |
        (static_cast<std::uint16_t>(dc) & 0x1FFFu));
    return static_cast<std::int16_t>(packed);
  }

  [[nodiscard]] std::uint8_t strength() const noexcept {
    return intra ? s : 0u;
  }
};

struct PlaneBlockGrid {
  std::size_t bw{0};
  std::size_t bh{0};
  std::vector<BlockFilterInfo> info;

  void allocate(std::size_t block_w, std::size_t block_h) {
    bw = block_w;
    bh = block_h;
    info.assign(bw * bh, BlockFilterInfo{});
  }

  void reset() noexcept {
    std::fill(info.begin(), info.end(), BlockFilterInfo{});
  }

  [[nodiscard]] const BlockFilterInfo& get(std::size_t bx, std::size_t by) const noexcept {
    return info[by * bw + bx];
  }

  void set(std::size_t bx, std::size_t by, const BlockFilterInfo& b) noexcept {
    if (bx < bw && by < bh) {
      info[by * bw + bx] = b;
    }
  }
};

inline std::uint8_t compute_intra_strength(bool coded, std::uint32_t count) noexcept {
  if (!coded) {
    return 3u;
  }
  return static_cast<std::uint8_t>((count < 8u ? 1u : 0u) + (count < 4u ? 1u : 0u) + (count == 0u ? 1u : 0u));
}

inline std::int32_t idct_m_a(std::int32_t v) noexcept { return v + (v >> 2); }
inline std::int32_t idct_m_b(std::int32_t v) noexcept { return v >> 1; }
inline std::int32_t idct_m_c(std::int32_t v) noexcept { return v - (v >> 2) - (v >> 4); }
inline std::int32_t idct_m_d(std::int32_t v) noexcept { return v + (v >> 2) - (v >> 4); }
inline std::int32_t idct_m_e(std::int32_t v) noexcept { return v >> 2; }

void idct_int_1d(std::array<std::int16_t, 64>& a, std::size_t start, std::size_t step, int sh) noexcept {
  const std::int32_t x0 = a[start + 0u * step];
  const std::int32_t x1 = a[start + 1u * step];
  const std::int32_t x2 = a[start + 2u * step];
  const std::int32_t x3 = a[start + 3u * step];
  const std::int32_t x4 = a[start + 4u * step];
  const std::int32_t x5 = a[start + 5u * step];
  const std::int32_t x6 = a[start + 6u * step];
  const std::int32_t x7 = a[start + 7u * step];

  const std::int32_t e0 = x0 + x4;
  const std::int32_t e1 = x0 - x4;
  const std::int32_t p = idct_m_a(x2) + idct_m_b(x6);
  const std::int32_t q = idct_m_b(x2) - idct_m_a(x6);
  const std::int32_t ee0 = e0 + p;
  const std::int32_t ee3 = e0 - p;
  const std::int32_t ee1 = e1 + q;
  const std::int32_t ee2 = e1 - q;

  const std::int32_t g = x3 + x5;
  const std::int32_t h = x3 - x5;
  const std::int32_t u = x1 + g;
  const std::int32_t w = x1 - g;
  const std::int32_t r = h + x7;
  const std::int32_t t = h - x7;

  const std::int32_t o0 = idct_m_d(u) + idct_m_e(r);
  const std::int32_t o3 = idct_m_e(u) - idct_m_d(r);
  const std::int32_t o1 = w + idct_m_c(t);
  const std::int32_t o2 = idct_m_c(w) - t;

  const std::array<std::int32_t, 8> y = {
      ee0 + o0, ee1 + o1, ee2 + o2, ee3 + o3,
      ee3 - o3, ee2 - o2, ee1 - o1, ee0 - o0,
  };
  for (std::size_t k = 0; k < 8u; ++k) {
    a[start + k * step] = static_cast<std::int16_t>(y[k] >> sh);
  }
}

void idct_int(std::array<std::int16_t, 64>& a) noexcept {
  for (std::size_t c = 0; c < 8u; ++c) {
    idct_int_1d(a, c, 8u, 0);
  }
  for (std::size_t r = 0; r < 8u; ++r) {
    idct_int_1d(a, 8u * r, 1u, 6);
  }
}

void write_int_block(PlaneBuf& plane,
                     std::size_t x,
                     std::size_t y,
                     const std::array<std::int16_t, 64>& a,
                     bool add) noexcept {
  for (std::size_t i = 0; i < 8u; ++i) {
    const std::size_t base = plane.idx(static_cast<std::int64_t>(x), static_cast<std::int64_t>(y + i));
    for (std::size_t j = 0; j < 8u; ++j) {
      const std::int32_t v = static_cast<std::int32_t>(a[8u * j + i]);
      std::uint8_t& dst = plane.data[base + j];
      dst = add ? clip8(static_cast<std::int32_t>(dst) + v) : clip8(v);
    }
  }
}

inline std::int32_t luma_tap_raw(const std::array<std::int32_t, 6>& s) noexcept {
  return (((19 * (s[2] + s[3])) >> 1) - 2 * (s[1] + s[4]) + ((s[0] + s[5]) >> 1) + 8) >> 4;
}

inline std::uint8_t luma_tap(const std::array<std::int32_t, 6>& s) noexcept {
  return clip8(luma_tap_raw(s));
}

inline std::uint8_t chroma_tap(std::int32_t a, std::int32_t b, std::int32_t f) noexcept {
  switch (f) {
    case 1:
      return static_cast<std::uint8_t>((6 * a + 2 * b + 4) >> 3);
    case 2:
      return static_cast<std::uint8_t>((a + b + 1) >> 1);
    case 3:
      return static_cast<std::uint8_t>((2 * a + 6 * b + 4) >> 3);
    default:
      return static_cast<std::uint8_t>(a);
  }
}

bool copy_block(PlaneBuf& dst,
                std::size_t dx,
                std::size_t dy,
                const PlaneBuf& src,
                std::int64_t sx,
                std::int64_t sy,
                std::size_t size) noexcept {
  if (!src.contains(sx, sy, size, size)) {
    return false;
  }
  for (std::size_t r = 0; r < size; ++r) {
    const std::size_t si = src.idx(sx, sy + static_cast<std::int64_t>(r));
    const std::size_t di = dst.idx(static_cast<std::int64_t>(dx), static_cast<std::int64_t>(dy + r));
    std::memcpy(dst.data.data() + di, src.data.data() + si, size);
  }
  return true;
}

bool mc_luma(PlaneBuf& dst,
             std::size_t dx,
             std::size_t dy,
             const PlaneBuf& src,
             std::int64_t sx,
             std::int64_t sy,
             std::int32_t fx,
             std::int32_t fy) noexcept {
  constexpr std::size_t kN = 16u;
  if (fx == 0 && fy == 0) {
    return copy_block(dst, dx, dy, src, sx, sy, kN);
  }
  if (!src.contains(sx - 2, sy - 2, kN + 5u, kN + 5u)) {
    return false;
  }
  auto px = [&](std::int64_t x, std::int64_t y) noexcept -> std::int32_t {
    return static_cast<std::int32_t>(src.data[src.idx(x, y)]);
  };
  if (fx == 1 && fy == 0) {
    for (std::size_t r = 0; r < kN; ++r) {
      const std::size_t di = dst.idx(static_cast<std::int64_t>(dx), static_cast<std::int64_t>(dy + r));
      const std::int64_t y = sy + static_cast<std::int64_t>(r);
      for (std::size_t c = 0; c < kN; ++c) {
        const std::int64_t x = sx + static_cast<std::int64_t>(c);
        dst.data[di + c] = luma_tap({px(x - 2, y), px(x - 1, y), px(x, y), px(x + 1, y), px(x + 2, y), px(x + 3, y)});
      }
    }
  } else if (fx == 0 && fy == 1) {
    for (std::size_t r = 0; r < kN; ++r) {
      const std::size_t di = dst.idx(static_cast<std::int64_t>(dx), static_cast<std::int64_t>(dy + r));
      const std::int64_t y = sy + static_cast<std::int64_t>(r);
      for (std::size_t c = 0; c < kN; ++c) {
        const std::int64_t x = sx + static_cast<std::int64_t>(c);
        dst.data[di + c] = luma_tap({px(x, y - 2), px(x, y - 1), px(x, y), px(x, y + 1), px(x, y + 2), px(x, y + 3)});
      }
    }
  } else {
    std::array<std::array<std::int32_t, kN>, kN + 5u> tmp{};
    for (std::size_t r = 0; r < kN + 5u; ++r) {
      const std::int64_t y = sy + static_cast<std::int64_t>(r) - 2;
      for (std::size_t c = 0; c < kN; ++c) {
        const std::int64_t x = sx + static_cast<std::int64_t>(c);
        tmp[r][c] = luma_tap_raw({px(x - 2, y), px(x - 1, y), px(x, y), px(x + 1, y), px(x + 2, y), px(x + 3, y)});
      }
    }
    for (std::size_t r = 0; r < kN; ++r) {
      const std::size_t di = dst.idx(static_cast<std::int64_t>(dx), static_cast<std::int64_t>(dy + r));
      for (std::size_t c = 0; c < kN; ++c) {
        dst.data[di + c] = luma_tap({tmp[r][c], tmp[r + 1u][c], tmp[r + 2u][c], tmp[r + 3u][c], tmp[r + 4u][c], tmp[r + 5u][c]});
      }
    }
  }
  return true;
}

bool mc_chroma(PlaneBuf& dst,
               std::size_t dx,
               std::size_t dy,
               const PlaneBuf& src,
               std::int64_t sx,
               std::int64_t sy,
               std::int32_t fx,
               std::int32_t fy) noexcept {
  constexpr std::size_t kN = 8u;
  if (fx == 0 && fy == 0) {
    return copy_block(dst, dx, dy, src, sx, sy, kN);
  }
  if (!src.contains(sx, sy, kN + 1u, kN + 1u)) {
    return false;
  }
  auto px = [&](std::int64_t x, std::int64_t y) noexcept -> std::int32_t {
    return static_cast<std::int32_t>(src.data[src.idx(x, y)]);
  };
  if (fy == 0) {
    for (std::size_t r = 0; r < kN; ++r) {
      const std::size_t di = dst.idx(static_cast<std::int64_t>(dx), static_cast<std::int64_t>(dy + r));
      const std::int64_t y = sy + static_cast<std::int64_t>(r);
      for (std::size_t c = 0; c < kN; ++c) {
        const std::int64_t x = sx + static_cast<std::int64_t>(c);
        dst.data[di + c] = chroma_tap(px(x, y), px(x + 1, y), fx);
      }
    }
  } else if (fx == 0) {
    for (std::size_t r = 0; r < kN; ++r) {
      const std::size_t di = dst.idx(static_cast<std::int64_t>(dx), static_cast<std::int64_t>(dy + r));
      const std::int64_t y = sy + static_cast<std::int64_t>(r);
      for (std::size_t c = 0; c < kN; ++c) {
        const std::int64_t x = sx + static_cast<std::int64_t>(c);
        dst.data[di + c] = chroma_tap(px(x, y), px(x, y + 1), fy);
      }
    }
  } else {
    const std::int32_t wax = 8 - 2 * fx;
    const std::int32_t wbx = 2 * fx;
    const std::int32_t way = 8 - 2 * fy;
    const std::int32_t wby = 2 * fy;
    for (std::size_t r = 0; r < kN; ++r) {
      const std::size_t di = dst.idx(static_cast<std::int64_t>(dx), static_cast<std::int64_t>(dy + r));
      const std::int64_t y = sy + static_cast<std::int64_t>(r);
      for (std::size_t c = 0; c < kN; ++c) {
        const std::int64_t x = sx + static_cast<std::int64_t>(c);
        const std::int32_t h0 = wax * px(x, y) + wbx * px(x + 1, y);
        const std::int32_t h1 = wax * px(x, y + 1) + wbx * px(x + 1, y + 1);
        dst.data[di + c] = static_cast<std::uint8_t>((way * h0 + wby * h1 + 32) >> 6);
      }
    }
  }
  return true;
}

std::int32_t block_dc_from_pixels(const PlaneBuf& plane, std::size_t x, std::size_t y) noexcept {
  auto avg = [](std::int32_t a, std::int32_t b) noexcept -> std::int32_t {
    return (a + b + 1) >> 1;
  };
  std::int32_t sum = 0;
  for (std::size_t c = 0; c < 8u; ++c) {
    std::array<std::int32_t, 8> v{};
    for (std::size_t r = 0; r < 8u; ++r) {
      v[r] = static_cast<std::int32_t>(plane.data[plane.idx(static_cast<std::int64_t>(x + c),
                                                            static_cast<std::int64_t>(y + r))]);
    }
    sum += avg(avg(avg(v[0], v[1]), avg(v[2], v[3])),
               avg(avg(v[4], v[5]), avg(v[6], v[7])));
  }
  return sum;
}

inline std::pair<std::size_t, std::size_t> block_origin(std::size_t plane_idx,
                                                        std::size_t k,
                                                        std::size_t mbx,
                                                        std::size_t mby) noexcept {
  if (is_chroma_plane(plane_idx)) {
    return {16u * mbx + 8u * (k & 1u), 16u * mby + 8u * (k >> 1u)};
  }
  const std::size_t z = kZOrder[k];
  return {32u * mbx + 8u * (z & 3u), 32u * mby + 8u * (z >> 2u)};
}

std::vector<std::uint32_t> compute_slice_boundaries(char revision,
                                                    std::uint32_t height,
                                                    std::uint32_t video_flags) {
  const std::uint32_t h32 = ceil_to_u32(height, 32u);
  if (revision == 'g') {
    if (h32 < 128u) {
      return {h32};
    }
    return {((height / 2u) + 16u) & ~31u, h32};
  }
  constexpr std::array<std::uint32_t, 4> kSliceCounts = {2u, 3u, 4u, 8u};
  const std::uint32_t s = kSliceCounts[video_flags & 3u];
  std::vector<std::uint32_t> bounds;
  bounds.reserve(s);
  std::int64_t start = 0;
  std::int64_t end = static_cast<std::int64_t>(h32) + 32 * static_cast<std::int64_t>(s) - 1;
  for (std::uint32_t i = 0; i + 1u < s; ++i) {
    const std::int64_t step = ((end - start) / static_cast<std::int64_t>(s - i)) & ~std::int64_t{31};
    start += step;
    end -= 32;
    bounds.push_back(static_cast<std::uint32_t>(start));
  }
  bounds.push_back(h32);
  return bounds;
}

bool read_edge_flags(BitReader& br, std::size_t count, std::vector<std::uint8_t>& out_flags) {
  out_flags.assign(count, 0u);
  std::uint32_t coded = 0u;
  if (!br.read_bit(coded)) {
    return false;
  }
  if (coded == 0u) {
    for (std::size_t i = 0; i < count; ++i) {
      std::uint32_t b = 0u;
      if (!br.read_bit(b)) {
        return false;
      }
      out_flags[i] = static_cast<std::uint8_t>(b);
    }
    return true;
  }

  enum class EdgeMode { kNone, kLiteral, kToggle, kExplicit };
  std::size_t pos = 0u;
  std::size_t left = count;
  EdgeMode mode = EdgeMode::kNone;
  std::uint8_t flag = 0u;

  while (left > 0u) {
    std::uint32_t is_run = 0u;
    if (!br.read_bit(is_run)) {
      return false;
    }
    if (is_run == 0u) {
      if (mode == EdgeMode::kToggle) {
        flag = static_cast<std::uint8_t>(1u - flag);
      } else {
        std::uint32_t b = 0u;
        if (!br.read_bit(b)) {
          return false;
        }
        flag = static_cast<std::uint8_t>(b);
      }
      mode = EdgeMode::kLiteral;
      const std::size_t n = (std::min<std::size_t>)(left, 5u);
      out_flags[pos] = flag;
      for (std::size_t i = 1u; i < n; ++i) {
        std::uint32_t b = 0u;
        if (!br.read_bit(b)) {
          return false;
        }
        out_flags[pos + i] = static_cast<std::uint8_t>(b);
      }
      pos += n;
      left -= n;
    } else {
      const std::size_t w = (left < 4u) ? 2u : ((left < 16u) ? 4u : 5u);
      std::size_t run = 0u;
      if (mode == EdgeMode::kToggle) {
        flag = static_cast<std::uint8_t>(1u - flag);
        run = w + 1u;
      } else {
        std::uint32_t b = 0u;
        if (!br.read_bit(b)) {
          return false;
        }
        flag = static_cast<std::uint8_t>(b);
        run = w + 2u;
      }
      run = (std::min)(run, left);
      left -= run;
      if (left > 0u) {
        std::uint32_t raw_extra = 0u;
        if (!br.read_bits(static_cast<int>(w), raw_extra)) {
          return false;
        }
        const std::size_t extra = (std::min<std::size_t>)(raw_extra, left);
        left -= extra;
        run += extra;
        mode = (extra == ((std::size_t{1} << w) - 1u)) ? EdgeMode::kExplicit : EdgeMode::kToggle;
      }
      std::fill_n(out_flags.data() + pos, run, flag);
      pos += run;
    }
  }
  return true;
}

struct MbStateG {
  std::int32_t intra_q{0};
  std::int32_t inter_q{0};
  std::array<std::array<std::int32_t, 16>, 4> dc{};
  std::uint8_t ty{0u};
  std::array<MotionVector, 4> mv{};
};

struct RowStateG {
  std::array<std::array<std::uint32_t, 2>, 4> cbp{};
  std::array<std::uint8_t, 4> lru{kMbMotion, kMbResidue, kMbSkip, kMbIntra};
};

struct DcNeighboursI32 {
  bool has_left{false};
  bool has_top{false};
  bool has_top_left{false};
  std::array<std::int32_t, 16> left{};
  std::array<std::int32_t, 16> top{};
  std::array<std::int32_t, 16> top_left{};
};

void predict_dc_i32(std::size_t n,
                    const std::array<std::int32_t, 16>& r,
                    const DcNeighboursI32& nb,
                    bool intra,
                    std::int32_t lo,
                    std::int32_t hi,
                    std::array<std::int32_t, 16>& out) noexcept {
  const std::int32_t g = (n == 16u) ? 4 : 2;
  auto idx = [g](std::int32_t row, std::int32_t col) noexcept -> std::size_t {
    if (g == 4) {
      return kInvZOrder[static_cast<std::size_t>(row * 4 + col)];
    }
    return static_cast<std::size_t>(row * 2 + col);
  };
  auto get = [&](std::int32_t row, std::int32_t col, std::int32_t& val) noexcept -> bool {
    if (row >= 0 && col >= 0) {
      val = out[idx(row, col)];
      return true;
    }
    if (row < 0 && col < 0) {
      if (!nb.has_top_left) {
        return false;
      }
      val = nb.top_left[idx(g - 1, g - 1)];
      return true;
    }
    if (row < 0) {
      if (!nb.has_top) {
        return false;
      }
      val = nb.top[idx(g - 1, col)];
      return true;
    }
    if (!nb.has_left) {
      return false;
    }
    val = nb.left[idx(row, g - 1)];
    return true;
  };

  for (std::size_t k = 0; k < n; ++k) {
    const std::int32_t row = (g == 4) ? static_cast<std::int32_t>(kZOrder[k] >> 2u)
                                      : static_cast<std::int32_t>(k >> 1u);
    const std::int32_t col = (g == 4) ? static_cast<std::int32_t>(kZOrder[k] & 3u)
                                      : static_cast<std::int32_t>(k & 1u);
    std::int32_t l_val = 0;
    std::int32_t t_val = 0;
    const bool has_l = get(row, col - 1, l_val);
    const bool has_t = get(row - 1, col, t_val);
    std::int32_t pred = 0;
    if (has_l && has_t) {
      std::int32_t tl_val = l_val;
      (void)get(row - 1, col - 1, tl_val);
      const std::int32_t mn = (std::min)({l_val, t_val, tl_val});
      const std::int32_t mx = (std::max)({l_val, t_val, tl_val});
      pred = safe_clamp(l_val + t_val - tl_val, mn, mx);
    } else if (has_l) {
      pred = l_val;
    } else if (has_t) {
      pred = t_val;
    } else {
      pred = intra ? 1024 : 0;
    }
    out[k] = safe_clamp(pred + r[k], lo, hi);
  }
}

void mb_dcs_from_pixels(const VideoFrameBuf& frame,
                        std::size_t mbx,
                        std::size_t mby,
                        std::size_t nplanes,
                        std::array<std::array<std::int32_t, 16>, 4>& dc) noexcept {
  for (std::size_t p = 0; p < nplanes; ++p) {
    const PlaneBuf& plane = frame.planes[p];
    if (is_chroma_plane(p)) {
      for (std::size_t k = 0; k < 4u; ++k) {
        const std::size_t x = 16u * mbx + 8u * (k & 1u);
        const std::size_t y = 16u * mby + 8u * (k >> 1u);
        dc[p][k] = block_dc_from_pixels(plane, x, y);
      }
    } else {
      for (std::size_t k = 0; k < 16u; ++k) {
        const std::size_t z = kZOrder[k];
        const std::size_t x = 32u * mbx + 8u * (z & 3u);
        const std::size_t y = 32u * mby + 8u * (z >> 2u);
        dc[p][k] = block_dc_from_pixels(plane, x, y);
      }
    }
  }
}

void refresh_neighbours_g(const VideoFrameBuf& frame,
                          std::vector<MbStateG>& cur,
                          std::vector<MbStateG>& prev,
                          std::size_t mbx,
                          std::size_t mby,
                          bool top_edge,
                          std::size_t nplanes) noexcept {
  const bool left_edge = (mbx == 0u);
  const std::size_t mb_w = cur.size();
  struct Target {
    bool valid{false};
    bool in_prev{false};
    std::size_t col{0};
  };
  std::array<Target, 4> todo{};
  if (!top_edge && !left_edge) {
    todo[0] = Target{true, true, mbx - 1u};
  }
  if (!left_edge) {
    todo[1] = Target{true, false, mbx - 1u};
  }
  if (left_edge && !top_edge && mbx + 1u < mb_w) {
    todo[2] = Target{true, true, mbx + 1u};
  }
  if (!top_edge) {
    todo[3] = Target{true, true, mbx};
  }
  for (const auto& t : todo) {
    if (!t.valid) {
      continue;
    }
    auto& row = t.in_prev ? prev : cur;
    const std::size_t y = t.in_prev ? (mby - 1u) : mby;
    if (t.col < row.size() && row[t.col].ty != kMbIntra) {
      mb_dcs_from_pixels(frame, t.col, y, nplanes, row[t.col].dc);
    }
  }
}

bool read_mb_type_g(BitReader& br, std::array<std::uint8_t, 4>& lru, std::uint8_t& out_type) noexcept {
  std::uint32_t n = 0u;
  if (!br.read_zeros(3u, n)) {
    return false;
  }
  switch (n) {
    case 0u:
      out_type = lru[0];
      return true;
    case 1u:
      out_type = lru[1];
      std::swap(lru[0], lru[1]);
      return true;
    case 2u:
      out_type = lru[3];
      std::swap(lru[2], lru[3]);
      return true;
    default:
      out_type = lru[2];
      std::swap(lru[1], lru[2]);
      return true;
  }
}

bool read_dq_g(BitReader& br, std::int32_t& out_dq) noexcept {
  std::uint32_t raw_n = 0u;
  if (!br.read_zeros(4u, raw_n)) {
    return false;
  }
  std::int32_t n = static_cast<std::int32_t>(raw_n);
  if (n == 3) {
    std::uint32_t b = 0u;
    if (!br.read_bit(b)) {
      return false;
    }
    n += static_cast<std::int32_t>(b);
  } else if (n == 4) {
    std::uint32_t extra = 0u;
    if (!br.read_bits(5, extra)) {
      return false;
    }
    n += static_cast<std::int32_t>(extra) + 1;
  }
  if (n != 0) {
    std::uint32_t sign = 0u;
    if (!br.read_bit(sign)) {
      return false;
    }
    if (sign != 0u) {
      n = -n;
    }
  }
  out_dq = n;
  return true;
}

inline std::int32_t pred_q_g(bool top_edge,
                             bool left_edge,
                             std::int32_t l,
                             std::int32_t t,
                             std::int32_t tl) noexcept {
  if (top_edge && left_edge) {
    return 16;
  }
  if (top_edge) {
    return l;
  }
  if (left_edge) {
    return t;
  }
  return median3(t, l, tl);
}

bool read_luma_cbp_g(BitReader& br, std::uint32_t prev, std::uint32_t frame_flags, std::uint32_t& out_cbp) noexcept {
  int k = std::popcount(prev & 0xFFFFu);
  bool invert = false;
  if (k > 7) {
    k = 16 - k;
    invert = true;
  }
  std::uint32_t cbp = 0u;
  std::uint32_t skip_all = 0u;
  if (!br.read_bit(skip_all)) {
    return false;
  }
  if (skip_all == 0u) {
    if (k < 4) {
      for (int i = 0; i < 4; ++i) {
        std::uint32_t skip_nib = 0u;
        if (!br.read_bit(skip_nib)) {
          return false;
        }
        if (skip_nib == 0u) {
          std::uint32_t nib = 0u;
          if (!br.read_bits(4, nib)) {
            return false;
          }
          cbp |= nib << (4 * i);
        }
      }
    } else {
      if (!br.read_bits(16, cbp)) {
        return false;
      }
    }
  }
  if (invert) {
    cbp ^= 0xFFFFu;
  }
  if (((frame_flags & 0x40000u) == 0u) || (cbp != 0u)) {
    std::uint32_t second_tab = 0u;
    if (!br.read_bit(second_tab)) {
      return false;
    }
    if (second_tab != 0u) {
      cbp |= cbp << 16u;
    }
  }
  out_cbp = cbp;
  return true;
}

bool read_chroma_cbp_g(BitReader& br, std::uint32_t prev, std::uint32_t& out_cbp) noexcept {
  std::uint32_t cbp = (prev & 0xF0000u) | ((std::popcount(prev & 0xFu) >= 2) ? 0xFu : 0u);
  std::uint32_t keep = 0u;
  if (!br.read_bit(keep)) {
    return false;
  }
  if (keep == 0u) {
    if (!br.read_bits(4, cbp)) {
      return false;
    }
    std::uint32_t second_tab = 0u;
    if (!br.read_bit(second_tab)) {
      return false;
    }
    if (second_tab != 0u) {
      cbp |= cbp << 16u;
    }
  }
  out_cbp = cbp;
  return true;
}

bool read_dc_residuals_g(BitReader& br,
                         std::size_t n,
                         std::int32_t q,
                         std::array<std::int32_t, 16>& out_r) noexcept {
  out_r.fill(0);
  const std::size_t q_idx = static_cast<std::size_t>(safe_clamp(q, 8, kMaxVideoQ));
  const std::int64_t scale = static_cast<std::int64_t>(kDcScale[q_idx]);
  std::uint32_t has_dc = 0u;
  if (!br.read_bit(has_dc)) {
    return false;
  }
  if (has_dc == 0u) {
    return true;
  }
  for (std::size_t i = 0; i < n; ++i) {
    std::uint32_t raw_c = 0u;
    if (!br.read_ones(12u, raw_c)) {
      return false;
    }
    std::int64_t c = static_cast<std::int64_t>(raw_c);
    if (c > 3) {
      std::uint32_t extra = 0u;
      if (!br.read_bits(static_cast<int>(c - 3), extra)) {
        return false;
      }
      c = (std::int64_t{1} << (c - 3)) + static_cast<std::int64_t>(extra) + 2;
    }
    if (c != 0) {
      std::uint32_t sign = 0u;
      if (!br.read_bit(sign)) {
        return false;
      }
      if (sign != 0u) {
        c = -c;
      }
    }
    out_r[i] = static_cast<std::int32_t>((c * scale + 512) >> 10);
  }
  return true;
}

bool read_ac_group_g(BitReader& br,
                     std::uint32_t p,
                     std::int32_t q,
                     const std::array<std::array<std::int32_t, 64>, 4>& qm,
                     std::array<std::array<std::int16_t, 64>, 4>& out_coef,
                     std::array<std::uint32_t, 4>& out_count) noexcept {
  for (auto& blk : out_coef) {
    blk.fill(0);
  }
  out_count.fill(0u);
  if ((p & 0xFu) == 0u) {
    return true;
  }
  const VlcTable& table = ((p >> 16u) != 0u) ? g_skip1_vlc() : g_skip0_vlc();
  const auto& m = qm[static_cast<std::size_t>(q & 3)];
  const int shift = q >> 2;

  for (std::size_t b = 0; b < 4u; ++b) {
    if ((p & (std::uint32_t{1} << b)) == 0u) {
      continue;
    }
    std::size_t pos = 1u;
    std::int32_t pending = 0;
    while (pos < 64u) {
      pending -= 1;
      if (pending < 1) {
        std::uint32_t s = 0u;
        if (!table.read(br, s)) {
          return false;
        }
        pending = (s == 13u) ? 7 : 0;
        if (s <= 10u) {
          pos += s;
        } else if (s == 11u) {
          std::uint32_t adv = 0u;
          if (!br.read_bits(6, adv)) {
            return false;
          }
          pos += adv;
        } else if (s == 12u) {
          pos += 64u;
        }
        if (pos >= 64u) {
          break;
        }
      }
      std::uint32_t raw_v = 0u;
      if (!br.read_ones(12u, raw_v)) {
        return false;
      }
      std::int64_t v = static_cast<std::int64_t>(raw_v) + 1;
      if (v > 3) {
        std::uint32_t extra = 0u;
        if (!br.read_bits(static_cast<int>(v - 3), extra)) {
          return false;
        }
        v = static_cast<std::int64_t>(extra) + (std::int64_t{1} << (v - 3)) + 2;
      }
      std::uint32_t sign = 0u;
      if (!br.read_bit(sign)) {
        return false;
      }
      if (sign != 0u) {
        v = -v;
      }
      const std::size_t idx = kScanG[pos];
      const std::int64_t scaled = ((v * static_cast<std::int64_t>(m[idx])) << shift) + 64;
      out_coef[b][idx] = static_cast<std::int16_t>(static_cast<std::uint64_t>(scaled >> 7));
      out_count[b] += 1u;
      pos += 1u;
    }
  }
  return true;
}

bool read_mv_deltas_g(BitReader& br, std::size_t& out_n, std::array<MotionVector, 4>& out_d) noexcept {
  out_d = {};
  std::uint32_t one_vec = 0u;
  if (!br.read_bit(one_vec)) {
    return false;
  }
  out_n = (one_vec != 0u) ? 1u : 4u;
  const VlcTable& mv_tab = g_mv_vlc();
  for (std::size_t c = 0; c < 2u; ++c) {
    for (std::size_t j = 0; j < out_n; ++j) {
      std::uint32_t raw_s = 0u;
      if (!mv_tab.read(br, raw_s)) {
        return false;
      }
      const std::int32_t s = static_cast<std::int32_t>(raw_s);
      if (s <= 7) {
        out_d[j][c] = s;
      } else if (s <= 14) {
        out_d[j][c] = s - 15;
      } else {
        std::uint32_t z = 0u;
        if (!br.read_zeros(12u, z)) {
          return false;
        }
        const int w = static_cast<int>(z) + 4;
        std::uint32_t extra = 0u;
        if (!br.read_bits(w, extra)) {
          return false;
        }
        const std::int32_t u = static_cast<std::int32_t>(extra) + (1 << w) - 1;
        out_d[j][c] = ((u & 1) != 0) ? (-(u >> 1) - 1) : (u >> 1);
      }
    }
  }
  return true;
}

std::array<MotionVector, 4> predict_mv_g(std::size_t n,
                                         const std::array<MotionVector, 4>& d,
                                         bool top_edge,
                                         bool left_edge,
                                         const std::array<MotionVector, 4>& l,
                                         const std::array<MotionVector, 4>& t,
                                         const std::array<MotionVector, 4>& tl) noexcept {
  std::array<MotionVector, 4> out{};
  for (std::size_t c = 0; c < 2u; ++c) {
    const std::int32_t l0 = l[0][c];
    const std::int32_t l1 = l[1][c];
    const std::int32_t l3 = l[3][c];
    const std::int32_t t0 = t[0][c];
    const std::int32_t t2 = t[2][c];
    const std::int32_t t3 = t[3][c];
    const std::int32_t tl3 = tl[3][c];
    if (n == 1u) {
      std::int32_t p = 0;
      if (top_edge && left_edge) {
        p = 0;
      } else if (top_edge) {
        p = median3(l0, l1, l3);
      } else if (left_edge) {
        p = median3(t0, t2, t3);
      } else {
        p = median3(tl3, t2, l1);
      }
      const std::int32_t v = wrapping_add_i32(d[0][c], p);
      for (std::size_t j = 0; j < 4u; ++j) {
        out[j][c] = v;
      }
      continue;
    }

    std::int32_t c0 = 0;
    std::int32_t c1 = 0;
    std::int32_t c2 = 0;
    if (!top_edge && !left_edge) {
      c0 = wrapping_add_i32(d[0][c], median3(t2, tl3, l1));
      c1 = wrapping_add_i32(d[1][c], median3(t2, t3, c0));
      c2 = wrapping_add_i32(d[2][c], median3(l1, l3, c0));
    } else if (!top_edge && left_edge) {
      c0 = wrapping_add_i32(d[0][c], median3(t0, t2, t3));
      c1 = wrapping_add_i32(d[1][c], median3(t2, t3, c0));
      c2 = wrapping_add_i32(d[2][c], median3(t2, c0, c1));
    } else if (top_edge && !left_edge) {
      c0 = wrapping_add_i32(d[0][c], median3(l0, l1, l3));
      c2 = wrapping_add_i32(d[2][c], median3(l1, l3, c0));
      c1 = wrapping_add_i32(d[1][c], median3(l1, c0, c2));
    } else {
      c0 = d[0][c];
      c1 = wrapping_add_i32(d[1][c], d[0][c]);
      c2 = wrapping_add_i32(d[2][c], d[0][c]);
    }
    const std::int32_t c3 = wrapping_add_i32(d[3][c], median3(c0, c1, c2));
    out[0][c] = c0;
    out[1][c] = c1;
    out[2][c] = c2;
    out[3][c] = c3;
  }
  return out;
}

inline std::int64_t quadrant_y(std::size_t mby, std::size_t j) noexcept {
  return static_cast<std::int64_t>(32u * mby + 16u * (j >> 1u));
}

inline std::int32_t adjust_hidden_vy(std::int32_t vy, std::int64_t y, std::int64_t h16) noexcept {
  if (y < h16) {
    return vy;
  }
  const std::int64_t iy = static_cast<std::int64_t>(vy >> 1);
  const std::int32_t fy = vy & 1;
  const std::int64_t lim = h16 - 16 - 3 * static_cast<std::int64_t>(fy) - y;
  if (iy > lim) {
    return static_cast<std::int32_t>(2 * lim) + fy;
  }
  return vy;
}

inline std::int32_t smooth_weight(std::size_t i, std::int32_t d) noexcept {
  switch (i) {
    case 0u:
      return (d * 26624) >> 16;
    case 1u:
      return (d * 18432) >> 16;
    case 2u:
      return (d * 12288) >> 16;
    case 3u:
      return (d * 7168) >> 16;
    case 4u:
      return d >> 4;
    case 5u:
      return d >> 5;
    case 6u:
      return d >> 7;
    default:
      return 0;
  }
}

void smooth_plane(PlaneBuf& plane, const PlaneBlockGrid& blocks, std::int32_t thr) noexcept {
  const std::size_t bh = (std::min)(blocks.bh, plane.h / 8u);
  for (std::size_t by = 0; by < bh; ++by) {
    for (std::size_t bx = 0; bx < blocks.bw; ++bx) {
      const BlockFilterInfo& me = blocks.get(bx, by);
      if (!(me.intra && me.s == 3u)) {
        continue;
      }
      const std::uint16_t c_word = static_cast<std::uint16_t>(me.word());
      auto nb = [&](std::int64_t dx, std::int64_t dy, std::int32_t fallback) noexcept -> std::int32_t {
        const std::int64_t x = static_cast<std::int64_t>(bx) + dx;
        const std::int64_t y = static_cast<std::int64_t>(by) + dy;
        if (x < 0 || y < 0 || x >= static_cast<std::int64_t>(blocks.bw) || y >= static_cast<std::int64_t>(blocks.bh)) {
          return fallback;
        }
        const BlockFilterInfo& other = blocks.get(static_cast<std::size_t>(x), static_cast<std::size_t>(y));
        const std::int16_t diff16 = static_cast<std::int16_t>(static_cast<std::uint16_t>(other.word()) - c_word);
        const std::int32_t abs_diff = std::abs(static_cast<std::int32_t>(diff16));
        return (abs_diff < thr) ? other.dc : fallback;
      };

      std::array<std::array<std::int32_t, 3>, 3> g{};
      g[1][1] = me.dc;
      g[1][0] = nb(-1, 0, g[1][1]);
      g[1][2] = nb(1, 0, g[1][1]);
      g[0][1] = nb(0, -1, g[1][1]);
      g[2][1] = nb(0, 1, g[1][1]);
      g[0][0] = nb(-1, -1, g[1][0]);
      g[2][0] = nb(-1, 1, g[1][0]);
      g[0][2] = nb(1, -1, g[1][2]);
      g[2][2] = nb(1, 1, g[1][2]);

      std::array<std::array<std::int32_t, 8>, 3> h{};
      for (std::size_t r = 0; r < 3u; ++r) {
        for (std::size_t i = 0; i < 8u; ++i) {
          h[r][i] = g[r][1] + 4 + smooth_weight(i, g[r][0] - g[r][1]) + smooth_weight(7u - i, g[r][2] - g[r][1]);
        }
      }
      for (std::size_t j = 0; j < 8u; ++j) {
        const std::size_t row_off = plane.idx(static_cast<std::int64_t>(8u * bx),
                                              static_cast<std::int64_t>(8u * by + j));
        for (std::size_t i = 0; i < 8u; ++i) {
          const std::int32_t v = h[1][i] + smooth_weight(j, h[0][i] - h[1][i]) + smooth_weight(7u - j, h[2][i] - h[1][i]);
          plane.data[row_off + i] = clip8(v >> 3);
        }
      }
    }
  }
}

inline bool compute_edge_strength(const BlockFilterInfo& a,
                                  const BlockFilterInfo& b,
                                  std::uint8_t& sa,
                                  std::uint8_t& sb) noexcept {
  sa = a.strength();
  sb = b.strength();
  if (!a.intra && !b.intra) {
    const std::int64_t dx = std::abs(static_cast<std::int64_t>(a.mv[0]) - static_cast<std::int64_t>(b.mv[0]));
    const std::int64_t dy = std::abs(static_cast<std::int64_t>(a.mv[1]) - static_cast<std::int64_t>(b.mv[1]));
    if (dx >= 2 || dy >= 2) {
      sa |= 2u;
      sb |= 2u;
    }
  }
  return !(sa == sb && (sa == 0u || sa == 3u));
}

inline std::array<std::uint8_t, 4> filter_edge_4(std::array<std::uint8_t, 4> px,
                                                 std::uint8_t sa,
                                                 std::uint8_t sb) noexcept {
  const std::int32_t p1 = static_cast<std::int32_t>(px[0]);
  const std::int32_t p0 = static_cast<std::int32_t>(px[1]);
  const std::int32_t q0 = static_cast<std::int32_t>(px[2]);
  const std::int32_t q1 = static_cast<std::int32_t>(px[3]);
  const std::int32_t d = q0 - p0;
  const std::int32_t a = (d + 2) >> 2;
  const std::int32_t b = (d + 4) >> 3;
  std::array<std::uint8_t, 4> out = px;
  if (sa >= 1u) {
    out[1] = clip8(p0 + a);
  }
  if (sa >= 2u) {
    out[0] = clip8(p1 + b);
  }
  if (sb >= 1u) {
    out[2] = clip8(q0 - a);
  }
  if (sb >= 2u) {
    out[3] = clip8(q1 - b);
  }
  return out;
}

void filter_frame_g(VideoFrameBuf& frame,
                    const std::vector<PlaneBlockGrid>& blocks,
                    std::uint32_t visible_height,
                    std::uint32_t frame_flags,
                    const std::vector<std::uint8_t>* row_flags,
                    const std::vector<std::uint8_t>* col_flags) noexcept {
  const std::int32_t thr = static_cast<std::int32_t>((frame_flags & 0xFFu) * 8u);
  const std::size_t h16 = static_cast<std::size_t>(ceil_to_u32(visible_height, 16u));

  auto get_flag = [](const std::vector<std::uint8_t>* list, std::size_t idx) noexcept -> bool {
    return list != nullptr && idx < list->size() && (*list)[idx] != 0u;
  };

  for (std::size_t pi = 0; pi < frame.planes.size(); ++pi) {
    PlaneBuf& plane = frame.planes[pi];
    const PlaneBlockGrid& pb = blocks[pi];
    const bool chroma = is_chroma_plane(pi);
    const bool do_smooth = (pi != 3u) || ((frame_flags & 0x80000u) == 0u);
    const bool do_vertical = (pi != 3u) && ((frame_flags & 0x4000u) == 0u);
    const bool do_horizontal = (pi != 3u) && ((frame_flags & 0x8000u) == 0u);
    const std::size_t bh = (std::min)(pb.bh, plane.h / 8u);

    if (do_smooth) {
      smooth_plane(plane, pb, thr);
    }

    if (do_vertical) {
      for (std::size_t by = 0; by < bh; ++by) {
        for (std::size_t bx = 1u; bx < pb.bw; ++bx) {
          const std::size_t flag_idx = chroma ? (2u * bx - 1u) : (bx - 1u);
          if (get_flag(col_flags, flag_idx)) {
            continue;
          }
          std::uint8_t sa = 0u;
          std::uint8_t sb = 0u;
          if (!compute_edge_strength(pb.get(bx - 1u, by), pb.get(bx, by), sa, sb)) {
            continue;
          }
          for (std::size_t y = 8u * by; y < 8u * by + 8u; ++y) {
            const std::size_t i = plane.idx(static_cast<std::int64_t>(8u * bx) - 2,
                                            static_cast<std::int64_t>(y));
            const auto out = filter_edge_4(
                {plane.data[i], plane.data[i + 1u], plane.data[i + 2u], plane.data[i + 3u]}, sa, sb);
            plane.data[i] = out[0];
            plane.data[i + 1u] = out[1];
            plane.data[i + 2u] = out[2];
            plane.data[i + 3u] = out[3];
          }
        }
      }
    }

    if (do_horizontal && bh >= 2u) {
      const std::size_t row_limit = chroma ? (h16 / 2u) : h16;
      const std::size_t s = plane.stride;
      for (std::size_t by = 1u; by < bh; ++by) {
        if (8u * by >= row_limit) {
          continue;
        }
        const std::size_t flag_idx = chroma ? (2u * by - 1u) : (by - 1u);
        if (get_flag(row_flags, flag_idx)) {
          continue;
        }
        for (std::size_t bx = 0; bx < pb.bw; ++bx) {
          std::uint8_t sa = 0u;
          std::uint8_t sb = 0u;
          if (!compute_edge_strength(pb.get(bx, by - 1u), pb.get(bx, by), sa, sb)) {
            continue;
          }
          for (std::size_t x = 8u * bx; x < 8u * bx + 8u; ++x) {
            const std::size_t i = plane.idx(static_cast<std::int64_t>(x),
                                            static_cast<std::int64_t>(8u * by) - 2);
            const auto out = filter_edge_4(
                {plane.data[i], plane.data[i + s], plane.data[i + 2u * s], plane.data[i + 3u * s]}, sa, sb);
            plane.data[i] = out[0];
            plane.data[i + s] = out[1];
            plane.data[i + 2u * s] = out[2];
            plane.data[i + 3u * s] = out[3];
          }
        }
      }
    }
  }
}

}

struct Bink2VideoDecoder::Impl {
  char revision{'g'};
  std::uint32_t width{0};
  std::uint32_t height{0};
  std::uint32_t aligned_w{0};
  std::uint32_t aligned_h{0};
  std::uint32_t video_flags{0};
  bool has_alpha{false};
  bool has_reference{false};
  std::uint32_t last_frame_flags{0};
  bool last_slices_in_sync{false};

  VideoFrameBuf reference;
  VideoFrameBuf cur;
  std::vector<PlaneBlockGrid> blocks;
  std::vector<MbStateG> row_cur;
  std::vector<MbStateG> row_prev;

  Impl(char rev, std::uint32_t w, std::uint32_t h, std::uint32_t flags)
      : revision(rev),
        width(w),
        height(h),
        aligned_w(ceil_to_u32(w, 32u)),
        aligned_h(ceil_to_u32(h, 32u)),
        video_flags(flags),
        has_alpha((flags & kBink2FlagAlpha) != 0u) {
    if (rev < 'g' || rev > 'z') {
      throw std::invalid_argument("unsupported Bink 2 integer video revision");
    }
    if (w == 0u || w > kMaxWidth || h == 0u || h > kMaxHeight) {
      throw std::invalid_argument("invalid Bink 2 video dimensions");
    }
    reference.allocate(aligned_w, aligned_h, has_alpha);
    cur.allocate(aligned_w, aligned_h, has_alpha);
    blocks.resize(cur.planes.size());
    for (std::size_t p = 0; p < cur.planes.size(); ++p) {
      blocks[p].allocate(cur.planes[p].w / 8u, cur.planes[p].h / 8u);
    }
    const std::size_t mb_w = aligned_w / 32u;
    row_cur.resize(mb_w);
    row_prev.resize(mb_w);
  }

  void mc_quadrant(std::size_t mbx,
                   std::size_t mby,
                   std::size_t j,
                   MotionVector v,
                   std::size_t nplanes,
                   std::int64_t h16) noexcept {
    v[1] = adjust_hidden_vy(v[1], quadrant_y(mby, j), h16);
    for (std::size_t p = 0; p < nplanes; ++p) {
      PlaneBuf& dst = cur.planes[p];
      const PlaneBuf& src = reference.planes[p];
      const bool chroma = is_chroma_plane(p);
      const std::size_t bs = chroma ? 8u : 16u;
      const std::size_t x = chroma ? (16u * mbx + 8u * (j & 1u)) : (32u * mbx + 16u * (j & 1u));
      const std::size_t y = chroma ? (16u * mby + 8u * (j >> 1u)) : (32u * mby + 16u * (j >> 1u));
      bool ok = false;
      if (chroma) {
        const std::int64_t sx = static_cast<std::int64_t>(x) + static_cast<std::int64_t>(v[0] >> 2);
        const std::int64_t sy = static_cast<std::int64_t>(y) + static_cast<std::int64_t>(v[1] >> 2);
        ok = mc_chroma(dst, x, y, src, sx, sy, v[0] & 3, v[1] & 3);
      } else {
        const std::int64_t sx = static_cast<std::int64_t>(x) + static_cast<std::int64_t>(v[0] >> 1);
        const std::int64_t sy = static_cast<std::int64_t>(y) + static_cast<std::int64_t>(v[1] >> 1);
        ok = mc_luma(dst, x, y, src, sx, sy, v[0] & 1, v[1] & 1);
      }
      if (!ok) {
        (void)copy_block(dst, x, y, src, static_cast<std::int64_t>(x), static_cast<std::int64_t>(y), bs);
      }
    }
  }

  void skip_mb(std::size_t mbx, std::size_t mby, std::size_t nplanes, std::int64_t h16) noexcept {
    for (std::size_t p = 0; p < nplanes; ++p) {
      const std::size_t n = is_chroma_plane(p) ? 16u : 32u;
      (void)copy_block(cur.planes[p],
                       n * mbx,
                       n * mby,
                       reference.planes[p],
                       static_cast<std::int64_t>(n * mbx),
                       static_cast<std::int64_t>(n * mby),
                       n);
    }
    for (std::size_t j = 0; j < 4u; ++j) {
      if (quadrant_y(mby, j) >= h16) {
        mc_quadrant(mbx, mby, j, MotionVector{0, 0}, nplanes, h16);
      }
    }
  }

  void mc_mb(std::size_t mbx,
             std::size_t mby,
             const std::array<MotionVector, 4>& mv,
             std::size_t nplanes,
             std::int64_t h16) noexcept {
    for (std::size_t j = 0; j < 4u; ++j) {
      mc_quadrant(mbx, mby, j, mv[j], nplanes, h16);
    }
  }

  bool decode_plane(BitReader& br,
                    std::size_t p,
                    bool intra,
                    std::int32_t q,
                    std::uint32_t frame_flags,
                    std::uint32_t& cbp_run,
                    const DcNeighboursI32& nb,
                    std::size_t mbx,
                    std::size_t mby,
                    std::array<std::int32_t, 16>& dc,
                    std::array<std::uint8_t, 16>& out_strength) noexcept {
    const bool chroma = is_chroma_plane(p);
    std::uint32_t cbp = 0u;
    if (chroma) {
      if (!read_chroma_cbp_g(br, cbp_run, cbp)) {
        return false;
      }
    } else {
      if (!read_luma_cbp_g(br, cbp_run, frame_flags, cbp)) {
        return false;
      }
    }
    cbp_run = cbp;

    const std::size_t n = chroma ? 4u : 16u;
    std::array<std::int32_t, 16> residuals{};
    if (!read_dc_residuals_g(br, n, q, residuals)) {
      return false;
    }

    const std::int32_t lo = intra ? 0 : (((frame_flags & 0x40000u) != 0u) ? -2047 : -1023);
    const std::int32_t hi = intra ? 2047 : (((frame_flags & 0x40000u) != 0u) ? 2047 : 1023);
    predict_dc_i32(n, residuals, nb, intra, lo, hi, dc);

    const auto& qm = !intra ? kQmGInter : (chroma ? kQmGChromaIntra : kQmGLumaIntra);
    out_strength.fill(3u);

    PlaneBuf& plane = cur.planes[p];
    const std::size_t groups = n / 4u;
    for (std::size_t g = 0; g < groups; ++g) {
      std::array<std::array<std::int16_t, 64>, 4> coef{};
      std::array<std::uint32_t, 4> counts{};
      if (!read_ac_group_g(br, cbp >> (4u * g), q, qm, coef, counts)) {
        return false;
      }
      for (std::size_t b = 0; b < 4u; ++b) {
        const std::size_t k = 4u * g + b;
        out_strength[k] = compute_intra_strength((cbp & (std::uint32_t{1} << k)) != 0u, counts[b]);
        coef[b][0] = static_cast<std::int16_t>(dc[k] * 8 + 32);
        idct_int(coef[b]);
        const auto [x, y] = block_origin(p, k, mbx, mby);
        write_int_block(plane, x, y, coef[b], !intra);
      }
    }
    return true;
  }

  bool decode_mb(BitReader& br,
                 bool keyframe,
                 std::uint32_t frame_flags,
                 std::int64_t h16,
                 RowStateG& rs,
                 std::size_t mbx,
                 std::size_t mby,
                 bool top_edge) noexcept {
    const bool left_edge = (mbx == 0u);
    std::uint8_t ty = kMbIntra;
    if (!keyframe) {
      if (!read_mb_type_g(br, rs.lru, ty)) {
        return false;
      }
    }
    row_cur[mbx].ty = ty;
    const std::size_t nplanes = has_alpha ? 4u : 3u;
    if (ty == kMbIntra) {
      refresh_neighbours_g(cur, row_cur, row_prev, mbx, mby, top_edge, nplanes);
    }

    const MbStateG zero{};
    const MbStateG& l = left_edge ? zero : row_cur[mbx - 1u];
    const MbStateG& t = top_edge ? zero : row_prev[mbx];
    const MbStateG& tl = (top_edge || left_edge) ? zero : row_prev[mbx - 1u];

    const std::int32_t pq_intra = pred_q_g(top_edge, left_edge, l.intra_q, t.intra_q, tl.intra_q);
    const std::int32_t pq_inter = pred_q_g(top_edge, left_edge, l.inter_q, t.inter_q, tl.inter_q);
    MbStateG me = row_cur[mbx];

    auto record_plane_blocks = [&](std::size_t p, auto&& make_info) noexcept {
      PlaneBlockGrid& pb = blocks[p];
      const bool chroma = is_chroma_plane(p);
      const std::size_t n = chroma ? 4u : 16u;
      for (std::size_t k = 0; k < n; ++k) {
        const auto [x, y] = block_origin(p, k, mbx, mby);
        const std::size_t z = kZOrder[k];
        const std::size_t quadrant = chroma ? k : (((z >> 2u) / 2u) * 2u + ((z & 3u) / 2u));
        pb.set(x / 8u, y / 8u, make_info(k, quadrant));
      }
    };

    if (ty == kMbIntra) {
      const std::array<MotionVector, 4> zero_deltas{};
      me.mv = predict_mv_g(4u, zero_deltas, top_edge, left_edge, l.mv, t.mv, tl.mv);
      me.inter_q = pq_inter;
      std::int32_t dq = 0;
      if (!read_dq_g(br, dq)) {
        return false;
      }
      me.intra_q = pq_intra + dq;
      if (me.intra_q < 0 || me.intra_q > kMaxVideoQ) {
        return false;
      }
      for (std::size_t p = 0; p < nplanes; ++p) {
        DcNeighboursI32 nb{};
        nb.has_left = !left_edge;
        nb.has_top = !top_edge;
        nb.has_top_left = !top_edge && !left_edge;
        if (nb.has_left) {
          nb.left = l.dc[p];
        }
        if (nb.has_top) {
          nb.top = t.dc[p];
        }
        if (nb.has_top_left) {
          nb.top_left = tl.dc[p];
        }
        std::array<std::uint8_t, 16> strength{};
        if (!decode_plane(br, p, true, me.intra_q, frame_flags, rs.cbp[p][0], nb, mbx, mby, me.dc[p], strength)) {
          return false;
        }
        record_plane_blocks(p, [&](std::size_t k, std::size_t) noexcept {
          return BlockFilterInfo{true, strength[k], me.dc[p][k], MotionVector{0, 0}};
        });
      }
    } else if (ty == kMbSkip) {
      if (!has_reference) {
        return false;
      }
      me.intra_q = pq_intra;
      me.inter_q = pq_inter;
      skip_mb(mbx, mby, nplanes, h16);
      for (std::size_t p = 0; p < nplanes; ++p) {
        record_plane_blocks(p, [](std::size_t, std::size_t) noexcept {
          return BlockFilterInfo{};
        });
      }
    } else {
      if (!has_reference) {
        return false;
      }
      me.intra_q = pq_intra;
      std::size_t mv_n = 0u;
      std::array<MotionVector, 4> deltas{};
      if (!read_mv_deltas_g(br, mv_n, deltas)) {
        return false;
      }
      me.mv = predict_mv_g(mv_n, deltas, top_edge, left_edge, l.mv, t.mv, tl.mv);
      if (ty == kMbResidue) {
        std::int32_t dq = 0;
        if (!read_dq_g(br, dq)) {
          return false;
        }
        me.inter_q = pq_inter + dq;
      } else {
        me.inter_q = pq_inter;
      }
      if (me.inter_q < 0 || me.inter_q > kMaxVideoQ) {
        return false;
      }
      mc_mb(mbx, mby, me.mv, nplanes, h16);
      for (std::size_t p = 0; p < nplanes; ++p) {
        record_plane_blocks(p, [&](std::size_t, std::size_t quadrant) noexcept {
          return BlockFilterInfo{false, 0u, 0, me.mv[quadrant]};
        });
      }
      if (ty == kMbResidue) {
        const DcNeighboursI32 no_nb{};
        const std::int32_t q = me.inter_q;
        std::array<std::uint8_t, 16> unused_strength{};
        if (!decode_plane(br, 0u, false, q, frame_flags, rs.cbp[0][1], no_nb, mbx, mby, me.dc[0], unused_strength)) {
          return false;
        }
        std::uint32_t has_chroma = 0u;
        if (!br.read_bit(has_chroma)) {
          return false;
        }
        if (has_chroma != 0u) {
          for (std::size_t p = 1u; p < 3u; ++p) {
            if (!decode_plane(br, p, false, q, frame_flags, rs.cbp[p][1], no_nb, mbx, mby, me.dc[p], unused_strength)) {
              return false;
            }
          }
        } else {
          rs.cbp[1][1] = 0u;
          rs.cbp[2][1] = 0u;
        }
        if (has_alpha) {
          if (!decode_plane(br, 3u, false, q, frame_flags, rs.cbp[3][1], no_nb, mbx, mby, me.dc[3], unused_strength)) {
            return false;
          }
        }
      }
    }

    row_cur[mbx] = me;
    return true;
  }

  bool decode_slice(BitReader& br,
                    bool keyframe,
                    std::uint32_t frame_flags,
                    std::int64_t h16,
                    std::size_t r0,
                    std::size_t r1) noexcept {
    const std::size_t mb_w = aligned_w / 32u;
    for (auto& mb : row_prev) {
      mb.intra_q = 0;
      mb.inter_q = 0;
      mb.mv = {};
    }
    for (std::size_t mby = r0; mby < r1; ++mby) {
      for (auto& mb : row_cur) {
        mb.intra_q = 0;
        mb.inter_q = 0;
        mb.mv = {};
      }
      RowStateG rs{};
      for (std::size_t mbx = 0; mbx < mb_w; ++mbx) {
        if (!decode_mb(br, keyframe, frame_flags, h16, rs, mbx, mby, mby == r0)) {
          return false;
        }
      }
      std::swap(row_cur, row_prev);
    }
    return true;
  }

  bool decode_frame(std::span<const std::uint8_t> packet, bool keyframe, Bink2VideoFrame& out_frame) {
    out_frame = Bink2VideoFrame{};
    if (!keyframe && !has_reference) {
      return false;
    }
    if (packet.size() < 4u) {
      return false;
    }

    const std::uint32_t frame_flags = read_u32_le_u8(packet, 0u);
    const auto bounds = compute_slice_boundaries(revision, height, video_flags);
    const std::size_t slice_count = bounds.size();
    if (packet.size() < 4u * slice_count) {
      return false;
    }

    std::vector<std::size_t> slice_end;
    slice_end.reserve(slice_count);
    std::size_t prev_end = 4u * slice_count;
    for (std::size_t i = 0; i < slice_count; ++i) {
      const std::size_t end = (i + 1u < slice_count)
                                  ? static_cast<std::size_t>(read_u32_le_u8(packet, 4u + 4u * i))
                                  : packet.size();
      if (end < prev_end || end > packet.size()) {
        return false;
      }
      prev_end = end;
      slice_end.push_back(end);
    }

    std::vector<std::pair<std::size_t, std::size_t>> slice_rows;
    slice_rows.reserve(slice_count);
    std::uint32_t row_start = 0u;
    for (const std::uint32_t b : bounds) {
      if (b < row_start || b > aligned_h) {
        return false;
      }
      slice_rows.emplace_back(static_cast<std::size_t>(row_start / 32u),
                              static_cast<std::size_t>(b / 32u));
      row_start = b;
    }

    BitReader br(packet);
    if (!br.seek_byte(4u * slice_count)) {
      return false;
    }

    std::vector<std::uint8_t> row_flags;
    std::vector<std::uint8_t> col_flags;
    bool has_row_flags = false;
    bool has_col_flags = false;
    if ((frame_flags & 0x10000u) != 0u) {
      if ((frame_flags & 0x8000u) == 0u) {
        const std::size_t row_count = static_cast<std::size_t>(ceil_to_u32(height, 16u) / 8u) - 1u;
        if (!read_edge_flags(br, row_count, row_flags)) {
          return false;
        }
        has_row_flags = true;
      }
      if ((frame_flags & 0x4000u) == 0u) {
        const std::size_t col_count = static_cast<std::size_t>(ceil_to_u32(width, 32u) / 8u) - 1u;
        if (!read_edge_flags(br, col_count, col_flags)) {
          return false;
        }
        has_col_flags = true;
      }
    }

    for (auto& pb : blocks) {
      pb.reset();
    }

    const std::int64_t h16 = static_cast<std::int64_t>(ceil_to_u32(height, 16u));
    bool all_in_sync = true;
    for (std::size_t i = 0; i < slice_count; ++i) {
      BitReader slice_br(packet.subspan(0u, slice_end[i]));
      if (i == 0u) {
        if (!slice_br.skip_bits(br.bit_position())) {
          return false;
        }
      } else {
        if (!slice_br.seek_byte(slice_end[i - 1u])) {
          return false;
        }
      }
      const auto [r0, r1] = slice_rows[i];
      if (!decode_slice(slice_br, keyframe, frame_flags, h16, r0, r1)) {
        return false;
      }
      const std::size_t consumed_bytes = (slice_br.bit_position() + 7u) / 8u;
      if (consumed_bytes > slice_end[i]) {
        return false;
      }
      if ((slice_end[i] - consumed_bytes) > 3u) {
        all_in_sync = false;
      }
      slice_br.align_8();
    }

    filter_frame_g(cur,
                   blocks,
                   height,
                   frame_flags,
                   has_row_flags ? &row_flags : nullptr,
                   has_col_flags ? &col_flags : nullptr);
    cur.extend_edges();

    const std::uint32_t cw = (width + 1u) / 2u;
    const std::uint32_t ch = (height + 1u) / 2u;
    out_frame.width = width;
    out_frame.height = height;
    out_frame.chroma_width = cw;
    out_frame.chroma_height = ch;
    out_frame.keyframe = keyframe;
    cur.planes[0].crop_into(width, height, out_frame.y);
    cur.planes[1].crop_into(cw, ch, out_frame.cr);
    cur.planes[2].crop_into(cw, ch, out_frame.cb);
    if (has_alpha) {
      cur.planes[3].crop_into(width, height, out_frame.alpha);
    }

    std::swap(reference, cur);
    has_reference = true;
    last_frame_flags = frame_flags;
    last_slices_in_sync = all_in_sync;
    return true;
  }
};

Bink2VideoDecoder::Bink2VideoDecoder(char revision,
                                     std::uint32_t width,
                                     std::uint32_t height,
                                     std::uint32_t video_flags)
    : impl_(std::make_unique<Impl>(revision, width, height, video_flags)) {}

Bink2VideoDecoder::Bink2VideoDecoder(const Bink2Info& info)
    : Bink2VideoDecoder(info.revision(), info.width, info.height, info.flags) {}

Bink2VideoDecoder::~Bink2VideoDecoder() = default;
Bink2VideoDecoder::Bink2VideoDecoder(Bink2VideoDecoder&&) noexcept = default;
Bink2VideoDecoder& Bink2VideoDecoder::operator=(Bink2VideoDecoder&&) noexcept = default;

char Bink2VideoDecoder::revision() const noexcept { return impl_->revision; }
std::uint32_t Bink2VideoDecoder::width() const noexcept { return impl_->width; }
std::uint32_t Bink2VideoDecoder::height() const noexcept { return impl_->height; }
std::uint32_t Bink2VideoDecoder::aligned_width() const noexcept { return impl_->aligned_w; }
std::uint32_t Bink2VideoDecoder::aligned_height() const noexcept { return impl_->aligned_h; }
std::uint32_t Bink2VideoDecoder::video_flags() const noexcept { return impl_->video_flags; }
bool Bink2VideoDecoder::has_alpha() const noexcept { return impl_->has_alpha; }
bool Bink2VideoDecoder::has_reference() const noexcept { return impl_->has_reference; }
std::uint32_t Bink2VideoDecoder::last_frame_flags() const noexcept { return impl_->last_frame_flags; }
bool Bink2VideoDecoder::last_slices_in_sync() const noexcept { return impl_->last_slices_in_sync; }

void Bink2VideoDecoder::reset() noexcept {
  impl_->has_reference = false;
  impl_->last_frame_flags = 0u;
  impl_->last_slices_in_sync = false;
}

bool Bink2VideoDecoder::decode_frame(std::span<const std::uint8_t> video_packet,
                                     bool keyframe,
                                     Bink2VideoFrame& out_frame) {
  return impl_->decode_frame(video_packet, keyframe, out_frame);
}

bool Bink2VideoDecoder::decode_frame(std::span<const std::byte> video_packet,
                                     bool keyframe,
                                     Bink2VideoFrame& out_frame) {
  const auto bytes = std::span<const std::uint8_t>(
      reinterpret_cast<const std::uint8_t*>(video_packet.data()), video_packet.size());
  return impl_->decode_frame(bytes, keyframe, out_frame);
}

void convert_bink2_frame_to_rgba8(const Bink2VideoFrame& frame, std::span<std::uint8_t> out_rgba) {
  const std::size_t w = frame.width;
  const std::size_t h = frame.height;
  const std::size_t cw = frame.chroma_width;
  const std::size_t ch = frame.chroma_height;
  if (w == 0u || h == 0u || cw == 0u || ch == 0u) {
    throw std::invalid_argument("Bink2VideoFrame dimensions must be non-zero");
  }
  const std::size_t pixel_count = w * h;
  const std::size_t chroma_count = cw * ch;
  if (frame.y.size() < pixel_count || frame.cb.size() < chroma_count || frame.cr.size() < chroma_count) {
    throw std::invalid_argument("Bink2VideoFrame plane buffers are smaller than dimensions");
  }
  const bool has_alpha = !frame.alpha.empty();
  if (has_alpha && frame.alpha.size() < pixel_count) {
    throw std::invalid_argument("Bink2VideoFrame alpha plane is smaller than dimensions");
  }
  if (out_rgba.size() < pixel_count * 4u) {
    throw std::invalid_argument("RGBA8 output buffer is smaller than width * height * 4");
  }

  for (std::size_t y = 0; y < h; ++y) {
    std::size_t cy0 = 0u;
    std::size_t cy1 = 0u;
    std::int32_t wy0 = 4;
    std::int32_t wy1 = 0;
    if (y > 0u) {
      const std::size_t num_y = 2u * y - 1u;
      cy0 = (std::min)(num_y >> 2u, ch - 1u);
      cy1 = (std::min)(cy0 + 1u, ch - 1u);
      wy1 = static_cast<std::int32_t>(num_y & 3u);
      wy0 = 4 - wy1;
    }

    const std::size_t y_row = y * w;
    const std::size_t c_row0 = cy0 * cw;
    const std::size_t c_row1 = cy1 * cw;
    std::uint8_t* dst = out_rgba.data() + y_row * 4u;

    for (std::size_t x = 0; x < w; ++x) {
      std::size_t cx0 = 0u;
      std::size_t cx1 = 0u;
      std::int32_t wx0 = 4;
      std::int32_t wx1 = 0;
      if (x > 0u) {
        const std::size_t num_x = 2u * x - 1u;
        cx0 = (std::min)(num_x >> 2u, cw - 1u);
        cx1 = (std::min)(cx0 + 1u, cw - 1u);
        wx1 = static_cast<std::int32_t>(num_x & 3u);
        wx0 = 4 - wx1;
      }

      const std::int32_t cb16 =
          wy0 * (wx0 * static_cast<std::int32_t>(frame.cb[c_row0 + cx0]) +
                 wx1 * static_cast<std::int32_t>(frame.cb[c_row0 + cx1])) +
          wy1 * (wx0 * static_cast<std::int32_t>(frame.cb[c_row1 + cx0]) +
                 wx1 * static_cast<std::int32_t>(frame.cb[c_row1 + cx1]));
      const std::int32_t cr16 =
          wy0 * (wx0 * static_cast<std::int32_t>(frame.cr[c_row0 + cx0]) +
                 wx1 * static_cast<std::int32_t>(frame.cr[c_row0 + cx1])) +
          wy1 * (wx0 * static_cast<std::int32_t>(frame.cr[c_row1 + cx0]) +
                 wx1 * static_cast<std::int32_t>(frame.cr[c_row1 + cx1]));

      const std::int32_t y_val = static_cast<std::int32_t>(frame.y[y_row + x]);
      const std::int32_t cb_off = cb16 - 2048;
      const std::int32_t cr_off = cr16 - 2048;

      const std::int32_t r = y_val + ((91881 * cr_off + 524288) >> 20);
      const std::int32_t g = y_val - ((22554 * cb_off + 46802 * cr_off + 524288) >> 20);
      const std::int32_t b = y_val + ((116130 * cb_off + 524288) >> 20);

      dst[0] = clip8(r);
      dst[1] = clip8(g);
      dst[2] = clip8(b);
      dst[3] = has_alpha ? frame.alpha[y_row + x] : 255u;
      dst += 4u;
    }
  }
}

void convert_bink2_frame_to_rgba8(const Bink2VideoFrame& frame, std::vector<std::uint8_t>& out_rgba) {
  out_rgba.resize(static_cast<std::size_t>(frame.width) * static_cast<std::size_t>(frame.height) * 4u);
  convert_bink2_frame_to_rgba8(frame, std::span<std::uint8_t>(out_rgba));
}

}
