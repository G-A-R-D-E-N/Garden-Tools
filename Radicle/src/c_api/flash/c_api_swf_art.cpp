#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_internal.hpp"
#include "c_api_swf_internal.hpp"

#include "fo4/c_api_swf.h"
#include "fo4/c_api_swf_svg.h"
#include "fo4/swf/swf_svg_fit.hpp"
#include "fo4/swf/swf_text_edit.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

using radicle_c_detail::clear_error;
using radicle_c_detail::copy_out_bytes;
using radicle_c_detail::CopyMessages;
using radicle_c_detail::fail;
using radicle_c_detail::zero_outs;
using radicle_c_env_detail::guarded;

namespace {

const fo4::swf::SwfTag* decoded_tag(const radicle_swf* swf, std::size_t index) {
  if (swf == nullptr || index >= swf->tags.size()) {
    return nullptr;
  }
  return swf->tags[index].tag;
}

const std::vector<fo4::swf::SwfShapeRecord>& morph_frame(const radicle_swf* swf, std::size_t index,
                                                         double ratio) {
  if (swf->morph_frames.size() != swf->tags.size()) {
    swf->morph_frames.resize(swf->tags.size());
  }
  auto& frame = swf->morph_frames[index];
  const double clamped = std::clamp(ratio, 0.0, 1.0);
  if (!frame.filled || frame.ratio != clamped) {
    frame.commands =
        fo4::swf::interpolate_morph_commands(*swf->tags[index].tag->morph_shape, clamped);
    frame.ratio = clamped;
    frame.filled = true;
  }
  return frame.commands;
}

void fill_rect(const fo4::swf::SwfRect& rect, radicle_swf_rect& out) {
  out = {};
  out.x_min = rect.x_min;
  out.x_max = rect.x_max;
  out.y_min = rect.y_min;
  out.y_max = rect.y_max;
}

std::uint8_t shape_version(std::uint16_t code) {
  switch (code) {
    case fo4::swf::tag::kDefineShape:
      return 1;
    case fo4::swf::tag::kDefineShape2:
      return 2;
    case fo4::swf::tag::kDefineShape3:
      return 3;
    default:
      return 4;
  }
}

void fill_fill_style(const fo4::swf::SwfFillStyle& style, radicle_swf_fill_style& out) {
  out = {};
  out.kind = style.type;
  out.color = style.color;
  out.bitmap_id = style.bitmap_id;
  out.spread = style.spread;
  out.interpolation = style.interpolation;
  out.focal_point = style.focal_point.value_or(0);
  out.stop_count = style.stops.size();
  if (style.matrix) {
    out.has_matrix = 1;
    out.matrix[0] = style.matrix->scale_x;
    out.matrix[1] = style.matrix->scale_y;
    out.matrix[2] = style.matrix->rotate_skew0;
    out.matrix[3] = style.matrix->rotate_skew1;
    out.matrix[4] = style.matrix->translate_x;
    out.matrix[5] = style.matrix->translate_y;
  }
}

void fill_matrix(const fo4::swf::SwfMatrix& matrix, std::int32_t (&out)[6]) {
  out[0] = matrix.scale_x;
  out[1] = matrix.scale_y;
  out[2] = matrix.rotate_skew0;
  out[3] = matrix.rotate_skew1;
  out[4] = matrix.translate_x;
  out[5] = matrix.translate_y;
}

void fill_gradient_stop(const fo4::swf::SwfGradientStop& stop, radicle_swf_gradient_stop& out) {
  out = {};
  out.ratio = stop.ratio;
  out.color = stop.color;
}

void fill_gradient_stop(const fo4::swf::SwfMorphGradientStop& stop,
                        radicle_swf_morph_gradient_stop& out) {
  out = {};
  out.start_ratio = stop.start_ratio;
  out.end_ratio = stop.end_ratio;
  out.start_color = stop.start_color;
  out.end_color = stop.end_color;
}

void fill_morph_fill_style(const fo4::swf::SwfMorphFillStyle& style,
                           radicle_swf_morph_fill_style& out) {
  out = {};
  out.kind = style.type;
  out.start_color = style.start_color;
  out.end_color = style.end_color;
  out.bitmap_id = style.bitmap_id;
  out.spread = style.spread;
  out.interpolation = style.interpolation;
  out.stop_count = style.stops.size();
  out.has_start_focal = style.start_focal_point.has_value() ? 1 : 0;
  out.start_focal = style.start_focal_point.value_or(0);
  out.has_end_focal = style.end_focal_point.has_value() ? 1 : 0;
  out.end_focal = style.end_focal_point.value_or(0);
  if (style.start_matrix) {
    out.has_start_matrix = 1;
    fill_matrix(*style.start_matrix, out.start_matrix);
  }
  if (style.end_matrix) {
    out.has_end_matrix = 1;
    fill_matrix(*style.end_matrix, out.end_matrix);
  }
}

template <typename Part, typename Out, typename Fn>
radicle_status swf_part(const radicle_swf* swf, size_t index, Out* out,
                        std::optional<Part> fo4::swf::SwfTag::*member,
                        const char* arg_msg, const char* missing_msg, Fn&& fn) {
  clear_error();
  if (out) *out = {};
  const auto* tag = decoded_tag(swf, index);
  if (tag == nullptr || out == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, arg_msg);
  if (!(tag->*member)) return fail(RADICLE_STATUS_NOT_FOUND, missing_msg);
  return fn(*tag, *(tag->*member), *out);
}

void fill_shape_record(const fo4::swf::SwfShapeRecord& source, radicle_swf_shape_record& out) {
  out = {};
  switch (source.kind) {
    case fo4::swf::SwfShapeRecordKind::move:
      out.kind = RADICLE_SWF_RECORD_MOVE;
      break;
    case fo4::swf::SwfShapeRecordKind::style_change:
      out.kind = RADICLE_SWF_RECORD_STYLE_CHANGE;
      break;
    case fo4::swf::SwfShapeRecordKind::straight_edge:
      out.kind = RADICLE_SWF_RECORD_STRAIGHT_EDGE;
      break;
    case fo4::swf::SwfShapeRecordKind::curved_edge:
      out.kind = RADICLE_SWF_RECORD_CURVED_EDGE;
      break;
  }
  out.x = source.x;
  out.y = source.y;
  out.control_x = source.control_x;
  out.control_y = source.control_y;
  out.fill0 = source.fill0;
  out.fill1 = source.fill1;
  out.line = source.line;
}

radicle_status morph_record_at(const radicle_swf* swf, size_t index, size_t record, bool end_stream,
                               radicle_swf_shape_record* out_record) {
  return swf_part(swf, index, out_record, &fo4::swf::SwfTag::morph_shape,
                  "swf, out_record and a tag index are required", "the tag carries no decoded morph shape",
                  [&](const auto&, const auto& morph, auto& out) {
                    const auto& records = end_stream ? morph.end_records : morph.start_records;
                    if (record >= records.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the morph record index is out of range");
                    }
                    fill_shape_record(records[record], out);
                    return RADICLE_STATUS_OK;
                  });
}

bool to_shape_record(const radicle_swf_shape_record& source, fo4::swf::SwfShapeRecord& out) {
  if (static_cast<int>(source.kind) < 0 || source.kind > RADICLE_SWF_RECORD_CURVED_EDGE) {
    return false;
  }
  out = {};
  out.kind = static_cast<fo4::swf::SwfShapeRecordKind>(source.kind);
  out.x = source.x;
  out.y = source.y;
  out.control_x = source.control_x;
  out.control_y = source.control_y;
  out.fill0 = source.fill0;
  out.fill1 = source.fill1;
  out.line = source.line;
  return true;
}

}  // namespace

