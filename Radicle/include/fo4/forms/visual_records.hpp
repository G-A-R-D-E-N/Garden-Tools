#pragma once

#include "fo4/forms/typed_record_common.hpp"

#include <array>
#include <vector>

namespace fo4::forms {

struct AnimatedObject {
  std::string editor_id;
  std::optional<ModelBlock> model;
  std::optional<std::string> unload_event;
};

struct DebrisModel {
  std::uint8_t percentage{0};
  std::string path;
  std::uint8_t has_collision{0};
  std::optional<RawBytes> texture_data;

  friend bool operator==(const DebrisModel&, const DebrisModel&) = default;
};

struct Debris {
  std::string editor_id;
  std::vector<DebrisModel> models;
};

struct LensFlareSprite {
  std::string sprite_id;
  std::string texture;
  std::array<float, 3> tint{};
  float width{0.0F};
  float height{0.0F};
  float position{0.0F};
  float angular_fade{0.0F};
  float opacity{0.0F};
  std::uint32_t flags{0};
};

struct LensFlare {
  std::string editor_id;
  std::optional<float> color_influence;
  std::optional<float> fade_distance_radius_scale;
  std::optional<std::uint32_t> sprite_count;
  std::vector<LensFlareSprite> sprites;
};

struct MaterialObjectData {
  float falloff_scale{0.0F};
  float falloff_bias{0.0F};
  float noise_uv_scale{0.0F};
  float material_uv_scale{0.0F};
  std::array<float, 3> projection_vector{};
  std::optional<float> normal_dampener;
  std::optional<std::array<float, 3>> single_pass_color;
  std::optional<std::uint32_t> single_pass;
};

struct MaterialObject {
  std::string editor_id;
  std::optional<ModelBlock> model;
  std::vector<RawBytes> property_data;
  std::optional<MaterialObjectData> data;
};

struct ParticleGeometryData {
  float gravity_velocity{0.0F};
  float rotation_velocity{0.0F};
  float particle_size_x{0.0F};
  float particle_size_y{0.0F};
  float center_offset_min{0.0F};
  float center_offset_max{0.0F};
  float initial_rotation{0.0F};
  std::uint32_t subtextures_x{0};
  std::uint32_t subtextures_y{0};
  std::uint32_t type{0};
  std::uint32_t box_size{0};
  float particle_density{0.0F};
  std::array<std::uint32_t, 12> unused{};
  std::uint8_t stored_words{24};
};

struct ShaderParticleGeometry {
  std::string editor_id;
  std::optional<ParticleGeometryData> data;
  std::optional<std::string> particle_texture;
};

AnimatedObject decode_animated_object(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_animated_object(const Plugin& plugin, const AnimatedObject& value);

Debris decode_debris(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_debris(const Plugin& plugin, const Debris& value);

LensFlare decode_lens_flare(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_lens_flare(const Plugin& plugin, const LensFlare& value);

MaterialObject decode_material_object(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_material_object(const Plugin& plugin, const MaterialObject& value);

ShaderParticleGeometry decode_shader_particle_geometry(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_shader_particle_geometry(const Plugin& plugin, const ShaderParticleGeometry& value);

}  // namespace fo4::forms
