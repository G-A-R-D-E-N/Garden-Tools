#include "fo4/audio/weapon_sounds.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <numbers>
#include <random>
#include <stdexcept>
#include <string>

#include <nlohmann/json.hpp>

#include "audio_dsp.hpp"

namespace fo4::audio {
namespace {

constexpr double k_max_shot_seconds = 10.0;
constexpr double k_max_laser_source_seconds = 30.0;
constexpr double k_ceiling = 0.98;
constexpr std::size_t k_min_grain_frames = 32;

struct Field {
  const char* key;
  double* value;
  double min;
  double max;
  bool whole{false};
};

void parse_fields(std::string_view json, std::initializer_list<Field> fields) {
  const auto root = nlohmann::json::parse(json, nullptr, false);
  if (!root.is_object())
    throw std::invalid_argument("parameters must be a JSON object");
  for (const auto& [key, value] : root.items()) {
    const auto field = std::find_if(fields.begin(), fields.end(), [&](const Field& f) { return key == f.key; });
    if (field == fields.end())
      throw std::invalid_argument("unknown parameter: " + key);
    const double number = value.is_number() ? value.get<double>() : std::nan("");
    if (!(number >= field->min && number <= field->max) || (field->whole && number != std::floor(number))) {
      throw std::invalid_argument(key + " is out of range");
    }
    *field->value = number;
  }
}

class Variation {
 public:
  explicit Variation(std::uint32_t seed) : engine_(seed) {}

  double within(double limit) { return (static_cast<double>(engine_()) / 4294967295.0 * 2.0 - 1.0) * limit; }

  AudioBuffer of(const AudioBuffer& source, double pitch_semitones, double gain_db) {
    const double ratio = std::pow(2.0, within(pitch_semitones) / 12.0);
    const double gain = dsp::db_to_gain(within(gain_db));
    AudioBuffer varied = dsp::resample(source, ratio);
    dsp::scale(varied, gain);
    return varied;
  }

