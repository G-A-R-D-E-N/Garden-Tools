#include "fo4/environment/placed.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "record_reader.hpp"
#include "fo4/core/error.hpp"
#include "fo4/environment/material_swap.hpp"
#include "fo4/environment/world.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <initializer_list>
#include <string>

namespace fo4::env {
namespace {

using detail::Reader;

enum class Section { none, map_marker, room, patrol };

std::optional<std::string_view> cstring(const Subrecord& subrecord) noexcept {
  const auto& data = subrecord.data;
  const auto nul = std::find(data.begin(), data.end(), std::byte{0});
  if (nul == data.end()) return std::nullopt;
  const auto* begin = reinterpret_cast<const char*>(data.data());
  return std::string_view{begin, static_cast<std::size_t>(nul - data.begin())};
}

class PlacedDecoder {
public:
  PlacedDecoder(const Environment& env, const RecordRef& ref) : env_(env), ref_(ref), reader_(env, ref) {}

  PlacedReferenceData run() {
    data_.signature = ref_.record->header.signature;
    for (const auto& subrecord : ref_.record->subrecords) visit(subrecord);
    return std::move(data_);
  }

private:
  void require_size(const Subrecord& sub, std::size_t size) const {
    if (sub.data.size() != size) reader_.fail(sub.signature, "must be " + std::to_string(size) + " bytes");
  }

  void require_multiple(const Subrecord& sub, std::size_t unit) const {
    if (sub.data.size() % unit != 0) {
      reader_.fail(sub.signature, "must be a multiple of " + std::to_string(unit) + " bytes");
    }
  }

  void once(bool present, const Subrecord& sub) const {
    if (present) reader_.fail(sub.signature, "appears more than once");
  }

  FormKey link(const Subrecord& sub, std::size_t offset = 0) const {
    return reader_.link_at(sub, offset);
  }

  std::optional<FormKey> single_link(const Subrecord& sub, const std::optional<FormKey>& current) const {
    once(current.has_value(), sub);
    require_size(sub, 4);
    return link(sub);
  }

  void in_section(const Subrecord& sub, Section expected) const {
    if (section_ != expected) reader_.fail(sub.signature, "appears outside its section");
  }

  RecordName marker_name(const Subrecord& sub) const {
    const auto& owner = env_.plugin(ref_.plugin);
    if (owner.header.tes4_flags.is_localized()) {
      if (sub.data.size() != 4) return {NameKind::malformed, {}, 0};
      return {NameKind::string_id, {}, Reader::u32(sub, 0)};
    }
    const auto text = zstring_view(sub);
    if (!text) return {NameKind::malformed, {}, 0};
    return {NameKind::inline_text, *text, 0};
  }

