#include "fo4/forms/definition_records.hpp"

#include "typed_record_io.hpp"

namespace fo4::forms {

PackIn decode_pack_in(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "PKIN"};
  PackIn out;
  out.editor_id = p.editor_id();
  out.bounds = tio::take_bounds(p);
  if (const auto* sub = p.take_if("FLTR")) out.filter = p.text(*sub);
  if (const auto* sub = p.take_if("CNAM")) out.cell = p.link(*sub);
  if (const auto* sub = p.take_if("VNAM")) out.version = p.u32(*sub);
  p.finish();
  return out;
}

std::vector<Subrecord> encode_pack_in(const Plugin& plugin, const PackIn& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  tio::put_bounds(b, value.bounds);
  if (value.filter) b.add_text("FLTR", *value.filter);
  if (value.cell) b.add_link("CNAM", *value.cell);
  if (value.version) b.add_u32("VNAM", *value.version);
  return b.take();
}

DualCastData decode_dual_cast_data(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "DUAL"};
  DualCastData out;
  out.editor_id = p.editor_id();
  out.bounds = tio::take_bounds(p);
  const auto data = p.sized(p.require("DATA"), 24);
  out.projectile = p.link_at(data, 0);
  out.explosion = p.link_at(data, 4);
  out.effect_shader = p.link_at(data, 8);
  out.hit_effect_art = p.link_at(data, 12);
  out.impact_data_set = p.link_at(data, 16);
  out.inherit_scale = fo4::binary::checked::read_u32(data, 20);
  p.finish();
  return out;
}

std::vector<Subrecord> encode_dual_cast_data(const Plugin& plugin, const DualCastData& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  tio::put_bounds(b, value.bounds);
  b.add("DATA", tio::Out{}
                    .u32(b.id(value.projectile))
                    .u32(b.id(value.explosion))
                    .u32(b.id(value.effect_shader))
                    .u32(b.id(value.hit_effect_art))
                    .u32(b.id(value.impact_data_set))
                    .u32(value.inherit_scale)
                    .take());
  return b.take();
}

SoundKeywordMapping decode_sound_keyword_mapping(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "KSSM"};
  SoundKeywordMapping out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("DNAM")) out.primary_descriptor = p.link(*sub);
  if (const auto* sub = p.take_if("ENAM")) out.exterior_tail = p.link(*sub);
  if (const auto* sub = p.take_if("VNAM")) out.vats_descriptor = p.link(*sub);
  if (const auto* sub = p.take_if("TNAM")) out.vats_threshold = p.f32(*sub);
  while (p.at("KNAM")) out.keywords.push_back(p.link(p.take()));
  while (p.at("RNAM")) {
    const auto data = p.sized(p.take(), 8);
    out.sounds.push_back({fo4::binary::checked::read_u32(data, 0), p.link_at(data, 4)});
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_sound_keyword_mapping(const Plugin& plugin, const SoundKeywordMapping& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.primary_descriptor) b.add_link("DNAM", *value.primary_descriptor);
  if (value.exterior_tail) b.add_link("ENAM", *value.exterior_tail);
  if (value.vats_descriptor) b.add_link("VNAM", *value.vats_descriptor);
  if (value.vats_threshold) b.add_f32("TNAM", *value.vats_threshold);
  for (const auto& keyword : value.keywords) b.add_link("KNAM", keyword);
  for (const auto& sound : value.sounds) {
    b.add("RNAM", tio::Out{}.u32(sound.reverb_class).u32(b.id(sound.descriptor)).take());
  }
  return b.take();
}

