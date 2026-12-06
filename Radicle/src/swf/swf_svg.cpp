#include "fo4/swf/swf_svg.hpp"
#include "fo4/swf/swf_svg_filters.hpp"

#include "fo4/core/constants.hpp"
#include "fo4/swf/swf_bitmap_png.hpp"

#include <algorithm>
#include <charconv>
#include <compare>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fo4::swf {

namespace {

constexpr double kFixedPointOne = 65536.0;
constexpr double kFocalPointOne = 256.0;
constexpr double kMiterLimitOne = 256.0;
constexpr double kRatioOne = 255.0;
constexpr double kAlphaOne = 255.0;
constexpr double kGradientHalfPixels = 819.2;
constexpr std::uint8_t kSolidFill = 0x00;
constexpr std::uint8_t kLinearFill = 0x10;
constexpr std::uint8_t kRadialFill = 0x12;
constexpr std::uint8_t kFocalFill = 0x13;
constexpr unsigned kMiterJoin = 2;
constexpr const char* kPlaceholderColor = "#808080";
constexpr const char* kBase64Alphabet =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

struct Point {
  std::int64_t x{0};
  std::int64_t y{0};

  auto operator<=>(const Point&) const = default;
};

using StartIndex = std::map<Point, std::vector<std::size_t>>;

struct Edge {
  Point start;
  Point control;
  Point end;
  bool curve{false};
  std::size_t fill0{0};
  std::size_t fill1{0};
  std::size_t line{0};
};

std::string pixels(std::int64_t twips) {
  return svg_number(static_cast<double>(twips) / k_twips_per_pixel);
}

std::string point_text(Point point) {
  return pixels(point.x) + " " + pixels(point.y);
}

std::string hex_color(std::uint32_t argb) {
  char buffer[8];
  std::snprintf(buffer, sizeof buffer, "#%06x", static_cast<unsigned>(argb & 0xFFFFFFu));
  return buffer;
}

std::string alpha_text(std::uint32_t argb) {
  return svg_number(static_cast<double>(argb >> 24) / kAlphaOne);
}

std::string paint(const char* name, std::uint32_t argb) {
  return std::string(name) + "=\"" + hex_color(argb) + "\" " + name + "-opacity=\"" +
         alpha_text(argb) + "\"";
}

std::string edge_text(const Edge& edge) {
  if (edge.curve) {
    return "Q" + point_text(edge.control) + " " + point_text(edge.end);
  }
  return "L" + point_text(edge.end);
}

std::vector<Edge> trace_edges(const SwfShape& shape) {
  std::vector<Edge> edges;
  Point pen;
  std::size_t fill0 = 0;
  std::size_t fill1 = 0;
  std::size_t line = 0;
  for (const auto& record : shape.records) {
    switch (record.kind) {
      case SwfShapeRecordKind::move:
        pen = Point{record.x, record.y};
        break;
      case SwfShapeRecordKind::style_change:
        if (record.has_fill0 || record.fill0 != 0) {
          fill0 = record.fill0;
        }
        if (record.has_fill1 || record.fill1 != 0) {
          fill1 = record.fill1;
        }
        if (record.has_line || record.line != 0) {
          line = record.line;
        }
        break;
      case SwfShapeRecordKind::straight_edge: {
        const Point end{pen.x + record.x, pen.y + record.y};
        edges.push_back(Edge{pen, pen, end, false, fill0, fill1, line});
        pen = end;
        break;
      }
      case SwfShapeRecordKind::curved_edge: {
        const Point control{pen.x + record.control_x, pen.y + record.control_y};
        const Point end{control.x + record.x, control.y + record.y};
        edges.push_back(Edge{pen, control, end, true, fill0, fill1, line});
        pen = end;
        break;
      }
    }
  }
  return edges;
}

Edge reversed(Edge edge) {
  std::swap(edge.start, edge.end);
  return edge;
}

std::vector<Edge> fill_edges(const std::vector<Edge>& edges, std::size_t index) {
  std::vector<Edge> out;
  for (const auto& edge : edges) {
    if (edge.fill0 == index) {
      out.push_back(edge);
    }
    if (edge.fill1 == index) {
      out.push_back(reversed(edge));
    }
  }
  return out;
}

StartIndex index_by_start(const std::vector<Edge>& edges) {
  StartIndex index;
  for (std::size_t edge = edges.size(); edge-- > 0;) {
    index[edges[edge].start].push_back(edge);
  }
  return index;
}

std::optional<std::size_t> take_unused_from(StartIndex& index, std::vector<bool>& used,
                                            Point from) {
  const auto bucket = index.find(from);
  if (bucket == index.end()) {
    return std::nullopt;
  }
  auto& starting = bucket->second;
  while (!starting.empty() && used[starting.back()]) {
    starting.pop_back();
  }
  if (starting.empty()) {
    return std::nullopt;
  }
  used[starting.back()] = true;
  return starting.back();
}

std::string loops_text(const std::vector<Edge>& edges) {
  std::string text;
  std::vector<bool> used(edges.size(), false);
  StartIndex starts = index_by_start(edges);
  for (std::size_t first = 0; first < edges.size(); ++first) {
    if (used[first]) {
      continue;
    }
    used[first] = true;
    const Point origin = edges[first].start;
    Point pen = edges[first].end;
    text += "M" + point_text(origin) + edge_text(edges[first]);
    while (pen != origin) {
      const auto next = take_unused_from(starts, used, pen);
      if (!next) {
        break;
      }
      text += edge_text(edges[*next]);
      pen = edges[*next].end;
    }
    if (pen == origin) {
      text += "Z";
    }
  }
  return text;
}

const char* closing_text(bool connected, Point origin, Point pen) {
  return connected && pen == origin ? "Z" : "";
}

std::string stroke_text(const std::vector<Edge>& edges, std::size_t line) {
  std::string text;
  bool connected = false;
  Point origin;
  Point pen;
  for (const auto& edge : edges) {
    if (edge.line != line) {
      continue;
    }
    if (!connected || edge.start != pen) {
      text += closing_text(connected, origin, pen);
      text += "M" + point_text(edge.start);
      origin = edge.start;
    }
    text += edge_text(edge);
    pen = edge.end;
    connected = true;
  }
  return text + closing_text(connected, origin, pen);
}

bool is_gradient(std::uint8_t type) {
  return type == kLinearFill || type == kRadialFill || type == kFocalFill;
}

const char* spread_name(std::uint8_t spread) {
  if (spread == 1) {
    return "reflect";
  }
  if (spread == 2) {
    return "repeat";
  }
  return "pad";
}

std::string matrix_text(const SwfMatrix& matrix) {
  return "matrix(" + svg_number(matrix.scale_x / kFixedPointOne) + " " +
         svg_number(matrix.rotate_skew0 / kFixedPointOne) + " " +
         svg_number(matrix.rotate_skew1 / kFixedPointOne) + " " +
         svg_number(matrix.scale_y / kFixedPointOne) + " " +
         svg_number(matrix.translate_x / k_twips_per_pixel) + " " +
         svg_number(matrix.translate_y / k_twips_per_pixel) + ")";
}

std::string bitmap_matrix_text(const SwfMatrix& matrix) {
  return "matrix(" + svg_number(matrix.scale_x / kFixedPointOne / k_twips_per_pixel) + " " +
         svg_number(matrix.rotate_skew0 / kFixedPointOne / k_twips_per_pixel) + " " +
         svg_number(matrix.rotate_skew1 / kFixedPointOne / k_twips_per_pixel) + " " +
         svg_number(matrix.scale_y / kFixedPointOne / k_twips_per_pixel) + " " +
         svg_number(matrix.translate_x / k_twips_per_pixel) + " " +
         svg_number(matrix.translate_y / k_twips_per_pixel) + ")";
}

bool is_bitmap(std::uint8_t type) {
  return type >= 0x40 && type <= 0x43;
}

bool is_smoothed(std::uint8_t type) {
  return type == 0x40 || type == 0x41;
}

bool is_tiled(std::uint8_t type) {
  return type == 0x40 || type == 0x42;
}

bool is_clipped(std::uint8_t type) {
  return type == 0x41 || type == 0x43;
}

const char* rendering_attribute(std::uint8_t type) {
  return is_smoothed(type) ? "" : " image-rendering=\"pixelated\"";
}

std::string base64_text(const std::vector<std::uint8_t>& bytes) {
  std::string text;
  for (std::size_t offset = 0; offset < bytes.size(); offset += 3) {
    const std::size_t left = std::min<std::size_t>(3, bytes.size() - offset);
    std::uint32_t group = 0;
    for (std::size_t index = 0; index < 3; ++index) {
      group = (group << 8) | (index < left ? bytes[offset + index] : 0u);
    }
    for (std::size_t index = 0; index < 4; ++index) {
      text += index <= left ? kBase64Alphabet[(group >> (18 - 6 * index)) & 0x3Fu] : '=';
    }
  }
  return text;
}

std::string fill_id(const SwfFillStyle& fill, const std::string& id_prefix, std::size_t index) {
  return id_prefix + (is_bitmap(fill.type) ? "bmp" : "") + std::to_string(index + 1);
}

std::string bitmap_pattern(const SwfFillStyle& fill, const std::string& id,
                           const SvgImage& image) {
  return "<pattern id=\"" + id + "\" patternUnits=\"userSpaceOnUse\" width=\"" + image.width +
         "\" height=\"" + image.height + "\" patternTransform=\"" +
         bitmap_matrix_text(fill.matrix.value_or(SwfMatrix{})) + "\">\n<image width=\"" +
         image.width + "\" height=\"" + image.height + "\" href=\"data:image/png;base64," +
         image.png_base64 + "\"" + rendering_attribute(fill.type) + "/>\n</pattern>\n";
}

std::string clipped_bitmap(const std::string& data, const SwfFillStyle& fill,
                           const std::string& id, const SvgImage& image) {
  const std::string clip = id + "clip";
  const std::string matrix = bitmap_matrix_text(fill.matrix.value_or(SwfMatrix{}));
  return "<clipPath id=\"" + clip + "\"><path d=\"" + data +
         "\"/></clipPath>\n<g clip-path=\"url(#" + clip + ")\">\n<image transform=\"" + matrix +
         "\" width=\"" + image.width + "\" height=\"" + image.height +
         "\" href=\"data:image/png;base64," + image.png_base64 + "\"" +
         rendering_attribute(fill.type) + "/>\n</g>\n";
}

std::string focal_text(const SwfFillStyle& fill) {
  if (fill.type != kFocalFill) {
    return "";
  }
  const double focal = fill.focal_point.value_or(0) / kFocalPointOne;
  return " fx=\"" + svg_number(focal * kGradientHalfPixels) + "\"";
}

std::string stop_text(const SwfGradientStop& stop) {
  return "<stop offset=\"" + svg_number(stop.ratio / kRatioOne) + "\" stop-color=\"" +
         hex_color(stop.color) + "\" stop-opacity=\"" + alpha_text(stop.color) + "\"/>\n";
}

std::string gradient_text(const SwfFillStyle& fill, const std::string& id) {
  const bool linear = fill.type == kLinearFill;
  const std::string tag = linear ? "linearGradient" : "radialGradient";
  const std::string half = svg_number(kGradientHalfPixels);
  const std::string geometry =
      linear ? " x1=\"-" + half + "\" y1=\"0\" x2=\"" + half + "\" y2=\"0\""
             : " cx=\"0\" cy=\"0\" r=\"" + half + "\"" + focal_text(fill);
  std::string text = "<" + tag + " id=\"" + id + "\"" + geometry +
                     " gradientUnits=\"userSpaceOnUse\" gradientTransform=\"" +
                     matrix_text(fill.matrix.value_or(SwfMatrix{})) + "\" spreadMethod=\"" +
                     spread_name(fill.spread) + "\">\n";
  for (const auto& stop : fill.stops) {
    text += stop_text(stop);
  }
  return text + "</" + tag + ">\n";
}

std::string fill_defs(const std::vector<SwfFillStyle>& fills, const std::string& id_prefix,
                      const SvgImages& images) {
  std::string text;
  for (std::size_t index = 0; index < fills.size(); ++index) {
    const std::string id = fill_id(fills[index], id_prefix, index);
    if (is_gradient(fills[index].type)) {
      text += gradient_text(fills[index], id);
    } else if (is_tiled(fills[index].type) && images.contains(fills[index].bitmap_id)) {
      text += bitmap_pattern(fills[index], id, images.at(fills[index].bitmap_id));
    }
  }
  return text.empty() ? text : "<defs>\n" + text + "</defs>\n";
}

std::string fill_attributes(const SwfFillStyle& fill, const std::string& id,
                            const SvgImages& images) {
  if (fill.type == kSolidFill) {
    return paint("fill", fill.color);
  }
  if (is_gradient(fill.type) || (is_tiled(fill.type) && images.contains(fill.bitmap_id))) {
    return "fill=\"url(#" + id + ")\"";
  }
  return std::string("fill=\"") + kPlaceholderColor + "\"";
}

std::string path_element(const std::string& data, const std::string& attributes) {
  return "<path d=\"" + data + "\" " + attributes + "/>\n";
}

std::string fill_paths(const SwfShape& shape, const std::vector<Edge>& edges,
                       const std::string& id_prefix, const SvgImages& images,
                       bool geometry_only, const std::string& transform) {
  const std::string placement =
      transform.empty() ? std::string() : "transform=\"" + transform + "\" ";
  std::string text;
  for (std::size_t index = 0; index < shape.fill_styles.size(); ++index) {
    const std::string data = loops_text(fill_edges(edges, index + 1));
    if (!data.empty()) {
      const SwfFillStyle& fill = shape.fill_styles[index];
      const std::string id = fill_id(fill, id_prefix, index);
      const auto image = images.find(fill.bitmap_id);
      if (!geometry_only && is_clipped(fill.type) && image != images.end()) {
        text += clipped_bitmap(data, fill, id, image->second);
      } else {
        text += path_element(data, placement + fill_attributes(fill, id, images) +
                                       " fill-rule=\"nonzero\"");
      }
    }
  }
  return text;
}

std::string stroke_paint(const SwfLineStyle& line) {
  if (!line.fill) {
    return paint("stroke", line.color);
  }
  if (line.fill->type == kSolidFill) {
    return paint("stroke", line.fill->color);
  }
  return std::string("stroke=\"") + kPlaceholderColor + "\"";
}

unsigned join_style(std::uint16_t flags) {
  return (flags >> 12) & 0x03u;
}

const char* cap_name(std::uint16_t flags) {
  const unsigned style = (flags >> 14) & 0x03u;
  if (style == 1) {
    return "butt";
  }
  if (style == 2) {
    return "square";
  }
  return "round";
}

const char* join_name(std::uint16_t flags) {
  const unsigned style = join_style(flags);
  if (style == 1) {
    return "bevel";
  }
  if (style == kMiterJoin) {
    return "miter";
  }
  return "round";
}

std::string stroke_attributes(const SwfLineStyle& line) {
  const double width = line.width == 0 ? 1.0 : line.width / k_twips_per_pixel;
  std::string text = stroke_paint(line) + " fill=\"none\" stroke-width=\"" + svg_number(width) +
                     "\" stroke-linecap=\"" + cap_name(line.flags) + "\" stroke-linejoin=\"" +
                     join_name(line.flags) + "\"";
  if (line.miter_limit && join_style(line.flags) == kMiterJoin) {
    text += " stroke-miterlimit=\"" + svg_number(*line.miter_limit / kMiterLimitOne) + "\"";
  }
  return text;
}

std::string stroke_paths(const SwfShape& shape, const std::vector<Edge>& edges) {
  std::string text;
  for (std::size_t index = 0; index < shape.line_styles.size(); ++index) {
    const std::string data = stroke_text(edges, index + 1);
    if (!data.empty()) {
      text += path_element(data, stroke_attributes(shape.line_styles[index]));
    }
  }
  return text;
}

}

