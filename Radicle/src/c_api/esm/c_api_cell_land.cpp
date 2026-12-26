#include "c_api_forms_internal.hpp"
#include "c_api_land_internal.hpp"
#include "fo4/forms/land_edit.hpp"

#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace radicle_c_forms_detail;
namespace forms = fo4::forms;
namespace land_c = radicle_c_land_detail;

struct PatchLandHolder {
  radicle_patch_land view{};
  std::string land_plugin;
  land_c::PaintStorage paint;
  land_c::BlendStorage blend;
};

static_assert(static_cast<int>(forms::LandEditStatus::edited) == RADICLE_CELL_LAND_EDITED);
static_assert(static_cast<int>(forms::LandEditStatus::texture_limit) == RADICLE_CELL_LAND_TEXTURE_LIMIT);

radicle_status land_outcome(const forms::LandEditResult& result, int32_t* out_status) {
  *out_status = static_cast<int32_t>(result.status);
  if (result.status == forms::LandEditStatus::edited) return RADICLE_STATUS_OK;
  return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the CELL landscape could not be edited");
}

bool paint_layer_from(const radicle_land_paint_layer& source, forms::LandPaintLayer& layer) {
  if (source.alpha == nullptr && source.alpha_count != 0) return false;
  if (source.texture.plugin != nullptr) {
    const auto texture = to_form_key(source.texture);
    if (!texture) return false;
    layer.texture = *texture;
  }
  layer.quadrant = source.quadrant;
  layer.base = source.is_base != 0;
  layer.layer = source.layer;
  if (source.alpha != nullptr) layer.alpha.assign(source.alpha, source.alpha + source.alpha_count);
  return true;
}

bool paint_from(const radicle_land_paint& source, forms::LandPaint& paint) {
  if (source.colors != nullptr) {
    const auto* first = reinterpret_cast<const std::byte*>(source.colors);
    paint.colors.emplace(first, first + source.color_count);
  }
  if (source.layers == nullptr) return true;
  std::vector<forms::LandPaintLayer> layers(source.layer_count);
  for (std::size_t i = 0; i < source.layer_count; ++i) {
    if (!paint_layer_from(source.layers[i], layers[i])) return false;
  }
  paint.layers = std::move(layers);
  return true;
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_cell_land(radicle_plugin* patch, const radicle_env* env, radicle_form_key cell,
                                        radicle_patch_land** out_land) {
  clear_error();
  if (out_land != nullptr) *out_land = nullptr;
  const auto key = to_form_key(cell);
  if (patch == nullptr || env == nullptr || out_land == nullptr || !key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, a valid cell key and out_land are required");
  }
  return guarded("unknown exception while reading the patch LAND", [&] {
    const auto* land = forms::find_patch_land(patch->value, *key);
    if (land == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "the patch has no LAND for this cell");
    auto holder = std::make_unique<PatchLandHolder>();
    const auto data = fo4::env::decode_landscape(patch->value, *land);
    holder->land_plugin = std::string(land->form_key.owner().filename());
    holder->view.land = {holder->land_plugin.c_str(), land->form_key.local().value()};
    land_c::fill_heights(data, holder->view.heights);
    land_c::fill_paint(*env, data, holder->paint, holder->view.paint);
    land_c::fill_blend(*env, data, holder->blend, holder->view.blend);
    return radicle_c_detail::finish_holder(std::move(holder), out_land);
  });
}

void radicle_patch_land_free(radicle_patch_land* land) { radicle_c_detail::free_holder<PatchLandHolder>(land); }

radicle_status radicle_plugin_set_cell_land_heights(radicle_plugin* patch, const radicle_env* env,
                                                    radicle_form_key cell, const float* heights, size_t count,
                                                    int32_t* out_status) {
  clear_error();
  if (out_status != nullptr) *out_status = -1;
  const auto key = to_form_key(cell);
  if (patch == nullptr || env == nullptr || heights == nullptr || out_status == nullptr || !key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, a valid cell key, heights and out_status are required");
  }
  return guarded("unknown exception while editing CELL land heights", [&] {
    return land_outcome(forms::edit_land_heights(patch->value, env->value, *key, std::span<const float>(heights, count)),
                        out_status);
  });
}

radicle_status radicle_plugin_set_cell_land_paint(radicle_plugin* patch, const radicle_env* env,
                                                  radicle_form_key cell, const radicle_land_paint* paint,
                                                  int32_t* out_status) {
  clear_error();
  if (out_status != nullptr) *out_status = -1;
  const auto key = to_form_key(cell);
  if (patch == nullptr || env == nullptr || paint == nullptr || out_status == nullptr || !key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, a valid cell key, paint and out_status are required");
  }
  return guarded("unknown exception while editing CELL land paint", [&] {
    forms::LandPaint input;
    if (!paint_from(*paint, input)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a paint layer has a bad texture key or a NULL alpha with a count");
    }
    return land_outcome(forms::edit_land_paint(patch->value, env->value, *key, input), out_status);
  });
}

}