  void visit(const Subrecord& sub) {
    const auto s = sub.signature;

    if (section_ == Section::map_marker && (s == sig("FNAM") || s == sig("FULL") || s == sig("TNAM"))) {
      auto& marker = *data_.map_marker;
      if (s == sig("FNAM")) {
        once(marker.flags.has_value(), sub);
        require_size(sub, 1);
        marker.flags = std::to_integer<std::uint8_t>(sub.data[0]);
      } else if (s == sig("FULL")) {
        once(marker.name.kind != NameKind::absent, sub);
        marker.name = marker_name(sub);
      } else {
        once(marker.type.has_value(), sub);
        require_size(sub, 2);
        marker.type = std::to_integer<std::uint8_t>(sub.data[0]);
      }
      return;
    }
    if (section_ == Section::room && (s == sig("LNAM") || s == sig("INAM") || s == sig("XLRM"))) {
      auto& room = *data_.room;
      if (s == sig("LNAM")) {
        room.lighting_template = single_link(sub, room.lighting_template);
      } else if (s == sig("INAM")) {
        room.image_space = single_link(sub, room.image_space);
      } else {
        require_size(sub, 4);
        room.linked_rooms.push_back(link(sub));
      }
      return;
    }
    if (section_ == Section::patrol &&
        (s == sig("XPPA") || s == sig("INAM") || s == sig("PDTO") || s == sig("TNAM"))) {
      auto& patrol = data_.patrols.back();
      if (s == sig("XPPA")) {
        require_size(sub, 0);
      } else if (s == sig("INAM")) {
        patrol.idle = single_link(sub, patrol.idle);
      } else if (s == sig("TNAM")) {
        patrol.topic = single_link(sub, patrol.topic);
      } else {
        require_size(sub, 8);
        TopicReference topic;
        topic.type = Reader::u32(sub, 0);
        if (topic.type == 0) {
          topic.topic = link(sub, 4);
        } else if (topic.type == 1) {
          topic.subtype = Reader::u32(sub, 4);
        } else {
          reader_.fail(s, "has an unknown topic type");
        }
        patrol.topics.push_back(topic);
      }
      return;
    }
    section_ = Section::none;
    if (s == sig("FNAM") || s == sig("FULL") || s == sig("TNAM") || s == sig("LNAM") ||
        s == sig("INAM") || s == sig("XLRM") || s == sig("XPPA") || s == sig("PDTO")) {
      reader_.fail(s, "appears outside its section");
    }

    if (s == sig("NAME")) {
      data_.base = single_link(sub, data_.base);
    } else if (s == sig("DATA")) {
      once(data_.position.has_value(), sub);
      require_size(sub, 24);
      data_.position = reader_.vec3(sub, 0);
      data_.rotation = reader_.vec3(sub, 12);
    } else if (s == sig("XSCL")) {
      once(data_.scale.has_value(), sub);
      require_size(sub, 4);
      data_.scale = Reader::f32(sub, 0);
    } else if (s == sig("XLYR")) {
      data_.layer = single_link(sub, data_.layer);
    } else if (s == sig("XEZN")) {
      data_.encounter_zone = single_link(sub, data_.encounter_zone);
    } else if (s == sig("XEMI")) {
      data_.emittance = single_link(sub, data_.emittance);
    } else if (s == sig("XRDS")) {
      once(data_.radius.has_value(), sub);
      require_size(sub, 4);
      data_.radius = Reader::f32(sub, 0);
    } else if (s == sig("XLOC")) {
      once(data_.lock.has_value(), sub);
      if (sub.data.size() == 16) {
        LockData lock;
        lock.level = std::to_integer<std::uint8_t>(sub.data[0]);
        lock.key = link(sub, 4);
        lock.flags = std::to_integer<std::uint8_t>(sub.data[8]);
        data_.lock = lock;
      }
    } else if (s == sig("XLIG")) {
      once(data_.light_data.has_value(), sub);
      if (sub.data.size() != 16 && sub.data.size() != 20 && sub.data.size() != 24) {
        reader_.fail(s, "must be 16, 20 or 24 bytes");
      }
      PlacedLightData light;
      light.fov = Reader::f32(sub, 0);
      light.fade = Reader::f32(sub, 4);
      light.end_distance_cap = Reader::f32(sub, 8);
      light.shadow_depth_bias = Reader::f32(sub, 12);
      if (sub.data.size() >= 20) light.near_clip = Reader::f32(sub, 16);
      if (sub.data.size() >= 24) light.volumetric_intensity = Reader::f32(sub, 20);
      data_.light_data = light;
    } else if (s == sig("XLRL")) {
      data_.location_reference = single_link(sub, data_.location_reference);
    } else if (s == sig("XATR")) {
      data_.attach_ref = single_link(sub, data_.attach_ref);
    } else if (s == sig("XLRT")) {
      once(!data_.location_ref_types.empty(), sub);
      require_multiple(sub, 4);
      for (std::size_t offset = 0; offset < sub.data.size(); offset += 4) {
        data_.location_ref_types.push_back(link(sub, offset));
      }
    } else if (s == sig("XESP")) {
      once(data_.enable_parent.has_value(), sub);
      if (sub.data.size() != 4 && sub.data.size() != 8) reader_.fail(s, "must be 4 or 8 bytes");
      EnableParent parent{link(sub), std::nullopt};
      if (sub.data.size() == 8) parent.flags = std::to_integer<std::uint8_t>(sub.data[4]);
      data_.enable_parent = parent;
    } else if (s == sig("XOWN")) {
      once(data_.ownership.has_value(), sub);
      if (sub.data.size() != 4 && sub.data.size() != 12) reader_.fail(s, "must be 4 or 12 bytes");
      Ownership ownership{link(sub), std::nullopt};
      if (sub.data.size() == 12) ownership.no_crime = sub.data[8] != std::byte{0};
      data_.ownership = ownership;
    } else if (s == sig("XRNK")) {
      once(data_.faction_rank.has_value(), sub);
      require_size(sub, 4);
      data_.faction_rank = Reader::i32(sub, 0);
    } else if (s == sig("XLKR")) {
      if (sub.data.size() == 4) {
        data_.linked_references.push_back({link(sub), FormKey{}});
      } else if (sub.data.size() == 8) {
        data_.linked_references.push_back({link(sub), link(sub, 4)});
      } else {
        reader_.fail(s, "must be 4 or 8 bytes");
      }
    } else if (s == sig("XAPD")) {
      once(data_.activate_parent_flags.has_value(), sub);
      require_size(sub, 1);
      data_.activate_parent_flags = std::to_integer<std::uint8_t>(sub.data[0]);
    } else if (s == sig("XAPR")) {
      require_size(sub, 8);
      data_.activate_parents.push_back({link(sub), Reader::f32(sub, 4)});
    } else if (s == sig("MNAM")) {
      once(data_.comments.has_value(), sub);
      const auto text = cstring(sub);
      if (!text) reader_.fail(s, "is not NUL-terminated");
      data_.comments = text;
    } else if (s == sig("XIS2")) {
      require_size(sub, 0);
      data_.ignored_by_sandbox = true;
    } else if (s == sig("ONAM")) {
      require_size(sub, 0);
      data_.open_by_default = true;
    } else if (s == sig("XLKT")) {
      require_size(sub, 0);
      data_.linked_ref_transient = true;
    } else if (s == sig("XMBP")) {
      require_size(sub, 0);
      data_.multi_bound_primitive = true;
    } else if (s == sig("XMRK")) {
      once(data_.map_marker.has_value(), sub);
      require_size(sub, 0);
      data_.map_marker.emplace();
      section_ = Section::map_marker;
    } else if (s == sig("XTEL")) {
      once(data_.teleport.has_value(), sub);
      if (sub.data.size() != 32 && sub.data.size() != 36) reader_.fail(s, "must be 32 or 36 bytes");
      data_.teleport = Teleport{link(sub), reader_.vec3(sub, 4), reader_.vec3(sub, 16),
                                Reader::u32(sub, 28), FormKey{}};
      if (sub.data.size() == 36) data_.teleport->transition_interior = link(sub, 32);
    } else if (s == sig("XPRM")) {
      once(data_.primitive.has_value(), sub);
      require_size(sub, 32);
      data_.primitive = Primitive{reader_.vec3(sub, 0),
                                  {Reader::f32(sub, 12), Reader::f32(sub, 16), Reader::f32(sub, 20),
                                   Reader::f32(sub, 24)},
                                  Reader::u32(sub, 28)};
    } else if (s == sig("XBSD")) {
      once(data_.spline.has_value(), sub);
      if (sub.data.size() < 20) reader_.fail(s, "is shorter than 20 bytes");
      Spline spline{Reader::f32(sub, 0), Reader::f32(sub, 4), reader_.vec3(sub, 8), std::nullopt};
      const auto flag = spline_flag_offset(ref_.record->header.form_version);
      if (sub.data.size() > flag) spline.wind_detached_end = sub.data[flag] != std::byte{0};
      data_.spline = spline;
    } else if (s == sig("XPOD")) {
      once(!data_.portals.empty(), sub);
      require_multiple(sub, 8);
      for (std::size_t offset = 0; offset < sub.data.size(); offset += 8) {
        data_.portals.push_back({link(sub, offset), link(sub, offset + 4)});
      }
    } else if (s == sig("XPTL")) {
      once(data_.room_portal.has_value(), sub);
      require_size(sub, 36);
      data_.room_portal = SizePositionRotation{
          Reader::f32(sub, 0), Reader::f32(sub, 4), reader_.vec3(sub, 8),
          {Reader::f32(sub, 20), Reader::f32(sub, 24), Reader::f32(sub, 28), Reader::f32(sub, 32)}};
    } else if (s == sig("XRMR")) {
      once(data_.room.has_value(), sub);
      require_size(sub, 4);
      data_.room = RoomBounds{std::to_integer<std::uint8_t>(sub.data[0]),
                              std::to_integer<std::uint8_t>(sub.data[1]), std::nullopt,
                              std::nullopt, {}};
      data_.room->link_flags = Reader::u16(sub, 2);
      section_ = Section::room;
    } else if (s == sig("XPRD")) {
      require_size(sub, 4);
      data_.patrols.push_back(Patrol{Reader::f32(sub, 0), std::nullopt, {}, std::nullopt});
      section_ = Section::patrol;
    } else if (s == sig("XCNT")) {
      once(data_.count.has_value(), sub);
      require_size(sub, 4);
      data_.count = Reader::i32(sub, 0);
    } else if (s == sig("XHLT")) {
      if (sub.data.size() == 4) data_.health = Reader::u32(sub, 0);
    } else if (s == sig("XHTW")) {
      if (sub.data.size() == 4) data_.head_tracking_weight = Reader::f32(sub, 0);
    } else if (s == sig("XACT")) {
      if (sub.data.size() == 4) data_.action_flags = Reader::u32(sub, 0);
    } else if (s == sig("XMBR")) {
      if (sub.data.size() == 4) data_.multibound_reference = link(sub);
    } else if (s == sig("XALP")) {
      if (sub.data.size() == 2) {
        data_.alpha = std::array<std::uint8_t, 2>{std::to_integer<std::uint8_t>(sub.data[0]),
                                                  std::to_integer<std::uint8_t>(sub.data[1])};
      }
    } else if (s == sig("XLCM")) {
      once(data_.level_modifier.has_value(), sub);
      require_size(sub, 4);
      data_.level_modifier = Reader::i32(sub, 0);
    } else if (s == sig("VMAD")) {
      once(data_.scripts.has_value(), sub);
      decode_scripts(sub);
    }
  }

