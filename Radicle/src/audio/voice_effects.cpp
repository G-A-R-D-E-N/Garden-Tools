#include "fo4/audio/voice_effects.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "audio_dsp.hpp"
#include "fo4/audio/sound_container.hpp"

namespace fo4::audio {
namespace {

constexpr double k_max_tail_seconds = 6.0;
constexpr double k_silent = 0.001;
constexpr double k_pitch_window_seconds = 0.04;
constexpr double k_two_pi = 2.0 * std::numbers::pi;

struct ParamSpec {
  const char* key;
  const char* label;
  double min;
  double max;
  double fallback;
};

struct EffectSpec {
  EffectKind kind;
  const char* type;
  const char* label;
  std::vector<ParamSpec> params;
};

const std::vector<EffectSpec>& effect_specs() {
  static const std::vector<EffectSpec> specs{
      {EffectKind::gain, "gain", "Gain", {{"db", "Gain (dB)", -60.0, 24.0, 0.0}}},
      {EffectKind::highpass, "highpass", "High-pass filter", {{"cutoffHz", "Cutoff (Hz)", 10.0, 20000.0, 200.0}}},
      {EffectKind::lowpass, "lowpass", "Low-pass filter", {{"cutoffHz", "Cutoff (Hz)", 10.0, 20000.0, 4000.0}}},
      {EffectKind::peaking,
       "peaking",
       "Peaking EQ",
       {{"frequencyHz", "Frequency (Hz)", 20.0, 20000.0, 1000.0},
        {"gainDb", "Gain (dB)", -24.0, 24.0, 6.0},
        {"q", "Q", 0.1, 12.0, 1.0}}},
      {EffectKind::comb,
       "comb",
       "Comb resonator",
       {{"delayMs", "Delay (ms)", 0.1, 100.0, 5.0}, {"feedback", "Feedback", -0.95, 0.95, 0.5}}},
      {EffectKind::distortion,
       "distortion",
       "Distortion",
       {{"driveDb", "Drive (dB)", 0.0, 40.0, 12.0}, {"mix", "Mix", 0.0, 1.0, 1.0}}},
      {EffectKind::bitcrush,
       "bitcrush",
       "Bit crusher",
       {{"bits", "Bits", 2.0, 16.0, 8.0}, {"downsample", "Hold (samples)", 1.0, 32.0, 1.0}}},
      {EffectKind::ring_modulator,
       "ringModulator",
       "Ring modulator",
       {{"frequencyHz", "Frequency (Hz)", 1.0, 5000.0, 60.0}, {"mix", "Mix", 0.0, 1.0, 1.0}}},
      {EffectKind::tremolo,
       "tremolo",
       "Tremolo",
       {{"rateHz", "Rate (Hz)", 0.1, 50.0, 8.0}, {"depth", "Depth", 0.0, 1.0, 0.5}}},
      {EffectKind::chorus,
       "chorus",
       "Chorus",
       {{"rateHz", "Rate (Hz)", 0.05, 10.0, 1.2},
        {"depthMs", "Depth (ms)", 0.1, 20.0, 4.0},
        {"delayMs", "Delay (ms)", 1.0, 50.0, 15.0},
        {"mix", "Mix", 0.0, 1.0, 0.5}}},
      {EffectKind::echo,
       "echo",
       "Echo",
       {{"delayMs", "Delay (ms)", 10.0, 2000.0, 250.0},
        {"feedback", "Feedback", 0.0, 0.95, 0.35},
        {"mix", "Mix", 0.0, 1.0, 0.35}}},
      {EffectKind::reverb,
       "reverb",
       "Reverb",
       {{"roomSize", "Room size", 0.0, 1.0, 0.5},
        {"damping", "Damping", 0.0, 1.0, 0.5},
        {"mix", "Mix", 0.0, 1.0, 0.3}}},
      {EffectKind::compressor,
       "compressor",
       "Compressor",
       {{"thresholdDb", "Threshold (dB)", -60.0, 0.0, -18.0},
        {"ratio", "Ratio", 1.0, 20.0, 4.0},
        {"attackMs", "Attack (ms)", 0.1, 200.0, 5.0},
        {"releaseMs", "Release (ms)", 5.0, 2000.0, 100.0},
        {"makeupDb", "Make-up (dB)", 0.0, 24.0, 0.0}}},
      {EffectKind::pitch_shift, "pitchShift", "Pitch shift", {{"semitones", "Semitones", -12.0, 12.0, -3.0}}},
      {EffectKind::speed, "speed", "Speed", {{"factor", "Factor", 0.5, 2.0, 1.0}}},
      {EffectKind::normalize, "normalize", "Normalize", {{"peakDb", "Peak (dB)", -24.0, 0.0, -1.0}}},
  };
  return specs;
}

void require_length(const AudioBuffer& buffer, double frames) {
  if (buffer.sample_rate == 0 || buffer.sample_rate > k_max_studio_sample_rate) {
    throw std::invalid_argument("sound sample rate is unsupported");
  }
  if (frames > k_max_studio_seconds * buffer.sample_rate ||
      frames * static_cast<double>(buffer.channels) > static_cast<double>(k_max_studio_samples)) {
    throw std::invalid_argument("audio is longer than 600 seconds or exceeds the buffer limit");
  }
}

template <typename Process> void per_channel(AudioBuffer& buffer, Process&& process) {
  const std::size_t channels = buffer.channels;
  std::vector<float> line(buffer.frames());
  for (std::size_t channel = 0; channel < channels; ++channel) {
    for (std::size_t n = 0; n < line.size(); ++n)
      line[n] = buffer.samples[n * channels + channel];
    process(line);
    for (std::size_t n = 0; n < line.size(); ++n)
      buffer.samples[n * channels + channel] = line[n];
  }
}

std::size_t samples_for(const AudioBuffer& buffer, double milliseconds) {
  return std::max<std::size_t>(1, static_cast<std::size_t>(std::llround(milliseconds * buffer.sample_rate / 1000.0)));
}

void comb(AudioBuffer& buffer, double delay_ms, double feedback) {
  const std::size_t delay = samples_for(buffer, delay_ms);
  per_channel(buffer, [&](std::vector<float>& line) {
    for (std::size_t n = delay; n < line.size(); ++n)
      line[n] = static_cast<float>(line[n] + feedback * line[n - delay]);
  });
}

void distortion(AudioBuffer& buffer, double drive_db, double mix) {
  const double drive = dsp::db_to_gain(drive_db);
  const double norm = 1.0 / std::tanh(drive);
  for (float& value : buffer.samples) {
    const double wet = std::tanh(drive * value) * norm;
    value = static_cast<float>(value * (1.0 - mix) + wet * mix);
  }
}

void bitcrush(AudioBuffer& buffer, double bits, double downsample, std::uint64_t origin) {
  const double levels = std::ldexp(1.0, static_cast<int>(std::lround(bits)) - 1);
  const auto hold = static_cast<std::size_t>(std::lround(downsample));
  per_channel(buffer, [&](std::vector<float>& line) {
    float held = 0.0f;
    for (std::size_t n = 0; n < line.size(); ++n) {
      if ((origin + n) % hold == 0)
        held = static_cast<float>(std::clamp(std::round(line[n] * levels) / levels, -1.0, 1.0));
      line[n] = held;
    }
  });
}

template <typename Gain> void modulate(AudioBuffer& buffer, std::uint64_t origin, Gain&& gain) {
  for (std::size_t frame = 0; frame < buffer.frames(); ++frame) {
    const double value = gain(static_cast<double>(origin + frame) / buffer.sample_rate);
    for (std::size_t channel = 0; channel < buffer.channels; ++channel) {
      float& sample = buffer.samples[frame * buffer.channels + channel];
      sample = static_cast<float>(sample * value);
    }
  }
}

void chorus(AudioBuffer& buffer, double rate_hz, double depth_ms, double delay_ms, double mix, std::uint64_t origin) {
  const AudioBuffer dry = buffer;
  for (std::size_t frame = 0; frame < buffer.frames(); ++frame) {
    const double seconds = static_cast<double>(origin + frame) / buffer.sample_rate;
    const double delay = std::max(0.0, delay_ms + depth_ms * std::sin(k_two_pi * rate_hz * seconds));
    const double source = static_cast<double>(frame) - delay * buffer.sample_rate / 1000.0;
    for (std::size_t channel = 0; channel < buffer.channels; ++channel) {
      const std::size_t i = frame * buffer.channels + channel;
      buffer.samples[i] = static_cast<float>(dry.samples[i] * (1.0 - mix) + dsp::sample_at(dry, channel, source) * mix);
    }
  }
}

double tail_seconds(double delay_seconds, double feedback) {
  const double repeats = feedback > 0.0 ? std::ceil(std::log(k_silent) / std::log(feedback)) : 1.0;
  return std::min(k_max_tail_seconds, delay_seconds * repeats);
}

void trim_tail(AudioBuffer& buffer, std::size_t keep_frames) {
  std::size_t frames = buffer.frames();
  const std::size_t channels = buffer.channels;
  const auto quiet = [&](std::size_t frame) {
    for (std::size_t channel = 0; channel < channels; ++channel) {
      if (std::abs(buffer.samples[frame * channels + channel]) >= k_silent)
        return false;
    }
    return true;
  };
  while (frames > keep_frames && quiet(frames - 1))
    --frames;
  buffer.samples.resize(frames * channels);
}

void echo(AudioBuffer& buffer, double delay_ms, double feedback, double mix) {
  const std::size_t original = buffer.frames();
  dsp::append_silence(buffer, tail_seconds(delay_ms / 1000.0, feedback));
  const std::size_t delay = samples_for(buffer, delay_ms);
  per_channel(buffer, [&](std::vector<float>& line) {
    std::vector<float> wet(line.size(), 0.0f);
    for (std::size_t n = delay; n < line.size(); ++n) {
      wet[n] = static_cast<float>(line[n - delay] + feedback * wet[n - delay]);
    }
    for (std::size_t n = 0; n < line.size(); ++n)
      line[n] = static_cast<float>(line[n] + mix * wet[n]);
  });
  trim_tail(buffer, original);
}

void reverb(AudioBuffer& buffer, double room_size, double damping, double mix) {
  constexpr double k_combs_ms[] = {29.7, 37.1, 41.1, 43.7};
  constexpr double k_allpass_ms[] = {5.0, 1.7};
  constexpr double k_allpass_gain = 0.7;
  const double feedback = 0.7 + 0.25 * room_size;
  const double damp = 0.9 * damping;
  const std::size_t original = buffer.frames();
  dsp::append_silence(buffer, tail_seconds(k_combs_ms[3] / 1000.0, feedback));
  per_channel(buffer, [&](std::vector<float>& line) {
    std::vector<double> wet(line.size(), 0.0);
    for (const double ms : k_combs_ms) {
      std::vector<double> delay(samples_for(buffer, ms), 0.0);
      double low = 0.0;
      for (std::size_t n = 0; n < line.size(); ++n) {
        double& cell = delay[n % delay.size()];
        const double out = cell;
        low = out * (1.0 - damp) + low * damp;
        cell = line[n] + low * feedback;
        wet[n] += out / std::size(k_combs_ms);
      }
    }
    for (const double ms : k_allpass_ms) {
      std::vector<double> delay(samples_for(buffer, ms), 0.0);
      for (std::size_t n = 0; n < wet.size(); ++n) {
        double& cell = delay[n % delay.size()];
        const double in = wet[n];
        const double out = cell - k_allpass_gain * in;
        cell = in + k_allpass_gain * out;
        wet[n] = out;
      }
    }
    for (std::size_t n = 0; n < line.size(); ++n)
      line[n] = static_cast<float>(line[n] * (1.0 - mix) + wet[n] * mix);
  });
  trim_tail(buffer, original);
}

void compressor(AudioBuffer& buffer, const EffectStep& step) {
  const double threshold = step.values[0];
  const double slope = 1.0 - 1.0 / step.values[1];
  const double attack = std::exp(-1000.0 / (step.values[2] * buffer.sample_rate));
  const double release = std::exp(-1000.0 / (step.values[3] * buffer.sample_rate));
  const double makeup = step.values[4];
  double envelope = 0.0;
  for (std::size_t frame = 0; frame < buffer.frames(); ++frame) {
    double level = 0.0;
    for (std::size_t channel = 0; channel < buffer.channels; ++channel) {
      level = std::max(level, std::abs(static_cast<double>(buffer.samples[frame * buffer.channels + channel])));
    }
    const double coefficient = level > envelope ? attack : release;
    envelope = coefficient * envelope + (1.0 - coefficient) * level;
    const double envelope_db = 20.0 * std::log10(std::max(envelope, 1e-9));
    const double reduction = envelope_db > threshold ? (threshold - envelope_db) * slope : 0.0;
    const double gain = dsp::db_to_gain(reduction + makeup);
    for (std::size_t channel = 0; channel < buffer.channels; ++channel) {
      float& sample = buffer.samples[frame * buffer.channels + channel];
      sample = static_cast<float>(sample * gain);
    }
  }
}

void pitch_shift(AudioBuffer& buffer, double semitones, std::uint64_t origin) {
  if (semitones == 0.0)
    return;
  const double ratio = std::pow(2.0, semitones / 12.0);
  const double window = k_pitch_window_seconds * buffer.sample_rate;
  const AudioBuffer dry = buffer;
  for (std::size_t frame = 0; frame < buffer.frames(); ++frame) {
    const double n = static_cast<double>(frame);
    double phase = static_cast<double>(origin + frame) * (1.0 - ratio) / window;
    phase -= std::floor(phase);
    const double other = phase < 0.5 ? phase + 0.5 : phase - 0.5;
    const double sine = std::sin(std::numbers::pi * phase);
    const double weight = sine * sine;
    for (std::size_t channel = 0; channel < buffer.channels; ++channel) {
      const double first = dsp::sample_at(dry, channel, n - (phase - 0.5) * window);
      const double second = dsp::sample_at(dry, channel, n - (other - 0.5) * window);
      buffer.samples[frame * buffer.channels + channel] = static_cast<float>(first * weight + second * (1.0 - weight));
    }
  }
}

void apply_step(AudioBuffer& buffer, const EffectStep& step, std::uint64_t origin) {
  const auto& v = step.values;
  const double rate = buffer.sample_rate;
  switch (step.kind) {
  case EffectKind::gain:
    dsp::scale(buffer, dsp::db_to_gain(v[0]));
    break;
  case EffectKind::highpass:
    dsp::filter(buffer, dsp::highpass(rate, v[0]));
    break;
  case EffectKind::lowpass:
    dsp::filter(buffer, dsp::lowpass(rate, v[0]));
    break;
  case EffectKind::peaking:
    dsp::filter(buffer, dsp::peaking(rate, v[0], v[1], v[2]));
    break;
  case EffectKind::comb:
    comb(buffer, v[0], v[1]);
    break;
  case EffectKind::distortion:
    distortion(buffer, v[0], v[1]);
    break;
  case EffectKind::bitcrush:
    bitcrush(buffer, v[0], v[1], origin);
    break;
  case EffectKind::ring_modulator:
    modulate(buffer, origin, [&](double t) { return 1.0 - v[1] + v[1] * std::sin(k_two_pi * v[0] * t); });
    break;
  case EffectKind::tremolo:
    modulate(buffer, origin, [&](double t) { return 1.0 - v[1] * (0.5 - 0.5 * std::cos(k_two_pi * v[0] * t)); });
    break;
  case EffectKind::chorus:
    chorus(buffer, v[0], v[1], v[2], v[3], origin);
    break;
  case EffectKind::echo:
    echo(buffer, v[0], v[1], v[2]);
    break;
  case EffectKind::reverb:
    reverb(buffer, v[0], v[1], v[2]);
    break;
  case EffectKind::compressor:
    compressor(buffer, step);
    break;
  case EffectKind::pitch_shift:
    pitch_shift(buffer, v[0], origin);
    break;
  case EffectKind::speed:
    require_length(buffer, static_cast<double>(buffer.frames()) / v[0]);
    buffer = dsp::resample(buffer, v[0]);
    break;
  case EffectKind::normalize: {
    const float highest = dsp::peak(buffer);
    if (highest > 0.0f)
      dsp::scale(buffer, dsp::db_to_gain(v[0]) / highest);
    break;
  }
  }
}

std::int16_t pcm16_of(float sample) {
  const double value = std::isfinite(sample) ? std::round(sample * 32768.0) : 0.0;
  return static_cast<std::int16_t>(std::clamp(value, -32768.0, 32767.0));
}

float sample_of(std::byte low, std::byte high) {
  const auto word = std::to_integer<unsigned>(low) | (std::to_integer<unsigned>(high) << 8u);
  return static_cast<std::int16_t>(static_cast<std::uint16_t>(word)) / 32768.0f;
}

void put_sample(std::span<std::byte> out, std::size_t index, float sample) {
  const auto word = static_cast<std::uint16_t>(pcm16_of(sample));
  out[index * 2] = static_cast<std::byte>(word & 0xFFu);
  out[index * 2 + 1] = static_cast<std::byte>(word >> 8u);
}

struct Preset {
  const char* name;
  const char* effects;
};

constexpr Preset k_presets[] = {
    {"Radio", R"([{"type":"highpass","params":{"cutoffHz":400}},{"type":"lowpass","params":{"cutoffHz":3400}},
        {"type":"distortion","params":{"driveDb":14,"mix":0.6}},
        {"type":"compressor","params":{"thresholdDb":-20,"ratio":4,"makeupDb":4}},{"type":"normalize","params":{"peakDb":-3}}])"},
    {"Intercom", R"([{"type":"highpass","params":{"cutoffHz":600}},{"type":"lowpass","params":{"cutoffHz":3000}},
        {"type":"peaking","params":{"frequencyHz":1500,"gainDb":8,"q":1.5}},
        {"type":"bitcrush","params":{"bits":10,"downsample":3}},{"type":"normalize","params":{"peakDb":-3}}])"},
    {"Power armor helmet", R"([{"type":"lowpass","params":{"cutoffHz":4500}},
        {"type":"peaking","params":{"frequencyHz":900,"gainDb":6,"q":1.2}},
        {"type":"comb","params":{"delayMs":3.5,"feedback":0.45}},
        {"type":"compressor","params":{"thresholdDb":-18,"ratio":3}},{"type":"normalize","params":{"peakDb":-2}}])"},
    {"Robot", R"([{"type":"ringModulator","params":{"frequencyHz":55,"mix":0.5}},
        {"type":"comb","params":{"delayMs":8,"feedback":0.6}},{"type":"bitcrush","params":{"bits":11}},
        {"type":"normalize","params":{"peakDb":-2}}])"},
    {"Large creature",
     R"([{"type":"pitchShift","params":{"semitones":-6}},{"type":"lowpass","params":{"cutoffHz":5000}},
        {"type":"chorus","params":{"rateHz":0.6,"depthMs":3,"delayMs":20,"mix":0.35}},
        {"type":"normalize","params":{"peakDb":-2}}])"},
    {"Small creature", R"([{"type":"pitchShift","params":{"semitones":6}},{"type":"highpass","params":{"cutoffHz":180}},
        {"type":"normalize","params":{"peakDb":-2}}])"},
    {"Large room", R"([{"type":"reverb","params":{"roomSize":0.75,"damping":0.4,"mix":0.35}},
        {"type":"normalize","params":{"peakDb":-3}}])"},
    {"Muffled", R"([{"type":"lowpass","params":{"cutoffHz":900}},{"type":"gain","params":{"db":-3}}])"},
};

