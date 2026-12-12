#include "fo4/c_api_nif.h"

#include "../core/c_api_internal.hpp"
#include "c_api_nif_internal.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/connect_points.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace {

using namespace radicle_c_detail;

struct NifConnectPointListHolder {
  radicle_nif_connect_point_list view{};
  std::deque<std::string> strings;
  std::vector<radicle_nif_connect_point> points;
  std::vector<const char*> child_targets;

  const char* keep(const std::string& text) {
    strings.push_back(text);
    return strings.back().c_str();
  }
};

radicle_nif_connect_resolution to_c_resolution(fo4::nif::ConnectParentResolution res) {
  switch (res) {
    case fo4::nif::ConnectParentResolution::local: return RADICLE_NIF_CONNECT_LOCAL;
    case fo4::nif::ConnectParentResolution::resolved: return RADICLE_NIF_CONNECT_RESOLVED;
    case fo4::nif::ConnectParentResolution::unresolved: return RADICLE_NIF_CONNECT_UNRESOLVED;
    case fo4::nif::ConnectParentResolution::ambiguous: return RADICLE_NIF_CONNECT_AMBIGUOUS;
  }
  return RADICLE_NIF_CONNECT_UNRESOLVED;
}

}  // namespace

extern "C" {

radicle_status radicle_nif_connect_points_decode(
    const radicle_nif* nif,
    const radicle_nif_connect_point_list** out_list) {
  clear_error();
  if (out_list != nullptr) *out_list = nullptr;
  if (nif == nullptr || out_list == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and out_list are required");
  }
  try {
    auto holder = std::make_unique<NifConnectPointListHolder>();
    const auto blocks = fo4::nif::connect_point_blocks(nif->file);
    for (const auto block : blocks) {
      const auto& type = nif->file.blocks().at(block).type;
      if (type == fo4::nif::k_connect_parents_type) {
        const auto parents = fo4::nif::read_connect_parents(nif->file, block);
        const char* block_name_c = holder->keep(parents.name);
        const bool block_is_cpa = (parents.name == "CPA");
        for (const auto& pt : parents.points) {
          radicle_nif_connect_point out{};
          out.block = block;
          out.block_name = block_name_c;
          out.parent = holder->keep(pt.parent);
          out.name = holder->keep(pt.name);
          for (std::size_t i = 0; i < 4; ++i) out.rotation[i] = pt.rotation[i];
          for (std::size_t i = 0; i < 3; ++i) out.translation[i] = pt.translation[i];
          out.scale = pt.scale;
          const auto resolution = fo4::nif::connect_parent_resolution(nif->file, pt);
          out.resolution = to_c_resolution(resolution);
          if (resolution == fo4::nif::ConnectParentResolution::local ||
              resolution == fo4::nif::ConnectParentResolution::resolved) {
            const auto world = fo4::nif::connect_point_world_position(nif->file, pt);
            for (std::size_t i = 0; i < 3; ++i) out.world_position[i] = world[i];
          } else {
            for (std::size_t i = 0; i < 3; ++i) out.world_position[i] = pt.translation[i];
          }
          out.is_cpa =
              (block_is_cpa || pt.parent == fo4::nif::k_workshop_connect_parent) ? 1u : 0u;
          holder->points.push_back(out);
        }
      } else if (type == fo4::nif::k_connect_children_type) {
        const auto children = fo4::nif::read_connect_children(nif->file, block);
        if (children.skinned) holder->view.has_skinned_children = 1u;
        for (const auto& target : children.names) {
          holder->child_targets.push_back(holder->keep(target));
        }
      }
    }

    auto& v = holder->view;
    v.points = holder->points.empty() ? nullptr : holder->points.data();
    v.point_count = holder->points.size();
    v.child_targets = holder->child_targets.empty() ? nullptr : holder->child_targets.data();
    v.child_target_count = holder->child_targets.size();
    v.internal = holder.get();
    *out_list = &holder.release()->view;
    return RADICLE_STATUS_OK;
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const fo4::parse_error& error) {
    return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_INTERNAL_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while decoding NIF connect points");
  }
}

void radicle_nif_connect_points_free(const radicle_nif_connect_point_list* list) {
  if (list == nullptr) return;
  delete static_cast<NifConnectPointListHolder*>(list->internal);
}

}  // extern "C"
