#include "fo4/forms/definition_records.hpp"
#include "typed_record_io.hpp"

#include <algorithm>

namespace fo4::forms {
namespace {

constexpr std::uint32_t k_overdrive_type = 0x864804BE;
constexpr std::uint32_t k_state_variable_filter_type = 0xEF575F7F;
constexpr std::uint32_t k_delay_type = 0x18837B4F;

// --- Audio records ---

void codec_sound_output_model(auto& io, auto& v) {
  io.editor_id(v.editor_id)
      .opt_bin("NAM1", 4, v.data, [](auto& b, auto& d) { b.u8(d.flags).bytes(d.unknown).u8(d.reverb_send_percent); })
      .opt_u32("MNAM", v.type)
      .opt_i16("VNAM", v.static_attenuation)
      .opt_bin("ONAM", 24, v.output_channels,
               [](auto& b, auto& channels) {
                 for (auto& ch : channels) {
                   b.u8(ch.front_left)
                       .u8(ch.front_right)
                       .u8(ch.center)
                       .u8(ch.lfe)
                       .u8(ch.rear_left)
                       .u8(ch.rear_right)
                       .u8(ch.side_left)
                       .u8(ch.side_right);
                 }
               })
      .opt_bin("ATTN", 24, v.dynamic_attenuation,
               [](auto& b, auto& a) {
                 b.f32(a.fade_in_start)
                     .f32(a.fade_in_end)
                     .f32(a.fade_out_start)
                     .f32(a.fade_out_end)
                     .bytes(a.fade_in_curve)
                     .bytes(a.fade_out_curve);
               })
      .opt_link("ENAM", v.effect_chain);
}

void codec_audio_category_snapshot(auto& io, auto& v) {
  io.editor_id(v.editor_id)
      .opt_u16("PNAM", v.priority)
      .many_bin("CNAM", 8, v.multipliers, [](auto& b, auto& e) { b.link(e.category).f32(e.multiplier); });
}

}  // namespace

// --- Audio records (AECH, SOPM, SCSN, STAG) ---

AudioEffectChain decode_audio_effect_chain(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "AECH"};
  AudioEffectChain out;
  out.editor_id = p.editor_id();
  while (p.at("KNAM")) {
    const auto type = p.u32(p.take());
    const auto& dnam = p.require("DNAM");
    AudioEffect effect;
    if (type == k_overdrive_type) {
      OverdriveEffect v{};
      tio::BinIn{p, p.sized(dnam, 20)}.u32(effect.enabled).f32(v.input_gain).f32(v.output_gain).f32(v.upper_threshold).f32(v.lower_threshold);
      effect.values = v;
    } else if (type == k_state_variable_filter_type) {
      StateVariableFilterEffect v{};
      tio::BinIn{p, p.sized(dnam, 16)}.u32(effect.enabled).f32(v.center_frequency).f32(v.q_value).u32(v.filter_mode);
      effect.values = v;
    } else if (type == k_delay_type) {
      DelayEffect v{};
      tio::BinIn{p, p.sized(dnam, 16)}.u32(effect.enabled).f32(v.feedback_percent).f32(v.wet_mix_percent).u32(v.delay_ms);
      effect.values = v;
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
      data.f32(overdrive->input_gain).f32(overdrive->output_gain).f32(overdrive->upper_threshold).f32(overdrive->lower_threshold);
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
  return tio::decode_record<SoundOutputModel>(plugin, key, "SOPM", [](auto& io, auto& v) { codec_sound_output_model(io, v); });
}
std::vector<Subrecord> encode_sound_output_model(const Plugin& plugin, const SoundOutputModel& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_sound_output_model(io, v); });
}

AudioCategorySnapshot decode_audio_category_snapshot(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<AudioCategorySnapshot>(plugin, key, "SCSN", [](auto& io, auto& v) { codec_audio_category_snapshot(io, v); });
}
std::vector<Subrecord> encode_audio_category_snapshot(const Plugin& plugin, const AudioCategorySnapshot& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_audio_category_snapshot(io, v); });
}

AnimationSoundTagSet decode_animation_sound_tag_set(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "STAG"};
  AnimationSoundTagSet out;
  out.editor_id = p.editor_id();
  while (p.at("TNAM")) {
    const std::span<const std::byte> data = p.take().data;
    if (data.size() < 5 || data.back() != std::byte{0}) p.fail("TNAM must be a sound link and a NUL-terminated name");
    const auto name = data.subspan(4, data.size() - 5);
    if (std::find(name.begin(), name.end(), std::byte{0}) != name.end()) p.fail("TNAM name has an embedded NUL");
    out.sounds.push_back(AnimationSound{p.link_at(data, 0), std::string(reinterpret_cast<const char*>(name.data()), name.size())});
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_animation_sound_tag_set(const Plugin& plugin, const AnimationSoundTagSet& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  for (const auto& sound : value.sounds) b.add("TNAM", tio::Out{}.u32(b.id(sound.sound)).text(sound.action).take());
  return b.take();
}

}  // namespace fo4::forms