EffectStep parse_step(const nlohmann::json& entry) {
  if (!entry.is_object())
    throw std::invalid_argument("each effect must be an object");
  for (const auto& [key, value] : entry.items()) {
    if (key != "type" && key != "enabled" && key != "params") {
      throw std::invalid_argument("unknown effect field: " + key);
    }
  }
  const auto type = entry.find("type");
  if (type == entry.end() || !type->is_string())
    throw std::invalid_argument("an effect has no type");
  const auto name = type->get<std::string>();
  const auto& specs = effect_specs();
  const auto spec = std::find_if(specs.begin(), specs.end(), [&](const EffectSpec& s) { return name == s.type; });
  if (spec == specs.end())
    throw std::invalid_argument("unknown effect type: " + name);
  EffectStep step{spec->kind, {}};
  for (std::size_t i = 0; i < spec->params.size(); ++i)
    step.values[i] = spec->params[i].fallback;
  const auto params = entry.find("params");
  if (params == entry.end())
    return step;
  if (!params->is_object())
    throw std::invalid_argument(name + ": params must be an object");
  for (const auto& [key, value] : params->items()) {
    std::size_t i = 0;
    while (i < spec->params.size() && key != spec->params[i].key)
      ++i;
    if (i == spec->params.size())
      throw std::invalid_argument(name + ": unknown parameter " + key);
    const auto& param = spec->params[i];
    const double number = value.is_number() ? value.get<double>() : std::nan("");
    if (!(number >= param.min && number <= param.max)) {
      throw std::invalid_argument(name + ": " + key + " is out of range");
    }
    step.values[i] = number;
  }
  return step;
}

}  // namespace

