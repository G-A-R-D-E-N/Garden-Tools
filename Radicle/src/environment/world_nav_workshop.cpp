#include "fo4/environment/world_nav_workshop.hpp"

#include "fo4/environment/furniture.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "record_reader.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fo4::env {
namespace {

using detail::Reader;

constexpr std::uint32_t k_flag_initially_disabled = 1u << 11;
constexpr std::uint32_t k_flag_collision_filter = 1u << 26;
constexpr std::uint32_t k_flag_collision_box = 1u << 27;

std::optional<std::string_view> decode_zstring(const Reader& reader, Signature tag) {
  const auto* sub = reader.unique(tag);
  if (sub == nullptr) return std::nullopt;
  const auto text = zstring_view(*sub);
  if (!text) reader.fail(tag, "is not a single NUL-terminated string");
  return text;
}

void fill_placement(const PlacedReferenceData& placed, bool& has_placement, Vec3& position, Vec3& rotation,
                    float& scale) {
  if (placed.position && placed.rotation) {
    has_placement = true;
    position = *placed.position;
    rotation = *placed.rotation;
  }
  if (placed.scale) scale = *placed.scale;
}

std::vector<PowerConnectionLink> read_xwpn_links(const Reader& reader, const Record& record) {
  std::vector<PowerConnectionLink> out;
  for (const auto& sub : record.subrecords) {
    if (sub.signature != sig("XWPN")) continue;
    if (sub.data.size() != 12) reader.fail(sub.signature, "must be 12 bytes");
    out.push_back({reader.link_at(sub, 0), reader.link_at(sub, 4), reader.link_at(sub, 8)});
  }
  return out;
}

std::vector<PortalRefLink> read_ref_flag_links(const Reader& reader, const Record& record, Signature tag) {
  std::vector<PortalRefLink> out;
  for (const auto& sub : record.subrecords) {
    if (sub.signature != tag) continue;
    if (sub.data.size() != 8) reader.fail(sub.signature, "must be 8 bytes");
    out.push_back({reader.link_at(sub, 0), Reader::u32(sub, 4)});
  }
  return out;
}

}  // namespace

std::optional<StaticNavmeshGeometry> decode_static_navmesh(const Environment& env, const RecordRef& ref) {
  const auto type = ref.record == nullptr ? Signature{} : ref.record->header.signature;
  const Reader reader(env, ref, type == sig("FURN") || type == sig("ACTI") ? type : sig("STAT"));
  const auto* sub = reader.unique(sig("NVNM"));
  if (sub == nullptr) return std::nullopt;
  std::string error;
  auto raw = parse_raw_nvnm(sub->data, &error);
  if (!raw) reader.fail(sub->signature, error);

  StaticNavmeshGeometry out;
  out.version = raw->version;
  out.magic = raw->magic;
  out.vertices = std::move(raw->vertices);
  out.triangles = std::move(raw->triangles);
  out.edges.reserve(raw->edge_links.size());
  for (const auto& edge : raw->edge_links) {
    NavmeshEdgeLink resolved;
    resolved.type = edge.type;
    if (edge.navmesh_form_id != 0) {
      resolved.navmesh = env.resolve_link(ref, RawFormId{edge.navmesh_form_id});
    }
    resolved.triangle = edge.triangle;
    resolved.edge = edge.edge;
    out.edges.push_back(std::move(resolved));
  }
  out.door_link_count = raw->door_link_count;
  out.cover_count = raw->cover_count;
  out.cover_map_count = raw->cover_map_count;
  out.waypoint_count = raw->waypoint_count;
  out.grid_divisor = raw->grid.divisor;
  out.grid_max_x_distance = raw->grid.max_x_distance;
  out.grid_max_y_distance = raw->grid.max_y_distance;
  out.grid_min = raw->grid.min;
  out.grid_max = raw->grid.max;
  return out;
}