std::string svg_number(double value) {
  if (!std::isfinite(value)) {
    return "0";
  }
  char buffer[384];
  const auto result = std::to_chars(buffer, buffer + sizeof buffer, value,
                                    std::chars_format::fixed, 6);
  if (result.ec != std::errc{}) {
    return "0";
  }
  std::string text(buffer, result.ptr);
  if (text.find('.') != std::string::npos) {
    while (!text.empty() && text.back() == '0') {
      text.pop_back();
    }
    if (!text.empty() && text.back() == '.') {
      text.pop_back();
    }
  }
  if (text.empty() || text == "-0") {
    return "0";
  }
  return text;
}

std::string svg_open(const SwfRect& bounds) {
  const std::int64_t width = static_cast<std::int64_t>(bounds.x_max) - bounds.x_min;
  const std::int64_t height = static_cast<std::int64_t>(bounds.y_max) - bounds.y_min;
  return "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"" + pixels(bounds.x_min) + " " +
         pixels(bounds.y_min) + " " + pixels(width) + " " + pixels(height) + "\" width=\"" +
         pixels(width) + "\" height=\"" + pixels(height) + "\">\n";
}

SvgBitmaps index_bitmaps(const SwfFile& file) {
  SvgBitmaps bitmaps;
  for (const SwfTag& tag : file.tags) {
    if (tag.bitmap) {
      bitmaps.emplace(tag.bitmap->character_id, &*tag.bitmap);
    }
  }
  return bitmaps;
}

