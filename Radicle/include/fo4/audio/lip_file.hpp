#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// --- english_phonemes.hpp ---
namespace fo4::audio {

namespace phoneme_slot {
inline constexpr std::uint32_t IY = 0, IH = 1, Eh = 2, EY = 3, AE = 4, AA = 5, AW = 6, AY = 7, AH = 8, AO = 9, OY = 10;
inline constexpr std::uint32_t OW = 11, UH = 12, UW = 13, ER = 14, AX = 15, S = 16, SH = 17, Z = 18, ZH = 19, F = 20;
inline constexpr std::uint32_t Th = 21, V = 22, DH = 23, M = 24, N = 25, NG = 26, L = 27, R = 28, W = 29, Y = 30;
inline constexpr std::uint32_t HH = 31, B = 32, D = 33, JH = 34, G = 35, P = 36, T = 37, K = 38, CH = 39, SIL = 40;
}  // namespace phoneme_slot

class Pronunciations;

std::string normalize_dialogue_text(std::string_view text);

// Invariant: `word` is one lower-case word or digit; a dictionary entry wins over the spelling rules.
void append_english_word(std::string_view word, std::vector<std::uint32_t>& out,
                         const Pronunciations* pronunciations = nullptr);

std::vector<std::uint32_t> english_phoneme_slots(std::string_view text, const Pronunciations* pronunciations = nullptr);

}  // namespace fo4::audio

// --- lip_file.hpp ---
namespace fo4::audio {

inline constexpr std::uint32_t k_lip_modifier_count = 17;
inline constexpr float k_lip_frames_per_second = 30.0f;

inline constexpr std::uint32_t k_lip_flag_compressed = 1;
inline constexpr std::uint32_t k_lip_flag_big_endian = 2;
inline constexpr std::uint32_t k_lip_flag_has_modifiers = 4;
inline constexpr std::uint32_t k_lip_flag_variable_targets = 8;

struct LipAnimation {
  std::uint32_t frame_count{0};
  std::int32_t preroll_frames{0};
  std::uint32_t phoneme_count{0};
  std::uint32_t modifier_count{0};
  std::uint32_t flags{0};
  std::uint32_t clamped_cells{0};
  float max_clamped_magnitude{0.0f};
  // Invariant: 0 to 5 in header_layout order; 0 to 2 carry a preroll word, 3 to 5 do not, so preroll_frames must be 0 for them.
  std::uint32_t header_shape{0};
  std::vector<float> weights;

  bool operator==(const LipAnimation&) const = default;

  std::uint32_t slot_count() const { return phoneme_count + modifier_count; }
  float weight(std::uint32_t frame, std::uint32_t slot) const {
    return weights[static_cast<std::size_t>(frame) * slot_count() + slot];
  }
};

// Invariant: TOM3 columns 0 to 48 are the head .tri morphs in lip_face_morph_name order; wider files carry extra columns that are dropped.
inline constexpr std::uint32_t k_lip_face_morph_count = 49;

struct LipFaceAnimation {
  std::uint32_t frame_count{0};
  std::uint32_t file_slot_count{0};
  std::uint32_t clamped_cells{0};
  std::vector<float> weights;

  bool operator==(const LipFaceAnimation&) const = default;

  float weight(std::uint32_t frame, std::uint32_t morph) const {
    return weights[static_cast<std::size_t>(frame) * k_lip_face_morph_count + morph];
  }
};

std::span<const std::byte> fuz_lip_block(std::span<const std::byte> fuz);

bool is_face_lip(std::span<const std::byte> bytes);

// Requires a TOM3 block or a FUZE holding one; weights come back frame-major, 49 per frame, clamped to [0, 1].
LipFaceAnimation parse_face_lip(std::span<const std::byte> bytes);

LipAnimation parse_lip(std::span<const std::byte> bytes);

// Requires a compressed animation parse_lip could return (weights in [-1, 1], sizes consistent); throws std::invalid_argument otherwise. Writes the bare LIP block, not a FUZE container.
std::vector<std::byte> write_lip(const LipAnimation& lip);

}  // namespace fo4::audio

// --- lip_encode.hpp ---
namespace fo4::audio {

inline constexpr std::uint32_t k_lip_slot_sil = 40;
inline constexpr std::uint32_t k_lip_default_phoneme_count = 43;
inline constexpr std::uint32_t k_lip_default_flags = 13;
inline constexpr std::int32_t k_lip_default_preroll = -8;
inline constexpr double k_lip_max_generated_seconds = 600.0;

// Invariant: weights.size() == frame_count * slot_count() and modifier_count matches flag 4; a mismatch throws parse_error.
std::vector<std::byte> encode_lip(const LipAnimation& lip);

// Constraint: a text-driven approximation of the shipped lip format, not FaceFX alignment; empty text gives silence for the duration.
LipAnimation generate_lip(std::string_view text, double duration_seconds,
                          const Pronunciations* pronunciations = nullptr);

// Requires a RIFF/WAVE image with a fmt chunk and a data chunk; returns the clip length in seconds.
double wav_duration_seconds(std::span<const std::byte> wav);

}  // namespace fo4::audio

// --- lip_generate.hpp ---
namespace fo4::audio {

// Requires a PCM WAV; every failure comes back as a message, none throws.
std::expected<LipAnimation, std::string> generate_lip(std::span<const std::byte> wav_bytes, std::string_view text,
                                                      const Pronunciations* pronunciations = nullptr);

}  // namespace fo4::audio
