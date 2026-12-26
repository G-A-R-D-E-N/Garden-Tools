#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::audio {

inline constexpr double k_max_studio_seconds = 600.0;
inline constexpr std::uint32_t k_max_studio_sample_rate = 384000;
inline constexpr std::size_t k_max_studio_samples = 64u * 1024u * 1024u;
inline constexpr std::size_t k_max_effect_steps = 32;
inline constexpr std::size_t k_max_effect_params = 5;

// Invariant: samples are interleaved and nominally in [-1, 1]; samples.size() is a multiple of channels.
struct AudioBuffer {
  std::uint32_t sample_rate{0};
  std::uint16_t channels{0};
  std::vector<float> samples;

  std::size_t frames() const { return channels == 0 ? 0 : samples.size() / channels; }
};

// Constraint: WAV, xWMA or FUZ holding at most k_max_studio_seconds; throws otherwise.
AudioBuffer decode_audio_buffer(std::span<const std::byte> bytes);

std::vector<std::byte> encode_audio_buffer(const AudioBuffer& buffer);

enum class EffectKind : std::uint8_t {
  gain,
  highpass,
  lowpass,
  peaking,
  comb,
  distortion,
  bitcrush,
  ring_modulator,
  tremolo,
  chorus,
  echo,
  reverb,
  compressor,
  pitch_shift,
  speed,
  normalize,
};

// Invariant: values follow the parameter order effect_catalog_json lists for this kind.
struct EffectStep {
  EffectKind kind{EffectKind::gain};
  std::array<double, k_max_effect_params> values{};
};

std::string effect_catalog_json();

// Constraint: disabled steps are dropped; unknown types or keys and out-of-range values throw std::invalid_argument.
std::vector<EffectStep> parse_effect_chain(std::string_view json);

void apply_effect_chain(AudioBuffer& buffer, std::span<const EffectStep> chain);

// Constraint: history is mono PCM16LE ending at the newest sample, first_frame its capture position; returns
// block_frames, skipping speed and normalize and delayed by any pitch-shift lookahead.
std::vector<std::byte> monitor_effect_chain(std::span<const std::byte> history, std::uint32_t sample_rate,
                                            std::uint64_t first_frame, std::size_t block_frames,
                                            std::span<const EffectStep> chain);

}  // namespace fo4::audio
