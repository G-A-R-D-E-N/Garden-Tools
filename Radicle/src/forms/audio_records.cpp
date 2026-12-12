#include "fo4/forms/audio_records.hpp"

#include "typed_record_io.hpp"

#include <algorithm>

namespace fo4::forms {
namespace {

constexpr std::uint32_t k_overdrive_type = 0x864804BE;
constexpr std::uint32_t k_state_variable_filter_type = 0xEF575F7F;
constexpr std::uint32_t k_delay_type = 0x18837B4F;

}  // namespace

AudioEffectChain decode_audio_effect_chain(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "AECH"};
  AudioEffectChain out;
  out.editor_id = p.editor_id();
  while (p.at("KNAM")) {
    const auto type = p.u32(p.take());
    const auto& dnam = p.require("DNAM");
    AudioEffect effect;
    if (type == k_overdrive_type) {
      const auto data = p.sized(dnam, 20);
      effect.enabled = fo4::binary::checked::read_u32(data, 0);
      effect.values = OverdriveEffect{fo4::binary::checked::read_f32(data, 4), fo4::binary::checked::read_f32(data, 8),
                                      fo4::binary::checked::read_f32(data, 12),
                                      fo4::binary::checked::read_f32(data, 16)};
    } else if (type == k_state_variable_filter_type) {
      const auto data = p.sized(dnam, 16);
      effect.enabled = fo4::binary::checked::read_u32(data, 0);
      effect.values = StateVariableFilterEffect{fo4::binary::checked::read_f32(data, 4),
                                                fo4::binary::checked::read_f32(data, 8),
                                                fo4::binary::checked::read_u32(data, 12)};
    } else if (type == k_delay_type) {
      const auto data = p.sized(dnam, 16);
      effect.enabled = fo4::binary::checked::read_u32(data, 0);
      effect.values = DelayEffect{fo4::binary::checked::read_f32(data, 4), fo4::binary::checked::read_f32(data, 8),
                                  fo4::binary::checked::read_u32(data, 12)};
    } else {
      p.fail("KNAM is not a known audio effect type");
    }
    out.effects.push_back(std::move(effect));
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_audio_effect_chain(const Plugin& plugin, const AudioEffectChain& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  for (const auto& effect : value.effects) {
    tio::Out data;
    data.u32(effect.enabled);
    if (const auto* overdrive = std::get_if<OverdriveEffect>(&effect.values)) {
      b.add_u32("KNAM", k_overdrive_type);
      data.f32(overdrive->input_gain).f32(overdrive->output_gain);
      data.f32(overdrive->upper_threshold).f32(overdrive->lower_threshold);
    } else if (const auto* filter = std::get_if<StateVariableFilterEffect>(&effect.values)) {
      b.add_u32("KNAM", k_state_variable_filter_type);
      data.f32(filter->center_frequency).f32(filter->q_value).u32(filter->filter_mode);
    } else {
      const auto& delay = std::get<DelayEffect>(effect.values);
      b.add_u32("KNAM", k_delay_type);
      data.f32(delay.feedback_percent).f32(delay.wet_mix_percent).u32(delay.delay_ms);
    }
    b.add("DNAM", data.take());
  }
  return b.take();
}

SoundOutputModel decode_sound_output_model(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "SOPM"};
  SoundOutputModel out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("NAM1")) {
    const auto data = p.sized(*sub, 4);
    out.data = SoundOutputFlags{tio::byte_at(data, 0), {tio::byte_at(data, 1), tio::byte_at(data, 2)},
                                tio::byte_at(data, 3)};
  }
  if (const auto* sub = p.take_if("MNAM")) out.type = p.u32(*sub);
  if (const auto* sub = p.take_if("VNAM")) out.static_attenuation = static_cast<std::int16_t>(p.u16(*sub));
  if (const auto* sub = p.take_if("ONAM")) {
    const auto data = p.sized(*sub, 24);
    std::array<OutputChannel, 3> channels{};
    for (std::size_t i = 0; i < channels.size(); ++i) {
      const auto at = [&](std::size_t n) { return tio::byte_at(data, i * 8 + n); };
      channels[i] = OutputChannel{at(0), at(1), at(2), at(3), at(4), at(5), at(6), at(7)};
    }
    out.output_channels = channels;
  }
  if (const auto* sub = p.take_if("ATTN")) {
    const auto data = p.sized(*sub, 24);
    DynamicAttenuation attenuation;
    attenuation.fade_in_start = fo4::binary::checked::read_f32(data, 0);
    attenuation.fade_in_end = fo4::binary::checked::read_f32(data, 4);
    attenuation.fade_out_start = fo4::binary::checked::read_f32(data, 8);
    attenuation.fade_out_end = fo4::binary::checked::read_f32(data, 12);
    for (std::size_t i = 0; i < 4; ++i) {
      attenuation.fade_in_curve[i] = tio::byte_at(data, 16 + i);
      attenuation.fade_out_curve[i] = tio::byte_at(data, 20 + i);
    }
    out.dynamic_attenuation = attenuation;
  }
  if (const auto* sub = p.take_if("ENAM")) out.effect_chain = p.link(*sub);
  p.finish();
  return out;
}

