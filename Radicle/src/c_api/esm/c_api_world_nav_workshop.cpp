#include "fo4/c_api_navmesh.h"
#include "fo4/c_api_records.h"
#include "fo4/c_api_dialogue.h"

#include "c_api_forms_internal.hpp"

#include "fo4/environment/base_records.hpp"
#include "fo4/forms/scene.hpp"
#include "fo4/environment/gameplay_systems.hpp"
#include "fo4/plugin/vmad_writer.hpp"

// --- c_api_world_nav_workshop.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using namespace radicle_c_forms_detail;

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

radicle_status radicle_static_navmesh_decode(const radicle_env* env, const radicle_record* record,
    const radicle_static_navmesh** out_navmesh) {
  return guarded(env, record, out_navmesh, "unknown exception while decoding object NVNM",
                 [&](StaticNavmeshHolder& h) -> radicle_status {
    const auto decoded = fo4::env::decode_static_navmesh(env->value, *to_ref(record));
    if (!decoded) return fail(RADICLE_STATUS_NOT_FOUND, "record has no NVNM subrecord");
    h.vertices.reserve(decoded->vertices.size());
    for (const auto& v : decoded->vertices) h.vertices.push_back({v[0], v[1], v[2]});
    h.triangles.reserve(decoded->triangles.size());
    for (const auto& t : decoded->triangles) {
      radicle_navmesh_triangle out_t{};
      for (std::size_t i = 0; i < 3; ++i) {
        out_t.vertices[i] = t.vertices[i];
        out_t.edges[i] = t.edges[i];
      }
      out_t.clearance = t.clearance;
      out_t.traversal = t.traversal;
      out_t.flags = t.flags;
      h.triangles.push_back(out_t);
    }
    h.edges.reserve(decoded->edges.size());
    for (const auto& e : decoded->edges) {
      h.edges.push_back({e.type, key_of(*env, e.navmesh), e.triangle, e.edge});
    }
    auto& v = h.view;
    v.version = decoded->version;
    v.magic = decoded->magic;
    v.vertices = data_or_null(h.vertices);
    v.vertex_count = h.vertices.size();
    v.triangles = data_or_null(h.triangles);
    v.triangle_count = h.triangles.size();
    v.edges = data_or_null(h.edges);
    v.edge_count = h.edges.size();
    v.door_link_count = decoded->door_link_count;
    v.cover_count = decoded->cover_count;
    v.cover_map_count = decoded->cover_map_count;
    v.waypoint_count = decoded->waypoint_count;
    v.grid_divisor = decoded->grid_divisor;
    v.grid_max_x_distance = decoded->grid_max_x_distance;
    v.grid_max_y_distance = decoded->grid_max_y_distance;
    copy3(decoded->grid_min, v.grid_min);
    copy3(decoded->grid_max, v.grid_max);
    return RADICLE_STATUS_OK;
  });
}

void radicle_static_navmesh_free(const radicle_static_navmesh* navmesh) {
  clear_error();
  free_holder<StaticNavmeshHolder>(navmesh);
}

radicle_status radicle_navcut_volume_decode(const radicle_env* env, const radicle_record* record,
    radicle_navcut_volume* out_volume) {
  return guarded(env, record, out_volume, "unknown exception while decoding navcut volume",
                 [&](radicle_navcut_volume& out) -> radicle_status {
    const auto decoded = fo4::env::decode_navcut_volume(env->value, *to_ref(record));
    if (!decoded) return fail(RADICLE_STATUS_NOT_FOUND, "record has neither NAVC nor XPRM");
    out = to_c_navcut(*env, *decoded);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_env_cell_navcut_volumes(const radicle_env* env, radicle_form_key cell,
    radicle_navcut_volume** out_volumes, size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_volumes, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_volumes and out_count are required");
  radicle_c_detail::zero_outs(out_volumes, out_count);
  const auto cell_key = to_form_key(cell);
  if (!cell_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid cell FormKey is required");
  return guarded("unknown exception while listing cell navcut volumes", [&] {
    const auto volumes = fo4::env::decode_cell_navcut_volumes(env->value, *cell_key);
    std::vector<radicle_navcut_volume> rows;
    rows.reserve(volumes.size());
    for (const auto& vol : volumes) rows.push_back(to_c_navcut(*env, vol));
    return copy_out(rows, out_volumes, out_count,
                    {"env, out_volumes and out_count are required", "failed to allocate navcut volume array"});
  });
}

void radicle_free_navcut_volumes(radicle_navcut_volume* volumes) {
  clear_error();
  std::free(static_cast<void*>(volumes));
}

radicle_status radicle_roombound_decode(const radicle_env* env, const radicle_record* record,
    radicle_roombound** out_roombound) {
  return guarded(env, record, out_roombound, "unknown exception while decoding roombound",
                 [&](RoomboundHolder& h) -> radicle_status {
    const auto decoded = fo4::env::decode_roombound(env->value, *to_ref(record));
    if (!decoded) return fail(RADICLE_STATUS_NOT_FOUND, "record has no roombound data");
    h.view = build_roombound_view(*env, *decoded, h.linked_rooms);
    return RADICLE_STATUS_OK;
  });
}

void radicle_roombound_free(radicle_roombound* roombound) {
  clear_error();
  free_holder<RoomboundHolder>(roombound);
}

radicle_status radicle_env_cell_roombounds(const radicle_env* env, radicle_form_key cell,
    radicle_roombound_list** out_list) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_list)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_list are required");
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
    return finish_holder(std::move(holder), out_list);
  });
}