SvgImages shape_images(const SwfShape& shape, const SvgBitmaps& bitmaps) {
  SvgImages images;
  for (const SwfFillStyle& fill : shape.fill_styles) {
    const auto found = bitmaps.find(fill.bitmap_id);
    if (!is_bitmap(fill.type) || images.contains(fill.bitmap_id) || found == bitmaps.end()) {
      continue;
    }
    const SwfBitmap& bitmap = *found->second;
    if (const auto png = bitmap_to_png(bitmap)) {
      images.emplace(fill.bitmap_id, SvgImage{svg_number(bitmap.width),
                                              svg_number(bitmap.height), base64_text(*png)});
    }
  }
  return images;
}

std::string shape_defs_to_svg(const SwfShape& shape, const std::string& id_prefix,
                              const SvgImages& images) {
  return fill_defs(shape.fill_styles, id_prefix, images);
}

std::string shape_paths_to_svg(const SwfShape& shape, const std::string& id_prefix,
                               const SvgImages& images) {
  const auto edges = trace_edges(shape);
  return fill_paths(shape, edges, id_prefix, images, false, "") + stroke_paths(shape, edges);
}

std::string shape_fill_paths_to_svg(const SwfShape& shape, const std::string& id_prefix,
                                    const SvgImages& images, const std::string& transform) {
  return fill_paths(shape, trace_edges(shape), id_prefix, images, true, transform);
}

