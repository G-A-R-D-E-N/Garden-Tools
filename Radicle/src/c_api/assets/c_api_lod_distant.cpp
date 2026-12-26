#include "../core/c_api_env_internal.hpp"
#include "fo4/c_api_lod.h"
#include "fo4/lod/lod.hpp"

#include <memory>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

struct DistantLandHolder {
  radicle_distant_land view{};
  fo4::lod::DistantLandTile tile;
};

}  // namespace

extern "C" {

radicle_status radicle_env_distant_land(const radicle_env* env, radicle_form_key worldspace, int32_t level,
                                        int32_t origin_x, int32_t origin_y, radicle_distant_land** out_tile) {
  clear_error();
  if (!all_present(env, out_tile)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_tile are required");
  *out_tile = nullptr;
  if (!fo4::lod::is_distant_land_level(level)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "level must be 4 or 8");
  return guarded("unknown exception while describing distant land", [&] {
    const auto world = to_form_key(worldspace);
    if (!world) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    if (env->value.winner(*world) == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "worldspace not found");
    auto holder = std::make_unique<DistantLandHolder>();
    if (auto tile = fo4::lod::describe_distant_land_tile(env->value, *world, level, origin_x, origin_y)) {
      holder->tile = std::move(*tile);
    }
    auto& view = holder->view;
    view.land_cells = holder->tile.land_cells;
    view.malformed_cells = holder->tile.malformed_cells;
    if (holder->tile.land_cells > 0) {
      view.side = static_cast<int32_t>(holder->tile.side);
      view.heights = holder->tile.heights.data();
      view.height_count = holder->tile.heights.size();
      view.colors = holder->tile.colors.data();
      view.color_count = holder->tile.colors.size();
      view.texture = holder->tile.texture.c_str();
    }
    return finish_holder(std::move(holder), out_tile);
  });
}

void radicle_distant_land_free(radicle_distant_land* tile) { free_holder<DistantLandHolder>(tile); }

}
