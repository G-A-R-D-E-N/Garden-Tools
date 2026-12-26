#include "fo4/audio/lip_gestures.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <numbers>
#include <stdexcept>
#include <string>

#include "fo4/audio/lip_morph.hpp"
#include "fo4/audio/sound_container.hpp"
#include "lip_align.hpp"

namespace fo4::audio {
namespace {

constexpr std::size_t k_columns = anim::k_face_emotions_slot_count;
constexpr float k_stress_share = 0.75f;
constexpr long k_stress_spacing = 30;
constexpr long k_stress_half = 8;
constexpr float k_stress_brow = 0.4f;
constexpr float k_outer_brow_share = 0.6f;
constexpr long k_question_frames = 20;
constexpr float k_question_brow = 0.5f;
constexpr float k_exclaim_brow = 0.4f;
constexpr long k_pause_frames = 9;
constexpr float k_glance = 0.25f;

std::size_t column_of(std::string_view morph) {
  std::size_t column = 0;
  while (column < k_lip_face_morph_count && lip_face_morph_name(static_cast<std::uint32_t>(column)) != morph) ++column;
  if (column == k_lip_face_morph_count) throw std::logic_error("unknown face morph " + std::string(morph));
  return column;
}

struct Face {
  std::vector<float> weights;
  long frames{0};

  void raise(long frame, std::size_t column, float value) {
    if (frame < 0 || frame >= frames) return;
    float& cell = weights[static_cast<std::size_t>(frame) * k_columns + column];
    cell = std::max(cell, value);
  }

  void bell(long centre, long half, std::size_t column, float peak) {
    for (long frame = centre - half; frame <= centre + half; ++frame) {
      const double phase = std::numbers::pi * static_cast<double>(frame - centre) / static_cast<double>(half + 1);
      raise(frame, column, static_cast<float>(peak * 0.5 * (1.0 + std::cos(phase))));
    }
  }
};

void add_speech(Face& face, const LipAnimation& speech, const anim::FaceEmotions& states, bool female) {
  bool matched = false;
  for (std::uint32_t slot = 0; slot < speech.phoneme_count && slot < k_lip_phoneme_count; ++slot) {
    const std::string wanted = (female ? "Female" : "") + std::string(lip_phoneme_name(slot));
    const auto found = std::find(states.names.begin(), states.names.end(), wanted);
    if (found == states.names.end()) continue;
    matched = true;
    const auto row = states.row(static_cast<std::size_t>(found - states.names.begin()));
    for (std::uint32_t frame = 0; frame < speech.frame_count; ++frame) {
      const float weight = speech.weight(frame, slot);
      if (weight <= 0.0f) continue;
      for (std::size_t column = 0; column < k_columns; ++column) {
        face.weights[frame * k_columns + column] += weight * row[column];
      }
    }
  }
  if (!matched) throw std::invalid_argument("FaceEmotions has no phoneme states for this voice");
}

std::vector<float> loudness_per_frame(std::span<const std::byte> wav_bytes, long frames) {
  const SoundPcm pcm = decode_wav(wav_bytes);
  const std::size_t samples = pcm.pcm.size() / (pcm.bits_per_sample / 8u * pcm.channels);
  const auto window = std::max<std::size_t>(
      1, static_cast<std::size_t>(std::llround(pcm.sample_rate / static_cast<double>(k_lip_frames_per_second))));
  auto rms = align::window_rms(pcm, samples, window);
  rms.resize(static_cast<std::size_t>(frames), 0.0f);
  return rms;
}

void add_brows(Face& face, const std::vector<float>& loudness, std::string_view text, long first, long last) {
  const std::size_t inner[] = {column_of("LMidBrowUp"), column_of("RMidBrowUp")};
  const std::size_t outer[] = {column_of("LBrowOutUp"), column_of("RBrowOutUp")};
  const float peak = *std::max_element(loudness.begin(), loudness.end());
  long next = first;
  for (long frame = first + 1; frame < last; ++frame) {
    const auto at = static_cast<std::size_t>(frame);
    if (frame < next || loudness[at] < peak * k_stress_share) continue;
    if (loudness[at] < loudness[at - 1] || loudness[at] < loudness[at + 1]) continue;
    for (const auto column : inner) face.bell(frame, k_stress_half, column, k_stress_brow);
    for (const auto column : outer) face.bell(frame, k_stress_half, column, k_stress_brow * k_outer_brow_share);
    next = frame + k_stress_spacing;
  }
  const auto end = text.find_last_not_of(" \t\r\n\"')");
  if (end == std::string_view::npos) return;
  if (text[end] == '?') {
    for (long frame = std::max(first, last - k_question_frames); frame <= last; ++frame) {
      const float rise = static_cast<float>(frame - (last - k_question_frames)) / static_cast<float>(k_question_frames);
      for (const auto column : inner) face.raise(frame, column, k_question_brow * rise);
      for (const auto column : outer) face.raise(frame, column, k_question_brow * rise);
    }
  } else if (text[end] == '!') {
    for (const auto column : {column_of("LMidBrowDn"), column_of("RMidBrowDn")}) {
      for (long frame = first; frame <= last; ++frame) face.raise(frame, column, k_exclaim_brow);
    }
  }
}

}  // namespace

std::vector<std::byte> write_gesture_lip(const LipAnimation& speech, const anim::FaceEmotions& states,
                                         std::span<const std::byte> wav_bytes, std::string_view text, bool female) {
  if (speech.frame_count == 0 || speech.weights.size() != std::size_t{speech.frame_count} * speech.slot_count()) {
    throw std::invalid_argument("lip animation has no frames");
  }
  Face face{std::vector<float>(std::size_t{speech.frame_count} * k_columns, 0.0f), static_cast<long>(speech.frame_count)};
  add_speech(face, speech, states, female);

  const auto silent = [&](long frame) {
    return speech.weight(static_cast<std::uint32_t>(frame), phoneme_slot::SIL) >= 1.0f;
  };
  long first = 0;
  long last = face.frames - 1;
  while (first < last && silent(first)) ++first;
  while (last > first && silent(last)) --last;
  add_brows(face, loudness_per_frame(wav_bytes, face.frames), text, first, last);

  bool left = true;
  for (long frame = first; frame <= last; ++frame) {
    if (!silent(frame)) continue;
    long end = frame;
    while (end < last && silent(end + 1)) ++end;
    if (end - frame + 1 >= k_pause_frames) {
      const auto column = left ? k_lip_column_look_left : k_lip_column_look_right;
      face.bell((frame + end) / 2, (end - frame) / 2, column, k_glance);
      left = !left;
    }
    frame = end;
  }

  for (float& weight : face.weights) weight = std::clamp(weight, 0.0f, 1.0f);
  const std::size_t grid_bytes = face.weights.size() * sizeof(float);
  std::vector<std::byte> out{std::byte{'T'}, std::byte{'O'}, std::byte{'M'}, std::byte{'3'}};
  const auto put = [&](std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) out.push_back(static_cast<std::byte>((value >> shift) & 0xFFu));
  };
  put(static_cast<std::uint32_t>(13 + grid_bytes));
  put(12);
  put(speech.frame_count);
  put(0);
  put(static_cast<std::uint32_t>(k_columns));
  out.resize(out.size() + grid_bytes);
  std::memcpy(out.data() + out.size() - grid_bytes, face.weights.data(), grid_bytes);
  return out;
}

}  // namespace fo4::audio