AudioBuffer decode_audio_buffer(std::span<const std::byte> bytes) {
  const SoundPcm sound = decode_sound(bytes);
  if (sound.channels == 0 || sound.sample_rate == 0)
    throw std::invalid_argument("sound has no channels or no rate");
  if (sound.sample_rate > k_max_studio_sample_rate) {
    throw std::invalid_argument("sound sample rate exceeds 384000 Hz");
  }
  AudioBuffer buffer{sound.sample_rate, sound.channels, {}};
  const bool wide = sound.bits_per_sample == 16;
  const std::size_t count = sound.pcm.size() / (wide ? 2u : 1u);
  require_length(buffer, static_cast<double>(count / sound.channels));
  buffer.samples.resize(count - count % sound.channels);
  for (std::size_t i = 0; i < buffer.samples.size(); ++i) {
    if (wide) {
      buffer.samples[i] = sample_of(sound.pcm[i * 2], sound.pcm[i * 2 + 1]);
    } else {
      buffer.samples[i] = (static_cast<int>(std::to_integer<unsigned>(sound.pcm[i])) - 128) / 128.0f;
    }
  }
  return buffer;
}

std::vector<std::byte> encode_audio_buffer(const AudioBuffer& buffer) {
  SoundPcm sound;
  sound.sample_rate = buffer.sample_rate;
  sound.channels = buffer.channels;
  sound.bits_per_sample = 16;
  sound.pcm.resize(buffer.frames() * buffer.channels * 2);
  for (std::size_t i = 0; i < buffer.frames() * buffer.channels; ++i)
    put_sample(sound.pcm, i, buffer.samples[i]);
  return encode_wav(sound);
}

