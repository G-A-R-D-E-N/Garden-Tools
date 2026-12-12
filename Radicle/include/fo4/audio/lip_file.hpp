#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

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
