#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "fo4/audio/voice_effects.hpp"

namespace fo4::audio::dsp {

struct Biquad {
  double b0{1.0};
  double b1{0.0};
  double b2{0.0};
  double a1{0.0};
  double a2{0.0};
};

double db_to_gain(double db);

Biquad highpass(double sample_rate, double hz);
Biquad lowpass(double sample_rate, double hz);
Biquad peaking(double sample_rate, double hz, double gain_db, double q);
Biquad low_shelf(double sample_rate, double hz, double gain_db);
Biquad high_shelf(double sample_rate, double hz, double gain_db);

void filter(AudioBuffer& buffer, const Biquad& biquad);

float sample_at(const AudioBuffer& buffer, std::size_t channel, double frame);

AudioBuffer resample(const AudioBuffer& buffer, double ratio);

float peak(const AudioBuffer& buffer);

void scale(AudioBuffer& buffer, double gain);

// Invariant: returns [first, last) frames; empty when the buffer is silent.
struct Span {
  std::size_t first{0};
  std::size_t last{0};
};
Span audible_span(const AudioBuffer& buffer, double threshold_db);

AudioBuffer slice(const AudioBuffer& buffer, std::size_t first, std::size_t last);

void append_silence(AudioBuffer& buffer, double seconds);

}  // namespace fo4::audio::dsp
