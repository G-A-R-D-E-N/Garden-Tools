#include "fo4/audio/lip_file.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <utility>

#include "fo4/audio/lip_morph.hpp"
#include "fo4/audio/sound_container.hpp"
#include "lip_align.hpp"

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

std::expected<LipAnimation, std::string> generate_lip(std::span<const std::byte> wav_bytes, std::string_view text,
                                                      const Pronunciations* pronunciations) {
  SoundPcm pcm;
  try {
    pcm = decode_wav(wav_bytes);
  } catch (const std::exception& error) {
    return std::unexpected(std::string(error.what()));
  }
  const Slots phonemes = english_phoneme_slots(text, pronunciations);
  if (phonemes.empty()) return std::unexpected(std::string("the dialogue text has no words to speak"));

  const std::size_t bytes_per_sample = pcm.bits_per_sample / 8u;
  const std::size_t frames = pcm.pcm.size() / (bytes_per_sample * pcm.channels);
  const double duration = static_cast<double>(frames) / pcm.sample_rate;
  const std::size_t window = std::max<std::size_t>(1, static_cast<std::size_t>(std::llround(pcm.sample_rate * k_window_seconds)));
  const double hop = static_cast<double>(window) / pcm.sample_rate;
  const auto segments = voiced_segments(align::window_rms(pcm, frames, window), hop, duration);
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
  std::vector<std::size_t> spoken_windows;
  double voiced_total = 0.0;
  for (const auto& segment : segments) {
    offsets.push_back(voiced_total);
    voiced_total += segment.end - segment.start;
    const auto first = static_cast<std::size_t>(std::llround(segment.start / hop));
    const auto last = static_cast<std::size_t>(std::llround(std::ceil(segment.end / hop - 1e-6)));
    for (std::size_t index = first; index < last; ++index) spoken_windows.push_back(index);
  }
  const auto aligned =
      align::align_phonemes(phonemes, align::window_features(pcm, frames, window, spoken_windows), hop);
  double weight_total = 0.0;
  for (const auto slot : phonemes) weight_total += phoneme_weight(slot);

  const auto set_weight = [&](long frame, std::uint32_t slot, float weight) {
    if (frame < 0 || static_cast<std::size_t>(frame) >= frame_count) return;
    float& cell = lip.weights[static_cast<std::size_t>(frame) * slot_count + slot];
    cell = std::max(cell, weight);
  };

  double done = 0.0;
  for (std::size_t i = 0; i < phonemes.size(); ++i) {
    const auto slot = phonemes[i];
    double a = voiced_total * done / weight_total;
    done += phoneme_weight(slot);
    double b = voiced_total * done / weight_total;
    if (!aligned.empty()) {
      a = std::min(voiced_total, static_cast<double>(aligned[i]) * hop);
      b = std::min(voiced_total, static_cast<double>(aligned[i + 1]) * hop);
    }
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
      auto nearest = static_cast<long>(std::llround((start + end) / 2.0 * fps));
      while (nearest > 0 && static_cast<double>(nearest) / fps >= segment.end) --nearest;
      if (static_cast<double>(nearest) / fps < segment.start && inside(nearest + 1)) ++nearest;
      set_weight(nearest, slot, 1.0f);
      continue;
    }
    const auto [lead, trail] = align::ramp_frames(slot);
    for (long step = 1; step <= lead; ++step) {
      if (inside(first - step)) {
        set_weight(first - step, slot, static_cast<float>(lead - step + 1) / static_cast<float>(lead + 1));
      }
    }
    for (long step = 1; step <= trail; ++step) {
      if (inside(last + step)) {
        set_weight(last + step, slot, static_cast<float>(trail - step + 1) / static_cast<float>(trail + 1));
      }
    }
  }
  align::close_lips(lip);
  return lip;
}

}  // namespace fo4::audio