  void decode_scripts(const Subrecord& sub) {
    Scripts scripts;
    try {
      scripts.raw = read_vmad_scripts(sub.data);
    } catch (const parse_error& error) {
      reader_.fail(sub.signature, std::string("is malformed: ") + error.what());
    }
    for (const auto& raw : scripts.raw.scripts) {
      Script script{raw.name, raw.flags, {}};
      for (const auto& property : raw.properties) {
        ScriptProperty out;
        out.name = property.name;
        out.type = property.type;
        out.flags = property.flags;
        if (property.object) out.object = env_.resolve_link(ref_, *property.object);
        out.alias = property.alias;
        out.text = property.text;
        out.integer = property.integer;
        out.real = property.real;
        out.boolean = property.boolean;
        out.element_count = property.element_count;
        if (property.object_elements) {
          auto& keys = out.object_elements.emplace();
          for (const auto& element : *property.object_elements) keys.push_back(env_.resolve_link(ref_, element.object));
        }
        if (property.struct_elements) {
          auto& structs = out.struct_member_objects.emplace();
          for (const auto& value : *property.struct_elements) {
            auto& members = structs.emplace_back();
            for (const auto& member : value.members) {
              auto& object = members.emplace_back();
              if (member.object) object = env_.resolve_link(ref_, member.object->object);
            }
          }
        }
        script.properties.push_back(std::move(out));
      }
      scripts.scripts.push_back(std::move(script));
    }
    data_.scripts = std::move(scripts);
  }

