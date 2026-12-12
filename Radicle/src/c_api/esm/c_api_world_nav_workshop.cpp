#include "../core/c_api_env_internal.hpp"
#include "fo4/c_api_cell.h"
#include "fo4/c_api_navmesh.h"
#include "fo4/c_api_records.h"
#include "fo4/environment/world_nav_workshop.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <memory>
#include <optional>
#include <vector>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

template <class T>
const T* data_or_null(const std::vector<T>& values) {
  return values.empty() ? nullptr : values.data();
}

void copy3(const fo4::env::Vec3& in, float* out) {
  for (std::size_t i = 0; i < 3; ++i) out[i] = in[i];
}

void copy4(const std::array<float, 4>& in, float* out) {
  for (std::size_t i = 0; i < 4; ++i) out[i] = in[i];
}

radicle_form_key key_of(const radicle_env& env, const fo4::FormKey& value) {
  return to_c_key(env, std::optional<fo4::FormKey>{value});
}

radicle_form_key key_of(const radicle_env& env, const std::optional<fo4::FormKey>& value) {
  return to_c_key(env, value);
}

radicle_status require_env_record(const radicle_env* env, const radicle_record* record, const void* out) {
  if (env == nullptr || record == nullptr || out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, record and an output are required");
  }
  if (!belongs_to_env(env, to_ref(record))) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record does not belong to this environment");
  }
  return RADICLE_STATUS_OK;
}

struct StaticNavmeshHolder {
  radicle_static_navmesh view{};
  std::vector<radicle_navmesh_vertex> vertices;
  std::vector<radicle_navmesh_triangle> triangles;
  std::vector<radicle_navmesh_edge_link> edges;
};

struct RoomboundHolder {
  radicle_roombound view{};
  std::vector<radicle_form_key> linked_rooms;
};

struct RoomboundListHolder {
  radicle_roombound_list view{};
  std::vector<radicle_roombound> items;
  std::vector<std::vector<radicle_form_key>> linked_rooms;
};

struct PortalHolder {
  radicle_portal_data view{};
  std::vector<radicle_portal> room_pairs;
  std::vector<radicle_portal_ref_link> reflection_refs;
  std::vector<radicle_portal_ref_link> portal_links;
};

struct PortalListHolder {
  radicle_portal_list view{};
  std::vector<radicle_portal_data> items;
  std::vector<std::vector<radicle_portal>> room_pairs;
  std::vector<std::vector<radicle_portal_ref_link>> reflection_refs;
  std::vector<std::vector<radicle_portal_ref_link>> portal_links;
};

struct PowerSplineHolder {
  radicle_power_spline view{};
  std::vector<radicle_linked_ref> linked_refs;
  std::vector<radicle_power_connection_link> power_links;
};

struct WorkshopBoundsHolder {
  radicle_workshop_bounds view{};
  std::vector<radicle_linked_ref> linked_refs;
  std::vector<radicle_form_key> xpri_refs;
  std::vector<radicle_power_connection_link> power_links;
};

struct ActivatorMetadataHolder {
  radicle_activator_metadata view{};
  std::vector<radicle_form_key> keywords;
  std::vector<radicle_activator_property> properties;
};

radicle_navcut_volume to_c_navcut(const radicle_env& env, const fo4::env::NavcutVolume& in) {
  radicle_navcut_volume out{};
  out.reference = key_of(env, in.reference);
  out.base = key_of(env, in.base);
  out.has_placement = in.has_placement ? 1 : 0;
  copy3(in.position, out.position);
  copy3(in.rotation, out.rotation);
  out.scale = in.scale;
  out.has_navc = in.has_navc ? 1 : 0;
  out.has_xprm = in.has_xprm ? 1 : 0;
  copy3(in.bounds, out.bounds);
  copy3(in.center_offset, out.center_offset);
  copy4(in.color, out.color);
  out.primitive_type = in.primitive_type;
  out.navc_link = key_of(env, in.navc_link);
  out.record_flags = in.record_flags;
  out.is_collision_filter = in.is_collision_filter ? 1 : 0;
  out.is_collision_box = in.is_collision_box ? 1 : 0;
  out.initially_disabled = in.initially_disabled ? 1 : 0;
  return out;
}

