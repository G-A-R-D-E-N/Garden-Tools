#include "audio_dsp.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace fo4::audio::dsp {
namespace {

constexpr double k_butterworth_q = 0.70710678118654752;

struct Prototype {
  double cos_w;
  double alpha;
};

Prototype prototype(double sample_rate, double hz, double q) {
  const double high = std::max(1.0, sample_rate * 0.49);
  const double frequency = std::clamp(hz, 1.0, high);
  const double w = 2.0 * std::numbers::pi * frequency / sample_rate;
  return {std::cos(w), std::sin(w) / (2.0 * q)};
}

Biquad normalized(double b0, double b1, double b2, double a0, double a1, double a2) {
  return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
}

Biquad shelf(double sample_rate, double hz, double gain_db, bool low) {
  const auto p = prototype(sample_rate, hz, k_butterworth_q);
  const double a = std::pow(10.0, gain_db / 40.0);
  const double k = 2.0 * std::sqrt(a) * p.alpha;
  const double s = low ? 1.0 : -1.0;
  const double b0 = a * ((a + 1.0) - s * (a - 1.0) * p.cos_w + k);
  const double b1 = s * 2.0 * a * ((a - 1.0) - s * (a + 1.0) * p.cos_w);
  const double b2 = a * ((a + 1.0) - s * (a - 1.0) * p.cos_w - k);
  const double a0 = (a + 1.0) + s * (a - 1.0) * p.cos_w + k;
  const double a1 = -s * 2.0 * ((a - 1.0) + s * (a + 1.0) * p.cos_w);
  const double a2 = (a + 1.0) + s * (a - 1.0) * p.cos_w - k;
  return normalized(b0, b1, b2, a0, a1, a2);
}

}  // namespace

double db_to_gain(double db) {
  return std::pow(10.0, db / 20.0);
}

Biquad highpass(double sample_rate, double hz) {
  const auto p = prototype(sample_rate, hz, k_butterworth_q);
  const double b = (1.0 + p.cos_w) / 2.0;
  return normalized(b, -2.0 * b, b, 1.0 + p.alpha, -2.0 * p.cos_w, 1.0 - p.alpha);
}

Biquad lowpass(double sample_rate, double hz) {
  const auto p = prototype(sample_rate, hz, k_butterworth_q);
  const double b = (1.0 - p.cos_w) / 2.0;
  return normalized(b, 2.0 * b, b, 1.0 + p.alpha, -2.0 * p.cos_w, 1.0 - p.alpha);
}

Biquad peaking(double sample_rate, double hz, double gain_db, double q) {
  const auto p = prototype(sample_rate, hz, q);
  const double a = std::pow(10.0, gain_db / 40.0);
  return normalized(1.0 + p.alpha * a, -2.0 * p.cos_w, 1.0 - p.alpha * a, 1.0 + p.alpha / a, -2.0 * p.cos_w,
                    1.0 - p.alpha / a);
}

Biquad low_shelf(double sample_rate, double hz, double gain_db) {
  return shelf(sample_rate, hz, gain_db, true);
}

Biquad high_shelf(double sample_rate, double hz, double gain_db) {
  return shelf(sample_rate, hz, gain_db, false);
}

void filter(AudioBuffer& buffer, const Biquad& biquad) {
  const std::size_t channels = buffer.channels;
  for (std::size_t channel = 0; channel < channels; ++channel) {
    double z1 = 0.0;
    double z2 = 0.0;
    for (std::size_t i = channel; i < buffer.samples.size(); i += channels) {
      const double x = buffer.samples[i];
      const double y = biquad.b0 * x + z1;
      z1 = biquad.b1 * x - biquad.a1 * y + z2;
      z2 = biquad.b2 * x - biquad.a2 * y;
      buffer.samples[i] = static_cast<float>(y);
    }
  }
}

float sample_at(const AudioBuffer& buffer, std::size_t channel, double frame) {
  const std::size_t frames = buffer.frames();
  if (frames == 0 || !(frame > -1.0) || frame >= static_cast<double>(frames))
    return 0.0f;
  const double base = std::floor(frame);
  const double fraction = frame - base;
  const auto at = [&](double index) {
    if (index < 0.0 || index >= static_cast<double>(frames))
      return 0.0;
    return static_cast<double>(buffer.samples[static_cast<std::size_t>(index) * buffer.channels + channel]);
  };
  return static_cast<float>(at(base) * (1.0 - fraction) + at(base + 1.0) * fraction);
}

AudioBuffer resample(const AudioBuffer& buffer, double ratio) {
  AudioBuffer out{buffer.sample_rate, buffer.channels, {}};
  if (buffer.frames() == 0 || !(ratio > 0.0))
    return out;
  const auto frames = static_cast<std::size_t>(std::max(1.0, std::floor(static_cast<double>(buffer.frames()) / ratio)));
  out.samples.resize(frames * buffer.channels);
  for (std::size_t frame = 0; frame < frames; ++frame) {
    const double source = std::min(static_cast<double>(frame) * ratio, static_cast<double>(buffer.frames() - 1));
    for (std::size_t channel = 0; channel < buffer.channels; ++channel) {
      out.samples[frame * buffer.channels + channel] = sample_at(buffer, channel, source);
    }
  }
  return out;
}

float peak(const AudioBuffer& buffer) {
  float highest = 0.0f;
  for (const float value : buffer.samples)
    highest = std::max(highest, std::abs(value));
  return highest;
}

void scale(AudioBuffer& buffer, double gain) {
  for (float& value : buffer.samples)
    value = static_cast<float>(value * gain);
}

Span audible_span(const AudioBuffer& buffer, double threshold_db) {
  const double threshold = peak(buffer) * db_to_gain(threshold_db);
  Span span;
  if (!(threshold > 0.0))
    return span;
  bool found = false;
  for (std::size_t i = 0; i < buffer.samples.size(); ++i) {
    if (std::abs(buffer.samples[i]) < threshold)
      continue;
    const std::size_t frame = i / buffer.channels;
    if (!found)
      span.first = frame;
    found = true;
    span.last = frame + 1;
  }
  return span;
}

AudioBuffer slice(const AudioBuffer& buffer, std::size_t first, std::size_t last) {
  last = std::min(last, buffer.frames());
  first = std::min(first, last);
  const auto begin = buffer.samples.begin() + static_cast<std::ptrdiff_t>(first * buffer.channels);
  const auto end = buffer.samples.begin() + static_cast<std::ptrdiff_t>(last * buffer.channels);
  return {buffer.sample_rate, buffer.channels, std::vector<float>(begin, end)};
}

void append_silence(AudioBuffer& buffer, double seconds) {
  if (buffer.sample_rate == 0 || buffer.sample_rate > k_max_studio_sample_rate) {
    throw std::invalid_argument("sound sample rate is unsupported");
  }
  const double extra_frames = std::max(0.0, seconds) * static_cast<double>(buffer.sample_rate);
  const double extra_samples = extra_frames * static_cast<double>(buffer.channels);
  if (extra_samples > static_cast<double>(k_max_studio_samples) ||
      buffer.samples.size() + static_cast<std::size_t>(extra_samples) > k_max_studio_samples) {
    throw std::invalid_argument("audio exceeds the studio buffer limit");
  }
  const auto frames = static_cast<std::size_t>(extra_frames);
  buffer.samples.resize(buffer.samples.size() + frames * buffer.channels, 0.0f);
}

}  // namespace fo4::audio::dsp