void radicle_roombound_list_free(radicle_roombound_list* list) {
  clear_error();
  free_holder<RoomboundListHolder>(list);
}

radicle_status radicle_portal_decode(const radicle_env* env, const radicle_record* record,
    radicle_portal_data** out_portal) {
  return guarded(env, record, out_portal, "unknown exception while decoding portal",
                 [&](PortalHolder& h) -> radicle_status {
    const auto decoded = fo4::env::decode_portal(env->value, *to_ref(record));
    if (!decoded) return fail(RADICLE_STATUS_NOT_FOUND, "record has no portal data");
    h.view = build_portal_view(*env, *decoded, h.room_pairs, h.reflection_refs, h.portal_links);
    return RADICLE_STATUS_OK;
  });
}

void radicle_portal_free(radicle_portal_data* portal) {
  clear_error();
  free_holder<PortalHolder>(portal);
}

radicle_status radicle_env_cell_portals(const radicle_env* env, radicle_form_key cell, radicle_portal_list** out_list) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_list)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_list are required");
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
    return finish_holder(std::move(holder), out_list);
  });
}

void radicle_portal_list_free(radicle_portal_list* list) {
  clear_error();
  free_holder<PortalListHolder>(list);
}

radicle_status radicle_power_spline_decode(const radicle_env* env, const radicle_record* record,
    radicle_power_spline** out_spline) {
  return guarded(env, record, out_spline, "unknown exception while decoding power spline",
                 [&](PowerSplineHolder& h) -> radicle_status {
    const auto decoded = fo4::env::decode_power_spline(env->value, *to_ref(record));
    if (!decoded) return fail(RADICLE_STATUS_NOT_FOUND, "record has no power spline data");
    auto& v = h.view;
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
    h.linked_refs.reserve(decoded->linked_references.size());
    for (const auto& link : decoded->linked_references) {
      h.linked_refs.push_back({key_of(*env, link.keyword), key_of(*env, link.reference)});
    }
    h.power_links.reserve(decoded->power_links.size());
    for (const auto& link : decoded->power_links) {
      h.power_links.push_back({key_of(*env, link.ref_a), key_of(*env, link.ref_b), key_of(*env, link.ref_c)});
    }
    v.linked_refs = data_or_null(h.linked_refs);
    v.linked_ref_count = h.linked_refs.size();
    v.power_links = data_or_null(h.power_links);
    v.power_link_count = h.power_links.size();
    return RADICLE_STATUS_OK;
  });
}

void radicle_power_spline_free(radicle_power_spline* spline) {
  clear_error();
  free_holder<PowerSplineHolder>(spline);
}

radicle_status radicle_workshop_bounds_decode(const radicle_env* env, const radicle_record* record,
    radicle_workshop_bounds** out_bounds) {
  return guarded(env, record, out_bounds, "unknown exception while decoding workshop bounds",
                 [&](WorkshopBoundsHolder& h) {
    const auto decoded = fo4::env::decode_workshop_bounds(env->value, *to_ref(record));
    auto& v = h.view;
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
    h.linked_refs.reserve(decoded.linked_references.size());
    for (const auto& link : decoded.linked_references) {
      h.linked_refs.push_back({key_of(*env, link.keyword), key_of(*env, link.reference)});
    }
    h.xpri_refs.reserve(decoded.xpri_references.size());
    for (const auto& ref_key : decoded.xpri_references) {
      h.xpri_refs.push_back(key_of(*env, ref_key));
    }
    h.power_links.reserve(decoded.power_links.size());
    for (const auto& link : decoded.power_links) {
      h.power_links.push_back({key_of(*env, link.ref_a), key_of(*env, link.ref_b), key_of(*env, link.ref_c)});
    }
    v.linked_refs = data_or_null(h.linked_refs);
    v.linked_ref_count = h.linked_refs.size();
    v.xpri_refs = data_or_null(h.xpri_refs);
    v.xpri_ref_count = h.xpri_refs.size();
    v.power_links = data_or_null(h.power_links);
    v.power_link_count = h.power_links.size();
    if (decoded.has_linked_build_bounds) {
      v.has_linked_build_bounds = 1;
      v.linked_build_ref = key_of(*env, decoded.linked_build_ref);
      copy3(decoded.linked_build_position, v.linked_build_position);
      copy3(decoded.linked_build_rotation, v.linked_build_rotation);
      copy3(decoded.linked_build_bounds, v.linked_build_bounds);
      v.linked_build_primitive_type = decoded.linked_build_primitive_type;
    }
  });
}