std::string effect_catalog_json() {
  auto effects = nlohmann::json::array();
  for (const auto& spec : effect_specs()) {
    auto params = nlohmann::json::array();
    for (const auto& param : spec.params) {
      params.push_back({{"key", param.key},
                        {"label", param.label},
                        {"min", param.min},
                        {"max", param.max},
                        {"default", param.fallback}});
    }
    effects.push_back({{"type", spec.type}, {"label", spec.label}, {"params", std::move(params)}});
  }
  auto presets = nlohmann::json::array();
  for (const auto& preset : k_presets) {
    presets.push_back({{"name", preset.name}, {"effects", nlohmann::json::parse(preset.effects)}});
  }
  return nlohmann::json{{"effects", std::move(effects)}, {"presets", std::move(presets)}}.dump();
}

std::vector<EffectStep> parse_effect_chain(std::string_view json) {
  const auto root = nlohmann::json::parse(json, nullptr, false);
  if (!root.is_object() || !root.contains("effects") || !root["effects"].is_array()) {
    throw std::invalid_argument("effect chain must be {\"effects\": [...]}");
  }
  const auto& effects = root["effects"];
  if (effects.size() > k_max_effect_steps)
    throw std::invalid_argument("effect chain has more than 32 effects");
  std::vector<EffectStep> chain;
  for (const auto& entry : effects) {
    const EffectStep step = parse_step(entry);
    const auto enabled = entry.find("enabled");
    if (enabled != entry.end() && !enabled->is_boolean())
      throw std::invalid_argument("enabled must be a boolean");
    if (enabled == entry.end() || enabled->get<bool>())
      chain.push_back(step);
  }
  return chain;
}

