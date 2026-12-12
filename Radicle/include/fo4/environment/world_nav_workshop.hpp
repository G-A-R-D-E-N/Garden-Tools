#pragma once

#include "fo4/environment/base_records.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/plugin/navmesh_types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace fo4::env {

struct StaticNavmeshGeometry {
  std::uint32_t version{0};
  std::uint32_t magic{0};
  std::vector<Vec3> vertices;
  std::vector<NavmeshTriangle> triangles;
  std::vector<NavmeshEdgeLink> edges;
  std::size_t door_link_count{0};
  std::size_t cover_count{0};
  std::size_t cover_map_count{0};
  std::size_t waypoint_count{0};
  std::uint32_t grid_divisor{0};
  float grid_max_x_distance{0.0f};
  float grid_max_y_distance{0.0f};
  Vec3 grid_min{};
  Vec3 grid_max{};
};

struct NavcutVolume {
  FormKey reference;
  std::optional<FormKey> base;
  bool has_placement{false};
  Vec3 position{};
  Vec3 rotation{};
  float scale{1.0f};
  bool has_navc{false};
  bool has_xprm{false};
  Vec3 bounds{};
  Vec3 center_offset{};
  std::array<float, 4> color{};
  std::uint32_t primitive_type{0};
  std::optional<FormKey> navc_link;
  std::uint32_t record_flags{0};
  bool is_collision_filter{false};
  bool is_collision_box{false};
  bool initially_disabled{false};
};

struct RoomboundData {
  FormKey reference;
  std::optional<FormKey> base;
  bool has_placement{false};
  Vec3 position{};
  Vec3 rotation{};
  float scale{1.0f};
  std::optional<Primitive> primitive;
  std::optional<RoomBounds> room;
  std::optional<FormKey> room_group;
  bool has_room_group_bounds{false};
  Vec3 room_group_min{};
  Vec3 room_group_max{};
};

struct PortalRefLink {
  FormKey reference;
  std::uint32_t flags{0};
};

struct PortalData {
  FormKey reference;
  std::optional<FormKey> base;
  bool has_placement{false};
  Vec3 position{};
  Vec3 rotation{};
  float scale{1.0f};
  std::optional<SizePositionRotation> portal_rect;
  std::vector<Portal> room_pairs;
  std::vector<PortalRefLink> reflection_refs;
  std::vector<PortalRefLink> portal_links;
};

struct PowerConnectionLink {
  FormKey ref_a;
  FormKey ref_b;
  FormKey ref_c;
};

struct PowerSplineData {
  FormKey reference;
  std::optional<FormKey> base;
  bool has_placement{false};
  Vec3 position{};
  Vec3 rotation{};
  float scale{1.0f};
  std::optional<Spline> spline;
  bool has_endpoints{false};
  Vec3 start_point{};
  Vec3 end_point{};
  std::optional<BendableSplineData> base_spline;
  std::vector<LinkedReference> linked_references;
  std::vector<PowerConnectionLink> power_links;
};

struct WorkshopBoundsData {
  FormKey reference;
  std::optional<FormKey> base;
  std::optional<FormKey> location_reference;
  bool has_placement{false};
  Vec3 position{};
  Vec3 rotation{};
  float scale{1.0f};
  std::optional<Primitive> primitive;
  std::vector<LinkedReference> linked_references;
  std::vector<FormKey> xpri_references;
  std::vector<PowerConnectionLink> power_links;
  bool has_linked_build_bounds{false};
  FormKey linked_build_ref;
  Vec3 linked_build_position{};
  Vec3 linked_build_rotation{};
  Vec3 linked_build_bounds{};
  std::uint32_t linked_build_primitive_type{0};
};

struct ActivatorProperty {
  FormKey actor_value;
  float value{0.0f};
};

struct ActivatorMetadata {
  std::optional<std::uint16_t> flags;
  std::optional<ByteColor> marker_color;
  std::optional<FormKey> water_type;
  std::optional<FormKey> looping_sound;
  std::optional<FormKey> activate_sound;
  std::optional<FormKey> keyword;
  std::optional<std::string_view> activate_text;
  std::optional<std::string_view> model;
  std::vector<FormKey> keywords;
  std::vector<ActivatorProperty> properties;
};

std::optional<StaticNavmeshGeometry> decode_static_navmesh(const Environment& env, const RecordRef& ref);

std::optional<NavcutVolume> decode_navcut_volume(const Environment& env, const RecordRef& ref);
std::vector<NavcutVolume> decode_cell_navcut_volumes(const Environment& env, const FormKey& cell);

std::optional<RoomboundData> decode_roombound(const Environment& env, const RecordRef& ref);
std::vector<RoomboundData> decode_cell_roombounds(const Environment& env, const FormKey& cell);

std::optional<PortalData> decode_portal(const Environment& env, const RecordRef& ref);
std::vector<PortalData> decode_cell_portals(const Environment& env, const FormKey& cell);

std::optional<PowerSplineData> decode_power_spline(const Environment& env, const RecordRef& ref);

WorkshopBoundsData decode_workshop_bounds(const Environment& env, const RecordRef& ref);

ActivatorMetadata decode_activator_metadata(const Environment& env, const RecordRef& ref);

}  // namespace fo4::env