  const Environment& env_;
  const RecordRef& ref_;
  Reader reader_;
  PlacedReferenceData data_;
  Section section_{Section::none};
};

}

PlacedReferenceData decode_placed_reference(const Environment& env, const RecordRef& ref) {
  if (ref.record == nullptr || !is_placed_reference_signature(ref.record->header.signature)) {
    throw WorldDecodeError("expected a placed reference record");
  }
  return PlacedDecoder(env, ref).run();
}

std::optional<std::string_view> primary_model_path(const RecordRef& ref) noexcept {
  if (ref.record == nullptr) return std::nullopt;
  const auto signature = ref.record->header.signature;
  if (signature == sig("SCOL")) return std::nullopt;
  const auto first_path = [&](Signature wanted) -> std::optional<std::string_view> {
    for (const auto& subrecord : ref.record->subrecords) {
      if (subrecord.signature != wanted) continue;
      const auto text = cstring(subrecord);
      if (text && !text->empty()) return text;
      return std::nullopt;
    }
    return std::nullopt;
  };
  if (signature == sig("ARMO")) {
    if (auto male = first_path(sig("MOD2"))) return male;
    return first_path(sig("MOD4"));
  }
  static constexpr std::array modeled{
      sig("ACTI"), sig("ADDN"), sig("ALCH"), sig("AMMO"), sig("ANIO"), sig("ARTO"), sig("BOOK"), sig("BPTD"),
      sig("CAMS"), sig("CLMT"), sig("CONT"), sig("DOOR"), sig("EFSH"), sig("EXPL"), sig("FLOR"), sig("FURN"),
      sig("GRAS"), sig("HAZD"), sig("HDPT"), sig("IDLM"), sig("INGR"), sig("IPCT"), sig("KEYM"), sig("LIGH"),
      sig("LVLN"), sig("MATO"), sig("MISC"), sig("MSTT"), sig("NOTE"), sig("OMOD"), sig("PROJ"), sig("STAT"),
      sig("TACT"), sig("TERM"), sig("TREE"), sig("WEAP")};
  if (std::ranges::find(modeled, signature) == modeled.end()) return std::nullopt;
  return first_path(sig("MODL"));
}

}

