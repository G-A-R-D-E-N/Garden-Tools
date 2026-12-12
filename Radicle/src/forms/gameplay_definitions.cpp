#include "fo4/forms/gameplay_definitions.hpp"

#include "typed_record_io.hpp"

namespace fo4::forms {
namespace {

constexpr std::uint16_t k_damage_type_link_version = 78;

std::array<std::uint8_t, 4> take_color(const tio::Parser& p, const Subrecord& sub) {
  const auto data = p.sized(sub, 4);
  return {tio::byte_at(data, 0), tio::byte_at(data, 1), tio::byte_at(data, 2), tio::byte_at(data, 3)};
}

RawBytes color_bytes(const std::array<std::uint8_t, 4>& color) {
  return tio::Out{}.u8(color[0]).u8(color[1]).u8(color[2]).u8(color[3]).take();
}

}  // namespace

ActionRecord decode_action(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "AACT"};
  ActionRecord out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("CNAM")) out.color = take_color(p, *sub);
  if (const auto* sub = p.take_if("DNAM")) out.notes = p.text(*sub);
  if (const auto* sub = p.take_if("TNAM")) out.type = p.u32(*sub);
  if (const auto* sub = p.take_if("DATA")) out.attraction_rule = p.link(*sub);
  if (const auto* sub = p.take_if("FULL")) out.full_name = p.localized(*sub);
  p.finish();
  return out;
}

std::vector<Subrecord> encode_action(const Plugin& plugin, const ActionRecord& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.color) b.add("CNAM", color_bytes(*value.color));
  if (value.notes) b.add_text("DNAM", *value.notes);
  if (value.type) b.add_u32("TNAM", *value.type);
  if (value.attraction_rule) b.add_link("DATA", *value.attraction_rule);
  b.add_localized("FULL", value.full_name);
  return b.take();
}

LocationReferenceType decode_location_reference_type(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "LCRT"};
  LocationReferenceType out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("CNAM")) out.color = take_color(p, *sub);
  if (const auto* sub = p.take_if("TNAM")) out.type = p.u32(*sub);
  p.finish();
  return out;
}

std::vector<Subrecord> encode_location_reference_type(const Plugin& plugin, const LocationReferenceType& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.color) b.add("CNAM", color_bytes(*value.color));
  if (value.type) b.add_u32("TNAM", *value.type);
  return b.take();
}

AimModel decode_aim_model(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "AMDL"};
  AimModel out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("DNAM")) {
    const auto d = p.sized(*sub, 64);
    namespace c = fo4::binary::checked;
    AimModelData data;
    data.cone_min_angle = c::read_f32(d, 0);
    data.cone_max_angle = c::read_f32(d, 4);
    data.cone_increase_per_shot = c::read_f32(d, 8);
    data.cone_decrease_per_second = c::read_f32(d, 12);
    data.cone_decrease_delay_ms = c::read_u32(d, 16);
    data.cone_sneak_mult = c::read_f32(d, 20);
    data.recoil_diminish_spring_force = c::read_f32(d, 24);
    data.recoil_diminish_sights_mult = c::read_f32(d, 28);
    data.recoil_max_per_shot = c::read_f32(d, 32);
    data.recoil_min_per_shot = c::read_f32(d, 36);
    data.recoil_hip_mult = c::read_f32(d, 40);
    data.runaway_recoil_shots = c::read_u32(d, 44);
    data.recoil_arc = c::read_f32(d, 48);
    data.recoil_arc_rotate = c::read_f32(d, 52);
    data.cone_iron_sights_mult = c::read_f32(d, 56);
    data.base_stability = c::read_f32(d, 60);
    out.data = data;
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_aim_model(const Plugin& plugin, const AimModel& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.data) {
    const auto& d = *value.data;
    b.add("DNAM", tio::Out{}
                      .f32(d.cone_min_angle)
                      .f32(d.cone_max_angle)
                      .f32(d.cone_increase_per_shot)
                      .f32(d.cone_decrease_per_second)
                      .u32(d.cone_decrease_delay_ms)
                      .f32(d.cone_sneak_mult)
                      .f32(d.recoil_diminish_spring_force)
                      .f32(d.recoil_diminish_sights_mult)
                      .f32(d.recoil_max_per_shot)
                      .f32(d.recoil_min_per_shot)
                      .f32(d.recoil_hip_mult)
                      .u32(d.runaway_recoil_shots)
                      .f32(d.recoil_arc)
                      .f32(d.recoil_arc_rotate)
                      .f32(d.cone_iron_sights_mult)
                      .f32(d.base_stability)
                      .take());
  }
  return b.take();
}

