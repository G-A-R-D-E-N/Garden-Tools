#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/plugin_core/container.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>

namespace fo4::forms {

class EffectVisualsError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

using EffectObjectBounds = std::array<std::int16_t, 6>;

enum class ArtObjectType : std::uint32_t {
  magic_casting = 0,
  magic_hit_effect = 1,
  enchantment_effect = 2,
};

struct ArtObjectRecord {
  std::string editor_id;
  EffectObjectBounds bounds{};
  std::string model;
  std::uint32_t art_type_raw{0};
  std::optional<ArtObjectType> art_type;
  bool has_art_type{false};
  std::optional<float> color_remapping;
  FormKey material_swap{};
  FormKey preview_transform{};
};

struct EffectRgb {
  std::uint8_t r{0};
  std::uint8_t g{0};
  std::uint8_t b{0};
  friend bool operator==(const EffectRgb&, const EffectRgb&) = default;
};


inline constexpr std::size_t k_efsh_dnam_size = 157;
inline constexpr std::uint16_t k_efsh_dnam_min_form_version = 106;

struct EffectShaderData {
  std::uint32_t membrane_source_blend{0};
  std::uint32_t membrane_blend_op{0};
  std::uint32_t membrane_z_test{0};
  EffectRgb fill_color_key1{};
  float fill_alpha_fade_in{0};
  float fill_full_alpha_time{0};
  float fill_alpha_fade_out{0};
  float fill_persistent_alpha_ratio{0};
  float fill_alpha_pulse_amplitude{0};
  float fill_alpha_pulse_frequency{0};
  float fill_anim_speed_u{0};
  float fill_anim_speed_v{0};
  float edge_falloff{0};
  EffectRgb edge_color{};
  float edge_alpha_fade_in{0};
  float edge_full_alpha_time{0};
  float edge_alpha_fade_out{0};
  float edge_persistent_alpha_ratio{0};
  float edge_alpha_pulse_amplitude{0};
  float edge_alpha_pulse_frequency{0};
  float fill_full_alpha_ratio{0};
  float edge_full_alpha_ratio{0};
  std::uint32_t membrane_dest_blend{0};
  float holes_start_time{0};
  float holes_end_time{0};
  float holes_start_value{0};
  float holes_end_value{0};
  EffectRgb fill_color_key2{};
  EffectRgb fill_color_key3{};
  std::uint8_t unknown_byte{0};
  std::array<float, 3> fill_color_scale{};
  std::array<float, 3> fill_color_time{};
  std::uint32_t flags{0};
  float fill_texture_scale_u{0};
  float fill_texture_scale_v{0};
};

struct EffectShaderRecord {
  std::string editor_id;
  std::string fill_texture;
  std::string particle_shader_texture;
  std::string holes_texture;
  std::string membrane_palette_texture;
  std::string particle_palette_texture;
  std::string model;
  EffectShaderData data;
};

ArtObjectRecord decode_art_object(const Plugin& plugin, const FormKey& key);
EffectShaderRecord decode_effect_shader(const Plugin& plugin, const FormKey& key);

}
