#include "fo4/forms/definition_records.hpp"
#include "typed_record_io.hpp"

namespace fo4::forms {
namespace {

namespace c = fo4::binary::checked;
constexpr std::uint16_t k_damage_type_link_version = 78;

// --- Gameplay definition records ---

void codec_action(auto& io, auto& v) {
  io.editor_id(v.editor_id)
      .opt_bytes("CNAM", v.color)
      .opt_text("DNAM", v.notes)
      .opt_u32("TNAM", v.type)
      .opt_link("DATA", v.attraction_rule)
      .opt_localized("FULL", v.full_name);
}

void codec_location_reference_type(auto& io, auto& v) {
  io.editor_id(v.editor_id).opt_bytes("CNAM", v.color).opt_u32("TNAM", v.type);
}

void codec_aim_model(auto& io, auto& v) {
  io.editor_id(v.editor_id).opt_bin("DNAM", 64, v.data, [](auto& b, auto& d) {
    b.f32(d.cone_min_angle)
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
        .f32(d.base_stability);
  });
}

void codec_attraction_rule(auto& io, auto& v) {
  io.editor_id(v.editor_id).opt_bin("AOR2", 16, v.data, [](auto& b, auto& d) {
    b.f32(d.radius).f32(d.min_delay).f32(d.max_delay).u8(d.requires_line_of_sight).u8(d.combat_target).bytes(d.reserved);
  });
}

void codec_default_object(auto& io, auto& v) {
  io.editor_id(v.editor_id).opt_loose_link("DATA", v.object);
}

void codec_dialog_view(auto& io, auto& v) {
  io.editor_id(v.editor_id)
      .opt_link("QNAM", v.quest)
      .opt_link("BNAM", v.branch)
      .opt_raw("ENAM", v.unused_enam)
      .opt_raw("DNAM", v.unused_dnam);
}

void codec_equip_type(auto& io, auto& v) {
  io.editor_id(v.editor_id)
      .opt_links("PNAM", v.slot_parents)
      .opt_u32("DATA", v.flags)
      .opt_loose_link("ANAM", v.condition_actor_value);
}

void codec_player_reference(auto& io, auto& v) {
  io.editor_id(v.editor_id).opt_link("PLYR", v.player);
}

void codec_relationship(auto& io, auto& v) {
  io.editor_id(v.editor_id).opt_bin("DATA", 16, v.data, [](auto& b, auto& d) {
    b.link(d.parent).link(d.child).u8(d.rank).bytes(d.unknown).u8(d.flags).link(d.association_type);
  });
}

void codec_visual_effect(auto& io, auto& v) {
  io.editor_id(v.editor_id).opt_bin("DATA", 12, v.data, [](auto& b, auto& d) {
    b.link(d.effect_art).link(d.shader).u32(d.flags);
  });
}

void codec_reference_group(auto& io, auto& v) {
  io.editor_id(v.editor_id).opt_text("NNAM", v.name).opt_link("RNAM", v.reference).opt_link("PNAM", v.pack_in);
}

void codec_voice_type(auto& io, auto& v) {
  io.editor_id(v.editor_id).opt_u8("DNAM", v.flags);
}

void codec_zoom(auto& io, auto& v) {
  io.editor_id(v.editor_id).opt_bin("GNAM", 24, v.data, [](auto& b, auto& d) {
    b.f32(d.fov_mult).u32(d.overlay).link(d.imagespace_modifier).floats(d.camera_offset);
  });
}

}  // namespace

// --- Gameplay definition records ---

ActionRecord decode_action(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<ActionRecord>(plugin, key, "AACT", [](auto& io, auto& v) { codec_action(io, v); });
}
std::vector<Subrecord> encode_action(const Plugin& plugin, const ActionRecord& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_action(io, v); });
}

LocationReferenceType decode_location_reference_type(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<LocationReferenceType>(plugin, key, "LCRT", [](auto& io, auto& v) { codec_location_reference_type(io, v); });
}
std::vector<Subrecord> encode_location_reference_type(const Plugin& plugin, const LocationReferenceType& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_location_reference_type(io, v); });
}

AimModel decode_aim_model(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<AimModel>(plugin, key, "AMDL", [](auto& io, auto& v) { codec_aim_model(io, v); });
}
std::vector<Subrecord> encode_aim_model(const Plugin& plugin, const AimModel& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_aim_model(io, v); });
}

AttractionRule decode_attraction_rule(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<AttractionRule>(plugin, key, "AORU", [](auto& io, auto& v) { codec_attraction_rule(io, v); });
}
std::vector<Subrecord> encode_attraction_rule(const Plugin& plugin, const AttractionRule& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_attraction_rule(io, v); });
}

DefaultObject decode_default_object(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<DefaultObject>(plugin, key, "DFOB", [](auto& io, auto& v) { codec_default_object(io, v); });
}
std::vector<Subrecord> encode_default_object(const Plugin& plugin, const DefaultObject& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_default_object(io, v); });
}

DialogView decode_dialog_view(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<DialogView>(plugin, key, "DLVW", [](auto& io, auto& v) { codec_dialog_view(io, v); });
}
std::vector<Subrecord> encode_dialog_view(const Plugin& plugin, const DialogView& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_dialog_view(io, v); });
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
      for (std::size_t o = 0; o < data.size(); o += 8) entries.push_back({p.link_at(data, o), p.link_at(data, o + 4)});
      out.damage_types = std::move(entries);
    } else {
      std::vector<std::uint32_t> indices;
      for (std::size_t o = 0; o < data.size(); o += 4) indices.push_back(c::read_u32(data, o));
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
  return tio::decode_record<EquipType>(plugin, key, "EQUP", [](auto& io, auto& v) { codec_equip_type(io, v); });
}
std::vector<Subrecord> encode_equip_type(const Plugin& plugin, const EquipType& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_equip_type(io, v); });
}

PlayerReference decode_player_reference(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<PlayerReference>(plugin, key, "PLYR", [](auto& io, auto& v) { codec_player_reference(io, v); });
}
std::vector<Subrecord> encode_player_reference(const Plugin& plugin, const PlayerReference& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_player_reference(io, v); });
}

Relationship decode_relationship(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<Relationship>(plugin, key, "RELA", [](auto& io, auto& v) { codec_relationship(io, v); });
}
std::vector<Subrecord> encode_relationship(const Plugin& plugin, const Relationship& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_relationship(io, v); });
}

VisualEffect decode_visual_effect(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<VisualEffect>(plugin, key, "RFCT", [](auto& io, auto& v) { codec_visual_effect(io, v); });
}
std::vector<Subrecord> encode_visual_effect(const Plugin& plugin, const VisualEffect& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_visual_effect(io, v); });
}

ReferenceGroup decode_reference_group(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<ReferenceGroup>(plugin, key, "RFGP", [](auto& io, auto& v) { codec_reference_group(io, v); });
}
std::vector<Subrecord> encode_reference_group(const Plugin& plugin, const ReferenceGroup& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_reference_group(io, v); });
}

VoiceType decode_voice_type(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<VoiceType>(plugin, key, "VTYP", [](auto& io, auto& v) { codec_voice_type(io, v); });
}
std::vector<Subrecord> encode_voice_type(const Plugin& plugin, const VoiceType& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_voice_type(io, v); });
}

Zoom decode_zoom(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<Zoom>(plugin, key, "ZOOM", [](auto& io, auto& v) { codec_zoom(io, v); });
}
std::vector<Subrecord> encode_zoom(const Plugin& plugin, const Zoom& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_zoom(io, v); });
}

}  // namespace fo4::forms
