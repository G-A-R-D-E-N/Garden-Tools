#pragma once

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/audio/lip_file.hpp"

namespace fo4::audio {

// Requires a PCM WAV; every failure comes back as a message, none throws.
std::expected<LipAnimation, std::string> generate_lip(std::span<const std::byte> wav_bytes, std::string_view text);

}  // namespace fo4::audio
