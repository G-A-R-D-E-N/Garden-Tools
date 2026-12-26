#include "fo4/c_api_swf_verbs.h"

#include "../core/c_api_env_internal.hpp"
#include "c_api_swf_internal.hpp"

#include "fo4/asset_pipeline/trace_image.hpp"
#include "fo4/swf/swf_trace.hpp"

#include <span>
#include <string>

using radicle_c_detail::clear_error;
using radicle_c_detail::fail;
using radicle_c_env_detail::guarded;

radicle_status radicle_swf_history_import_trace(radicle_swf_history* history, const uint8_t* png,
                                                size_t png_size, uint32_t max_colours,
                                                double tolerance,
                                                radicle_swf_trace_result* out_result) {
  clear_error();
  if (out_result != nullptr) *out_result = {};
  if (history == nullptr || png == nullptr || png_size == 0 || out_result == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "history, png and out_result are required");
  }
  out_result->revision = history->history.revision();
  return guarded("unknown exception while tracing an image", [&] {
    fo4::swf::RgbaImage image;
    std::string message;
    const std::span<const std::byte> bytes(reinterpret_cast<const std::byte*>(png), png_size);
    if (!fo4::asset_pipeline::decode_trace_image(bytes, image, message)) {
      return fail(RADICLE_STATUS_PARSE_ERROR, message.c_str());
    }
    fo4::swf::SwfTagPlan plan;
    fo4::swf::TracedImport traced;
    const fo4::swf::TraceOptions options{max_colours, tolerance};
    if (!fo4::swf::plan_trace_import(history->history.file(), image, options, plan, traced, message) ||
        !history->history.apply(plan, message)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, message.c_str());
    }
    out_result->character_id = traced.character_id;
    out_result->depth = traced.depth;
    out_result->colours = traced.colours;
    out_result->edges = traced.edges;
    out_result->changed = 1;
    out_result->revision = history->history.revision();
    return RADICLE_STATUS_OK;
  });
}
