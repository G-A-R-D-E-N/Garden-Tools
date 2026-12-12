#pragma once

#include "fo4/core/error.hpp"
#include "fo4/video/bink2.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <vector>

namespace fo4::video {

class bink2_unavailable_error final : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

[[nodiscard]] bool bink2_runtime_available(const std::filesystem::path& library_path = {});

class Bink2Decoder {
 public:
  struct Impl;

  ~Bink2Decoder();
  Bink2Decoder(Bink2Decoder&&) noexcept;
  Bink2Decoder& operator=(Bink2Decoder&&) noexcept;
  Bink2Decoder(const Bink2Decoder&) = delete;
  Bink2Decoder& operator=(const Bink2Decoder&) = delete;

  [[nodiscard]] static std::unique_ptr<Bink2Decoder> open_file(
      const std::filesystem::path& bk2_path,
      const std::filesystem::path& library_path = {},
      int audio_track_index = 0);

  [[nodiscard]] static std::unique_ptr<Bink2Decoder> open_memory(
      std::span<const std::byte> bytes,
      const std::filesystem::path& library_path = {},
      int audio_track_index = 0);

  [[nodiscard]] static std::unique_ptr<Bink2Decoder> open_file_native(
      const std::filesystem::path& bk2_path,
      int audio_track_index = 0);

  [[nodiscard]] static std::unique_ptr<Bink2Decoder> open_memory_native(
      std::span<const std::byte> bytes,
      int audio_track_index = 0);

  [[nodiscard]] std::uint32_t width() const noexcept;
  [[nodiscard]] std::uint32_t height() const noexcept;
  [[nodiscard]] std::uint32_t frame_count() const noexcept;
  [[nodiscard]] std::uint32_t current_frame() const noexcept;
  [[nodiscard]] std::uint32_t fps_num() const noexcept;
  [[nodiscard]] std::uint32_t fps_den() const noexcept;
  [[nodiscard]] bool has_alpha() const noexcept;
  [[nodiscard]] std::uint32_t audio_track_count() const noexcept;
  [[nodiscard]] int active_audio_track() const noexcept;
  [[nodiscard]] std::uint32_t audio_sample_rate() const noexcept;
  [[nodiscard]] std::uint16_t audio_channels() const noexcept;
  [[nodiscard]] std::uint16_t audio_bits_per_sample() const noexcept;
  [[nodiscard]] std::uint32_t audio_max_packet_size() const noexcept;

  bool decode_next_frame(std::span<std::byte> out_rgba,
                         std::span<std::byte> out_pcm,
                         std::size_t& out_pcm_bytes);

  void seek_frame(std::uint32_t frame_index);

 private:
  explicit Bink2Decoder(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}