void apply_effect_chain(AudioBuffer& buffer, std::span<const EffectStep> chain) {
  if (buffer.channels == 0 || buffer.sample_rate == 0)
    return;
  for (const auto& step : chain)
    apply_step(buffer, step, 0);
}

std::vector<std::byte> monitor_effect_chain(std::span<const std::byte> history, std::uint32_t sample_rate,
                                            std::uint64_t first_frame, std::size_t block_frames,
                                            std::span<const EffectStep> chain) {
  if (sample_rate == 0 || history.size() % 2 != 0)
    throw std::invalid_argument("history is not mono 16-bit PCM");
  if (block_frames == 0 || block_frames > sample_rate)
    throw std::invalid_argument("block is empty or over one second");
  AudioBuffer buffer{sample_rate, 1, std::vector<float>(history.size() / 2)};
  require_length(buffer, static_cast<double>(buffer.samples.size()));
  for (std::size_t i = 0; i < buffer.samples.size(); ++i)
    buffer.samples[i] = sample_of(history[i * 2], history[i * 2 + 1]);
  const auto captured = static_cast<std::ptrdiff_t>(buffer.samples.size());
  std::ptrdiff_t lookahead = 0;
  for (const auto& step : chain) {
    if (step.kind == EffectKind::speed || step.kind == EffectKind::normalize)
      continue;
    if (step.kind == EffectKind::pitch_shift && step.values[0] != 0.0) {
      lookahead += static_cast<std::ptrdiff_t>(std::ceil(k_pitch_window_seconds * 0.5 * sample_rate));
    }
    apply_step(buffer, step, first_frame);
  }
  const auto start = captured - lookahead - static_cast<std::ptrdiff_t>(block_frames);
  std::vector<std::byte> out(block_frames * 2);
  for (std::size_t i = 0; i < block_frames; ++i) {
    const auto at = start + static_cast<std::ptrdiff_t>(i);
    if (at >= 0)
      put_sample(out, i, buffer.samples[static_cast<std::size_t>(at)]);
  }
  return out;
}

}  // namespace fo4::audio
