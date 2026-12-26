#pragma once

#include <optional>
#include <string>
#include <vector>

#include "fo4/swf/swf.hpp"

namespace fo4::swf {

struct SvgRescale {
  std::string svg;
  bool rescaled{false};
};

// Requires an SVG document from shape_to_svg; a document the stroke bounds cannot follow comes back unchanged with rescaled false.
SvgRescale svg_rescale_stroked(const std::string& svg, float scale_x, float scale_y);

struct SvgPad {
  std::string svg;
  bool padded{false};
  float origin_x{0.0F};
  float origin_y{0.0F};
  float original_width{0.0F};
  float original_height{0.0F};
  float pad{0.0F};
};

// Requires an SVG document with a viewBox; a document without a usable viewBox comes back unchanged with padded false.
SvgPad svg_pad(const std::string& svg, float margin);

struct GlyphSvg {
  std::string svg;
  double advance{0.0};
  double ascent{0.0};
};

// Empty when units_per_em or size is not finite and above zero, or when the records draw no area. The advance is advance_em * size when given, else the outline midpoint.
std::optional<GlyphSvg> glyph_to_svg(const std::vector<SwfShapeRecord>& records, double units_per_em,
                                     double ascent, double size, std::optional<double> advance_em);

}  // namespace fo4::swf