radicle_roombound build_roombound_view(const radicle_env& env, const fo4::env::RoomboundData& in,
                                       std::vector<radicle_form_key>& linked_rooms) {
  radicle_roombound out{};
  out.reference = key_of(env, in.reference);
  out.base = key_of(env, in.base);
  out.has_placement = in.has_placement ? 1 : 0;
  copy3(in.position, out.position);
  copy3(in.rotation, out.rotation);
  out.scale = in.scale;
  if (in.primitive) {
    out.has_primitive = 1;
    copy3(in.primitive->bounds, out.primitive_bounds);
    copy4(in.primitive->color, out.primitive_color);
    out.primitive_type = in.primitive->type;
  }
  if (in.room) {
    out.has_room = 1;
    out.linked_room_count = in.room->linked_room_count;
    out.room_flags = in.room->flags;
    out.lighting_template = key_of(env, in.room->lighting_template);
    out.image_space = key_of(env, in.room->image_space);
    linked_rooms.reserve(in.room->linked_rooms.size());
    for (const auto& room : in.room->linked_rooms) linked_rooms.push_back(key_of(env, room));
  }
  out.linked_rooms = data_or_null(linked_rooms);
  out.linked_rooms_size = linked_rooms.size();
  if (in.room_group) {
    out.has_room_group = 1;
    out.room_group = key_of(env, in.room_group);
  }
  if (in.has_room_group_bounds) {
    out.has_room_group_bounds = 1;
    copy3(in.room_group_min, out.room_group_min);
    copy3(in.room_group_max, out.room_group_max);
  }
  return out;
}

radicle_portal_data build_portal_view(const radicle_env& env, const fo4::env::PortalData& in,
                                      std::vector<radicle_portal>& room_pairs,
                                      std::vector<radicle_portal_ref_link>& reflection_refs,
                                      std::vector<radicle_portal_ref_link>& portal_links) {
  radicle_portal_data out{};
  out.reference = key_of(env, in.reference);
  out.base = key_of(env, in.base);
  out.has_placement = in.has_placement ? 1 : 0;
  copy3(in.position, out.position);
  copy3(in.rotation, out.rotation);
  out.scale = in.scale;
  if (in.portal_rect) {
    out.has_portal_rect = 1;
    out.portal_size[0] = in.portal_rect->width;
    out.portal_size[1] = in.portal_rect->height;
    copy3(in.portal_rect->position, out.portal_position);
    copy4(in.portal_rect->rotation, out.portal_rotation);
  }
  room_pairs.reserve(in.room_pairs.size());
  for (const auto& pair : in.room_pairs) {
    room_pairs.push_back({key_of(env, pair.origin), key_of(env, pair.destination)});
  }
  reflection_refs.reserve(in.reflection_refs.size());
  for (const auto& link : in.reflection_refs) {
    reflection_refs.push_back({key_of(env, link.reference), link.flags});
  }
  portal_links.reserve(in.portal_links.size());
  for (const auto& link : in.portal_links) {
    portal_links.push_back({key_of(env, link.reference), link.flags});
  }
  out.room_pairs = data_or_null(room_pairs);
  out.room_pair_count = room_pairs.size();
  out.reflection_refs = data_or_null(reflection_refs);
  out.reflection_ref_count = reflection_refs.size();
  out.portal_links = data_or_null(portal_links);
  out.portal_link_count = portal_links.size();
  return out;
}

radicle_bendable_spline_info to_c_bnds(const radicle_env& env, const fo4::env::BendableSplineData& data) {
  radicle_bendable_spline_info info{};
  set_optional(data.default_tiles, info.has_default_tiles, info.default_tiles);
  set_optional(data.default_slices, info.has_default_slices, info.default_slices);
  if (data.tiles_relative_to_length) {
    info.has_tiles_relative_to_length = 1;
    info.tiles_relative_to_length = *data.tiles_relative_to_length ? 1 : 0;
  }
  if (data.default_color) {
    info.has_default_color = 1;
    copy3(*data.default_color, info.default_color);
  }
  set_optional(data.wind_sensibility, info.has_wind_sensibility, info.wind_sensibility);
  set_optional(data.wind_flexibility, info.has_wind_flexibility, info.wind_flexibility);
  info.texture = key_of(env, data.texture);
  return info;
}

}  // namespace

