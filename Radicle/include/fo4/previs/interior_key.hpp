#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/previs/precombine_plan.hpp"

#include <array>
#include <cstdint>
#include <set>
#include <span>
#include <vector>

namespace fo4::previs {

struct InteriorRoom {
  // Invariant: the file-local form id of the room reference, which is what the mesh id stores.
  std::uint32_t id{0};
  forms::PositionRotation transform{};
  // Invariant: XMBO half extents along the room's own axes.
  std::array<double, 3> extent{};
  // Invariant: the u16 at XRMR offset 2, not RoomBounds::flags; bit 0 marks a room other rooms resolve to.
  std::uint16_t flags{0};
  // Invariant: XLRM links in file order, as file-local ids.
  std::vector<std::uint32_t> links;
};

struct InteriorPortal {
  std::uint32_t id{0};
  forms::PositionRotation transform{};
  // Invariant: XPRM bound x and z, the half width and half height of the portal plane.
  double half_width{0.0};
  double half_height{0.0};
  // Invariant: the two rooms XPOD names, origin then destination.
  std::array<std::uint32_t, 2> rooms{};
};

struct InteriorLayout {
  std::vector<InteriorRoom> rooms;
  std::vector<InteriorPortal> portals;
  // Invariant: the file-local ids of every REFR of the cell that has NAME and DATA; a portal naming an id outside it is cell level.
  std::set<std::uint32_t> refs;
};

enum class InteriorKeyKind { portal, room, spatial_hash };

struct InteriorKey {
  InteriorKeyKind kind{InteriorKeyKind::spatial_hash};
  // Invariant: a portal or room reference id for those kinds; the full hash word, bit 31 set for a non-occluder, for the hash.
  std::uint32_t id{0};
};

// Constraint: reads the cell's REFR children with NAME and DATA; XMBO makes a room, XPOD with XPRM and no XMBO a portal.
InteriorLayout load_interior_layout(const env::Environment& env, const FormKey& cell);

// Invariant: inclusive on every axis, in the room's own frame (the transposed rotation).
bool interior_room_contains(const InteriorRoom& room, const std::array<double, 3>& point);

// Invariant: a literal port of the oracle's portal_hit, including the cosine step of the plane test.
bool interior_portal_hit(const InteriorPortal& portal, const std::array<double, 3>& centre, double radius);

// Invariant: the smallest flagged room of contained, else the smallest contained; contained must not be empty.
std::uint32_t interior_first_room(const InteriorLayout& layout, std::span<const std::uint32_t> contained);

// Invariant: breadth first through XLRM links to the first flagged room; an unresolved start room resolves to itself.
std::uint32_t interior_resolve_room(const InteriorLayout& layout, std::span<const std::uint32_t> contained);

// Invariant: the ids of the rooms whose box holds the point, in layout order.
std::vector<std::uint32_t> interior_rooms_containing(const InteriorLayout& layout, const std::array<double, 3>& point);

// Invariant: floor, clear the low 9 bits, wrap to 32 bits unsigned, narrow to float; CRC seed 0 shifted by 2.
std::uint32_t interior_hash_id(const std::array<double, 3>& centre, bool occludes);

// Invariant: the file-local id the reference's XMBR names, or 0 when it has none.
std::uint32_t interior_named_room(const env::Environment& env, const env::RecordRef& reference);

// Constraint: bits 30 and 31 of a portal or room id are not measured, so the caller must compare the low 30 bits only.
// Invariant: a named_room that is a room of the layout replaces the bound centre search; a reference in no room counts only cell level portals.
InteriorKey interior_key(const InteriorLayout& layout, const ExteriorBoundSphere& bound, bool occludes,
                         std::uint32_t named_room = 0);

}  // namespace fo4::previs