std::vector<Subrecord> encode_sound_output_model(const Plugin& plugin, const SoundOutputModel& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.data) {
    b.add("NAM1", tio::Out{}
                      .u8(value.data->flags)
                      .u8(value.data->unknown[0])
                      .u8(value.data->unknown[1])
                      .u8(value.data->reverb_send_percent)
                      .take());
  }
  if (value.type) b.add_u32("MNAM", *value.type);
  if (value.static_attenuation) b.add("VNAM", tio::Out{}.i16(*value.static_attenuation).take());
  if (value.output_channels) {
    tio::Out out;
    for (const auto& c : *value.output_channels) {
      out.u8(c.front_left).u8(c.front_right).u8(c.center).u8(c.lfe);
      out.u8(c.rear_left).u8(c.rear_right).u8(c.side_left).u8(c.side_right);
    }
    b.add("ONAM", out.take());
  }
  if (value.dynamic_attenuation) {
    const auto& a = *value.dynamic_attenuation;
    tio::Out out;
    out.f32(a.fade_in_start).f32(a.fade_in_end).f32(a.fade_out_start).f32(a.fade_out_end);
    for (const auto byte : a.fade_in_curve) out.u8(byte);
    for (const auto byte : a.fade_out_curve) out.u8(byte);
    b.add("ATTN", out.take());
  }
  if (value.effect_chain) b.add_link("ENAM", *value.effect_chain);
  return b.take();
}

AudioCategorySnapshot decode_audio_category_snapshot(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "SCSN"};
  AudioCategorySnapshot out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("PNAM")) out.priority = p.u16(*sub);
  while (p.at("CNAM")) {
    const auto data = p.sized(p.take(), 8);
    out.multipliers.push_back({p.link_at(data, 0), fo4::binary::checked::read_f32(data, 4)});
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_audio_category_snapshot(const Plugin& plugin, const AudioCategorySnapshot& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.priority) b.add("PNAM", tio::Out{}.u16(*value.priority).take());
  for (const auto& entry : value.multipliers) {
    b.add("CNAM", tio::Out{}.u32(b.id(entry.category)).f32(entry.multiplier).take());
  }
  return b.take();
}

AnimationSoundTagSet decode_animation_sound_tag_set(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "STAG"};
  AnimationSoundTagSet out;
  out.editor_id = p.editor_id();
  while (p.at("TNAM")) {
    const auto& sub = p.take();
    const std::span<const std::byte> data = sub.data;
    if (data.size() < 5 || data.back() != std::byte{0}) p.fail("TNAM must be a sound link and a NUL-terminated name");
    const auto name = data.subspan(4, data.size() - 5);
    if (std::find(name.begin(), name.end(), std::byte{0}) != name.end()) p.fail("TNAM name has an embedded NUL");
    AnimationSound sound;
    sound.sound = p.link_at(data, 0);
    sound.action.assign(reinterpret_cast<const char*>(name.data()), name.size());
    out.sounds.push_back(std::move(sound));
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_animation_sound_tag_set(const Plugin& plugin, const AnimationSoundTagSet& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  for (const auto& sound : value.sounds) {
    b.add("TNAM", tio::Out{}.u32(b.id(sound.sound)).text(sound.action).take());
  }
  return b.take();
}

}  // namespace fo4::forms