std::optional<NavcutVolume> decode_navcut_volume(const Environment& env, const RecordRef& ref) {
  if (ref.record == nullptr || !is_placed_reference_signature(ref.record->header.signature)) {
    throw WorldDecodeError("expected a placed reference record");
  }
  const Reader reader(env, ref);
  const auto placed = decode_placed_reference(env, ref);
  const auto* navc = reader.unique(sig("NAVC"));
  if (navc == nullptr && !placed.primitive.has_value()) return std::nullopt;

  NavcutVolume out;
  out.reference = ref.record->form_key;
  out.base = placed.base;
  fill_placement(placed, out.has_placement, out.position, out.rotation, out.scale);
  out.record_flags = ref.record->header.flags.value();
  out.is_collision_filter = (out.record_flags & k_flag_collision_filter) != 0;
  out.is_collision_box = (out.record_flags & k_flag_collision_box) != 0;
  out.initially_disabled = (out.record_flags & k_flag_initially_disabled) != 0;

  if (placed.primitive) {
    out.has_xprm = true;
    out.bounds = placed.primitive->bounds;
    out.color = placed.primitive->color;
    out.primitive_type = placed.primitive->type;
  }

  if (navc != nullptr) {
    out.has_navc = true;
    const auto size = navc->data.size();
    if (size == 4) {
      out.navc_link = reader.link_at(*navc, 0);
    } else if (size == 12) {
      out.bounds = reader.vec3(*navc, 0);
      if (!out.has_xprm) out.primitive_type = 1u;
    } else if (size == 24) {
      const auto min_pt = reader.vec3(*navc, 0);
      const auto max_pt = reader.vec3(*navc, 12);
      for (std::size_t i = 0; i < 3; ++i) {
        out.center_offset[i] = 0.5f * (min_pt[i] + max_pt[i]);
        out.bounds[i] = 0.5f * (max_pt[i] - min_pt[i]);
      }
      if (!out.has_xprm) out.primitive_type = 1u;
    } else if (size == 32) {
      out.bounds = reader.vec3(*navc, 0);
      out.color = {Reader::f32(*navc, 12), Reader::f32(*navc, 16), Reader::f32(*navc, 20), Reader::f32(*navc, 24)};
      out.primitive_type = Reader::u32(*navc, 28);
    } else {
      reader.fail(navc->signature, "must be 4, 12, 24 or 32 bytes");
    }
  }
  return out;
}

std::vector<NavcutVolume> decode_cell_navcut_volumes(const Environment& env, const FormKey& cell) {
  std::vector<NavcutVolume> out;
  for (const auto& child : env.cell_children(cell)) {
    if (child.ref == nullptr || child.ref->record == nullptr) continue;
    if (!is_placed_reference_signature(child.ref->record->header.signature)) continue;
    if (auto volume = decode_navcut_volume(env, *child.ref)) {
      out.push_back(std::move(*volume));
    }
  }
  return out;
}

std::optional<RoomboundData> decode_roombound(const Environment& env, const RecordRef& ref) {
  if (ref.record == nullptr || !is_placed_reference_signature(ref.record->header.signature)) {
    throw WorldDecodeError("expected a placed reference record");
  }
  const Reader reader(env, ref);
  const auto placed = decode_placed_reference(env, ref);
  const auto* xrmg = reader.unique(sig("XRMG"));
  if (!placed.room.has_value() && xrmg == nullptr && !placed.primitive.has_value()) return std::nullopt;

  RoomboundData out;
  out.reference = ref.record->form_key;
  out.base = placed.base;
  fill_placement(placed, out.has_placement, out.position, out.rotation, out.scale);
  out.primitive = placed.primitive;
  out.room = placed.room;

  if (xrmg != nullptr) {
    const auto size = xrmg->data.size();
    if (size == 4) {
      out.room_group = reader.link_at(*xrmg, 0);
    } else if (size == 24) {
      out.has_room_group_bounds = true;
      out.room_group_min = reader.vec3(*xrmg, 0);
      out.room_group_max = reader.vec3(*xrmg, 12);
    } else {
      reader.fail(xrmg->signature, "must be 4 or 24 bytes");
    }
  }
  return out;
}

std::vector<RoomboundData> decode_cell_roombounds(const Environment& env, const FormKey& cell) {
  std::vector<RoomboundData> out;
  for (const auto& child : env.cell_children(cell)) {
    if (child.ref == nullptr || child.ref->record == nullptr) continue;
    if (!is_placed_reference_signature(child.ref->record->header.signature)) continue;
    const auto* xrmr = Reader::unique(*child.ref->record, sig("XRMR"));
    const auto* xrmg = Reader::unique(*child.ref->record, sig("XRMG"));
    if (xrmr == nullptr && xrmg == nullptr) continue;
    if (auto room = decode_roombound(env, *child.ref)) {
      out.push_back(std::move(*room));
    }
  }
  return out;
}

std::optional<PortalData> decode_portal(const Environment& env, const RecordRef& ref) {
  if (ref.record == nullptr || !is_placed_reference_signature(ref.record->header.signature)) {
    throw WorldDecodeError("expected a placed reference record");
  }
  const Reader reader(env, ref);
  const auto placed = decode_placed_reference(env, ref);
  auto xpwr = read_ref_flag_links(reader, *ref.record, sig("XPWR"));
  auto xplk = read_ref_flag_links(reader, *ref.record, sig("XPLK"));
  if (!placed.room_portal.has_value() && placed.portals.empty() && xpwr.empty() && xplk.empty()) {
    return std::nullopt;
  }

  PortalData out;
  out.reference = ref.record->form_key;
  out.base = placed.base;
  fill_placement(placed, out.has_placement, out.position, out.rotation, out.scale);
  out.portal_rect = placed.room_portal;
  out.room_pairs = placed.portals;
  out.reflection_refs = std::move(xpwr);
  out.portal_links = std::move(xplk);
  return out;
}