namespace fo4::env {
namespace {

using detail::Reader;

std::optional<Signature> primary_model_field(const RecordRef& ref, char field) {
  if (ref.record->header.signature == sig("SCOL")) return Signature{'M', 'O', 'D', field};
  const auto path = primary_model_path(ref);
  if (!path) return std::nullopt;
  auto slot = '0';
  if (ref.record->header.signature == sig("ARMO")) {
    slot = '4';
    for (const auto& sub : ref.record->subrecords) {
      if (sub.signature != sig("MOD2")) continue;
      if (path->data() == reinterpret_cast<const char*>(sub.data.data())) slot = '2';
      break;
    }
  }
  return slot == '0' ? Signature{'M', 'O', 'D', field} : Signature{'M', 'O', slot, field};
}

std::optional<float> armor_color_remapping_index(const Environment& env, const RecordRef& ref) {
  const auto path = primary_model_path(ref);
  if (!path) return std::nullopt;
  const Reader reader(env, ref);
  const Subrecord* found = nullptr;
  bool in_model = false;
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature == sig("MOD2") || sub.signature == sig("MOD4")) {
      in_model = path->data() == reinterpret_cast<const char*>(sub.data.data());
    } else if (in_model && sub.signature == sig("MODC")) {
      if (found != nullptr) reader.fail(sub.signature, "appears more than once in a model");
      found = &sub;
    }
  }
  if (found == nullptr) return std::nullopt;
  if (found->data.size() != 4) reader.fail(found->signature, "must be 4 bytes");
  return Reader::f32(*found, 0);
}

}

std::vector<MaterialSubstitution> decode_material_swap(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig("MSWP"));
  std::vector<MaterialSubstitution> out;
  for (const auto& sub : ref.record->subrecords) {
    const auto s = sub.signature;
    if (s == sig("BNAM")) {
      const auto path = zstring_view(sub);
      if (!path) reader.fail(s, "is not a single NUL-terminated string");
      out.push_back({*path, std::nullopt, std::nullopt});
    } else if (s == sig("SNAM") || s == sig("CNAM")) {
      if (out.empty()) reader.fail(s, "does not follow a BNAM");
      auto& substitution = out.back();
      if (s == sig("SNAM")) {
        if (substitution.replacement_material) reader.fail(s, "appears more than once in a substitution");
        const auto path = zstring_view(sub);
        if (!path) reader.fail(s, "is not a single NUL-terminated string");
        substitution.replacement_material = path;
      } else {
        if (substitution.color_remapping_index) reader.fail(s, "appears more than once in a substitution");
        if (sub.data.size() != 4) reader.fail(s, "must be 4 bytes");
        substitution.color_remapping_index = Reader::f32(sub, 0);
      }
    }
  }
  return out;
}

std::optional<FormKey> placed_material_swap(const Environment& env, const RecordRef& ref) {
  if (ref.record == nullptr || !is_placed_reference_signature(ref.record->header.signature)) {
    throw WorldDecodeError("expected a placed reference record");
  }
  return Reader(env, ref).link(sig("XMSP"));
}

std::optional<FormKey> primary_model_material_swap(const Environment& env, const RecordRef& ref) {
  const auto field = primary_model_field(ref, 'S');
  return field ? Reader(env, ref).link(*field) : std::nullopt;
}

std::optional<float> primary_model_color_remapping_index(const Environment& env, const RecordRef& ref) {
  if (ref.record->header.signature == sig("ARMO")) return armor_color_remapping_index(env, ref);
  const auto field = primary_model_field(ref, 'C');
  return field ? Reader(env, ref).f32(*field) : std::nullopt;
}

}

namespace fo4::env {
namespace {

using detail::Reader;
}

std::vector<RaceSubgraphRow> decode_race_subgraphs(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("RACE"));
  std::vector<RaceSubgraphRow> rows;
  RaceSubgraphRow row;
  bool open = false;
  for (const auto& sub : ref.record->subrecords) {
    const auto tag = sub.signature;
    if (tag == sig("SAKD") || tag == sig("STKD")) {
      if (sub.data.size() != 4) r.fail(tag, "must be 4 bytes");
      (tag == sig("SAKD") ? row.actor_keywords : row.target_keywords).push_back(r.link_at(sub, 0));
      open = true;
    } else if (tag == sig("SGNM")) {
      const auto value = zstring_view(sub);
      if (!value || row.behavior_graph) r.fail(tag, "invalid or duplicate stored string");
      row.behavior_graph = *value;
      open = true;
    } else if (tag == sig("SAPT")) {
      const auto value = zstring_view(sub);
      if (!value) r.fail(tag, "invalid stored string");
      row.path_prefixes.push_back(*value);
      open = true;
    } else if (tag == sig("SRAF")) {
      if (sub.data.size() != 4) r.fail(tag, "must be 4 bytes");
      row.role = Reader::u16(sub, 0);
      row.perspective = Reader::u16(sub, 2);
      rows.push_back(std::move(row));
      row = {};
      open = false;
    }
  }
  if (open) r.fail(sig("SRAF"), "subgraph block is not closed");
  return rows;
}

