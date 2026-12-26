#pragma once

#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

#include "fo4/anim/face_emotions.hpp"
#include "fo4/audio/lip_file.hpp"

namespace fo4::audio {

// Invariant: TOM3 columns 49 to 53 are Tongue, LookUp, LookDown, LookLeft and LookRight.
inline constexpr std::size_t k_lip_column_look_left = 52;
inline constexpr std::size_t k_lip_column_look_right = 53;

// Requires a generate_lip animation of wav_bytes and FaceEmotions states named after the phonemes; returns a 54-column TOM3 block with brow and gaze gestures.
std::vector<std::byte> write_gesture_lip(const LipAnimation& speech, const anim::FaceEmotions& states,
                                         std::span<const std::byte> wav_bytes, std::string_view text, bool female);

}  // namespace fo4::audio
