#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "fo4/audio/lip_file.hpp"
#include "fo4/audio/sound_container.hpp"

namespace fo4::audio::align {

struct Window {
  float energy;
  float crossings;
};

std::vector<float> window_rms(const SoundPcm& pcm, std::size_t frames, std::size_t window);

// Invariant: energy is relative to the loudest window given, crossings the share of neighbouring samples that change sign.
std::vector<Window> window_features(const SoundPcm& pcm, std::size_t frames, std::size_t window,
                                    std::span<const std::size_t> picked);

// Returns phonemes.size() + 1 ascending window boundaries, or none when there are too few windows or the table is too large.
std::vector<std::size_t> align_phonemes(std::span<const std::uint32_t> phonemes, std::span<const Window> windows,
                                        double window_seconds);

// Returns the frames a phoneme takes to open before and to release after its own span.
std::pair<long, long> ramp_frames(std::uint32_t slot);

void close_lips(LipAnimation& lip);

}  // namespace fo4::audio::align