extern "C" {

radicle_status radicle_swf_shape_at(const radicle_swf* swf, size_t index, radicle_swf_shape* out_shape) {
  return swf_part(swf, index, out_shape, &fo4::swf::SwfTag::shape, "swf, out_shape and a tag index are required",
                  "the tag carries no decoded shape", [](const auto& tag, const auto& shape, auto& out) {
                    out.character_id = shape.shape_id;
                    out.version = shape_version(tag.code);
                    out.has_edge_bounds = shape.has_edge_bounds ? 1 : 0;
                    out.flags = shape.flags;
                    fill_rect(shape.bounds, out.bounds);
                    fill_rect(shape.edge_bounds, out.edge_bounds);
                    out.fill_style_count = shape.fill_styles.size();
                    out.line_style_count = shape.line_styles.size();
                    out.edge_count = shape.edge_count;
                    out.curved_edge_count = shape.curved_edge_count;
                    out.style_change_count = shape.style_change_count;
                    out.record_count = shape.records.size();
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_shape_record_at(const radicle_swf* swf, size_t index, size_t record,
                                           radicle_swf_shape_record* out_record) {
  return swf_part(swf, index, out_record, &fo4::swf::SwfTag::shape, "swf, out_record and a tag index are required",
                  "the tag carries no decoded shape", [&](const auto&, const auto& shape, auto& out) {
                    if (record >= shape.records.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the shape record index is out of range");
                    }
                    fill_shape_record(shape.records[record], out);
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_morph_start_record_at(const radicle_swf* swf, size_t index, size_t record,
                                                 radicle_swf_shape_record* out_record) {
  return morph_record_at(swf, index, record, false, out_record);
}

radicle_status radicle_swf_morph_end_record_at(const radicle_swf* swf, size_t index, size_t record,
                                               radicle_swf_shape_record* out_record) {
  return morph_record_at(swf, index, record, true, out_record);
}

radicle_status radicle_swf_morph_frame_count(const radicle_swf* swf, size_t index, double ratio, size_t* out_count) {
  return swf_part(swf, index, out_count, &fo4::swf::SwfTag::morph_shape,
                  "swf, out_count and a tag index are required", "the tag carries no decoded morph shape",
                  [&](const auto&, const auto&, auto& out) {
                    out = morph_frame(swf, index, ratio).size();
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_morph_frame_record_at(const radicle_swf* swf, size_t index, double ratio, size_t record,
                                                 radicle_swf_shape_record* out_record) {
  return swf_part(swf, index, out_record, &fo4::swf::SwfTag::morph_shape,
                  "swf, out_record and a tag index are required", "the tag carries no decoded morph shape",
                  [&](const auto&, const auto&, auto& out) {
                    const auto& commands = morph_frame(swf, index, ratio);
                    if (record >= commands.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the morph frame record index is out of range");
                    }
                    fill_shape_record(commands[record], out);
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_shape_fill_at(const radicle_swf* swf, size_t index, size_t fill,
                                         radicle_swf_fill_style* out_style) {
  return swf_part(swf, index, out_style, &fo4::swf::SwfTag::shape, "swf, out_style and a tag index are required",
                  "the tag carries no decoded shape", [&](const auto&, const auto& shape, auto& out) {
                    if (fill >= shape.fill_styles.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the fill style index is out of range");
                    }
                    fill_fill_style(shape.fill_styles[fill], out);
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_shape_fill_stop_at(const radicle_swf* swf, size_t index, size_t fill, size_t stop,
                                              radicle_swf_gradient_stop* out_stop) {
  return swf_part(swf, index, out_stop, &fo4::swf::SwfTag::shape, "swf, out_stop and a tag index are required",
                  "the tag carries no decoded shape", [&](const auto&, const auto& shape, auto& out) {
                    if (fill >= shape.fill_styles.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the fill style index is out of range");
                    }
                    const auto& stops = shape.fill_styles[fill].stops;
                    if (stop >= stops.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the gradient stop index is out of range");
                    }
                    fill_gradient_stop(stops[stop], out);
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_shape_line_at(const radicle_swf* swf, size_t index, size_t line,
                                         radicle_swf_line_style* out_style) {
  return swf_part(swf, index, out_style, &fo4::swf::SwfTag::shape, "swf, out_style and a tag index are required",
                  "the tag carries no decoded shape", [&](const auto&, const auto& shape, auto& out) {
                    if (line >= shape.line_styles.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the line style index is out of range");
                    }
                    const auto& style = shape.line_styles[line];
                    out.width = style.width;
                    out.flags = style.flags;
                    out.color = style.color;
                    out.has_fill = style.fill.has_value() ? 1 : 0;
                    out.has_miter_limit = style.miter_limit.has_value() ? 1 : 0;
                    out.miter_limit = style.miter_limit.value_or(0);
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_shape_line_fill_at(const radicle_swf* swf, size_t index, size_t line,
                                              radicle_swf_fill_style* out_fill) {
  return swf_part(swf, index, out_fill, &fo4::swf::SwfTag::shape, "swf, out_fill and a tag index are required",
                  "the tag carries no decoded shape", [&](const auto&, const auto& shape, auto& out) {
                    if (line >= shape.line_styles.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the line style index is out of range");
                    }
                    if (!shape.line_styles[line].fill) {
                      return fail(RADICLE_STATUS_NOT_FOUND, "the line style carries no fill");
                    }
                    fill_fill_style(*shape.line_styles[line].fill, out);
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_shape_line_fill_stop_at(const radicle_swf* swf, size_t index, size_t line, size_t stop,
                                                   radicle_swf_gradient_stop* out_stop) {
  return swf_part(swf, index, out_stop, &fo4::swf::SwfTag::shape, "swf, out_stop and a tag index are required",
                  "the tag carries no decoded shape", [&](const auto&, const auto& shape, auto& out) {
                    if (line >= shape.line_styles.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the line style index is out of range");
                    }
                    if (!shape.line_styles[line].fill) {
                      return fail(RADICLE_STATUS_NOT_FOUND, "the line style carries no fill");
                    }
                    const auto& stops = shape.line_styles[line].fill->stops;
                    if (stop >= stops.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the gradient stop index is out of range");
                    }
                    fill_gradient_stop(stops[stop], out);
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_morph_at(const radicle_swf* swf, size_t index, radicle_swf_morph_shape* out_morph) {
  return swf_part(swf, index, out_morph, &fo4::swf::SwfTag::morph_shape,
                  "swf, out_morph and a tag index are required", "the tag carries no decoded morph shape",
                  [](const auto&, const auto& morph, auto& out) {
                    out.character_id = morph.character_id;
                    out.version = morph.version;
                    out.has_edge_bounds = morph.has_edge_bounds ? 1 : 0;
                    out.flags = morph.flags;
                    fill_rect(morph.start_bounds, out.start_bounds);
                    fill_rect(morph.end_bounds, out.end_bounds);
                    fill_rect(morph.start_edge_bounds, out.start_edge_bounds);
                    fill_rect(morph.end_edge_bounds, out.end_edge_bounds);
                    out.fill_style_count = morph.fill_style_count;
                    out.line_style_count = morph.line_style_count;
                    out.start_edge_count = morph.start_edge_count;
                    out.end_edge_count = morph.end_edge_count;
                    out.start_record_count = morph.start_records.size();
                    out.end_record_count = morph.end_records.size();
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_morph_fill_at(const radicle_swf* swf, size_t index, size_t fill,
                                         radicle_swf_morph_fill_style* out_fill) {
  return swf_part(swf, index, out_fill, &fo4::swf::SwfTag::morph_shape,
                  "swf, out_fill and a tag index are required", "the tag carries no decoded morph shape",
                  [&](const auto&, const auto& morph, auto& out) {
                    if (fill >= morph.fill_styles.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the morph fill style index is out of range");
                    }
                    fill_morph_fill_style(morph.fill_styles[fill], out);
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_morph_fill_stop_at(const radicle_swf* swf, size_t index, size_t fill, size_t stop,
                                              radicle_swf_morph_gradient_stop* out_stop) {
  return swf_part(swf, index, out_stop, &fo4::swf::SwfTag::morph_shape,
                  "swf, out_stop and a tag index are required", "the tag carries no decoded morph shape",
                  [&](const auto&, const auto& morph, auto& out) {
                    if (fill >= morph.fill_styles.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the morph fill style index is out of range");
                    }
                    const auto& stops = morph.fill_styles[fill].stops;
                    if (stop >= stops.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the gradient stop index is out of range");
                    }
                    fill_gradient_stop(stops[stop], out);
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_morph_line_at(const radicle_swf* swf, size_t index, size_t line,
                                         radicle_swf_morph_line_style* out_line) {
  return swf_part(swf, index, out_line, &fo4::swf::SwfTag::morph_shape,
                  "swf, out_line and a tag index are required", "the tag carries no decoded morph shape",
                  [&](const auto&, const auto& morph, auto& out) {
                    if (line >= morph.line_styles.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the morph line style index is out of range");
                    }
                    const auto& style = morph.line_styles[line];
                    out.start_width = style.start_width;
                    out.end_width = style.end_width;
                    out.flags = style.flags;
                    out.start_color = style.start_color;
                    out.end_color = style.end_color;
                    out.has_fill = style.fill.has_value() ? 1 : 0;
                    out.has_start_miter = style.start_miter_limit.has_value() ? 1 : 0;
                    out.start_miter = style.start_miter_limit.value_or(0);
                    out.has_end_miter = style.end_miter_limit.has_value() ? 1 : 0;
                    out.end_miter = style.end_miter_limit.value_or(0);
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_morph_line_fill_at(const radicle_swf* swf, size_t index, size_t line,
                                              radicle_swf_morph_fill_style* out_fill) {
  return swf_part(swf, index, out_fill, &fo4::swf::SwfTag::morph_shape,
                  "swf, out_fill and a tag index are required", "the tag carries no decoded morph shape",
                  [&](const auto&, const auto& morph, auto& out) {
                    if (line >= morph.line_styles.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the morph line style index is out of range");
                    }
                    if (!morph.line_styles[line].fill) {
                      return fail(RADICLE_STATUS_NOT_FOUND, "the morph line style carries no fill");
                    }
                    fill_morph_fill_style(*morph.line_styles[line].fill, out);
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_morph_line_fill_stop_at(const radicle_swf* swf, size_t index, size_t line, size_t stop,
                                                   radicle_swf_morph_gradient_stop* out_stop) {
  return swf_part(swf, index, out_stop, &fo4::swf::SwfTag::morph_shape,
                  "swf, out_stop and a tag index are required", "the tag carries no decoded morph shape",
                  [&](const auto&, const auto& morph, auto& out) {
                    if (line >= morph.line_styles.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the morph line style index is out of range");
                    }
                    if (!morph.line_styles[line].fill) {
                      return fail(RADICLE_STATUS_NOT_FOUND, "the morph line style carries no fill");
                    }
                    const auto& stops = morph.line_styles[line].fill->stops;
                    if (stop >= stops.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the gradient stop index is out of range");
                    }
                    fill_gradient_stop(stops[stop], out);
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_bitmap_at(const radicle_swf* swf, size_t index, radicle_swf_bitmap_info* out_bitmap) {
  return swf_part(swf, index, out_bitmap, &fo4::swf::SwfTag::bitmap,
                  "swf, out_bitmap and a tag index are required", "the tag carries no decoded bitmap",
                  [](const auto&, const auto& bitmap, auto& out) {
                    out.character_id = bitmap.character_id;
                    out.format = bitmap.format;
                    out.width = bitmap.width;
                    out.height = bitmap.height;
                    out.has_color_table = bitmap.color_table_size.has_value() ? 1 : 0;
                    out.color_table_size = bitmap.color_table_size.value_or(0);
                    out.data_size = bitmap.data_size;
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_bitmap_png(const radicle_swf* swf, size_t index, uint8_t** out_png, size_t* out_size) {
  clear_error();
  zero_outs(out_png, out_size);
  const auto* tag = decoded_tag(swf, index);
  if (tag == nullptr || out_png == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf, out_png, out_size and a tag index are required");
  }
  if (!tag->bitmap) return fail(RADICLE_STATUS_NOT_FOUND, "the tag carries no decoded bitmap");
  return guarded("unknown exception while encoding a bitmap", [&] {
    const auto png = fo4::swf::bitmap_to_png(*tag->bitmap);
    if (!png) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the bitmap has no PNG export");
    constexpr CopyMessages k_png{"swf, out_png, out_size and a tag index are required", "failed to allocate the PNG bytes"};
    return copy_out_bytes(*png, out_png, out_size, k_png);
  });
}

radicle_status radicle_swf_jpeg_at(const radicle_swf* swf, size_t index, radicle_swf_jpeg_info* out_jpeg) {
  return swf_part(swf, index, out_jpeg, &fo4::swf::SwfTag::jpeg, "swf, out_jpeg and a tag index are required",
                  "the tag carries no decoded JPEG", [](const auto&, const auto& jpeg, auto& out) {
                    out.character_id = jpeg.character_id;
                    out.deblock = jpeg.deblock;
                    out.image_size = jpeg.image_size;
                    out.has_alpha = jpeg.has_alpha ? 1 : 0;
                    out.alpha_size = jpeg.alpha_size;
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_jpeg_tables_at(const radicle_swf* swf, size_t index,
                                          radicle_swf_jpeg_tables_info* out_tables) {
  return swf_part(swf, index, out_tables, &fo4::swf::SwfTag::jpeg_tables,
                  "swf, out_tables and a tag index are required", "the tag carries no JPEG tables",
                  [](const auto&, const auto& tables, auto& out) {
                    out.size = tables.size;
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_font_glyph_count(const radicle_swf* swf, size_t index, size_t* out_count) {
  return swf_part(swf, index, out_count, &fo4::swf::SwfTag::font, "swf, out_count and a tag index are required",
                  "the tag carries no decoded font", [](const auto&, const auto& font, auto& out) {
                    out = font.glyphs.size();
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_font_glyph_at(const radicle_swf* swf, size_t index, size_t glyph,
                                         radicle_swf_glyph* out_glyph) {
  return swf_part(swf, index, out_glyph, &fo4::swf::SwfTag::font, "swf, out_glyph and a tag index are required",
                  "the tag carries no decoded font", [&](const auto&, const auto& font, auto& out) {
                    if (glyph >= font.glyphs.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the glyph index is out of range");
                    }
                    const auto& shape = font.glyphs[glyph];
                    out.fill_bits = shape.fill_bits;
                    out.line_bits = shape.line_bits;
                    out.record_count = shape.records.size();
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_font_glyph_record_at(const radicle_swf* swf, size_t index, size_t glyph, size_t record,
                                                radicle_swf_shape_record* out_record) {
  return swf_part(swf, index, out_record, &fo4::swf::SwfTag::font, "swf, out_record and a tag index are required",
                  "the tag carries no decoded font", [&](const auto&, const auto& font, auto& out) {
                    if (glyph >= font.glyphs.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the glyph index is out of range");
                    }
                    const auto& records = font.glyphs[glyph].records;
                    if (record >= records.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the shape record index is out of range");
                    }
                    fill_shape_record(records[record], out);
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_font_metrics_at(const radicle_swf* swf, size_t index,
                                           radicle_swf_font_metrics* out_metrics) {
  return swf_part(swf, index, out_metrics, &fo4::swf::SwfTag::font, "swf, out_metrics and a tag index are required",
                  "the tag carries no decoded font", [](const auto& tag, const auto& font, auto& out) {
                    out.units_per_em = tag.code == fo4::swf::tag::kDefineFont3 ? 20480u : 1024u;
                    if (!font.has_layout) return RADICLE_STATUS_OK;
                    out.ascent = font.ascent;
                    out.descent = font.descent;
                    out.leading = font.leading;
                    out.has_layout = 1;
                    out.glyph_count = font.advances.size();
                    out.kerning_count = font.kerning.size();
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_font_advance_at(const radicle_swf* swf, size_t index, size_t glyph, double* out_advance) {
  return swf_part(swf, index, out_advance, &fo4::swf::SwfTag::font, "swf, out_advance and a tag index are required",
                  "the tag carries no decoded font", [&](const auto&, const auto& font, auto& out) {
                    if (glyph >= font.advances.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the glyph index is out of range");
                    }
                    out = font.advances[glyph];
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_font_glyph_svg(const radicle_swf* swf, size_t index, size_t glyph,
                                          const radicle_swf_glyph_svg_params* params,
                                          radicle_swf_glyph_svg_info* out_info) {
  clear_error();
  if (out_info) *out_info = {};
  const auto* tag = decoded_tag(swf, index);
  if (tag == nullptr || params == nullptr || out_info == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf, params, out_info and a tag index are required");
  }
  if (!std::isfinite(params->size) || params->size <= 0.0 || (params->has_advance_em && !std::isfinite(params->advance_em))) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "size must be finite and above 0 and advance_em must be finite");
  }
  return guarded("unknown exception while exporting a glyph", [&] {
    if (!tag->font || !tag->font->has_layout || tag->font->units_per_em == 0 || glyph >= tag->font->glyphs.size()) {
      return fail(RADICLE_STATUS_NOT_FOUND, "the tag carries no laid out font glyph at that index");
    }
    const auto& font = *tag->font;
    const auto art = fo4::swf::glyph_to_svg(font.glyphs[glyph].records, font.units_per_em, font.ascent, params->size,
                                            params->has_advance_em ? std::optional<double>(params->advance_em) : std::nullopt);
    if (!art) return fail(RADICLE_STATUS_NOT_FOUND, "the glyph outline has no drawn area");
    out_info->text = radicle_swf_detail::copy_text(art->svg, &out_info->text_size);
    if (out_info->text == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate the glyph SVG text");
    out_info->advance = art->advance;
    out_info->ascent = art->ascent;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_swf_font_kerning_at(const radicle_swf* swf, size_t index, size_t pair,
                                           radicle_swf_font_kerning* out_pair) {
  return swf_part(swf, index, out_pair, &fo4::swf::SwfTag::font, "swf, out_pair and a tag index are required",
                  "the tag carries no decoded font", [&](const auto&, const auto& font, auto& out) {
                    if (pair >= font.kerning.size()) {
                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the kerning pair index is out of range");
                    }
                    const auto& entry = font.kerning[pair];
                    out.code1 = entry.code1;
                    out.code2 = entry.code2;
                    out.adjustment = entry.adjustment;
                    return RADICLE_STATUS_OK;
                  });
}

radicle_status radicle_swf_font_ttf(const radicle_swf* swf, size_t index, uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  zero_outs(out_bytes, out_size);
  const auto* tag = decoded_tag(swf, index);
  if (tag == nullptr || out_bytes == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf, out_bytes, out_size and a tag index are required");
  }
  if (!tag->font) return fail(RADICLE_STATUS_NOT_FOUND, "the tag carries no decoded font");
  return guarded("unknown exception while exporting a font", [&] {
    std::vector<uint8_t> ttf;
    std::string message;
    if (!fo4::swf::build_font_ttf(*tag->font, ttf, message)) {
      return fail(RADICLE_STATUS_NOT_FOUND, message.c_str());
    }
    constexpr CopyMessages k_ttf{"swf, out_bytes, out_size and a tag index are required", "failed to allocate the font bytes"};
    return copy_out_bytes(ttf, out_bytes, out_size, k_ttf);
  });
}

radicle_status radicle_swf_font_replace_glyph(radicle_swf* swf, size_t index, size_t glyph,
                                              uint8_t fill_bits, uint8_t line_bits,
                                              const radicle_swf_shape_record* records,
                                              size_t record_count,
                                              radicle_swf_plan_result* out_result) {
  clear_error();
  if (out_result) {
    out_result->changed = 0;
    out_result->revision = swf == nullptr || !swf->revision ? 0 : swf->revision->revision;
  }
  if (swf == nullptr || out_result == nullptr || (records == nullptr && record_count != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf, out_result and the record array are required");
  }
  return guarded("unknown exception while replacing a glyph shape", [&] {
    const auto* tag = decoded_tag(swf, index);
    if (tag == nullptr) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a tag index is required");
    }
    fo4::swf::SwfGlyph shape;
    shape.fill_bits = fill_bits;
    shape.line_bits = line_bits;
    shape.records.resize(record_count);
    for (size_t position = 0; position < record_count; ++position) {
      if (!to_shape_record(records[position], shape.records[position])) {
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a shape record kind is out of range");
      }
    }
    std::vector<std::byte> payload;
    std::string message;
    if (!fo4::swf::replace_glyph_payload(*tag, glyph, shape, payload, message)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, message.c_str());
    }
    const radicle_swf_tag_replacement replacement{
        index, reinterpret_cast<const uint8_t*>(payload.data()), payload.size()};
    const radicle_swf_tag_plan plan{&replacement, 1, nullptr, 0, nullptr, 0};
    return radicle_swf_apply_plan(swf, &plan, out_result);
  });
}

}  // extern "C"