AttractionRule decode_attraction_rule(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "AORU"};
  AttractionRule out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("AOR2")) {
    const auto d = p.sized(*sub, 16);
    AttractionRuleData data;
    data.radius = fo4::binary::checked::read_f32(d, 0);
    data.min_delay = fo4::binary::checked::read_f32(d, 4);
    data.max_delay = fo4::binary::checked::read_f32(d, 8);
    data.requires_line_of_sight = tio::byte_at(d, 12);
    data.combat_target = tio::byte_at(d, 13);
    data.reserved = {tio::byte_at(d, 14), tio::byte_at(d, 15)};
    out.data = data;
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_attraction_rule(const Plugin& plugin, const AttractionRule& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.data) {
    const auto& d = *value.data;
    b.add("AOR2", tio::Out{}
                      .f32(d.radius)
                      .f32(d.min_delay)
                      .f32(d.max_delay)
                      .u8(d.requires_line_of_sight)
                      .u8(d.combat_target)
                      .u8(d.reserved[0])
                      .u8(d.reserved[1])
                      .take());
  }
  return b.take();
}

DefaultObject decode_default_object(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "DFOB"};
  DefaultObject out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("DATA")) out.object = tio::loose_link_at(p, p.sized(*sub, 4), 0);
  p.finish();
  return out;
}

std::vector<Subrecord> encode_default_object(const Plugin& plugin, const DefaultObject& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.object) b.add_u32("DATA", tio::loose_link_id(b, *value.object));
  return b.take();
}

DialogView decode_dialog_view(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "DLVW"};
  DialogView out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("QNAM")) out.quest = p.link(*sub);
  if (const auto* sub = p.take_if("BNAM")) out.branch = p.link(*sub);
  if (const auto* sub = p.take_if("ENAM")) out.unused_enam = p.raw(*sub);
  if (const auto* sub = p.take_if("DNAM")) out.unused_dnam = p.raw(*sub);
  p.finish();
  return out;
}

std::vector<Subrecord> encode_dialog_view(const Plugin& plugin, const DialogView& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.quest) b.add_link("QNAM", *value.quest);
  if (value.branch) b.add_link("BNAM", *value.branch);
  if (value.unused_enam) b.add("ENAM", *value.unused_enam);
  if (value.unused_dnam) b.add("DNAM", *value.unused_dnam);
  return b.take();
}

DamageType decode_damage_type(const Plugin& plugin, const FormKey& key) {
  const auto& record = tio::require_record(plugin, key);
  tio::Parser p{plugin, record, "DMGT"};
  DamageType out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("DNAM")) {
    const bool linked = record.header.form_version >= k_damage_type_link_version;
    const auto data = p.multiple(*sub, linked ? 8 : 4);
    if (linked) {
      std::vector<DamageTypeEntry> entries;
      for (std::size_t offset = 0; offset < data.size(); offset += 8) {
        entries.push_back({p.link_at(data, offset), p.link_at(data, offset + 4)});
      }
      out.damage_types = std::move(entries);
    } else {
      std::vector<std::uint32_t> indices;
      for (std::size_t offset = 0; offset < data.size(); offset += 4) {
        indices.push_back(fo4::binary::checked::read_u32(data, offset));
      }
      out.actor_value_indices = std::move(indices);
    }
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_damage_type(const Plugin& plugin, const DamageType& value) {
  if (value.actor_value_indices && value.damage_types) {
    throw TypedRecordError("DMGT value holds both the index and the link layout of DNAM");
  }
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.actor_value_indices) {
    tio::Out out;
    for (const auto index : *value.actor_value_indices) out.u32(index);
    b.add("DNAM", out.take());
  }
  if (value.damage_types) {
    tio::Out out;
    for (const auto& entry : *value.damage_types) out.u32(b.id(entry.actor_value)).u32(b.id(entry.spell));
    b.add("DNAM", out.take());
  }
  return b.take();
}

EquipType decode_equip_type(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "EQUP"};
  EquipType out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("PNAM")) {
    const auto data = p.multiple(*sub, 4);
    std::vector<FormKey> parents;
    for (std::size_t offset = 0; offset < data.size(); offset += 4) parents.push_back(p.link_at(data, offset));
    out.slot_parents = std::move(parents);
  }
  if (const auto* sub = p.take_if("DATA")) out.flags = p.u32(*sub);
  if (const auto* sub = p.take_if("ANAM")) out.condition_actor_value = tio::loose_link_at(p, p.sized(*sub, 4), 0);
  p.finish();
  return out;
}

