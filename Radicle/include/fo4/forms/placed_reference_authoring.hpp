#pragma once

#include "fo4/forms/cell_edit.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fo4::forms {

struct PrimitiveBlock {
  std::array<float, 3> bounds{};
  std::array<float, 4> color{1.0f, 1.0f, 1.0f, 1.0f};
  std::uint32_t type{1};
};

struct PlaneEdit {
  float width{0.0f};
  float height{0.0f};
  std::array<float, 3> position{};
  std::array<float, 4> rotation{0.0f, 0.0f, 1.0f, 0.0f};
};

// Requires: rotation in radians as stored in REFR DATA, applied as Rz * Ry * Rx; the result is axis x, y, z and the angle.
std::array<float, 4> axis_angle_from_euler(float rx, float ry, float rz);

bool set_placed_reference_primitive_block(Plugin& plugin, const FormKey& reference, const std::optional<PrimitiveBlock>& block);
bool set_placed_reference_multibound_extent(Plugin& plugin, const FormKey& reference,
                                            const std::optional<std::array<float, 3>>& half_extents);
bool set_placed_reference_multibound_link(Plugin& plugin, const FormKey& reference, const std::optional<FormKey>& multibound);
bool set_placed_reference_room(Plugin& plugin, const FormKey& reference, bool is_room);
// Requires: the reference already carries XRMR; the caller must link both rooms to each other.
bool add_placed_reference_linked_room(Plugin& plugin, const FormKey& reference, const FormKey& room);
bool set_placed_reference_portal(Plugin& plugin, const FormKey& reference, const std::optional<PlaneEdit>& plane,
                                 const std::optional<std::pair<FormKey, FormKey>>& rooms);
bool set_placed_reference_occlusion_plane(Plugin& plugin, const FormKey& reference, const std::optional<PlaneEdit>& plane,
                                          const std::array<std::optional<FormKey>, 4>& neighbours);
bool set_placed_reference_persist_location(Plugin& plugin, const FormKey& reference, const std::optional<FormKey>& location);

enum class AuthoredKind {
  room,
  portal,
  occlusion_plane,
  multibound,
  primitive,
};

struct AuthoredSpec {
  AuthoredKind kind{AuthoredKind::primitive};
  FormKey cell;
  FormKey base;
  PositionRotation transform{};
  std::array<float, 3> size{};
  std::array<float, 4> color{1.0f, 1.0f, 1.0f, 1.0f};
  std::uint32_t primitive_type{1};
  float width{0.0f};
  float height{0.0f};
  FormKey room_a;
  FormKey room_b;
  std::string editor_id;
};

// Requires: every FormKey in the spec already a master of the patch; room_a and room_b live room references for a portal.
FormKey create_authored_reference(Plugin& patch, const fo4::env::Environment& env, const AuthoredSpec& spec);

struct OcclusionBoxSpec {
  FormKey cell;
  FormKey base;
  PositionRotation transform{};
  std::array<float, 3> half_extents{};
};

// Requires: base is a plane marker already a master of the patch; the six planes are linked through XORD in the order right, left, bottom, top.
std::vector<FormKey> create_occlusion_box(Plugin& patch, const fo4::env::Environment& env, const OcclusionBoxSpec& spec);

struct MultiboundAssignment {
  std::size_t changed{0};
  std::vector<std::string> skipped;
};

MultiboundAssignment assign_multibound(Plugin& patch,
                                       const fo4::env::Environment& env,
                                       const std::optional<FormKey>& multibound,
                                       std::span<const FormKey> references);

}  // namespace fo4::forms
