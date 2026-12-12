#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <vector>

namespace fo4::video {

inline constexpr std::uint32_t kBink2FlagAlpha = 0x00100000u;
inline constexpr std::uint16_t kBink2Audio16Bits = 0x4000u;
inline constexpr std::uint16_t kBink2AudioStereo = 0x2000u;
inline constexpr std::uint16_t kBink2AudioUseDct = 0x1000u;

struct Bink2AudioTrack {
  std::uint32_t max_decoded_size{0};
  std::uint16_t sample_rate{0};
  std::uint16_t flags{0};
  std::uint32_t track_id{0};

  [[nodiscard]] constexpr std::uint16_t channels() const noexcept {
    return (flags & kBink2AudioStereo) != 0 ? 2u : 1u;
  }

  [[nodiscard]] constexpr bool uses_dct() const noexcept {
    return (flags & kBink2AudioUseDct) != 0;
  }

  [[nodiscard]] constexpr bool prefers_16bit() const noexcept {
    return (flags & kBink2Audio16Bits) != 0;
  }
};

struct Bink2FrameEntry {
  std::uint32_t offset{0};
  std::uint32_t size{0};
  bool keyframe{false};
};

struct Bink2Info {
  std::array<char, 4> signature{};
  std::uint32_t file_size{0};
  std::uint32_t frame_count{0};
  std::uint32_t max_frame_size{0};
  std::uint32_t width{0};
  std::uint32_t height{0};
  std::uint32_t fps_num{0};
  std::uint32_t fps_den{0};
  std::uint32_t flags{0};
  bool has_alpha{false};
  std::uint32_t data_offset{0};
  std::vector<Bink2AudioTrack> audio_tracks;
  std::vector<Bink2FrameEntry> frames;

  [[nodiscard]] constexpr char revision() const noexcept { return signature[3]; }

  [[nodiscard]] constexpr double fps() const noexcept {
    return fps_den == 0 ? 0.0 : static_cast<double>(fps_num) / static_cast<double>(fps_den);
  }

  [[nodiscard]] constexpr double duration_seconds() const noexcept {
    return (fps_num == 0 || fps_den == 0)
               ? 0.0
               : static_cast<double>(frame_count) * static_cast<double>(fps_den) / static_cast<double>(fps_num);
  }
};

struct Bink2FramePackets {
  std::vector<std::span<const std::byte>> audio_packets;
  std::span<const std::byte> video_packet;
};

[[nodiscard]] Bink2Info parse_bk2_header(std::span<const std::byte> bytes, bool include_frames = true);
[[nodiscard]] Bink2Info read_bk2_file_info(const std::filesystem::path& path, bool include_frames = true);
[[nodiscard]] Bink2FramePackets demux_bk2_frame(std::span<const std::byte> frame_bytes,
                                                std::size_t audio_track_count);

class BitReader {
 public:
  explicit BitReader(std::span<const std::uint8_t> data) noexcept;
  explicit BitReader(std::span<const std::byte> data) noexcept;

  [[nodiscard]] std::size_t bit_position() const noexcept { return bit_pos_; }
  [[nodiscard]] std::size_t total_bits() const noexcept { return total_bits_; }
  [[nodiscard]] std::size_t bits_remaining() const noexcept {
    return bit_pos_ <= total_bits_ ? (total_bits_ - bit_pos_) : 0u;
  }
  [[nodiscard]] bool ok() const noexcept { return !overread_; }

  bool read_bit(std::uint32_t& out) noexcept;
  bool read_bits(int count, std::uint32_t& out) noexcept;
  [[nodiscard]] std::uint32_t peek_bits(int count) const noexcept;
  bool skip_bits(std::size_t count) noexcept;
  bool seek_byte(std::size_t byte_offset) noexcept;
  bool read_ones(std::uint32_t max_count, std::uint32_t& out) noexcept;
  bool read_zeros(std::uint32_t max_count, std::uint32_t& out) noexcept;
  void align_8() noexcept;
  void align_32() noexcept;

 private:
  const std::uint8_t* data_{nullptr};
  std::size_t size_{0};
  std::size_t total_bits_{0};
  std::size_t bit_pos_{0};
  bool overread_{false};
};

class Bink2AudioDecoder {
 public:
  Bink2AudioDecoder(std::uint32_t sample_rate, std::uint16_t channels, bool use_dct);

