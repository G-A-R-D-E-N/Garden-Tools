#include "fo4/forms/visual_records.hpp"

#include "typed_record_io.hpp"

#include <algorithm>

namespace fo4::forms {
namespace {

namespace c = fo4::binary::checked;

constexpr std::size_t k_material_base_size = 28;
constexpr std::size_t k_material_dampener_size = 32;
constexpr std::size_t k_material_color_size = 44;
constexpr std::size_t k_material_full_size = 48;
constexpr std::size_t k_particle_data_size = 96;

}  // namespace

AnimatedObject decode_animated_object(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "ANIO"};
  AnimatedObject out;
  out.editor_id = p.editor_id();
  out.model = tio::take_model(p);
  if (const auto* sub = p.take_if("BNAM")) out.unload_event = p.text(*sub);
  p.finish();
  return out;
}

std::vector<Subrecord> encode_animated_object(const Plugin& plugin, const AnimatedObject& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  tio::put_model(b, value.model);
  if (value.unload_event) b.add_text("BNAM", *value.unload_event);
  return b.take();
}

Debris decode_debris(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "DEBR"};
  Debris out;
  out.editor_id = p.editor_id();
  while (p.at("DATA")) {
    const std::span<const std::byte> data = p.take().data;
    if (data.size() < 3 || data[data.size() - 2] != std::byte{0}) {
      p.fail("DATA must be a percentage, a NUL-terminated path and a collision byte");
    }
    const auto path = data.subspan(1, data.size() - 3);
    if (std::find(path.begin(), path.end(), std::byte{0}) != path.end()) p.fail("DATA path has an embedded NUL");
    DebrisModel model;
    model.percentage = tio::byte_at(data, 0);
    model.path.assign(reinterpret_cast<const char*>(path.data()), path.size());
    model.has_collision = tio::byte_at(data, data.size() - 1);
    if (const auto* sub = p.take_if("MODT")) model.texture_data = p.raw(*sub);
    out.models.push_back(std::move(model));
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_debris(const Plugin& plugin, const Debris& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  for (const auto& model : value.models) {
    b.add("DATA", tio::Out{}.u8(model.percentage).text(model.path).u8(model.has_collision).take());
    if (model.texture_data) b.add("MODT", *model.texture_data);
  }
  return b.take();
}

LensFlare decode_lens_flare(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "LENS"};
  LensFlare out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("CNAM")) out.color_influence = p.f32(*sub);
  if (const auto* sub = p.take_if("DNAM")) out.fade_distance_radius_scale = p.f32(*sub);
  if (const auto* sub = p.take_if("LFSP")) out.sprite_count = p.u32(*sub);
  while (p.at("DNAM")) {
    LensFlareSprite sprite;
    sprite.sprite_id = p.text(p.take());
    sprite.texture = p.text(p.require("FNAM"));
    const auto d = p.sized(p.require("LFSD"), 36);
    sprite.tint = {c::read_f32(d, 0), c::read_f32(d, 4), c::read_f32(d, 8)};
    sprite.width = c::read_f32(d, 12);
    sprite.height = c::read_f32(d, 16);
    sprite.position = c::read_f32(d, 20);
    sprite.angular_fade = c::read_f32(d, 24);
    sprite.opacity = c::read_f32(d, 28);
    sprite.flags = c::read_u32(d, 32);
    out.sprites.push_back(std::move(sprite));
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_lens_flare(const Plugin& plugin, const LensFlare& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.color_influence) b.add_f32("CNAM", *value.color_influence);
  if (value.fade_distance_radius_scale) b.add_f32("DNAM", *value.fade_distance_radius_scale);
  if (value.sprite_count) b.add_u32("LFSP", *value.sprite_count);
  for (const auto& sprite : value.sprites) {
    b.add_text("DNAM", sprite.sprite_id);
    b.add_text("FNAM", sprite.texture);
    b.add("LFSD", tio::Out{}
                      .f32(sprite.tint[0])
                      .f32(sprite.tint[1])
                      .f32(sprite.tint[2])
                      .f32(sprite.width)
                      .f32(sprite.height)
                      .f32(sprite.position)
                      .f32(sprite.angular_fade)
                      .f32(sprite.opacity)
                      .u32(sprite.flags)
                      .take());
  }
  return b.take();
}

