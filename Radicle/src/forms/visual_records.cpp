#include "fo4/forms/definition_records.hpp"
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

// --- Visual records ---

void codec_animated_object(auto& io, auto& v) {
  io.editor_id(v.editor_id).model(v.model).opt_text("BNAM", v.unload_event);
}

void visit_lens_flare_sprite_data(auto& b, auto& s) {
  b.floats(s.tint).f32(s.width).f32(s.height).f32(s.position).f32(s.angular_fade).f32(s.opacity).u32(s.flags);
}

}  // namespace

// --- Visual records (ANIO, DEBR, LENS, MATO, SPGD) ---

AnimatedObject decode_animated_object(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<AnimatedObject>(plugin, key, "ANIO", [](auto& io, auto& v) { codec_animated_object(io, v); });
}
std::vector<Subrecord> encode_animated_object(const Plugin& plugin, const AnimatedObject& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_animated_object(io, v); });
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
  return tio::decode_record<LensFlare>(plugin, key, "LENS", [](auto& io, auto& v) {
    io.editor_id(v.editor_id)
        .opt_f32("CNAM", v.color_influence)
        .opt_f32("DNAM", v.fade_distance_radius_scale)
        .opt_u32("LFSP", v.sprite_count)
        .custom(
            v.sprites,
            [](tio::Parser& p, auto& sprites) {
              while (p.at("DNAM")) {
                LensFlareSprite sprite;
                sprite.sprite_id = p.text(p.take());
                sprite.texture = p.text(p.require("FNAM"));
                tio::BinIn in{p, p.sized(p.require("LFSD"), 36)};
                visit_lens_flare_sprite_data(in, sprite);
                sprites.push_back(std::move(sprite));
              }
            },
            [](tio::Builder&, const auto&) {});
  });
}

std::vector<Subrecord> encode_lens_flare(const Plugin& plugin, const LensFlare& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) {
    io.editor_id(v.editor_id)
        .opt_f32("CNAM", v.color_influence)
        .opt_f32("DNAM", v.fade_distance_radius_scale)
        .opt_u32("LFSP", v.sprite_count)
        .custom(
            v.sprites,
            [](tio::Parser&, const auto&) {},
            [](tio::Builder& b, const auto& sprites) {
              for (const auto& sprite : sprites) {
                b.add_text("DNAM", sprite.sprite_id);
                b.add_text("FNAM", sprite.texture);
                tio::BinOut out{b};
                visit_lens_flare_sprite_data(out, sprite);
                b.add("LFSD", out.take());
              }
            });
  });
}

MaterialObject decode_material_object(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "MATO"};
  MaterialObject out;
  out.editor_id = p.editor_id();
  out.model = tio::take_model(p);
  while (p.at("DNAM")) out.property_data.push_back(p.raw(p.take()));
  if (const auto* sub = p.take_if("DATA")) {
    const auto size = sub->data.size();
    if (size != k_material_base_size && size != k_material_dampener_size && size != k_material_color_size &&
        size != k_material_full_size) {
      p.fail("DATA is " + std::to_string(size) + " bytes, expected 28, 32, 44 or 48");
    }
    const std::span<const std::byte> d = sub->data;
    MaterialObjectData data;
    tio::BinIn{p, d}.f32(data.falloff_scale).f32(data.falloff_bias).f32(data.noise_uv_scale).f32(data.material_uv_scale).floats(data.projection_vector);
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
    tio::BinOut out{b};
    out.f32(d.falloff_scale).f32(d.falloff_bias).f32(d.noise_uv_scale).f32(d.material_uv_scale).floats(d.projection_vector);
    if (d.normal_dampener) out.f32(*d.normal_dampener);
    if (d.single_pass_color) out.floats(*d.single_pass_color);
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
