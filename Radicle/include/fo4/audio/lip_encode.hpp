#pragma once

#include "fo4/audio/lip_file.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace fo4::audio {

inline constexpr std::uint32_t k_lip_slot_sil = 40;
inline constexpr std::uint32_t k_lip_default_phoneme_count = 43;
inline constexpr std::uint32_t k_lip_default_flags = 13;
inline constexpr std::int32_t k_lip_default_preroll = -8;
inline constexpr double k_lip_max_generated_seconds = 600.0;

// Invariant: weights.size() == frame_count * slot_count() and modifier_count matches flag 4; a mismatch throws parse_error.
std::vector<std::byte> encode_lip(const LipAnimation& lip);

// Constraint: a text-driven approximation of the shipped lip format, not FaceFX alignment; empty text gives silence for the duration.
LipAnimation generate_lip(std::string_view text, double duration_seconds);

// Requires a RIFF/WAVE image with a fmt chunk and a data chunk; returns the clip length in seconds.
double wav_duration_seconds(std::span<const std::byte> wav);

}  // namespace fo4::audio