RaceBehaviorGraphs decode_race_behavior_graphs(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("RACE"));
  RaceBehaviorGraphs out;
  std::optional<std::string_view>* slot = nullptr;
  bool in_section = false;
  for (const auto& sub : ref.record->subrecords) {
    const auto tag = sub.signature;
    if (tag == sig("NAM3")) {
      in_section = true;
    } else if (!in_section) {
      continue;
    } else if (tag == sig("MNAM")) {
      slot = &out.male;
    } else if (tag == sig("FNAM")) {
      slot = &out.female;
    } else if (tag == sig("MODL")) {
      const auto value = zstring_view(sub);
      if (!value || slot == nullptr || *slot) r.fail(tag, "invalid, unmarked or duplicate behavior graph path");
      *slot = *value;
    } else if (tag != sig("MODT") && tag != sig("MODC") && tag != sig("MODS") && tag != sig("MODF")) {
      break;
    }
  }
  return out;
}

std::vector<FormKey> decode_furniture_keywords(const Environment& env, const RecordRef& ref) {
  static_cast<void>(Reader(env, ref, sig("FURN")));
  return decode_record_keywords(env, ref);
}

std::vector<FormKey> decode_form_list_members(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("FLST"));
  std::vector<FormKey> out;
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature != sig("LNAM")) continue;
    if (sub.data.size() != 4) r.fail(sig("LNAM"), "must be 4 bytes");
    out.push_back(r.link_at(sub, 0));
  }
  return out;
}

std::vector<FormKey> decode_record_keywords(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref);
  const auto* kwda = r.unique(sig("KWDA"));
  const auto* ksiz = r.sized(sig("KSIZ"), 4);
  std::vector<FormKey> out;
  if (kwda == nullptr) {
    if (ksiz != nullptr && Reader::u32(*ksiz, 0) != 0) r.fail(sig("KSIZ"), "count without KWDA");
    return out;
  }
  if (kwda->data.size() % 4 != 0 || (ksiz != nullptr && Reader::u32(*ksiz, 0) != kwda->data.size() / 4)) {
    r.fail(sig("KWDA"), "size does not match KSIZ");
  }
  for (std::size_t at = 0; at < kwda->data.size(); at += 4) out.push_back(r.link_at(*kwda, at));
  return out;
}

}

