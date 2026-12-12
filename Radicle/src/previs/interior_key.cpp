#include "fo4/previs/interior_key.hpp"

#include "precombine_math.hpp"
#include "fo4/core/hash.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <set>

namespace fo4::previs {
namespace {

constexpr std::uint16_t k_resolves_here = 1;
constexpr std::int64_t k_hash_low_bits = 511;
constexpr std::uint32_t k_hash_class_shift = 2;
constexpr std::uint32_t k_non_occluder_bit = 0x80000000u;

using RoomIndex = std::map<std::uint32_t, const InteriorRoom*>;

RoomIndex index_rooms(const InteriorLayout& layout) {
  RoomIndex index;
  for (const auto& room : layout.rooms) index[room.id] = &room;
  return index;
}

bool resolves_here(const RoomIndex& rooms, std::uint32_t id) { return (rooms.at(id)->flags & k_resolves_here) != 0; }

std::uint32_t first_room(const RoomIndex& rooms, std::span<const std::uint32_t> contained) {
  std::uint32_t flagged = 0;
  bool any_flagged = false;
  for (const auto id : contained) {
    if (!resolves_here(rooms, id) || (any_flagged && id >= flagged)) continue;
    flagged = id;
    any_flagged = true;
  }
  return any_flagged ? flagged : *std::ranges::min_element(contained);
}

std::uint32_t resolve_room(const RoomIndex& rooms, std::span<const std::uint32_t> contained) {
  const auto room = first_room(rooms, contained);
  if (resolves_here(rooms, room)) return room;
  std::set<std::uint32_t> seen{room};
  std::vector<std::uint32_t> front{room};
  while (!front.empty()) {
    std::vector<std::uint32_t> found;
    for (const auto node : front) {
      for (const auto link : rooms.at(node)->links) {
        if (!rooms.contains(link) || !seen.insert(link).second) continue;
        found.push_back(link);
      }
    }
    for (const auto link : found) {
      if (resolves_here(rooms, link)) return link;
    }
    front = std::move(found);
  }
  return room;
}

bool portal_serves_room(const InteriorPortal& portal,
                        std::span<const std::uint32_t> contained,
                        std::uint32_t resolved,
                        const RoomIndex& rooms) {
  for (const auto id : portal.rooms) {
    if (std::ranges::find(contained, id) != contained.end()) return true;
  }
  for (const auto id : portal.rooms) {
    if (!rooms.contains(id)) continue;
    const std::array<std::uint32_t, 1> single{id};
    if (resolve_room(rooms, single) == resolved) return true;
  }
  return false;
}

std::uint32_t resolved_local(const env::Environment& env, const env::RecordRef& ref, std::uint32_t raw) {
  return env.resolve_link(ref, RawFormId{raw}).local().value();
}

}  // namespace

InteriorLayout load_interior_layout(const env::Environment& env, const FormKey& cell) {
  InteriorLayout out;
  const auto sig_xlrm = Signature::from_string("XLRM");
  for (const auto& child : env.cell_children(cell)) {
    const auto& ref = *child.ref;
    if (ref.record == nullptr || ref.record->header.signature != sig_refr) continue;
    const auto& record = *ref.record;
    const auto* data = find_subrecord(record, sig_data);
    if (find_subrecord(record, sig_name) == nullptr || data == nullptr || data->data.size() < 24) continue;
    forms::PositionRotation transform;
    transform.x = detail::read_f32_le(data->data, 0);
    transform.y = detail::read_f32_le(data->data, 4);
    transform.z = detail::read_f32_le(data->data, 8);
    transform.rx = detail::read_f32_le(data->data, 12);
    transform.ry = detail::read_f32_le(data->data, 16);
    transform.rz = detail::read_f32_le(data->data, 20);
    const auto id = record.form_key.local().value();
    out.refs.insert(id);
    const auto* xmbo = find_subrecord(record, Signature::from_string("XMBO"));
    if (xmbo != nullptr && xmbo->data.size() >= 12) {
      InteriorRoom room;
      room.id = id;
      room.transform = transform;
      for (std::size_t a = 0; a < 3; ++a) room.extent[a] = detail::read_f32_le(xmbo->data, 4 * a);
      const auto* xrmr = find_subrecord(record, Signature::from_string("XRMR"));
      if (xrmr != nullptr && xrmr->data.size() >= 4) {
        room.flags = static_cast<std::uint16_t>(std::to_integer<unsigned>(xrmr->data[2]) |
                                                (std::to_integer<unsigned>(xrmr->data[3]) << 8));
      }
      for (const auto& sub : record.subrecords) {
        if (sub.signature == sig_xlrm && sub.data.size() >= 4) {
          room.links.push_back(resolved_local(env, ref, detail::read_u32_le(sub.data, 0)));
        }
      }
      out.rooms.push_back(std::move(room));
      continue;
    }
    const auto* xpod = find_subrecord(record, Signature::from_string("XPOD"));
    const auto* xprm = find_subrecord(record, Signature::from_string("XPRM"));
    if (xmbo == nullptr && xpod != nullptr && xprm != nullptr && xpod->data.size() >= 8 && xprm->data.size() >= 12) {
      InteriorPortal portal;
      portal.id = id;
      portal.transform = transform;
      portal.half_width = detail::read_f32_le(xprm->data, 0);
      portal.half_height = detail::read_f32_le(xprm->data, 8);
      portal.rooms = {resolved_local(env, ref, detail::read_u32_le(xpod->data, 0)),
                      resolved_local(env, ref, detail::read_u32_le(xpod->data, 4))};
      out.portals.push_back(portal);
    }
  }
  return out;
}

bool interior_room_contains(const InteriorRoom& room, const std::array<double, 3>& point) {
  const auto rotation = detail::euler_matrix(room.transform.rx, room.transform.ry, room.transform.rz);
  const std::array<double, 3> delta{point[0] - room.transform.x, point[1] - room.transform.y, point[2] - room.transform.z};
  for (std::size_t b = 0; b < 3; ++b) {
    double along = 0.0;
    for (std::size_t a = 0; a < 3; ++a) along += rotation[a][b] * delta[a];
    if (std::abs(along) > room.extent[b]) return false;
  }
  return true;
}

bool interior_portal_hit(const InteriorPortal& portal, const std::array<double, 3>& centre, double radius) {
  const auto rotation = detail::euler_matrix(portal.transform.rx, portal.transform.ry, portal.transform.rz);
  const std::array<double, 3> delta{centre[0] - portal.transform.x, centre[1] - portal.transform.y,
                                    centre[2] - portal.transform.z};
  std::array<double, 3> axis{};
  for (std::size_t b = 0; b < 3; ++b) {
    double along = 0.0;
    for (std::size_t a = 0; a < 3; ++a) along += rotation[a][b] * delta[a];
    axis[b] = std::abs(along);
  }
  const double along = axis[0];
  const double thick = axis[1];
  const double up = axis[2];
  if (along - radius > portal.half_width || up - radius > portal.half_height || thick - radius > 0.0) return false;
  if (radius == 0.0) return false;
  const double reach = radius * std::cos((radius - thick) / radius);
  return along - reach <= portal.half_width && thick - reach <= portal.half_height;
}

std::uint32_t interior_first_room(const InteriorLayout& layout, std::span<const std::uint32_t> contained) {
  return first_room(index_rooms(layout), contained);
}

std::uint32_t interior_resolve_room(const InteriorLayout& layout, std::span<const std::uint32_t> contained) {
  return resolve_room(index_rooms(layout), contained);
}

std::vector<std::uint32_t> interior_rooms_containing(const InteriorLayout& layout, const std::array<double, 3>& point) {
  std::vector<std::uint32_t> out;
  for (const auto& room : layout.rooms) {
    if (interior_room_contains(room, point)) out.push_back(room.id);
  }
  return out;
}

std::uint32_t interior_hash_id(const std::array<double, 3>& centre, bool occludes) {
  std::array<std::byte, 12> bytes{};
  for (std::size_t a = 0; a < 3; ++a) {
    const auto floored = static_cast<std::int64_t>(std::floor(centre[a]));
    const auto wrapped = static_cast<std::uint32_t>(floored & ~k_hash_low_bits);
    const auto bits = std::bit_cast<std::uint32_t>(static_cast<float>(wrapped));
    for (std::size_t i = 0; i < 4; ++i) bytes[4 * a + i] = static_cast<std::byte>((bits >> (8 * i)) & 0xFFu);
  }
  return (fo4::crc32_raw(bytes) >> k_hash_class_shift) | (occludes ? 0u : k_non_occluder_bit);
}

std::uint32_t interior_named_room(const env::Environment& env, const env::RecordRef& reference) {
  const auto* xmbr = reference.record == nullptr ? nullptr : find_subrecord(*reference.record, Signature::from_string("XMBR"));
  if (xmbr == nullptr || xmbr->data.size() < 4) return 0;
  return resolved_local(env, reference, detail::read_u32_le(xmbr->data, 0));
}

InteriorKey interior_key(const InteriorLayout& layout, const ExteriorBoundSphere& bound, bool occludes,
                         std::uint32_t named_room) {
  const auto rooms = index_rooms(layout);
  std::vector<std::uint32_t> contained;
  if (rooms.contains(named_room)) {
    contained.push_back(named_room);
  } else {
    for (const auto& room : layout.rooms) {
      if (interior_room_contains(room, bound.centre)) contained.push_back(room.id);
    }
  }
  std::optional<std::uint32_t> resolved;
  bool linked = false;
  if (!contained.empty()) {
    resolved = resolve_room(rooms, contained);
    linked = *resolved != first_room(rooms, contained);
  }
  std::vector<std::uint32_t> hits;
  for (const auto& portal : layout.portals) {
    if (!interior_portal_hit(portal, bound.centre, bound.radius)) continue;
    const bool cell_level = !resolved && std::ranges::any_of(portal.rooms, [&](std::uint32_t id) { return !layout.refs.contains(id); });
    if (cell_level || (linked && portal_serves_room(portal, contained, *resolved, rooms))) hits.push_back(portal.id);
  }
  if (hits.size() == 1) return {InteriorKeyKind::portal, hits.front()};
  if (resolved) return {InteriorKeyKind::room, *resolved};
  return {InteriorKeyKind::spatial_hash, interior_hash_id(bound.centre, occludes)};
}

}  // namespace fo4::previs
