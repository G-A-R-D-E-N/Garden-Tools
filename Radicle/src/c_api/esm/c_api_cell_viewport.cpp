#include "../core/c_api_env_internal.hpp"
#include "fo4/c_api_navmesh.h"
#include "fo4/environment/navmesh_viewport.hpp"

#include <memory>
#include <utility>
#include <vector>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

struct ViewportHolder {
  radicle_cell_viewport view{};
  std::vector<radicle_navmesh_vertex> vertices;
  std::vector<std::uint32_t> triangles;
};

}  // namespace

extern "C" {

radicle_status radicle_env_cell_viewport(const radicle_env* env, radicle_form_key cell, size_t max_triangles,
                                         const radicle_cell_viewport** out_viewport) {
  clear_error();
  if (!env || !out_viewport) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and output required");
  *out_viewport = nullptr;
  return guarded("unknown exception while merging cell navmeshes", [&] {
    const auto key = to_form_key(cell);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "cell key required");
    std::vector<fo4::env::NavmeshGeometry> meshes;
    std::size_t skipped = 0;
    for (const auto& child : env->value.cell_children(*key)) {
      if (child.ref->record->header.signature != fo4::Signature::from_string("NAVM")) continue;
      auto geometry = fo4::env::decode_navmesh(env->value, *child.ref);
      if (geometry) {
        meshes.push_back(std::move(*geometry));
      } else {
        ++skipped;
      }
    }
    const auto merged = fo4::env::merge_navmesh_viewport(meshes, max_triangles);
    auto holder = std::make_unique<ViewportHolder>();
    for (const auto& v : merged.vertices) holder->vertices.push_back({v[0], v[1], v[2]});
    for (const auto& t : merged.triangles) holder->triangles.insert(holder->triangles.end(), t.begin(), t.end());
    auto& view = holder->view;
    view.navmesh_count = meshes.size();
    view.skipped_navmesh_count = skipped;
    view.vertices = holder->vertices.data();
    view.vertex_count = holder->vertices.size();
    view.triangles = holder->triangles.data();
    view.triangle_count = merged.triangles.size();
    view.dropped_triangle_count = merged.dropped_triangles;
    view.truncated = merged.truncated ? 1 : 0;
    view.has_bounds = merged.has_bounds ? 1 : 0;
    for (std::size_t axis = 0; axis < 3; ++axis) {
      view.bounds_min[axis] = merged.bounds_min[axis];
      view.bounds_max[axis] = merged.bounds_max[axis];
    }
    view.internal = holder.get();
    *out_viewport = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_cell_viewport_free(const radicle_cell_viewport* viewport) {
  if (viewport) delete static_cast<ViewportHolder*>(viewport->internal);
}

}
