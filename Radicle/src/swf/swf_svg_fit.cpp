#include "fo4/swf/swf_svg_fit.hpp"

#include "swf_svg_text.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fo4::swf {

namespace {

using namespace svg_detail;

constexpr float kMinScale = 0.01F;
constexpr float kMaxScaleRatio = 1.05F;
constexpr float kStrokePadPerWidth = 0.75F;
constexpr float kStrokePadBase = 0.5F;

struct Bounds {
  float min_x{std::numeric_limits<float>::infinity()};
  float min_y{std::numeric_limits<float>::infinity()};
  float max_x{-std::numeric_limits<float>::infinity()};
  float max_y{-std::numeric_limits<float>::infinity()};
  bool any_point{false};
};

void grow(Bounds& bounds, bool is_x, float value) {
  if (is_x) {
    bounds.min_x = std::min(bounds.min_x, value);
    bounds.max_x = std::max(bounds.max_x, value);
    return;
  }
  bounds.min_y = std::min(bounds.min_y, value);
  bounds.max_y = std::max(bounds.max_y, value);
  bounds.any_point = true;
}

std::string scaled_path(std::string_view data, float sx, float sy, Bounds& bounds) {
  bool clean = true;
  std::string out;
  int coord_index = 0;
  bool need_space = false;
  for (const PathToken& token : path_tokens(data, clean)) {
    const std::string_view text = data.substr(token.begin, token.end - token.begin);
    if (token.letter) {
      out.append(text);
      coord_index = 0;
      need_space = false;
      continue;
    }
    float num = 0.0F;
    parse_float(text, num);
    const bool is_x = (coord_index & 1) == 0;
    const float s = is_x ? num * sx : num * sy;
    grow(bounds, is_x, s);
    if (need_space) out.push_back(' ');
    out += number_of(s);
    need_space = true;
    ++coord_index;
  }
  return out;
}

bool scales_are_usable(float sx, float sy) {
  return std::isfinite(sx) && std::isfinite(sy) && sx >= kMinScale && sy >= kMinScale && std::max(sx / sy, sy / sx) > kMaxScaleRatio;
}

bool stroke_width_of(const std::string& svg, float& stroke_width) {
  Span whole;
  Span width_text;
  return find_number_attribute(svg, "stroke-width", true, whole, width_text) &&
         parse_float(std::string_view(svg).substr(width_text.begin, width_text.end - width_text.begin), stroke_width) &&
         stroke_width > 0.0F;
}

bool every_path_is_clean(const std::string& svg) {
  Span whole;
  Span value;
  for (std::size_t from = 0; find_path_data(svg, from, whole, value); from = whole.end) {
    bool clean = true;
    path_tokens(std::string_view(svg).substr(value.begin, value.end - value.begin), clean);
    if (!clean) return false;
  }
  return true;
}

std::string scale_every_path(const std::string& svg, float sx, float sy, Bounds& bounds) {
  Span whole;
  Span value;
  std::string scaled;
  std::size_t copied = 0;
  for (std::size_t from = 0; find_path_data(svg, from, whole, value); from = whole.end) {
    scaled.append(svg, copied, whole.begin - copied);
    scaled += "d=\"" + scaled_path(std::string_view(svg).substr(value.begin, value.end - value.begin), sx, sy, bounds) + "\"";
    copied = whole.end;
  }
  scaled.append(svg, copied, std::string::npos);
  return scaled;
}

bool bounds_are_usable(const Bounds& bounds) {
  return bounds.any_point && std::isfinite(bounds.max_x - bounds.min_x) && std::isfinite(bounds.max_y - bounds.min_y);
}

}  // namespace

SvgRescale svg_rescale_stroked(const std::string& svg, float scale_x, float scale_y) {
  const float sx = std::fabs(scale_x);
  const float sy = std::fabs(scale_y);
  float stroke_width = 0.0F;
  if (!scales_are_usable(sx, sy) || svg.find("fill=\"none\"") == std::string::npos || !stroke_width_of(svg, stroke_width) ||
      !every_path_is_clean(svg)) {
    return {svg, false};
  }
  Bounds bounds;
  std::string scaled = scale_every_path(svg, sx, sy, bounds);
  if (!bounds_are_usable(bounds)) return {svg, false};
  const float pad = stroke_width * kStrokePadPerWidth + kStrokePadBase;
  const float w = std::max(1.0F, (bounds.max_x - bounds.min_x) + pad * 2.0F);
  const float h = std::max(1.0F, (bounds.max_y - bounds.min_y) + pad * 2.0F);
  write_box(scaled, number_of(bounds.min_x - pad), number_of(bounds.min_y - pad), number_of(w), number_of(h));
  return {scaled, true};
}

SvgPad svg_pad(const std::string& svg, float margin) {
  const SvgPad unchanged{svg, false, 0.0F, 0.0F, 0.0F, 0.0F, 0.0F};
  ViewBox box;
  if (!find_view_box(svg, box) || !box.numeric || box.values[2] <= 0.0F || box.values[3] <= 0.0F) return unchanged;
  const float pad = std::max(0.0F, margin);
  const float new_ox = box.values[0] - pad;
  const float new_oy = box.values[1] - pad;
  const float new_w = std::ceil(box.values[2] + pad * 2.0F);
  const float new_h = std::ceil(box.values[3] + pad * 2.0F);
  if (!std::isfinite(new_ox) || !std::isfinite(new_oy) || !std::isfinite(new_w) || !std::isfinite(new_h)) return unchanged;
  std::string updated = svg;
  write_box(updated, number_of(new_ox), number_of(new_oy), number_of(new_w), number_of(new_h));
  return {updated, true, new_ox, new_oy, box.values[2], box.values[3], pad};
}

}  // namespace fo4::swf
