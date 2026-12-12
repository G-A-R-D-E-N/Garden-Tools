#include "fo4/forms/placed_projectile.hpp"

#include "../typed_record_io.hpp"

#include <algorithm>

namespace fo4::forms {
namespace {

constexpr std::array<const char*, 33> k_order = {
    "EDID", "VMAD", "NAME", "XEZN", "XHTW", "XFVC", "XPWR", "XLKR", "XAPD", "XAPR", "XASP", "XATP",
    "XAMC", "XLKT", "XLYR", "XMSP", "XRFG", "XCVR", "XESP", "XOWN", "XRNK", "XRGD", "XRGB", "XHLT",
    "XEMI", "XMBR", "XIS2", "XLRT", "XLRL", "XSCL", "XLOD", "DATA", "MNAM"};

constexpr std::array<const char*, 8> k_signatures = {"PARW", "PBAR", "PBEA", "PCON", "PFLA", "PGRE", "PHZD", "PMIS"};

std::array<float, 3> read_vec3(std::span<const std::byte> data, std::size_t offset) {
  return {fo4::binary::checked::read_f32(data, offset), fo4::binary::checked::read_f32(data, offset + 4),
          fo4::binary::checked::read_f32(data, offset + 8)};
}

tio::Out& put_vec3(tio::Out& out, const std::array<float, 3>& value) {
  return out.f32(value[0]).f32(value[1]).f32(value[2]);
}

bool read_field(tio::Parser& p, PlacedProjectile& out, std::vector<std::string>& seen) {
  const auto start = [&](const char* signature) {
    if (!p.at(signature)) return false;
    if (std::find(seen.begin(), seen.end(), signature) != seen.end()) {
      p.fail(std::string{"repeated "} + signature);
    }
    seen.emplace_back(signature);
    return true;
  };

  if (start("EDID")) {
    out.editor_id = p.text(p.take());
  } else if (start("VMAD")) {
    out.script_data = p.raw(p.take());
  } else if (start("NAME")) {
    out.projectile = p.link(p.take());
  } else if (start("XEZN")) {
    out.encounter_zone = p.link(p.take());
  } else if (start("XHTW")) {
    out.head_tracking_weight = p.f32(p.take());
  } else if (start("XFVC")) {
    out.favor_cost = p.f32(p.take());
  } else if (start("XPWR")) {
    do {
      const auto& sub = p.take();
      if (sub.data.size() != 4 && sub.data.size() != 8) p.fail("XPWR must be 4 or 8 bytes");
      PlacedWaterEffect effect;
      effect.reference = p.link_at(sub.data, 0);
      if (sub.data.size() == 8) effect.type = fo4::binary::checked::read_u32(sub.data, 4);
      out.water_effects.push_back(effect);
    } while (p.at("XPWR"));
  } else if (start("XLKR")) {
    do {
      const auto& sub = p.take();
      if (sub.data.size() != 4 && sub.data.size() != 8) p.fail("XLKR must be 4 or 8 bytes");
      PlacedLinkedReference linked;
      linked.keyword_or_reference = p.link_at(sub.data, 0);
      if (sub.data.size() == 8) linked.reference = p.link_at(sub.data, 4);
      out.linked_references.push_back(linked);
    } while (p.at("XLKR"));
  } else if (start("XAPD")) {
    out.parent_activate_only = p.u8(p.take());
  } else if (start("XAPR")) {
    do {
      const auto data = p.sized(p.take(), 8);
      out.activate_parents.push_back({p.link_at(data, 0), fo4::binary::checked::read_f32(data, 4)});
    } while (p.at("XAPR"));
  } else if (start("XASP")) {
    out.acoustic_parent = p.link(p.take());
  } else if (start("XATP")) {
    p.sized(p.take(), 0);
    out.has_activation_point = true;
  } else if (start("XAMC")) {
    out.ammo_count = p.u32(p.take());
  } else if (start("XLKT")) {
    p.sized(p.take(), 0);
    out.has_linked_ref_transient = true;
  } else if (start("XLYR")) {
    out.layer = p.link(p.take());
  } else if (start("XMSP")) {
    out.material_swap = p.link(p.take());
  } else if (start("XRFG")) {
    out.reference_group = p.link(p.take());
  } else if (start("XCVR")) {
    out.water_current_zone = read_vec3(p.sized(p.take(), 12), 0);
  } else if (start("XESP")) {
    const auto data = p.sized(p.take(), 8);
    PlacedEnableParent parent;
    parent.reference = p.link_at(data, 0);
    parent.flags = tio::byte_at(data, 4);
    parent.reserved = {tio::byte_at(data, 5), tio::byte_at(data, 6), tio::byte_at(data, 7)};
    out.enable_parent = parent;
  } else if (start("XOWN")) {
    const auto data = p.sized(p.take(), 12);
    PlacedOwner owner;
    owner.owner = p.link_at(data, 0);
    owner.reserved_after_owner = fo4::binary::checked::read_u32(data, 4);
    owner.no_crime = tio::byte_at(data, 8);
    owner.reserved_after_no_crime = {tio::byte_at(data, 9), tio::byte_at(data, 10), tio::byte_at(data, 11)};
    out.ownership = owner;
  } else if (start("XRNK")) {
    out.faction_rank = p.i32(p.take());
  } else if (start("XRGD")) {
    const auto data = p.multiple(p.take(), 28);
    std::vector<PlacedRagdollBone> bones;
    for (std::size_t offset = 0; offset < data.size(); offset += 28) {
      PlacedRagdollBone bone;
      bone.bone_id = tio::byte_at(data, offset);
      bone.reserved = {tio::byte_at(data, offset + 1), tio::byte_at(data, offset + 2), tio::byte_at(data, offset + 3)};
      bone.position = read_vec3(data, offset + 4);
      bone.rotation = read_vec3(data, offset + 16);
      bones.push_back(bone);
    }
    out.ragdoll_bones = std::move(bones);
  } else if (start("XRGB")) {
    out.biped_rotation = read_vec3(p.sized(p.take(), 12), 0);
  } else if (start("XHLT")) {
    out.health_percent = p.u32(p.take());
  } else if (start("XEMI")) {
    out.emittance = p.link(p.take());
  } else if (start("XMBR")) {
    out.multibound_reference = p.link(p.take());
  } else if (start("XIS2")) {
    p.sized(p.take(), 0);
    out.ignored_by_sandbox = true;
  } else if (start("XLRT")) {
    const auto data = p.multiple(p.take(), 4);
    std::vector<FormKey> types;
    for (std::size_t offset = 0; offset < data.size(); offset += 4) types.push_back(p.link_at(data, offset));
    out.location_ref_types = std::move(types);
  } else if (start("XLRL")) {
    out.location_reference = p.link(p.take());
  } else if (start("XSCL")) {
    out.scale = p.f32(p.take());
  } else if (start("XLOD")) {
    out.distant_lod = read_vec3(p.sized(p.take(), 12), 0);
  } else if (start("DATA")) {
    const auto data = p.sized(p.take(), 24);
    out.placement = PlacedPositionRotation{read_vec3(data, 0), read_vec3(data, 12)};
  } else if (start("MNAM")) {
    out.comments = p.text(p.take());
  } else {
    return false;
  }
  return true;
}

void emit(tio::Builder& b, const PlacedProjectile& v, std::string_view signature) {
  if (signature == "EDID") {
    if (v.editor_id) b.add_text("EDID", *v.editor_id);
  } else if (signature == "VMAD") {
    if (v.script_data) b.add("VMAD", *v.script_data);
  } else if (signature == "NAME") {
    if (v.projectile) b.add_link("NAME", *v.projectile);
  } else if (signature == "XEZN") {
    if (v.encounter_zone) b.add_link("XEZN", *v.encounter_zone);
  } else if (signature == "XHTW") {
    if (v.head_tracking_weight) b.add_f32("XHTW", *v.head_tracking_weight);
  } else if (signature == "XFVC") {
    if (v.favor_cost) b.add_f32("XFVC", *v.favor_cost);
  } else if (signature == "XPWR") {
    for (const auto& effect : v.water_effects) {
      tio::Out out;
      out.u32(b.id(effect.reference));
      if (effect.type) out.u32(*effect.type);
      b.add("XPWR", out.take());
    }
  } else if (signature == "XLKR") {
    for (const auto& linked : v.linked_references) {
      tio::Out out;
      out.u32(b.id(linked.keyword_or_reference));
      if (linked.reference) out.u32(b.id(*linked.reference));
      b.add("XLKR", out.take());
    }
  } else if (signature == "XAPD") {
    if (v.parent_activate_only) b.add("XAPD", tio::Out{}.u8(*v.parent_activate_only).take());
  } else if (signature == "XAPR") {
    for (const auto& parent : v.activate_parents) {
      b.add("XAPR", tio::Out{}.u32(b.id(parent.reference)).f32(parent.delay).take());
    }
  } else if (signature == "XASP") {
    if (v.acoustic_parent) b.add_link("XASP", *v.acoustic_parent);
  } else if (signature == "XATP") {
    if (v.has_activation_point) b.add("XATP", RawBytes{});
  } else if (signature == "XAMC") {
    if (v.ammo_count) b.add_u32("XAMC", *v.ammo_count);
  } else if (signature == "XLKT") {
    if (v.has_linked_ref_transient) b.add("XLKT", RawBytes{});
  } else if (signature == "XLYR") {
    if (v.layer) b.add_link("XLYR", *v.layer);
  } else if (signature == "XMSP") {
    if (v.material_swap) b.add_link("XMSP", *v.material_swap);
  } else if (signature == "XRFG") {
    if (v.reference_group) b.add_link("XRFG", *v.reference_group);
  } else if (signature == "XCVR") {
    if (v.water_current_zone) {
      tio::Out out;
      b.add("XCVR", put_vec3(out, *v.water_current_zone).take());
    }
  } else if (signature == "XESP") {
    if (v.enable_parent) {
      const auto& parent = *v.enable_parent;
      b.add("XESP", tio::Out{}
                        .u32(b.id(parent.reference))
                        .u8(parent.flags)
                        .u8(parent.reserved[0])
                        .u8(parent.reserved[1])
                        .u8(parent.reserved[2])
                        .take());
    }
  } else if (signature == "XOWN") {
    if (v.ownership) {
      const auto& owner = *v.ownership;
      b.add("XOWN", tio::Out{}
                        .u32(b.id(owner.owner))
                        .u32(owner.reserved_after_owner)
                        .u8(owner.no_crime)
                        .u8(owner.reserved_after_no_crime[0])
                        .u8(owner.reserved_after_no_crime[1])
                        .u8(owner.reserved_after_no_crime[2])
                        .take());
    }
  } else if (signature == "XRNK") {
    if (v.faction_rank) b.add("XRNK", tio::Out{}.i32(*v.faction_rank).take());
  } else if (signature == "XRGD") {
    if (v.ragdoll_bones) {
      tio::Out out;
      for (const auto& bone : *v.ragdoll_bones) {
        out.u8(bone.bone_id).u8(bone.reserved[0]).u8(bone.reserved[1]).u8(bone.reserved[2]);
        put_vec3(out, bone.position);
        put_vec3(out, bone.rotation);
      }
      b.add("XRGD", out.take());
    }
  } else if (signature == "XRGB") {
    if (v.biped_rotation) {
      tio::Out out;
      b.add("XRGB", put_vec3(out, *v.biped_rotation).take());
    }
  } else if (signature == "XHLT") {
    if (v.health_percent) b.add_u32("XHLT", *v.health_percent);
  } else if (signature == "XEMI") {
    if (v.emittance) b.add_link("XEMI", *v.emittance);
  } else if (signature == "XMBR") {
    if (v.multibound_reference) b.add_link("XMBR", *v.multibound_reference);
  } else if (signature == "XIS2") {
    if (v.ignored_by_sandbox) b.add("XIS2", RawBytes{});
  } else if (signature == "XLRT") {
    if (v.location_ref_types) {
      tio::Out out;
      for (const auto& type : *v.location_ref_types) out.u32(b.id(type));
      b.add("XLRT", out.take());
    }
  } else if (signature == "XLRL") {
    if (v.location_reference) b.add_link("XLRL", *v.location_reference);
  } else if (signature == "XSCL") {
    if (v.scale) b.add_f32("XSCL", *v.scale);
  } else if (signature == "XLOD") {
    if (v.distant_lod) {
      tio::Out out;
      b.add("XLOD", put_vec3(out, *v.distant_lod).take());
    }
  } else if (signature == "DATA") {
    if (v.placement) {
      tio::Out out;
      put_vec3(out, v.placement->position);
      b.add("DATA", put_vec3(out, v.placement->rotation).take());
    }
  } else if (signature == "MNAM") {
    if (v.comments) b.add_text("MNAM", *v.comments);
  }
}

}  // namespace

PlacedProjectile decode_placed_projectile(const Plugin& plugin, const FormKey& key) {
  const auto* record = find_record(plugin, key);
  if (record == nullptr) throw TypedRecordError("no such record: " + key.to_string());
  const auto signature = record->header.signature.to_string();
  const auto match = std::find(k_signatures.begin(), k_signatures.end(), signature);
  if (match == k_signatures.end()) {
    throw TypedRecordError(signature + " " + key.to_string() + ": is not a placed projectile record");
  }
  tio::Parser p{plugin, *record, *match};
  PlacedProjectile out;
  while (p.more() && read_field(p, out, out.stored_order)) {
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_placed_projectile(const Plugin& plugin, const PlacedProjectile& value) {
  tio::Builder b{plugin};
  std::vector<std::string_view> done;
  const auto run = [&](std::string_view signature) {
    if (std::find(done.begin(), done.end(), signature) != done.end()) return;
    done.push_back(signature);
    emit(b, value, signature);
  };
  for (const auto& signature : value.stored_order) run(signature);
  for (const char* signature : k_order) run(signature);
  return b.take();
}

std::vector<WaterCurrent> decode_water_currents(const Plugin& plugin, const FormKey& refr) {
  const auto* record = find_record(plugin, refr);
  if (record == nullptr) throw TypedRecordError("no such record: " + refr.to_string());
  const auto context = plugin_form_id_context(plugin);
  const auto link = [&](const Subrecord& sub) {
    if (sub.data.size() != 4) {
      throw TypedRecordError(refr.to_string() + ": " + sub.signature.to_string() + " must be 4 bytes");
    }
    return resolve_plugin_form_id(RawFormId{fo4::binary::checked::read_u32(sub.data)}, context);
  };
  std::vector<WaterCurrent> out;
  bool open = false;
  for (const auto& sub : record->subrecords) {
    if (sub.signature == fo4::sig("XCZR") || sub.signature == fo4::sig("XCZC")) {
      WaterCurrent current;
      (sub.signature == fo4::sig("XCZR") ? current.reference : current.cell) = link(sub);
      out.push_back(std::move(current));
      open = true;
    } else if (sub.signature == fo4::sig("XCZA")) {
      if (!open) out.emplace_back();
      out.back().unknown = RawBytes{sub.data.begin(), sub.data.end()};
      open = false;
    } else {
      open = false;
    }
  }
  return out;
}

std::vector<Subrecord> encode_water_currents(const Plugin& plugin, const std::vector<WaterCurrent>& currents) {
  tio::Builder b{plugin};
  for (const auto& current : currents) {
    if (current.reference) b.add_link("XCZR", *current.reference);
    if (current.cell) b.add_link("XCZC", *current.cell);
    if (current.unknown) b.add("XCZA", *current.unknown);
  }
  return b.take();
}

}  // namespace fo4::forms
