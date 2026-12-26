#include "fo4/forms/definition_records.hpp"
#include "fo4/binary/cursor.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/text/encoding.hpp"
#include "typed_record_io.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>

namespace fo4::forms {
namespace {

namespace c = fo4::binary::checked;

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
    const auto value = c::read_f32(data, offset);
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

// --- Definition records ---

void codec_pack_in(auto& io, auto& v) {
  io.editor_id(v.editor_id).bounds(v.bounds).opt_text("FLTR", v.filter).opt_link("CNAM", v.cell).opt_u32("VNAM", v.version);
}

void codec_dual_cast_data(auto& io, auto& v) {
  io.editor_id(v.editor_id).bounds(v.bounds).req_bin("DATA", 24, v, [](auto& b, auto& d) {
    b.link(d.projectile)
        .link(d.explosion)
        .link(d.effect_shader)
        .link(d.hit_effect_art)
        .link(d.impact_data_set)
        .u32(d.inherit_scale);
  });
}

void codec_sound_keyword_mapping(auto& io, auto& v) {
  io.editor_id(v.editor_id)
      .opt_link("DNAM", v.primary_descriptor)
      .opt_link("ENAM", v.exterior_tail)
      .opt_link("VNAM", v.vats_descriptor)
      .opt_f32("TNAM", v.vats_threshold)
      .many_link("KNAM", v.keywords)
      .many_bin("RNAM", 8, v.sounds, [](auto& b, auto& s) { b.u32(s.reverb_class).link(s.descriptor); });
}

void codec_collision_layer(auto& io, auto& v) {
  io.editor_id(v.editor_id)
      .opt_localized("DESC", v.description)
      .req_u32("BNAM", v.index)
      .req_bytes("FNAM", v.debug_color)
      .req_u32("GNAM", v.flags)
      .req_text("MNAM", v.name)
      .req_u32("INTV", v.interactables_count)
      .opt_links("CNAM", v.collides_with);
}

void codec_movement_type(auto& io, auto& v) {
  io.editor_id(v.editor_id)
      .opt_text("MNAM", v.name)
      .custom(
          v.speeds,
          [](tio::Parser& p, auto& speeds) {
            if (const auto* sub = p.take_if("SPED")) speeds = decode_speeds(p, *sub);
          },
          [](tio::Builder& b, const auto& speeds) {
            if (speeds) b.add("SPED", encode_speeds(*speeds));
          })
      .opt_bin("INAM", 12, v.anim_change_thresholds,
               [](auto& b, auto& t) { b.f32(t.directional).f32(t.movement_speed).f32(t.rotation_speed); })
      .opt_f32("JNAM", v.float_height)
      .opt_f32("LNAM", v.flight_angle_gain);
}

void codec_class(auto& io, auto& v) {
  io.editor_id(v.editor_id)
      .opt_localized("FULL", v.full_name)
      .opt_localized("DESC", v.description)
      .opt_text("ICON", v.icon)
      .properties(v.properties)
      .req_bin("DATA", 8, v, [](auto& b, auto& d) { b.bytes(d.unknown).f32(d.bleedout_default); });
}

void codec_association_type(auto& io, auto& v) {
  io.editor_id(v.editor_id)
      .opt_text("MPRT", v.male_parent_title)
      .opt_text("FPRT", v.female_parent_title)
      .opt_text("MCHT", v.male_child_title)
      .opt_text("FCHT", v.female_child_title)
      .req_u32("DATA", v.flags);
}

}  // namespace

// --- Definition records ---

PackIn decode_pack_in(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<PackIn>(plugin, key, "PKIN", [](auto& io, auto& v) { codec_pack_in(io, v); });
}
std::vector<Subrecord> encode_pack_in(const Plugin& plugin, const PackIn& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_pack_in(io, v); });
}

DualCastData decode_dual_cast_data(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<DualCastData>(plugin, key, "DUAL", [](auto& io, auto& v) { codec_dual_cast_data(io, v); });
}
std::vector<Subrecord> encode_dual_cast_data(const Plugin& plugin, const DualCastData& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_dual_cast_data(io, v); });
}

SoundKeywordMapping decode_sound_keyword_mapping(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<SoundKeywordMapping>(plugin, key, "KSSM", [](auto& io, auto& v) { codec_sound_keyword_mapping(io, v); });
}
std::vector<Subrecord> encode_sound_keyword_mapping(const Plugin& plugin, const SoundKeywordMapping& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_sound_keyword_mapping(io, v); });
}

CollisionLayer decode_collision_layer(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<CollisionLayer>(plugin, key, "COLL", [](auto& io, auto& v) { codec_collision_layer(io, v); });
}
std::vector<Subrecord> encode_collision_layer(const Plugin& plugin, const CollisionLayer& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_collision_layer(io, v); });
}

MovementType decode_movement_type(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<MovementType>(plugin, key, "MOVT", [](auto& io, auto& v) { codec_movement_type(io, v); });
}
std::vector<Subrecord> encode_movement_type(const Plugin& plugin, const MovementType& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_movement_type(io, v); });
}

ClassRecord decode_class(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<ClassRecord>(plugin, key, "CLAS", [](auto& io, auto& v) { codec_class(io, v); });
}
std::vector<Subrecord> encode_class(const Plugin& plugin, const ClassRecord& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_class(io, v); });
}

AssociationType decode_association_type(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<AssociationType>(plugin, key, "ASTP", [](auto& io, auto& v) { codec_association_type(io, v); });
}
std::vector<Subrecord> encode_association_type(const Plugin& plugin, const AssociationType& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_association_type(io, v); });
}

std::vector<PluginCollisionLayer> collect_plugin_collision_layers(const Plugin& plugin) {
  constexpr auto k_coll = Signature::from_string("COLL");
  constexpr auto k_bnam = Signature::from_string("BNAM");
  constexpr auto k_mnam = Signature::from_string("MNAM");
  std::vector<PluginCollisionLayer> out;
  for (const auto* record : collect_records(plugin)) {
    if (record->header.signature != k_coll) continue;
    std::optional<std::uint32_t> index;
    std::string name;
    for (const auto& subrecord : record->subrecords) {
      if (subrecord.signature == k_bnam && subrecord.data.size() == 4) {
        index = binary::Cursor(subrecord.data).read_u32();
      } else if (subrecord.signature == k_mnam) {
        const auto end = std::find(subrecord.data.begin(), subrecord.data.end(), std::byte{0});
        name = text::windows1252_to_utf8(std::string(
            reinterpret_cast<const char*>(subrecord.data.data()),
            static_cast<std::size_t>(end - subrecord.data.begin())));
      }
    }
    if (index.has_value()) out.push_back(PluginCollisionLayer{*index, std::move(name)});
  }
  return out;
}

}  // namespace fo4::forms