  [[nodiscard]] std::uint32_t sample_rate() const noexcept { return sample_rate_; }
  [[nodiscard]] std::uint16_t channels() const noexcept { return channels_; }
  [[nodiscard]] bool uses_dct() const noexcept { return use_dct_; }
  [[nodiscard]] std::uint32_t frame_len() const noexcept { return frame_len_; }
  [[nodiscard]] std::uint32_t overlap_len() const noexcept { return overlap_len_; }
  [[nodiscard]] std::uint32_t block_size() const noexcept { return block_size_; }
  [[nodiscard]] std::uint32_t band_count() const noexcept { return num_bands_; }

  [[nodiscard]] bool decode_packet(std::span<const std::uint8_t> packet,
                                   std::vector<std::int16_t>& out_pcm);
  [[nodiscard]] bool decode_packet(std::span<const std::byte> packet,
                                   std::vector<std::int16_t>& out_pcm);

  void reset() noexcept;

 private:
  bool decode_block(BitReader& reader, std::vector<std::int16_t>& out_pcm);
  bool read_float(BitReader& reader, float& out) const noexcept;
  void inverse_dct_iii(std::span<float> coeffs) const;
  void inverse_rdft(std::span<float> coeffs) const;

  std::uint32_t sample_rate_{0};
  std::uint16_t channels_{0};
  std::uint16_t transform_channels_{0};
  bool use_dct_{true};
  std::uint32_t frame_len_{0};
  std::uint32_t overlap_len_{0};
  std::uint32_t block_size_{0};
  std::uint32_t num_bands_{0};
  double root_{1.0};
  bool first_{true};

  std::vector<std::uint32_t> bands_;
  std::vector<float> quant_table_;
  std::vector<std::vector<float>> previous_;
  std::vector<float> coeffs_;
  std::vector<float> quant_;
  std::vector<std::vector<float>> channel_pcm_;
};

struct Bink2VideoFrame {
  std::uint32_t width{0};
  std::uint32_t height{0};
  std::uint32_t chroma_width{0};
  std::uint32_t chroma_height{0};
  bool keyframe{false};
  std::vector<std::uint8_t> y;
  std::vector<std::uint8_t> cb;
  std::vector<std::uint8_t> cr;
  std::vector<std::uint8_t> alpha;

  [[nodiscard]] bool has_alpha() const noexcept { return !alpha.empty(); }
  [[nodiscard]] bool empty() const noexcept { return width == 0u || height == 0u || y.empty(); }
};

void convert_bink2_frame_to_rgba8(const Bink2VideoFrame& frame, std::span<std::uint8_t> out_rgba);
void convert_bink2_frame_to_rgba8(const Bink2VideoFrame& frame, std::vector<std::uint8_t>& out_rgba);

class Bink2VideoDecoder {
 public:
  Bink2VideoDecoder(char revision,
                    std::uint32_t width,
                    std::uint32_t height,
                    std::uint32_t video_flags = 0u);
  explicit Bink2VideoDecoder(const Bink2Info& info);
  ~Bink2VideoDecoder();

  Bink2VideoDecoder(const Bink2VideoDecoder&) = delete;
  Bink2VideoDecoder& operator=(const Bink2VideoDecoder&) = delete;
  Bink2VideoDecoder(Bink2VideoDecoder&&) noexcept;
  Bink2VideoDecoder& operator=(Bink2VideoDecoder&&) noexcept;

  [[nodiscard]] char revision() const noexcept;
  [[nodiscard]] std::uint32_t width() const noexcept;
  [[nodiscard]] std::uint32_t height() const noexcept;
  [[nodiscard]] std::uint32_t aligned_width() const noexcept;
  [[nodiscard]] std::uint32_t aligned_height() const noexcept;
  [[nodiscard]] std::uint32_t video_flags() const noexcept;
  [[nodiscard]] bool has_alpha() const noexcept;
  [[nodiscard]] bool has_reference() const noexcept;
  [[nodiscard]] std::uint32_t last_frame_flags() const noexcept;
  [[nodiscard]] bool last_slices_in_sync() const noexcept;

  [[nodiscard]] bool decode_frame(std::span<const std::uint8_t> video_packet,
                                  bool keyframe,
                                  Bink2VideoFrame& out_frame);
  [[nodiscard]] bool decode_frame(std::span<const std::byte> video_packet,
                                  bool keyframe,
                                  Bink2VideoFrame& out_frame);

  void reset() noexcept;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}