void radicle_workshop_bounds_free(radicle_workshop_bounds* bounds) {
  clear_error();
  free_holder<WorkshopBoundsHolder>(bounds);
}

radicle_status radicle_activator_metadata_decode(const radicle_env* env, const radicle_record* record,
    radicle_activator_metadata** out_metadata) {
  return guarded(env, record, out_metadata, "unknown exception while decoding ACTI metadata",
                 [&](ActivatorMetadataHolder& h) {
    const auto decoded = fo4::env::decode_activator_metadata(env->value, *to_ref(record));
    auto& v = h.view;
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
    h.keywords.reserve(decoded.keywords.size());
    for (const auto& kw : decoded.keywords) h.keywords.push_back(key_of(*env, kw));
    h.properties.reserve(decoded.properties.size());
    for (const auto& prop : decoded.properties) {
      h.properties.push_back({key_of(*env, prop.actor_value), prop.value});
    }
    v.keywords = data_or_null(h.keywords);
    v.keyword_count = h.keywords.size();
    v.properties = data_or_null(h.properties);
    v.property_count = h.properties.size();
  });
}

void radicle_activator_metadata_free(radicle_activator_metadata* metadata) {
  clear_error();
  free_holder<ActivatorMetadataHolder>(metadata);
}

}  // extern "C"

