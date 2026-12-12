#include "fo4/audio/lip_generate.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <utility>

#include "fo4/audio/english_phonemes.hpp"
#include "fo4/audio/lip_morph.hpp"
#include "fo4/audio/sound_pcm.hpp"

namespace fo4::audio {
namespace {

using namespace phoneme_slot;
using Slots = std::vector<std::uint32_t>;

constexpr double k_window_seconds = 0.01;
constexpr float k_min_peak_rms = 0.004f;
constexpr float k_voiced_fraction = 0.1f;
constexpr std::size_t k_join_windows = 8;
constexpr std::size_t k_min_voiced_windows = 3;
constexpr std::uint32_t k_vowel_slots = 16;
constexpr std::size_t k_max_lip_frames = 65535;
constexpr std::uint32_t k_lip_flags = k_lip_flag_compressed | k_lip_flag_has_modifiers | k_lip_flag_variable_targets;

struct Segment {
  double start;
  double end;
};

float sample_at(const SoundPcm& pcm, std::size_t index) {
  if (pcm.bits_per_sample == 8) return (static_cast<int>(std::to_integer<unsigned>(pcm.pcm[index])) - 128) / 128.0f;
  const std::size_t at = index * 2;
  const unsigned raw = std::to_integer<unsigned>(pcm.pcm[at]) | (std::to_integer<unsigned>(pcm.pcm[at + 1]) << 8u);
  return static_cast<std::int16_t>(static_cast<std::uint16_t>(raw)) / 32768.0f;
}

std::vector<float> window_rms(const SoundPcm& pcm, std::size_t frames, std::size_t window) {
  std::vector<float> rms;
  for (std::size_t first = 0; first < frames; first += window) {
    const std::size_t last = std::min(frames, first + window);
    double sum = 0.0;
    for (std::size_t frame = first; frame < last; ++frame) {
      double mono = 0.0;
      for (std::size_t channel = 0; channel < pcm.channels; ++channel) mono += sample_at(pcm, frame * pcm.channels + channel);
      mono /= pcm.channels;
      sum += mono * mono;
    }
    rms.push_back(static_cast<float>(std::sqrt(sum / static_cast<double>(last - first))));
  }
  return rms;
}

std::vector<Segment> voiced_segments(const std::vector<float>& rms, double hop, double duration) {
  const float peak = rms.empty() ? 0.0f : *std::max_element(rms.begin(), rms.end());
  if (peak < k_min_peak_rms) return {};
  const float threshold = std::max(peak * k_voiced_fraction, k_min_peak_rms / 2.0f);

  std::vector<std::pair<std::size_t, std::size_t>> runs;
  for (std::size_t i = 0; i < rms.size(); ++i) {
    if (rms[i] <= threshold) continue;
    if (!runs.empty() && i - runs.back().second < k_join_windows) {
      runs.back().second = i + 1;
    } else {
      runs.emplace_back(i, i + 1);
    }
  }
  std::vector<Segment> segments;
  for (const auto& [begin, end] : runs) {
    if (end - begin < k_min_voiced_windows) continue;
    segments.push_back({static_cast<double>(begin) * hop, std::min(static_cast<double>(end) * hop, duration)});
  }
  return segments;
}

double phoneme_weight(std::uint32_t slot) { return slot < k_vowel_slots ? 2.0 : 1.0; }

}  // namespace

std::expected<LipAnimation, std::string> generate_lip(std::span<const std::byte> wav_bytes, std::string_view text) {
  SoundPcm pcm;
  try {
    pcm = decode_wav(wav_bytes);
  } catch (const std::exception& error) {
    return std::unexpected(std::string(error.what()));
  }
  const Slots phonemes = english_phoneme_slots(text);
  if (phonemes.empty()) return std::unexpected(std::string("the dialogue text has no words to speak"));

  const std::size_t bytes_per_sample = pcm.bits_per_sample / 8u;
  const std::size_t frames = pcm.pcm.size() / (bytes_per_sample * pcm.channels);
  const double duration = static_cast<double>(frames) / pcm.sample_rate;
  const std::size_t window = std::max<std::size_t>(1, static_cast<std::size_t>(std::llround(pcm.sample_rate * k_window_seconds)));
  const double hop = static_cast<double>(window) / pcm.sample_rate;
  const auto segments = voiced_segments(window_rms(pcm, frames, window), hop, duration);
  if (segments.empty()) return std::unexpected(std::string("the audio holds no speech above the noise floor"));

  const double fps = k_lip_frames_per_second;
  const std::size_t frame_count = std::max<std::size_t>(1, static_cast<std::size_t>(std::ceil(duration * fps)));
  if (frame_count > k_max_lip_frames) return std::unexpected(std::string("the audio is too long for one lip file"));

  LipAnimation lip;
  lip.frame_count = static_cast<std::uint32_t>(frame_count);
  lip.phoneme_count = k_lip_phoneme_count;
  lip.modifier_count = k_lip_modifier_count;
  lip.flags = k_lip_flags;
  const std::size_t slot_count = lip.slot_count();
  lip.weights.assign(frame_count * slot_count, 0.0f);

  const auto segment_of = [&](double t) -> const Segment* {
    for (const auto& segment : segments) {
      if (t >= segment.start && t < segment.end) return &segment;
    }
    return nullptr;
  };
  for (std::size_t frame = 0; frame < frame_count; ++frame) {
    if (segment_of(static_cast<double>(frame) / fps) == nullptr) lip.weights[frame * slot_count + SIL] = 1.0f;
  }

  std::vector<double> offsets;
  double voiced_total = 0.0;
  for (const auto& segment : segments) {
    offsets.push_back(voiced_total);
    voiced_total += segment.end - segment.start;
  }
  double weight_total = 0.0;
  for (const auto slot : phonemes) weight_total += phoneme_weight(slot);

  const auto set_weight = [&](long frame, std::uint32_t slot, float weight) {
    if (frame < 0 || static_cast<std::size_t>(frame) >= frame_count) return;
    float& cell = lip.weights[static_cast<std::size_t>(frame) * slot_count + slot];
    cell = std::max(cell, weight);
  };

  double done = 0.0;
  for (const auto slot : phonemes) {
    const double a = voiced_total * done / weight_total;
    done += phoneme_weight(slot);
    const double b = voiced_total * done / weight_total;
    const double mid = (a + b) / 2.0;
    std::size_t k = 0;
    while (k + 1 < segments.size() && offsets[k + 1] <= mid) ++k;
    const Segment& segment = segments[k];
    const double length = segment.end - segment.start;
    const double start = segment.start + std::max(a, offsets[k]) - offsets[k];
    const double end = std::max(start, segment.start + std::min(b, offsets[k] + length) - offsets[k]);

    const long first = static_cast<long>(std::ceil(start * fps));
    const long last = static_cast<long>(std::floor(end * fps));
    const auto inside = [&](long frame) {
      const double t = static_cast<double>(frame) / fps;
      return t >= segment.start && t < segment.end;
    };
    bool placed = false;
    for (long frame = first; frame <= last; ++frame) {
      if (!inside(frame)) continue;
      set_weight(frame, slot, 1.0f);
      placed = true;
    }
    if (!placed) {
      set_weight(static_cast<long>(std::llround((start + end) / 2.0 * fps)), slot, 1.0f);
      continue;
    }
    for (const long frame : {first - 1, last + 1}) {
      if (inside(frame)) set_weight(frame, slot, 0.5f);
    }
  }
  return lip;
}

}  // namespace fo4::audio