MaterialObject decode_material_object(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "MATO"};
  MaterialObject out;
  out.editor_id = p.editor_id();
  out.model = tio::take_model(p);
  while (p.at("DNAM")) out.property_data.push_back(p.raw(p.take()));
  if (const auto* sub = p.take_if("DATA")) {
    const auto& raw = *sub;
    const auto size = raw.data.size();
    if (size != k_material_base_size && size != k_material_dampener_size && size != k_material_color_size &&
        size != k_material_full_size) {
      p.fail("DATA is " + std::to_string(size) + " bytes, expected 28, 32, 44 or 48");
    }
    const std::span<const std::byte> d = raw.data;
    MaterialObjectData data;
    data.falloff_scale = c::read_f32(d, 0);
    data.falloff_bias = c::read_f32(d, 4);
    data.noise_uv_scale = c::read_f32(d, 8);
    data.material_uv_scale = c::read_f32(d, 12);
    data.projection_vector = {c::read_f32(d, 16), c::read_f32(d, 20), c::read_f32(d, 24)};
    if (size >= k_material_dampener_size) data.normal_dampener = c::read_f32(d, 28);
    if (size >= k_material_color_size) {
      data.single_pass_color = std::array<float, 3>{c::read_f32(d, 32), c::read_f32(d, 36), c::read_f32(d, 40)};
    }
    if (size >= k_material_full_size) data.single_pass = c::read_u32(d, 44);
    out.data = data;
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_material_object(const Plugin& plugin, const MaterialObject& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  tio::put_model(b, value.model);
  for (const auto& property : value.property_data) b.add("DNAM", property);
  if (value.data) {
    const auto& d = *value.data;
    if ((d.single_pass_color && !d.normal_dampener) || (d.single_pass && !d.single_pass_color)) {
      throw TypedRecordError("MATO DATA optional fields must be filled in order");
    }
    tio::Out out;
    out.f32(d.falloff_scale).f32(d.falloff_bias).f32(d.noise_uv_scale).f32(d.material_uv_scale);
    out.f32(d.projection_vector[0]).f32(d.projection_vector[1]).f32(d.projection_vector[2]);
    if (d.normal_dampener) out.f32(*d.normal_dampener);
    if (d.single_pass_color) out.f32((*d.single_pass_color)[0]).f32((*d.single_pass_color)[1]).f32((*d.single_pass_color)[2]);
    if (d.single_pass) out.u32(*d.single_pass);
    b.add("DATA", out.take());
  }
  return b.take();
}

ShaderParticleGeometry decode_shader_particle_geometry(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "SPGD"};
  ShaderParticleGeometry out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("DATA")) {
    if (sub->data.size() % 4 != 0 || sub->data.size() < 40 || sub->data.size() > k_particle_data_size) {
      p.fail("DATA is " + std::to_string(sub->data.size()) + " bytes, expected 40 to 96 in whole words");
    }
    const std::span<const std::byte> d = sub->data;
    const auto word = [&](std::size_t offset) { return offset < d.size() ? c::read_u32(d, offset) : std::uint32_t{0}; };
    const auto real = [&](std::size_t offset) { return offset < d.size() ? c::read_f32(d, offset) : 0.0F; };
    ParticleGeometryData data;
    data.stored_words = static_cast<std::uint8_t>(d.size() / 4);
    data.gravity_velocity = real(0);
    data.rotation_velocity = real(8);
    data.particle_size_x = real(16);
    data.particle_size_y = real(24);
    data.center_offset_min = real(32);
    data.center_offset_max = real(40);
    data.initial_rotation = real(48);
    data.subtextures_x = word(56);
    data.subtextures_y = word(64);
    data.type = word(72);
    data.box_size = word(80);
    data.particle_density = real(88);
    for (std::size_t i = 0; i < data.unused.size(); ++i) data.unused[i] = word(i * 8 + 4);
    out.data = data;
  }
  if (const auto* sub = p.take_if("MNAM")) out.particle_texture = p.text(*sub);
  p.finish();
  return out;
}

std::vector<Subrecord> encode_shader_particle_geometry(const Plugin& plugin, const ShaderParticleGeometry& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.data) {
    const auto& d = *value.data;
    tio::Out out;
    out.f32(d.gravity_velocity).u32(d.unused[0]);
    out.f32(d.rotation_velocity).u32(d.unused[1]);
    out.f32(d.particle_size_x).u32(d.unused[2]);
    out.f32(d.particle_size_y).u32(d.unused[3]);
    out.f32(d.center_offset_min).u32(d.unused[4]);
    out.f32(d.center_offset_max).u32(d.unused[5]);
    out.f32(d.initial_rotation).u32(d.unused[6]);
    out.u32(d.subtextures_x).u32(d.unused[7]);
    out.u32(d.subtextures_y).u32(d.unused[8]);
    out.u32(d.type).u32(d.unused[9]);
    out.u32(d.box_size).u32(d.unused[10]);
    out.f32(d.particle_density).u32(d.unused[11]);
    auto bytes = out.take();
    if (d.stored_words < 24) bytes.resize(static_cast<std::size_t>(d.stored_words) * 4);
    b.add("DATA", std::move(bytes));
  }
  if (value.particle_texture) b.add_text("MNAM", *value.particle_texture);
  return b.take();
}

}  // namespace fo4::forms