// --- c_api_scene_camera.cpp ---
namespace {

template <typename Fn>
radicle_status camera_guarded(const char* what, Fn&& fn) {
  return guarded(what, [&] {
    try {
      return fn();
    } catch (const fo4::schema::FormLinkFieldError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::schema::ScalarError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const std::invalid_argument& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_read_scene_action_camera(const radicle_plugin* plugin, radicle_form_key key,
    size_t action, uint8_t* has_value, float* fov, float* rate) {
  clear_error();
  const auto form_key = to_form_key(key);
  if (!plugin || !form_key || !has_value || !fov || !rate)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, scene and output pointers are required");
  *has_value = 0; *fov = 0; *rate = 0;
  return camera_guarded("unknown exception while reading dialogue camera", [&] {
    const auto camera = fo4::read_scene_action_camera(plugin->value, *form_key, action);
    if (!camera) return fail(RADICLE_STATUS_NOT_FOUND, "scene or dialogue action not found");
    if (camera->value) {
      *has_value = 1;
      *fov = camera->value->fov;
      *rate = camera->value->rate;
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_set_scene_action_camera(radicle_plugin* plugin, radicle_form_key key, size_t action,
    uint8_t has_value, float fov, float rate) {
  clear_error();
  const auto form_key = to_form_key(key);
  if (!plugin || !form_key || has_value > 1)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, scene and valid camera presence are required");
  return camera_guarded("unknown exception while setting dialogue camera", [&] {
    const auto value = has_value ? std::optional<fo4::SceneActionCamera>{fo4::SceneActionCamera{fov, rate}} : std::nullopt;
    switch (fo4::set_scene_action_camera(plugin->value, *form_key, action, value)) {
      case fo4::FormLinkFieldMutationStatus::record_missing:
      case fo4::FormLinkFieldMutationStatus::subrecord_missing:
        return fail(RADICLE_STATUS_NOT_FOUND, "scene or supported dialogue action not found");
      case fo4::FormLinkFieldMutationStatus::record_mismatch:
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not a scene");
      default: return RADICLE_STATUS_OK;
    }
  });
}

}

namespace {

using Status = fo4::forms::SceneAuthorStatus;

radicle_status status_result(Status status) {
  switch (status) {
    case Status::ok:
      return RADICLE_STATUS_OK;
    case Status::quest_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "no QUST record with that form key is in the plugin");
    case Status::not_local:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "scenes must be created on a quest local to this plugin, not owned by a master");
    case Status::invalid_argument:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "scene argument is invalid: the editor id holds an embedded NUL byte");
    case Status::undecodable:
      return fail(RADICLE_STATUS_PARSE_ERROR, "the record is present but cannot be decoded");
    case Status::structure_invalid:
      return fail(RADICLE_STATUS_PARSE_ERROR,
                  "the quest group layout does not match what this write expects, or a form key does not resolve through the masters");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown scene authoring status");
}

bool valid_text(const char* text) {
  return text == nullptr || (fo4::text::is_valid_utf8(text) && text_representable(text));
}

std::string text_or_empty(const char* text) {
  return text == nullptr ? std::string{} : std::string(text);
}

radicle_status created(fo4::Plugin& plugin, const fo4::forms::SceneCreateResult& result,
                       radicle_form_key* out_key) {
  if (result.status != Status::ok) return status_result(result.status);
  *out_key = {plugin.key.filename().data(), result.key.local().value()};
  return RADICLE_STATUS_OK;
}

}

extern "C" {

radicle_status radicle_plugin_create_scene(radicle_plugin* plugin,  radicle_form_key quest, 
    const radicle_scene_spec* spec,  radicle_form_key* out_key) {
  clear_error();
  if (out_key != nullptr) *out_key = {nullptr, 0};
  const auto quest_key = to_form_key(quest);
  if (plugin == nullptr || spec == nullptr || out_key == nullptr || !quest_key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid quest key, spec and out_key are required");
  }
  if (!valid_text(spec->editor_id)) return bad_text();
  return guarded("unknown exception while creating a scene", [&] {
    fo4::forms::SceneSpec native;
    native.editor_id = text_or_empty(spec->editor_id);
    native.flags = spec->flags;
    native.index = spec->index;
    return created(plugin->value, fo4::forms::create_scene(plugin->value, *quest_key, native), out_key);
  });
}

}

namespace {

struct InfoPresentationHolder {
  radicle_dialogue_info_presentation view{};
  std::vector<radicle_dialogue_response_presentation> responses;
};

radicle_dialogue_text presentation_text(const radicle_env& env, const fo4::env::RecordName& name) {
  return {static_cast<radicle_name_kind>(name.kind),
          name.kind == fo4::env::NameKind::inline_text ? stored_text(env, name.text) : nullptr,
          name.string_id};
}

}  // namespace

extern "C" {

radicle_status radicle_dialogue_info_presentation_decode(const radicle_env* env, const radicle_record* record,
    const radicle_dialogue_info_presentation** out_presentation) {
  return guarded(env, record, out_presentation, "unknown exception while decoding INFO presentation",
                 [&](InfoPresentationHolder& h) {
    const auto info = fo4::env::decode_dialogue_info(env->value, *to_ref(record));
    h.view.prompt = presentation_text(*env, info.prompt);
    for (const auto& r : info.responses) {
      radicle_dialogue_response_presentation row{};
      row.number = r.number;
      row.has_emotion = static_cast<uint8_t>(!r.emotion.owner().empty() ? 1 : 0);
      row.emotion = to_c_key(*env, r.emotion);
      row.emotion_raw = r.emotion_raw;
      row.emotion_editor_id = stored_text(*env, r.emotion_editor_id);
      row.interrupt_percent = r.interrupt_percent;
      row.has_idle_interrupt_percent = static_cast<uint8_t>(r.idle_interrupt_percent ? 1 : 0);
      row.idle_interrupt_percent = r.idle_interrupt_percent.value_or(0);
      row.camera_target_alias = r.camera_target_alias;
      row.camera_location_alias = r.camera_location_alias;
      row.has_camera_path = static_cast<uint8_t>(r.camera_path ? 1 : 0);
      row.camera_path = to_c_key(*env, r.camera_path);
      row.has_speaker_idle = static_cast<uint8_t>(r.speaker_idle ? 1 : 0);
      row.speaker_idle = to_c_key(*env, r.speaker_idle);
      row.has_listener_idle = static_cast<uint8_t>(r.listener_idle ? 1 : 0);
      row.listener_idle = to_c_key(*env, r.listener_idle);
      row.text = presentation_text(*env, r.text);
      row.script_notes = stored_text(*env, r.script_notes);
      h.responses.push_back(row);
    }
    h.view.responses = data_or_null(h.responses);
    h.view.response_count = h.responses.size();
  }, "env, record and output required");
}

void radicle_dialogue_info_presentation_free(const radicle_dialogue_info_presentation* presentation) {
  free_holder<InfoPresentationHolder>(presentation);
}

}