std::string shape_to_svg(const SwfShape& shape) {
  return shape_to_svg(shape, SwfFile{});
}

std::string shape_to_svg(const SwfShape& shape, const SwfFile& file) {
  const SvgBitmaps bitmaps = index_bitmaps(file);
  const SvgImages images = shape_images(shape, bitmaps);
  return svg_open(shape.bounds) + shape_defs_to_svg(shape, "fill", images) +
         shape_paths_to_svg(shape, "fill", images) + "</svg>\n";
}

}

namespace fo4::swf {

namespace {

constexpr double kOffsetOne = 255.0;
constexpr std::size_t kColorMatrixCells = 20;
constexpr std::uint8_t kDropShadowId = 0;
constexpr std::uint8_t kBlurId = 1;
constexpr std::uint8_t kGlowId = 2;
constexpr std::uint8_t kColorMatrixId = 6;

std::string hex_byte(std::uint32_t value) {
  constexpr char kDigits[] = "0123456789abcdef";
  const std::uint32_t byte = value & 0xFFu;
  return std::string{kDigits[byte >> 4], kDigits[byte & 0xFu]};
}

std::string rgb_text(std::uint32_t argb) {
  return "#" + hex_byte(argb >> 16) + hex_byte(argb >> 8) + hex_byte(argb);
}

std::string opacity_text(std::uint32_t argb, double strength) {
  return svg_number(std::min(1.0, (argb >> 24) / kAlphaOne * strength));
}

std::string region_text(const SwfRect& stage) {
  const double width = (static_cast<double>(stage.x_max) - stage.x_min) / k_twips_per_pixel;
  const double height = (static_cast<double>(stage.y_max) - stage.y_min) / k_twips_per_pixel;
  return " filterUnits=\"userSpaceOnUse\" x=\"" + svg_number(stage.x_min / k_twips_per_pixel) +
         "\" y=\"" + svg_number(stage.y_min / k_twips_per_pixel) + "\" width=\"" + svg_number(width) +
         "\" height=\"" + svg_number(height) + "\"";
}

std::string deviation_text(const SwfFilter& filter) {
  return svg_number(filter.blur_x / 2.0) + " " + svg_number(filter.blur_y / 2.0);
}

std::string shadow_body(const SwfFilter& filter, double dx, double dy) {
  std::string body;
  std::string input = "SourceAlpha";
  if (filter.inner) {
    body = "<feComponentTransfer in=\"SourceAlpha\" result=\"h\"><feFuncA type=\"table\" "
           "tableValues=\"1 0\"/></feComponentTransfer>";
    input = "h";
  }
  body += "<feOffset in=\"" + input + "\" dx=\"" + svg_number(dx) + "\" dy=\"" + svg_number(dy) +
          "\" result=\"o\"/><feGaussianBlur in=\"o\" stdDeviation=\"" + deviation_text(filter) +
          "\" result=\"b\"/><feFlood flood-color=\"" + rgb_text(filter.color) +
          "\" flood-opacity=\"" + opacity_text(filter.color, filter.strength) +
          "\" result=\"f\"/><feComposite in=\"f\" in2=\"b\" operator=\"in\" result=\"s\"/>";
  std::string last = "s";
  if (filter.inner) {
    body += "<feComposite in=\"s\" in2=\"SourceAlpha\" operator=\"in\" result=\"i\"/>";
    last = "i";
  } else if (filter.knockout) {
    body += "<feComposite in=\"s\" in2=\"SourceAlpha\" operator=\"out\" result=\"k\"/>";
    last = "k";
  }
  const std::string shadow = "<feMergeNode in=\"" + last + "\"/>";
  const std::string source = "<feMergeNode in=\"SourceGraphic\"/>";
  std::string nodes = shadow;
  if (filter.composite_source && !filter.knockout) {
    nodes = filter.inner ? source + shadow : shadow + source;
  }
  return body + "<feMerge>" + nodes + "</feMerge>";
}

std::string color_matrix_body(const SwfFilter& filter) {
  std::string values;
  for (std::size_t index = 0; index < kColorMatrixCells; ++index) {
    double value = filter.matrix[index];
    if (index % 5 == 4) {
      value /= kOffsetOne;
    }
    if (index > 0) {
      values += " ";
    }
    values += svg_number(value);
  }
  return "<feColorMatrix in=\"SourceGraphic\" type=\"matrix\" values=\"" + values + "\"/>";
}

std::optional<std::string> filter_body(const SwfFilter& filter) {
  switch (filter.id) {
    case kDropShadowId:
      return shadow_body(filter, filter.distance * std::cos(filter.angle),
                         filter.distance * std::sin(filter.angle));
    case kGlowId:
      return shadow_body(filter, 0.0, 0.0);
    case kBlurId:
      return "<feGaussianBlur in=\"SourceGraphic\" stdDeviation=\"" + deviation_text(filter) +
             "\"/>";
    case kColorMatrixId:
      if (filter.matrix.size() == kColorMatrixCells) {
        return color_matrix_body(filter);
      }
      return std::nullopt;
    default:
      return std::nullopt;
  }
}

}

SvgFilterDefs filter_defs(const std::vector<SwfFilter>& filters, const std::string& id,
                          const SwfRect& stage) {
  SvgFilterDefs out;
  std::string elements;
  for (std::size_t index = 0; index < filters.size(); ++index) {
    const std::optional<std::string> body = filter_body(filters[index]);
    if (!body) {
      out.skipped.push_back(filters[index].id);
      continue;
    }
    const std::string filter_id = id + "fl" + std::to_string(index);
    elements += "<filter id=\"" + filter_id + "\"" + region_text(stage) +
                " color-interpolation-filters=\"sRGB\">" + *body + "</filter>";
    out.ids.push_back(filter_id);
  }
  if (!out.ids.empty()) {
    out.defs = "<defs>" + elements + "</defs>\n";
  }
  return out;
}

std::string blend_mode_style(std::uint8_t blend_mode) {
  switch (blend_mode) {
    case 3:
      return "mix-blend-mode:multiply";
    case 4:
      return "mix-blend-mode:screen";
    case 5:
      return "mix-blend-mode:lighten";
    case 6:
      return "mix-blend-mode:darken";
    case 7:
      return "mix-blend-mode:difference";
    case 8:
      return "mix-blend-mode:plus-lighter";
    case 13:
      return "mix-blend-mode:overlay";
    case 14:
      return "mix-blend-mode:hard-light";
    default:
      return {};
  }
}

FilterWrap filtered_wrap(const std::vector<SwfFilter>& filters,
                         std::optional<std::uint8_t> blend_mode, const std::string& id,
                         const SwfRect& stage) {
  const SvgFilterDefs defs = filter_defs(filters, id, stage);
  FilterWrap wrap;
  const std::string style = blend_mode ? blend_mode_style(*blend_mode) : std::string{};
  if (!style.empty()) {
    wrap.open = "<g style=\"" + style + "\">\n";
    wrap.close = "</g>\n";
  }
  wrap.open += defs.defs;
  for (auto filter = defs.ids.rbegin(); filter != defs.ids.rend(); ++filter) {
    wrap.open += "<g filter=\"url(#" + *filter + ")\">\n";
    wrap.close += "</g>\n";
  }
  return wrap;
}

std::string filtered_group(const std::vector<SwfFilter>& filters,
                           std::optional<std::uint8_t> blend_mode, const std::string& id,
                           const SwfRect& stage, const std::string& content) {
  const FilterWrap wrap = filtered_wrap(filters, blend_mode, id, stage);
  return wrap.open + content + wrap.close;
}

}