namespace fo4::env {
namespace {

using detail::Reader;
const Subrecord* one(const Reader& r, std::span<const Subrecord> subs, Signature tag, std::size_t size) {
  const Subrecord* found = nullptr;
  for (const auto& sub : subs) {
    if (sub.signature != tag) continue;
    if (found || sub.data.size() != size) r.fail(tag, "duplicate or malformed scoped field");
    found = &sub;
  }
  return found;
}

std::optional<FormKey> link(const Reader& r, std::span<const Subrecord> subs, Signature tag) {
  const auto* sub = one(r, subs, tag, 4);
  return sub ? std::optional{r.link_at(*sub, 0)} : std::nullopt;
}

std::vector<CtdaCondition> conditions(const Reader& r, std::size_t begin, std::size_t end) {
  try { return read_ctda_conditions_in(*r.ref().record, begin, end); }
  catch (const std::exception& error) { r.fail(sig("CTDA"), error.what()); }
}

std::optional<std::string_view> text(const Reader& r, Signature tag) {
  const auto* sub = r.unique(tag); if (!sub) return std::nullopt;
  const auto value = zstring_view(*sub); if (!value) r.fail(tag, "invalid stored string"); return value;
}

template <std::size_t N>
std::optional<std::array<float, N>> floats(const Reader& r, Signature tag) {
  const auto* sub = r.sized(tag, N * 4); if (!sub) return std::nullopt;
  std::array<float, N> out{}; for (std::size_t i = 0; i < N; ++i) out[i] = Reader::f32(*sub, i * 4); return out;
}

std::vector<float> variable_floats(const Reader& r, Signature tag, std::size_t minimum, std::size_t maximum) {
  const auto* sub = r.unique(tag); if (!sub) return {};
  if (sub->data.size() < minimum * 4 || sub->data.size() > maximum * 4 || sub->data.size() % 4 != 0)
    r.fail(tag, "unsupported stored array size");
  std::vector<float> out; for (std::size_t i = 0; i < sub->data.size(); i += 4) out.push_back(Reader::f32(*sub, i)); return out;
}

}

Package decode_package(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("PACK")); Package out; const auto subs = std::span{ref.record->subrecords};
  if (const auto* sub = r.sized(sig("PKDT"), 12)) out.data = PackageData{Reader::u32(*sub, 0),
      std::to_integer<std::uint8_t>(sub->data[4]), std::to_integer<std::uint8_t>(sub->data[5]),
      std::to_integer<std::uint8_t>(sub->data[6]), std::to_integer<std::uint8_t>(sub->data[7]), Reader::u16(*sub, 8), Reader::u16(*sub, 10)};
  if (const auto* sub = r.sized(sig("PSDT"), 12)) out.schedule = PackageSchedule{
      static_cast<std::int8_t>(std::to_integer<std::uint8_t>(sub->data[0])),
      static_cast<std::int8_t>(std::to_integer<std::uint8_t>(sub->data[1])),
      static_cast<std::int8_t>(std::to_integer<std::uint8_t>(sub->data[2])),
      static_cast<std::int8_t>(std::to_integer<std::uint8_t>(sub->data[3])),
      static_cast<std::int8_t>(std::to_integer<std::uint8_t>(sub->data[4])), Reader::u32(*sub, 8)};
  std::size_t boundary = subs.size();
  if (const auto* sub = r.sized(sig("PKCU"), 12)) {
    boundary = static_cast<std::size_t>(sub - subs.data());
    out.counter = PackageCounter{Reader::u32(*sub, 0), Reader::u32(*sub, 8), r.link_at(*sub, 4)};
    out.opaque = subs.subspan(boundary + 1);
  }
  out.combat_style = link(r, subs.first(boundary), sig("CNAM")); out.owner_quest = link(r, subs.first(boundary), sig("QNAM"));
  out.conditions = conditions(r, 0, boundary);
  if (const auto* sub = r.unique(sig("IDLA"))) {
    if (sub->data.size() % 4 != 0) r.fail(sig("IDLA"), "must be a whole number of form links");
    for (std::size_t i = 0; i < sub->data.size(); i += 4) out.idle_animations.push_back(r.link_at(*sub, i));
  }
  for (std::size_t i = 0; i < subs.size(); ++i) {
    const auto& sub = subs[i];
    if (sub.signature == sig("PLDT") && (sub.data.size() == 8 || sub.data.size() == 12 || sub.data.size() == 16)) {
      const auto type = Reader::i32(sub, 0);
      if (type < 0 || type > 14) continue;
      PackageLocation location{i, type, Reader::u32(sub, 4), {}, {}, {}};
      if (sub.data.size() >= 12) location.radius = Reader::i32(sub, 8);
      if (sub.data.size() == 16) location.item_index = Reader::u32(sub, 12);
      if (type == 0 || type == 1 || type == 4 || type == 6) location.form = r.link_at(sub, 4);
      out.locations.push_back(std::move(location));
    } else if (sub.signature == sig("PTDA") && sub.data.size() == 12) {
      const auto type = Reader::i32(sub, 0);
      if (type < 0 || type > 8) continue;
      PackageTarget target{i, type, Reader::u32(sub, 4), Reader::i32(sub, 8), {}};
      if (type == 0 || type == 1 || type == 3 || type == 7) target.form = r.link_at(sub, 4);
      out.targets.push_back(std::move(target));
    }
  }
  const Signature tags[] = {sig("POBA"), sig("POEA"), sig("POCA")};
  std::optional<FormKey>* outputs[] = {&out.begin_idle, &out.end_idle, &out.change_idle};
  for (std::size_t t = 0; t < 3; ++t) {
    const auto* marker = one(r, subs, tags[t], 0); if (!marker) continue;
    const auto at = static_cast<std::size_t>(marker - subs.data());
    std::size_t end = at + 1;
    while (end < subs.size() && subs[end].signature != sig("POBA") && subs[end].signature != sig("POEA") &&
           subs[end].signature != sig("POCA")) ++end;
    const auto block = subs.subspan(at + 1, end - at - 1);
    *outputs[t] = link(r, block, sig("INAM"));
    for (const auto& entry : block) {
      if (entry.signature != sig("PDTO") || entry.data.size() != 8) continue;
      PackageEventTopic topic{static_cast<std::uint32_t>(t), Reader::u32(entry, 0), Reader::u32(entry, 4), {}};
      if (topic.type == 0 && topic.value != 0) topic.form = r.link_at(entry, 4);
      out.event_topics.push_back(std::move(topic));
    }
  }
  return out;
}

