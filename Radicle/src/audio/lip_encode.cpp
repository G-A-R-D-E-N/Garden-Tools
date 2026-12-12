#include "fo4/audio/lip_encode.hpp"

#include "fo4/audio/english_phonemes.hpp"
#include "fo4/core/error.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace fo4::audio {
namespace {

using namespace phoneme_slot;

constexpr std::uint32_t SHORTSIL = 41;
constexpr std::int32_t k_lead_frames = 4;
constexpr std::int32_t k_tail_frames = 10;
constexpr std::int32_t k_extra_frames = 15;
constexpr float k_vowel_weight = 2.0f;
constexpr float k_consonant_weight = 1.0f;
constexpr float k_floor = 0.001f;

struct Item {
  std::uint32_t slot{SIL};
  float weight{1.0f};
};

void push(std::vector<Item>& items, std::uint32_t slot) {
  const bool vowel = slot <= AX;
  items.push_back({slot, vowel ? k_vowel_weight : k_consonant_weight});
}

void add_word(std::vector<Item>& items, std::string_view word) {
  std::vector<std::uint32_t> slots;
  append_english_word(word, slots);
  for (const auto slot : slots) push(items, slot);
}

std::vector<Item> phoneme_items(std::string_view text) {
  std::vector<Item> items;
  items.push_back({SIL, 1.0f});
  std::string word;
  const auto flush_word = [&] {
    if (!word.empty()) add_word(items, word);
    word.clear();
  };
  const auto gap = [&](std::uint32_t slot, float weight) {
    if (items.empty() || items.back().slot == SIL || items.back().slot == SHORTSIL) return;
    items.push_back({slot, weight});
  };
  for (const char raw : text) {
    const auto c = static_cast<unsigned char>(raw);
    if (std::isalpha(c) != 0) {
      word.push_back(static_cast<char>(std::tolower(c)));
    } else if (raw == '\'') {
      continue;
    } else if (raw == '.' || raw == '!' || raw == '?') {
      flush_word();
      gap(SIL, 2.0f);
    } else if (raw == ',' || raw == ';' || raw == ':') {
      flush_word();
      gap(SHORTSIL, 1.2f);
    } else if (std::isspace(c) != 0) {
      flush_word();
      gap(SHORTSIL, 0.5f);
    } else if (std::isdigit(c) != 0) {
      flush_word();
      add_word(items, std::string_view(&raw, 1));
    } else {
      flush_word();
    }
  }
  flush_word();
  if (items.back().slot != SIL) items.push_back({SIL, 1.5f});
  return items;
}

}  // namespace

std::vector<std::byte> encode_lip(const LipAnimation& lip) {
  const auto expected_modifiers = (lip.flags & k_lip_flag_has_modifiers) != 0 ? k_lip_modifier_count : 0u;
  if (lip.modifier_count != expected_modifiers || lip.phoneme_count == 0) {
    throw parse_error(0, "lip modifier count does not match its flags");
  }
  const auto slots = static_cast<std::size_t>(lip.slot_count());
  const auto cells = static_cast<std::size_t>(lip.frame_count) * slots;
  if (lip.frame_count == 0 || lip.weights.size() != cells) {
    throw parse_error(0, "lip weight grid does not match its frame count");
  }
  LipAnimation compressed = lip;
  compressed.flags |= k_lip_flag_compressed;
  return write_lip(compressed);
}

LipAnimation generate_lip(std::string_view text, double duration_seconds) {
  if (!(duration_seconds > 0.0) || duration_seconds > k_lip_max_generated_seconds) {
    throw parse_error(0, "lip duration must be between 0 and 600 seconds");
  }
  LipAnimation lip;
  lip.frame_count = static_cast<std::uint32_t>(std::lround(duration_seconds * k_lip_frames_per_second)) +
                    static_cast<std::uint32_t>(k_extra_frames);
  lip.preroll_frames = k_lip_default_preroll;
  lip.phoneme_count = k_lip_default_phoneme_count;
  lip.modifier_count = k_lip_modifier_count;
  lip.flags = k_lip_default_flags;
  const auto slots = static_cast<std::size_t>(lip.slot_count());
  lip.weights.assign(static_cast<std::size_t>(lip.frame_count) * slots, 0.0f);

  const auto items = phoneme_items(text);
  float total = 0.0f;
  for (const auto& item : items) total += item.weight;
  const auto span = std::max(1.0f, static_cast<float>(lip.frame_count) - k_lead_frames - k_tail_frames);
  float cumulative = 0.0f;
  for (const auto& item : items) {
    const float share = span * item.weight / total;
    const float center = k_lead_frames + span * (cumulative + item.weight * 0.5f) / total;
    cumulative += item.weight;
    const float half = std::max(3.0f, 1.5f * share);
    const auto first = static_cast<std::int64_t>(std::floor(center - half));
    const auto last = static_cast<std::int64_t>(std::ceil(center + half));
    for (auto frame = std::max<std::int64_t>(first, 0);
         frame <= last && frame < static_cast<std::int64_t>(lip.frame_count); ++frame) {
      const float distance = std::fabs(static_cast<float>(frame) - center);
      if (distance >= half) continue;
      const float value = 0.5f * (1.0f + std::cos(3.14159265f * distance / half));
      auto& cell = lip.weights[static_cast<std::size_t>(frame) * slots + item.slot];
      cell = std::max(cell, value);
    }
  }
  for (auto& weight : lip.weights) {
    if (weight < k_floor) weight = 0.0f;
  }
  return lip;
}

double wav_duration_seconds(std::span<const std::byte> wav) {
  const auto u16 = [&](std::size_t at) {
    return static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(wav[at])) |
           (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(wav[at + 1])) << 8u);
  };
  const auto u32 = [&](std::size_t at) { return u16(at) | (u16(at + 2) << 16u); };
  const auto tag = [&](std::size_t at, const char* text) {
    return std::memcmp(wav.data() + at, text, 4) == 0;
  };
  if (wav.size() < 12 || !tag(0, "RIFF") || !tag(8, "WAVE")) {
    throw parse_error(0, "audio is not a RIFF/WAVE file");
  }
  std::uint32_t bytes_per_second = 0;
  std::size_t at = 12;
  while (at + 8 <= wav.size()) {
    const std::size_t size = u32(at + 4);
    if (tag(at, "fmt ") && size >= 12 && at + 8 + 12 <= wav.size()) {
      bytes_per_second = u32(at + 8 + 8);
    } else if (tag(at, "data")) {
      if (bytes_per_second == 0) throw parse_error(at, "WAVE data chunk comes before its fmt chunk");
      const auto available = std::min<std::size_t>(size, wav.size() - at - 8);
      return static_cast<double>(available) / static_cast<double>(bytes_per_second);
    }
    at += 8 + size + (size & 1u);
  }
  throw parse_error(at, "WAVE file has no data chunk");
}

}  // namespace fo4::audio
