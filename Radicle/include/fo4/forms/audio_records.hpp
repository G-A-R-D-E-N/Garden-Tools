#pragma once

#include "fo4/forms/typed_record_common.hpp"

#include <array>
#include <variant>
#include <vector>

namespace fo4::forms {

struct OverdriveEffect {
  float input_gain{0.0F};
  float output_gain{0.0F};
  float upper_threshold{0.0F};
  float lower_threshold{0.0F};

  friend bool operator==(const OverdriveEffect&, const OverdriveEffect&) = default;
};

struct StateVariableFilterEffect {
  float center_frequency{0.0F};
  float q_value{0.0F};
  std::uint32_t filter_mode{0};

  friend bool operator==(const StateVariableFilterEffect&, const StateVariableFilterEffect&) = default;
};

struct DelayEffect {
  float feedback_percent{0.0F};
  float wet_mix_percent{0.0F};
  std::uint32_t delay_ms{0};

  friend bool operator==(const DelayEffect&, const DelayEffect&) = default;
};

struct AudioEffect {
  std::uint32_t enabled{0};
  std::variant<OverdriveEffect, StateVariableFilterEffect, DelayEffect> values;

  friend bool operator==(const AudioEffect&, const AudioEffect&) = default;
};

struct AudioEffectChain {
  std::string editor_id;
  std::vector<AudioEffect> effects;
};

struct SoundOutputFlags {
  std::uint8_t flags{0};
  std::array<std::uint8_t, 2> unknown{};
  std::uint8_t reverb_send_percent{0};

  friend bool operator==(const SoundOutputFlags&, const SoundOutputFlags&) = default;
};

struct OutputChannel {
  std::uint8_t front_left{0};
  std::uint8_t front_right{0};
  std::uint8_t center{0};
  std::uint8_t lfe{0};
  std::uint8_t rear_left{0};
  std::uint8_t rear_right{0};
  std::uint8_t side_left{0};
  std::uint8_t side_right{0};

  friend bool operator==(const OutputChannel&, const OutputChannel&) = default;
};

struct DynamicAttenuation {
  float fade_in_start{0.0F};
  float fade_in_end{0.0F};
  float fade_out_start{0.0F};
  float fade_out_end{0.0F};
  std::array<std::uint8_t, 4> fade_in_curve{};
  std::array<std::uint8_t, 4> fade_out_curve{};
};

struct SoundOutputModel {
  std::string editor_id;
  std::optional<SoundOutputFlags> data;
  std::optional<std::uint32_t> type;
  std::optional<std::int16_t> static_attenuation;
  std::optional<std::array<OutputChannel, 3>> output_channels;
  std::optional<DynamicAttenuation> dynamic_attenuation;
  std::optional<FormKey> effect_chain;
};

struct CategoryMultiplier {
  FormKey category;
  float multiplier{0.0F};
};

struct AudioCategorySnapshot {
  std::string editor_id;
  std::optional<std::uint16_t> priority;
  std::vector<CategoryMultiplier> multipliers;
};

struct AnimationSound {
  FormKey sound;
  std::string action;

  friend bool operator==(const AnimationSound&, const AnimationSound&) = default;
};

struct AnimationSoundTagSet {
  std::string editor_id;
  std::vector<AnimationSound> sounds;
};

AudioEffectChain decode_audio_effect_chain(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_audio_effect_chain(const Plugin& plugin, const AudioEffectChain& value);

SoundOutputModel decode_sound_output_model(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_sound_output_model(const Plugin& plugin, const SoundOutputModel& value);

AudioCategorySnapshot decode_audio_category_snapshot(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_audio_category_snapshot(const Plugin& plugin, const AudioCategorySnapshot& value);

AnimationSoundTagSet decode_animation_sound_tag_set(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_animation_sound_tag_set(const Plugin& plugin, const AnimationSoundTagSet& value);

}  // namespace fo4::forms