std::vector<Subrecord> encode_equip_type(const Plugin& plugin, const EquipType& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.slot_parents) {
    tio::Out out;
    for (const auto& parent : *value.slot_parents) out.u32(b.id(parent));
    b.add("PNAM", out.take());
  }
  if (value.flags) b.add_u32("DATA", *value.flags);
  if (value.condition_actor_value) b.add_u32("ANAM", tio::loose_link_id(b, *value.condition_actor_value));
  return b.take();
}

PlayerReference decode_player_reference(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "PLYR"};
  PlayerReference out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("PLYR")) out.player = p.link(*sub);
  p.finish();
  return out;
}

std::vector<Subrecord> encode_player_reference(const Plugin& plugin, const PlayerReference& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.player) b.add_link("PLYR", *value.player);
  return b.take();
}

Relationship decode_relationship(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "RELA"};
  Relationship out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("DATA")) {
    const auto d = p.sized(*sub, 16);
    RelationshipData data;
    data.parent = p.link_at(d, 0);
    data.child = p.link_at(d, 4);
    data.rank = tio::byte_at(d, 8);
    data.unknown = {tio::byte_at(d, 9), tio::byte_at(d, 10)};
    data.flags = tio::byte_at(d, 11);
    data.association_type = p.link_at(d, 12);
    out.data = data;
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_relationship(const Plugin& plugin, const Relationship& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.data) {
    const auto& d = *value.data;
    b.add("DATA", tio::Out{}
                      .u32(b.id(d.parent))
                      .u32(b.id(d.child))
                      .u8(d.rank)
                      .u8(d.unknown[0])
                      .u8(d.unknown[1])
                      .u8(d.flags)
                      .u32(b.id(d.association_type))
                      .take());
  }
  return b.take();
}

VisualEffect decode_visual_effect(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "RFCT"};
  VisualEffect out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("DATA")) {
    const auto d = p.sized(*sub, 12);
    out.data = VisualEffectData{p.link_at(d, 0), p.link_at(d, 4), fo4::binary::checked::read_u32(d, 8)};
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_visual_effect(const Plugin& plugin, const VisualEffect& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.data) {
    b.add("DATA", tio::Out{}.u32(b.id(value.data->effect_art)).u32(b.id(value.data->shader)).u32(value.data->flags).take());
  }
  return b.take();
}

ReferenceGroup decode_reference_group(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "RFGP"};
  ReferenceGroup out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("NNAM")) out.name = p.text(*sub);
  if (const auto* sub = p.take_if("RNAM")) out.reference = p.link(*sub);
  if (const auto* sub = p.take_if("PNAM")) out.pack_in = p.link(*sub);
  p.finish();
  return out;
}

std::vector<Subrecord> encode_reference_group(const Plugin& plugin, const ReferenceGroup& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.name) b.add_text("NNAM", *value.name);
  if (value.reference) b.add_link("RNAM", *value.reference);
  if (value.pack_in) b.add_link("PNAM", *value.pack_in);
  return b.take();
}

VoiceType decode_voice_type(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "VTYP"};
  VoiceType out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("DNAM")) out.flags = p.u8(*sub);
  p.finish();
  return out;
}

std::vector<Subrecord> encode_voice_type(const Plugin& plugin, const VoiceType& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.flags) b.add("DNAM", tio::Out{}.u8(*value.flags).take());
  return b.take();
}

Zoom decode_zoom(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "ZOOM"};
  Zoom out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("GNAM")) {
    const auto d = p.sized(*sub, 24);
    ZoomData data;
    data.fov_mult = fo4::binary::checked::read_f32(d, 0);
    data.overlay = fo4::binary::checked::read_u32(d, 4);
    data.imagespace_modifier = p.link_at(d, 8);
    data.camera_offset = {fo4::binary::checked::read_f32(d, 12), fo4::binary::checked::read_f32(d, 16),
                          fo4::binary::checked::read_f32(d, 20)};
    out.data = data;
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_zoom(const Plugin& plugin, const Zoom& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.data) {
    const auto& d = *value.data;
    b.add("GNAM", tio::Out{}
                      .f32(d.fov_mult)
                      .u32(d.overlay)
                      .u32(b.id(d.imagespace_modifier))
                      .f32(d.camera_offset[0])
                      .f32(d.camera_offset[1])
                      .f32(d.camera_offset[2])
                      .take());
  }
  return b.take();
}

}  // namespace fo4::forms
