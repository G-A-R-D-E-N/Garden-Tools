#include "lip_align.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace fo4::audio::align {
namespace {

using namespace phoneme_slot;

constexpr std::uint32_t k_vowel_slots = 16;
constexpr std::uint32_t k_flap_slot = 42;
constexpr std::size_t k_max_cells = 4'000'000;
constexpr double k_drift_cost_per_second = 5.0;
constexpr float k_hiss_crossings = 0.25f;
constexpr float k_closure_leak = 0.2f;

template <std::size_t Size>
bool one_of(std::uint32_t slot, const std::array<std::uint32_t, Size>& slots) {
  return std::find(slots.begin(), slots.end(), slot) != slots.end();
}

bool closes_lips(std::uint32_t slot) { return one_of(slot, std::array{M, B, P, F, V}); }
bool rounds_lips(std::uint32_t slot) { return one_of(slot, std::array{UW, UH, OW, OY, AW, W, SH, CH, ZH, JH}); }

struct Sound {
  float energy;
  float hiss;
};

Sound expected_sound(std::uint32_t slot) {
  if (slot < k_vowel_slots) return {0.8f, 0.1f};
  if (one_of(slot, std::array{S, SH, F, Th, CH, HH})) return {0.25f, 0.9f};
  if (one_of(slot, std::array{Z, ZH, V, DH, JH})) return {0.4f, 0.5f};
  if (one_of(slot, std::array{B, D, G, P, T, K, k_flap_slot})) return {0.15f, 0.4f};
  return {0.5f, 0.1f};
}

float sample_at(const SoundPcm& pcm, std::size_t index) {
  if (pcm.bits_per_sample == 8) return (static_cast<int>(std::to_integer<unsigned>(pcm.pcm[index])) - 128) / 128.0f;
  const std::size_t at = index * 2;
  const unsigned raw = std::to_integer<unsigned>(pcm.pcm[at]) | (std::to_integer<unsigned>(pcm.pcm[at + 1]) << 8u);
  return static_cast<std::int16_t>(static_cast<std::uint16_t>(raw)) / 32768.0f;
}

double mono_at(const SoundPcm& pcm, std::size_t frame) {
  double mono = 0.0;
  for (std::size_t channel = 0; channel < pcm.channels; ++channel) mono += sample_at(pcm, frame * pcm.channels + channel);
  return mono / pcm.channels;
}

}  // namespace

std::vector<float> window_rms(const SoundPcm& pcm, std::size_t frames, std::size_t window) {
  std::vector<float> rms;
  for (std::size_t first = 0; first < frames; first += window) {
    const std::size_t last = std::min(frames, first + window);
    double sum = 0.0;
    for (std::size_t frame = first; frame < last; ++frame) {
      const double mono = mono_at(pcm, frame);
      sum += mono * mono;
    }
    rms.push_back(static_cast<float>(std::sqrt(sum / static_cast<double>(last - first))));
  }
  return rms;
}

std::vector<Window> window_features(const SoundPcm& pcm, std::size_t frames, std::size_t window,
                                    std::span<const std::size_t> picked) {
  const auto rms = window_rms(pcm, frames, window);
  float peak = 0.0f;
  for (const auto index : picked) peak = std::max(peak, rms[index]);
  std::vector<Window> out;
  out.reserve(picked.size());
  for (const auto index : picked) {
    const std::size_t first = index * window;
    const std::size_t last = std::min(frames, first + window);
    std::size_t changes = 0;
    bool negative = mono_at(pcm, first) < 0.0;
    for (std::size_t frame = first + 1; frame < last; ++frame) {
      const bool below = mono_at(pcm, frame) < 0.0;
      changes += below != negative ? 1u : 0u;
      negative = below;
    }
    out.push_back({peak > 0.0f ? rms[index] / peak : 0.0f,
                   static_cast<float>(changes) / static_cast<float>(std::max<std::size_t>(1, last - first - 1))});
  }
  return out;
}

std::vector<std::size_t> align_phonemes(std::span<const std::uint32_t> phonemes, std::span<const Window> windows,
                                        double window_seconds) {
  const std::size_t count = phonemes.size();
  const std::size_t length = windows.size();
  if (count == 0 || length < count || length > k_max_cells / count) return {};
  std::vector<double> edges{0.0};
  for (const auto slot : phonemes) edges.push_back(edges.back() + (slot < k_vowel_slots ? 2.0 : 1.0));
  const double scale = static_cast<double>(length) * window_seconds / edges.back();
  const auto cost = [&](std::size_t p, std::size_t w) {
    const Sound wanted = expected_sound(phonemes[p]);
    const float hiss = std::min(1.0f, windows[w].crossings / k_hiss_crossings);
    const double mismatch = std::abs(windows[w].energy - wanted.energy) + std::abs(hiss - wanted.hiss);
    const double t = (static_cast<double>(w) + 0.5) * window_seconds;
    const double drift = std::max({0.0, edges[p] * scale - t, t - edges[p + 1] * scale});
    return mismatch + k_drift_cost_per_second * drift;
  };

  std::vector<double> total(count, std::numeric_limits<double>::infinity());
  std::vector<bool> advanced(count * length, false);
  total[0] = cost(0, 0);
  for (std::size_t w = 1; w < length; ++w) {
    for (std::size_t p = std::min(count - 1, w) + 1; p-- > 0;) {
      const bool step = p > 0 && total[p - 1] < total[p];
      advanced[w * count + p] = step;
      total[p] = cost(p, w) + (step ? total[p - 1] : total[p]);
    }
  }

  std::vector<std::size_t> boundaries(count + 1, 0);
  boundaries[count] = length;
  std::size_t p = count - 1;
  for (std::size_t w = length - 1; w > 0 && p > 0; --w) {
    if (!advanced[w * count + p]) continue;
    boundaries[p] = w;
    --p;
  }
  return boundaries;
}

std::pair<long, long> ramp_frames(std::uint32_t slot) { return rounds_lips(slot) ? std::pair{3L, 1L} : std::pair{1L, 1L}; }

void close_lips(LipAnimation& lip) {
  const std::size_t slots = lip.slot_count();
  for (std::size_t frame = 0; frame < lip.frame_count; ++frame) {
    float* row = lip.weights.data() + frame * slots;
    bool closed = false;
    for (std::uint32_t slot = 0; slot < lip.phoneme_count; ++slot) closed = closed || (closes_lips(slot) && row[slot] == 1.0f);
    if (!closed) continue;
    for (std::uint32_t slot = 0; slot < lip.phoneme_count; ++slot) {
      if (slot != SIL && !closes_lips(slot)) row[slot] = std::min(row[slot], k_closure_leak);
    }
  }
}

}  // namespace fo4::audio::align