std::vector<PortalData> decode_cell_portals(const Environment& env, const FormKey& cell) {
  std::vector<PortalData> out;
  for (const auto& child : env.cell_children(cell)) {
    if (child.ref == nullptr || child.ref->record == nullptr) continue;
    if (!is_placed_reference_signature(child.ref->record->header.signature)) continue;
    if (auto portal = decode_portal(env, *child.ref)) {
      out.push_back(std::move(*portal));
    }
  }
  return out;
}

std::optional<PowerSplineData> decode_power_spline(const Environment& env, const RecordRef& ref) {
  if (ref.record == nullptr || !is_placed_reference_signature(ref.record->header.signature)) {
    throw WorldDecodeError("expected a placed reference record");
  }
  const Reader reader(env, ref);
  const auto placed = decode_placed_reference(env, ref);
  auto power_links = read_xwpn_links(reader, *ref.record);

  std::optional<BendableSplineData> base_spline;
  if (placed.base && !placed.base->owner().empty()) {
    if (const auto* base_ref = env.winner(*placed.base);
        base_ref != nullptr && base_ref->record != nullptr &&
        base_ref->record->header.signature == sig("BNDS")) {
      base_spline = decode_bendable_spline(env, *base_ref);
    }
  }

  if (!placed.spline.has_value() && power_links.empty() && !base_spline.has_value()) {
    return std::nullopt;
  }

  PowerSplineData out;
  out.reference = ref.record->form_key;
  out.base = placed.base;
  fill_placement(placed, out.has_placement, out.position, out.rotation, out.scale);
  out.spline = placed.spline;
  if (out.has_placement && out.spline) {
    out.has_endpoints = true;
    for (std::size_t i = 0; i < 3; ++i) {
      out.start_point[i] = out.position[i] - out.spline->half_extents[i];
      out.end_point[i] = out.position[i] + out.spline->half_extents[i];
    }
  }
  out.base_spline = std::move(base_spline);
  out.linked_references = placed.linked_references;
  out.power_links = std::move(power_links);
  return out;
}

WorkshopBoundsData decode_workshop_bounds(const Environment& env, const RecordRef& ref) {
  if (ref.record == nullptr || !is_placed_reference_signature(ref.record->header.signature)) {
    throw WorldDecodeError("expected a placed reference record");
  }
  const Reader reader(env, ref);
  const auto placed = decode_placed_reference(env, ref);

  WorkshopBoundsData out;
  out.reference = ref.record->form_key;
  out.base = placed.base;
  out.location_reference = placed.location_reference;
  fill_placement(placed, out.has_placement, out.position, out.rotation, out.scale);
  out.primitive = placed.primitive;
  out.linked_references = placed.linked_references;
  out.power_links = read_xwpn_links(reader, *ref.record);

  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature != sig("XPRI")) continue;
    if (sub.data.size() % 4 != 0) reader.fail(sub.signature, "must be a multiple of 4 bytes");
    for (std::size_t offset = 0; offset < sub.data.size(); offset += 4) {
      out.xpri_references.push_back(reader.link_at(sub, offset));
    }
  }

  for (const auto& linked : out.linked_references) {
    if (linked.reference.owner().empty()) continue;
    const auto* target = env.winner(linked.reference);
    if (target == nullptr || target->record == nullptr) continue;
    if (!is_placed_reference_signature(target->record->header.signature)) continue;
    const auto target_placed = decode_placed_reference(env, *target);
    if (!target_placed.primitive) continue;
    out.has_linked_build_bounds = true;
    out.linked_build_ref = linked.reference;
    if (target_placed.position) out.linked_build_position = *target_placed.position;
    if (target_placed.rotation) out.linked_build_rotation = *target_placed.rotation;
    out.linked_build_bounds = target_placed.primitive->bounds;
    out.linked_build_primitive_type = target_placed.primitive->type;
    break;
  }
  return out;
}

ActivatorMetadata decode_activator_metadata(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, sig("ACTI"));
  ActivatorMetadata out;
  if (const auto* fnam = reader.sized(sig("FNAM"), 2)) {
    out.flags = Reader::u16(*fnam, 0);
  }
  if (const auto* pnam = reader.sized(sig("PNAM"), 4)) {
    out.marker_color = Reader::color(*pnam, 0);
  }
  out.water_type = reader.link(sig("WNAM"));
  out.looping_sound = reader.link(sig("SNAM"));
  out.activate_sound = reader.link(sig("VNAM"));
  out.keyword = reader.link(sig("KNAM"));
  out.activate_text = decode_zstring(reader, sig("ATTX"));
  out.model = decode_zstring(reader, sig("MODL"));
  out.keywords = decode_record_keywords(env, ref);

  if (const auto* prps = reader.unique(sig("PRPS"))) {
    if (prps->data.size() % 8 != 0) reader.fail(prps->signature, "must be a multiple of 8 bytes");
    out.properties.reserve(prps->data.size() / 8);
    for (std::size_t offset = 0; offset < prps->data.size(); offset += 8) {
      out.properties.push_back({reader.link_at(*prps, offset), Reader::f32(*prps, offset + 4)});
    }
  }
  return out;
}

}  // namespace fo4::env
