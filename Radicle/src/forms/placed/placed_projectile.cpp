#include "fo4/forms/definition_records.hpp"

#include "../typed_record_io.hpp"

#include <algorithm>

namespace fo4::forms {
namespace {

constexpr std::array<const char*, 33> k_order = {
    "EDID", "VMAD", "NAME", "XEZN", "XHTW", "XFVC", "XPWR", "XLKR", "XAPD", "XAPR", "XASP", "XATP",
    "XAMC", "XLKT", "XLYR", "XMSP", "XRFG", "XCVR", "XESP", "XOWN", "XRNK", "XRGD", "XRGB", "XHLT",
    "XEMI", "XMBR", "XIS2", "XLRT", "XLRL", "XSCL", "XLOD", "DATA", "MNAM"};

constexpr std::array<const char*, 8> k_signatures = {"PARW", "PBAR", "PBEA", "PCON", "PFLA", "PGRE", "PHZD", "PMIS"};

void codec_placed_projectile(auto& io, auto& v) {
  io.opt_text("EDID", v.editor_id)
      .opt_raw("VMAD", v.script_data)
      .opt_link("NAME", v.projectile)
      .opt_link("XEZN", v.encounter_zone)
      .opt_f32("XHTW", v.head_tracking_weight)
      .opt_f32("XFVC", v.favor_cost)
      .custom(
          "XPWR", v.water_effects,
          [](tio::Parser& p, auto& effects) {
            do {
              const auto& sub = p.take();
              if (sub.data.size() != 4 && sub.data.size() != 8) {
                p.fail("XPWR must be 4 or 8 bytes");
              }
              PlacedWaterEffect effect;
              effect.reference = p.link_at(sub.data, 0);
              if (sub.data.size() == 8) {
                effect.type = fo4::binary::checked::read_u32(sub.data, 4);
              }
              effects.push_back(effect);
            } while (p.at("XPWR"));
          },
          [](tio::Builder& b, const auto& effects) {
            for (const auto& effect : effects) {
              tio::Out out;
              out.u32(b.id(effect.reference));
              if (effect.type) {
                out.u32(*effect.type);
              }
              b.add("XPWR", out.take());
            }
          })
      .custom(
          "XLKR", v.linked_references,
          [](tio::Parser& p, auto& refs) {
            do {
              const auto& sub = p.take();
              if (sub.data.size() != 4 && sub.data.size() != 8) {
                p.fail("XLKR must be 4 or 8 bytes");
              }
              PlacedLinkedReference linked;
              linked.keyword_or_reference = p.link_at(sub.data, 0);
              if (sub.data.size() == 8) {
                linked.reference = p.link_at(sub.data, 4);
              }
              refs.push_back(linked);
            } while (p.at("XLKR"));
          },
          [](tio::Builder& b, const auto& refs) {
            for (const auto& linked : refs) {
              tio::Out out;
              out.u32(b.id(linked.keyword_or_reference));
              if (linked.reference) {
                out.u32(b.id(*linked.reference));
              }
              b.add("XLKR", out.take());
            }
          })
      .opt_u8("XAPD", v.parent_activate_only)
      .many_bin("XAPR", 8, v.activate_parents, [](auto& b, auto& x) { b.link(x.reference).f32(x.delay); })
      .opt_link("XASP", v.acoustic_parent)
      .opt_flag("XATP", v.has_activation_point)
      .opt_u32("XAMC", v.ammo_count)
      .opt_flag("XLKT", v.has_linked_ref_transient)
      .opt_link("XLYR", v.layer)
      .opt_link("XMSP", v.material_swap)
      .opt_link("XRFG", v.reference_group)
      .opt_vec3("XCVR", v.water_current_zone)
      .opt_bin("XESP", 8, v.enable_parent, [](auto& b, auto& x) { b.link(x.reference).u8(x.flags).bytes(x.reserved); })
      .opt_bin("XOWN", 12, v.ownership,
               [](auto& b, auto& x) {
                 b.link(x.owner).u32(x.reserved_after_owner).u8(x.no_crime).bytes(x.reserved_after_no_crime);
               })
      .opt_i32("XRNK", v.faction_rank)
      .custom(
          "XRGD", v.ragdoll_bones,
          [](tio::Parser& p, auto& ragdoll) {
            const auto data = p.multiple(p.take(), 28);
            std::vector<PlacedRagdollBone> bones;
            for (std::size_t o = 0; o < data.size(); o += 28) {
              PlacedRagdollBone bone{};
              tio::BinIn{p, data.subspan(o, 28)}.u8(bone.bone_id).bytes(bone.reserved).floats(bone.position).floats(bone.rotation);
              bones.push_back(bone);
            }
            ragdoll = std::move(bones);
          },
          [](tio::Builder& b, const auto& ragdoll) {
            if (!ragdoll) {
              return;
            }
            tio::BinOut out{b};
            for (const auto& bone : *ragdoll) {
              out.u8(bone.bone_id).bytes(bone.reserved).floats(bone.position).floats(bone.rotation);
            }
            b.add("XRGD", out.take());
          })
      .opt_vec3("XRGB", v.biped_rotation)
      .opt_u32("XHLT", v.health_percent)
      .opt_link("XEMI", v.emittance)
      .opt_link("XMBR", v.multibound_reference)
      .opt_flag("XIS2", v.ignored_by_sandbox)
      .opt_links("XLRT", v.location_ref_types)
      .opt_link("XLRL", v.location_reference)
      .opt_f32("XSCL", v.scale)
      .opt_vec3("XLOD", v.distant_lod)
      .opt_bin("DATA", 24, v.placement, [](auto& b, auto& x) { b.floats(x.position).floats(x.rotation); })
      .opt_text("MNAM", v.comments);
}

}  // namespace

PlacedProjectile decode_placed_projectile(const Plugin& plugin, const FormKey& key) {
  const auto& record = tio::require_record(plugin, key);
  const auto signature = record.header.signature.to_string();
  const auto match = std::find(k_signatures.begin(), k_signatures.end(), signature);
  if (match == k_signatures.end()) {
    throw TypedRecordError(signature + " " + key.to_string() + ": is not a placed projectile record");
  }
  tio::Parser p{plugin, record, *match};
  PlacedProjectile out;
  tio::decode_ordered(p, out, out.stored_order, [](auto& io, auto& v) { codec_placed_projectile(io, v); });
  return out;
}

std::vector<Subrecord> encode_placed_projectile(const Plugin& plugin, const PlacedProjectile& value) {
  return tio::encode_ordered(plugin, value, value.stored_order, k_order,
                             [](auto& io, auto& v) { codec_placed_projectile(io, v); });
}

std::vector<WaterCurrent> decode_water_currents(const Plugin& plugin, const FormKey& refr) {
  const auto& record = tio::require_record(plugin, refr);
  const auto context = plugin_form_id_context(plugin);
  const auto link = [&](const Subrecord& sub) {
    if (sub.data.size() != 4) {
      throw TypedRecordError(refr.to_string() + ": " + sub.signature.to_string() + " must be 4 bytes");
    }
    return resolve_record_link(RawFormId{fo4::binary::checked::read_u32(sub.data)}, context);
  };
  std::vector<WaterCurrent> out;
  bool open = false;
  for (const auto& sub : record.subrecords) {
    if (sub.signature == fo4::sig("XCZR") || sub.signature == fo4::sig("XCZC")) {
      WaterCurrent current;
      (sub.signature == fo4::sig("XCZR") ? current.reference : current.cell) = link(sub);
      out.push_back(std::move(current));
      open = true;
    } else if (sub.signature == fo4::sig("XCZA")) {
      if (!open) {
        out.emplace_back();
      }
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
    if (current.reference && current.cell) {
      throw TypedRecordError("a water current takes XCZR or XCZC, not both");
    }
    if ((current.reference || current.cell) && !current.unknown) {
      throw TypedRecordError("a water current with XCZR or XCZC needs XCZA");
    }
    if (current.reference) {
      b.add_link("XCZR", *current.reference);
    }
    if (current.cell) {
      b.add_link("XCZC", *current.cell);
    }
    if (current.unknown) {
      b.add("XCZA", *current.unknown);
    }
  }
  return b.take();
}

}  // namespace fo4::forms