CollisionLayer decode_collision_layer(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "COLL"};
  CollisionLayer out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("DESC")) out.description = p.localized(*sub);
  out.index = p.u32(p.require("BNAM"));
  const auto color = p.sized(p.require("FNAM"), 4);
  for (std::size_t i = 0; i < 4; ++i) out.debug_color[i] = tio::byte_at(color, i);
  out.flags = p.u32(p.require("GNAM"));
  out.name = p.text(p.require("MNAM"));
  out.interactables_count = p.u32(p.require("INTV"));
  if (const auto* sub = p.take_if("CNAM")) {
    const auto data = p.multiple(*sub, 4);
    std::vector<FormKey> layers;
    for (std::size_t offset = 0; offset < data.size(); offset += 4) layers.push_back(p.link_at(data, offset));
    out.collides_with = std::move(layers);
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_collision_layer(const Plugin& plugin, const CollisionLayer& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  b.add_localized("DESC", value.description);
  b.add_u32("BNAM", value.index);
  b.add("FNAM", tio::Out{}
                    .u8(value.debug_color[0])
                    .u8(value.debug_color[1])
                    .u8(value.debug_color[2])
                    .u8(value.debug_color[3])
                    .take());
  b.add_u32("GNAM", value.flags);
  b.add_text("MNAM", value.name);
  b.add_u32("INTV", value.interactables_count);
  if (value.collides_with) {
    tio::Out out;
    for (const auto& layer : *value.collides_with) out.u32(b.id(layer));
    b.add("CNAM", out.take());
  }
  return b.take();
}

namespace {

using SpeedRow = MovementSpeed MovementSpeeds::*;

constexpr SpeedRow k_speed_rows[] = {&MovementSpeeds::left,  &MovementSpeeds::right, &MovementSpeeds::forward,
                                     &MovementSpeeds::back,  &MovementSpeeds::pitch, &MovementSpeeds::roll,
                                     &MovementSpeeds::yaw};

std::size_t speed_rows(MovementLayout layout) {
  return layout == MovementLayout::legacy_40 || layout == MovementLayout::legacy_44 ? 5 : 7;
}

MovementSpeeds decode_speeds(const tio::Parser& p, const Subrecord& sub) {
  MovementSpeeds out;
  switch (sub.data.size()) {
    case 40: out.layout = MovementLayout::legacy_40; break;
    case 44: out.layout = MovementLayout::legacy_44; break;
    case 68: out.layout = MovementLayout::legacy_68; break;
    case 112: out.layout = MovementLayout::current_112; break;
    default: p.fail("SPED is " + std::to_string(sub.data.size()) + " bytes, expected 40, 44, 68 or 112");
  }
  const std::span<const std::byte> data = sub.data;
  std::size_t offset = 0;
  const auto next = [&] {
    const auto value = fo4::binary::checked::read_f32(data, offset);
    offset += 4;
    return value;
  };
  for (std::size_t i = 0; i < speed_rows(out.layout); ++i) {
    auto& row = out.*k_speed_rows[i];
    if (out.layout == MovementLayout::current_112) row.standing = next();
    row.walk = next();
    row.run = next();
    if (out.layout == MovementLayout::current_112) row.sprint = next();
  }
  if (out.layout == MovementLayout::legacy_44) out.unknown_angles[0] = next();
  if (out.layout == MovementLayout::legacy_68) {
    for (auto& angle : out.unknown_angles) angle = next();
  }
  return out;
}

RawBytes encode_speeds(const MovementSpeeds& value) {
  tio::Out out;
  for (std::size_t i = 0; i < speed_rows(value.layout); ++i) {
    const auto& row = value.*k_speed_rows[i];
    if (value.layout == MovementLayout::current_112) out.f32(row.standing);
    out.f32(row.walk).f32(row.run);
    if (value.layout == MovementLayout::current_112) out.f32(row.sprint);
  }
  if (value.layout == MovementLayout::legacy_44) out.f32(value.unknown_angles[0]);
  if (value.layout == MovementLayout::legacy_68) {
    for (const auto angle : value.unknown_angles) out.f32(angle);
  }
  return out.take();
}

}  // namespace

MovementType decode_movement_type(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "MOVT"};
  MovementType out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("MNAM")) out.name = p.text(*sub);
  if (const auto* sub = p.take_if("SPED")) out.speeds = decode_speeds(p, *sub);
  if (const auto* sub = p.take_if("INAM")) {
    const auto data = p.sized(*sub, 12);
    out.anim_change_thresholds =
        AnimChangeThresholds{fo4::binary::checked::read_f32(data, 0), fo4::binary::checked::read_f32(data, 4),
                             fo4::binary::checked::read_f32(data, 8)};
  }
  if (const auto* sub = p.take_if("JNAM")) out.float_height = p.f32(*sub);
  if (const auto* sub = p.take_if("LNAM")) out.flight_angle_gain = p.f32(*sub);
  p.finish();
  return out;
}

std::vector<Subrecord> encode_movement_type(const Plugin& plugin, const MovementType& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.name) b.add_text("MNAM", *value.name);
  if (value.speeds) b.add("SPED", encode_speeds(*value.speeds));
  if (value.anim_change_thresholds) {
    const auto& t = *value.anim_change_thresholds;
    b.add("INAM", tio::Out{}.f32(t.directional).f32(t.movement_speed).f32(t.rotation_speed).take());
  }
  if (value.float_height) b.add_f32("JNAM", *value.float_height);
  if (value.flight_angle_gain) b.add_f32("LNAM", *value.flight_angle_gain);
  return b.take();
}

ClassRecord decode_class(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "CLAS"};
  ClassRecord out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("FULL")) out.full_name = p.localized(*sub);
  if (const auto* sub = p.take_if("DESC")) out.description = p.localized(*sub);
  if (const auto* sub = p.take_if("ICON")) out.icon = p.text(*sub);
  out.properties = tio::take_properties(p);
  const auto data = p.sized(p.require("DATA"), 8);
  for (std::size_t i = 0; i < 4; ++i) out.unknown[i] = tio::byte_at(data, i);
  out.bleedout_default = fo4::binary::checked::read_f32(data, 4);
  p.finish();
  return out;
}

std::vector<Subrecord> encode_class(const Plugin& plugin, const ClassRecord& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  b.add_localized("FULL", value.full_name);
  b.add_localized("DESC", value.description);
  if (value.icon) b.add_text("ICON", *value.icon);
  tio::put_properties(b, value.properties);
  b.add("DATA", tio::Out{}
                    .u8(value.unknown[0])
                    .u8(value.unknown[1])
                    .u8(value.unknown[2])
                    .u8(value.unknown[3])
                    .f32(value.bleedout_default)
                    .take());
  return b.take();
}

AssociationType decode_association_type(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "ASTP"};
  AssociationType out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("MPRT")) out.male_parent_title = p.text(*sub);
  if (const auto* sub = p.take_if("FPRT")) out.female_parent_title = p.text(*sub);
  if (const auto* sub = p.take_if("MCHT")) out.male_child_title = p.text(*sub);
  if (const auto* sub = p.take_if("FCHT")) out.female_child_title = p.text(*sub);
  out.flags = p.u32(p.require("DATA"));
  p.finish();
  return out;
}

std::vector<Subrecord> encode_association_type(const Plugin& plugin, const AssociationType& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.male_parent_title) b.add_text("MPRT", *value.male_parent_title);
  if (value.female_parent_title) b.add_text("FPRT", *value.female_parent_title);
  if (value.male_child_title) b.add_text("MCHT", *value.male_child_title);
  if (value.female_child_title) b.add_text("FCHT", *value.female_child_title);
  b.add_u32("DATA", value.flags);
  return b.take();
}

}  // namespace fo4::forms