CombatStyle decode_combat_style(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("CSTY")); CombatStyle out;
  out.general = floats<12>(r, sig("CSGD")); out.melee = variable_floats(r, sig("CSME"), 9, 10);
  out.long_range = variable_floats(r, sig("CSLR"), 3, 5); out.flight = floats<8>(r, sig("CSFL"));
  out.ranged_accuracy = r.f32(sig("CSRA")); out.cover_search = r.f32(sig("CSCV"));
  if (const auto* sub = r.sized(sig("CSCR"), 44)) {
    CombatCloseRange close; for (std::size_t i = 0; i < close.values.size(); ++i) close.values[i] = Reader::f32(*sub, i * 4);
    close.throw_max_targets = Reader::u32(*sub, 36); close.flank_variance = Reader::f32(*sub, 40); out.close_range = close;
  }
  if (const auto* sub = r.sized(sig("DATA"), 4)) out.flags = Reader::u32(*sub, 0);
  return out;
}

Idle decode_idle(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("IDLE")); Idle out;
  if (const auto* sub = r.sized(sig("ANAM"), 8)) { out.parent = r.link_at(*sub, 0); out.previous = r.link_at(*sub, 4); }
  if (const auto* sub = r.sized(sig("DATA"), 6)) out.data = IdleData{
      std::to_integer<std::uint8_t>(sub->data[0]), std::to_integer<std::uint8_t>(sub->data[1]),
      std::to_integer<std::uint8_t>(sub->data[2]), std::to_integer<std::uint8_t>(sub->data[3]), Reader::u16(*sub, 4)};
  out.behavior_graph = text(r, sig("DNAM")); out.animation_event = text(r, sig("ENAM")); out.animation_file = text(r, sig("GNAM"));
  out.conditions = conditions(r, 0, ref.record->subrecords.size()); return out;
}

namespace {

std::string ascii_lower(std::string_view value) {
  std::string out;
  out.reserve(value.size());
  for (const char ch : value) {
    out.push_back(ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch);
  }
  return out;
}

bool contains_any(std::string_view lowered, std::initializer_list<std::string_view> needles) {
  for (const auto needle : needles) {
    if (lowered.find(needle) != std::string_view::npos) return true;
  }
  return false;
}

}  // namespace

IdlePairedInfo classify_idle_paired(const Idle& idle) {
  IdlePairedInfo info;
  info.idle = idle;
  if (idle.data) {
    const std::uint8_t f = idle.data->flags;
    info.is_parent = (f & k_idle_flag_parent) != 0;
    info.is_sequence = (f & k_idle_flag_sequence) != 0;
    info.no_attacking = (f & k_idle_flag_no_attacking) != 0;
    info.is_blocking = (f & k_idle_flag_blocking) != 0;
  }
  const std::string event_lower = idle.animation_event ? ascii_lower(*idle.animation_event) : std::string{};
  const std::string file_lower = idle.animation_file ? ascii_lower(*idle.animation_file) : std::string{};
  const bool has_paired_event =
      event_lower.starts_with("pa_") || contains_any(event_lower, {"paired"});
  const bool has_killmove =
      contains_any(event_lower, {"killmove", "finishingmove", "decap"}) ||
      contains_any(file_lower, {"killmove", "finishingmove", "decap"});
  const bool has_paired_file = !file_lower.empty();
  bool has_target = false;
  for (const auto& cond : idle.conditions) {
    if (cond.run_on == 1u || cond.run_on == 3u) {
      has_target = true;
      break;
    }
  }
  info.has_target_condition = has_target;
  info.is_killmove = has_killmove;
  info.is_paired = has_paired_event || has_killmove || has_paired_file || has_target;
  if (info.is_paired) {
    info.actor_count = 2;
    info.actor_slot_mask = k_idle_actor_slot_subject | k_idle_actor_slot_target;
  } else if (!event_lower.empty() || (idle.behavior_graph && !idle.behavior_graph->empty())) {
    info.actor_count = 1;
    info.actor_slot_mask = k_idle_actor_slot_subject;
  }
  return info;
}

IdlePairedInfo decode_idle_paired(const Environment& env, const RecordRef& ref) {
  return classify_idle_paired(decode_idle(env, ref));
}

}