 private:
  std::mt19937 engine_;
};

AudioBuffer prepare(const AudioBuffer& source, double max_seconds, double threshold_db, double highpass_hz,
                    double tilt_db) {
  if (source.channels == 0 || source.sample_rate == 0 || source.sample_rate > k_max_studio_sample_rate) {
    throw std::invalid_argument("source has no valid audio rate");
  }
  const auto span = dsp::audible_span(source, threshold_db);
  if (span.last <= span.first)
    throw std::invalid_argument("source is silent");
  if (static_cast<double>(span.last - span.first) > max_seconds * source.sample_rate) {
    throw std::invalid_argument("source sound is too long");
  }
  AudioBuffer body = dsp::slice(source, span.first, span.last);
  const double rate = body.sample_rate;
  if (highpass_hz > 0.0)
    dsp::filter(body, dsp::highpass(rate, highpass_hz));
  if (tilt_db != 0.0) {
    dsp::filter(body, dsp::low_shelf(rate, 1000.0, -tilt_db / 2.0));
    dsp::filter(body, dsp::high_shelf(rate, 1000.0, tilt_db / 2.0));
  }
  return body;
}

void add_reflections(AudioBuffer& shot, double amount) {
  if (amount <= 0.0)
    return;
  constexpr double k_taps[][2] = {{0.011, 0.5}, {0.023, 0.35}, {0.037, 0.25}};
  const AudioBuffer dry = shot;
  dsp::append_silence(shot, k_taps[2][0]);
  for (const auto& tap : k_taps) {
    const auto offset = static_cast<std::size_t>(tap[0] * shot.sample_rate) * shot.channels;
    for (std::size_t i = 0; i < dry.samples.size() && i + offset < shot.samples.size(); ++i) {
      shot.samples[i + offset] += static_cast<float>(dry.samples[i] * tap[1] * amount);
    }
  }
}

void limit_together(std::initializer_list<AudioBuffer*> buffers) {
  double highest = 0.0;
  for (const AudioBuffer* buffer : buffers)
    highest = std::max(highest, static_cast<double>(dsp::peak(*buffer)));
  if (highest <= k_ceiling)
    return;
  for (AudioBuffer* buffer : buffers)
    dsp::scale(*buffer, k_ceiling / highest);
}

AudioBuffer silence(const AudioBuffer& like, std::size_t frames) {
  return {like.sample_rate, like.channels, std::vector<float>(frames * like.channels, 0.0f)};
}

void append_crossfaded(AudioBuffer& stream, const AudioBuffer& grain, std::size_t fade) {
  const std::size_t channels = stream.channels;
  const std::size_t overlap = std::min({fade, grain.frames() / 2, stream.frames() / 2});
  const std::size_t base = stream.frames() - overlap;
  for (std::size_t frame = 0; frame < overlap; ++frame) {
    const double angle = (static_cast<double>(frame) + 0.5) / static_cast<double>(overlap) * std::numbers::pi / 2.0;
    for (std::size_t channel = 0; channel < channels; ++channel) {
      float& kept = stream.samples[(base + frame) * channels + channel];
      kept = static_cast<float>(kept * std::cos(angle) + grain.samples[frame * channels + channel] * std::sin(angle));
    }
  }
  stream.samples.insert(stream.samples.end(), grain.samples.begin() + static_cast<std::ptrdiff_t>(overlap * channels),
                        grain.samples.end());
}

void ramp(AudioBuffer& buffer, bool rising) {
  const std::size_t frames = buffer.frames();
  for (std::size_t frame = 0; frame < frames; ++frame) {
    const double t = (static_cast<double>(frame) + 0.5) / static_cast<double>(frames) * std::numbers::pi / 2.0;
    const double gain = rising ? std::sin(t) : std::cos(t);
    for (std::size_t channel = 0; channel < buffer.channels; ++channel) {
      float& sample = buffer.samples[frame * buffer.channels + channel];
      sample = static_cast<float>(sample * gain);
    }
  }
}

}  // namespace

GunFireParams parse_gun_fire_params(std::string_view json) {
  GunFireParams p;
  double shots = p.shots;
  double seed = p.seed;
  parse_fields(json, {{"rpm", &p.rpm, 30.0, 3000.0},
                      {"shots", &shots, 1.0, 64.0, true},
                      {"pitchSemitones", &p.pitch_semitones, 0.0, 6.0},
                      {"gainDb", &p.gain_db, 0.0, 12.0},
                      {"jitterMs", &p.jitter_ms, 0.0, 30.0},
                      {"tailThresholdDb", &p.tail_threshold_db, -90.0, 0.0},
                      {"highpassHz", &p.highpass_hz, 0.0, 2000.0},
                      {"tiltDb", &p.tilt_db, -12.0, 12.0},
                      {"bassDb", &p.bass_db, 0.0, 12.0},
                      {"reflections", &p.reflections, 0.0, 1.0},
                      {"seed", &seed, 0.0, 4294967295.0, true}});
  p.shots = static_cast<std::uint32_t>(shots);
  p.seed = static_cast<std::uint32_t>(seed);
  return p;
}

LaserParams parse_laser_params(std::string_view json) {
  LaserParams p;
  double seed = p.seed;
  parse_fields(json, {{"loopSeconds", &p.loop_seconds, 0.2, 30.0},
                      {"pitchSemitones", &p.pitch_semitones, 0.0, 6.0},
                      {"gainDb", &p.gain_db, 0.0, 12.0},
                      {"tailThresholdDb", &p.tail_threshold_db, -90.0, 0.0},
                      {"highpassHz", &p.highpass_hz, 0.0, 2000.0},
                      {"tiltDb", &p.tilt_db, -12.0, 12.0},
                      {"attackSeconds", &p.attack_seconds, 0.01, 2.0},
                      {"releaseSeconds", &p.release_seconds, 0.01, 4.0},
                      {"seed", &seed, 0.0, 4294967295.0, true}});
  p.seed = static_cast<std::uint32_t>(seed);
  return p;
}

GunFireSounds generate_gun_fire(const AudioBuffer& source, const GunFireParams& params) {
  AudioBuffer shot = prepare(source, k_max_shot_seconds, params.tail_threshold_db, params.highpass_hz, params.tilt_db);
  if (params.bass_db > 0.0)
    dsp::filter(shot, dsp::low_shelf(shot.sample_rate, 150.0, params.bass_db));
  add_reflections(shot, params.reflections);

  const auto interval = static_cast<std::size_t>(std::llround(shot.sample_rate * 60.0 / params.rpm));
  const std::size_t length = interval * params.shots;
  if (length == 0)
    throw std::invalid_argument("rate of fire leaves no frames between shots");
  const std::size_t channels = shot.channels;

  const std::size_t max_shot_samples =
      static_cast<std::size_t>(static_cast<double>(shot.frames()) * std::pow(2.0, params.pitch_semitones / 12.0)) *
      shot.channels;
  if (static_cast<double>(max_shot_samples) * params.shots > static_cast<double>(k_max_studio_samples)) {
    throw std::invalid_argument("requested shot variations exceed the studio buffer limit");
  }
  Variation variation(params.seed);
  std::vector<AudioBuffer> shots;
  std::vector<std::size_t> starts;
  for (std::uint32_t i = 0; i < params.shots; ++i) {
    shots.push_back(variation.of(shot, params.pitch_semitones, params.gain_db));
    const auto jitter = std::llround(variation.within(params.jitter_ms) * shot.sample_rate / 1000.0);
    const auto cycle = static_cast<long long>(length);
    const long long at = static_cast<long long>(i) * static_cast<long long>(interval) + jitter;
    starts.push_back(static_cast<std::size_t>((at % cycle + cycle) % cycle));
  }
  const AudioBuffer closing = variation.of(shot, params.pitch_semitones, params.gain_db);

  GunFireSounds out{silence(shot, length), {}};
  std::size_t tail_frames = closing.frames();
  for (std::size_t i = 0; i < shots.size(); ++i) {
    const std::size_t end = starts[i] + shots[i].frames();
    if (end > length)
      tail_frames = std::max(tail_frames, end - length);
  }
  out.tail = silence(shot, tail_frames);
  for (std::size_t i = 0; i < closing.samples.size(); ++i)
    out.tail.samples[i] += closing.samples[i];
  for (std::size_t i = 0; i < shots.size(); ++i) {
    for (std::size_t frame = 0; frame < shots[i].frames(); ++frame) {
      const std::size_t at = starts[i] + frame;
      for (std::size_t channel = 0; channel < channels; ++channel) {
        const float value = shots[i].samples[frame * channels + channel];
        out.loop.samples[(at % length) * channels + channel] += value;
        for (std::size_t stop = length; stop <= at; stop += length) {
          if (at - stop < tail_frames)
            out.tail.samples[(at - stop) * channels + channel] += value;
        }
      }
    }
  }
  limit_together({&out.loop, &out.tail});
  return out;
}

LaserSounds generate_laser(const AudioBuffer& source, const LaserParams& params) {
  const AudioBuffer body =
      prepare(source, k_max_laser_source_seconds, params.tail_threshold_db, params.highpass_hz, params.tilt_db);
  if (body.frames() < k_min_grain_frames)
    throw std::invalid_argument("source is too short to loop");
  const double rate = body.sample_rate;
  const auto length = static_cast<std::size_t>(params.loop_seconds * rate);
  const std::size_t fade = std::min(body.frames() / 2, static_cast<std::size_t>(0.05 * rate));
  const std::size_t wrap = std::min(fade, length / 2);
  if (length == 0)
    throw std::invalid_argument("loop length is zero");

  if (static_cast<double>(fade + length + wrap) * body.channels > static_cast<double>(k_max_studio_samples)) {
    throw std::invalid_argument("requested laser loop exceeds the studio buffer limit");
  }
  Variation variation(params.seed);
  AudioBuffer stream = variation.of(body, params.pitch_semitones, params.gain_db);
  while (stream.frames() < fade + length + wrap) {
    append_crossfaded(stream, variation.of(body, params.pitch_semitones, params.gain_db), fade);
  }
  const AudioBuffer steady = dsp::slice(stream, fade, fade + length + wrap);

  LaserSounds out;
  out.loop = dsp::slice(steady, 0, length);
  for (std::size_t frame = 0; frame < wrap; ++frame) {
    const double angle = (static_cast<double>(frame) + 0.5) / static_cast<double>(wrap) * std::numbers::pi / 2.0;
    for (std::size_t channel = 0; channel < body.channels; ++channel) {
      const std::size_t i = frame * body.channels + channel;
      out.loop.samples[i] = static_cast<float>(steady.samples[i] * std::sin(angle) +
                                               steady.samples[length * body.channels + i] * std::cos(angle));
    }
  }
  const auto attack = std::min(length, static_cast<std::size_t>(params.attack_seconds * rate));
  const auto release = std::min(length, static_cast<std::size_t>(params.release_seconds * rate));
  out.start = dsp::slice(out.loop, length - attack, length);
  out.end = dsp::slice(out.loop, 0, release);
  ramp(out.start, true);
  ramp(out.end, false);
  limit_together({&out.start, &out.loop, &out.end});
  return out;
}

}  // namespace fo4::audio
