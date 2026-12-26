#pragma once

#include "fo4/archive/assets.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// --- audio_ops.hpp ---
namespace fo4::audio {

struct AudioOpError {
  std::string code;
  std::string message;
};

struct UnpackFuzResult {
  bool has_lip{false};
};

struct GenerateLipFileResult {
  std::uint32_t frame_count{0};
};

struct SoundPreview {
  std::vector<std::byte> wav_bytes;
  double seconds{0.0};
  std::uint32_t sample_rate{0};
  std::uint16_t channels{0};
  std::size_t bad_packets{0};
};

bool is_supported_audio_extension(std::string_view extension) noexcept;

std::expected<std::string, std::string> normalize_audio_extension(std::string_view extension);

bool is_pcm_wav_bytes(std::span<const std::byte> bytes) noexcept;
bool is_pcm_wav_file(const std::filesystem::path& path);

void pack_fuz_files(const std::filesystem::path& xwm_path,
                    const std::optional<std::filesystem::path>& lip_path,
                    const std::filesystem::path& output_path);

UnpackFuzResult unpack_fuz_file(const std::filesystem::path& fuz_path,
                                const std::filesystem::path& xwm_output,
                                const std::filesystem::path& lip_output);

std::expected<GenerateLipFileResult, AudioOpError> generate_lip_file(
    const std::filesystem::path& wav_source,
    std::string_view text,
    const std::filesystem::path& target);

std::expected<SoundPreview, std::string> decode_sound_preview_file(
    const std::filesystem::path& path,
    std::uintmax_t max_source_bytes = 8ULL * 1024ULL * 1024ULL,
    std::size_t max_wav_bytes = 12 * 1024 * 1024);

}  // namespace fo4::audio

// --- fuz.hpp ---
namespace fo4::audio {

struct FuzParts {
  std::span<const std::byte> lip;
  std::span<const std::byte> audio;
};

// Invariant: the audio must already be the codec the game reads (XWMA); no conversion happens here.
std::vector<std::byte> pack_fuz(std::span<const std::byte> lip, std::span<const std::byte> audio);

// Invariant: the returned spans point into `fuz`, which must outlive them; a bad container throws parse_error.
FuzParts unpack_fuz(std::span<const std::byte> fuz);

}  // namespace fo4::audio

// --- pitch_shift.hpp ---
namespace fo4::audio {

struct PitchShiftSettings {
  double semitones{0.0};
  std::size_t window{1024};
  std::size_t hop{256};
};

std::vector<float> pitch_shift(std::span<const float> samples, const PitchShiftSettings& settings);

}  // namespace fo4::audio

// --- sound_container.hpp ---
namespace fo4::audio {

inline constexpr std::uint16_t k_wma_v2_format_tag = 0x0161u;

struct XwmaFormat {
  std::uint16_t format_tag{0};
  std::uint16_t channels{0};
  std::uint32_t sample_rate{0};
  std::uint32_t average_bytes_per_second{0};
  std::uint16_t block_align{0};
  std::uint16_t bits_per_sample{0};

  friend bool operator==(const XwmaFormat&, const XwmaFormat&) = default;
};

struct SoundContainer {
  bool fuz{false};
  std::size_t lip_offset{0};
  std::size_t lip_size{0};
  std::size_t riff_offset{0};
  std::size_t riff_size{0};
  XwmaFormat format;
  std::size_t data_offset{0};
  std::size_t data_size{0};
  std::size_t packet_count{0};

  friend bool operator==(const SoundContainer&, const SoundContainer&) = default;
};

SoundContainer parse_sound_container(std::span<const std::byte> bytes);

}  // namespace fo4::audio

// --- sound_pcm.hpp ---
namespace fo4::audio {

enum class SoundContainerKind : std::int32_t { wav = 0, xwma = 1, fuz = 2 };

// Invariant: bits_per_sample is 8 (unsigned samples, as stored) or 16 (little-endian signed); pcm holds whole frames.
struct SoundPcm {
  SoundContainerKind container{SoundContainerKind::wav};
  std::uint32_t sample_rate{0};
  std::uint16_t channels{0};
  std::uint16_t bits_per_sample{0};
  std::size_t bad_packets{0};
  std::vector<std::byte> pcm;
};

struct SoundAsset {
  std::string path;
  SoundPcm pcm;
};

SoundPcm decode_wav(std::span<const std::byte> bytes);
SoundPcm decode_sound(std::span<const std::byte> bytes);
// Requires 8 or 16 bit samples (what decode_sound returns); writes a canonical 44-byte-header PCM WAV.
std::vector<std::byte> encode_wav(const SoundPcm& sound);

struct SoundChunk {
  std::vector<std::byte> wav;
  double start_seconds{0};
  double seconds{0};
  double total_seconds{0};
  bool end_of_stream{false};
  std::uint32_t sample_rate{0};
  std::uint16_t channels{0};
};

// Requires bytes decode_sound accepts; a start below 0 or NaN is 0, the length is clamped to 0..60 seconds and the slice covers whole frames.
SoundChunk decode_sound_chunk(std::span<const std::byte> bytes, double start_seconds, double length_seconds);
std::vector<std::string> sound_path_candidates(std::string_view name);
std::optional<SoundAsset> read_sound(const archive::AssetResolver& assets, std::string_view name);

}  // namespace fo4::audio
