#pragma once

#include <cstdint>
#include <string_view>

#include "fo4/audio/voice_effects.hpp"

namespace fo4::audio {

struct GunFireParams {
  double rpm{600.0};
  std::uint32_t shots{8};
  double pitch_semitones{0.3};
  double gain_db{1.0};
  double jitter_ms{2.0};
  double tail_threshold_db{-60.0};
  double highpass_hz{0.0};
  double tilt_db{0.0};
  double bass_db{0.0};
  double reflections{0.0};
  std::uint32_t seed{1};
};

struct GunFireSounds {
  AudioBuffer loop;
  AudioBuffer tail;
};

struct LaserParams {
  double loop_seconds{2.0};
  double pitch_semitones{0.3};
  double gain_db{0.5};
  double tail_threshold_db{-40.0};
  double highpass_hz{0.0};
  double tilt_db{0.0};
  double attack_seconds{0.15};
  double release_seconds{0.3};
  std::uint32_t seed{1};
};

struct LaserSounds {
  AudioBuffer start;
  AudioBuffer loop;
  AudioBuffer end;
};

// Constraint: absent keys keep the defaults; unknown keys and out-of-range values throw std::invalid_argument.
GunFireParams parse_gun_fire_params(std::string_view json);
LaserParams parse_laser_params(std::string_view json);

// Invariant: the loop wraps seamlessly and holds shots * round(rate * 60 / rpm) frames.
GunFireSounds generate_gun_fire(const AudioBuffer& shot, const GunFireParams& params);

LaserSounds generate_laser(const AudioBuffer& source, const LaserParams& params);

}  // namespace fo4::audio