extern "C" {

radicle_status radicle_static_navmesh_decode(const radicle_env* env,
                                             const radicle_record* record,
                                             const radicle_static_navmesh** out_navmesh) {
  clear_error();
  if (const auto status = require_env_record(env, record, out_navmesh); status != RADICLE_STATUS_OK) return status;
  *out_navmesh = nullptr;
  return guarded("unknown exception while decoding object NVNM", [&] {
    const auto decoded = fo4::env::decode_static_navmesh(env->value, *to_ref(record));
    if (!decoded) return fail(RADICLE_STATUS_NOT_FOUND, "record has no NVNM subrecord");
    auto holder = std::make_unique<StaticNavmeshHolder>();
    holder->vertices.reserve(decoded->vertices.size());
    for (const auto& v : decoded->vertices) holder->vertices.push_back({v[0], v[1], v[2]});
    holder->triangles.reserve(decoded->triangles.size());
    for (const auto& t : decoded->triangles) {
      radicle_navmesh_triangle out_t{};
      for (std::size_t i = 0; i < 3; ++i) {
        out_t.vertices[i] = t.vertices[i];
        out_t.edges[i] = t.edges[i];
      }
      out_t.clearance = t.clearance;
      out_t.traversal = t.traversal;
      out_t.flags = t.flags;
      holder->triangles.push_back(out_t);
    }
    holder->edges.reserve(decoded->edges.size());
    for (const auto& e : decoded->edges) {
      holder->edges.push_back({e.type, key_of(*env, e.navmesh), e.triangle, e.edge});
    }
    auto& v = holder->view;
    v.version = decoded->version;
    v.magic = decoded->magic;
    v.vertices = data_or_null(holder->vertices);
    v.vertex_count = holder->vertices.size();
    v.triangles = data_or_null(holder->triangles);
    v.triangle_count = holder->triangles.size();
    v.edges = data_or_null(holder->edges);
    v.edge_count = holder->edges.size();
    v.door_link_count = decoded->door_link_count;
    v.cover_count = decoded->cover_count;
    v.cover_map_count = decoded->cover_map_count;
    v.waypoint_count = decoded->waypoint_count;
    v.grid_divisor = decoded->grid_divisor;
    v.grid_max_x_distance = decoded->grid_max_x_distance;
    v.grid_max_y_distance = decoded->grid_max_y_distance;
    copy3(decoded->grid_min, v.grid_min);
    copy3(decoded->grid_max, v.grid_max);
    v.internal = holder.get();
    *out_navmesh = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_static_navmesh_free(const radicle_static_navmesh* navmesh) {
  clear_error();
  if (navmesh != nullptr) delete static_cast<StaticNavmeshHolder*>(navmesh->internal);
}

radicle_status radicle_navcut_volume_decode(const radicle_env* env,
                                            const radicle_record* record,
                                            radicle_navcut_volume* out_volume) {
  clear_error();
  if (const auto status = require_env_record(env, record, out_volume); status != RADICLE_STATUS_OK) return status;
  return guarded("unknown exception while decoding navcut volume", [&] {
    const auto decoded = fo4::env::decode_navcut_volume(env->value, *to_ref(record));
    if (!decoded) return fail(RADICLE_STATUS_NOT_FOUND, "record has neither NAVC nor XPRM");
    *out_volume = to_c_navcut(*env, *decoded);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_env_cell_navcut_volumes(const radicle_env* env,
                                               radicle_form_key cell,
                                               radicle_navcut_volume** out_volumes,
                                               size_t* out_count) {
  clear_error();
  if (env == nullptr || out_volumes == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_volumes and out_count are required");
  }
  *out_volumes = nullptr;
  *out_count = 0;
  const auto cell_key = to_form_key(cell);
  if (!cell_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid cell FormKey is required");
  return guarded("unknown exception while listing cell navcut volumes", [&] {
    const auto volumes = fo4::env::decode_cell_navcut_volumes(env->value, *cell_key);
    if (volumes.empty()) return RADICLE_STATUS_OK;
    auto* array = static_cast<radicle_navcut_volume*>(std::malloc(volumes.size() * sizeof(radicle_navcut_volume)));
    if (array == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate navcut volume array");
    for (std::size_t i = 0; i < volumes.size(); ++i) array[i] = to_c_navcut(*env, volumes[i]);
    *out_volumes = array;
    *out_count = volumes.size();
    return RADICLE_STATUS_OK;
  });
}

void radicle_free_navcut_volumes(radicle_navcut_volume* volumes) {
  clear_error();
  std::free(static_cast<void*>(volumes));
}

radicle_status radicle_roombound_decode(const radicle_env* env,
                                        const radicle_record* record,
                                        radicle_roombound** out_roombound) {
  clear_error();
  if (const auto status = require_env_record(env, record, out_roombound); status != RADICLE_STATUS_OK) return status;
  *out_roombound = nullptr;
  return guarded("unknown exception while decoding roombound", [&] {
    const auto decoded = fo4::env::decode_roombound(env->value, *to_ref(record));
    if (!decoded) return fail(RADICLE_STATUS_NOT_FOUND, "record has no roombound data");
    auto holder = std::make_unique<RoomboundHolder>();
    holder->view = build_roombound_view(*env, *decoded, holder->linked_rooms);
    holder->view.internal = holder.get();
    *out_roombound = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_roombound_free(radicle_roombound* roombound) {
  clear_error();
  if (roombound != nullptr) delete static_cast<RoomboundHolder*>(roombound->internal);
}

radicle_status radicle_env_cell_roombounds(const radicle_env* env,
                                           radicle_form_key cell,
                                           radicle_roombound_list** out_list) {
  clear_error();
  if (env == nullptr || out_list == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_list are required");
  }
  *out_list = nullptr;
  const auto cell_key = to_form_key(cell);
  if (!cell_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid cell FormKey is required");
  return guarded("unknown exception while listing cell roombounds", [&] {
    const auto rooms = fo4::env::decode_cell_roombounds(env->value, *cell_key);
    auto holder = std::make_unique<RoomboundListHolder>();
    holder->items.reserve(rooms.size());
    holder->linked_rooms.reserve(rooms.size());
    for (const auto& room : rooms) {
      auto& links = holder->linked_rooms.emplace_back();
      holder->items.push_back(build_roombound_view(*env, room, links));
    }
    holder->view.items = data_or_null(holder->items);
    holder->view.count = holder->items.size();
    holder->view.internal = holder.get();
    *out_list = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_roombound_list_free(radicle_roombound_list* list) {
  clear_error();
  if (list != nullptr) delete static_cast<RoomboundListHolder*>(list->internal);
}

radicle_status radicle_portal_decode(const radicle_env* env,
                                     const radicle_record* record,
                                     radicle_portal_data** out_portal) {
  clear_error();
  if (const auto status = require_env_record(env, record, out_portal); status != RADICLE_STATUS_OK) return status;
  *out_portal = nullptr;
  return guarded("unknown exception while decoding portal", [&] {
    const auto decoded = fo4::env::decode_portal(env->value, *to_ref(record));
    if (!decoded) return fail(RADICLE_STATUS_NOT_FOUND, "record has no portal data");
    auto holder = std::make_unique<PortalHolder>();
    holder->view = build_portal_view(*env, *decoded, holder->room_pairs, holder->reflection_refs,
                                     holder->portal_links);
    holder->view.internal = holder.get();
    *out_portal = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_portal_free(radicle_portal_data* portal) {
  clear_error();
  if (portal != nullptr) delete static_cast<PortalHolder*>(portal->internal);
}

radicle_status radicle_env_cell_portals(const radicle_env* env,
                                        radicle_form_key cell,
                                        radicle_portal_list** out_list) {
  clear_error();
  if (env == nullptr || out_list == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_list are required");
  }
  *out_list = nullptr;
  const auto cell_key = to_form_key(cell);
  if (!cell_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid cell FormKey is required");
  return guarded("unknown exception while listing cell portals", [&] {
    const auto portals = fo4::env::decode_cell_portals(env->value, *cell_key);
    auto holder = std::make_unique<PortalListHolder>();
    holder->items.reserve(portals.size());
    holder->room_pairs.reserve(portals.size());
    holder->reflection_refs.reserve(portals.size());
    holder->portal_links.reserve(portals.size());
    for (const auto& portal : portals) {
      auto& pairs = holder->room_pairs.emplace_back();
      auto& refs = holder->reflection_refs.emplace_back();
      auto& links = holder->portal_links.emplace_back();
      holder->items.push_back(build_portal_view(*env, portal, pairs, refs, links));
    }
    holder->view.items = data_or_null(holder->items);
    holder->view.count = holder->items.size();
    holder->view.internal = holder.get();
    *out_list = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_portal_list_free(radicle_portal_list* list) {
  clear_error();
  if (list != nullptr) delete static_cast<PortalListHolder*>(list->internal);
}

radicle_status radicle_power_spline_decode(const radicle_env* env,
                                           const radicle_record* record,
                                           radicle_power_spline** out_spline) {
  clear_error();
  if (const auto status = require_env_record(env, record, out_spline); status != RADICLE_STATUS_OK) return status;
  *out_spline = nullptr;
  return guarded("unknown exception while decoding power spline", [&] {
    const auto decoded = fo4::env::decode_power_spline(env->value, *to_ref(record));
    if (!decoded) return fail(RADICLE_STATUS_NOT_FOUND, "record has no power spline data");
    auto holder = std::make_unique<PowerSplineHolder>();
    auto& v = holder->view;
    v.reference = key_of(*env, decoded->reference);
    v.base = key_of(*env, decoded->base);
    v.has_placement = decoded->has_placement ? 1 : 0;
    copy3(decoded->position, v.position);
    copy3(decoded->rotation, v.rotation);
    v.scale = decoded->scale;
    if (decoded->spline) {
      v.has_spline = 1;
      v.slack = decoded->spline->slack;
      v.thickness = decoded->spline->thickness;
      copy3(decoded->spline->half_extents, v.half_extents);
      if (decoded->spline->wind_detached_end) {
        v.has_wind_detached_end = 1;
        v.wind_detached_end = *decoded->spline->wind_detached_end ? 1 : 0;
      }
    }
    if (decoded->has_endpoints) {
      v.has_endpoints = 1;
      copy3(decoded->start_point, v.start_point);
      copy3(decoded->end_point, v.end_point);
    }
    if (decoded->base_spline) {
      v.has_base_spline = 1;
      v.base_spline = to_c_bnds(*env, *decoded->base_spline);
    }
    holder->linked_refs.reserve(decoded->linked_references.size());
    for (const auto& link : decoded->linked_references) {
      holder->linked_refs.push_back({key_of(*env, link.keyword), key_of(*env, link.reference)});
    }
    holder->power_links.reserve(decoded->power_links.size());
    for (const auto& link : decoded->power_links) {
      holder->power_links.push_back({key_of(*env, link.ref_a), key_of(*env, link.ref_b), key_of(*env, link.ref_c)});
    }
    v.linked_refs = data_or_null(holder->linked_refs);
    v.linked_ref_count = holder->linked_refs.size();
    v.power_links = data_or_null(holder->power_links);
    v.power_link_count = holder->power_links.size();
    v.internal = holder.get();
    *out_spline = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_power_spline_free(radicle_power_spline* spline) {
  clear_error();
  if (spline != nullptr) delete static_cast<PowerSplineHolder*>(spline->internal);
}

radicle_status radicle_workshop_bounds_decode(const radicle_env* env,
                                              const radicle_record* record,
                                              radicle_workshop_bounds** out_bounds) {
  clear_error();
  if (const auto status = require_env_record(env, record, out_bounds); status != RADICLE_STATUS_OK) return status;
  *out_bounds = nullptr;
  return guarded("unknown exception while decoding workshop bounds", [&] {
    const auto decoded = fo4::env::decode_workshop_bounds(env->value, *to_ref(record));
    auto holder = std::make_unique<WorkshopBoundsHolder>();
    auto& v = holder->view;
    v.reference = key_of(*env, decoded.reference);
    v.base = key_of(*env, decoded.base);
    v.location_reference = key_of(*env, decoded.location_reference);
    v.has_placement = decoded.has_placement ? 1 : 0;
    copy3(decoded.position, v.position);
    copy3(decoded.rotation, v.rotation);
    v.scale = decoded.scale;
    if (decoded.primitive) {
      v.has_primitive = 1;
      copy3(decoded.primitive->bounds, v.primitive_bounds);
      copy4(decoded.primitive->color, v.primitive_color);
      v.primitive_type = decoded.primitive->type;
    }
    holder->linked_refs.reserve(decoded.linked_references.size());
    for (const auto& link : decoded.linked_references) {
      holder->linked_refs.push_back({key_of(*env, link.keyword), key_of(*env, link.reference)});
    }
    holder->xpri_refs.reserve(decoded.xpri_references.size());
    for (const auto& ref_key : decoded.xpri_references) {
      holder->xpri_refs.push_back(key_of(*env, ref_key));
    }
    holder->power_links.reserve(decoded.power_links.size());
    for (const auto& link : decoded.power_links) {
      holder->power_links.push_back({key_of(*env, link.ref_a), key_of(*env, link.ref_b), key_of(*env, link.ref_c)});
    }
    v.linked_refs = data_or_null(holder->linked_refs);
    v.linked_ref_count = holder->linked_refs.size();
    v.xpri_refs = data_or_null(holder->xpri_refs);
    v.xpri_ref_count = holder->xpri_refs.size();
    v.power_links = data_or_null(holder->power_links);
    v.power_link_count = holder->power_links.size();
    if (decoded.has_linked_build_bounds) {
      v.has_linked_build_bounds = 1;
      v.linked_build_ref = key_of(*env, decoded.linked_build_ref);
      copy3(decoded.linked_build_position, v.linked_build_position);
      copy3(decoded.linked_build_rotation, v.linked_build_rotation);
      copy3(decoded.linked_build_bounds, v.linked_build_bounds);
      v.linked_build_primitive_type = decoded.linked_build_primitive_type;
    }
    v.internal = holder.get();
    *out_bounds = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_workshop_bounds_free(radicle_workshop_bounds* bounds) {
  clear_error();
  if (bounds != nullptr) delete static_cast<WorkshopBoundsHolder*>(bounds->internal);
}

radicle_status radicle_activator_metadata_decode(const radicle_env* env,
                                                 const radicle_record* record,
                                                 radicle_activator_metadata** out_metadata) {
  clear_error();
  if (const auto status = require_env_record(env, record, out_metadata); status != RADICLE_STATUS_OK) return status;
  *out_metadata = nullptr;
  return guarded("unknown exception while decoding ACTI metadata", [&] {
    const auto decoded = fo4::env::decode_activator_metadata(env->value, *to_ref(record));
    auto holder = std::make_unique<ActivatorMetadataHolder>();
    auto& v = holder->view;
    set_optional(decoded.flags, v.has_flags, v.flags);
    if (decoded.marker_color) {
      v.has_marker_color = 1;
      v.marker_color = to_c_color(*decoded.marker_color);
    }
    v.water_type = key_of(*env, decoded.water_type);
    v.looping_sound = key_of(*env, decoded.looping_sound);
    v.activate_sound = key_of(*env, decoded.activate_sound);
    v.keyword = key_of(*env, decoded.keyword);
    v.activate_text = stored_text(*env, decoded.activate_text);
    v.model = stored_text(*env, decoded.model);
    holder->keywords.reserve(decoded.keywords.size());
    for (const auto& kw : decoded.keywords) holder->keywords.push_back(key_of(*env, kw));
    holder->properties.reserve(decoded.properties.size());
    for (const auto& prop : decoded.properties) {
      holder->properties.push_back({key_of(*env, prop.actor_value), prop.value});
    }
    v.keywords = data_or_null(holder->keywords);
    v.keyword_count = holder->keywords.size();
    v.properties = data_or_null(holder->properties);
    v.property_count = holder->properties.size();
    v.internal = holder.get();
    *out_metadata = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_activator_metadata_free(radicle_activator_metadata* metadata) {
  clear_error();
  if (metadata != nullptr) delete static_cast<ActivatorMetadataHolder*>(metadata->internal);
}

}  // extern "C"
